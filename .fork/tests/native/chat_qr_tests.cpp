#include "unigram/settings/chat_qr.h"
#include <qrcodegen.hpp>
#include <QtGui/QPainter>
#include <QtGui/QTransform>
#include <cstdio>
#include <cstdlib>

namespace {
void Check(bool value, const char *message) {
	if (!value) {
		std::fprintf(stderr, "FAILED: %s\n", message);
		std::exit(1);
	}
}

QImage Encode(const QByteArray &payload, int scale = 8) {
	const auto code = qrcodegen::QrCode::encodeText(
		payload.constData(), qrcodegen::QrCode::Ecc::MEDIUM);
	const auto modules = code.getSize();
	const auto size = (modules + 8) * scale;
	auto image = QImage(size, size, QImage::Format_RGB32);
	image.fill(Qt::white);
	auto painter = QPainter(&image);
	for (auto y = 0; y < modules; ++y) {
		for (auto x = 0; x < modules; ++x) {
			if (code.getModule(x, y)) {
				painter.fillRect((x + 4) * scale, (y + 4) * scale,
					scale, scale, Qt::black);
			}
		}
	}
	return image;
}
} // namespace

int main() {
	using Unigram::Chats::ReadQrCodes;
	const auto text = QString::fromUtf8("https://example.test/привет?x=😀");
	const auto image = Encode(text.toUtf8());
	Check(ReadQrCodes(image) == QStringList{ text }, "UTF-8 QR roundtrip");
	Check(ReadQrCodes(image.transformed(QTransform().rotate(90)))
		== QStringList{ text }, "rotated QR");
	Check(ReadQrCodes(image.mirrored(true, false))
		== QStringList{ text }, "mirrored QR");
	Check(ReadQrCodes(Encode(text.toUtf8(), 64))
		== QStringList{ text }, "large input downscaled before decoding");
	Check(ReadQrCodes(QImage()).empty(), "null input");
	auto blank = QImage(256, 256, QImage::Format_ARGB32);
	blank.fill(Qt::white);
	Check(ReadQrCodes(blank).empty(), "no invented result on blank image");
	const auto second = Encode("second payload");
	auto combined = QImage(image.width() * 2 + second.width(),
		image.height() + second.height(), QImage::Format_RGB32);
	combined.fill(Qt::white);
	{
		auto painter = QPainter(&combined);
		painter.drawImage(0, 0, image);
		painter.drawImage(image.width(), 0, image);
		painter.drawImage(image.width() * 2, 0, second);
	}
	const auto results = ReadQrCodes(combined);
	Check(results.size() == 2 && results.contains(text)
		&& results.contains(QString::fromLatin1("second payload")),
		"multiple QR codes decoded and duplicates removed");
	std::puts("Chat QR cases passed");
}
