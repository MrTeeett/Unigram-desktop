#pragma once

#include "mtproto/facade.h"

class HistoryItem;

namespace Main { class Session; }
namespace Window { class SessionController; }

namespace Nx::History {

enum class Kind { Observed, Deleted, Revision, Bookmark };

void Observe(
	not_null<Main::Session*> session,
	const MTPMessage &message,
	not_null<HistoryItem*> item);
void Edited(not_null<HistoryItem*> item, const MTPMessage &incoming);
void Deleted(
	not_null<Main::Session*> session,
	PeerId peer,
	const QVector<MTPint> &ids);
void Logout(not_null<Main::Session*> session);
void Reset(not_null<Window::SessionController*> controller);
void Show(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Kind kind,
	MsgId message = MsgId(),
	MsgId topic = MsgId());
void Bookmark(
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);
void ClearDeleted(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);
void DeleteOwn(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	MsgId topic = MsgId());

} // namespace Nx::History
