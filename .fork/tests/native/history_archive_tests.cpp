#include "unigram/history/history_archive.h"
#include <cstdio>
#include <cstdlib>

namespace {

void Check(bool value, const char *message) {
	if (!value) {
		std::fprintf(stderr, "FAILED: %s\n", message);
		std::exit(1);
	}
}

} // namespace

int main() {
	using namespace Unigram::History;
	Check(!SaveDeleted(false, 0, false), "capture must require opt-in");
	Check(SaveDeleted(true, 0, true), "all mode includes own messages");
	Check(SaveDeleted(true, 1, false), "incoming mode includes other people's messages");
	Check(!SaveDeleted(true, 1, true), "incoming mode excludes own messages");
	Check(!SaveDeleted(true, 2, false), "unknown mode does not enable capture");
	constexpr auto now = qint64(1800000000);
	auto records = std::vector<Record>();
	auto deleted = Record{ .kind = 1, .peer = 100, .message = 7, .topic = 42,
		.savedAt = now, .text = u"deleted"_q, .payload = "payload" };
	Add(records, deleted);
	Add(records, deleted);
	deleted.peer = 200;
	Add(records, deleted);
	auto revision = deleted;
	revision.kind = 2;
	Add(records, revision);
	Add(records, revision);
	revision.text = u"version two"_q;
	Add(records, revision);
	auto bookmark = deleted;
	bookmark.kind = 3;
	bookmark.savedAt = 1;
	Add(records, bookmark);
	Check(records.size() == 5, "deduplication and peer isolation");
	const auto bytes = Serialize(records, 123);
	auto restored = std::vector<Record>();
	Check(Deserialize(bytes, 123, restored), "restart roundtrip");
	Check(restored[0].topic == 42 && restored[0].payload == "payload", "topic and media snapshot");
	Check(!Deserialize(bytes, 124, restored), "account mismatch");
	Check(!Deserialize(bytes.left(bytes.size() - 1), 123, restored), "truncated archive");
	Check(!Deserialize("{}", 123, restored), "unknown version");
	Check(Prune(restored, now + 31 * 86400, 30, 123), "retention succeeds");
	Check(restored.size() == 1 && restored[0].kind == 3, "bookmarks outlive history retention");
	for (auto i = 1; i <= kMaxRecords + 5; ++i) {
		deleted.message = i;
		restored.push_back(deleted);
	}
	Check(Prune(restored, now, 30, 123), "record quota succeeds");
	Check(restored.size() == kMaxRecords && restored[0].kind == 3, "quota preserves bookmarks");
	Check(restored[1].message == 7, "oldest history evicted first");
	Check(Deserialize(Serialize(restored, 123), 123, records), "quota roundtrip");
	auto large = std::vector<Record>();
	deleted.payload = QByteArray(kMaxMessageBytes, 'x');
	for (auto i = 1; i <= 70; ++i) {
		deleted.message = i;
		Add(large, deleted);
	}
	Check(Prune(large, now, 30, 123), "byte quota succeeds");
	Check(Serialize(large, 123).size() <= kDefaultBytes && large.size() < 70, "default byte quota drops oldest history");
	auto custom = std::vector<Record>();
	for (auto i = 1; i <= 20; ++i) {
		deleted.message = i;
		Add(custom, deleted);
	}
	Check(Prune(custom, now, 30, 123, 8 * 1024 * 1024), "custom budget succeeds");
	Check(custom.size() == 20, "larger custom budget retains messages");
	Check(Deserialize(Serialize(custom, 123), 123, records), "custom budget restart");
	Check(Prune(records, now, 30, 123, 1024 * 1024), "budget shrinks after restart");
	Check(records.size() == 2 && records.front().message == 19, "shrinking budget drops oldest messages");
	Check(Serialize(records, 123).size() < 1024 * 1024, "custom byte quota");
	Check(!Prune(records, now, 30, 123, 0), "invalid budget rejected");
	auto bookmarks = std::vector<Record>(kMaxRecords + 1, bookmark);
	Check(!Prune(bookmarks, now, 30, 123), "full bookmark quota rejects writes");
	std::puts("Unigram history: restart, owner isolation, malformed records, deduplication, retention and quotas passed");
}
