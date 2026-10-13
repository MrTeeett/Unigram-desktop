#pragma once

#include "rpl/producer.h"

#include <QtCore/QString>

namespace Main { class Session; }

namespace Nx::CloudSync {

enum class Backend { Bot, Server };

[[nodiscard]] Backend CurrentBackend(not_null<Main::Session*> session);
[[nodiscard]] QString BackendTitle(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> BackendChanges();
void SelectBackend(
	not_null<Main::Session*> session,
	Backend backend,
	Fn<void(bool)> done);

} // namespace Nx::CloudSync
