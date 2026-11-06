#pragma once
#include "unigram/translation/translation_settings.h"
#include <QtCore/QMap>
#include <QtCore/QUrl>

namespace Unigram::Translation {
struct WireRequest {
	QUrl url;
	QByteArray body;
	QByteArray contentType = "application/json; charset=utf-8";
	QMap<QByteArray, QByteArray> headers;
	bool get = false;
};
[[nodiscard]] WireRequest PrepareDonorRequest(Provider provider, const QString &text,
	const QString &target, int phase, const QJsonObject &bing, const QString &context, bool html = false);
[[nodiscard]] QString FixChineseNewlines(const QString &original, const QString &translated);
[[nodiscard]] QString ParseDonorResponse(Provider provider, const QByteArray &body);
[[nodiscard]] QJsonObject ParseBingConfig(const QByteArray &body);
[[nodiscard]] QStringList ParseDonorModels(const QByteArray &body);
[[nodiscard]] QString AiEndpoint(QString base, const QString &route);
[[nodiscard]] bool IsSecureEndpoint(const QUrl &url);
[[nodiscard]] bool SupportsTemperature(const QString &model);
[[nodiscard]] bool IsTextGenerationModel(const QString &model);
[[nodiscard]] bool AiOptionalParametersDisabled(const QString &model = QString());
void DisableAiOptionalParameters(const QString &model = QString());
[[nodiscard]] QJsonObject AiChatBody(const QString &model, const QJsonArray &messages);
} // namespace Unigram::Translation
