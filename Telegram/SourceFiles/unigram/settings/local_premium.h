#pragma once

#include "unigram/contracts/unigram_local_premium.h"
#include "unigram/contracts/unigram_quick_reply.h"
#include "unigram/contracts/unigram_settings_file.h"
#include "rpl/producer.h"

namespace Main { class Session; }
class PeerData;

namespace Unigram::Premium {

using Config = Contract::Config;
using Account = Sync::File::Account;

[[nodiscard]] Config Get(const Account &account);
[[nodiscard]] Config Get(not_null<Main::Session*> session);
[[nodiscard]] Config ForPeer(const PeerData *peer);
[[nodiscard]] bool Badge(const PeerData *peer);
[[nodiscard]] bool Editor(not_null<Main::Session*> session);
[[nodiscard]] bool AiEditor(not_null<Main::Session*> session);
[[nodiscard]] std::optional<std::string> State(const Account &account);
[[nodiscard]] bool SetState(const Account &account, std::string_view value, bool notify = true);
[[nodiscard]] bool Set(not_null<Main::Session*> session, const Config &config);
void Notify(const Account &account);
[[nodiscard]] rpl::producer<Account> Changes();
[[nodiscard]] QString Display(std::string_view value);
[[nodiscard]] std::optional<std::string> ReplyState(const Account &account, std::string_view key);
[[nodiscard]] Replies::Reply QuickReply(not_null<Main::Session*> session, int slot);
[[nodiscard]] bool SetReplyState(const Account &account, std::string_view key, std::string_view value, bool notify = true);
[[nodiscard]] bool SetReply(not_null<Main::Session*> session, int slot, const Replies::Reply &reply);

} // namespace Unigram::Premium
