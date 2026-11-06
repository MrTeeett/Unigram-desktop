#include "unigram/settings/chat_forward.h"

#include "unigram/settings/chat_settings.h"
#include "data/data_drafts.h"
#include "data/data_session.h"
#include "history/history_inner_widget.h"
#include "history/history_item.h"
#include "history/history_item_helpers.h"
#include "history/view/controls/history_view_forward_panel.h"
#include "history/view/history_view_context_menu.h"
#include "history/view/history_view_cursor_state.h"
#include "history/view/history_view_list_widget.h"
#include "main/main_session.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_peer_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"

namespace Unigram::Chats {
namespace {

bool CanForwardWithoutAuthor(
		not_null<Main::Session*> session,
		const MessageIdsList &ids,
		const Fn<bool(HistoryItem*)> &hasCopyRestriction) {
	const auto items = session->data().idsToItems(ids);
	return !ids.empty()
		&& items.size() == ids.size()
		&& ranges::all_of(items, [&](not_null<HistoryItem*> item) {
			return item->allowsForward()
				&& !IsAnchoredEphemeral(item)
				&& (!hasCopyRestriction || !hasCopyRestriction(item));
		})
		&& HistoryView::Controls::CanHideForwardAuthor(session, items);
}

void AddForwardAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionNavigation*> navigation,
		not_null<QWidget*> context,
		MessageIdsList ids,
		Fn<void()> successCallback,
		Fn<bool(HistoryItem*)> hasCopyRestriction = nullptr) {
	const auto session = &navigation->session();
	if (!Bool(u"NoQuoteForward"_q)
		|| !CanForwardWithoutAuthor(session, ids, hasCopyRestriction)) {
		return;
	}
	menu->addAction(
		Localized(Metadata(u"NoQuoteForward"_q)[u"title"_q].toObject()),
		crl::guard(context, [=] {
			if (!CanForwardWithoutAuthor(session, ids, hasCopyRestriction)) {
				return;
			}
			Window::ShowForwardMessagesBox(navigation, Data::ForwardDraft{
				.ids = ids,
				.options = Data::ForwardOptions::NoSenderNames,
			}, crl::guard(context, [=] {
				if (successCallback) {
					successCallback();
				}
			}));
		}),
		&st::menuIconForward);
}

} // namespace

void AddNoAuthorForwardAction(
		not_null<Ui::PopupMenu*> menu,
		const HistoryView::ContextMenuRequest &request,
		not_null<HistoryView::ListWidget*> list) {
	const auto selected = !request.selectedItems.empty();
	auto ids = MessageIdsList();
	if (selected) {
		if (!request.overSelection) {
			return;
		}
		for (const auto &item : request.selectedItems) {
			ids.push_back(item.msgId);
		}
	} else if (const auto item = request.item) {
		const auto asGroup = Bool(u"GroupedMessageMenu"_q)
			&& request.pointState != HistoryView::PointState::GroupPart;
		ids = asGroup
			? list->session().data().itemOrItsGroup(item)
			: MessageIdsList{ item->fullId() };
	}
	AddForwardAction(menu, request.navigation, list, std::move(ids), [=] {
		if (selected) {
			list->cancelSelection();
		}
	}, [=](HistoryItem *item) {
		return list->hasCopyRestriction(item);
	});
}

void AddNoAuthorForwardAction(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionNavigation*> navigation,
		not_null<HistoryInner*> inner,
		HistoryItem *item,
		bool asGroup) {
	auto ids = !item
		? inner->getSelectedForwardItems()
		: (asGroup && Bool(u"GroupedMessageMenu"_q))
		? navigation->session().data().itemOrItsGroup(item)
		: MessageIdsList{ item->fullId() };
	AddForwardAction(menu, navigation, inner, std::move(ids), [=] {
		if (!item) {
			inner->clearSelected();
		}
	});
}

} // namespace Unigram::Chats
