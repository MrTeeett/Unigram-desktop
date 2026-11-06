#include "unigram/profile/device_profile.h"
#include "storage/details/storage_file_utilities.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QMap>
#include <QtCore/QDir>
#include <QtCore/QTemporaryDir>
#include <QtCore/QFile>
#include <openssl/crypto.h>
#include <cstdio>
#include <cstdlib>

namespace Unigram::Secrets {
QMap<QString, QByteArray> Vault;
Value::Value(QByteArray bytes) : _bytes(std::move(bytes)) { }
Value::Value(Value &&other) noexcept : _bytes(std::move(other._bytes)) { }
Value &Value::operator=(Value &&other) noexcept { clear(); _bytes = std::move(other._bytes); return *this; }
Value::~Value() { clear(); }
void Value::clear() noexcept { if (!_bytes.isEmpty()) OPENSSL_cleanse(_bytes.data(), _bytes.size()); _bytes.clear(); }
bool Value::empty() const { return _bytes.isEmpty(); }
const QByteArray &Value::bytes() const { return _bytes; }
bool IsValidScope(Slot, const QString &scope) { return scope.size() == 32; }
ReadResult Read(Slot, const QString &scope) { return Vault.contains(scope) ? ReadResult{ Status::Success, Value(Vault[scope]) } : ReadResult{ Status::Missing, {} }; }
Status Write(Slot, Value value, const QString &scope) { Vault.insert(scope, value.bytes()); return Status::Success; }
Status Remove(Slot, const QString &scope) { Vault.remove(scope); return Status::Success; }
}

namespace {
void Check(bool condition, const char *name) {
	if (!condition) { std::fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
}
}

int main(int argc, char **argv) {
	QCoreApplication app(argc, argv);
	QTemporaryDir directory;
	const auto path = directory.path() + '/';
	using namespace Unigram::Profile;
	DeviceKey device(path, u"fixture"_q);
	Check(device.open(), "vault-backed key opens");
	const auto markers = QDir(path).entryList({ u"unigram-device-*.key-id"_q }, QDir::Files);
	Check(markers.size() == 1, "fresh profile uses a Unigram marker filename");
	QFile marker(path + markers.front());
	Check(marker.open(QIODevice::ReadOnly) && marker.readLine() == "Unigram device profile v1\n",
		"fresh profile uses the full Unigram marker header");
	marker.close();
	const auto content = QByteArray("fixture private wallpaper");
	const auto wrapped = device.wrap(content, "fixture-salt");
	const auto second = device.wrap(content, "fixture-salt");
	Check(wrapped && second && *wrapped != *second, "fresh GCM IV per write");
	Check(wrapped->startsWith(QByteArray("UGDP\0\0\0\1", 8)), "new ciphertext has a Unigram format label");
	Check(device.unwrap(*wrapped, "fixture-salt") == content, "legitimate blob preserved");
	Check(!device.unwrap(*wrapped, "different-salt"), "native salt binding");
	auto damaged = *wrapped; damaged.back() ^= 1;
	Check(!device.unwrap(damaged, "fixture-salt"), "tampered GCM rejected");
	const auto large = QByteArray(17 * 1024 * 1024, 'P');
	Check(!device.wrap(large, "fixture-salt"), "root key blob remains bounded");
	Check(StartSettings(path), "settings key opens");
	Check(WriteSettings(path, "native-salt", "legacy-native-settings"), "old protected settings write");
	Check(!SettingsCompanionsProtected(), "migration initially pending");
	const auto companion = WrapSettingsCompanion(u"1234567890ABCDEF"_q, large);
	Check(companion && OpenSettingsCompanion(u"1234567890ABCDEF"_q, *companion) == large, "large companion GCM roundtrip");
	Check(!OpenSettingsCompanion(u"FEDCBA0987654321"_q, *companion), "companion identity binding");
	Check(!OpenSettingsCompanion(u"1234567890ABCDEF"_q, large), "plaintext companion rejected");
	CompleteCompanionMigration();
	Check(WriteSettings(path, "native-salt", "native-settings"), "authenticated migration state committed");
	Storage::details::FileReadDescriptor file;
	Check(Storage::details::ReadFile(file, u"settings"_q, path), "protected settings read");
	auto salt = QByteArray(), blob = QByteArray(); file.stream >> salt >> blob;
	Check(StartSettings(path) && !SettingsCompanionsProtected(), "restart clears in-memory migration state");
	Check(OpenSettings(path, salt, blob) == QByteArray("native-settings") && SettingsCompanionsProtected(), "migration state recovered only from authenticated settings");
	QTemporaryDir foreignDirectory;
	const auto foreignPath = foreignDirectory.path() + '/';
	QFile foreign(foreignPath + u"nx-device-fixture.key-id"_q);
	const auto foreignBytes = QByteArray("NX device profile v1\nfixture-key-id\n1\n");
	Check(foreign.open(QIODevice::WriteOnly) && foreign.write(foreignBytes) == foreignBytes.size(), "foreign marker fixture");
	foreign.close();
	const auto previousVault = Unigram::Secrets::Vault;
	Check(!PrepareEncryptionMode(foreignPath), "explicit old protected profile requires a separate fresh profile");
	Check(Unigram::Secrets::Vault == previousVault
		&& QDir(foreignPath).entryList(QDir::Files).size() == 1,
		"rejecting a foreign profile writes no new marker, mode or vault key");
	Check(foreign.open(QIODevice::ReadOnly) && foreign.readAll() == foreignBytes, "foreign marker remains untouched");
	foreign.close();
	QTemporaryDir optionalDirectory;
	const auto optionalPath = optionalDirectory.path() + '/';
	const auto vaultSize = Unigram::Secrets::Vault.size();
	Check(PrepareEncryptionMode(optionalPath) && EncryptionChoiceRequired(), "fresh install waits for an explicit choice");
	Check(Unigram::Secrets::Vault.size() == vaultSize, "first-run prompt creates no vault secret");
	Check(ChooseEncryption(optionalPath, false) && PrepareEncryptionMode(optionalPath)
		&& !EncryptionChoiceRequired() && !EncryptionEnabled(), "unencrypted first-run choice survives restart");
	Check(StartSettings(optionalPath), "disabled settings require no system key");
	DeviceKey optionalRoot(optionalPath, u"key_data"_q);
	Check(optionalRoot.open() && CommitRoot(optionalRoot, optionalPath, u"key_data"_q,
		"root-salt", "native-root", "accounts"), "disabled root keeps native format");
	Check(WriteSettings(optionalPath, "native-salt", "native-settings"), "disabled settings keep native format");
	Check(Unigram::Secrets::Vault.size() == vaultSize, "disabled profile never creates a vault secret");
	Check(RequestEncryptionChange(optionalPath, true) && PrepareEncryptionMode(optionalPath)
		&& EncryptionEnabled() && StartSettings(optionalPath), "enable request takes effect before profile opens");
	Check(OpenSettings(optionalPath, "native-salt", "native-settings") == QByteArray("native-settings"), "enable preserves existing settings");
	Check(optionalRoot.open() && CommitRoot(optionalRoot, optionalPath, u"key_data"_q,
		"root-salt", "native-root", "accounts"), "enable protects existing account root");
	DeviceKey modernRoot(optionalPath, u"key_modern"_q);
	Check(modernRoot.open(), "modern root uses the existing vault boundary");
	const auto trailer = QByteArray("fixture-private-passcode-wraps");
	for (const auto &key : { QByteArray("fixture-open-key"), QByteArray() }) {
		Check(CommitRoot(modernRoot, optionalPath, u"key_modern"_q,
			"modern-salt", key, "accounts", trailer), "modern root commit accepts both app lock states");
		Storage::details::FileReadDescriptor read;
		Check(Storage::details::ReadFile(read, u"key_modern"_q, optionalPath), "modern root reads back");
		auto salt = QByteArray(), sealed = QByteArray(), accounts = QByteArray();
		read.stream >> salt >> sealed >> accounts;
		Check(read.stream.status() == QDataStream::Ok && read.stream.atEnd()
			&& DeviceKey::IsWrapped(sealed) && !read.data.contains(trailer), "all modern wraps stay inside authenticated device encryption");
		auto decoded = sealed, decodedTrailer = QByteArray();
		Check(OpenRootKey(modernRoot, salt, decoded, decodedTrailer)
			&& decoded == key && decodedTrailer == trailer, "modern key and KDF trailer round trip without losing empty open wrap");
		auto corrupt = sealed; corrupt.back() ^= 1;
		auto rejectedTrailer = QByteArray();
		Check(!OpenRootKey(modernRoot, salt, corrupt, rejectedTrailer), "tampered modern wraps fail closed");
		auto wrongSalt = sealed;
		Check(!OpenRootKey(modernRoot, "other-salt", wrongSalt, rejectedTrailer), "modern root remains salt-bound");
		auto downgraded = key;
		Check(!OpenRootKey(modernRoot, salt, downgraded, rejectedTrailer), "a protected profile rejects an unwrapped root");
	}
	const auto optionalCompanion = WrapSettingsCompanion(u"1234567890ABCDEF"_q, content);
	Check(optionalCompanion.has_value(), "enabled companion is protected");
	{
		Storage::details::FileWriteDescriptor file(u"1234567890ABCDEF"_q, optionalPath, true);
		file.writeData(*optionalCompanion);
	}
	CompleteCompanionMigration();
	Check(WriteSettings(optionalPath, "native-salt", "native-settings"), "enable completion persists");
	Check(RequestEncryptionChange(optionalPath, false), "disable request is authenticated");
	QFile pending(optionalPath + u"unigram-encryption-pending"_q);
	Check(pending.open(QIODevice::ReadWrite), "pending request fixture opens");
	auto request = pending.readAll();
	auto altered = request; altered.back() ^= 1;
	pending.seek(0); pending.write(altered); pending.close();
	Check(!PrepareEncryptionMode(optionalPath), "forged disable request cannot unlock a protected profile");
	Check(pending.open(QIODevice::WriteOnly | QIODevice::Truncate)
		&& pending.write(request) == request.size(), "original disable request restored");
	pending.close();
	{
		Storage::details::FileWriteDescriptor file(u"key_data"_q, optionalPath, true);
		file.writeData("root-salt"); file.writeData("native-root"); file.writeData("accounts");
	}
	Check(PrepareEncryptionMode(optionalPath) && !EncryptionEnabled(), "interrupted disable resumes without replacing account data");
	Storage::details::FileReadDescriptor modernNative;
	Check(Storage::details::ReadFile(modernNative, u"key_modern"_q, optionalPath), "modern root survives disabling device protection");
	auto modernSalt = QByteArray(), modernKey = QByteArray(), modernAccounts = QByteArray(), modernTrailer = QByteArray();
	modernNative.stream >> modernSalt >> modernKey >> modernAccounts >> modernTrailer;
	Check(modernNative.stream.status() == QDataStream::Ok && modernNative.stream.atEnd()
		&& modernSalt == QByteArray("modern-salt") && modernKey.isEmpty()
		&& modernAccounts == QByteArray("accounts") && modernTrailer == trailer,
		"disable restores the exact four-field upstream format, including an empty open key");
	Storage::details::FileReadDescriptor nativeSettings, nativeCompanion;
	Check(Storage::details::ReadFile(nativeSettings, u"settings"_q, optionalPath), "disabled settings readable");
	auto restoredSalt = QByteArray(), restoredSettings = QByteArray();
	nativeSettings.stream >> restoredSalt >> restoredSettings;
	Check(restoredSettings == QByteArray("native-settings"), "disable removes authenticated completion prefix");
	Check(Storage::details::ReadFile(nativeCompanion, u"1234567890ABCDEF"_q, optionalPath), "disabled companion readable");
	auto restoredCompanion = QByteArray(); nativeCompanion.stream >> restoredCompanion;
	Check(restoredCompanion == content, "disable preserves companion contents");
	Unigram::Secrets::Vault.clear();
	Check(PrepareEncryptionMode(optionalPath) && StartSettings(optionalPath)
		&& OpenSettings(optionalPath, restoredSalt, restoredSettings) == restoredSettings,
		"disabled profile restarts without any vault key");
	std::puts("profile GCM, companion identity, size and authenticated migration state passed (vault/native-container adapters)");
}
