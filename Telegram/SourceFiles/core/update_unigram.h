#pragma once

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrl>

#include <optional>

namespace Unigram::Updates {

inline constexpr int MaxMetadata = 16 * 1024;

struct Release {
	int build = 0;
	QString version;
	QUrl package;
	QUrl portable;
};

inline QString BaseUrl(bool dev, bool branch) {
	return branch
		? QStringLiteral("https://raw.githubusercontent.com/MrTeeett/Unigram-desktop/dev/updates/")
		: dev
		? QStringLiteral("https://github.com/MrTeeett/Unigram-desktop/releases/download/dev/")
		: QStringLiteral("https://github.com/MrTeeett/Unigram-desktop/releases/latest/download/");
}

inline QUrl ManifestUrl(bool dev, const QString &target) {
	return QUrl(BaseUrl(dev, dev) + target + QStringLiteral(".json"));
}

inline bool Allowed(const QUrl &url) {
	if (!url.isValid() || url.scheme() != QStringLiteral("https")
		|| url.port(443) != 443 || !url.userInfo().isEmpty() || url.hasFragment()) {
		return false;
	}
	const auto host = url.host();
	if (host == QStringLiteral("github.com")) {
		return url.path().startsWith(QStringLiteral("/MrTeeett/Unigram-desktop/releases/"));
	} else if (host == QStringLiteral("raw.githubusercontent.com")) {
		return url.path().startsWith(QStringLiteral("/MrTeeett/Unigram-desktop/dev/updates/"));
	}
	return host == QStringLiteral("release-assets.githubusercontent.com")
		|| host == QStringLiteral("objects.githubusercontent.com");
}

inline QString PackageName(const QString &target, int build, bool dev) {
	return QStringLiteral("td-update-") + target + u'-' + QString::number(build)
		+ (dev ? QStringLiteral("-beta") : QString());
}

// Only a filename can come from the feed. Native installers also verify the
// signed TDUP envelope, including its target, channel and monotonic version.
inline std::optional<Release> Parse(
		const QByteArray &bytes,
		bool dev,
		const QString &target) {
	if (bytes.size() > MaxMetadata || target.isEmpty()) return std::nullopt;
	const auto data = QJsonDocument::fromJson(bytes).object();
	const auto channel = dev ? QStringLiteral("dev") : QStringLiteral("stable");
	const auto storage = data.value(QStringLiteral("storage")).toString();
	const auto branch = storage == QStringLiteral("branch");
	const auto build = data.value(QStringLiteral("build")).toInt();
	const auto version = data.value(QStringLiteral("version")).toString();
	const auto portable = data.value(QStringLiteral("portable")).toString();
	static const auto Version = QRegularExpression(
		QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._+-]{0,47}\\z"));
	static const auto Filename = QRegularExpression(
		QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]{0,180}\\.(?:zip|tar\\.xz|dmg|flatpak)\\z"));
	if (data.value(QStringLiteral("channel")).toString() != channel
		|| data.value(QStringLiteral("target")).toString() != target
		|| !data.value(QStringLiteral("native")).isBool()
		|| (data.contains(QStringLiteral("portable")) && portable.isEmpty())
		|| build <= 1016 || build > 999999999 || !Version.match(version).hasMatch()
		|| (branch ? !dev : storage != QStringLiteral("release"))
		|| (!portable.isEmpty() && !Filename.match(portable).hasMatch())) {
		return std::nullopt;
	}
	const auto root = BaseUrl(dev, branch);
	auto result = Release{ build, version, {}, {} };
	if (data.value(QStringLiteral("native")).toBool()) {
		result.package = QUrl(root + PackageName(target, build, dev));
	}
	if (!portable.isEmpty()) result.portable = QUrl(root + portable);
	if (result.package.isEmpty() && result.portable.isEmpty()) return std::nullopt;
	return result;
}

} // namespace Unigram::Updates
