#pragma once

#include "unigram/contracts/unigram_ghost_mode.h"
#include "unigram/contracts/unigram_settings_file.h"
#include "mtproto/core_types.h"
#include "rpl/producer.h"

namespace Main { class Session; }
namespace MTP {
class Instance;
struct ResponseHandler;
namespace details { class SerializedRequest; }
} // namespace MTP
class PeerData;

namespace Unigram::Ghost {

using Config = Contract::Config;
using Account = Sync::File::Account;

[[nodiscard]] Config Get(const Account &account);
[[nodiscard]] Config Get(not_null<Main::Session*> session);
[[nodiscard]] std::optional<std::string> State(const Account &account);
[[nodiscard]] bool SetState(const Account &account, std::string_view value, bool notify = true);
[[nodiscard]] bool Set(not_null<Main::Session*> session, const Config &config);
void Notify(const Account &account);
[[nodiscard]] rpl::producer<Account> Changes();
[[nodiscard]] std::string PeerKey(not_null<PeerData*> peer);
[[nodiscard]] bool KeepUnread(not_null<PeerData*> peer);
[[nodiscard]] QString Status(const Config &config);
[[nodiscard]] QString Display(std::string_view value);
[[nodiscard]] std::optional<mtpBuffer> Intercept(
	not_null<MTP::Instance*> instance,
	MTP::details::SerializedRequest &request,
	MTP::ResponseHandler &callbacks,
	mtpRequestId requestId);

} // namespace Unigram::Ghost
