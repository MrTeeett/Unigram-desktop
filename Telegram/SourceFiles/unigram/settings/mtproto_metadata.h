#pragma once

#include <QtCore/QString>

namespace Unigram::General {

struct ClientMetadata {
	int mode = 0;
	QString deviceModel;
	QString systemVersion;
	QString appVersion;
	QString langCode;
	QString systemLangCode;
	int timezoneOffset = 0;

	bool operator==(const ClientMetadata &) const = default;
};

[[nodiscard]] ClientMetadata ReadClientMetadata();
[[nodiscard]] QString SanitizeMetadata(QString value, const QString &fallback);

} // namespace Unigram::General
