#include "unigram/settings/ghost_mode.h"
#include "unigram/settings/ghost_requests.h"

#include "apiwrap.h"
#include "base/call_delayed.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_peer.h"
#include "data/data_channel.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "mtproto/mtp_instance.h"
#include "mtproto/mtproto_response.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "rpl/event_stream.h"
#include "storage/localstorage.h"

#include <set>

namespace Unigram::Ghost {
namespace {

constexpr auto kOfflineDelay = crl::time(1000);
rpl::event_stream<Account> Changed;
std::set<std::pair<MTP::Instance*, mtpRequestId>> AuthorizedReads;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

std::string StorageKey(const Account &account) {
	return "nx-ghost-v1/" + ServerSync::Wire::Scope(account).toStdString();
}

Main::Session *SessionFor(not_null<MTP::Instance*> instance) {
	if (!Core::IsAppLaunched()) return nullptr;
	for (const auto &entry : Core::App().domain().accounts()) {
		const auto account = entry.account.get();
		if (account->sessionExists() && &account->mtp() == instance) return &account->session();
	}
	return nullptr;
}

void UpdatePresence(not_null<Main::Session*> session) {
	session->api().request(MTPaccount_UpdateStatus(MTP_bool(
		Get(session).hides(Contract::kOnline)
			|| !Core::App().hasActiveWindow(session)))).send();
}

std::string Key(const MTPInputPeer &peer, not_null<Main::Session*> session) {
	switch (peer.type()) {
	case mtpc_inputPeerSelf: return "user:" + std::to_string(session->userId().bare);
	case mtpc_inputPeerUser: return "user:" + std::to_string(peer.c_inputPeerUser().vuser_id().v);
	case mtpc_inputPeerUserFromMessage: return "user:" + std::to_string(peer.c_inputPeerUserFromMessage().vuser_id().v);
	case mtpc_inputPeerChat: return "chat:" + std::to_string(peer.c_inputPeerChat().vchat_id().v);
	case mtpc_inputPeerChannel: return "channel:" + std::to_string(peer.c_inputPeerChannel().vchannel_id().v);
	case mtpc_inputPeerChannelFromMessage: return "channel:" + std::to_string(peer.c_inputPeerChannelFromMessage().vchannel_id().v);
	default: return {};
	}
}

void ReadAfterSend(not_null<Main::Session*> session, const MTPInputPeer &peer) {
	const auto id = Key(peer, session);
	const auto config = Get(session);
	if (config.readsAfterSend(id)) {
		const auto colon = id.find(':');
		const auto bare = colon == std::string::npos ? std::nullopt : Contract::Number(std::string_view(id).substr(colon + 1));
		if (!bare) return;
		const auto peerId = id.starts_with("user:") ? PeerId(UserId(*bare))
			: id.starts_with("chat:") ? PeerId(ChatId(*bare)) : PeerId(ChannelId(*bare));
		const auto history = session->data().historyLoaded(peerId);
		if (history && history->lastMessage()) {
			const auto maxId = history->lastMessage()->id;
			if (maxId > 0) {
				const auto read = crl::guard(session, [=] {
					if (const auto current = session->data().historyLoaded(peerId)) {
						current->inboxRead(maxId);
					}
				});
				const auto requestId = MTP::details::GetNextRequestId();
				AuthorizedReads.emplace(&session->mtp(), requestId);
				if (peer.type() == mtpc_inputPeerChannel || peer.type() == mtpc_inputPeerChannelFromMessage) {
					auto handler = MTP::ResponseHandler();
					handler.done = crl::guard(session, [=](const MTP::Response &response) {
						auto from = response.reply.constData();
						auto result = MTPBool();
						if (!result.read(from, from + response.reply.size())) return false;
						if (mtpIsTrue(result)) read();
						return true;
					});
					session->mtp().send(MTPchannels_ReadHistory(
						history->peer->asChannel()->inputChannel(), MTP_int(maxId)),
						std::move(handler), 0, 0, 0, requestId);
				} else {
					auto handler = MTP::ResponseHandler();
					handler.done = crl::guard(session, [=](const MTP::Response &response) {
						auto from = response.reply.constData();
						auto result = MTPmessages_AffectedMessages();
						if (!result.read(from, from + response.reply.size())) return false;
						if (const auto current = session->data().historyLoaded(peerId)) {
							session->api().applyAffectedMessages(current->peer, result);
						}
						read();
						return true;
					});
					session->mtp().send(MTPmessages_ReadHistory(peer, MTP_int(maxId)),
						std::move(handler), 0, 0, 0, requestId);
				}
				AuthorizedReads.erase({ &session->mtp(), requestId });
			}
		}
	}
	if (config.offlineAfterSend(id)) {
		base::call_delayed(kOfflineDelay, session, [=] {
			if (Get(session).offlineAfterSend(id)) {
				session->api().request(MTPaccount_UpdateStatus(MTP_bool(true))).send();
			}
		});
	}
}

void WrapSend(
		not_null<Main::Session*> session,
		const MTPInputPeer &peer,
		MTP::ResponseHandler &callbacks) {
	const auto config = Get(session);
	const auto key = Key(peer, session);
	if (!config.readsAfterSend(key) && !config.offlineAfterSend(key)) return;
	auto after = crl::guard(session, [=] { ReadAfterSend(session, peer); });
	callbacks.done = [done = std::move(callbacks.done), after = std::move(after)](
			const MTP::Response &response) mutable {
		const auto result = done ? done(response) : true;
		if (result) after();
		return result;
	};
}

} // namespace

std::optional<std::string> State(const Account &account) {
	if (account.userId <= 0) return std::nullopt;
	const auto value = Core::App().settings().readPref<QByteArray>(StorageKey(account)).toStdString();
	const auto parsed = Contract::Parse(value);
	return parsed ? std::make_optional(parsed->serialize()) : std::nullopt;
}

Config Get(const Account &account) {
	const auto state = State(account);
	if (state) return *Contract::Parse(*state);
	return Config{ Contract::kAll, 0, false, {} };
}

Config Get(not_null<Main::Session*> session) {
	return Get(SettingsTransfer::Account(session));
}

bool SetState(const Account &account, std::string_view value, bool notify) {
	if (account.userId <= 0 || !Contract::Parse(value)) return false;
	const auto previous = Core::App().settings().readPref<QByteArray>(StorageKey(account));
	const auto next = QByteArray(value.data(), value.size());
	if (previous == next) return true;
	Core::App().settings().writePref<QByteArray>(StorageKey(account), next);
	if (notify) {
		if (!Local::writeSettingsForImport() || !ServerSync::RecordGhost(account)) {
			Core::App().settings().writePref<QByteArray>(StorageKey(account), previous);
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

void Notify(const Account &account) {
	Changed.fire_copy(account);
	if (!Core::IsAppLaunched()) return;
	for (const auto &entry : Core::App().domain().accounts()) {
		if (entry.account->sessionExists()) {
			const auto session = &entry.account->session();
			if (SettingsTransfer::Account(session).matches(account)) UpdatePresence(session);
		}
	}
}

rpl::producer<Account> Changes() { return Changed.events(); }

std::string PeerKey(not_null<PeerData*> peer) {
	return peer->isUser() ? "user:" + std::to_string(peerToUser(peer->id).bare)
		: peer->isChat() ? "chat:" + std::to_string(peerToChat(peer->id).bare)
		: "channel:" + std::to_string(peerToChannel(peer->id).bare);
}

bool KeepUnread(not_null<PeerData*> peer) {
	return Get(&peer->session()).blocksRead(PeerKey(peer));
}

QString Status(const Config &config) {
	return config.active() ? Label(u"Включён"_q, u"On"_q)
		: config.mask ? Label(u"Настроен частично"_q, u"Partially enabled"_q)
		: Label(u"Выключен"_q, u"Off"_q);
}

QString Display(std::string_view value) {
	const auto config = Contract::Parse(value);
	return config ? Status(*config) + Label(u" · исключений: "_q, u" · exceptions: "_q)
		+ QString::number(config->exceptions.size()) : Label(u"Некорректные настройки"_q, u"Invalid settings"_q);
}

std::optional<mtpBuffer> Intercept(
		not_null<MTP::Instance*> instance,
		MTP::details::SerializedRequest &request,
		MTP::ResponseHandler &callbacks,
		mtpRequestId requestId) {
	if (!Relevant(request)) return std::nullopt;
	const auto session = SessionFor(instance);
	if (!session) return std::nullopt;
	const auto authorized = AuthorizedReads.erase({ instance.get(), requestId }) != 0;
	auto prepared = Prepare(Get(session), request, session->userId().bare, authorized, [=](int32 id) {
		const auto item = session->data().nonChannelMessage(MsgId(id));
		return item ? PeerKey(item->history()->peer) : std::string();
	});
	if (prepared.sentPeer) WrapSend(session, *prepared.sentPeer, callbacks);
	return std::move(prepared.response);
}

} // namespace Unigram::Ghost
