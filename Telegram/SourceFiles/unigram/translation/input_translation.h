#pragma once
class History;
namespace Main { class SessionShow; }
namespace Ui { class PopupMenu; class InputField; }
namespace Unigram::Translation {
void AddInputTranslationActions(not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show, not_null<Ui::InputField*> field,
	History *history, bool selection = false);
void InstallInputTranslation(std::shared_ptr<Main::SessionShow> show,
	not_null<Ui::InputField*> field, Fn<History*()> history);
[[nodiscard]] bool CanTranslateSelection(not_null<Ui::InputField*> field);
void TranslateSelection(not_null<Ui::InputField*> field);
} // namespace Unigram::Translation
