#pragma once

#include "nx/contracts/nx_settings_file.h"
#include "nx/secrets/secret_store.h"

namespace Main { class Session; }

namespace Nx::BotSync {

struct Result {
	QString message;
	std::optional<Sync::File::Document> document;
};

using Callback = Fn<void(Result)>;
using Progress = Fn<void(QString, int, int)>;
using OperationId = std::uint64_t;

void Start();
[[nodiscard]] bool Configured(not_null<Main::Session*> session);
[[nodiscard]] bool Enabled(not_null<Main::Session*> session);
[[nodiscard]] QString Status();
OperationId Configure(not_null<Main::Session*> session,
	std::shared_ptr<Secrets::Value> password, Progress progress, Callback done);
OperationId Send(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId Receive(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId Delete(not_null<Main::Session*> session, Progress progress, Callback done);
OperationId SetEnabled(not_null<Main::Session*> session, bool enabled,
	Progress progress, Callback done);
void Forget(not_null<Main::Session*> session, Callback done);
void Cancel(OperationId id);

} // namespace Nx::BotSync
