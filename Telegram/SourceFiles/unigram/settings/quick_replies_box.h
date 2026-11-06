#pragma once

namespace Main { class SessionShow; }
namespace Ui { class InputField; class PopupMenu; }
class History;

namespace Unigram::Premium {

void ShowQuickReplies(std::shared_ptr<Main::SessionShow> show);
void AddInputQuickReplyAction(
	not_null<Ui::PopupMenu*> menu,
	std::shared_ptr<Main::SessionShow> show,
	not_null<Ui::InputField*> field,
	Fn<History*()> history);
void InstallQuickReplies(
	std::shared_ptr<Main::SessionShow> show,
	not_null<Ui::InputField*> field,
	Fn<History*()> history);

} // namespace Unigram::Premium
