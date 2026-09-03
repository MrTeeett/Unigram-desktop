#!/usr/bin/env python3

import json
import re
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def require(value: bool, message: str) -> None:
    if not value:
        raise SystemExit(message)


catalog = json.loads(read(".fork/contracts/translation-providers.v1.json"))
factory = read("Telegram/SourceFiles/lang/translate_provider.cpp")
factory_header = read("Telegram/SourceFiles/lang/translate_provider.h")
provider = read("Telegram/SourceFiles/nx/translation/translation_provider.cpp")
cloud = read("Telegram/SourceFiles/nx/translation/cloud_translate_provider.cpp")
tracker = read(
    "Telegram/SourceFiles/history/view/history_view_translate_tracker.cpp"
)
credentials = read(
    "Telegram/SourceFiles/nx/translation/translation_credentials.cpp"
)
settings = read("Telegram/SourceFiles/nx/translation/translation_settings.cpp")
settings_ui = read(
    "Telegram/SourceFiles/nx/settings/translation_settings_box.cpp"
)
cmake = read("Telegram/cmake/nx.cmake")
manifest = read(".fork/features/translation.yml")

providers = {item["id"]: item for item in catalog["providers"]}
expected = {
    "caiyun_v1": "https://api.interpreter.caiyunai.com/v1/translator",
    "deepl_free": "https://api-free.deepl.com/v2/translate",
    "deepl_pro": "https://api.deepl.com/v2/translate",
    "google_cloud_v2": "https://translation.googleapis.com/language/translate/v2",
    "microsoft_v3": "https://api.cognitive.microsofttranslator.com/translate",
    "yandex_cloud_v2":
        "https://translate.api.cloud.yandex.net/translate/v2/translate",
}
require(catalog["defaultProvider"] == "telegram", "Telegram is not the default")
require(
    catalog["implicitFallbackPolicy"] == "forbidden",
    "implicit fallback is not forbidden",
)
for identifier, endpoint in expected.items():
    item = providers[identifier]
    require(item["fixedEndpoint"] == endpoint, f"wrong endpoint for {identifier}")
    require(item["requestMethod"] == "POST", f"{identifier} is not POST")
    require(item["textLocation"] == "json_body",
            f"{identifier} text is not in JSON")
    require(item["redirectPolicy"] == "forbidden",
            f"{identifier} redirects are not forbidden")

require(
    "return Nx::Translation::CreateProvider(session);" in factory,
    "upstream provider factory is not routed through NX",
)
require("CreateAutomaticTranslateProvider" in factory_header,
        "automatic Telegram provider factory is not declared")
automatic_factory = factory[
    factory.index("CreateAutomaticTranslateProvider("):
    factory.index("TranslateProviderRequest PrepareTranslateProviderRequest(")
]
require("return CreateMTProtoTranslateProvider(session);" in automatic_factory,
        "automatic translation does not own a Telegram provider")
tracker_constructor = tracker[
    tracker.index("TranslateTracker::TranslateTracker("):
    tracker.index("TranslateTracker::~TranslateTracker()")
]
require("Ui::CreateAutomaticTranslateProvider(" in tracker_constructor,
        "automatic tracker still uses the manual provider registry")
require("Ui::CreateTranslateProvider(" not in tracker_constructor,
        "manual provider selection still reaches automatic translation")
require("_provider->supportsMessageId()" in tracker,
        "automatic rich-message capability is not derived from Telegram")
require(
    "Ui::PrepareTranslateProviderRequest(\n"
    "\t\t\t\t_provider.get()," in tracker,
    "automatic request preparation does not use the Telegram provider",
)
require("_provider->requestBatch(" in tracker,
        "automatic batch does not use the dedicated Telegram provider")
require("CreateUrlTranslateProvider" not in factory,
        "unsafe URL provider remains reachable from the factory")
require("CreateMTProtoTranslateProvider(session)" in provider,
        "Telegram provider adapter is missing")
require("std::make_unique<UnavailableProvider>()" in provider,
        "unknown/local provider does not fail closed")
require("std::make_unique<RegistryProvider>(session)" in provider,
        "provider factory does not return the runtime registry")
require(provider.count("backend(SelectedProvider())") == 1,
        "manual provider selection is not re-evaluated per request")
registry_batch = provider[
    provider.index("void RegistryProvider::requestBatch("):
    provider.index("not_null<Ui::TranslateProvider*> RegistryProvider::backend(")
]
require("backend(Provider::kTelegram)->requestBatch(" in registry_batch,
        "automatic batch translation is not fixed to Telegram")
require("SelectedProvider()" not in registry_batch,
        "automatic batch translation still dispatches to the manual provider")

for token in (
    '"X-Authorization"',
    '"token "',
    'u"source"_q, QJsonArray{ text }',
    'u"trans_type"_q, u"auto2"_q + to',
    'u"detect"_q, true',
    'u"media"_q, u"text"_q',
    'u"request_id"_q, QUuid::createUuid()',
    '"Authorization"',
    '"DeepL-Auth-Key "',
    '"X-Goog-Api-Key"',
    '"Ocp-Apim-Subscription-Key"',
    '"Ocp-Apim-Subscription-Region"',
    '"Api-Key "',
    'u"folderId"_q',
    'u"targetLanguageCode"_q',
    'u"api-version"_q, u"3.0"_q',
    'u"to"_q, to',
    "QNetworkRequest::ManualRedirectPolicy",
    "Ui::LayerOption::KeepOther",
    "_network.post(",
    "setTransferTimeout(",
    "kMaxResponseBytes",
    "ConsumeResponse(",
    "reply->read(qint64(remaining) + 1)",
    "response->overflow",
):
    require(token in cloud, f"missing cloud transport invariant: {token}")

consume = cloud[
    cloud.index("void ConsumeResponse("):
    cloud.index("std::optional<QString> ParseResponse(")
]
require("readAll()" not in consume,
        "response cap cannot depend on an unbounded final read")
require(
    consume.index("reply->read(qint64(remaining) + 1)")
    < consume.index("state->overflow = true")
    < consume.index("state->body.append(chunk)"),
    "response bytes are appended before the cumulative cap check",
)

deepl_target = cloud[
    cloud.index("[[nodiscard]] QString DeepLTarget("):
    cloud.index("[[nodiscard]] std::optional<QString> CaiyunTarget(")
]
for token in (
    'const auto base = code.section(\'-\', 0, 0);',
    'base == u"en"_q',
    'code == u"en-gb"_q',
    'u"EN-GB"_q : u"EN-US"_q',
    'base == u"pt"_q',
    'code == u"pt-br"_q',
    'u"PT-BR"_q : u"PT-PT"_q',
    'code == u"zh-cn"_q',
    'code == u"zh-sg"_q',
    'code == u"zh-hans"_q',
    'code == u"zh-tw"_q',
    'code == u"zh-hk"_q',
    'code == u"zh-mo"_q',
    'code == u"zh-hant"_q',
    'return u"ZH-HANS"_q;',
    'return u"ZH-HANT"_q;',
    'base == u"no"_q',
    'base == u"nb"_q',
    'return u"NB"_q;',
    "return base.toUpper();",
):
    require(token in deepl_target,
            f"DeepL target mapping invariant is missing: {token}")
require("return code.toUpper();" not in deepl_target,
        "DeepL regional fallback does not strip the regional suffix")
require("code.section('-', 0, 0)" in cloud,
        "Yandex regional suffix is not stripped")
provider_target = cloud[
    cloud.index("[[nodiscard]] std::optional<QString> ProviderTarget("):
    cloud.index("[[nodiscard]] std::optional<PreparedRequest> PrepareRequest(")
]
for token in (
    "Id::kGoogleCloudV2",
    "Id::kYandexCloudV2",
    "Id::kMicrosoftV3",
    '== u"nb"_q) ? u"no"_q',
    '== u"no"_q',
    'return u"nb"_q;',
):
    require(token in provider_target,
            f"provider target alias is missing: {token}")
for mapping in ('u"zh"_q', 'u"zh-Hant"_q', 'u"en"_q', 'u"ja"_q',
                'u"ko"_q'):
    require(mapping in cloud, f"Caiyun target mapping is missing: {mapping}")
require("return ranges::contains(supported, base)" in cloud
        and ": std::nullopt;" in cloud,
        "unsupported Caiyun target language does not fail closed")
require('value(u"target"_q).toArray()' in cloud
        and "translated.join('\\n')" in cloud,
        "Caiyun target array is not joined safely")
attribution = "Translation provided by Caiyun LingoCloud"
chinese_attribution = "数据来自-彩云小译"
require(attribution in cloud,
        "Caiyun consent attribution is missing")
require(chinese_attribution in cloud,
        "required Caiyun Chinese consent attribution is missing")
require(attribution in settings_ui,
        "Caiyun settings attribution is missing")
require(chinese_attribution in settings_ui,
        "required Caiyun Chinese settings attribution is missing")
require(chinese_attribution in manifest,
        "Caiyun bilingual attribution is missing from the manifest")
require("Secrets::Slot::Caiyun" in credentials,
        "Caiyun credential is not mapped to its vault slot")
require(not re.search(r'"token [^" ]{8,}"', cloud),
        "a concrete Caiyun token is embedded in the adapter")
caiyun = cloud[
    cloud.index("case Id::kCaiyunV1:"):
    cloud.index("case Id::kDeeplFree:")
]
require("result.url.setQuery" not in caiyun,
        "Caiyun credential or payload must not enter the URL")
require(caiyun.count("credential.key") == 1,
        "Caiyun token must be read only into its authorization header")

microsoft = cloud[
    cloud.index("case Id::kMicrosoftV3:"):
    cloud.index("case Id::kYandexCloudV2:")
]
query_items = re.findall(
    r'query\.addQueryItem\(u"([^"]+)"_q, ([^)]+)\);',
    microsoft,
)
require(
    query_items == [("api-version", 'u"3.0"_q'), ("to", "to")],
    f"Microsoft query allowlist changed: {query_items}",
)
require(microsoft.count("result.url.setQuery(query);") == 1,
        "Microsoft URL query is not set exactly once")
for forbidden in ("credential.key", "credential.context", "api-key", "token"):
    query_block = microsoft[:microsoft.index("result.url.setQuery(query);")]
    require(forbidden not in query_block,
            f"Microsoft query contains secret input: {forbidden}")

consent = cloud.index("Ui::MakeConfirmBox")
attempt = cloud.index("NetworkGateway::EvaluateAttempt")
post = cloud.index("_network.post")
require(consent < attempt < post, "consent, policy and POST ordering is unsafe")
batch = cloud[cloud.index("CloudTranslateProvider::requestBatch"):
              cloud.index("CloudTranslateProvider::performRequest")]
for forbidden in ("Secrets::Read", "_network.post", "MakeConfirmBox"):
    require(forbidden not in batch,
            f"defensive cloud batch path performs side effects: {forbidden}")

require("applyNetworkRoute(prepared->url)" in cloud,
        "route resolution does not use the prepared request URL")
route = cloud[
    cloud.index("auto CloudTranslateProvider::applyNetworkRoute("):
    cloud.index("auto CloudTranslateProvider::applyExactProxy(")
]
for token in (
    "settings.isDisabled()",
    "settings.isSystem()",
    "settings.isEnabled()",
    "QNetworkProxyFactory::systemProxyForQuery(",
    "QNetworkProxyQuery(url)",
    "proxies.isEmpty()",
    "proxies.front()",
    "selected.type != Type::Socks5",
    "selected.type != Type::Http",
    "applyExactProxy(MTP::ToNetworkProxy(selected))",
):
    require(token in route, f"network route invariant is missing: {token}")
require(route.index("settings.isDisabled()")
        < route.index("settings.isSystem()")
        < route.index("settings.isEnabled()"),
        "disabled, system and custom proxy modes are not distinct")
require("QNetworkProxyFactory::proxyForQuery(" not in route,
        "system mode may inherit an unpinned application proxy")
system_route = route[
    route.index("} else if (settings.isSystem()) {"):
    route.index("} else if (!settings.isEnabled()) {")
]
require(re.search(
    r"return proxies\.isEmpty\(\)\s*"
    r"\?\s*std::nullopt\s*"
    r":\s*applyExactProxy\(proxies\.front\(\)\);",
    system_route,
), "system proxy mode does not fail closed or pin only its first route")
exact_proxy = cloud[
    cloud.index("auto CloudTranslateProvider::applyExactProxy("):
    cloud.index("void CloudTranslateProvider::cancelActiveRequests(")
]
for token in (
    "QNetworkProxy::Socks5Proxy",
    "QNetworkProxy::HttpProxy",
    "QNetworkProxy::NoProxy",
    "QNetworkProxy::DefaultProxy",
    "QNetworkProxy::HttpCachingProxy",
    "QNetworkProxy::FtpCachingProxy",
):
    require(token in exact_proxy,
            f"exact proxy classification is missing: {token}")
unsupported_proxy = exact_proxy[
    exact_proxy.index("case QNetworkProxy::DefaultProxy:"):
    exact_proxy.rindex("return std::nullopt;")
]
require("_network.setProxy" not in unsupported_proxy,
        "unsupported system proxy silently changes to another route")
require(exact_proxy.count("_network.setProxy(proxy);") == 2,
        "HTTP/SOCKS and direct routes are not pinned exactly")
require('return "proxy";' in exact_proxy
        and 'return "direct";' in exact_proxy,
        "ledger route is not derived from the pinned HTTP route")

request = cloud[
    cloud.index("void CloudTranslateProvider::request("):
    cloud.index("void CloudTranslateProvider::requestBatch(")
]
for token in (
    "const auto generation = ++_consentGeneration;",
    "cancelPendingConsent(true);",
    "weak->_consentGeneration != generation",
    ".generation = generation",
    "_pendingConsent = state;",
    "_pendingConsentBox = Ui::show(",
    "consumePendingConsent(state)",
):
    require(token in request,
            f"pending consent generation invariant is missing: {token}")
require(request.count("weak->_consentGeneration != generation") == 2,
        "reentrant cancellation can overwrite a newer consent request")
require("weak->_consentGeneration == state->generation" in request,
        "confirm close can dispatch a request from a stale generation")
confirm = request[
    request.index(".confirmed ="):
    request.index(".cancelled =")
]
require(confirm.index("consumePendingConsent(state)")
        < confirm.index("close();")
        < confirm.index("weak->_consentGeneration == state->generation")
        < confirm.index("weak->performRequest("),
        "stale consent can reach the cloud request")
consume_consent = cloud[
    cloud.index("bool CloudTranslateProvider::consumePendingConsent("):
    cloud.index("void CloudTranslateProvider::cancelPendingConsent(")
]
for token in (
    "_pendingConsent != state",
    "state->finished",
    "state->generation != _consentGeneration",
    "_pendingConsent.reset();",
    "_pendingConsentBox.reset();",
):
    require(token in consume_consent,
            f"pending consent guard is missing: {token}")
cancel_consent = cloud[
    cloud.index("void CloudTranslateProvider::cancelPendingConsent("):
    cloud.index("auto CloudTranslateProvider::applyNetworkRoute(")
]
for token in (
    "base::take(_pendingConsent)",
    "state->finished = true;",
    "box->closeBox();",
    "done(Failure());",
):
    require(token in cancel_consent,
            f"pending consent cancellation is incomplete: {token}")
require(cancel_consent.index("state->finished = true;")
        < cancel_consent.index("box->closeBox();")
        < cancel_consent.index("done(Failure());"),
        "old consent is not made inert before it is closed and completed")
require("cancelPendingConsent(false);" in cloud,
        "provider destruction does not invalidate pending consent")
require("reply->abort();" in cloud,
        "active cloud requests are not cancelled")
require("SelectedProvider() != _provider" in cloud,
        "stale cloud consent can outlive provider selection")

require("NX/translation" not in settings,
        "credential material must not be stored in provider prefs")
require("writePref<QByteArray>" in settings,
        "provider id preference is missing")
require("saveSettingsDelayed()" in settings,
        "provider preference is not scheduled for persistence")
for field in ("Folder ID", "Region (optional)", "API key"):
    require(field in settings_ui, f"credential UI field missing: {field}")
require("Secrets::Write(" in settings_ui, "credential UI bypasses OS vault")
require("Local neural translation" in settings_ui,
        "local feasibility gate is not visible")
require("feasibility-gated" in settings_ui,
        "local adapter is not explicitly unavailable")
require("Unavailable saved provider" in settings_ui,
        "unknown saved provider is visually hidden")
require("NXC1" not in credentials, "credential magic must remain binary")
require("Automatic translation " in settings_ui
        and "always uses Telegram" in settings_ui,
        "settings do not disclose the fixed automatic Telegram policy")
require("automatic-batch-fixed-telegram" in manifest,
        "manifest does not define the fixed automatic Telegram policy")

for path in (
    "nx/translation/cloud_translate_provider.cpp",
    "nx/translation/translation_credentials.cpp",
    "nx/translation/translation_provider.cpp",
    "nx/translation/translation_settings.cpp",
    "nx/settings/translation_settings_box.cpp",
):
    require(path in cmake, f"translation source missing from CMake: {path}")

print("translation checks passed")
