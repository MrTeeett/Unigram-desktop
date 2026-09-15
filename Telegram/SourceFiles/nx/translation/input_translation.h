#pragma once
class History;
namespace ChatHelpers { class Show; }
namespace Ui { class PopupMenu; class InputField; }
namespace Nx::Translation {
void AddInputTranslationActions(not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<ChatHelpers::Show> show, not_null<Ui::InputField*> field,
	History *history, bool selection = false);
void InstallInputTranslation(std::shared_ptr<ChatHelpers::Show> show,
	not_null<Ui::InputField*> field, Fn<History*()> history);
} // namespace Nx::Translation
