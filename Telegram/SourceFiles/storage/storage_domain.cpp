/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "storage/storage_domain.h"
#include "storage/localstorage.h"

#include "core/version.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/serialize_common.h"
#include "mtproto/mtproto_config.h"
#include "main/main_domain.h"
#include "main/main_account.h"
#include "base/random.h"
#include "nx/profile/device_profile.h"

#include <QtCore/QFile>

namespace Storage {
namespace {

using namespace details;

[[nodiscard]] QString BaseGlobalPath() {
	return cWorkingDir() + u"tdata/"_q;
}

[[nodiscard]] QString ComputeKeyName(const QString &dataName) {
	// We dropped old test authorizations when migrated to multi auth.
	//return "key_" + dataName + (cTestMode() ? "[test]" : "");
	return "key_" + dataName;
}

} // namespace

Domain::Domain(not_null<Main::Domain*> owner, const QString &dataName)
: _owner(owner)
, _dataName(dataName)
, _deviceKey(std::make_unique<Nx::Profile::DeviceKey>(
	BaseGlobalPath(), ComputeKeyName(dataName))) {
}

Domain::~Domain() = default;

StartResult Domain::start(const QByteArray &passcode) {
	_deviceProtectionFailed = false;
	if (!Local::retryDeviceSettings() || !_deviceKey->open()) {
		_deviceProtectionFailed = true;
		return StartResult::DeviceKeyUnavailable;
	}
	const auto modern = startModern(passcode);
	if (modern == StartModernResult::Success) {
		if (_oldVersion < AppVersion) {
			writeAccounts();
		}
		return StartResult::Success;
	} else if (modern == StartModernResult::IncorrectPasscode) {
		return StartResult::IncorrectPasscode;
	} else if (modern == StartModernResult::Failed
		|| modern == StartModernResult::DeviceKeyUnavailable) {
		_deviceProtectionFailed = true;
		return StartResult::DeviceKeyUnavailable;
	}
	auto legacy = std::make_unique<Main::Account>(_owner, _dataName, 0);
	const auto result = legacy->legacyStart(passcode);
	if (result == StartResult::Success) {
		_oldVersion = legacy->local().oldMapVersion();
		if (!startWithSingleAccount(passcode, std::move(legacy))) {
			_deviceProtectionFailed = true;
			return StartResult::DeviceKeyUnavailable;
		}
	}
	return result;
}

void Domain::startAdded(
		not_null<Main::Account*> account,
		std::unique_ptr<MTP::Config> config) {
	Expects(_localKey != nullptr);

	account->prepareToStartAdded(_localKey);
	account->start(std::move(config));
}

bool Domain::startWithSingleAccount(
		const QByteArray &passcode,
		std::unique_ptr<Main::Account> account) {
	Expects(account != nullptr);

	if (auto localKey = account->local().peekLegacyLocalKey()) {
		_localKey = std::move(localKey);
		encryptLocalKey(passcode);
	} else {
		_localKey.reset();
		_passcodeKeySalt.clear();
		_passcodeKeyEncrypted.clear();
		generateLocalKey();
	}
	EncryptedDescriptor info(3 * sizeof(qint32));
	info.stream << qint32(1) << qint32(0) << qint32(0);
	if (!Nx::Profile::CommitRoot(*_deviceKey, BaseGlobalPath(),
		ComputeKeyName(_dataName), _passcodeKeySalt, _passcodeKeyEncrypted,
		PrepareEncrypted(info, _localKey))
		|| !Nx::Profile::StripLegacyMap(account->local().profilePath())) {
		return false;
	}
	account->start(account->prepareToStart(_localKey));
	_owner->accountAddedInStorage(Main::Domain::AccountWithIndex{
		.account = std::move(account)
	});
	return true;
}

void Domain::generateLocalKey() {
	Expects(_localKey == nullptr);
	Expects(_passcodeKeySalt.isEmpty());
	Expects(_passcodeKeyEncrypted.isEmpty());

	auto pass = QByteArray(MTP::AuthKey::kSize, Qt::Uninitialized);
	auto salt = QByteArray(LocalEncryptSaltSize, Qt::Uninitialized);
	base::RandomFill(pass.data(), pass.size());
	base::RandomFill(salt.data(), salt.size());
	_localKey = CreateLocalKey(pass, salt);

	encryptLocalKey(QByteArray());
}

void Domain::encryptLocalKey(const QByteArray &passcode) {
	_passcodeKeySalt.resize(LocalEncryptSaltSize);
	base::RandomFill(_passcodeKeySalt.data(), _passcodeKeySalt.size());
	_passcodeKey = CreateLocalKey(passcode, _passcodeKeySalt);

	EncryptedDescriptor passKeyData(MTP::AuthKey::kSize);
	_localKey->write(passKeyData.stream);
	_passcodeKeyEncrypted = PrepareEncrypted(passKeyData, _passcodeKey);
	_hasLocalPasscode = !passcode.isEmpty();
}

Domain::StartModernResult Domain::startModern(
		const QByteArray &passcode) {
	const auto name = ComputeKeyName(_dataName);

	FileReadDescriptor keyData;
	if (!ReadFile(keyData, name, BaseGlobalPath())) {
		if (_deviceKey->protectedProfile()) {
			return StartModernResult::DeviceKeyUnavailable;
		}
		for (const auto suffix : { 's', '0', '1' }) {
			if (QFile::exists(BaseGlobalPath() + name + QChar(suffix))) {
				return StartModernResult::DeviceKeyUnavailable;
			}
		}
		return StartModernResult::Empty;
	}
	LOG(("App Info: reading accounts info..."));

	QByteArray salt, keyEncrypted, infoEncrypted;
	keyData.stream >> salt >> keyEncrypted >> infoEncrypted;
	if (!CheckStreamStatus(keyData.stream)) {
		return StartModernResult::Failed;
	}
	const auto wrapped = Nx::Profile::DeviceKey::IsWrapped(keyEncrypted);
	if (wrapped) {
		const auto opened = _deviceKey->unwrap(keyEncrypted, salt);
		if (!opened) return StartModernResult::DeviceKeyUnavailable;
		keyEncrypted = *opened;
	} else if (_deviceKey->protectedProfile()) {
		// Reject a restored passcode-only key file after migration.
		return StartModernResult::DeviceKeyUnavailable;
	}

	if (salt.size() != LocalEncryptSaltSize) {
		LOG(("App Error: bad salt in info file, size: %1").arg(salt.size()));
		return StartModernResult::Failed;
	}
	_passcodeKey = CreateLocalKey(passcode, salt);

	EncryptedDescriptor keyInnerData, info;
	if (!DecryptLocal(keyInnerData, keyEncrypted, _passcodeKey)) {
		LOG(("App Info: could not decrypt pass-protected key from info file, "
			"maybe bad password..."));
		return StartModernResult::IncorrectPasscode;
	}
	auto key = Serialize::read<MTP::AuthKey::Data>(keyInnerData.stream);
	if (keyInnerData.stream.status() != QDataStream::Ok
		|| !keyInnerData.stream.atEnd()) {
		LOG(("App Error: could not read pass-protected key from info file"));
		return StartModernResult::Failed;
	}
	_localKey = std::make_shared<MTP::AuthKey>(key);

	_passcodeKeyEncrypted = keyEncrypted;
	_passcodeKeySalt = salt;
	_hasLocalPasscode = !passcode.isEmpty();

	if (!DecryptLocal(info, infoEncrypted, _localKey)) {
		LOG(("App Error: could not decrypt info."));
		return StartModernResult::Failed;
	}
	LOG(("App Info: reading encrypted info..."));
	auto count = qint32();
	info.stream >> count;
	if (count <= 0 || count > Main::Domain::kPremiumMaxAccounts) {
		LOG(("App Error: bad accounts count: %1").arg(count));
		return StartModernResult::Failed;
	}

	// Complete migration before any account starts or writes to its cache.
	const auto position = info.stream.device()->pos();
	for (auto i = 0; i != count; ++i) {
		auto index = qint32();
		info.stream >> index;
		if (index >= 0 && index < Main::Domain::kPremiumMaxAccounts) {
			const auto account = std::make_unique<Main::Account>(
				_owner, _dataName, index);
			if (!Nx::Profile::StripLegacyMap(account->local().profilePath())) {
				return StartModernResult::DeviceKeyUnavailable;
			}
		}
	}
	if (!CheckStreamStatus(info.stream) || !info.stream.device()->seek(position)) {
		return StartModernResult::DeviceKeyUnavailable;
	}
	if ((!wrapped || !_deviceKey->protectedProfile())
		&& !Nx::Profile::CommitRoot(*_deviceKey, BaseGlobalPath(), name,
			salt, keyEncrypted, infoEncrypted)) {
		return StartModernResult::DeviceKeyUnavailable;
	}

	_oldVersion = keyData.version;

	auto tried = base::flat_set<int>();
	auto sessions = base::flat_set<uint64>();
	auto active = 0;
	for (auto i = 0; i != count; ++i) {
		auto index = qint32();
		info.stream >> index;
		if (index >= 0
			&& index < Main::Domain::kPremiumMaxAccounts
			&& tried.emplace(index).second) {
			auto account = std::make_unique<Main::Account>(
				_owner,
				_dataName,
				index);
			auto config = account->prepareToStart(_localKey);
			const auto sessionId = account->willHaveSessionUniqueId(
				config.get());
			if (!sessions.contains(sessionId)
				&& (sessionId != 0 || (sessions.empty() && i + 1 == count))) {
				if (sessions.empty()) {
					active = index;
				}
				account->start(std::move(config));
				_owner->accountAddedInStorage({
					.index = index,
					.account = std::move(account)
				});
				sessions.emplace(sessionId);
			}
		}
	}
	if (sessions.empty()) {
		LOG(("App Error: no accounts read."));
		return StartModernResult::Failed;
	}

	if (!info.stream.atEnd()) {
		info.stream >> active;
	}
	_owner->activateFromStorage(active);

	Ensures(!sessions.empty());
	return StartModernResult::Success;
}

bool Domain::writeAccounts() {
	Expects(!_owner->accounts().empty());

	const auto path = BaseGlobalPath();
	if (!QDir().exists(path)) {
		QDir().mkpath(path);
	}

	const auto &list = _owner->accounts();

	auto keySize = sizeof(qint32) + sizeof(qint32) * list.size();

	EncryptedDescriptor keyData(keySize);
	keyData.stream << qint32(list.size());
	for (const auto &[index, account] : list) {
		keyData.stream << qint32(index);
	}
	keyData.stream << qint32(_owner->activeForStorage());
	return Nx::Profile::CommitRoot(*_deviceKey, path,
		ComputeKeyName(_dataName), _passcodeKeySalt, _passcodeKeyEncrypted,
		PrepareEncrypted(keyData, _localKey));
}

bool Domain::startFromScratch() {
	if (!_deviceKey->open()) return false;
	_localKey.reset();
	_passcodeKeySalt.clear();
	_passcodeKeyEncrypted.clear();
	return startWithSingleAccount(
		QByteArray(),
		std::make_unique<Main::Account>(_owner, _dataName, 0));
}

bool Domain::deviceProtectionFailed() const {
	return _deviceProtectionFailed;
}

bool Domain::checkPasscode(const QByteArray &passcode) const {
	Expects(!_passcodeKeySalt.isEmpty());
	Expects(_passcodeKey != nullptr);

	const auto checkKey = CreateLocalKey(passcode, _passcodeKeySalt);
	return checkKey->equals(_passcodeKey);
}

bool Domain::setPasscode(const QByteArray &passcode) {
	Expects(!_passcodeKeySalt.isEmpty());
	Expects(_localKey != nullptr);

	const auto oldSalt = _passcodeKeySalt;
	const auto oldEncrypted = _passcodeKeyEncrypted;
	const auto oldKey = _passcodeKey;
	const auto oldHasPasscode = _hasLocalPasscode;
	encryptLocalKey(passcode);
	if (!writeAccounts()) {
		_passcodeKeySalt = oldSalt;
		_passcodeKeyEncrypted = oldEncrypted;
		_passcodeKey = oldKey;
		_hasLocalPasscode = oldHasPasscode;
		return false;
	}

	_passcodeKeyChanged.fire({});
	return true;
}

int Domain::oldVersion() const {
	return _oldVersion;
}

void Domain::clearOldVersion() {
	_oldVersion = 0;
}

rpl::producer<> Domain::localPasscodeChanged() const {
	return _passcodeKeyChanged.events();
}

bool Domain::hasLocalPasscode() const {
	return _hasLocalPasscode;
}

} // namespace Storage
