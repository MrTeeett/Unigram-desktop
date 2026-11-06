#include "unigram/settings/download_folders.h"
#include "unigram/settings/general_settings.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "core/file_utilities.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "main/main_session.h"
#include "storage/storage_account.h"

#include <QtCore/QDir>
#include <QtCore/QRegularExpression>

namespace Unigram::General {
QString DownloadDirectory(
		not_null<Main::Session*> session,
		const Data::FileOrigin &origin,
		const QString &base) {
	const auto id = std::get_if<Data::FileOriginMessage>(&origin.data);
	if (!Bool(u"SaveToChatSubfolder"_q) || !id || !id->peer) return base;
	auto root = base;
	if (root.isEmpty()) {
		const auto path = Core::App().settings().downloadPath();
		root = path.isEmpty() ? File::DefaultDownloadPath(session)
			: path == FileDialog::Tmp() ? session->local().tempDirectory() : path;
	}
	if (root.isEmpty()) return {};
	const auto peer = session->data().peer(id->peer);
	const auto bare = qint64(peerToBareMTPInt(id->peer).v);
	const auto peerId = QString::number(peer->isUser() ? bare : -bare);
	auto title = peer->name();
	if (title.isEmpty()) title = u"Unknown"_q;
	title = title.normalized(QString::NormalizationForm_KC);
	title.remove(QRegularExpression(u"[\\x{200B}-\\x{206F}]"_q));
	title.replace(QRegularExpression(u"[\\p{Cc}\\p{Cf}\\\\/:*?\"<>|]"_q), u"_"_q);
	auto start = 0;
	auto end = title.size();
	while (start < end && title[start].unicode() <= 0x20) ++start;
	while (end > start && title[end - 1].unicode() <= 0x20) --end;
	title = title.mid(start, end - start);
	title.remove(QRegularExpression(u"^\\.+|\\.+$"_q));
	if (title.isEmpty()) title = peerId;
	const auto path = QDir(root).filePath(title);
	if (!QDir().mkpath(path)) return {};
	return path + '/';
}
} // namespace Unigram::General
