#pragma once

#include "nx/contracts/nx_settings_file.h"
#include "rpl/producer.h"
#include <QtCore/QString>

namespace Main { class Session; }

namespace Nx::ServerSync {

struct Result {
	QString message;
	QString code;
	std::optional<Sync::File::Preview> preview;
};
using Callback = Fn<void(Result)>;
void Start();
void Cancel();
void Forget(not_null<Main::Session*> session, Callback done);
[[nodiscard]] bool Enabled(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> StateChanges();
void SetEnabled(not_null<Main::Session*> session, bool enabled, Callback done);
[[nodiscard]] bool HistoryEnabled(not_null<Main::Session*> session);
void SetHistoryEnabled(not_null<Main::Session*> session, bool enabled, Callback done);
void ClearData(not_null<Main::Session*> session, Callback done);
void PauseForServer(not_null<Main::Session*> session, QString pin, Callback done);
void Connect(not_null<Main::Session*> session, QString code, Callback done);
void DeviceRequest(not_null<Main::Session*> session, Callback done);
void AddDevice(not_null<Main::Session*> session, QString request, Callback done);
void Ping(not_null<Main::Session*> session, Callback done);
void Synchronize(not_null<Main::Session*> session, bool review, bool publishLocal, Callback done);
void Apply(not_null<Main::Session*> session, Sync::File::Preview preview, std::set<std::string> approved, Callback done);

} // namespace Nx::ServerSync
