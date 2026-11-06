#include "unigram/settings/chat_media.h"

#include "unigram/settings/chat_settings.h"
#include "unigram/settings/chat_qr.h"
#include "data/data_document.h"
#include "data/data_document_media.h"
#include "data/data_media_types.h"
#include "data/data_photo.h"
#include "data/data_photo_media.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "media/streaming/media_streaming_reader.h"
#include "storage/cache/storage_cache_database.h"
#include "main/session/session_show.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "lang/lang_keys.h"
#include "styles/style_layers.h"

#include <QtCore/QBuffer>
#include <QtCore/QMimeData>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

namespace Unigram::Chats {

void ClearMessageCache(not_null<HistoryItem*> item) {
	const auto media = item->media();
	if (!media || item->isSending()) {
		return;
	}
	auto &owner = item->history()->owner();
	if (const auto document = media->document()) {
		auto documents = document->resolveQualities(item);
		documents.push_back(document);
		for (const auto &entry : documents) {
			entry->cancel();
			if (const auto active = entry->activeMediaView()) {
				active->setBytes(QByteArray());
			}
			owner.cache().remove(entry->cacheKey());
			owner.cache().remove(entry->goodThumbnailCacheKey());
			Media::Streaming::Reader::RemoveFromCache(
				owner.cacheBigFile(), entry->bigFileBaseCacheKey(), entry->size);
		}
	} else if (const auto photo = media->photo()) {
		photo->clearLocalCache();
		if (const auto active = photo->activeMediaView()) {
			active->clearLocalData();
		}
	}
	owner.requestItemViewRefresh(item);
}

bool CopyPhotoAsSticker(QImage image) {
	if (image.isNull()) return false;
	image = image.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	auto bytes = QByteArray();
	auto buffer = QBuffer(&bytes);
	if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "WEBP", 90)
		|| bytes.size() > 512 * 1024) {
		return false;
	}
	auto mime = std::make_unique<QMimeData>();
	mime->setImageData(image);
	mime->setData(u"image/webp"_q, bytes);
	mime->setData(u"application/x-nx-use-sticker"_q, "1");
	QGuiApplication::clipboard()->setMimeData(mime.release());
	return true;
}


void ShowQrCodes(std::shared_ptr<Main::SessionShow> show, QImage image) {
	if (!show || !show->valid() || image.isNull()) return;
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(u"QR"_q);
		const auto label = box->addRow(object_ptr<Ui::FlatLabel>(box,
			tr::lng_contacts_loading(tr::now), st::boxLabel));
		label->setSelectable(true);
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		crl::async([=, guard = crl::guard(box, [=](QStringList results) {
			const auto text = results.isEmpty() ? Localized({
				{ u"ru"_q, u"QR-код не найден"_q },
				{ u"en"_q, u"No QR code found"_q },
			}) : results.join(u"\n\n"_q);
			label->setText(text);
			if (!results.isEmpty()) box->addButton(tr::lng_context_copy_text(), [=] {
				QGuiApplication::clipboard()->setText(text);
			});
		})] {
			const auto results = ReadQrCodes(image);
			crl::on_main([=] { guard(results); });
		});
	}));
}

} // namespace Unigram::Chats
