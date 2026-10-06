#include "nx/profile/device_profile.h"
#include "storage/details/storage_file_utilities.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QMap>
#include <QtCore/QTemporaryDir>
#include <QtCore/QFile>
#include <openssl/crypto.h>
#include <cstdio>
#include <cstdlib>

namespace Nx::Secrets {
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
	using namespace Nx::Profile;
	DeviceKey device(path, u"fixture"_q);
	Check(device.open(), "vault-backed key opens");
	const auto content = QByteArray("fixture private wallpaper");
	const auto wrapped = device.wrap(content, "fixture-salt");
	const auto second = device.wrap(content, "fixture-salt");
	Check(wrapped && second && *wrapped != *second, "fresh GCM IV per write");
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
	QTemporaryDir optionalDirectory;
	const auto optionalPath = optionalDirectory.path() + '/';
	const auto vaultSize = Nx::Secrets::Vault.size();
	Check(PrepareEncryptionMode(optionalPath) && EncryptionChoiceRequired(), "fresh install waits for an explicit choice");
	Check(Nx::Secrets::Vault.size() == vaultSize, "first-run prompt creates no vault secret");
	Check(ChooseEncryption(optionalPath, false) && PrepareEncryptionMode(optionalPath)
		&& !EncryptionChoiceRequired() && !EncryptionEnabled(), "unencrypted first-run choice survives restart");
	Check(StartSettings(optionalPath), "disabled settings require no system key");
	DeviceKey optionalRoot(optionalPath, u"key_data"_q);
	Check(optionalRoot.open() && CommitRoot(optionalRoot, optionalPath, u"key_data"_q,
		"root-salt", "native-root", "accounts"), "disabled root keeps native format");
	Check(WriteSettings(optionalPath, "native-salt", "native-settings"), "disabled settings keep native format");
	Check(Nx::Secrets::Vault.size() == vaultSize, "disabled profile never creates a vault secret");
	Check(RequestEncryptionChange(optionalPath, true) && PrepareEncryptionMode(optionalPath)
		&& EncryptionEnabled() && StartSettings(optionalPath), "enable request takes effect before profile opens");
	Check(OpenSettings(optionalPath, "native-salt", "native-settings") == QByteArray("native-settings"), "enable preserves existing settings");
	Check(optionalRoot.open() && CommitRoot(optionalRoot, optionalPath, u"key_data"_q,
		"root-salt", "native-root", "accounts"), "enable protects existing account root");
	const auto optionalCompanion = WrapSettingsCompanion(u"1234567890ABCDEF"_q, content);
	Check(optionalCompanion.has_value(), "enabled companion is protected");
	{
		Storage::details::FileWriteDescriptor file(u"1234567890ABCDEF"_q, optionalPath, true);
		file.writeData(*optionalCompanion);
	}
	CompleteCompanionMigration();
	Check(WriteSettings(optionalPath, "native-salt", "native-settings"), "enable completion persists");
	Check(RequestEncryptionChange(optionalPath, false), "disable request is authenticated");
	QFile pending(optionalPath + u"nx-encryption-pending"_q);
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
	Storage::details::FileReadDescriptor nativeSettings, nativeCompanion;
	Check(Storage::details::ReadFile(nativeSettings, u"settings"_q, optionalPath), "disabled settings readable");
	auto restoredSalt = QByteArray(), restoredSettings = QByteArray();
	nativeSettings.stream >> restoredSalt >> restoredSettings;
	Check(restoredSettings == QByteArray("native-settings"), "disable removes authenticated completion prefix");
	Check(Storage::details::ReadFile(nativeCompanion, u"1234567890ABCDEF"_q, optionalPath), "disabled companion readable");
	auto restoredCompanion = QByteArray(); nativeCompanion.stream >> restoredCompanion;
	Check(restoredCompanion == content, "disable preserves companion contents");
	Nx::Secrets::Vault.clear();
	Check(PrepareEncryptionMode(optionalPath) && StartSettings(optionalPath)
		&& OpenSettings(optionalPath, restoredSalt, restoredSettings) == restoredSettings,
		"disabled profile restarts without any vault key");
	std::puts("profile GCM, companion identity, size and authenticated migration state passed (vault/native-container adapters)");
}
