#include "unigram/settings/general_settings.h"
#include "unigram/settings/mtproto_metadata.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "ui/widgets/chat_filters_tabs_mode.h"
#include "data/data_session.h"
#include "lang/lang_instance.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "media/media_common.h"
#include "mtproto/mtp_instance.h"
#include "ui/style/style_core_font.h"
#include "rpl/event_stream.h"

#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QDir>
#include <array>

namespace Unigram::General {
namespace {

constexpr auto kSettings = "nx-general-v1";
constexpr auto kVideoHeights = std::array{ 0, 0, 1440, 1080, 720, 144 };
std::optional<QJsonObject> Values;
QHash<QString, QJsonValue> Resolved;
rpl::event_stream<> Changed;
rpl::event_stream<QString> Edited;

QJsonValue PlatformDefault(const QJsonObject &row) {
	const auto values = row[u"platformDefaults"_q].toObject();
	return values.contains(u"desktop"_q)
		? values[u"desktop"_q]
		: row[u"default"_q];
}

const QJsonObject &Stored() {
	if (!Values) {
		Values = QJsonDocument::fromJson(
			Core::App().settings().readPref<QByteArray>(kSettings)).object();
	}
	return *Values;
}

QString TrimMetadata(QString value) {
	auto start = 0;
	auto end = value.size();
	while (start < end && value[start].unicode() <= 0x20) ++start;
	while (end > start && value[end - 1].unicode() <= 0x20) --end;
	return value.mid(start, end - start);
}

std::optional<int> MetadataOffset(const QString &input) {
	const auto text = TrimMetadata(input);
	if (text.isEmpty()) return 0;
	auto offset = int64(0);
	auto i = 0;
	const auto negative = text[0] == '-';
	if (text[0] == '-' || text[0] == '+') ++i;
	if (i == text.size()) return std::nullopt;
	for (; i != text.size(); ++i) {
		const auto digit = text[i].digitValue();
		if (digit < 0 || digit > 9) return std::nullopt;
		offset = offset * 10 + digit;
		if (offset > 86400) return std::nullopt;
	}
	return int(negative ? -offset : offset);
}

} // namespace

QJsonObject Metadata(const QString &key) {
	static const auto options = [] {
		auto result = QJsonObject();
		for (const auto &group : Catalog()[u"groups"_q].toArray()) {
			for (const auto &value : group.toObject()[u"settings"_q].toArray()) {
				const auto row = value.toObject();
				result.insert(row[u"key"_q].toString(), row);
			}
		}
		return result;
	}();
	return options[key].toObject();
}

namespace {

QJsonValue ReadValue(const QString &key) {
	const auto row = Metadata(key);
	const auto fallback = (key == u"CustomTitle"_q)
		? QJsonValue(u"Unigram"_q) : PlatformDefault(row);
	if (!Core::IsAppLaunched()) {
		return fallback;
	}
	if (key == u"IPv6"_q) {
		return Core::App().settings().proxy().tryIPv6();
	} else if (key == u"TabTitleType"_q) {
		const auto mode = Ui::HorizontalChatsFiltersTabsMode(Core::App().settings().chatFiltersTabsMode());
		return mode == Ui::ChatsFiltersTabsMode::IconsOnly ? 1
			: mode == Ui::ChatsFiltersTabsMode::TextAndIcons ? 2 : 0;
	} else if (key == u"customSavePath"_q) {
		return Core::App().settings().downloadPath();
	} else if (key == u"TypefaceUseDefault"_q) {
		return Core::App().settings().customFontFamily() == style::SystemFontTag();
	} else if (key == u"DefaultHlsVideoQuality"_q) {
		const auto quality = Core::App().settings().videoQuality();
		if (!quality.manual) return 0;
		if (quality.original) return 1;
		for (auto i = 2; i < int(kVideoHeights.size()); ++i) {
			if (quality.height == kVideoHeights[i]) return i;
		}
		return -1;
	}
	const auto value = Stored().value(key);
	if (value.type() != fallback.type()) {
		return fallback;
	}
	if (value.isString() && (value.toString().size() > 1024
			|| value.toString().contains(QChar(0)))) {
		return fallback;
	}
	if (row[u"type"_q] == u"choice"_q) {
		const auto count = row[u"choices"_q].toObject()[u"en"_q].toArray().size();
		if (value.toInt(-1) < 0 || value.toInt() >= count
			|| value.toDouble() != value.toInt()) {
			return fallback;
		}
	}
	return value;
}

} // namespace

QJsonValue Get(const QString &key) {
	if (!Core::IsAppLaunched()
		|| key == u"IPv6"_q
		|| key == u"TabTitleType"_q
		|| key == u"customSavePath"_q
		|| key == u"TypefaceUseDefault"_q
		|| key == u"DefaultHlsVideoQuality"_q) {
		return ReadValue(key);
	}
	const auto cached = Resolved.constFind(key);
	if (cached != Resolved.cend()) {
		return *cached;
	}
	const auto value = ReadValue(key);
	if (!value.isUndefined()) Resolved.insert(key, value);
	return value;
}

bool Bool(const QString &key) {
	return Get(key).toBool();
}

bool Available(const QString &key) {
	return Metadata(key)[u"implemented"_q].toArray().contains(u"desktop"_q);
}

int Int(const QString &key) {
	return Get(key).toInt();
}

bool Set(const QString &key, const QJsonValue &input, bool notify) {
	auto value = input;
	const auto row = Metadata(key);
	const auto fallback = PlatformDefault(row);
	if (!Available(key) || fallback.type() != value.type()) {
		return false;
	}
	if (row[u"type"_q] == u"choice"_q) {
		const auto count = row[u"choices"_q].toObject()[u"en"_q].toArray().size();
		if (value.toInt(-1) < 0 || value.toInt() >= count
			|| value.toDouble() != value.toInt()) {
			return false;
		}
	}
	if (value.isString() && (value.toString().size() > 1024
		|| value.toString().contains(QChar(0)))) {
		return false;
	}
	if (key == u"MtProtoTimezoneOffset"_q) {
		const auto offset = MetadataOffset(value.toString());
		if (!offset) return false;
		value = QString::number(*offset);
	} else if (key.startsWith(u"MtProto"_q) && value.isString()) {
		value = SanitizeMetadata(value.toString(), fallback.toString());
	}
	if (key == u"IPv6"_q) {
		Core::App().settings().proxy().setTryIPv6(value.toBool());
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (account->sessionExists()) {
				account->mtp().restart();
			}
		}
		Core::App().settings().proxy().connectionTypeChangesNotify();
	} else if (key == u"TabTitleType"_q) {
		Core::App().settings().setChatFiltersTabsMode(value.toInt() == 1
			? Ui::ChatsFiltersTabsMode::IconsOnly
			: value.toInt() == 2 ? Ui::ChatsFiltersTabsMode::TextAndIcons
			: Ui::ChatsFiltersTabsMode::TextOnly);
	} else if (key == u"customSavePath"_q) {
		const auto path = value.toString().trimmed();
		if (!path.isEmpty() && !QDir::isAbsolutePath(path)) {
			return false;
		}
		Core::App().settings().setDownloadPath(path);
		Core::App().settings().setDownloadPathBookmark(QByteArray());
	} else if (key == u"TypefaceUseDefault"_q) {
		Core::App().settings().setCustomFontFamily(
			value.toBool() ? style::SystemFontTag() : QString());
	} else if (key == u"DefaultHlsVideoQuality"_q) {
		Core::App().settings().setVideoQuality(Media::VideoQuality{
			.manual = (value.toInt() != 0),
			.height = uint32(kVideoHeights[value.toInt()]),
			.original = (value.toInt() == 1),
		});
	} else {
		auto values = Stored();
		values.insert(key, value);
		Core::App().settings().writePref<QByteArray>(
			kSettings,
			QJsonDocument(values).toJson(QJsonDocument::Compact));
		Values = std::move(values);
	}
	Resolved.remove(key);
	if (notify && key == u"SortByUnread"_q) {
		for (const auto &[index, account] : Core::App().domain().accounts()) {
			if (const auto session = account->maybeSession()) {
				session->data().refreshChatListUnreadOnTop();
			}
		}
	}
	if (notify) {
		Core::App().saveSettingsDelayed();
		Edited.fire_copy(key);
		Changed.fire({});
	}
	return true;
}

void NotifySettingsImport() {
	Values.reset();
	Resolved.clear();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto session = account->maybeSession()) {
			session->data().refreshChatListUnreadOnTop();
		}
	}
	Changed.fire({});
}

rpl::producer<> Changes() {
	return Changed.events();
}

rpl::producer<QString> LocalChanges() {
	return Edited.events();
}

QString Localized(const QJsonObject &labels) {
	const auto language = Lang::GetInstance().id().section('-', 0, 0);
	return labels[language].toString(labels[u"en"_q].toString());
}

QString Title() {
	return Localized(Catalog()[u"groups"_q].toArray()[0]
		.toObject()[u"title"_q].toObject());
}

QString NativeVideoQualityLabel() {
	return QString::number(Core::App().settings().videoQuality().height) + u"p"_q;
}

bool BlockAutomaticDownload(const QString &name, const QString &mime) {
	const auto dot = name.lastIndexOf('.');
	const auto extension = dot < 0 ? QString() : name.mid(dot + 1).toLower();
	const auto type = mime.toLower();
	if (Bool(u"Win32ExecutableFiles"_q)) {
		const auto extensions = { u"exe"_q, u"msi"_q, u"com"_q, u"scr"_q };
		if (ranges::contains(extensions, extension)
			|| type == u"application/x-msdownload"_q
			|| type == u"application/vnd.microsoft.portable-executable"_q) return true;
	}
	if (Bool(u"ArchiveFiles"_q)) {
		const auto extensions = { u"zip"_q, u"rar"_q, u"7z"_q, u"tar"_q,
			u"gz"_q, u"bz2"_q, u"xz"_q, u"tgz"_q, u"zst"_q };
		const auto types = { u"application/zip"_q, u"application/x-rar-compressed"_q,
			u"application/vnd.rar"_q, u"application/x-7z-compressed"_q,
			u"application/x-tar"_q, u"application/gzip"_q,
			u"application/x-bzip2"_q, u"application/x-xz"_q, u"application/zstd"_q };
		return ranges::contains(extensions, extension) || ranges::contains(types, type);
	}
	return false;
}

QString SanitizeMetadata(QString value, const QString &fallback) {
	value = TrimMetadata(value).left(128);
	for (auto &ch : value) {
		if (ch.unicode() <= 0x1f || (ch.unicode() >= 0x7f && ch.unicode() <= 0x9f)) {
			ch = QChar(' ');
		}
	}
	value = TrimMetadata(value);
	return value.isEmpty() ? fallback : value;
}

ClientMetadata ReadClientMetadata() {
	auto result = ClientMetadata();
	result.mode = Int(u"MtProtoMetadataMode"_q);
	const auto platformDefault = [](const QString &key) {
		return PlatformDefault(Metadata(key)).toString();
	};
	const auto field = [&](const QString &key, const QString &fallback) {
		return (result.mode == 2) ? SanitizeMetadata(Get(key).toString(), fallback) : fallback;
	};
	result.deviceModel = field(
		u"MtProtoDeviceModel"_q,
		platformDefault(u"MtProtoDeviceModel"_q));
	result.systemVersion = field(
		u"MtProtoSystemVersion"_q,
		platformDefault(u"MtProtoSystemVersion"_q));
	result.appVersion = field(u"MtProtoAppVersion"_q, u"1.0"_q);
	result.langCode = field(u"MtProtoLangCode"_q, u"en"_q);
	result.systemLangCode = field(u"MtProtoSystemLangCode"_q, u"en"_q);
	if (result.mode == 2) {
		result.timezoneOffset = MetadataOffset(Get(u"MtProtoTimezoneOffset"_q).toString()).value_or(0);
	}
	return result;
}

} // namespace Unigram::General
