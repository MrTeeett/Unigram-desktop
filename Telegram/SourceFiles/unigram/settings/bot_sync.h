#pragma once

#include "unigram/contracts/unigram_settings_file.h"
#include "unigram/secrets/secret_store.h"
#include "rpl/producer.h"

namespace Main { class Session; }

namespace Unigram::BotSync {

struct Result {
	QString message;
	std::optional<Sync::File::Document> document;
	Fn<void()> prepareApply;
	Fn<void()> applied;
	Fn<void()> reviewClosed;
};

using Callback = Fn<void(Result)>;
using Progress = Fn<void(QString, int, int)>;
using OperationId = std::uint64_t;

void Start();
[[nodiscard]] bool Configured(not_null<Main::Session*> session);
[[nodiscard]] bool Enabled(not_null<Main::Session*> session);
[[nodiscard]] QString Status();
[[nodiscard]] QString Status(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> StatusChanges();
[[nodiscard]] bool ReceiveEnabled(not_null<Main::Session*> session);
[[nodiscard]] int IntervalMinutes(not_null<Main::Session*> session);
[[nodiscard]] qint64 LastCheck(not_null<Main::Session*> session);
[[nodiscard]] qint64 NextCheck(not_null<Main::Session*> session);
[[nodiscard]] bool SetInterval(not_null<Main::Session*> session, int minutes);
OperationId SetReceiveEnabled(not_null<Main::Session*> session, bool enabled,
	Progress progress, Callback done);
OperationId Configure(not_null<Main::Session*> session,
	std::shared_ptr<Secrets::Value> password, Progress progress, Callback done);
OperationId Send(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId Receive(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId Delete(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId SetEnabled(not_null<Main::Session*> session, bool enabled,
	Progress progress, Callback done);
void Forget(not_null<Main::Session*> session, Callback done);
void Cancel(OperationId id);

} // namespace Unigram::BotSync
