#include "nx/profile/device_profile.h"

#include "base/random.h"
#include "storage/details/storage_file_utilities.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDataStream>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QList>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <openssl/crypto.h>
#include <openssl/evp.h>

namespace Nx::Profile {
namespace {

constexpr auto kKeySize = 32;
constexpr auto kIdSize = 16;
constexpr auto kIvSize = 12;
constexpr auto kTagSize = 16;
constexpr auto kMaxCompanionBlob = 128 * 1024 * 1024;
const auto kMagic = QByteArray("NXDP\0\0\0\1", 8);
const auto kMarkerMagic = QByteArray("NX device profile v1\n");
const auto kCompanionsMagic = QByteArray("NX settings companions v1\0", 26);
std::unique_ptr<DeviceKey> SettingsDevice;
bool SettingsReady = true;
bool CompanionsProtected = false;
bool Encryption = true;
bool ChoiceRequired = false;
const auto kModeFile = u"nx-encryption-mode"_q;
const auto kPendingFile = u"nx-encryption-pending"_q;

[[nodiscard]] unsigned char *Bytes(QByteArray &value) {
	return reinterpret_cast<unsigned char*>(value.data());
}

[[nodiscard]] const unsigned char *Bytes(const QByteArray &value) {
	return reinterpret_cast<const unsigned char*>(value.constData());
}

void Clear(QByteArray &value) {
	if (!value.isEmpty()) OPENSSL_cleanse(value.data(), value.size());
}

[[nodiscard]] bool RemoveOldFiles(const QString &base) {
	for (const auto suffix : { '0', '1' }) {
		const auto path = base + QChar(suffix);
		if (QFile::exists(path) && !QFile::remove(path)) return false;
	}
	return true;
}

[[nodiscard]] bool WriteModeFile(const QString &path, const QByteArray &data) {
	QSaveFile file(path);
	file.setDirectWriteFallback(false);
	return file.open(QIODevice::WriteOnly)
		&& file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
		&& file.write(data) == data.size() && file.commit();
}

[[nodiscard]] std::optional<QByteArray> ReadModeFile(const QString &path) {
	QFile file(path);
	if (!file.exists()) return QByteArray();
	if (!file.open(QIODevice::ReadOnly) || file.size() > 256) return {};
	return file.readAll();
}

[[nodiscard]] bool ConvertToNative(const QString &path) {
	DeviceKey settings(path, u"settings"_q);
	if (!settings.open(true)) return false;
	const auto request = ReadModeFile(path + kPendingFile);
	if (!request || settings.unwrap(*request, "encryption-mode") != QByteArray("disable")) {
		return false;
	}
	const auto companion = QRegularExpression(u"^[0-9A-F]{16}[s01]$"_q);
	auto names = QSet<QString>();
	for (const auto &file : QDir(path).entryInfoList(QDir::Files | QDir::NoSymLinks)) {
		const auto name = file.fileName();
		if (name.endsWith('s') || name.endsWith('0') || name.endsWith('1')) {
			const auto base = name.chopped(1);
			if (base == u"settings"_q || base.startsWith(u"key_"_q)
				|| companion.match(name).hasMatch()) names.insert(base);
		}
	}
	for (const auto &name : names) {
		Storage::details::FileReadDescriptor read;
		if (!Storage::details::ReadFile(read, name, path)) return false;
		auto values = QList<QByteArray>();
		while (!read.stream.atEnd()) {
			auto value = QByteArray();
			read.stream >> value;
			if (read.stream.status() != QDataStream::Ok) return false;
			values.push_back(std::move(value));
		}
		const auto root = name == u"settings"_q || name.startsWith(u"key_"_q);
		const auto index = root ? 1 : 0;
		if (values.size() <= index) return false;
		if (!DeviceKey::IsWrapped(values[index])) continue;
		auto opened = std::optional<QByteArray>();
		if (!root) {
			opened = settings.unwrap(values[0], "companion:" + name.toUtf8(), kMaxCompanionBlob);
		} else {
			DeviceKey device(path, name);
			if (!device.open(true)) return false;
			opened = device.unwrap(values[1], values[0]);
		}
		if (!opened) return false;
		if (name == u"settings"_q && opened->startsWith(kCompanionsMagic)) {
			opened->remove(0, kCompanionsMagic.size());
		}
		values[index] = *opened;
		{
			Storage::details::FileWriteDescriptor write(name, path, true);
			for (const auto &value : values) write.writeData(value);
		}
		Storage::details::FileReadDescriptor check;
		if (!Storage::details::ReadFile(check, name, path)) return false;
		for (const auto &value : values) {
			auto stored = QByteArray();
			check.stream >> stored;
			if (stored != value) return false;
		}
		if (check.stream.status() != QDataStream::Ok || !check.stream.atEnd()
			|| !RemoveOldFiles(path + name)) return false;
	}
	if (!WriteModeFile(path + kModeFile, "disabled")) return false;
	for (const auto &name : names) {
		if (name.startsWith(u"key_"_q)) {
			DeviceKey device(path, name);
			if (!device.removeMarker()) return false;
		}
	}
	return settings.removeMarker() && QFile::remove(path + kPendingFile);
}

[[nodiscard]] bool CheckRoot(
		const QString &path,
		const QString &name,
		const QByteArray &salt,
		const QByteArray &key,
		const QByteArray &accounts) {
	Storage::details::FileReadDescriptor read;
	if (!Storage::details::ReadFile(read, name, path)) return false;
	auto a = QByteArray(), b = QByteArray(), c = QByteArray();
	read.stream >> a >> b >> c;
	return read.stream.status() == QDataStream::Ok
		&& read.stream.atEnd() && a == salt && b == key && c == accounts;
}

} // namespace

DeviceKey::DeviceKey(QString path, QString name)
: _path(std::move(path))
, _name(std::move(name))
, _marker(_path + u"nx-device-"_q + QString::fromLatin1(
	QCryptographicHash::hash(_name.toUtf8(), QCryptographicHash::Sha256).toHex())
	+ u".key-id"_q) {
}

bool DeviceKey::open(bool forMigration) {
	if (!Encryption && !forMigration) return true;
	if (!_key.empty()) return true;
	QFile marker(_marker);
	if (marker.exists()) {
		if (!marker.open(QIODevice::ReadOnly)
			|| marker.size() > 128) return false;
		const auto bytes = marker.readAll();
		if (!bytes.startsWith(kMarkerMagic)
			|| bytes.size() != kMarkerMagic.size() + 34
			|| bytes.back() != '\n') return false;
		_id = QString::fromLatin1(bytes.mid(kMarkerMagic.size(), 32));
		const auto flag = bytes[kMarkerMagic.size() + 32];
		if (!Secrets::IsValidScope(Secrets::Slot::DeviceProfile, _id)
			|| (flag != '0' && flag != '1')) return false;
		_protected = (flag == '1');
		auto read = Secrets::Read(Secrets::Slot::DeviceProfile, _id);
		if (read.status != Secrets::Status::Success
			|| read.value.bytes().size() != kKeySize) return false;
		_key = std::move(read.value);
		return true;
	}

	// A new vault record is created only for a missing marker, never to replace
	// a missing key of an existing profile.
	auto id = QByteArray(kIdSize, Qt::Uninitialized);
	auto key = QByteArray(kKeySize, Qt::Uninitialized);
	base::RandomFill(id.data(), id.size());
	base::RandomFill(key.data(), key.size());
	_id = QString::fromLatin1(id.toHex());
	const auto status = Secrets::Write(
		Secrets::Slot::DeviceProfile, Secrets::Value(key), _id);
	Clear(key);
	if (status != Secrets::Status::Success) return false;
	auto read = Secrets::Read(Secrets::Slot::DeviceProfile, _id);
	if (read.status != Secrets::Status::Success
		|| read.value.bytes().size() != kKeySize) return false;
	_key = std::move(read.value);
	if (!writeMarker(false)) {
		const auto removed = Secrets::Remove(Secrets::Slot::DeviceProfile, _id);
		if (removed != Secrets::Status::Success && removed != Secrets::Status::Missing) {
			LOG(("NX Error: Could not remove an unused profile key from the vault."));
		}
		_key = Secrets::Value();
		return false;
	}
	return true;
}

bool DeviceKey::removeMarker() {
	return !QFile::exists(_marker) || QFile::remove(_marker);
}

bool DeviceKey::protectedProfile() const {
	return _protected;
}

bool DeviceKey::writeMarker(bool protectedProfile) {
	if (!QDir().mkpath(_path)) return false;
	QSaveFile file(_marker);
	file.setDirectWriteFallback(false);
	if (!file.open(QIODevice::WriteOnly)) return false;
	if (!file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) {
		file.cancelWriting();
		return false;
	}
	const auto bytes = kMarkerMagic + _id.toLatin1()
		+ (protectedProfile ? "1\n" : "0\n");
	return file.write(bytes) == bytes.size() && file.commit();
}

bool DeviceKey::markProtected() {
	if (_protected) return true;
	if (!writeMarker(true)) return false;
	_protected = true;
	return true;
}

bool DeviceKey::IsWrapped(const QByteArray &blob) {
	return blob.startsWith(kMagic);
}

QByteArray DeviceKey::aad(
		const QByteArray &header,
		const QByteArray &salt) const {
	auto result = QByteArray();
	QDataStream stream(&result, QIODevice::WriteOnly);
	stream.setVersion(QDataStream::Qt_5_1);
	stream << header << _name.toUtf8() << salt;
	return result;
}

std::optional<QByteArray> DeviceKey::wrap(
		const QByteArray &plaintext,
		const QByteArray &salt,
		int maxSize) const {
	if (_key.bytes().size() != kKeySize
		|| plaintext.isEmpty() || plaintext.size() > maxSize) return {};
	auto iv = QByteArray(kIvSize, Qt::Uninitialized);
	base::RandomFill(iv.data(), iv.size());
	const auto header = kMagic + QByteArray::fromHex(_id.toLatin1()) + iv;
	const auto auth = aad(header, salt);
	auto output = QByteArray(plaintext.size() + kTagSize, Qt::Uninitialized);
	const auto ctx = EVP_CIPHER_CTX_new();
	if (!ctx) return {};
	auto length = 0, total = 0;
	auto ok = EVP_EncryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr,
		Bytes(_key.bytes()), Bytes(iv)) == 1
		&& EVP_EncryptUpdate(ctx, nullptr, &length, Bytes(auth), auth.size()) == 1
		&& EVP_EncryptUpdate(ctx, Bytes(output), &length,
			Bytes(plaintext), plaintext.size()) == 1;
	total = length;
	ok = ok && EVP_EncryptFinal_ex(ctx, Bytes(output) + total, &length) == 1
		&& total + length == plaintext.size()
		&& EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, kTagSize,
			output.data() + plaintext.size()) == 1;
	EVP_CIPHER_CTX_free(ctx);
	return ok ? std::make_optional(header + output) : std::nullopt;
}

std::optional<QByteArray> DeviceKey::unwrap(
		const QByteArray &blob,
		const QByteArray &salt,
		int maxSize) const {
	const auto headerSize = kMagic.size() + kIdSize + kIvSize;
	if (_key.bytes().size() != kKeySize || !IsWrapped(blob)
		|| blob.size() <= headerSize + kTagSize
		|| blob.size() > headerSize + maxSize + kTagSize
		|| blob.mid(kMagic.size(), kIdSize)
			!= QByteArray::fromHex(_id.toLatin1())) return {};
	const auto header = blob.left(headerSize);
	const auto auth = aad(header, salt);
	const auto size = blob.size() - headerSize - kTagSize;
	auto output = QByteArray(size, Qt::Uninitialized);
	const auto ctx = EVP_CIPHER_CTX_new();
	if (!ctx) return {};
	auto length = 0, total = 0;
	auto ok = EVP_DecryptInit_ex(ctx, EVP_aes_256_gcm(), nullptr,
		Bytes(_key.bytes()), Bytes(header) + headerSize - kIvSize) == 1
		&& EVP_DecryptUpdate(ctx, nullptr, &length, Bytes(auth), auth.size()) == 1
		&& EVP_DecryptUpdate(ctx, Bytes(output), &length,
			Bytes(blob) + headerSize, size) == 1;
	total = length;
	ok = ok && EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, kTagSize,
		const_cast<char*>(blob.constData() + blob.size() - kTagSize)) == 1
		&& EVP_DecryptFinal_ex(ctx, Bytes(output) + total, &length) == 1
		&& total + length == size;
	EVP_CIPHER_CTX_free(ctx);
	if (!ok) {
		Clear(output);
		return {};
	}
	return output;
}

QString DeviceKey::ErrorText() {
	return u"Ключ защиты профиля NX недоступен. Разблокируйте системное "
		"хранилище ключей и повторите запуск. Копия tdata с другого устройства "
		"не открывается без исходного системного ключа. Файлы сохранены."_q;
}

bool CommitRoot(
		DeviceKey &device,
		const QString &path,
		const QString &name,
		const QByteArray &salt,
		const QByteArray &passcodeKey,
		const QByteArray &accounts) {
	if (passcodeKey.size() > 4096) return false;
	const auto wrapped = Encryption
		? device.wrap(passcodeKey, salt)
		: std::make_optional(passcodeKey);
	if (!wrapped) return false;
	{
		Storage::details::FileWriteDescriptor file(name, path, true);
		file.writeData(salt);
		file.writeData(*wrapped);
		file.writeData(accounts);
	}
	if (!CheckRoot(path, name, salt, *wrapped, accounts)) return false;
	// The native writer removes these too. Verify that migration has left no
	// old passcode-only key file alongside the protected root.
	if (!RemoveOldFiles(path + name)) return false;
	return !Encryption || device.markProtected();
}

bool StripLegacyMap(const QString &path) {
	Storage::details::FileReadDescriptor read;
	if (!Storage::details::ReadFile(read, u"map"_q, path)) {
		for (const auto suffix : { 's', '0', '1' }) {
			if (QFile::exists(path + u"map"_q + QChar(suffix))) return false;
		}
		return true;
	}
	auto salt = QByteArray(), key = QByteArray(), map = QByteArray();
	read.stream >> salt >> key >> map;
	if (read.stream.status() != QDataStream::Ok
		|| !read.stream.atEnd()) return false;
	if (salt.isEmpty() && key.isEmpty()) return RemoveOldFiles(path + u"map"_q);
	{
		Storage::details::FileWriteDescriptor file(u"map"_q, path, true);
		file.writeData(QByteArray());
		file.writeData(QByteArray());
		file.writeData(map);
	}
	Clear(key);
	return CheckRoot(path, u"map"_q, QByteArray(), QByteArray(), map)
		&& RemoveOldFiles(path + u"map"_q);
}

bool StartSettings(const QString &path) {
	CompanionsProtected = false;
	SettingsDevice = std::make_unique<DeviceKey>(path, u"settings"_q);
	SettingsReady = SettingsDevice->open();
	if (SettingsReady && SettingsDevice->protectedProfile()) {
		SettingsReady = QFile::exists(path + u"settingss"_q)
			|| QFile::exists(path + u"settings0"_q)
			|| QFile::exists(path + u"settings1"_q);
	}
	return SettingsReady;
}

bool PrepareEncryptionMode(const QString &path) {
	ChoiceRequired = false;
	const auto mode = ReadModeFile(path + kModeFile);
	const auto pending = ReadModeFile(path + kPendingFile);
	if (!mode || !pending) return false;
	const auto markers = QDir(path).entryList(
		{ u"nx-device-*.key-id"_q }, QDir::Files | QDir::NoSymLinks);
	if (pending->startsWith("NXDP")) {
		if (!markers.empty()) {
			if (!ConvertToNative(path)) return false;
		} else if (*mode != "disabled" || !QFile::remove(path + kPendingFile)) {
			return false;
		}
		Encryption = false;
		return true;
	} else if (!pending->isEmpty()) {
		if (*pending != "enable" || !WriteModeFile(path + kModeFile, "enabled")
			|| !QFile::remove(path + kPendingFile)) return false;
		Encryption = true;
		return true;
	}
	if (*mode == "disabled") {
		if (!markers.empty()) return false;
		Encryption = false;
	} else if (*mode == "enabled" || (mode->isEmpty() && !markers.empty())) {
		Encryption = true;
	} else if (mode->isEmpty()) {
		const auto existing = QDir(path).entryList(
			{ u"settings?"_q, u"key_*"_q, u"map?"_q }, QDir::Files);
		Encryption = false;
		ChoiceRequired = existing.empty();
		if (!ChoiceRequired && !WriteModeFile(path + kModeFile, "disabled")) return false;
	} else {
		return false;
	}
	return true;
}

bool EncryptionChoiceRequired() { return ChoiceRequired; }
bool EncryptionEnabled() { return Encryption; }

bool ChooseEncryption(const QString &path, bool enabled) {
	if (!ChoiceRequired || !QDir().mkpath(path)) return false;
	return WriteModeFile(path + kModeFile, enabled ? "enabled" : "disabled");
}

bool RequestEncryptionChange(const QString &path, bool enabled) {
	if (!SettingsReady || ChoiceRequired) return false;
	if (enabled == Encryption) return true;
	if (enabled) return WriteModeFile(path + kPendingFile, "enable");
	if (!SettingsDevice) return false;
	const auto request = SettingsDevice->wrap("disable", "encryption-mode");
	return request && WriteModeFile(path + kPendingFile, *request);
}

bool SettingsAvailable() {
	return SettingsReady;
}

void FailSettings() {
	SettingsReady = false;
}

bool SettingsCompanionsProtected() {
	return CompanionsProtected;
}

void CompleteCompanionMigration() {
	CompanionsProtected = Encryption;
}

std::optional<QByteArray> WrapSettingsCompanion(
		const QString &name,
		const QByteArray &data) {
	if (!Encryption && SettingsReady) return data;
	return (SettingsReady && SettingsDevice)
		? SettingsDevice->wrap(data, "companion:" + name.toUtf8(), kMaxCompanionBlob)
		: std::nullopt;
}

std::optional<QByteArray> OpenSettingsCompanion(
		const QString &name,
		const QByteArray &data) {
	if (!Encryption && SettingsReady) {
		return DeviceKey::IsWrapped(data) ? std::nullopt : std::make_optional(data);
	}
	return (SettingsReady && SettingsDevice)
		? SettingsDevice->unwrap(data, "companion:" + name.toUtf8(), kMaxCompanionBlob)
		: std::nullopt;
}

bool WriteSettings(
		const QString &path,
		const QByteArray &salt,
		const QByteArray &data) {
	if (!SettingsReady || !SettingsDevice) return false;
	const auto wrapped = Encryption
		? SettingsDevice->wrap(CompanionsProtected ? (kCompanionsMagic + data) : data, salt)
		: std::make_optional(data);
	if (!wrapped) { SettingsReady = false; return false; }
	{
		Storage::details::FileWriteDescriptor file(u"settings"_q, path, true);
		file.writeData(salt);
		file.writeData(*wrapped);
	}
	Storage::details::FileReadDescriptor check;
	if (!Storage::details::ReadFile(check, u"settings"_q, path)) {
		SettingsReady = false;
		return false;
	}
	auto a = QByteArray(), b = QByteArray();
	check.stream >> a >> b;
	const auto ok = check.stream.status() == QDataStream::Ok
		&& check.stream.atEnd() && a == salt && b == *wrapped
		&& RemoveOldFiles(path + u"settings"_q)
		&& (!Encryption || SettingsDevice->markProtected());
	SettingsReady = ok;
	return ok;
}

std::optional<QByteArray> OpenSettings(
		const QString &path,
		const QByteArray &salt,
		const QByteArray &data) {
	if (!SettingsReady || !SettingsDevice) return {};
	if (!Encryption) {
		return DeviceKey::IsWrapped(data) ? std::nullopt : std::make_optional(data);
	}
	if (DeviceKey::IsWrapped(data)) {
		auto opened = SettingsDevice->unwrap(data, salt);
		if (!opened || !RemoveOldFiles(path + u"settings"_q)
			|| !SettingsDevice->markProtected()) {
			SettingsReady = false;
			return {};
		}
		CompanionsProtected = opened->startsWith(kCompanionsMagic);
		if (CompanionsProtected) opened->remove(0, kCompanionsMagic.size());
		return opened;
	} else if (SettingsDevice->protectedProfile()) {
		SettingsReady = false;
		return {};
	}
	if (!WriteSettings(path, salt, data)) {
		SettingsReady = false;
		return {};
	}
	return data;
}

} // namespace Nx::Profile
