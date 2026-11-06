#pragma once

#include "mtproto/facade.h"
#include "rpl/producer.h"
#include <QtCore/QByteArray>
#include <atomic>
#include <memory>
#include <optional>
#include <vector>

class HistoryItem;
class History;

namespace Main { class Session; }
namespace Window { class SessionController; }
namespace Ui { class PopupMenu; }

namespace Unigram::History {

enum class Kind { Observed, Deleted, Revision, Bookmark };

void RestoreInline(not_null<::History*> history);
[[nodiscard]] bool IsDeleted(not_null<const HistoryItem*> item);
[[nodiscard]] bool DisplayDeletedBadge(not_null<const HistoryItem*> item);
[[nodiscard]] MsgId OriginalMessageId(not_null<const HistoryItem*> item);
void AddContextMenuActions(
	not_null<Ui::PopupMenu*> menu,
	not_null<Window::SessionController*> controller,
	not_null<HistoryItem*> item);
void SetStorageLimit(
	not_null<Main::Session*> session,
	QString value,
	Fn<void(bool)> done);

[[nodiscard]] QString CanonicalPeer(PeerId peer);
[[nodiscard]] rpl::producer<not_null<Main::Session*>> Changes();
void SyncChats(not_null<Main::Session*> session, Fn<void(std::optional<std::vector<PeerId>>)> done);
struct ChatExport {
	quint64 revision = 0;
	std::vector<QByteArray> pages;
};
void ExportChat(not_null<Main::Session*> session, PeerId peer, quint64 knownRevision,
	Fn<void(std::optional<ChatExport>)> done);
void ImportChat(not_null<Main::Session*> session, PeerId peer, QByteArray part,
	std::shared_ptr<std::atomic_bool> allowed, Fn<void(bool)> done);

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

} // namespace Unigram::History
