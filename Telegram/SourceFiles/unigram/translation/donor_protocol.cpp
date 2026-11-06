// Provider protocols ported from NagramX-Privacy and its translator 1.6.1 dependency.
#include "unigram/translation/donor_protocol.h"
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QLocale>
#include <QtCore/QMessageAuthenticationCode>
#include <QtCore/QRandomGenerator>
#include <QtCore/QRegularExpression>
#include <QtCore/QUrlQuery>
#include <QtCore/QUuid>
#include <QtNetwork/QHostAddress>
#include <set>
#include <vector>

namespace Unigram::Translation {
namespace {

std::set<std::pair<QString, QString>> DisabledOptionalParameters;

QString Uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-'); }
QByteArray Json(const QJsonObject &object) { return QJsonDocument(object).toJson(QJsonDocument::Compact); }
QString Join(const QJsonArray &array) {
	auto lines = QStringList();
	for (const auto &value : array) lines.push_back(value.toString());
	return lines.join('\n');
}
QByteArray Form(const QUrlQuery &query) {
	auto result = QByteArray();
	for (const auto &[key, value] : query.queryItems(QUrl::FullyDecoded)) {
		if (!result.isEmpty()) result += '&';
		result += QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(value);
	}
	return result;
}
QString Chinese(QString language, const QString &simplified, const QString &traditional) {
	const auto lower = language.toLower();
	if (lower == u"zh"_q || lower == u"zh-cn"_q || lower == u"zh-hans"_q) return simplified;
	if (lower == u"zh-tw"_q || lower == u"zh-hk"_q || lower == u"zh-hant"_q) return traditional;
	return language;
}
QString GoogleToken(const QString &text) {
	auto hash = QRandomGenerator::global()->generate();
	for (const auto byte : text.toUtf8()) {
		hash += uint8(byte);
		hash += hash << 10;
		hash ^= hash >> 6;
	}
	auto mixed = hash + (hash << 3);
	mixed ^= mixed >> 11;
	const auto secret = QByteArray::fromHex("1e63550dfcb0d2d35d94196507ee3124fbff81dcea9f9e2f22d380a70e6d1e65");
	const auto mac = QMessageAuthenticationCode::hash(QByteArray::number(hash), secret, QCryptographicHash::Sha256);
	const auto head = uint32(uint8(mac[0])) | (uint32(uint8(mac[1])) << 8)
		| (uint32(uint8(mac[2])) << 16) | (uint32(uint8(mac[3])) << 24);
	const auto token = (head ^ (mixed + (mixed << 15))) % 1000000;
	return QString::number(token) + '.' + QString::number(hash ^ token);
}
} // namespace

bool IsSecureEndpoint(const QUrl &url) {
	if (!url.isValid() || url.host().isEmpty()) {
		return false;
	}
	if (url.scheme() == u"https"_q) {
		return true;
	}
	const auto address = QHostAddress(url.host());
	return url.scheme() == u"http"_q && address.isLoopback();
}

QStringList ParseDonorModels(const QByteArray &body) {
	const auto document = QJsonDocument::fromJson(body);
	auto entries = document.array();
	if (document.isObject()) {
		const auto object = document.object();
		if (object[u"data"_q].isArray()) entries = object[u"data"_q].toArray();
		else if (object[u"models"_q].isArray()) entries = object[u"models"_q].toArray();
		else if (object[u"data"_q].isObject()) entries = QJsonArray{ object[u"data"_q] };
	}
	auto result = QStringList();
	for (const auto &entry : entries) {
		const auto name = (entry.isString() ? entry.toString() : entry.toObject()[u"id"_q].toString()).trimmed();
		if (!name.isEmpty() && !result.contains(name)) result.push_back(name);
	}
	return result;
}

QString AiEndpoint(QString base, const QString &route) {
	base = base.trimmed();
	while (base.endsWith('/')) base.chop(1);
	for (const auto &suffix : { u"/chat/completions"_q, u"/models"_q }) {
		if (base.endsWith(suffix)) base.chop(suffix.size());
	}
	return base + '/' + route;
}

bool SupportsTemperature(const QString &model) {
	const auto base = model.trimmed().section('/', -1).toLower();
	const auto legacy = base.startsWith(u"gemini-2"_q) || base.startsWith(u"gemini-3-"_q) || base.startsWith(u"gemini-3.1"_q);
	return !base.startsWith(u"gpt-5"_q) && (!base.startsWith(u"gemini"_q) || legacy);
}

bool IsTextGenerationModel(const QString &model) {
	for (const auto &word : Donor::Catalog()[u"nonTextModelKeywords"_q].toArray()) {
		if (model.contains(word.toString(), Qt::CaseInsensitive)) return false;
	}
	return true;
}

bool AiOptionalParametersDisabled(const QString &model) {
	return DisabledOptionalParameters.contains({ AiUrl(), model.isEmpty() ? AiModel() : model });
}

void DisableAiOptionalParameters(const QString &model) {
	DisabledOptionalParameters.emplace(AiUrl(), model.isEmpty() ? AiModel() : model);
}

QJsonObject AiChatBody(const QString &model, const QJsonArray &messages) {
	auto body = QJsonObject{ { u"model"_q, model }, { u"messages"_q, messages }, { u"stream"_q, false } };
	if (DisabledOptionalParameters.contains({ AiUrl(), model })) return body;
	const auto base = model.trimmed().section('/', -1).toLower();
	const auto gemma = base.contains(u"gemma4"_q) || base.contains(u"gemma-4"_q);
	const auto deepseek = base.startsWith(u"deepseek-v4"_q);
	const auto legacyGemini = base.startsWith(u"gemini-2"_q) || base.startsWith(u"gemini-3-"_q) || base.startsWith(u"gemini-3.1"_q);
	if (SupportsTemperature(model)) body.insert(u"temperature"_q, Option(u"LlmTemperature"_q).toDouble(0.7));
	if ((base.startsWith(u"gpt-5"_q) && (base.contains(u"instant"_q) || base.contains(u"chat"_q)))
			|| base.contains(u"non-reasoning"_q)) return body;
	const auto effort = base.startsWith(u"gpt-oss"_q) ? u"low"_q
		: base.startsWith(u"gpt-5."_q) ? u"none"_q
		: base.startsWith(u"gpt-5"_q) ? u"minimal"_q
		: base.contains(u"gemini"_q) && base.contains(u"pro"_q) ? u"low"_q
		: base.startsWith(u"gemini"_q) && (base.endsWith(u"latest"_q) || !legacyGemini) ? u"minimal"_q
		: gemma || base.startsWith(u"muse-spark"_q) ? u"minimal"_q
		: base.startsWith(u"grok-4"_q) || base.startsWith(u"glm-5.3"_q) ? u"low"_q : u"none"_q;
	const auto thinking = QJsonObject{ { u"type"_q, u"disabled"_q } };
	const auto presetUrl = [&](int id) {
		for (const auto &row : Donor::Catalog()[u"presets"_q].toArray()) {
			if (row.toObject()[u"id"_q].toInt() == id) return row.toObject()[u"url"_q].toString();
		}
		return QString();
	};
	const auto provider = model.contains('/') ? model.trimmed().section('/', 0, 0).toLower() : QString();
	if (!provider.isEmpty() && AiUrl() == presetUrl(8)) {
		body.insert(u"reasoning"_q, QJsonObject{ { u"effort"_q, effort } });
	} else if (!provider.isEmpty() && AiUrl() == presetUrl(9)) {
		auto options = QJsonObject{ { u"gateway"_q, QJsonObject{ { u"sort"_q, u"ttft"_q } } } };
		if (provider == u"google"_q) {
			const auto config = base.startsWith(u"gemini-3"_q) || gemma
				? QJsonObject{ { u"thinkingLevel"_q, u"minimal"_q } } : QJsonObject{ { u"thinkingBudget"_q, 0 } };
			options.insert(u"google"_q, QJsonObject{ { u"thinkingConfig"_q, config } });
		} else if (provider == u"deepseek"_q && deepseek) {
			options.insert(u"deepseek"_q, QJsonObject{ { u"thinking"_q, thinking } });
		} else {
			body.insert(u"reasoning"_q, QJsonObject{ { u"effort"_q, effort } });
		}
		body.insert(u"providerOptions"_q, options);
	} else if (deepseek) {
		body.insert(u"thinking"_q, thinking);
	} else {
		body.insert(u"reasoning_effort"_q, effort);
	}
	return body;
}

WireRequest PrepareDonorRequest(Provider provider, const QString &text,
		const QString &target, int phase, const QJsonObject &bing, const QString &context, bool html) {
	auto result = WireRequest();
	auto query = QUrlQuery();
	auto body = QJsonObject();
	result.headers.insert("User-Agent", "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/134.0.0.0 Safari/537.36");
	const auto to = target.toLower();
	switch (provider) {
	case Provider::kGoogle: {
		const auto experimental = Option(u"GoogleTranslateExp"_q).toBool(true);
		const auto key = (experimental || phase > 0)
			? QString()
			: Option(u"GoogleCloudTransKey"_q).toString().trimmed();
		if (experimental || phase > 0) {
			result.url = QUrl(u"https://translate-pa.googleapis.com/v1/translate"_q);
			query.addQueryItem(u"query.source_language"_q, u"auto"_q);
			query.addQueryItem(u"query.target_language"_q, target);
			query.addQueryItem(u"query.display_language"_q, phase ? target : u"en-US"_q);
			query.addQueryItem(u"params.client"_q, phase ? u"at"_q : u"gtx"_q);
			if (phase) {
				for (const auto type : { 16, 1, 10, 21, 6, 7, 5, 17, 12, 8, 26 }) query.addQueryItem(u"data_types"_q, QString::number(type));
				query.addQueryItem(u"params.request_token"_q, GoogleToken(text));
				result.headers.insert("x-goog-api-key", "AIzaSyB3hNT9hc3jh2EfvcW6Q7PcYg3F6pPlzso");
				result.headers.insert("x-android-package", "com.google.android.apps.translate");
				result.headers.insert("x-android-cert", "24bb24c05e47e0aefa68a58a766179d9b613a600");
				result.headers.insert("User-Agent", "GoogleTranslate/10.25.51.941482215.4-release (Linux; U; Android 16; Pixel 10 Pro)");
			} else {
				query.addQueryItem(u"data_types"_q, u"TRANSLATION"_q);
				query.addQueryItem(u"key"_q, u"AIzaSyDLEeFI5OtFBwYBIoK_jj5m32rZK5CkCXA"_q);
			}
			const auto post = phase && text.size() > 1200 && text.toUtf8().size() > 5000;
			if (post) {
				result.body = Form(QUrlQuery{ { u"query.text"_q, text } });
				result.contentType = "application/x-www-form-urlencoded";
				result.headers.insert("x-http-method-override", "GET");
			} else {
				query.addQueryItem(u"query.text"_q, text);
			}
			result.url.setQuery(query);
			result.get = !post;
		} else if (!key.isEmpty()) {
			result.url = QUrl(u"https://translation.googleapis.com/language/translate/v2"_q);
			result.body = Form(QUrlQuery{ { u"q"_q, text }, { u"target"_q, target },
				{ u"format"_q, u"text"_q }, { u"key"_q, key } });
			result.contentType = "application/x-www-form-urlencoded";
		} else {
			result.url = QUrl(u"https://translate.google.com/translate_a/single"_q);
			query = QUrlQuery{ { u"dj"_q, u"1"_q }, { u"q"_q, text }, { u"sl"_q, u"auto"_q },
				{ u"tl"_q, target }, { u"client"_q, u"at"_q }, { u"dt"_q, u"t"_q }, { u"otf"_q, u"2"_q },
				{ u"ie"_q, u"UTF-8"_q }, { u"oe"_q, u"UTF-8"_q } };
			result.headers.insert("User-Agent", "GoogleTranslate/6.14.0.04.343003216 (Linux; U; Android 10; Redmi K20 Pro)");
			result.url.setQuery(query);
			result.get = true;
		}
	} break;
	case Provider::kYandex:
		result.url = QUrl(u"https://translate.yandex.net/api/v1/tr.json/translate?srv=android&uuid="_q + Uuid() + u"&id="_q + Uuid() + u"-9-0"_q);
		result.body = Form(QUrlQuery{ { u"text"_q, text }, { u"lang"_q, target } });
		result.contentType = "application/x-www-form-urlencoded";
		break;
	case Provider::kLingo:
		result.url = QUrl(u"https://api.interpreter.caiyunai.com/v1/translator"_q);
		result.headers.insert("X-Authorization", "token 9sdftiq37bnv410eon2l");
		body = { { u"source"_q, QJsonArray::fromStringList(text.split('\n')) }, { u"trans_type"_q, u"auto2"_q + Chinese(target, u"zh"_q, u"zh"_q) },
			{ u"request_id"_q, QString::number(QDateTime::currentMSecsSinceEpoch()) }, { u"detect"_q, true } };
		break;
	case Provider::kMicrosoft:
		if (phase == 0) {
			result.url = QUrl(u"https://www.bing.com/translator"_q);
			result.get = true;
		} else {
			result.url = QUrl(u"https://"_q + bing[u"host"_q].toString(u"www.bing.com"_q) + u"/ttranslatev3"_q);
			result.url.setQuery(QUrlQuery{ { u"isVertical"_q, u"1"_q }, { u"IG"_q, bing[u"ig"_q].toString() },
				{ u"IID"_q, bing[u"iid"_q].toString() }, { u"SFX"_q, u"1"_q }, { u"ref"_q, u"TThis"_q }, { u"edgepdftranslator"_q, u"1"_q } });
			result.body = Form(QUrlQuery{ { u"fromLang"_q, u"auto-detect"_q }, { u"to"_q, Chinese(target, u"zh-Hans"_q, u"zh-Hant"_q) },
				{ u"text"_q, text }, { u"token"_q, bing[u"token"_q].toString() }, { u"key"_q, bing[u"key"_q].toString() }, { u"tryFetchingGenderDebiasedTranslations"_q, phase == 1 ? u"true"_q : u"false"_q } });
			result.contentType = "application/x-www-form-urlencoded";
		}
		break;
	case Provider::kRealMicrosoft: {
		const auto path = u"api.cognitive.microsofttranslator.com/translate?api-version=3.0&from=&to="_q + Chinese(target, u"zh-Hans"_q, u"zh-Hant"_q);
		result.url = QUrl(u"https://"_q + path);
		const auto uuid = Uuid();
		const auto date = QLocale(QLocale::English).toString(QDateTime::currentDateTimeUtc(), u"ddd, dd MMM yyyy HH:mm:ss"_q).toLower() + u"GMT"_q;
		const auto content = (u"MSTranslatorAndroidApp"_q + QString::fromLatin1(QUrl::toPercentEncoding(path)) + date + uuid).toLower().toUtf8();
		const auto secret = QByteArray::fromBase64("oik6PdDdMnOXemTbwvMn9de/h9lFnfBaCWbGMMZqqoSaQaqUOqjVGm5NqsmjcBI1x+sS9ugjB55HEJWRiFXYFw");
		const auto signature = QMessageAuthenticationCode::hash(content, secret, QCryptographicHash::Sha256).toBase64();
		result.headers.insert("X-Mt-Signature", "MSTranslatorAndroidApp::" + signature + "::" + date.toUtf8() + "::" + uuid.toUtf8());
		result.headers.insert("User-Agent", "okhttp/4.5.0");
		result.body = QJsonDocument(QJsonArray{ QJsonObject{ { u"Text"_q, text } } }).toJson(QJsonDocument::Compact);
	} break;
	case Provider::kDeepL: {
		const auto key = Option(u"DeepLTranslateKey"_q).toString().trimmed();
		if (!key.isEmpty()) {
			result.url = QUrl(key.endsWith(u":fx"_q) ? u"https://api-free.deepl.com/v2/translate"_q : u"https://api.deepl.com/v2/translate"_q);
			result.headers.insert("Authorization", "DeepL-Auth-Key " + key.toUtf8());
			auto form = QUrlQuery{ { u"text"_q, text }, { u"target_lang"_q, Chinese(target, u"ZH-HANS"_q, u"ZH-HANT"_q).toUpper() } };
			if (html) form.addQueryItem(u"tag_handling"_q, u"html"_q);
			result.body = Form(form);
			result.contentType = "application/x-www-form-urlencoded";
		} else {
			static const auto instanceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
			result.url = QUrl(u"https://oneshot.kef.free.deepl.com/v1/translate"_q);
			result.headers.insert("accept", "*/*");
			result.headers.insert("accept-language", "en-US,en;q=0.9");
			result.headers.insert("authorization", "None");
			result.headers.insert("priority", "u=1, i");
			result.headers.insert("sec-fetch-dest", "empty");
			result.headers.insert("sec-fetch-mode", "cors");
			result.headers.insert("sec-fetch-site", "none");
			result.headers.insert("sec-fetch-storage-access", "active");
			result.headers.insert("origin", "chrome-extension://cofdbpoegempjloogbagkncekinflcnj");
			result.headers.insert("User-Agent", "DeepLBrowserExtension/1.94.0 Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/150.0.0.0 Safari/537.36");
			body = { { u"text"_q, QJsonArray{ text } }, { u"target_lang"_q, Chinese(target, u"zh-Hans"_q, u"zh-Hant"_q) },
				{ u"source_lang"_q, u"auto"_q }, { u"usage_type"_q, u"Translate"_q }, { u"app_information"_q, QJsonObject{
					{ u"os"_q, u"brex_Windows"_q }, { u"os_version"_q, u"brex_Chrome_150.0.0.0"_q },
					{ u"app_version"_q, u"1.94.0"_q }, { u"app_build"_q, u"chrome_web_store"_q }, { u"instance_id"_q, instanceId } } } };
		}
	} break;
	case Provider::kTranSmart:
		result.url = QUrl(u"https://transmart.qq.com/api/imt"_q);
		body = { { u"header"_q, QJsonObject{ { u"client_key"_q, u"browser-chrome-134.0.0-Windows-"_q + Uuid() + '-' + QString::number(QDateTime::currentMSecsSinceEpoch()) },
			{ u"fn"_q, u"auto_translation"_q }, { u"session"_q, u""_q }, { u"user"_q, u""_q } } },
			{ u"source"_q, QJsonObject{ { u"lang"_q, u"en"_q }, { u"text_list"_q, QJsonArray::fromStringList(text.split('\n')) } } },
			{ u"target"_q, QJsonObject{ { u"lang"_q, Chinese(target, u"zh"_q, u"zh"_q) } } },
			{ u"model_category"_q, u"normal"_q }, { u"text_domain"_q, u""_q }, { u"type"_q, u"plain"_q } };
		break;
	case Provider::kAI: {
		result.url = QUrl(AiEndpoint(AiUrl(), u"chat/completions"_q));
		const auto keys = AiKey().split(',', Qt::SkipEmptyParts);
		static auto keyIndex = uint64(0);
		if (!keys.empty()) result.headers.insert("Authorization", "Bearer " + keys.at(keyIndex++ % keys.size()).trimmed().toUtf8());
		const auto customSystem = Option(u"LlmSystemPrompt"_q).toString();
		const auto system = customSystem.isEmpty() ? Donor::Catalog()[u"systemPrompt"_q].toString() : customSystem;
		auto user = Option(u"LlmUserPrompt"_q).toString();
		const auto name = QLocale(target).nativeLanguageName();
		const auto wrapped = u"<TEXT>"_q + text + u"</TEXT>"_q;
		user = user.isEmpty() ? u"Translate to "_q + name + u": "_q + wrapped
			: user.replace(u"@text"_q, customSystem.isEmpty() ? wrapped : text).replace(u"@toLang"_q, name);
		auto messages = QJsonArray{ QJsonObject{ { u"role"_q, u"system"_q }, { u"content"_q, system } } };
		if (!context.isEmpty()) messages.append(QJsonObject{ { u"role"_q, u"user"_q }, { u"content"_q,
			u"Context for reference only (do not translate or repeat it):\n<CONTEXT>\n"_q + context + u"\n</CONTEXT>"_q } });
		messages.append(QJsonObject{ { u"role"_q, u"user"_q }, { u"content"_q, user } });
		body = AiChatBody(AiModel(), messages);
	} break;
	case Provider::kTelegram: break;
	}
	if (!body.empty()) result.body = Json(body);
	return result;
}

QJsonObject ParseBingConfig(const QByteArray &body) {
	const auto html = QString::fromUtf8(body);
	const auto capture = [&](const QString &pattern) { return QRegularExpression(pattern).match(html).captured(1); };
	const auto params = QJsonDocument::fromJson(capture(u"params_AbusePreventionHelper\\s*=\\s*(\\[[^\\]]+\\])"_q).toUtf8()).array();
	if (params.size() < 3) return {};
	return { { u"ig"_q, capture(u"IG:\\s*\"([^\"]+)\""_q) }, { u"iid"_q, capture(u"data-iid=\"([^\"]+)\""_q) },
		{ u"key"_q, QString::number(qint64(params[0].toDouble())) }, { u"token"_q, params[1].toString() } };
}

QString FixChineseNewlines(const QString &original, const QString &translated) {
	auto pattern = std::vector<int>();
	auto matches = QRegularExpression(u"\\n+"_q).globalMatch(original);
	while (matches.hasNext()) pattern.push_back(matches.next().capturedLength());
	if (pattern.empty()) return translated;
	const auto parts = translated.split(QRegularExpression(u"\\n+"_q));
	if (parts.size() <= 1) return translated;
	auto result = QString();
	for (auto i = 0; i < parts.size(); ++i) {
		result += parts[i];
		if (i + 1 < parts.size() && i < pattern.size()) result += QString(pattern[i], '\n');
	}
	return result;
}

QString ParseDonorResponse(Provider provider, const QByteArray &body) {
	const auto document = QJsonDocument::fromJson(body);
	const auto object = document.object();
	switch (provider) {
	case Provider::kGoogle: {
		if (object.contains(u"translation"_q)) return object[u"translation"_q].toString();
		if (object.contains(u"data"_q)) return object[u"data"_q].toObject()[u"translations"_q].toArray().at(0).toObject()[u"translatedText"_q].toString();
		auto result = QString();
		for (const auto &part : object[u"sentences"_q].toArray()) result += part.toObject()[u"trans"_q].toString();
		return result;
	}
	case Provider::kYandex: return object[u"code"_q].toInt() == 200 ? Join(object[u"text"_q].toArray()) : QString();
	case Provider::kLingo: return Join(object[u"target"_q].toArray());
	case Provider::kTranSmart: return Join(object[u"auto_translation"_q].toArray());
	case Provider::kDeepL: return object[u"translations"_q].toArray().at(0).toObject()[u"text"_q].toString();
	case Provider::kMicrosoft:
	case Provider::kRealMicrosoft: return document.array().at(0).toObject()[u"translations"_q].toArray().at(0).toObject()[u"text"_q].toString();
	case Provider::kAI: return object[u"choices"_q].toArray().at(0).toObject()[u"message"_q].toObject()[u"content"_q].toString();
	case Provider::kTelegram: return {};
	}
	return {};
}
} // namespace Unigram::Translation
