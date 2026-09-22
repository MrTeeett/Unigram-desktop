#pragma once

#include <QtCore/QStringList>
#include <QtGui/QImage>

namespace Nx::Chats {

[[nodiscard]] QStringList ReadQrCodes(QImage image);

} // namespace Nx::Chats
