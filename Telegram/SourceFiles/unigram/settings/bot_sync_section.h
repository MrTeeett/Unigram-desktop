#pragma once

#include <QtCore/QString>

namespace Window { class SessionController; }

namespace Unigram::Settings {
enum class BotCloudAction { Send, Restore, Delete, Automatic };
void ShowBotSync(not_null<Window::SessionController*> controller);
void PerformBotCloudAction(
	not_null<Window::SessionController*> controller,
	BotCloudAction action,
	Fn<void()> changed);
[[nodiscard]] QString BotCloudStatus(not_null<Window::SessionController*> controller);
} // namespace Unigram::Settings
