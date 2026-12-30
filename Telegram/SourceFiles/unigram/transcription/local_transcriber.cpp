#include "unigram/transcription/local_transcriber.h"

#include "base/bytes.h"
#include "base/never_freed_pointer.h"
#include "core/file_location.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_session.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "media/audio/media_audio_ffmpeg_loader.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/transcription/model_manager.h"
#include "unigram/transcription/whisper_runtime.h"
#include "rpl/filter.h"
#include "storage/cache/storage_cache_database.h"
#include "storage/file_download.h"
#include "storage/storage_account.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <crl/crl_queue.h>
#include <algorithm>
#include <ggml-backend.h>
#include <map>
#include <stdexcept>
#include <utility>
#include <whisper.h>
#include <unigram_gguf.h>

namespace Unigram::Transcription {
namespace {

// Main-thread lifecycle state; only the operation's atomic token crosses threads.
bool ShuttingDown = false;
std::vector<LocalTranscriber*> Transcribers;

crl::queue &WorkerQueue() {
	// Called on the main thread; the queue outlives pending work at shutdown.
	static auto result = base::NeverFreedPointer<crl::queue>();
	result.createIfNull();
	return *result;
}

struct CachedModel {
	// Accessed only on WorkerQueue, including inference and model release.
	std::unique_ptr<whisper_context, decltype(&whisper_free)> context{ nullptr, WhisperRuntime().free };
	std::unique_ptr<UnigramGgufContext, decltype(&unigram_gguf_free)> gguf{ nullptr, &unigram_gguf_free };
	QString path;
	std::shared_ptr<std::atomic_bool> owner;
	// Verification belongs to the file, independently of the inference context.
	// Keep at most one stamp per catalog checksum on the serial worker queue.
	// Unloading weights must not cause another full read of an unchanged file.
	// Empty or changed native stamps require a new successful checksum check.
	std::map<QByteArray, QByteArray> verifiedFiles;
	bool flashAttention = false;
};

struct InferenceOptions {
	int threads = 1;
	int quality = 1;
	bool flashAttention = false;
};

InferenceOptions CurrentOptions() {
	const auto available = std::max(1, QThread::idealThreadCount());
	const auto requested = Chats::Int(u"LocalTranscriptionThreads"_q);
	return {
		.threads = requested
			? std::clamp(requested, 1, std::min(16, available))
			: std::clamp(available - 1, 1, 6),
		.quality = Chats::Int(u"LocalTranscriptionQuality"_q),
		.flashAttention = Chats::Get(u"LocalTranscriptionFlashAttention"_q).toBool(),
	};
}

std::shared_ptr<CachedModel> ModelCache() {
	static const auto result = std::make_shared<CachedModel>();
	return result;
}

void ClearModel(CachedModel &cache) {
	cache.context.reset();
	cache.gguf.reset();
	cache.path.clear();
	cache.owner.reset();
}

void UnloadModel(std::shared_ptr<std::atomic_bool> owner) {
	if (!owner) return;
	WorkerQueue().async([cache = ModelCache(), owner = std::move(owner)] {
		// An older session's timer must not release another operation's model.
		if (cache->owner == owner) ClearModel(*cache);
	});
}

struct WorkerResult {
	QString text;
	const char *error = nullptr;
};

struct ModelReader {
	QFile &file;
	const std::atomic_bool &cancelled;
};

size_t ReadModel(void *opaque, void *buffer, size_t bytes) {
	const auto &reader = *static_cast<ModelReader*>(opaque);
	if (reader.cancelled.load()) {
		// Whisper catches loader exceptions and frees the partial context.
		throw std::runtime_error("Model loading cancelled.");
	}
	const auto result = reader.file.read(static_cast<char*>(buffer), qint64(bytes));
	return result < 0 ? size_t(0) : size_t(result);
}

int MaxSeconds(const Model &model) {
	return sizeof(void*) == 8 ? model.maxSeconds64 : model.maxSeconds32;
}

const char *Decode(
		const Core::FileLocation &location,
		const QByteArray &data,
		int maxSeconds,
		const std::atomic_bool &cancelled,
		std::vector<float> &samples) {
	auto loader = Media::FFMpegLoader(location, data, bytes::vector());
	if (!loader.open(0)) return "LocalTranscriptionAudioDecodeError";
	if (loader.duration() > maxSeconds * 1000) return "LocalTranscriptionAudioTooLong";
	const auto rate = loader.samplesFrequency();
	const auto format = loader.format();
	const auto mono = format == AL_FORMAT_MONO8 || format == AL_FORMAT_MONO16;
	const auto wide = format == AL_FORMAT_MONO16 || format == AL_FORMAT_STEREO16;
	const auto sampleSize = loader.sampleSize();
	if (rate <= 0 || sampleSize != (mono ? 1 : 2) * (wide ? 2 : 1)) {
		return "LocalTranscriptionAudioDecodeError";
	}
	AVChannelLayout inputLayout = AV_CHANNEL_LAYOUT_STEREO;
	if (mono) inputLayout = AV_CHANNEL_LAYOUT_MONO;
	AVChannelLayout outputLayout = AV_CHANNEL_LAYOUT_MONO;
	auto converter = static_cast<SwrContext*>(nullptr);
	const auto release = gsl::finally([&] { swr_free(&converter); });
	if (swr_alloc_set_opts2(&converter, &outputLayout, AV_SAMPLE_FMT_FLT, 16000,
			&inputLayout, wide ? AV_SAMPLE_FMT_S16 : AV_SAMPLE_FMT_U8, rate, 0, nullptr) < 0
		|| swr_init(converter) < 0) {
		return "LocalTranscriptionAudioDecodeError";
	}
	const auto maxSamples = size_t(maxSeconds) * 16000;
	auto idle = QElapsedTimer();
	idle.start();
	using Error = Media::AudioPlayerLoader::ReadError;
	while (!cancelled.load()) {
		const auto read = loader.readMore();
		const auto chunk = std::get_if<bytes::const_span>(&read);
		if (!chunk) {
			const auto error = std::get<Error>(read);
			if (error == Error::EndOfFile) break;
			if (error != Error::Retry || idle.elapsed() > 30000) return "LocalTranscriptionAudioDecodeError";
			continue;
		}
		if (chunk->size() % sampleSize != 0 || chunk->size() / sampleSize > 10 * rate) return "LocalTranscriptionAudioDecodeError";
		const auto frames = int(chunk->size() / sampleSize);
		const auto capacity = swr_get_out_samples(converter, frames);
		if (capacity < 0 || size_t(capacity) > maxSamples + 16000) return "LocalTranscriptionAudioTooLong";
		auto buffer = std::vector<float>(capacity);
		const auto input = reinterpret_cast<const uint8_t*>(chunk->data());
		auto output = reinterpret_cast<uint8_t*>(buffer.data());
		const auto converted = swr_convert(converter, &output, capacity, &input, frames);
		if (converted < 0) return "LocalTranscriptionAudioDecodeError";
		if (size_t(converted) > maxSamples - samples.size()) return "LocalTranscriptionAudioTooLong";
		samples.insert(samples.end(), buffer.begin(), buffer.begin() + converted);
		idle.restart();
	}
	if (cancelled.load()) return nullptr;
	auto buffer = std::array<float, 16000>();
	auto output = reinterpret_cast<uint8_t*>(buffer.data());
	const auto converted = swr_convert(converter, &output, int(buffer.size()), nullptr, 0);
	if (converted < 0) return "LocalTranscriptionAudioDecodeError";
	if (size_t(converted) > maxSamples - samples.size()) return "LocalTranscriptionAudioTooLong";
	samples.insert(samples.end(), buffer.begin(), buffer.begin() + converted);
	return samples.empty() ? "LocalTranscriptionEmptyResult" : nullptr;
}

WorkerResult Run(
		const Model &model,
		const QString &modelPath,
		const Core::FileLocation &location,
		const QByteArray &data,
		const QByteArray &language,
		const InferenceOptions &options,
		bool keepLoaded,
		const std::shared_ptr<std::atomic_bool> &cancelled,
		Fn<void(Stage)> progress) {
	const auto cache = ModelCache();
	cache->owner = cancelled;
	auto succeeded = false;
	const auto release = gsl::finally([&] {
		if (!keepLoaded || !succeeded || cancelled->load()) ClearModel(*cache);
	});
	if (cancelled->load()) return {};
	try {
		auto file = QFile(modelPath);
		if (!file.open(QIODevice::ReadOnly) || file.size() != model.size) {
			return { {}, "LocalTranscriptionModelNotInstalled" };
		}
		const auto stamp = ModelFileStamp(file);
		const auto checksum = QByteArray(model.sha256);
		const auto verified = cache->verifiedFiles.find(checksum);
		const auto alreadyVerified = !stamp.isEmpty()
			&& verified != cache->verifiedFiles.end()
			&& verified->second == stamp;
		if (cache->path != modelPath
			|| !alreadyVerified
			|| cache->flashAttention != options.flashAttention) {
			cache->context.reset();
			cache->gguf.reset();
		}
		if (!alreadyVerified) {
			cache->verifiedFiles.erase(checksum);
			progress(Stage::Verifying);
			const auto hash = HashModel(file, cancelled.get());
			if (cancelled->load()) return {};
			if (!stamp.isEmpty() && ModelFileStamp(file) != stamp) {
				return { {}, "LocalTranscriptionModelLoadError" };
			}
			if (cancelled->load()) return {};
			if (hash != model.sha256) {
				file.close();
				if (!QFile::remove(modelPath)) return { {}, "LocalTranscriptionDeleteError" };
				return { {}, "LocalTranscriptionModelChecksumMismatch" };
			}
			if (!stamp.isEmpty()) cache->verifiedFiles[checksum] = stamp;
		}
		if (!file.seek(0)) return { {}, "LocalTranscriptionModelLoadError" };
		if (language != "auto" && WhisperRuntime().lang_id(language.constData()) < 0) {
			return { {}, "LocalTranscriptionLanguageInvalid" };
		}
		progress(Stage::Decoding);
		auto samples = std::vector<float>();
		if (const auto error = Decode(location, data, MaxSeconds(model), *cancelled, samples)) {
			return { {}, error };
		}
		if (cancelled->load()) return {};
		if (model.gguf) {
			if (!cache->gguf) {
				progress(Stage::Loading);
				auto context = static_cast<UnigramGgufContext*>(nullptr);
				const auto status = unigram_gguf_create(modelPath.toUtf8().constData(), &context);
				cache->gguf.reset(context);
				if (status != UnigramGgufOk) return { {}, status == UnigramGgufNoMemory
					? "LocalTranscriptionNotEnoughMemory" : "LocalTranscriptionModelLoadError" };
				cache->path = modelPath;
				cache->flashAttention = options.flashAttention;
			}
			progress(Stage::Recognizing);
			auto result = static_cast<const char*>(nullptr);
			const auto status = unigram_gguf_run(cache->gguf.get(), samples.data(), int(samples.size()),
				language.constData(), options.threads, options.quality,
				[](void *opaque) { return static_cast<std::atomic_bool*>(opaque)->load(); },
				cancelled.get(), &result);
			if (cancelled->load() || status == UnigramGgufCancelled) return {};
			if (status != UnigramGgufOk) return { {}, status == UnigramGgufNoMemory
				? "LocalTranscriptionNotEnoughMemory" : status == UnigramGgufLanguageInvalid
				? "LocalTranscriptionLanguageInvalid" : "LocalTranscriptionNativeError" };
			const auto text = result ? QString::fromUtf8(result).trimmed() : QString();
			succeeded = !text.isEmpty();
			return text.isEmpty() ? WorkerResult{ {}, "LocalTranscriptionEmptyResult" } : WorkerResult{ text };
		}
		auto reader = ModelReader{ file, *cancelled };
		auto loader = whisper_model_loader();
		loader.context = &reader;
		loader.read = &ReadModel;
		loader.eof = [](void *context) { return static_cast<ModelReader*>(context)->file.atEnd(); };
		loader.close = [](void *context) { static_cast<ModelReader*>(context)->file.close(); };
		WhisperRuntime().log_set([](ggml_log_level, const char *, void *) {}, nullptr);
		auto contextParams = WhisperRuntime().context_default_params();
		contextParams.use_gpu = false;
		contextParams.flash_attn = options.flashAttention;
		if (!cache->context) {
			progress(Stage::Loading);
			cache->context.reset(WhisperRuntime().init_with_params(&loader, contextParams));
			cache->path = modelPath;
			cache->flashAttention = options.flashAttention;
		}
		const auto context = cache->context.get();
		if (!context) return { {}, "LocalTranscriptionModelLoadError" };
		if (cancelled->load()) return {};
		auto params = WhisperRuntime().full_default_params(options.quality == 2
			? WHISPER_SAMPLING_BEAM_SEARCH : WHISPER_SAMPLING_GREEDY);
		params.n_threads = options.threads;
		if (options.quality == 0) params.temperature_inc = 0.f;
		if (options.quality == 2) {
			params.beam_search.beam_size = 5;
			params.greedy.best_of = 5;
		}
		params.translate = false;
		params.no_context = true;
		params.no_timestamps = true;
		params.print_special = false;
		params.print_progress = false;
		params.print_realtime = false;
		params.print_timestamps = false;
		params.language = language.constData();
		params.detect_language = false;
		params.abort_callback = [](void *opaque) { return static_cast<std::atomic_bool*>(opaque)->load(); };
		params.abort_callback_user_data = cancelled.get();
		params.encoder_begin_callback = [](whisper_context *, whisper_state *, void *opaque) {
			return !static_cast<std::atomic_bool*>(opaque)->load();
		};
		params.encoder_begin_callback_user_data = cancelled.get();
		progress(Stage::Recognizing);
		if (WhisperRuntime().full(context, params, samples.data(), int(samples.size())) != 0) {
			return { {}, "LocalTranscriptionNativeError" };
		}
		auto text = QString();
		for (auto i = 0; i != WhisperRuntime().full_n_segments(context); ++i) {
			text += QString::fromUtf8(WhisperRuntime().full_get_segment_text(context, i));
		}
		text = text.trimmed();
		succeeded = !text.isEmpty();
		return text.isEmpty() ? WorkerResult{ {}, "LocalTranscriptionEmptyResult" } : WorkerResult{ text };
	} catch (const std::bad_alloc &) {
		return { {}, "LocalTranscriptionNotEnoughMemory" };
	} catch (...) {
		return { {}, "LocalTranscriptionNativeError" };
	}
}

} // namespace

bool Enabled() {
	return Chats::Int(u"TranscribeProvider"_q) == 5;
}

bool TinyAsrEnabled() {
	return Chats::Int(u"TranscribeProvider"_q) == 6;
}

void Shutdown() {
	if (std::exchange(ShuttingDown, true)) return;
	for (const auto transcriber : Transcribers) {
		transcriber->cancel();
	}
}

bool Eligible(not_null<HistoryItem*> item) {
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	return document && (document->isVoiceMessage() || document->isVideoMessage())
		&& !media->ttlSeconds() && item->isHistoryEntry() && !item->isLocal()
		&& !item->isScheduled() && !item->isAdminLogEntry();
}

LocalTranscriber::LocalTranscriber() {
	Transcribers.push_back(this);
	_unloadTimer.setSingleShot(true);
	QObject::connect(&_unloadTimer, &QTimer::timeout, this, [=] {
		scheduleModelUnload();
	});
	_downloadTimer.setSingleShot(true);
	_downloadTimer.setInterval(90 * 1000);
	QObject::connect(&_downloadTimer, &QTimer::timeout, this, [=] {
		const auto failed = base::take(_downloadFailed);
		if (failed) failed();
	});
	_progressTimer.setInterval(1000);
	QObject::connect(&_progressTimer, &QTimer::timeout, this, [=] {
		reportProgress();
	});
	Chats::Changes() | rpl::on_next([=] {
		scheduleModelUnload();
	}, _settingsLifetime);
	ModelManager::Instance().changes() | rpl::on_next([=] {
		scheduleModelUnload();
	}, _settingsLifetime);
}

LocalTranscriber::~LocalTranscriber() {
	cancel();
	Transcribers.erase(std::find(Transcribers.begin(), Transcribers.end(), this));
}

void LocalTranscriber::cancelDownload() {
	_downloadTimer.stop();
	_downloadFailed = nullptr;
	_downloadLifetime.destroy();
	if (_download) {
		_download->cancel();
		_download.reset();
	}
}

void LocalTranscriber::cancel(Fn<void()> finished) {
	const auto waitForWorker = _cachedOperation && _cachedOperation == _cancelled;
	if (_cancelled) _cancelled->store(true);
	stopProgress();
	cancelDownload();
	unloadModel();
	if (finished) {
		const auto weak = QPointer<LocalTranscriber>(this);
		if (waitForWorker) {
			WorkerQueue().async([=] {
				crl::on_main(weak, finished);
			});
		} else {
			crl::on_main(weak, std::move(finished));
		}
	}
}

void LocalTranscriber::unloadModel() {
	_unloadTimer.stop();
	_idleSince.invalidate();
	UnloadModel(base::take(_cachedOperation));
	_cachedModelId.clear();
}

void LocalTranscriber::scheduleModelUnload() {
	// Settings changes during inference take effect when the operation finishes.
	if (!_cachedOperation || !_idleSince.isValid()) return;
	const auto remaining = qint64(Chats::Int(u"LocalTranscriptionIdleTimeout"_q)) * 1000
		- _idleSince.elapsed();
	const auto &selected = SelectedModel();
	if (remaining <= 0 || !Enabled() || !Installed(selected)
		|| _cachedModelId != QLatin1String(selected.id)) {
		unloadModel();
	} else {
		_unloadTimer.start(int(remaining));
	}
}

void LocalTranscriber::updateProgress(Stage stage) {
	_stage = stage;
	reportProgress();
}

void LocalTranscriber::reportProgress() {
	if (!_progress) return;
	const auto text = [&] {
		switch (_stage) {
		case Stage::Downloading:
			return Chats::Localized({
				{ u"ru"_q, u"Скачивание аудио…"_q },
				{ u"en"_q, u"Downloading audio…"_q },
			});
		case Stage::Verifying:
			return Text("LocalTranscriptionVerifying");
		case Stage::Decoding:
			return Chats::Localized({
				{ u"ru"_q, u"Подготовка аудио…"_q },
				{ u"en"_q, u"Preparing audio…"_q },
			});
		case Stage::Loading:
			return Chats::Localized({
				{ u"ru"_q, u"Загрузка модели…"_q },
				{ u"en"_q, u"Loading model…"_q },
			});
		case Stage::Recognizing:
			return Text("LocalTranscriptionWorking");
		}
		Unexpected("Local transcription stage.");
	}();
	const auto seconds = _operationClock.elapsed() / 1000;
	_progress(text + u" · %1:%2"_q.arg(seconds / 60).arg(
		seconds % 60, 2, 10, QChar('0')));
}

void LocalTranscriber::stopProgress() {
	_progressTimer.stop();
	_progress = nullptr;
	_operationClock.invalidate();
}

void LocalTranscriber::start(
		not_null<HistoryItem*> item,
		Fn<void(Result)> done,
		Fn<void(QString)> progress) {
	if (ShuttingDown) {
		done({ {}, Text("LocalTranscriptionCancelled") });
		return;
	}
	if (!Eligible(item)) {
		done({ {}, Text("LocalTranscriptionAudioDecodeError") });
		return;
	}
	const auto &model = SelectedModel();
	const auto document = item->media()->document();
	const auto media = document->createMediaView();
	const auto location = document->location(true);
	const auto data = media->bytes();
	const auto error = !Supported(model) ? "LocalTranscriptionModelRequires64Bit"
		: !Installed(model) ? "LocalTranscriptionModelNotInstalled"
		: (document->duration() > MaxSeconds(model) * 1000
			|| document->size > 128 * 1024 * 1024
			|| data.size() > 128 * 1024 * 1024
			|| location.size > 128 * 1024 * 1024) ? "LocalTranscriptionAudioTooLong" : nullptr;
	if (error) {
		done({ {}, Text(error) });
		return;
	}
	if (_cancelled) _cancelled->store(true);
	cancelDownload();
	stopProgress();
	const auto cancelled = _cancelled = std::make_shared<std::atomic_bool>(false);
	_progress = std::move(progress);
	_operationClock.start();
	if (_progress) _progressTimer.start();
	updateProgress(Stage::Downloading);
	const auto weak = QPointer<LocalTranscriber>(this);
	const auto path = ModelPath(model);
	const auto origin = Data::FileOrigin(item->fullId());
	const auto dispatched = std::make_shared<bool>(false);
	const auto options = CurrentOptions();
	auto language = Chats::Get(u"LocalTranscriptionLanguage"_q).toString().trimmed().toLower().toUtf8();
	if (language.isEmpty()) language = "auto";
	const auto finish = [=](Result result) {
		if (cancelled->load() || *dispatched) return;
		*dispatched = true;
		cancelDownload();
		stopProgress();
		done(std::move(result));
	};
	const auto launch = [=](QByteArray data) {
		if (cancelled->load() || *dispatched) return;
		const auto location = document->location(true);
		if (data.startsWith("partial:")) data.clear();
		if (data.isEmpty() && location.isEmpty()) {
			finish({ {}, Text("LocalTranscriptionAudioDownloadError") });
			return;
		} else if (data.size() > 128 * 1024 * 1024
			|| location.size > 128 * 1024 * 1024) {
			finish({ {}, Text("LocalTranscriptionAudioTooLong") });
			return;
		}
		*dispatched = true;
		cancelDownload();
		_unloadTimer.stop();
		_idleSince.invalidate();
		_cachedOperation = cancelled;
		_cachedModelId = QString::fromLatin1(model.id);
		const auto keepLoaded = Chats::Int(u"LocalTranscriptionIdleTimeout"_q) > 0;
		const auto report = [=](Stage stage) {
			crl::on_main(weak, [=] {
				if (!cancelled->load() && _cancelled == cancelled) {
					updateProgress(stage);
				}
			});
		};
		WorkerQueue().async([=] {
			const auto result = Run(
				model,
				path,
				location,
				data,
				language,
				options,
				keepLoaded,
				cancelled,
				report);
			crl::on_main(weak, [=] {
				if (!cancelled->load()) {
					stopProgress();
					if (result.error) {
						unloadModel();
					} else {
						_idleSince.start();
						scheduleModelUnload();
					}
					done({ result.text, result.error ? Text(result.error) : QString() });
				}
			});
		});
	};
	const auto download = [=] {
		if (cancelled->load() || *dispatched) return;
		// Playback may have completed a transfer while we were reading the cache.
		const auto available = media->bytes();
		if ((!available.isEmpty() && !available.startsWith("partial:"))
			|| !document->location(true).isEmpty()) {
			launch(available);
			return;
		}
		_download = document->createMemoryLoader(origin);
		if (!_download) {
			finish({ {}, Text("LocalTranscriptionAudioDownloadError") });
			return;
		}
		_download->updates(
		) | rpl::on_next_error_done([=] {
			if (!cancelled->load() && !*dispatched) {
				_downloadTimer.start();
			}
		}, [=](FileLoader::Error) {
			crl::on_main(weak, [=] {
				finish({ {}, Text("LocalTranscriptionAudioDownloadError") });
			});
		}, [=] {
			const auto bytes = _download->bytes();
			crl::on_main(weak, [=] { launch(bytes); });
		}, _downloadLifetime);
		_download->start();
	};
	if ((!data.isEmpty() && !data.startsWith("partial:")) || !location.isEmpty()) {
		launch(data);
	} else {
		_downloadFailed = [=] {
			finish({ {}, Text("LocalTranscriptionAudioDownloadError") });
		};
		_downloadTimer.start();
		document->owner().cache().get(document->cacheKey(), [=](QByteArray &&data) {
			crl::on_main(weak, [=, data = std::move(data)] {
				if (!data.isEmpty() && !data.startsWith("partial:")) {
					launch(data);
				} else {
					download();
				}
			});
		});
	}
}

} // namespace Unigram::Transcription
