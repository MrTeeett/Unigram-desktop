#pragma once

namespace Ui {
class InputField;
class Show;
} // namespace Ui
namespace Main { class Session; }

namespace Unigram::Chats {

void SetupFormatting(not_null<Ui::InputField*> field,
	std::shared_ptr<Ui::Show> show, not_null<Main::Session*> session);
[[nodiscard]] QStringList FormattingOrder();
[[nodiscard]] QString FormattingTitle(const QString &name);

} // namespace Unigram::Chats
