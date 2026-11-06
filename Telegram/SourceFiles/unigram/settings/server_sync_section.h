#pragma once

#include <QtCore/QString>

namespace Window { class SessionController; }
namespace Unigram::Settings {
enum class ServerCloudAction { Send, Restore, Delete, Automatic };
void ShowServerSync(not_null<Window::SessionController*> controller);
void PerformServerCloudAction(
	not_null<Window::SessionController*> controller,
	ServerCloudAction action,
	Fn<void(QString)> changed);
enum class ServerSetupMode { Install, Update, Manage, Uninstall };
void ShowServerSetup(not_null<Window::SessionController*> controller, ServerSetupMode mode = ServerSetupMode::Install);
} // namespace Unigram::Settings
