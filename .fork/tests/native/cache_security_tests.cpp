#include "storage/cache/storage_cache_database_object.h"
#include "storage/cache/storage_cache_authentication.h"
#include "storage/storage_encrypted_file.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDirIterator>
#include <QtCore/QTemporaryDir>
#include <xxhash.h>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>

namespace {
using namespace Storage;
using namespace Storage::Cache;
using namespace Storage::Cache::details;

void Check(bool condition, const char *name) {
	if (!condition) { std::fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
}

EncryptionKey Secret() {
	return EncryptionKey(bytes::make_vector(bytes::make_span(QByteArray(64, 'K'))));
}

Settings TestSettings() {
	auto settings = Settings();
	settings.trackEstimatedTime = false;
	settings.totalSizeLimit = 0;
	settings.totalTimeLimit = 0;
	settings.compactAfterExcess = 0;
	return settings;
}

void Open(DatabaseObject &database) {
	auto called = false;
	database.open(Secret(), [&](Error error) {
		Check(error.type == Error::Type::None, "cache opens"); called = true;
	});
	Check(called, "open callback");
}

void Put(DatabaseObject &database, Key key, QByteArray value) {
	auto called = false;
	database.put(key, TaggedValue(std::move(value), 7), [&](Error error) {
		Check(error.type == Error::Type::None, "cache stores"); called = true;
	});
	Check(called, "put callback");
}

QByteArray Get(DatabaseObject &database, Key key) {
	auto result = QByteArray();
	database.get(key, [&](TaggedValue &&value) { result = std::move(value.bytes); });
	return result;
}

QString FindFile(const QString &root, bool binlog) {
	if (binlog) {
		const auto base = ComputeBasePath(root);
		const auto version = ReadVersionValue(base);
		return base + QString::number(version ? *version : 0) + "/binlog";
	}
	QDirIterator files(root, QDir::Files, QDirIterator::Subdirectories);
	while (files.hasNext()) {
		const auto path = files.next();
		const auto name = files.fileName();
		if (binlog ? name == QString("binlog") : name.size() == 12) return path;
	}
	Check(false, "cache physical file exists");
	return {};
}

QByteArray Snapshot(const QString &path) {
	QFile file(path);
	Check(file.open(QIODevice::ReadOnly), "snapshot opens");
	return file.readAll();
}

void PayloadTests() {
	std::unordered_map<uint32, uint64> seen;
	auto a = QByteArray(64, '\0'), b = a;
	auto collision = false;
	for (auto i = uint32(0); i < 1000000; ++i) {
		const auto candidate = (uint64(i) << 32) | uint32(i * i);
		std::memcpy(a.data(), &candidate, sizeof(candidate));
		const auto checksum = XXH32(a.constData(), a.size(), 0);
		const auto [it, added] = seen.emplace(checksum, candidate);
		if (!added) {
			std::memcpy(b.data(), &it->second, sizeof(it->second));
			collision = true; break;
		}
	}
	Check(collision && a != b && XXH32(a.constData(), a.size(), 0) == XXH32(b.constData(), b.size(), 0), "different same-checksum payloads");
	QTemporaryDir directory;
	DatabaseObject database({}, directory.path(), TestSettings());
	Open(database);
	const auto key = Key{ 111, 222 };
	Put(database, key, a);
	Check(Get(database, key) == a, "legitimate cached payload");
	const auto path = FindFile(directory.path(), false);
	QFile file(path);
	Check(file.open(QIODevice::ReadWrite), "tamper file opens");
	const auto offset = 4 + 112 + 40;
	Check(file.seek(offset), "tamper seek");
	auto ciphertext = file.read(a.size());
	Check(ciphertext.size() == a.size(), "ciphertext payload size");
	for (auto i = 0; i < a.size(); ++i) ciphertext[i] = ciphertext[i] ^ a[i] ^ b[i];
	Check(file.seek(offset) && file.write(ciphertext) == ciphertext.size(), "known-plaintext CTR substitution");
	file.close();
	Check(Get(database, key).isEmpty(), "same-checksum substitution rejected before use");
	Put(database, key, a);
	database.copyIfEmpty(key, { 333, 444 }, [&](Error error) { Check(error.type == Error::Type::None, "copy succeeds"); });
	database.moveIfEmpty(key, { 555, 666 }, [&](Error error) { Check(error.type == Error::Type::None, "move succeeds"); });
	Check(Get(database, { 333, 444 }) == a && Get(database, { 555, 666 }) == a && Get(database, key).isEmpty(), "copy and move rebind authentication");
	const auto secret = QByteArray(64, 'K');
	const auto blob = SealCacheValue(secret, 111, 222, 7, a);
	Check(!OpenCacheValue(secret, 333, 444, 7, blob), "different logical cache key rejected");
	Check(!OpenCacheValue(secret, 111, 222, 8, blob), "different tag rejected");
	Check(!OpenCacheValue(QByteArray(64, 'L'), 111, 222, 7, blob), "different profile key rejected");
	Check(!OpenCacheValue(secret, 111, 222, 7, a), "legacy unauthenticated payload rejected");
}

void BinlogTest(int damage, bool trackTime = false) {
	QTemporaryDir directory;
	auto settings = TestSettings();
	settings.trackEstimatedTime = trackTime;
	DatabaseObject database({}, directory.path(), settings);
	Open(database);
	Put(database, { 77, 88 }, QByteArray("known cached value"));
	database.close(nullptr);
	const auto oldPath = FindFile(directory.path(), true);
	const auto old = Snapshot(oldPath);
	if (damage > 0) {
		QFile file(oldPath);
		Check(file.open(QIODevice::WriteOnly | QIODevice::Append), "ciphertext tail opens");
		Check(file.write(QByteArray(damage, 'x')) == damage, "append incomplete ciphertext block");
	} else if (damage == -1) {
		File file;
		Check(file.open(oldPath, File::Mode::ReadAppend, Secret()) == File::Result::Success, "binlog mutation opens");
		Check(file.seek(sizeof(BasicHeader)), "seek record");
		auto invalid = bytes::vector(16, bytes::type(0xFE));
		Check(file.write(invalid), "invalid record type written");
	} else if (damage == -2) {
		QFile file(oldPath);
		Check(file.open(QIODevice::ReadWrite) && file.resize(old.size() - 16), "aligned incomplete record");
	} else if (damage == -3) {
		QFile file(oldPath);
		const auto size = trackTime ? sizeof(StoreWithTime) : sizeof(Store);
		Check(file.open(QIODevice::ReadWrite) && file.resize(old.size() - size), "complete final record removed");
	}
	Open(database);
	const auto path = FindFile(directory.path(), true);
	const auto now = Snapshot(path);
	if (damage) {
		Check(now.mid(4, 64) != old.mid(4, 64), "damaged or truncated binlog uses fresh CTR salt");
		Check(Get(database, { 77, 88 }).isEmpty(), "damaged cache metadata discarded");
		Put(database, { 99, 100 }, QByteArray("replacement cached value"));
		Check(Get(database, { 99, 100 }) == QByteArray("replacement cached value"), "recovered cache accepts legitimate writes");
	} else {
		Check(path == oldPath && now.mid(4, 64) != old.mid(4, 64), "healthy reopen also rotates CTR salt");
		Check(Get(database, { 77, 88 }) == QByteArray("known cached value"), "healthy reopen preserves entries");
	}
	database.close(nullptr);
}
}

int main(int argc, char **argv) {
	QCoreApplication app(argc, argv);
	PayloadTests();
	for (auto damage = -3; damage <= 15; ++damage) BinlogTest(damage);
	BinlogTest(-3, true);
	BinlogTest(0, true);
	std::puts("cache authentication and fresh-salt recovery passed");
}
