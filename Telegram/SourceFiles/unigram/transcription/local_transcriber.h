#pragma once

#include "rpl/lifetime.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <atomic>

class HistoryItem;
class FileLoader;

namespace Unigram::Transcription {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool TinyAsrEnabled();
[[nodiscard]] bool Eligible(not_null<HistoryItem*> item);
void Shutdown();

struct Result {
	QString text;
	QString error;
};

enum class Stage {
	Downloading,
	Verifying,
	Decoding,
	Loading,
	Recognizing,
};

class LocalTranscriber final : public QObject {
public:
	LocalTranscriber();
	~LocalTranscriber() override;
	void start(
		not_null<HistoryItem*> item,
		Fn<void(Result)> done,
		Fn<void(QString)> progress = {});
	void cancel(Fn<void()> finished = {});

private:
	void cancelDownload();
	void scheduleModelUnload();
	void unloadModel();
	void updateProgress(Stage stage);
	void reportProgress();
	void stopProgress();

	std::shared_ptr<std::atomic_bool> _cancelled;
	std::shared_ptr<std::atomic_bool> _cachedOperation;
	QString _cachedModelId;
	QElapsedTimer _idleSince;
	QTimer _unloadTimer;
	QTimer _downloadTimer;
	QTimer _progressTimer;
	QElapsedTimer _operationClock;
	Stage _stage = Stage::Downloading;
	Fn<void()> _downloadFailed;
	Fn<void(QString)> _progress;
	std::unique_ptr<FileLoader> _download;
	rpl::lifetime _downloadLifetime;
	rpl::lifetime _settingsLifetime;

};

} // namespace Unigram::Transcription
