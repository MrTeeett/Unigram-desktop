#pragma once

namespace Window { class SessionController; }
namespace Nx::Settings {
void ShowServerSync(not_null<Window::SessionController*> controller);
enum class ServerSetupMode { Install, Update, Uninstall };
void ShowServerSetup(not_null<Window::SessionController*> controller, ServerSetupMode mode = ServerSetupMode::Install);
} // namespace Nx::Settings
