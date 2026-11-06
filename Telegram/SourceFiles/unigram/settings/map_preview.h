#pragma once

#include "unigram/settings/general_settings.h"
#include "lang/lang_instance.h"
#include "ui/image/image_location.h"

namespace Unigram::General {

[[nodiscard]] inline QString MapPreviewUrl(const GeoPointLocation &location) {
	const auto language = Lang::GetInstance().id().section('-', 0, 0);
	const auto lang = (language == u"ru"_q) ? u"ru_RU"_q
		: (language == u"tr"_q) ? u"tr_TR"_q : u"en_US"_q;
	return u"https://static-maps.yandex.ru/1.x/?ll=%1,%2&z=%3&size=%4,%5&l=map&scale=%6&lang=%7"_q
		.arg(location.lon, 0, 'f', 6).arg(location.lat, 0, 'f', 6)
		.arg(location.zoom).arg(location.width * location.scale)
		.arg(location.height * location.scale).arg(location.scale).arg(lang);
}

} // namespace Unigram::General
