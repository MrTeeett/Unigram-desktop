#pragma once

class HistoryInner;
class HistoryItem;

namespace HistoryView {
struct ContextMenuRequest;
class ListWidget;
} // namespace HistoryView

namespace Ui {
class PopupMenu;
} // namespace Ui

namespace Window {
class SessionNavigation;
} // namespace Window

namespace Unigram::Chats {

void AddNoAuthorForwardAction(
	not_null<Ui::PopupMenu*> menu,
	const HistoryView::ContextMenuRequest &request,
	not_null<HistoryView::ListWidget*> list);

void AddNoAuthorForwardAction(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionNavigation*> navigation,
	not_null<HistoryInner*> inner,
	HistoryItem *item = nullptr,
	bool asGroup = false);

} // namespace Unigram::Chats
