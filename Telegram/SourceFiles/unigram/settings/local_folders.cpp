#include "unigram/settings/local_folders.h"
#include "apiwrap.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_folder.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/stickers/data_custom_emoji.h"
#include "dialogs/dialogs_key.h"
#include "dialogs/dialogs_main_list.h"
#include "dialogs/dialogs_pinned_list.h"
#include "history/history.h"
#include "main/main_session.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "storage/localstorage.h"

#include <map>
#include <array>

namespace Unigram::LocalFolders {
namespace {

bool RestoringPins = false;
std::map<std::string, std::string> Installed;
std::map<std::string, std::array<QVector<MTPDialogPeer>, 2>> ServerPins;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

std::string Key(const Account &account, std::string_view key) {
	return "nx-premium-v1/" + ServerSync::Wire::Scope(account).toStdString() + '.' + std::string(key);
}

std::string Read(not_null<Main::Session*> session, std::string_view key) {
	return State(SettingsTransfer::Account(session), key).value_or(std::string());
}

std::string Peer(PeerId id) {
	return peerIsUser(id) ? "u" + std::to_string(peerToUser(id).bare)
		: peerIsChat(id) ? "g" + std::to_string(peerToChat(id).bare)
		: "c" + std::to_string(peerToChannel(id).bare);
}

PeerId Peer(std::string_view text) {
	const auto number = Contract::Number(text.substr(1), PeerId::kChatTypeMask);
	if (!number) return PeerId();
	return text[0] == 'u' ? PeerId(UserId(*number))
		: text[0] == 'g' ? PeerId(ChatId(*number))
		: text[0] == 'c' ? PeerId(ChannelId(*number)) : PeerId();
}

std::string Peer(Dialogs::Key key) {
	return key.history() ? Peer(key.history()->peer->id) : key.folder() ? "a1" : std::string();
}

void RememberServerPins(not_null<Main::Session*> session, const std::string &scope) {
	auto &saved = ServerPins[scope];
	for (auto archive = 0; archive <= 1; ++archive) {
		saved[archive].clear();
		const auto folder = archive ? session->data().folder(1).get() : nullptr;
		for (const auto key : session->data().pinnedChatsOrder(folder)) {
			if (const auto history = key.history()) saved[archive].push_back(MTP_dialogPeer(peerToMTP(history->peer->id)));
			else if (key.folder()) saved[archive].push_back(MTP_dialogPeerFolder(MTP_int(1)));
		}
	}
}

void RestoreServerPins(not_null<Main::Session*> session, const std::string &scope) {
	const auto i = ServerPins.find(scope);
	for (auto archive = 0; archive <= 1; ++archive) {
		const auto folder = archive ? session->data().folder(1).get() : nullptr;
		const auto pinned = session->data().chatsList(folder)->pinned();
		pinned->clear();
		if (i != ServerPins.end()) pinned->applyList(&session->data(), i->second[archive]);
	}
	if (i != ServerPins.end()) ServerPins.erase(i);
}

Contract::Folder Capture(const Data::ChatFilter &filter) {
	auto result = Contract::Folder();
	result.flags = int(filter.flags().value()) & 255;
	result.color = filter.colorIndex() ? int(*filter.colorIndex()) : -1;
	result.staticTitle = filter.staticTitle();
	result.title = filter.titleText().text.toUtf8().toStdString();
	result.icon = filter.iconEmoji().toUtf8().toStdString();
	auto entities = std::vector<std::string>();
	for (const auto &entity : filter.titleText().entities) {
		if (entity.type() == EntityType::CustomEmoji) {
			entities.push_back(std::to_string(entity.offset()) + ':' + std::to_string(entity.length())
				+ ':' + std::to_string(Data::ParseCustomEmojiData(entity.data())));
		}
	}
	result.entities = Contract::Join(entities, ',');
	for (const auto &history : filter.always()) result.always.push_back(Peer(history->peer->id));
	for (const auto &history : filter.never()) result.never.push_back(Peer(history->peer->id));
	for (const auto &history : filter.pinned()) {
		const auto peer = Peer(history->peer->id);
		if (std::find(result.always.begin(), result.always.end(), peer) == result.always.end()) result.always.push_back(peer);
		std::erase(result.never, peer);
		result.pinned.push_back(peer);
	}
	return result;
}

Data::ChatFilter Native(not_null<Main::Session*> session, int id, const Contract::Folder &folder) {
	auto title = TextWithEntities{ QString::fromStdString(folder.title) };
	if (!folder.entities.empty()) {
		for (const auto &item : Contract::Split(folder.entities, ',')) {
			const auto parts = Contract::Split(item, ':');
			title.entities.push_back(EntityInText(EntityType::CustomEmoji,
				std::stoi(parts[0]), std::stoi(parts[1]), Data::SerializeCustomEmojiId(std::stoull(parts[2]))));
		}
	}
	auto always = base::flat_set<not_null<History*>>();
	auto never = base::flat_set<not_null<History*>>();
	auto pinned = std::vector<not_null<History*>>();
	for (const auto &text : folder.always) if (const auto peer = Peer(text)) always.insert(session->data().history(peer));
	for (const auto &text : folder.never) if (const auto peer = Peer(text)) never.insert(session->data().history(peer));
	for (const auto &text : folder.pinned) if (const auto peer = Peer(text)) pinned.push_back(session->data().history(peer));
	return Data::ChatFilter(id, { std::move(title), folder.staticTitle }, QString::fromStdString(folder.icon),
		folder.color < 0 ? std::nullopt : std::optional(uint8(folder.color)),
		Data::ChatFilter::Flag(folder.flags), std::move(always), std::move(pinned), std::move(never));
}

} // namespace

QString FieldTitle(std::string_view key) {
	if (Contract::FolderKey(key)) return Label(u"Локальная папка "_q, u"Local folder "_q) + QString::number(std::stoi(std::string(key.substr(6))) - 1);
	if (key == "FolderOptions") return Label(u"Локальные папки и теги"_q, u"Local folders and tags"_q);
	if (key == "FolderOrder") return Label(u"Порядок локальных папок"_q, u"Local folder order"_q);
	if (key == "ArchivePins") return Label(u"Закрепления в архиве"_q, u"Archive pins"_q);
	return Label(u"Закрепления в списке чатов"_q, u"Chat list pins"_q);
}

QString Display(std::string_view key, std::string_view value) {
	if (!Contract::Valid(key, value)) return Label(u"Некорректные настройки"_q, u"Invalid settings"_q);
	if (Contract::FolderKey(key)) {
		const auto folder = *Contract::ParseFolder(value);
		return folder.empty() ? Label(u"Пустая ячейка"_q, u"Empty slot"_q) : QString::fromStdString(folder.title);
	}
	if (key == "FolderOptions") return Contract::ParseOptions(value)->enabled
		? Label(u"Локальные папки включены"_q, u"Local folders enabled"_q)
		: Label(u"Локальные папки выключены"_q, u"Local folders disabled"_q);
	const auto count = key == "FolderOrder" ? Contract::ParseOrder(value)->size() : Contract::ParsePins(value)->size();
	return QString::number(count) + Label(u" элементов"_q, u" items"_q);
}

std::optional<std::string> State(const Account &account, std::string_view key) {
	if (account.userId <= 0 || !Core::IsAppLaunched() || !Contract::Owns(key)) return {};
	const auto value = Core::App().settings().readPref<QByteArray>(Key(account, key)).toStdString();
	return Contract::Valid(key, value) ? std::optional(value) : std::nullopt;
}

bool Enabled(not_null<Main::Session*> session) {
	const auto state = State(SettingsTransfer::Account(session), "FolderOptions");
	const auto options = state ? Contract::ParseOptions(*state) : std::nullopt;
	return options && options->enabled;
}

bool SetState(const Account &account, std::string_view key, std::string_view value, bool notify) {
	if (account.userId <= 0 || !Core::IsAppLaunched() || !Contract::Valid(key, value)) return false;
	const auto storage = Key(account, key);
	const auto previous = Core::App().settings().readPref<QByteArray>(storage);
	const auto next = QByteArray(value.data(), value.size());
	if (previous == next) return true;
	Core::App().settings().writePref<QByteArray>(storage, next);
	if (notify) {
		if (!Local::writeSettingsForImport() || !ServerSync::RecordAccountField(account, "premium." + std::string(key))) {
			Core::App().settings().writePref<QByteArray>(storage, previous);
			Core::App().saveSettingsDelayed();
			return false;
		}
		Premium::Notify(account);
	}
	return true;
}

bool SetEnabled(not_null<Main::Session*> session, bool enabled) {
	const auto account = SettingsTransfer::Account(session);
	const auto storage = Key(account, "FolderOptions");
	if (enabled && Core::App().settings().readPref<QByteArray>(storage, QByteArray("uninitialized")) == "uninitialized") {
		const auto list = session->data().chatsFilters().list();
		if (!session->data().chatsFilters().loaded() || list.size() > Contract::kFolders + 1) return false;
		auto order = std::vector<int>();
		auto id = 2;
		for (const auto &filter : list) {
			if (!filter.id()) { order.push_back(0); continue; }
			const auto value = Capture(filter).serialize();
			if (!SetState(account, Contract::Key(id), value)) return false;
			order.push_back(id++);
		}
		if (!SetState(account, "FolderOrder", Contract::Order(order))
			|| !SavePins(session, nullptr) || !SavePins(session, session->data().folder(1))) return false;
	}
	auto options = Contract::ParseOptions(Read(session, "FolderOptions"));
	if (!options) return false;
	options->enabled = enabled;
	return SetState(account, "FolderOptions", options->serialize());
}

bool Save(not_null<Main::Session*> session, const Data::ChatFilter &filter) {
	auto value = Capture(filter);
	if (value.empty()) return false;
	const auto key = Contract::Key(filter.id());
	const auto previous = Contract::ParseFolder(Read(session, key));
	if (previous) {
		for (const auto &peer : previous->always) if (peer[0] == 's') value.always.push_back(peer);
		for (const auto &peer : previous->never) if (peer[0] == 's') value.never.push_back(peer);
		for (const auto &peer : previous->pinned) if (peer[0] == 's') value.pinned.push_back(peer);
	}
	return SetState(SettingsTransfer::Account(session), key, value.serialize());
}

bool Remove(not_null<Main::Session*> session, FilterId id) {
	return SetState(SettingsTransfer::Account(session), Contract::Key(id), {});
}

bool SaveOrder(not_null<Main::Session*> session, const std::vector<FilterId> &order) {
	return SetState(SettingsTransfer::Account(session), "FolderOrder", Contract::Order(std::vector<int>(order.begin(), order.end())));
}

bool Tags(not_null<Main::Session*> session) {
	const auto options = Contract::ParseOptions(Read(session, "FolderOptions"));
	return options && options->tags;
}

bool SetTags(not_null<Main::Session*> session, bool tags) {
	auto options = Contract::ParseOptions(Read(session, "FolderOptions"));
	if (!options) return false;
	options->tags = tags;
	return SetState(SettingsTransfer::Account(session), "FolderOptions", options->serialize());
}

std::vector<Data::ChatFilter> Filters(not_null<Main::Session*> session) {
	Installed.try_emplace(Key(SettingsTransfer::Account(session), "FolderOptions"), "loaded");
	auto values = std::map<int, Data::ChatFilter>{ { 0, Data::ChatFilter() } };
	for (auto id = 2; id <= Contract::kFolders + 1; ++id) {
		const auto folder = Contract::ParseFolder(Read(session, Contract::Key(id)));
		if (folder && !folder->empty()) values.emplace(id, Native(session, id, *folder));
	}
	auto result = std::vector<Data::ChatFilter>();
	const auto order = Contract::ParseOrder(Read(session, "FolderOrder"));
	if (order) for (const auto id : *order) {
		const auto i = values.find(id);
		if (i != values.end()) { result.push_back(i->second); values.erase(i); }
	}
	for (const auto &[id, filter] : values) result.push_back(filter);
	return result;
}

bool Pinned(not_null<Main::Session*> session, Dialogs::Key key) {
	const auto name = key.history() && key.history()->folder() ? "ArchivePins" : "FolderPins";
	const auto peers = Contract::ParsePins(Read(session, name));
	return peers && std::find(peers->begin(), peers->end(), Peer(key)) != peers->end();
}

bool TogglePin(not_null<Main::Session*> session, Dialogs::Key key, bool pinned) {
	const auto name = key.history() && key.history()->folder() ? "ArchivePins" : "FolderPins";
	auto peers = Contract::ParsePins(Read(session, name));
	if (!peers || Peer(key).empty()) return false;
	std::erase(*peers, Peer(key));
	if (pinned) peers->insert(peers->begin(), Peer(key));
	return SetState(SettingsTransfer::Account(session), name, Contract::Pins(*peers));
}

bool SavePins(not_null<Main::Session*> session, Data::Folder *folder) {
	auto peers = std::vector<std::string>();
	for (const auto key : session->data().pinnedChatsOrder(folder)) {
		const auto peer = Peer(key);
		if (!peer.empty()) peers.push_back(peer);
	}
	const auto name = folder ? "ArchivePins" : "FolderPins";
	const auto previous = Contract::ParsePins(Read(session, name));
	if (previous) for (const auto &peer : *previous) if (peer[0] == 's') peers.push_back(peer);
	return SetState(SettingsTransfer::Account(session), name, Contract::Pins(peers));
}

void RestorePins(not_null<Main::Session*> session) {
	if (RestoringPins || !Enabled(session)) return;
	Installed.try_emplace(Key(SettingsTransfer::Account(session), "FolderOptions"), "loaded");
	RestoringPins = true;
	for (auto archive = 0; archive <= 1; ++archive) {
		const auto folder = archive ? session->data().folder(1).get() : nullptr;
		const auto peers = Contract::ParsePins(Read(session, archive ? "ArchivePins" : "FolderPins"));
		if (!peers) continue;
		auto entries = std::vector<Dialogs::Key>();
		auto list = QVector<MTPDialogPeer>();
		for (const auto &text : *peers) {
			if (text == "a1" && !archive) {
				entries.push_back(session->data().folder(1));
				list.push_back(MTP_dialogPeerFolder(MTP_int(1)));
			} else if (const auto id = Peer(text)) {
				const auto history = session->data().historyLoaded(id);
				if (!history || !history->folderKnown() || history->folder() != folder) continue;
				entries.push_back(history);
				list.push_back(MTP_dialogPeer(peerToMTP(id)));
			}
		}
		const auto pinned = session->data().chatsList(folder)->pinned();
		pinned->setLimit(Contract::kPeers);
		if (pinned->order() != entries) pinned->applyList(&session->data(), list);
	}
	RestoringPins = false;
}

void Refresh(not_null<Main::Session*> session) {
	const auto account = SettingsTransfer::Account(session);
	const auto scope = Key(account, "FolderOptions");
	if (!Enabled(session)) {
		if (Installed.erase(scope)) {
			RestoreServerPins(session, scope);
			session->data().chatsFilters().reloadLocal();
			session->api().requestPinnedDialogs(nullptr);
			session->api().requestPinnedDialogs(session->data().folder(1));
		}
		return;
	}
	if (!Installed.count(scope)) RememberServerPins(session, scope);
	auto signature = Read(session, "FolderOptions") + '\n' + Read(session, "FolderOrder")
		+ '\n' + Read(session, "FolderPins") + '\n' + Read(session, "ArchivePins");
	for (auto id = 2; id <= Contract::kFolders + 1; ++id) {
		const auto state = Read(session, Contract::Key(id));
		signature += '\n' + std::to_string(state.size()) + ':' + state;
	}
	if (Installed[scope] == signature) return;
	Installed[scope] = std::move(signature);
	session->data().chatsFilters().reloadLocal();
	RestorePins(session);
}

} // namespace Unigram::LocalFolders
