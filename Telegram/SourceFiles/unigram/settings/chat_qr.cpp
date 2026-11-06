#include "unigram/settings/chat_qr.h"

#include <quirc.h>
#include <QtCore/QStringDecoder>
#include <algorithm>
#include <cstring>
#include <memory>

namespace Unigram::Chats {

QStringList ReadQrCodes(QImage image) {
	if (image.isNull()) return {};
	if (image.width() > 2048 || image.height() > 2048) {
		image = image.scaled(2048, 2048, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	}
	image = image.convertToFormat(QImage::Format_Grayscale8);
	const auto decoder = std::unique_ptr<quirc, decltype(&quirc_destroy)>(quirc_new(), &quirc_destroy);
	if (!decoder || quirc_resize(decoder.get(), image.width(), image.height()) < 0) return {};
	const auto target = quirc_begin(decoder.get(), nullptr, nullptr);
	if (!target) return {};
	for (auto row = 0; row < image.height(); ++row) {
		memcpy(target + row * image.width(), image.constScanLine(row), image.width());
	}
	quirc_end(decoder.get());
	auto result = QStringList();
	for (auto i = 0; i < std::min(quirc_count(decoder.get()), 16); ++i) {
		auto code = quirc_code();
		auto data = quirc_data();
		quirc_extract(decoder.get(), i, &code);
		auto error = quirc_decode(&code, &data);
		if (error == QUIRC_ERROR_DATA_ECC) {
			quirc_flip(&code);
			error = quirc_decode(&code, &data);
		}
		if (error != QUIRC_SUCCESS || data.payload_len <= 0
			|| data.payload_len > QUIRC_MAX_PAYLOAD) continue;
		const auto bytes = QByteArrayView(reinterpret_cast<const char*>(data.payload), data.payload_len);
		auto utf8 = QStringDecoder(QStringDecoder::Utf8);
		auto text = QString(utf8(bytes));
		if (utf8.hasError()) text = QString::fromLatin1(bytes);
		if (!result.contains(text)) result.push_back(std::move(text));
	}
	return result;
}

} // namespace Unigram::Chats
