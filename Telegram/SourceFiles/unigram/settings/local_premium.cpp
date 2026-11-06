#include "unigram/settings/local_premium.h"
#include "unigram/settings/local_folders.h"

#include "base/call_delayed.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_changes.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "rpl/event_stream.h"
#include "storage/localstorage.h"

#include <map>

namespace Unigram::Premium {
namespace {

rpl::event_stream<Account> Changed;
std::map<std::pair<std::int64_t, bool>, Config> Cached;

std::string Key(const Account &account) {
	return "nx-premium-v1/" + ServerSync::Wire::Scope(account).toStdString();
}

void Expire(const Account &account, const Config &config) {
	const auto now = base::unixtime::now();
	if (!config.enabled || !config.emojiId || config.until <= now) return;
	base::call_delayed(crl::time(config.until - now) * 1000, &Core::App(), [=] {
		const auto current = Get(account);
		if (current.emojiId == config.emojiId && current.until == config.until) Notify(account);
	});
}

} // namespace

std::optional<std::string> State(const Account &account) {
	if (account.userId <= 0 || !Core::IsAppLaunched()) return std::nullopt;
	const auto value = Core::App().settings().readPref<QByteArray>(Key(account)).toStdString();
	const auto config = Contract::Parse(value);
	return config ? std::make_optional(config->serialize()) : std::nullopt;
}

Config Get(const Account &account) {
	if (account.userId <= 0 || !Core::IsAppLaunched()) return Config();
	const auto key = std::make_pair(account.userId, account.test);
	const auto i = Cached.find(key);
	if (i != Cached.end()) return i->second;
	const auto state = State(account);
	const auto config = state ? *Contract::Parse(*state) : Config();
	Cached.emplace(key, config);
	Expire(account, config);
	return config;
}

Config Get(not_null<Main::Session*> session) {
	return Get(SettingsTransfer::Account(session));
}

Config ForPeer(const PeerData *peer) {
	return peer && peer->isSelf() ? Get(&peer->session()) : Config();
}

bool Badge(const PeerData *peer) { return ForPeer(peer).has(Contract::kBadge); }
bool Editor(not_null<Main::Session*> session) { return Get(session).has(Contract::kEditor); }
bool AiEditor(not_null<Main::Session*> session) { return Get(session).has(Contract::kAiEditor); }

bool SetState(const Account &account, std::string_view value, bool notify) {
	if (account.userId <= 0 || !Contract::Parse(value)) return false;
	const auto key = Key(account);
	const auto previous = Core::App().settings().readPref<QByteArray>(key);
	const auto next = QByteArray(value.data(), value.size());
	if (previous == next) return true;
	Core::App().settings().writePref<QByteArray>(key, next);
	Cached.erase(std::make_pair(account.userId, account.test));
	if (notify) {
		if (!Local::writeSettingsForImport() || !ServerSync::RecordAccountField(account, Contract::kFieldId)) {
			Core::App().settings().writePref<QByteArray>(key, previous);
			Cached.erase(std::make_pair(account.userId, account.test));
			Core::App().saveSettingsDelayed();
			return false;
		}
		Notify(account);
	}
	return true;
}

bool Set(not_null<Main::Session*> session, const Config &config) {
	return config.valid() && SetState(SettingsTransfer::Account(session), config.serialize());
}

std::optional<std::string> ReplyState(const Account &account, std::string_view key) {
	if (account.userId <= 0 || !Core::IsAppLaunched() || Replies::Slot(key) < 1) return std::nullopt;
	const auto value = Core::App().settings().readPref<QByteArray>(Key(account) + "." + std::string(key)).toStdString();
	const auto reply = Replies::Parse(value);
	return reply ? std::make_optional(reply->serialize()) : std::nullopt;
}

Replies::Reply QuickReply(not_null<Main::Session*> session, int slot) {
	const auto state = ReplyState(SettingsTransfer::Account(session), Replies::Key(slot));
	return state ? *Replies::Parse(*state) : Replies::Reply();
}

bool SetReplyState(const Account &account, std::string_view key, std::string_view value, bool notify) {
	if (account.userId <= 0 || !Core::IsAppLaunched()
		|| Replies::Slot(key) < 1 || !Replies::Parse(value)) return false;
	const auto storage = Key(account) + "." + std::string(key);
	const auto previous = Core::App().settings().readPref<QByteArray>(storage);
	const auto next = QByteArray(value.data(), value.size());
	if (previous == next) return true;
	Core::App().settings().writePref<QByteArray>(storage, next);
	if (notify) {
		if (!Local::writeSettingsForImport()
			|| !ServerSync::RecordAccountField(account, "premium." + std::string(key))) {
			Core::App().settings().writePref<QByteArray>(storage, previous);
			Core::App().saveSettingsDelayed();
			return false;
		}
		Notify(account);
	}
	return true;
}

bool SetReply(not_null<Main::Session*> session, int slot, const Replies::Reply &reply) {
	return SetReplyState(SettingsTransfer::Account(session), Replies::Key(slot), reply.serialize());
}

void Notify(const Account &account) {
	Cached.erase(std::make_pair(account.userId, account.test));
	Changed.fire_copy(account);
	for (const auto &entry : Core::App().domain().accounts()) {
		if (const auto session = entry.account->maybeSession()) {
			if (!SettingsTransfer::Account(session).matches(account)) continue;
			LocalFolders::Refresh(session);
			using Flag = Data::PeerUpdate::Flag;
			session->changes().peerUpdated(session->user(), Flag::Color | Flag::ColorProfile
				| Flag::BackgroundEmoji | Flag::EmojiStatus | Flag::Photo);
		}
	}
}

rpl::producer<Account> Changes() { return Changed.events(); }

QString Display(std::string_view value) {
	const auto config = Contract::Parse(value);
	return General::Localized(config && config->enabled
		? QJsonObject{ { u"ru"_q, u"Локальный Premium включён"_q }, { u"en"_q, u"Local Premium enabled"_q } }
		: QJsonObject{ { u"ru"_q, u"Локальный Premium выключен"_q }, { u"en"_q, u"Local Premium disabled"_q } });
}

} // namespace Unigram::Premium
