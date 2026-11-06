#pragma once

#include <QtCore/QBuffer>
#include <QtCore/QFile>
#include <QtGui/QImageReader>

namespace Unigram::Xray::Qr {

inline constexpr auto kImageBytes = 16 * 1024 * 1024;

inline bool ImageSize(QSize size) {
	return size.width() > 0 && size.height() > 0
		&& size.width() <= 16384 && size.height() <= 16384
		&& qint64(size.width()) * size.height() <= 16 * 1024 * 1024;
}

inline QImage ReadImage(const QString &path, QByteArray content) {
	if (!path.isEmpty()) {
		auto file = QFile(path);
		if (!file.open(QIODevice::ReadOnly) || file.size() > kImageBytes) return {};
		content = file.read(kImageBytes + 1);
	}
	if (content.isEmpty() || content.size() > kImageBytes) return {};
	auto buffer = QBuffer(&content);
	buffer.open(QIODevice::ReadOnly);
	auto reader = QImageReader(&buffer);
	reader.setAutoTransform(true);
	const auto format = reader.format().toLower();
	if (format != "png" && format != "jpeg" && format != "jpg" && format != "webp" && format != "bmp") return {};
	const auto size = reader.size();
	if (!ImageSize(size)) return {};
	if (size.width() > 2048 || size.height() > 2048) reader.setScaledSize(size.scaled(2048, 2048, Qt::KeepAspectRatio));
	return reader.read();
}

} // namespace Unigram::Xray::Qr
