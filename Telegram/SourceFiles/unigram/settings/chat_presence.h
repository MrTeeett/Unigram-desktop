#pragma once

#include <QtGui/QColor>

class PeerData;
class UserData;
namespace Ui { class RpWidget; }

namespace Unigram::Chats {

[[nodiscard]] bool DialogPresenceShown(not_null<UserData*> user, TimeId now);
[[nodiscard]] QColor DialogPresenceColor(PeerData *peer, bool active);
void InstallPresenceUpdates(not_null<Ui::RpWidget*> view, Fn<void()> repaint);

} // namespace Unigram::Chats
