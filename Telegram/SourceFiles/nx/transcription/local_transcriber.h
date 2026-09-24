#pragma once

#include "rpl/lifetime.h"

#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTimer>
#include <atomic>

class HistoryItem;

namespace Nx::Transcription {

[[nodiscard]] bool Enabled();
[[nodiscard]] bool GpuBuilt();
[[nodiscard]] bool Eligible(not_null<HistoryItem*> item);
void Shutdown();

struct Result {
	QString text;
	QString error;
};

class LocalTranscriber final : public QObject {
public:
	LocalTranscriber();
	~LocalTranscriber() override;
	void start(not_null<HistoryItem*> item, Fn<void(Result)> done);
	void cancel(Fn<void()> finished = {});

private:
	void scheduleModelUnload();
	void unloadModel();

	std::shared_ptr<std::atomic_bool> _cancelled;
	std::shared_ptr<std::atomic_bool> _cachedOperation;
	QString _cachedModelId;
	QElapsedTimer _idleSince;
	QTimer _unloadTimer;
	rpl::lifetime _downloadLifetime;
	rpl::lifetime _settingsLifetime;

};

} // namespace Nx::Transcription
