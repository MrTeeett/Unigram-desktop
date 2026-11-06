#pragma once

#include "unigram/secrets/secret_store.h"

#include <optional>

namespace Unigram::Profile {

// The vault key never goes into tdata. The marker contains only its random id.
class DeviceKey final {
public:

	DeviceKey(QString path, QString name);
	[[nodiscard]] bool open(bool forMigration = false, bool allowCreate = true);
	[[nodiscard]] bool removeMarker();
	[[nodiscard]] bool protectedProfile() const;
	[[nodiscard]] bool markProtected();
	[[nodiscard]] std::optional<QByteArray> wrap(
		const QByteArray &plaintext,
		const QByteArray &salt,
		int maxSize = 16 * 1024 * 1024) const;
	[[nodiscard]] std::optional<QByteArray> unwrap(
		const QByteArray &blob,
		const QByteArray &salt,
		int maxSize = 16 * 1024 * 1024) const;
	[[nodiscard]] static bool IsWrapped(const QByteArray &blob);
	[[nodiscard]] static QString ErrorText();

private:
	[[nodiscard]] bool writeMarker(bool protectedProfile);
	[[nodiscard]] QByteArray aad(
		const QByteArray &header,
		const QByteArray &salt) const;

	QString _path;
	QString _name;
	QString _marker;
	QString _id;
	Secrets::Value _key;
	bool _protected = false;

};

[[nodiscard]] bool CommitRoot(
	DeviceKey &device,
	const QString &path,
	const QString &name,
	const QByteArray &salt,
	const QByteArray &passcodeKey,
	const QByteArray &accounts,
	const QByteArray &trailer = {});

[[nodiscard]] bool OpenRootKey(
	DeviceKey &device,
	const QByteArray &salt,
	QByteArray &key,
	QByteArray &trailer);

// Removes the obsolete passcode-only copy of the root key in legacy maps.
[[nodiscard]] bool StripLegacyMap(const QString &path);

[[nodiscard]] bool StartSettings(const QString &path);
[[nodiscard]] bool PrepareEncryptionMode(const QString &path);
[[nodiscard]] bool EncryptionChoiceRequired();
[[nodiscard]] bool EncryptionEnabled();
[[nodiscard]] bool ChooseEncryption(const QString &path, bool enabled);
[[nodiscard]] bool RequestEncryptionChange(const QString &path, bool enabled);
[[nodiscard]] bool SettingsAvailable();
[[nodiscard]] bool CanRequestKeyAccess();
[[nodiscard]] bool RequestKeyAccess();
void FailSettings();
[[nodiscard]] bool SettingsCompanionsProtected();
void CompleteCompanionMigration();
[[nodiscard]] std::optional<QByteArray> WrapSettingsCompanion(
	const QString &name,
	const QByteArray &data);
[[nodiscard]] std::optional<QByteArray> OpenSettingsCompanion(
	const QString &name,
	const QByteArray &data);
[[nodiscard]] std::optional<QByteArray> OpenSettings(
	const QString &path,
	const QByteArray &salt,
	const QByteArray &data);
[[nodiscard]] bool WriteSettings(
	const QString &path,
	const QByteArray &salt,
	const QByteArray &data);

} // namespace Unigram::Profile
