#include "unigram/settings/chat_settings.h"
#include "unigram/contracts/unigram_nagram_chats.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_instance.h"
#include "unigram/translation/translation_settings.h"
#include "rpl/merge.h"
#include "rpl/event_stream.h"

#include <QtCore/QHash>
#include <QtCore/QJsonArray>

namespace Unigram::Chats {
namespace {

constexpr auto kSettings = "nx-chats-v1";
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
	const auto fallback = PlatformDefault(row);
	if (!Core::IsAppLaunched()) {
		return fallback;
	}
	if (key == u"showTranslate"_q) {
		return Translation::Option(key);
	}
	const auto value = Stored().value(key);
	if (value.type() != fallback.type()) {
		return fallback;
	}
	if (value.isString() && (value.toString().size() > 1024
			|| value.toString().contains(QChar(0)))) {
		return fallback;
	}
	if (key == u"MessageHistoryLimitMB"_q) {
		auto valid = false;
		const auto limit = value.toString().toInt(&valid);
		if (!valid || limit < 1 || limit > 256) {
			return fallback;
		}
	}
	if (row[u"type"_q] == u"choice"_q) {
		const auto choices = row[u"values"_q].toArray();
		if (!choices.contains(value) || value.toDouble() != value.toInt()) {
			return fallback;
		}
	}
	return value;
}

} // namespace

QJsonValue Get(const QString &key) {
	if (!Core::IsAppLaunched() || key == u"showTranslate"_q) {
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
		const auto choices = row[u"values"_q].toArray();
		if (!choices.contains(value) || value.toDouble() != value.toInt()) {
			return false;
		}
	}
	if (value.isString() && (value.toString().size() > 1024
		|| value.toString().contains(QChar(0)))) {
		return false;
	}
	if (key == u"MessageHistoryLimitMB"_q) {
		auto valid = false;
		const auto limit = value.toString().trimmed().toInt(&valid);
		if (!valid || limit < 1 || limit > 256) {
			return false;
		}
		value = QString::number(limit);
	}
	if (key == u"showTranslate"_q) {
		return Translation::SetOption(key, value, notify);
	}
	auto values = Stored();
	values.insert(key, value);
	Core::App().settings().writePref<QByteArray>(
		kSettings,
		QJsonDocument(values).toJson(QJsonDocument::Compact));
	Values = std::move(values);
	Resolved.remove(key);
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
	Changed.fire({});
}

rpl::producer<> Changes() {
	return rpl::merge(Changed.events(), Translation::Changes());
}

rpl::producer<QString> LocalChanges() {
	return Edited.events();
}

QString Localized(const QJsonObject &labels) {
	const auto language = Lang::GetInstance().id().section('-', 0, 0);
	return labels[language].toString(labels[u"en"_q].toString());
}

QString Title() {
	return Localized(Catalog()[u"title"_q].toObject());
}

} // namespace Unigram::Chats
