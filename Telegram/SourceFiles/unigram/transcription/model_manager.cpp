#include "unigram/transcription/model_manager.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "core/utils.h"
#include "unigram/network_gateway.h"
#include "unigram/settings/chat_settings.h"
#include "settings.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QStorageInfo>
#include <QtCore/QLocale>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtNetwork/QNetworkReply>
#include <algorithm>
#include <array>
#include <cstring>

#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#elif defined(Q_OS_UNIX)
#include <sys/stat.h>
#endif

namespace Unigram::Transcription {
namespace {

QString ModelsDirectory() {
	return cWorkingDir() + u"tdata/unigram-transcription/models/"_q;
}

QString PartialPath(const Model &model) {
	return ModelPath(model) + u".part"_q;
}

bool AllowedUrl(const QUrl &url) {
	const auto host = url.host();
	return url.isValid()
		&& url.scheme() == u"https"_q
		&& url.port(443) == 443
		&& url.userInfo().isEmpty()
		&& (host == u"huggingface.co"_q
			|| host.endsWith(u".huggingface.co"_q)
			|| host.endsWith(u".hf.co"_q));
}

bool ExpectedRange(const QByteArray &header, qint64 offset, qint64 total) {
	const auto match = QRegularExpression(u"^bytes ([0-9]+)-([0-9]+)/([0-9]+)$"_q)
		.match(QString::fromLatin1(header));
	return match.hasMatch()
		&& match.captured(1).toLongLong() == offset
		&& match.captured(2).toLongLong() == total - 1
		&& match.captured(3).toLongLong() == total;
}

QString Size(qint64 bytes) {
	return QLocale().formattedDataSize(bytes, 1);
}

QString Duration(qint64 seconds) {
	return u"%1:%2:%3"_q
		.arg(seconds / 3600)
		.arg(seconds / 60 % 60, 2, 10, QChar('0'))
		.arg(seconds % 60, 2, 10, QChar('0'));
}

} // namespace

QString Text(const char *key) {
	const auto name = QString::fromLatin1(key);
	if (name == u"LocalTranscriptionModelLargeV3TurboDescription"_q) {
		return Chats::Localized({
			{ u"ru"_q, u"Прежний движок Whisper на CPU, с Flash Attention и тщательным режимом. Требуется 64-битное устройство; аудио до 5 минут."_q },
			{ u"en"_q, u"Original Whisper engine on CPU, with Flash Attention and Thorough mode. Requires a 64-bit device; audio up to 5 minutes."_q },
		});
	}
	return Chats::Localized(Labels()[name].toObject());
}

const Model &SelectedModel() {
	const auto id = Chats::Get(u"LocalTranscriptionModel"_q).toString();
	for (const auto &model : kModels) {
		if (id == QLatin1String(model.id)) return model;
	}
	return kModels[1];
}

const Model &RecommendedModel() {
	return *(sizeof(void*) == 8 ? kRecommended64 : kRecommended32);
}

QString ModelName(const Model &model) {
	const auto name = QString::fromLatin1(model.name);
	return (&model == &RecommendedModel())
		? name + u" · "_q + Text("LocalTranscriptionRecommended")
		: name;
}

std::vector<const Model*> ModelChoices() {
	auto result = std::vector<const Model*>();
	if constexpr (sizeof(void*) == 8) {
		result.assign(kChoices64.begin(), kChoices64.end());
	} else {
		result.assign(kChoices32.begin(), kChoices32.end());
	}
	return result;
}

std::vector<const Model*> OtherModels() {
	const auto choices = ModelChoices();
	const auto selected = &SelectedModel();
	auto &manager = ModelManager::Instance();
	auto result = std::vector<const Model*>();
	for (const auto &model : kModels) {
		if (std::find(choices.begin(), choices.end(), &model) == choices.end()
			&& (&model == selected || Installed(model) || manager.busy(model)
				|| QFileInfo(PartialPath(model)).size() > 0)) {
			result.push_back(&model);
		}
	}
	return result;
}

QString ModelPath(const Model &model) {
	return ModelsDirectory() + QString::fromLatin1(model.file);
}

bool Supported(const Model &model) {
	return !model.requires64Bit || sizeof(void*) == 8;
}

bool Installed(const Model &model) {
	const auto info = QFileInfo(ModelPath(model));
	return info.isFile() && info.size() == model.size;
}

QByteArray ModelFileStamp(const QFile &file) {
	if (!file.isOpen() || file.isSequential()) return {};
	const auto descriptor = file.handle();
	if (descriptor < 0) return {};
	auto stamp = std::array<quint64, 7>();
#if defined(Q_OS_WIN) && (_WIN32_WINNT >= 0x0602)
	const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(descriptor));
	auto identity = FILE_ID_INFO();
	auto basic = FILE_BASIC_INFO();
	auto standard = FILE_STANDARD_INFO();
	if (handle == INVALID_HANDLE_VALUE
		|| !GetFileInformationByHandleEx(handle, FileIdInfo, &identity, sizeof(identity))
		|| !GetFileInformationByHandleEx(handle, FileBasicInfo, &basic, sizeof(basic))
		|| !GetFileInformationByHandleEx(handle, FileStandardInfo, &standard, sizeof(standard))
		|| standard.Directory || standard.DeletePending) {
		return {};
	}
	stamp[0] = identity.VolumeSerialNumber;
	std::memcpy(stamp.data() + 1, identity.FileId.Identifier, sizeof(identity.FileId));
	stamp[3] = quint64(standard.EndOfFile.QuadPart);
	stamp[4] = quint64(basic.LastWriteTime.QuadPart);
	stamp[5] = quint64(basic.ChangeTime.QuadPart);
	stamp[6] = quint64(basic.CreationTime.QuadPart);
#elif defined(Q_OS_UNIX)
	struct stat info = {};
	if (::fstat(descriptor, &info) != 0 || !S_ISREG(info.st_mode)) return {};
	stamp[0] = quint64(info.st_dev);
	stamp[1] = quint64(info.st_ino);
	stamp[2] = quint64(info.st_size);
#ifdef Q_OS_MAC
	stamp[3] = quint64(info.st_mtimespec.tv_sec);
	stamp[4] = quint64(info.st_mtimespec.tv_nsec);
	stamp[5] = quint64(info.st_ctimespec.tv_sec);
	stamp[6] = quint64(info.st_ctimespec.tv_nsec);
#else
	stamp[3] = quint64(info.st_mtim.tv_sec);
	stamp[4] = quint64(info.st_mtim.tv_nsec);
	stamp[5] = quint64(info.st_ctim.tv_sec);
	stamp[6] = quint64(info.st_ctim.tv_nsec);
#endif
#else
	return {};
#endif
	return QByteArray(reinterpret_cast<const char*>(stamp.data()), sizeof(stamp));
}

QByteArray HashModel(QFile &file, const std::atomic_bool *cancelled) {
	auto hash = QCryptographicHash(QCryptographicHash::Sha256);
	while (!file.atEnd()) {
		if (cancelled && cancelled->load()) return {};
		const auto bytes = file.read(128 * 1024);
		if (bytes.isEmpty()) return {};
		hash.addData(bytes);
	}
	return hash.result().toHex();
}

ModelManager &ModelManager::Instance() {
	static auto instance = ModelManager();
	return instance;
}

ModelManager::ModelManager() {
	_progressTimer.setInterval(500);
	QObject::connect(&_progressTimer, &QTimer::timeout, this, [=] {
		_changes.fire({});
	});
	_timeout.setSingleShot(true);
	QObject::connect(&_timeout, &QTimer::timeout, this, [=] {
		_error = Text("LocalTranscriptionDownloadError");
		if (_reply) _reply->abort();
	});
}

ModelManager::~ModelManager() {
	if (_reply) {
		QObject::disconnect(_reply, nullptr, this, nullptr);
		_reply->abort();
	}
}

bool ModelManager::busy(const Model &model) const {
	return _model == &model;
}

QString ModelManager::status(const Model &model) const {
	if (!Supported(model)) return Text("LocalTranscriptionModelRequires64Bit");
	if (busy(model)) {
		return Text(_cancelled ? "LocalTranscriptionPausing"
			: _verifying ? "LocalTranscriptionVerifying"
			: !_downloadClock.isValid() ? "LocalTranscriptionConnecting"
			: _downloadClock.elapsed() - _lastDataAt >= 5000 ? "LocalTranscriptionWaitingForData"
			: "LocalTranscriptionDownloading");
	}
	if (Installed(model)) {
		return Text(&SelectedModel() == &model
			? "LocalTranscriptionInstalledSelected"
			: "LocalTranscriptionInstalledTapToSelect");
	}
	return Text(QFileInfo(PartialPath(model)).size() > 0
		? "LocalTranscriptionPaused" : "LocalTranscriptionTapToDownload");
}

qint64 ModelManager::downloadedBytes(const Model &model) const {
	return std::clamp(busy(model) ? _downloadedBytes
		: Installed(model) ? qint64(model.size)
		: QFileInfo(PartialPath(model)).size(), qint64(0), qint64(model.size));
}

QString ModelManager::downloadDetails(const Model &model) const {
	const auto bytes = downloadedBytes(model);
	auto text = Text("LocalTranscriptionDownloaded") + u": "_q
		+ Size(bytes) + u" / "_q + Size(model.size)
		+ u" · %1%"_q.arg(bytes * 100 / model.size);
	if (busy(model) && !_cancelled && !_verifying && _downloadClock.isValid()) {
		const auto elapsed = _downloadClock.elapsed();
		if (elapsed - _lastDataAt >= 5000) return text;
		const auto speed = elapsed >= 1000
			? std::max(qint64(0), bytes - _initialBytes) * 1000 / elapsed : 0;
		if (!speed) return text + '\n' + Text("LocalTranscriptionEstimating");
		const auto remaining = (model.size - bytes + speed - 1) / speed;
		text += '\n' + Text("LocalTranscriptionDownloadSpeed") + u": "_q
			+ Size(speed) + Text("LocalTranscriptionPerSecond")
			+ '\n' + Text("LocalTranscriptionTimeRemaining") + u": "_q + Duration(remaining);
	}
	return text;
}

rpl::producer<> ModelManager::changes() const {
	return _changes.events();
}

rpl::producer<QString> ModelManager::errors() const {
	return _errors.events();
}

void ModelManager::select(const Model &model) {
	if (Supported(model) && Installed(model)
		&& Chats::Set(u"LocalTranscriptionModel"_q, QString::fromLatin1(model.id))) {
		_changes.fire({});
	}
}

void ModelManager::download(const Model &model) {
	if (_model) {
		_errors.fire(Text("LocalTranscriptionAnotherDownloadActive"));
		return;
	} else if (!Supported(model)) {
		_errors.fire(Text("LocalTranscriptionModelRequires64Bit"));
		return;
	} else if (Installed(model)) {
		return;
	}
	if (!QDir().mkpath(ModelsDirectory())) {
		_errors.fire(Text("LocalTranscriptionModelDirectoryError"));
		return;
	}
	_model = &model;
	_downloadClock.invalidate();
	_progressTimer.start();
	_timeout.start(60 * 60 * 1000);
	_cancelled = _deleteRequested = _verifying = false;
	_error.clear();
	_partial.setFileName(PartialPath(model));
	_offset = QFileInfo(_partial).size();
	if (_offset > model.size) {
		if (!_partial.remove()) {
			finish(Text("LocalTranscriptionDeleteError"));
			return;
		}
		_offset = 0;
	}
	_downloadedBytes = _offset;
	if (QStorageInfo(ModelsDirectory()).bytesAvailable() < model.size - _offset + 8 * 1024 * 1024) {
		finish(Text("LocalTranscriptionNotEnoughSpace"));
		return;
	}
	if (_offset == model.size) {
		verify();
		return;
	}
	request(QUrl(QString::fromLatin1(model.url) + u"?download=true"_q), 0);
}

bool ModelManager::route(const QUrl &url) {
	const auto &settings = Core::App().settings().proxy();
	auto proxy = QNetworkProxy(QNetworkProxy::NoProxy);
	if (settings.isSystem()) {
		const auto proxies = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
		if (proxies.empty()) return false;
		proxy = proxies.front();
	} else if (settings.isEnabled()) {
		const auto selected = settings.selected();
		using Type = MTP::ProxyData::Type;
		if (selected.type != Type::Socks5 && selected.type != Type::Http) return false;
		proxy = MTP::ToNetworkProxy(selected);
	} else if (!settings.isDisabled()) {
		return false;
	}
	if (proxy.type() != QNetworkProxy::NoProxy
		&& proxy.type() != QNetworkProxy::Socks5Proxy
		&& proxy.type() != QNetworkProxy::HttpProxy) {
		return false;
	}
	auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kModelDownload);
	policy.enabled = policy.selected = policy.userAction = true;
	policy.consent = policy.previewShown = policy.integrityVerified = true;
	policy.proxyOnly = settings.isEnabled();
	policy.route = proxy.type() == QNetworkProxy::NoProxy ? "direct" : "proxy";
	if (!NetworkGateway::Evaluate(policy).allowed()) return false;
	_network.setProxy(proxy);
	return true;
}

void ModelManager::request(const QUrl &url, int redirects) {
	if (redirects > 5 || !AllowedUrl(url)) {
		finish(Text("LocalTranscriptionDownloadError"));
		return;
	} else if (!route(url)) {
		finish(Text("LocalTranscriptionProxyError"));
		return;
	}
	auto request = QNetworkRequest(url);
	request.setTransferTimeout(60000);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
	request.setRawHeader("Accept", "application/octet-stream");
	request.setRawHeader("Accept-Encoding", "identity");
	if (_offset > 0) request.setRawHeader("Range", "bytes=" + QByteArray::number(_offset) + "-");
	_headersChecked = false;
	_reply = _network.get(request);
	_reply->setReadBufferSize(128 * 1024);
	QObject::connect(_reply, &QNetworkReply::readyRead, this, [=] { consume(); });
	QObject::connect(_reply, &QNetworkReply::finished, this, [=] { finished(redirects); });
	_changes.fire({});
}

void ModelManager::consume() {
	if (!_reply || _cancelled || !_error.isEmpty()) return;
	const auto status = _reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	if (status != 200 && status != 206) {
		_reply->readAll();
		return;
	}
	if (!_headersChecked) {
		_headersChecked = true;
		if (status == 206 && !ExpectedRange(_reply->rawHeader("Content-Range"), _offset, _model->size)) {
			_deleteRequested = true;
			_error = Text("LocalTranscriptionModelSizeMismatch");
		} else {
			if (status == 200) _offset = 0;
			const auto length = _reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
			if (length > _model->size - _offset) {
				_deleteRequested = true;
				_error = Text("LocalTranscriptionModelSizeMismatch");
			} else if (!_partial.open(QIODevice::WriteOnly | (_offset ? QIODevice::Append : QIODevice::Truncate))) {
				_error = Text("LocalTranscriptionNotEnoughSpace");
			} else {
				_initialBytes = _downloadedBytes = _offset;
				_lastDataAt = 0;
				_downloadClock.start();
			}
		}
	}
	if (_error.isEmpty()) {
		const auto bytes = _reply->readAll();
		if (bytes.size() > _model->size - _partial.size()) {
			_deleteRequested = true;
			_error = Text("LocalTranscriptionModelSizeMismatch");
		} else if (_partial.write(bytes) != bytes.size()) {
			_error = Text("LocalTranscriptionNotEnoughSpace");
		} else if (!bytes.isEmpty()) {
			_downloadedBytes += bytes.size();
			_lastDataAt = _downloadClock.elapsed();
		}
	}
	if (!_error.isEmpty()) _reply->abort();
}

void ModelManager::finished(int redirects) {
	consume();
	const auto reply = _reply.data();
	if (!reply) return;
	_reply = nullptr;
	const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const auto target = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
	const auto redirected = reply->url().resolved(target);
	const auto failed = reply->error() != QNetworkReply::NoError;
	reply->deleteLater();
	_partial.close();
	if (_cancelled) {
		finish();
	} else if (!_error.isEmpty()) {
		finish(_error);
	} else if (status >= 300 && status < 400 && !target.isEmpty()) {
		request(redirected, redirects + 1);
	} else if (failed || (status != 200 && status != 206)
		|| QFileInfo(_partial).size() != _model->size) {
		finish(Text("LocalTranscriptionDownloadError"));
	} else {
		verify();
	}
}

void ModelManager::verify() {
	_timeout.stop();
	_verifying = true;
	_changes.fire({});
	const auto model = _model;
	const auto path = _partial.fileName();
	const auto weak = QPointer<ModelManager>(this);
	crl::async([=] {
		auto file = QFile(path);
		const auto valid = file.open(QIODevice::ReadOnly)
			&& file.size() == model->size && HashModel(file) == model->sha256;
		file.close();
		crl::on_main(weak, [=] {
			if (_cancelled) {
				finish();
			} else if (!valid) {
				_deleteRequested = true;
				finish(Text("LocalTranscriptionModelChecksumMismatch"));
			} else if (!QFile::rename(path, ModelPath(*model))) {
				finish(Text("LocalTranscriptionModelLoadError"));
			} else {
				if (!Installed(SelectedModel())) select(*model);
				finish();
			}
		});
	});
}

void ModelManager::pause(const Model &model) {
	if (!busy(model)) return;
	_cancelled = true;
	if (_reply) _reply->abort();
	_changes.fire({});
}

void ModelManager::remove(const Model &model) {
	if (busy(model)) {
		_deleteRequested = true;
		pause(model);
		return;
	}
	auto failed = false;
	for (const auto &path : { ModelPath(model), PartialPath(model) }) {
		if (QFile::exists(path) && !QFile::remove(path)) failed = true;
	}
	if (failed) _errors.fire(Text("LocalTranscriptionDeleteError"));
	_changes.fire({});
}

void ModelManager::finish(const QString &error) {
	_timeout.stop();
	_progressTimer.stop();
	_partial.close();
	auto report = error;
	if (_deleteRequested && _partial.exists() && !_partial.remove()) {
		report = Text("LocalTranscriptionDeleteError");
	}
	_model = nullptr;
	_verifying = false;
	_changes.fire({});
	if (!report.isEmpty()) _errors.fire_copy(report);
}

} // namespace Unigram::Transcription
