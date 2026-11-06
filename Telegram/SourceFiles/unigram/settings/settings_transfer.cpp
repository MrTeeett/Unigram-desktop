#include "unigram/settings/settings_transfer.h"
#include "unigram/settings/local_folders.h"
#include "unigram/settings/settings_transfer_selection.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_session.h"
#include "unigram/profile/device_profile.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/settings/ghost_mode.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/server_sync.h"
#include "unigram/translation/translation_settings.h"
#include "storage/localstorage.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonArray>
#include <QtCore/QThread>
#include <QtCore/QCoreApplication>
#include <cstdio>

#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Unigram::SettingsTransfer {
namespace {

namespace File = Sync::File;
using namespace Sync::Contracts;
constexpr auto kSelection = "nx-settings-transfer-v1";
bool Transaction = false;
rpl::event_stream<> SelectionEvents;

QString Text(std::string_view value) {
	return QString::fromUtf8(value.data(), int(value.size()));
}

File::Bytes Bytes(const QByteArray &bytes) {
	return { bytes.begin(), bytes.end() };
}

QByteArray Array(const File::Bytes &bytes) {
	return QByteArray(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void Wipe(QByteArray &bytes) {
	unigram_settings_file_wipe(bytes.data(), bytes.size());
}

bool SyncDirectory(const QString &path) {
#ifdef Q_OS_WIN
	return true;
#else
	const auto descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (descriptor < 0) return false;
	const auto result = (::fsync(descriptor) == 0);
	::close(descriptor);
	return result;
#endif
}

bool AtomicWrite(const QString &path, const QByteArray &bytes) {
	const auto temporary = path + u".new"_q;
	if (QFileInfo(path).isSymLink() || QFileInfo(temporary).isSymLink()) return false;
	auto file = QFile(temporary);
	if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
		|| !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
		|| file.write(bytes) != bytes.size() || !file.flush()) return false;
#ifdef Q_OS_WIN
	const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
	if (handle == INVALID_HANDLE_VALUE || !FlushFileBuffers(handle)) return false;
	file.close();
	if (!MoveFileExW(reinterpret_cast<const wchar_t*>(temporary.utf16()),
			reinterpret_cast<const wchar_t*>(path.utf16()), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return false;
#else
	if (::fsync(file.handle()) != 0) return false;
	file.close();
	if (::rename(QFile::encodeName(temporary).constData(), QFile::encodeName(path).constData()) != 0) return false;
#endif
	return SyncDirectory(QFileInfo(path).absolutePath());
}

bool SyncSettings() {
	const auto path = cWorkingDir() + u"tdata/settingss"_q;
	auto file = QFile(path);
	if (QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadWrite)) return false;
#ifdef Q_OS_WIN
	const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
	if (handle == INVALID_HANDLE_VALUE || !FlushFileBuffers(handle)) return false;
#else
	if (::fsync(file.handle()) != 0) return false;
#endif
	return SyncDirectory(QFileInfo(path).absolutePath());
}

std::optional<QByteArray> Read(const QString &path) {
	if (QFileInfo(path).isSymLink()) return std::nullopt;
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)
		|| file.size() <= 0 || file.size() > UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES + 128) return std::nullopt;
	const auto result = file.read(UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES + 129);
	return result.size() == file.size() && file.atEnd() ? std::make_optional(result) : std::nullopt;
}

class Journal final {
public:

	Journal()
	: _path(cWorkingDir() + u"tdata/nx-settings-import/"_q)
	, _device(_path, u"settings-import"_q) {
	}

	bool pending(std::optional<File::Checkpoint> &checkpoint) {
		checkpoint.reset();
		_before.clear();
		Wipe(_nativeBefore);
		_nativeBefore.clear();
		if (QFileInfo(_path.chopped(1)).isSymLink()) return false;
		if (!QFile::exists(_path + u"pending.bin"_q)) {
			return !QFile::exists(_path + u"committed.bin"_q);
		}
		if (!_device.open(true, false)) return false;
		auto record = Read(_path + u"pending.bin"_q);
		if (!record) return false;
		if (QFile::exists(_path + u"committed.bin"_q)) {
			const auto marker = Read(_path + u"committed.bin"_q);
			if (!marker) return false;
			auto digest = _device.unwrap(*marker, "settings-recovery:committed", 32);
			if (!digest || digest->size() != 32) return false;
			if (*digest == QCryptographicHash::hash(*record, QCryptographicHash::Sha256)) return true;
		}
		auto plaintext = _device.unwrap(*record, "settings-recovery:pending", UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES);
		if (!plaintext) return false;
		auto bytes = Bytes(*plaintext);
		Wipe(*plaintext);
		auto reader = File::Details::Reader(bytes);
		const auto magic = reader.number(4);
		const auto length = reader.number(4);
		auto decoded = std::optional<File::Checkpoint>();
		if (magic == 0x4e584c31 && reader.valid && length && length <= bytes.size() - reader.position) {
			auto body = File::Bytes(bytes.begin() + reader.position, bytes.begin() + reader.position + length);
			decoded = File::DecodeCheckpoint(body, Platform::Desktop);
			unigram_settings_file_wipe(body.data(), body.size());
			reader.position += length;
			const auto nativeSize = reader.number(2);
			if (reader.valid && nativeSize && nativeSize <= 8192 && nativeSize == bytes.size() - reader.position) {
				_nativeBefore = QByteArray(reinterpret_cast<const char*>(bytes.data() + reader.position), nativeSize);
			}
		}
		unigram_settings_file_wipe(bytes.data(), bytes.size());
		if (!decoded || decoded->before.empty() || _nativeBefore.isEmpty()) return false;
		_before = decoded->before;
		checkpoint = std::move(decoded);
		return true;
	}

	bool checkpoint(const File::Checkpoint &checkpoint) {
		auto current = std::optional<File::Checkpoint>();
		if (!pending(current) || current || checkpoint.before.empty()
			|| QFileInfo(_path.chopped(1)).isSymLink() || !QDir().mkpath(_path)
			|| !QFile::setPermissions(_path.chopped(1), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)
			|| !SyncDirectory(QFileInfo(_path.chopped(1)).absolutePath()) || !_device.open(true)) return false;
		auto bytes = File::EncodeCheckpoint(checkpoint, Platform::Desktop);
		if (!bytes) return false;
		auto nativeFields = uint32();
		for (const auto &[id, value] : checkpoint.before) {
			if (id == "general.TypefaceUseDefault") nativeFields |= 1;
			if (id == "general.TabTitleType") nativeFields |= 2;
			if (id == "general.DefaultHlsVideoQuality") nativeFields |= 4;
			if (id == "translator.showTranslate") nativeFields |= 8;
			if (id == "translator.TelegramUIAutoTranslate") nativeFields |= 16;
		}
		_nativeBefore = Core::App().settings().settingsImportCheckpoint(nativeFields);
		const auto valid = !_nativeBefore.isEmpty() && bytes->size() + _nativeBefore.size() + 10 <= UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES;
		auto writer = File::Details::Writer();
		if (valid) {
			writer.number(0x4e584c31, 4);
			writer.number(bytes->size(), 4);
			writer.bytes.insert(writer.bytes.end(), bytes->begin(), bytes->end());
			writer.number(_nativeBefore.size(), 2);
			writer.bytes.insert(writer.bytes.end(), _nativeBefore.begin(), _nativeBefore.end());
		}
		unigram_settings_file_wipe(bytes->data(), bytes->size());
		if (!valid || !writer.valid) return false;
		auto plaintext = Array(writer.bytes);
		auto record = _device.wrap(plaintext, "settings-recovery:pending", UNIGRAM_SETTINGS_FILE_MAX_PAYLOAD_BYTES);
		Wipe(plaintext);
		_before = checkpoint.before;
		return record && _device.markProtected() && AtomicWrite(_path + u"pending.bin"_q, *record);
	}

	bool restoring(const Values &values) const {
		if (_before.empty() || _before.size() != values.size()) return false;
		for (const auto &[id, value] : values) {
			const auto previous = _before.find(id);
			if (previous == _before.end()) return false;
			const auto missing = [](const Value &value) {
				return std::holds_alternative<std::monostate>(value) || value == Value(std::string());
			};
			if (!File::Details::Same(previous->second, value)
				&& !(Find(id)->secret && missing(value) && missing(previous->second))) return false;
		}
		return true;
	}

	bool restoreNative() const {
		return Core::App().settings().restoreSettingsImportCheckpoint(_nativeBefore);
	}

	// The rollback record survives commit. Every write first durably invalidates
	// the marker, including a rollback after an uncertain commit result. A
	// matching authenticated marker therefore describes only a complete write;
	// a missing or older marker always restores this transaction's checkpoint.
	bool prepareWrite() {
		if (!QFile::exists(_path + u"pending.bin"_q) || !_device.open(true, false)) return false;
		const auto marker = _device.wrap(QByteArray(32, '\0'), "settings-recovery:committed", 32);
		return marker && AtomicWrite(_path + u"committed.bin"_q, *marker);
	}

	bool commit() {
		if (!_device.open(true, false)) return false;
		const auto record = Read(_path + u"pending.bin"_q);
		if (!record) return false;
		const auto marker = _device.wrap(QCryptographicHash::hash(*record, QCryptographicHash::Sha256), "settings-recovery:committed", 32);
		return marker && AtomicWrite(_path + u"committed.bin"_q, *marker);
	}

private:
	QString _path;
	Profile::DeviceKey _device;
	Values _before;
	QByteArray _nativeBefore;

};

std::optional<Value> Native(const Field &field, const QJsonValue &value) {
	if (value.isBool()) return Value(value.toBool());
	if (value.isString()) return Value(value.toString().toUtf8().toStdString());
	if (value.isDouble()) {
		const auto number = value.toDouble();
		if (!std::isfinite(number)) return std::nullopt;
		if (field.kind == Kind::Number) return Value(number);
		if (std::floor(number) != number || number < double(INT64_MIN) || number >= -double(INT64_MIN)) return std::nullopt;
		return Value(std::int64_t(number));
	}
	return std::nullopt;
}

QJsonValue Json(const Value &value) {
	if (const auto flag = std::get_if<bool>(&value)) return *flag;
	if (const auto integer = std::get_if<std::int64_t>(&value)) return double(*integer);
	if (const auto number = std::get_if<double>(&value)) return *number;
	if (const auto text = std::get_if<std::string>(&value)) return Text(*text);
	return QJsonValue();
}

class Store final : public File::Store {
public:

	explicit Store(Main::Session *session, File::Account recoveryAccount = File::Account())
	: _session(session)
	, _recoveryAccount(recoveryAccount)
	, _overrides(QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(kSelection))
		.object()[u"overrides"_q].toObject()) {
	}

	File::Account account() const override {
		return _session ? Account(_session) : _recoveryAccount;
	}

	bool overridden(std::string_view id) const override {
		return _overrides[Text(id)].toBool();
	}

	std::optional<Value> read(const Field &field) const override {
		const auto key = Text(field.key);
		if (field.source == "premium") {
			if (LocalFolders::Contract::Owns(field.key)) {
				const auto value = LocalFolders::State(account(), field.key);
				return value ? std::make_optional(Value(*value)) : std::nullopt;
			}
			const auto value = Premium::Replies::Slot(field.key) > 0
				? Premium::ReplyState(account(), field.key) : Premium::State(account());
			return value ? std::make_optional(Value(*value)) : std::nullopt;
		}
		if (field.source == "ghost") {
			const auto value = Ghost::State(account());
			return value ? std::make_optional(Value(*value)) : std::nullopt;
		}
		if (field.secret) {
			if (!_secrets) {
				_secrets = Translation::TransferSecrets();
				if (!_secrets) return std::nullopt;
			}
			return Value(_secrets->value(key).toString().toUtf8().toStdString());
		}
		return Native(field, field.source == "general" ? General::Get(key)
			: field.source == "chats" ? Chats::Get(key) : Translation::Option(key));
	}

	bool pending(std::optional<File::Checkpoint> &checkpoint) const override {
		return _journal.pending(checkpoint);
	}

	bool checkpoint(const File::Checkpoint &checkpoint) override {
		return _journal.checkpoint(checkpoint);
	}

	bool clear() override { return _journal.commit(); }

	bool write(const Values &values) override {
		for (const auto &[id, value] : values) {
			const auto field = File::CheckpointField(id, Platform::Desktop);
			if (!field) return false;
			if (field->secret && (std::holds_alternative<std::monostate>(value) || value == Value(std::string()))) continue;
			if (!ToWire(*field, value, field->secret)) return false;
			const auto text = std::get_if<std::string>(&value);
			if (field->source == "ghost" && (!text || !Ghost::Contract::Parse(*text))) return false;
			if (field->source == "premium" && (!text || (LocalFolders::Contract::Owns(field->key)
				? !LocalFolders::Contract::Valid(field->key, *text) : Premium::Replies::Slot(field->key) > 0
				? !Premium::Replies::Parse(*text) : !Premium::Contract::Parse(*text)))) return false;
			if (text && field->source != "translator" && field->source != "ghost"
				&& field->source != "premium" && Text(*text).size() > 1024) return false;
		}
		if (!_journal.prepareWrite()) return false;
		const auto restoring = _journal.restoring(values);
		for (const auto &[id, value] : values) {
			const auto field = Find(id);
			const auto json = std::holds_alternative<std::monostate>(value) ? QJsonValue(QString()) : Json(value);
			if (field->source == "premium") {
				_premiumAccount = account();
				if (!(LocalFolders::Contract::Owns(field->key)
					? LocalFolders::SetState(*_premiumAccount, field->key, std::get<std::string>(value), false) : Premium::Replies::Slot(field->key) > 0
					? Premium::SetReplyState(*_premiumAccount, field->key, std::get<std::string>(value), false)
					: Premium::SetState(*_premiumAccount, std::get<std::string>(value), false))) return false;
				continue;
			}
			if (field->source == "ghost") {
				_ghostAccount = account();
				if (!Ghost::SetState(*_ghostAccount, std::get<std::string>(value), false)) return false;
				continue;
			}
			if (!(field->source == "general" ? General::Set(Text(field->key), json, false)
				: field->source == "chats" ? Chats::Set(Text(field->key), json, false)
				: Translation::SetOption(Text(field->key), json, false))) return false;
		}
		if (restoring && !_journal.restoreNative()) return false;
		return Local::writeSettingsForImport() && SyncSettings();
	}

	void publish() noexcept override {
		Transaction = false;
		Core::App().settings().notifySettingsImport();
		General::NotifySettingsImport();
		Chats::NotifySettingsImport();
		Translation::NotifySettingsImport();
		if (_ghostAccount) Ghost::Notify(*_ghostAccount);
		if (_premiumAccount) Premium::Notify(*_premiumAccount);
	}

private:
	Main::Session *_session = nullptr;
	File::Account _recoveryAccount;
	const QJsonObject _overrides;
	mutable Journal _journal;
	mutable std::optional<QJsonObject> _secrets;
	std::optional<Ghost::Account> _ghostAccount;
	std::optional<Premium::Account> _premiumAccount;

};

class TransactionGuard final {
public:
	TransactionGuard() { Expects(!Transaction); Transaction = true; }
	~TransactionGuard() { Transaction = false; }

};

} // namespace

bool InTransaction() { return Transaction; }

bool RecoverBeforeStartup() {
	auto journal = Journal();
	auto checkpoint = std::optional<File::Checkpoint>();
	if (!journal.pending(checkpoint)) return false;
	if (!checkpoint) return true;
	Local::rewriteSettingsIfNeeded();
	const auto guard = TransactionGuard();
	auto store = Store(nullptr, checkpoint->account);
	return File::Recover(store);
}

std::optional<Sync::Contracts::Selection> Selection() {
	if (!Profile::SettingsAvailable()) return std::nullopt;
	const auto bytes = Core::App().settings().readPref<QByteArray>(kSelection);
	const auto document = QJsonDocument::fromJson(bytes);
	if (!bytes.isEmpty() && !document.isObject()) return std::nullopt;
	const auto data = document.object();
	if (data.contains(u"overrides"_q)) {
		if (!data[u"overrides"_q].isObject()) return std::nullopt;
		const auto overrides = data[u"overrides"_q].toObject();
		for (auto i = overrides.begin(); i != overrides.end(); ++i) {
			if (!Find(i.key().toStdString()) || !i.value().isBool()) return std::nullopt;
		}
	}
	auto result = Sync::Contracts::Selection();
	for (const auto &group : { u"categories"_q, u"fields"_q }) {
		if (data.contains(group) && !data[group].isObject()) return std::nullopt;
		const auto items = data[group].toObject();
		for (auto i = items.begin(); i != items.end(); ++i) {
			if (!i.value().isString()) return std::nullopt;
			const auto direction = ParseDirection(i.value().toString().toStdString());
			(group == u"categories"_q ? result.categories : result.fields).emplace(i.key().toStdString(), direction);
		}
	}
	return ValidSelection(result) ? std::make_optional(std::move(result)) : std::nullopt;
}

bool Select(std::string id, bool category, Sync::Contracts::Direction direction) {
	auto selection = Selection();
	if (!selection || Transaction) return false;
	(category ? selection->categories : selection->fields)[id] = direction;
	if (!ValidSelection(*selection)) return false;
	auto data = QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(kSelection)).object();
	const auto group = category ? u"categories"_q : u"fields"_q;
	auto values = data[group].toObject();
	constexpr auto names = std::array<std::string_view, 5>{ "off", "send", "receive", "both", "inherit" };
	values.insert(Text(id), Text(names[int(direction)]));
	data.insert(group, values);
	Core::App().settings().writePref<QByteArray>(kSelection, QJsonDocument(data).toJson(QJsonDocument::Compact));
	if (!Local::writeSettingsForImport() || !SyncSettings()) return false;
	SelectionEvents.fire({});
	return true;
}

rpl::producer<> SelectionChanges() { return SelectionEvents.events(); }

bool Selected(const Sync::Contracts::Field &field,
		const Sync::Contracts::Selection &selection) {
	return SelectionPolicy::Selected(field, Platform::Desktop, selection);
}

bool SetSelected(std::string id, bool enabled) {
	return SetSelected(std::vector<std::string>{ std::move(id) }, enabled);
}

bool SetSelected(const std::vector<std::string> &ids, bool enabled) {
	auto updated = Selection();
	if (!updated || Transaction) return false;
	updated = SelectionPolicy::WithFields(*updated, ids, Platform::Desktop, enabled);
	if (!updated || !ValidSelection(*updated)) return false;
	auto data = QJsonDocument::fromJson(
		Core::App().settings().readPref<QByteArray>(kSelection)).object();
	constexpr auto names = std::array<std::string_view, 5>{
		"off", "send", "receive", "both", "inherit",
	};
	for (const auto category : { true, false }) {
		const auto group = category ? u"categories"_q : u"fields"_q;
		const auto &values = category ? updated->categories : updated->fields;
		auto stored = data[group].toObject();
		for (const auto &[key, direction] : values) {
			stored.insert(Text(key), Text(names[int(direction)]));
		}
		data.insert(group, stored);
	}
	Core::App().settings().writePref<QByteArray>(
		kSelection,
		QJsonDocument(data).toJson(QJsonDocument::Compact));
	const auto saved = Local::writeSettingsForImport() && SyncSettings();
	SelectionEvents.fire({});
	return saved;
}

bool Transferable(const Sync::Contracts::Field &field) {
	return Evaluate(field.id, Platform::Desktop, Operation::Export, true, false, false,
		Direction::Both, Direction::Both) == Decision::Allow;
}

QString FieldTitle(const Sync::Contracts::Field &field) {
	const auto key = Text(field.key);
	if (field.source == "premium") {
		const auto slot = Premium::Replies::Slot(field.key);
		if (LocalFolders::Contract::Owns(field.key)) return LocalFolders::FieldTitle(field.key);
		return slot < 1
			? General::Localized({ { u"ru"_q, u"Локальный Premium и редакторы"_q }, { u"en"_q, u"Local Premium and editors"_q } })
			: General::Localized({ { u"ru"_q, u"Быстрый ответ: шаблон "_q }, { u"en"_q, u"Quick reply: template "_q } }) + QString::number(slot);
	}
	if (field.source == "ghost") return General::Localized({
		{ u"ru"_q, u"Режим призрака и исключения для чатов"_q },
		{ u"en"_q, u"Ghost mode and chat exceptions"_q },
	});
	if (field.source == "translator" && key.startsWith(u"LlmProvider"_q)
		&& (key.endsWith(u"Key"_q) || key.endsWith(u"Model"_q))) {
		const auto provider = key.mid(11, key.size() - 11 - (field.secret ? 3 : 5));
		return provider + (field.secret ? u" · API"_q : u" · "_q + Translation::String(u"LlmModelName"_q));
	}
	if (field.source == "translator" && key == u"TransToLang"_q) return Translation::String(u"TranslateTo"_q);
	return field.source == "general" ? General::Localized(General::Metadata(key)[u"title"_q].toObject())
		: field.source == "chats" ? Chats::Localized(Chats::Metadata(key)[u"title"_q].toObject()) : Translation::String(key);
}

QString SelectionTitle(const Sync::Contracts::Field &field) {
	if (field.source == "translator" && field.key.starts_with("LlmProvider")
		&& (field.key.ends_with("Key") || field.key.ends_with("Model"))) {
		const auto provider = Text(field.key.substr(
			11,
			field.key.size() - 11 - (field.secret ? 3 : 5)));
		return provider + (field.secret
			? u" · API"_q
			: General::Localized({
				{ u"ru"_q, u" · модель"_q },
				{ u"en"_q, u" · model"_q },
			}));
	}
	struct Entry {
		std::string_view id;
		const char16_t *ru;
		const char16_t *en;
	};
	constexpr Entry titles[] = {
		{ "general.AlwaysShowDownloadIcon", u"Значок загрузок", u"Downloads icon" },
		{ "general.ArchiveFiles", u"Автозагрузка архивов", u"Archive auto-download" },
		{ "general.CustomTitleUserName", u"Имя в заголовке", u"Account name in title" },
		{ "general.DefaultHlsVideoQuality", u"Качество HLS-видео", u"HLS video quality" },
		{ "general.DisableBotOpenButton", u"Кнопка открытия бота", u"Bot launch button" },
		{ "general.DoNotUnarchiveBySwipe", u"Разархивирование свайпом", u"Swipe to unarchive" },
		{ "general.FolderNameAsTitle", u"Папка в заголовке", u"Folder name in title" },
		{ "general.HideArchive", u"Архив в списке чатов", u"Archive in chat list" },
		{ "general.HideBottomNavigationBar", u"Нижняя панель навигации", u"Bottom navigation bar" },
		{ "general.HidePremiumSection", u"Раздел Premium", u"Premium section" },
		{ "general.IgnoreUnreadCount", u"Счётчик непрочитанных", u"Unread count" },
		{ "general.MediaPreview", u"Медиа в списке чатов", u"Media in chat list" },
		{ "general.MtProtoTimezoneOffset", u"Смещение часового пояса", u"Time zone offset" },
		{ "general.PreferCommonGroupsTab", u"Вкладка «Группы»", u"Groups tab" },
		{ "general.PushServiceTypeInAppDialog", u"Постоянное уведомление", u"Persistent notification" },
		{ "general.SaveToChatSubfolder", u"Вложения по папкам чатов", u"Attachments in chat folders" },
		{ "general.ShowStickersRowToplevel", u"Раздел стикеров и эмодзи", u"Stickers and emoji section" },
		{ "general.Win32ExecutableFiles", u"Автозагрузка Win32-файлов", u"Win32 file auto-download" },
		{ "general.disableNotificationBubbles", u"Всплывающие уведомления", u"Notification bubbles" },
		{ "general.mapDriftingFixForGoogleMaps", u"Поправка координат Google", u"Google coordinate correction" },
		{ "chats.ConfirmAVMessage", u"Подтверждение видео/голоса", u"Confirm video/voice messages" },
		{ "chats.ConfirmAllLinks", u"Подтверждение ссылок", u"Confirm inline links" },
		{ "chats.CustomEditedMessage", u"Подпись «изменено»", u"Edited message label" },
		{ "chats.DateOfForwardedMsg", u"Дата пересланных сообщений", u"Forwarded message date" },
		{ "chats.DeleteChatForBothSides", u"Удаление для обеих сторон", u"Delete for both sides" },
		{ "chats.DisableChannelMuteButton", u"Нижняя панель канала", u"Channel bottom bar" },
		{ "chats.DisableClickCommandToSend", u"Подтверждение команд бота", u"Confirm bot commands" },
		{ "chats.DisableLinkPreviewByDefault", u"Предпросмотр ссылок", u"Link preview" },
		{ "chats.DisablePreviewVideoSoundShortcut", u"Звук видео клавишами", u"Video sound via volume keys" },
		{ "chats.DontAutoPlayNextVoice", u"Автопереход к голосовым", u"Auto-play next voice message" },
		{ "chats.DontSendGreetingSticker", u"Приветственный стикер", u"Greeting sticker" },
		{ "chats.EnableSaveDeletedMessages", u"Сохранение удалённых", u"Save deleted messages" },
		{ "chats.HideBotButtonInInputField", u"Кнопка бота в поле ввода", u"Bot button in input" },
		{ "chats.HideKeyboardOnChatScroll", u"Клавиатура при прокрутке", u"Keyboard while scrolling" },
		{ "chats.HideShareButtonInChannel", u"Кнопка «Поделиться»", u"Share button" },
		{ "chats.LocalTranscriptionFlashAttention", u"Экономия памяти распознавания", u"Transcription memory saving" },
		{ "chats.SearchHashtagDefaultPageChannel", u"Поиск хэштегов в каналах", u"Hashtag search in channels" },
		{ "chats.SearchHashtagDefaultPageChat", u"Поиск хэштегов в чатах", u"Hashtag search in chats" },
		{ "chats.SendCommentAfterForward", u"Комментарий при пересылке", u"Comment after forwarding" },
		{ "chats.ShowFullAbout", u"Развёрнутое описание чатов", u"Expanded chat description" },
		{ "chats.ShowQuickReplyInBotCommands", u"Кнопка быстрого ответа", u"Quick reply button" },
		{ "chats.ShowSendAsUnderMessageHint", u"Отправитель под подсказкой", u"Sender below input hint" },
		{ "chats.ShowTimeHint", u"Подробности по времени", u"Tap time for details" },
		{ "chats.SkipOpenLinkConfirm", u"Открытие ссылок без запроса", u"Open links without asking" },
		{ "chats.TypeMessageHintUseGroupName", u"Имя группы в подсказке", u"Group name in input hint" },
		{ "chats.UseEditedIcon", u"Значок «изменено»", u"Edited message icon" },
		{ "chats.disableSwipeToNextChannel", u"Переход к следующему каналу", u"Swipe to next channel" },
		{ "chats.disableSwipeToNextTopic", u"Переход к следующей теме", u"Swipe to next topic" },
		{ "chats.hideSendAsChannel", u"Отправка от имени канала", u"Send as channel" },
		{ "chats.rememberAllBackMessages", u"История переходов к ответам", u"Reply navigation history" },
		{ "chats.repeatConfirm", u"Подтверждение повтора", u"Confirm resending" },
		{ "chats.showSpoilersDirectly", u"Содержимое спойлеров", u"Reveal spoilers" },
		{ "chats.unreadBadgeOnBackButton", u"Счётчик на кнопке «Назад»", u"Unread count on Back" },
		{ "translator.EnableSeparateArticleTranslator", u"Переводчик статей", u"Article translation provider" },
		{ "translator.TransInputToLang", u"Язык перевода ввода", u"Input translation language" },
	};
	for (const auto &entry : titles) {
		if (field.id == entry.id) {
			return General::Localized({
				{ u"ru"_q, QString::fromUtf16(entry.ru) },
				{ u"en"_q, QString::fromUtf16(entry.en) },
			});
		}
	}
	return FieldTitle(field);
}

QString Display(const Sync::Contracts::Field &field, std::string_view value) {
	if (field.source == "ghost") return Ghost::Display(value);
	if (field.source == "premium") {
		if (LocalFolders::Contract::Owns(field.key)) return LocalFolders::Display(field.key, value);
		if (Premium::Replies::Slot(field.key) < 1) return Premium::Display(value);
		const auto reply = Premium::Replies::Parse(value);
		return !reply ? General::Localized({ { u"ru"_q, u"Некорректный шаблон"_q }, { u"en"_q, u"Invalid template"_q } })
			: reply->empty() ? General::Localized({ { u"ru"_q, u"Пустой шаблон"_q }, { u"en"_q, u"Empty template"_q } })
			: Text(reply->title) + '\n' + Text(reply->text);
	}
	if (field.secret) return u"[secret]"_q;
	if (field.kind == Kind::Boolean) return General::Localized(value == "true"
		? QJsonObject{ { u"ru"_q, u"Включено"_q }, { u"en"_q, u"Enabled"_q } }
		: QJsonObject{ { u"ru"_q, u"Выключено"_q }, { u"en"_q, u"Disabled"_q } });
	if (field.kind != Kind::Enum) return Text(value);
	auto valid = false;
	const auto native = Text(value).toInt(&valid);
	if (!valid) return Text(value);
	const auto key = Text(field.key);
	if (field.source != "translator") {
		const auto row = field.source == "general" ? General::Metadata(key) : Chats::Metadata(key);
		auto index = native;
		if (row.contains(u"values"_q)) {
			const auto values = row[u"values"_q].toArray();
			index = -1;
			for (auto i = 0; i != values.size(); ++i) if (values[i].toInt() == native) index = i;
		}
		const auto choices = row[u"choices"_q].toObject();
		const auto english = choices[u"en"_q].toArray();
		const auto russian = choices[u"ru"_q].toArray();
		return index >= 0 && index < english.size() ? General::Localized({
			{ u"en"_q, english[index] }, { u"ru"_q, index < russian.size() ? russian[index] : english[index] },
		}) : Text(value);
	}
	if (key == u"translationProvider"_q || key == u"ArticleTranslationProvider"_q) return Translation::ProviderName(Translation::Provider(native));
	if (key == u"LlmContextSize"_q && native >= 0 && native < 5) return QString::number(std::array{ 1, 3, 5, 7, 10 }[native]);
	if (key == u"TranslatorMode"_q && native >= 0 && native < 3) return Translation::String(std::array{
		u"TranslatorWithOriginalTextOff"_q, u"TranslatorWithOriginalTextManualOnly"_q, u"TranslatorWithOriginalTextOn"_q }[native]);
	const auto wire = ToWire(field, std::int64_t(native), false);
	return wire && std::holds_alternative<std::string>(*wire) ? Text(std::get<std::string>(*wire)) : Text(value);
}

Sync::File::Account Account(not_null<Main::Session*> session) {
	return { std::int64_t(session->userId().bare), session->isTestMode() };
}

std::optional<Sync::File::Document> Snapshot(not_null<Main::Session*> session) {
	const auto selection = Selection();
	auto store = Store(session);
	auto checkpoint = std::optional<File::Checkpoint>();
	return selection && store.pending(checkpoint) && !checkpoint
		? File::Project(Account(session), Platform::Desktop, store, *selection) : std::nullopt;
}

std::optional<Sync::File::Document> SyncSnapshot(not_null<Main::Session*> session) {
	auto selected = Selection();
	if (!selected) return std::nullopt;
	selected->enabled = true;
	auto both = Sync::Contracts::Selection();
	both.enabled = true;
	for (const auto &field : Fields()) {
		if (!Transferable(field)) continue;
		const auto send = File::DecisionFor(field, Platform::Desktop, Operation::Send, *selected);
		const auto receive = File::DecisionFor(field, Platform::Desktop, Operation::Receive, *selected);
		both.categories[std::string(field.category)] = Direction::Both;
		both.fields[std::string(field.id)] = (send == Decision::Allow || receive == Decision::Allow) ? Direction::Both : Direction::Off;
	}
	auto store = Store(session);
	auto checkpoint = std::optional<File::Checkpoint>();
	return store.pending(checkpoint) && !checkpoint ? File::Project(Account(session), Platform::Desktop, store, both) : std::nullopt;
}

std::optional<Sync::File::Preview> SyncPreview(not_null<Main::Session*> session,
		const Sync::File::Document &document, const std::set<std::string> &deleted) {
	auto selected = Selection();
	if (!selected) return std::nullopt;
	selected->enabled = true;
	auto store = Store(session);
	auto checkpoint = std::optional<File::Checkpoint>();
	return store.pending(checkpoint) && !checkpoint
		? File::Preview::Make(document, Account(session), Platform::Desktop, store, *selected, {}, deleted) : std::nullopt;
}

std::optional<Sync::File::Preview> Preview(not_null<Main::Session*> session,
		const Sync::File::Document &document, const std::set<std::string> &replace) {
	const auto selection = Selection();
	auto store = Store(session);
	auto checkpoint = std::optional<File::Checkpoint>();
	return selection && store.pending(checkpoint) && !checkpoint
		? File::Preview::Make(document, Account(session), Platform::Desktop, store, *selection, replace) : std::nullopt;
}

Sync::File::ApplyResult Apply(not_null<Main::Session*> session,
		const Sync::File::Preview &preview, const std::set<std::string> &approved) {
	Expects(QThread::currentThread() == QCoreApplication::instance()->thread());
	const auto selection = Selection();
	if (!selection || Transaction || !Profile::SettingsAvailable()) return File::ApplyResult::Invalid;
	const auto guard = TransactionGuard();
	auto store = Store(session);
	const auto result = preview.apply(store, *selection, approved);
	auto pending = std::optional<File::Checkpoint>();
	const auto unresolved = result != File::ApplyResult::Applied
		&& result != File::ApplyResult::NoChanges
		&& result != File::ApplyResult::RolledBack
		&& (!store.pending(pending) || pending);
	if (result == File::ApplyResult::RecoveryRequired || unresolved) {
		Profile::FailSettings();
		QCoreApplication::exit(1);
	}
	if (result == File::ApplyResult::Applied) {
		ServerSync::RecordImported(session, preview, approved);
	}
	return result;
}

} // namespace Unigram::SettingsTransfer
