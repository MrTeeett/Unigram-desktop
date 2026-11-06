#pragma once

#include <QtCore/QStringList>
#include <QtGui/QImage>

namespace Unigram::Chats {

[[nodiscard]] QStringList ReadQrCodes(QImage image);

} // namespace Unigram::Chats
