#include "nx/translation/donor_protocol.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QUrlQuery>
#include <cstdio>
#include <cstdlib>
namespace Nx::Translation {
QJsonObject Overrides;
QString Url = u"https://api.openai.com/v1"_q;
QJsonValue Option(const QString &key) {
	return Overrides.contains(key) ? Overrides[key]
		: Donor::Catalog()[u"settings"_q].toObject()[key].toObject()[u"default"_q];
}
QString AiKey() { return u"fixture-key"_q; }
QString AiModel() { return u"gpt-4o-mini"_q; }
QString AiUrl() { return Url; }
}
using namespace Nx::Translation;
void Check(bool condition, const char *name) {
	if (!condition) { std::fprintf(stderr, "FAILED: %s\n", name); std::exit(1); }
}
int main(int argc, char **argv) {
	const auto app = QCoreApplication(argc, argv);
	const auto text = u"Hello & goodbye + 😀\nSecond line"_q;
	const auto request = [&](Provider provider, int phase = 0) {
		return PrepareDonorRequest(provider, text, u"ru"_q, phase, {}, {});
	};
	const auto google = request(Provider::kGoogle);
	Check(google.get && google.url.host() == u"translate-pa.googleapis.com"_q, "donor default Google endpoint");
	Check(QUrlQuery(google.url).queryItemValue(u"query.text"_q, QUrl::FullyDecoded) == text, "Google query Unicode and delimiters");
	const auto signedGoogle = request(Provider::kGoogle, 1);
	Check(signedGoogle.headers.contains("x-android-cert") && QUrlQuery(signedGoogle.url).hasQueryItem(u"params.request_token"_q), "Google signed fallback");
	Overrides.insert(u"GoogleTranslateExp"_q, false);
	Overrides.insert(u"GoogleCloudTransKey"_q, u"configured-key"_q);
	const auto paid = request(Provider::kGoogle);
	Check(QUrlQuery(QString::fromUtf8(paid.body)).queryItemValue(u"q"_q, QUrl::FullyDecoded) == text && paid.body.contains("format=text") && !paid.url.hasQuery() && !paid.get, "Google configured key request");
	Overrides = {};
	const auto yandex = request(Provider::kYandex);
	Check(QString::fromUtf8(yandex.body).contains(u"text="_q), "Yandex form request");
	Check(request(Provider::kLingo).headers.contains("X-Authorization"), "Lingo donor token");
	Check(request(Provider::kRealMicrosoft).headers.value("X-Mt-Signature").startsWith("MSTranslatorAndroidApp::"), "Microsoft signed request");
	Check(request(Provider::kDeepL).url.host() == u"api-free.deepl.com"_q || request(Provider::kDeepL).url.host() == u"oneshot.kef.free.deepl.com"_q, "DeepL no-key endpoint");
	Overrides.insert(u"DeepLTranslateKey"_q, u"fixture:fx"_q);
	Check(request(Provider::kDeepL).url.host() == u"api-free.deepl.com"_q, "DeepL Free key endpoint");
	Overrides.insert(u"DeepLTranslateKey"_q, u"fixture"_q);
	Check(request(Provider::kDeepL).url.host() == u"api.deepl.com"_q, "DeepL Pro key endpoint");
	Check(ParseDonorResponse(Provider::kGoogle, R"({"translation":"Привет"})") == u"Привет"_q, "Google response");
	Check(ParseDonorResponse(Provider::kGoogle, R"({"sentences":[{"trans":"Hello "},{"trans":"world"}]})") == u"Hello world"_q, "Google web segments");
	Check(ParseDonorResponse(Provider::kYandex, R"({"code":200,"text":["one","two"]})") == u"one\ntwo"_q, "Yandex response lines");
	Check(ParseDonorResponse(Provider::kYandex, R"({"code":401,"text":["error"]})").isEmpty(), "Yandex rejects API error");
	Check(ParseDonorResponse(Provider::kMicrosoft, R"([{"translations":[{"text":"done"}]}])") == u"done"_q, "Microsoft response");
	for (const auto provider : { Provider::kGoogle, Provider::kYandex, Provider::kLingo, Provider::kMicrosoft, Provider::kRealMicrosoft, Provider::kDeepL, Provider::kTranSmart, Provider::kAI }) {
		Check(ParseDonorResponse(provider, "not json").isEmpty(), "malformed responses stay failures");
		Check(ParseDonorResponse(provider, "{}").isEmpty(), "empty responses stay failures");
	}
	Check(!SupportsTemperature(u"gpt-5-chat"_q) && SupportsTemperature(u"gemini-3.1-pro"_q) && !SupportsTemperature(u"gemini-4-pro"_q), "donor temperature capability rules");
	Check(!IsTextGenerationModel(u"text-embedding-3"_q) && !IsTextGenerationModel(u"whisper-1"_q) && IsTextGenerationModel(u"gpt-4o-mini"_q), "donor model filter");
	const auto normal = AiChatBody(u"deepseek-v4"_q, {});
	Check(normal[u"thinking"_q].toObject()[u"type"_q] == u"disabled"_q, "DeepSeek thinking disabled");
	for (const auto &row : Donor::Catalog()[u"presets"_q].toArray()) {
		const auto preset = row.toObject();
		if (preset[u"id"_q].toInt() == 8) {
			Url = preset[u"url"_q].toString();
			Check(AiChatBody(u"openai/gpt-5"_q, {})[u"reasoning"_q].toObject()[u"effort"_q] == u"minimal"_q, "OpenRouter reasoning parameters");
		}
		if (preset[u"id"_q].toInt() == 9) {
			Url = preset[u"url"_q].toString();
			Check(AiChatBody(u"google/gemini-3-pro"_q, {})[u"providerOptions"_q].toObject()[u"google"_q].toObject()[u"thinkingConfig"_q].toObject()[u"thinkingLevel"_q] == u"minimal"_q, "Vercel Google routing");
		}
	}
	Check(AiEndpoint(u"https://example.test/v1/chat/completions/"_q, u"models"_q) == u"https://example.test/v1/models"_q, "custom endpoint normalization");
	const auto longText = QString(1800, QChar(0x4E2D));
	const auto longGoogle = PrepareDonorRequest(Provider::kGoogle, longText, u"en"_q, 1, {}, {});
	Check(!longGoogle.get && longGoogle.headers.value("x-http-method-override") == "GET", "long Google text uses method override");
	Check(!QUrlQuery(longGoogle.url).hasQueryItem(u"query.text"_q) && longGoogle.body.startsWith("query.text="), "long Google text moves to form body");
	Check(request(Provider::kYandex).body.contains("%2B") && request(Provider::kYandex).body.contains("%26"), "literal plus and ampersand form encoding");
	Check(!AiOptionalParametersDisabled(), "optional model parameters initially enabled");
	DisableAiOptionalParameters();
	const auto compatible = AiChatBody(AiModel(), {});
	Check(AiOptionalParametersDisabled() && !compatible.contains(u"temperature"_q) && !compatible.contains(u"reasoning_effort"_q), "400 compatibility retry omits optional parameters");
	Url = u"https://other.test/v1"_q;
	Check(!AiOptionalParametersDisabled(), "optional compatibility is scoped to endpoint and model");
	Check(ParseDonorModels(R"({"models":["plain", {"id":"nested"}, {"id":"plain"}]})") == QStringList{u"plain"_q, u"nested"_q}, "model discovery supports array variants and removes duplicates");
	Check(ParseDonorModels(R"({"data":{"id":"single"}})") == QStringList{u"single"_q}, "model discovery supports single data object");
	Check(ParseDonorModels("invalid").empty(), "malformed model list is rejected");
	Check(FixChineseNewlines(u"a\nb\n\nc"_q, u"甲\n\n乙\n\n\n丙"_q) == u"甲\n乙\n\n丙"_q, "Chinese newline correction follows source paragraph breaks");
	std::puts("Donor protocol fixtures passed");
}
