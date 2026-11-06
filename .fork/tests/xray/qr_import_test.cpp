#include "unigram/proxy/xray_qr.h"
#include "unigram/settings/chat_qr.h"
#include "qrcodegen.hpp"
#include <QtCore/QCoreApplication>
#include <QtGui/QPainter>
#include <cstdio>
#include <cstdlib>

void Check(bool value, const char *message) {
	if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

QImage Code(const QString &text) {
	const auto code = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
	const auto size = (code.getSize() + 8) * 6;
	auto image = QImage(size, size, QImage::Format_RGB32);
	image.fill(Qt::white);
	auto painter = QPainter(&image);
	for (auto y = 0; y < code.getSize(); ++y) for (auto x = 0; x < code.getSize(); ++x) {
		if (code.getModule(x, y)) painter.fillRect((x + 4) * 6, (y + 4) * 6, 6, 6, Qt::black);
	}
	return image;
}

int main(int argc, char **argv) {
	const auto app = QCoreApplication(argc, argv);
	const auto payloads = QStringList{
		QStringLiteral("https://example.com:8443/subscription/sample"),
		QStringLiteral("vless://00000000-0000-4000-8000-000000000001@example.com:443?type=grpc&serviceName=sample&security=reality#Sample"),
		QStringLiteral("{\"outbounds\":[{\"protocol\":\"trojan\",\"settings\":{\"address\":\"example.com\",\"port\":443,\"password\":\"sample\"}}]}"),
		QString::fromLatin1(QByteArray("vless://sample@example.com:443").toBase64()),
	};
	for (const auto &payload : payloads) {
		const auto image = Code(payload);
		auto bytes = QByteArray(); auto buffer = QBuffer(&bytes); buffer.open(QIODevice::WriteOnly);
		Check(image.save(&buffer, "PNG"), "fixture encode");
		const auto loaded = Unigram::Xray::Qr::ReadImage({}, bytes);
		Check(Unigram::Chats::ReadQrCodes(loaded) == QStringList{payload}, "payload changed during PNG import");
		Check(Unigram::Chats::ReadQrCodes(image.flipped(Qt::Horizontal)) == QStringList{payload}, "mirrored QR not read");
	}
	const auto first = Code(payloads[0]), second = Code(payloads[1]);
	auto multiple = QImage(first.width() + second.width(), std::max(first.height(), second.height()), QImage::Format_RGB32);
	multiple.fill(Qt::white);
	{ auto painter = QPainter(&multiple); painter.drawImage(0, 0, first); painter.drawImage(first.width(), 0, second); }
	const auto values = Unigram::Chats::ReadQrCodes(multiple);
	Check(values.size() == 2 && values.contains(payloads[0]) && values.contains(payloads[1]), "multiple-code import must retain choices");
	auto blank = QImage(128, 128, QImage::Format_RGB32); blank.fill(Qt::white);
	Check(Unigram::Chats::ReadQrCodes(blank).isEmpty(), "blank image recognized as QR");
	Check(Unigram::Xray::Qr::ReadImage({}, QByteArray("invalid")).isNull(), "malformed image accepted");
	Check(Unigram::Xray::Qr::ReadImage({}, QByteArray(Unigram::Xray::Qr::kImageBytes + 1, 'x')).isNull(), "byte bound not enforced");
	Check(!Unigram::Xray::Qr::ImageSize(QSize(4097, 4096)) && !Unigram::Xray::Qr::ImageSize(QSize(16385, 1)), "pixel/dimension bounds not enforced");
	std::puts("PASS: HTTPS/share/JSON/Base64 QR, PNG load, mirror, multiple codes, blank/invalid/oversized input");
}
