#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <optional>

namespace Unigram::Xray {

inline constexpr auto kMaxSubscriptionBytes = 2 * 1024 * 1024;
inline constexpr auto kMaxNodes = 256;
// Bump when projection rules change so HTTP 304 cannot retain an obsolete list.
inline constexpr auto kProjectionVersion = 2;

struct HttpEndpoint {
	int port = 0;
	QString user;
	QString password;
};

[[nodiscard]] int InputNodeCount(const QString &text);
[[nodiscard]] QString RevalidationEtag(const QJsonObject &source);
[[nodiscard]] QJsonObject EffectiveNode(const QJsonObject &source, QJsonObject node);
[[nodiscard]] QJsonObject PreserveOverrides(const QJsonObject &previous, QJsonObject source);

[[nodiscard]] std::optional<QJsonArray> ParseNodes(const QJsonObject &converted);
[[nodiscard]] std::optional<QJsonObject> Configuration(
	const QJsonObject &node,
	int port,
	const QString &user,
	const QString &password,
	const HttpEndpoint &http = {});

} // namespace Unigram::Xray
