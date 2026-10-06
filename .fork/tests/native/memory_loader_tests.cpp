#include "storage/file_download.h"
#include "storage/cache/storage_cache_types.h"
#include <QtCore/QCoreApplication>
#include <cstdio>

namespace {
class MemoryLoader final : public FileLoader {
public:
	MemoryLoader(int64 size, int64 limit)
	: FileLoader(
		reinterpret_cast<Main::Session*>(this),
		QString(), size, size, AudioFileLocation,
		LoadToCacheAsWell, LoadFromCloudOrLocal, false, 0, limit) {
		_finished = true;
	}

private:
	Storage::Cache::Key cacheKey() const override { return {}; }
	std::optional<MediaKey> fileLocationKey() const override { return {}; }
	void cancelHook() override { }
	void startLoading() override { }
};
}

int main(int argc, char **argv) {
	QCoreApplication app(argc, argv);
	const auto large = 11LL * 1024 * 1024;
	MemoryLoader transcription(large, 128LL * 1024 * 1024);
	MemoryLoader ordinary(1024, Storage::kMaxFileInMemory);
	if (!transcription.fileName().isEmpty()
		|| transcription.fullSize() != large
		|| !ordinary.fileName().isEmpty()) {
		return 1;
	}
	std::puts("production memory-only loader accepts an 11 MiB transcription");
}
