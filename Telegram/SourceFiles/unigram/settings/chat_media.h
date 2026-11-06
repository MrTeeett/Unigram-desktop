#pragma once

#include <QtGui/QImage>
#include <memory>

namespace Main { class SessionShow; }
class HistoryItem;

namespace Unigram::Chats {

[[nodiscard]] bool CopyPhotoAsSticker(QImage image);
void ShowQrCodes(std::shared_ptr<Main::SessionShow> show, QImage image);
void ClearMessageCache(not_null<HistoryItem*> item);

} // namespace Unigram::Chats
