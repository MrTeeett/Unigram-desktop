#include "unigram/settings/chat_presence.h"

#include "unigram/settings/chat_presence_color.h"
#include "unigram/settings/chat_settings.h"
#include "base/timer_rpl.h"
#include "base/unixtime.h"
#include "data/data_peer_values.h"
#include "data/data_user.h"
#include "ui/rp_widget.h"
#include "styles/style_dialogs.h"

namespace Unigram::Chats {
namespace {

[[nodiscard]] QColor PresenceColor(
		not_null<UserData*> user,
		TimeId now,
		QColor online) {
	return (user->isSelf() || user->isBot() || user->isServiceUser())
		? QColor()
		: LastSeenColor(user->lastseen(), now, online, Bool(u"ShowOnlineStatus"_q));
}

} // namespace

bool DialogPresenceShown(not_null<UserData*> user, TimeId now) {
	return Data::IsUserOnline(user, now)
		|| PresenceColor(user, now, st::dialogsOnlineBadgeFg->c).isValid();
}

QColor DialogPresenceColor(PeerData *peer, bool active) {
	const auto online = (active
		? st::dialogsOnlineBadgeFgActive
		: st::dialogsOnlineBadgeFg)->c;
	const auto user = peer ? peer->asUser() : nullptr;
	const auto color = user
		? PresenceColor(user, base::unixtime::now(), online)
		: QColor();
	return color.isValid() ? color : online;
}

void InstallPresenceUpdates(not_null<Ui::RpWidget*> view, Fn<void()> repaint) {
	Changes() | rpl::on_next([=] {
		repaint();
	}, view->lifetime());
	base::timer_each(30 * crl::time(1000)) | rpl::on_next([=] {
		if (view->isVisible() && Bool(u"ShowOnlineStatus"_q)) {
			repaint();
		}
	}, view->lifetime());
}

} // namespace Unigram::Chats
