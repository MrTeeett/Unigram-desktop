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
consent_ui = read(
    "Telegram/SourceFiles/nx/translation/automatic_translation_consent.cpp"
)
tracker = read(
    "Telegram/SourceFiles/history/view/history_view_translate_tracker.cpp"
)
tracker_header = read(
    "Telegram/SourceFiles/history/view/history_view_translate_tracker.h"
)
history_item = read("Telegram/SourceFiles/history/history_item.cpp")
history_components = read(
    "Telegram/SourceFiles/history/history_item_components.h"
)
history_model = read("Telegram/SourceFiles/history/history.cpp")
translate_bar = read(
    "Telegram/SourceFiles/history/view/history_view_translate_bar.cpp"
)
peer_menu = read("Telegram/SourceFiles/window/window_peer_menu.cpp")
account = read("Telegram/SourceFiles/main/main_account.cpp")
credentials = read(
    "Telegram/SourceFiles/nx/translation/translation_credentials.cpp"
)
settings = read("Telegram/SourceFiles/nx/translation/translation_settings.cpp")
settings_ui = read(
    "Telegram/SourceFiles/nx/settings/translation_settings_box.cpp"
)
network_purpose = read(
    "Telegram/SourceFiles/nx/contracts/nx_network_purpose.h"
)
translation_contract = read(
    "Telegram/SourceFiles/nx/contracts/nx_translation_provider.h"
)
cmake = read("Telegram/cmake/nx.cmake")
manifest = read(".fork/features/translation.yml")
hooks = read(".fork/hooks.yml")

providers = {item["id"]: item for item in catalog["providers"]}
expected = {
    "caiyun_v1": "https://api.interpreter.caiyunai.com/v1/translator",
    "deepl_free": "https://api-free.deepl.com/v2/translate",
    "deepl_pro": "https://api.deepl.com/v2/translate",
    "google_cloud_v2":
        "https://translation.googleapis.com/language/translate/v2",
    "google_web": "https://translate.google.com/translate_a/single",
    "microsoft_v3":
        "https://api.cognitive.microsofttranslator.com/translate",
    "yandex_cloud_v2":
        "https://translate.api.cloud.yandex.net/translate/v2/translate",
}
require(catalog["defaultProvider"] == "telegram", "Telegram is not default")
require(
    catalog["implicitFallbackPolicy"] == "forbidden",
    "implicit translation fallback is not forbidden",
)
automatic_policy = catalog["automaticModePolicy"]
require(
    automatic_policy == {
        "defaultProvider": "telegram",
        "cloudAuthorization": "per_dialog_standing_opt_in",
        "grantBinding": [
            "account", "dialog", "provider_id", "fixed_endpoint",
            "consent_version",
        ],
        "consentVersion": 1,
        "serverFlagsAuthorizeCloud": False,
        "providerChangeRevokesConsent": True,
        "unsupportedContentPolicy": "leave_untranslated",
    },
    "automatic translation contract changed",
)
for identifier, endpoint in expected.items():
    item = providers[identifier]
    require(item["fixedEndpoint"] == endpoint, f"wrong endpoint: {identifier}")
    require(item["requestMethod"] == "POST", f"{identifier} is not POST")
    require(
        item["textLocation"]
        == ("form_body" if identifier == "google_web" else "json_body"),
        f"{identifier} leaks text",
    )
    require(item["redirectPolicy"] == "forbidden",
            f"{identifier} redirects are not forbidden")

for token in (
    "kAutomaticTranslation",
    '"AutomaticTranslation"',
    "NetworkAuthorization::kOptIn",
):
    require(token in network_purpose, f"automatic network purpose missing: {token}")
for token in (
    "kAutomaticTranslationConsentVersion",
    "kServerFlagsAuthorizeAutomaticCloud = false",
    "kAutomaticProviderChangeRevokesConsent = true",
    '"leave_untranslated"',
):
    require(token in translation_contract,
            f"automatic translation contract token missing: {token}")
catalog_fingerprint = re.search(
    r"translation-providers\.v1\.json \(([0-9a-f]{64})\)",
    translation_contract,
)
require(catalog_fingerprint
        and catalog_fingerprint.group(1) in settings,
        "persisted automatic grants are not bound to this exact catalog")

require("return Nx::Translation::CreateProvider(session);" in factory,
        "manual factory does not route through NX")
require("CreateAutomaticTranslateProvider" in factory_header,
        "automatic factory is not declared")
automatic_factory = factory[
    factory.index("CreateAutomaticTranslateProvider("):
    factory.index("rpl::producer<> AutomaticTranslateProviderChanges(")
]
for token in (
    "base::make_weak(history)",
    "const auto providerTag",
    "Nx::Translation::CreateAutomaticProvider(",
    "weak->translatedTo() != to",
    "translateChatEnabled()",
    "PeerData::TranslationFlag::Disabled",
    "FullMsgId(peerId, MsgId(request.msgId))",
    "item->history() == weak.get()",
    "!item->out()", "!item->richPage()",
    "item->originalText().text == request.text.text",
    "AutomaticProviderCacheTag(",
):
    require(token in automatic_factory,
            f"automatic live-dialog factory guard missing: {token}")
require("CreateUrlTranslateProvider" not in factory,
        "unsafe URL translation provider is reachable")

manual_factory = provider[
    provider.index("std::unique_ptr<Ui::TranslateProvider> CreateProvider("):
    provider.index("std::unique_ptr<Ui::TranslateProvider> "
                   "CreateAutomaticProvider(")
]
automatic_registry = provider[
    provider.index("std::unique_ptr<Ui::TranslateProvider> "
                   "CreateAutomaticProvider("):
]
require("std::make_unique<RegistryProvider>(session)" in manual_factory,
        "manual provider registry is missing")
require(provider.count("backend(SelectedProvider())") == 1,
        "manual selection is not evaluated per request")
require("CreateMTProtoTranslateProvider(session)" in provider,
        "Telegram provider adapter is missing")
require("std::make_unique<UnavailableProvider>()" in provider,
        "unknown/local provider does not fail closed")
registry_batch = provider[
    provider.index("void RegistryProvider::requestBatch("):
    provider.index("not_null<Ui::TranslateProvider*> RegistryProvider::backend(")
]
require("backend(Provider::kTelegram)->requestBatch(" in registry_batch,
        "manual registry batch policy is not fixed to Telegram")
require("SelectedProvider()" not in registry_batch,
        "manual selector changes the fixed registry batch policy")
for token in (
    "AutomaticProviderFor(session, peerId)",
    "provider == Provider::kTelegram",
    "CreateAutomaticCloudTranslateProvider(",
    "std::make_unique<UnavailableProvider>()",
):
    require(token in automatic_registry,
            f"automatic provider branch is missing: {token}")
require("SelectedProvider()" not in automatic_registry,
        "manual selector controls the automatic provider")

for token in (
    '"X-Authorization"', '"token "',
    'u"source"_q, QJsonArray{ text }',
    'u"trans_type"_q, u"auto2"_q + to',
    'u"detect"_q, true', 'u"media"_q, u"text"_q',
    'u"request_id"_q, QUuid::createUuid()',
    '"Authorization"', '"DeepL-Auth-Key "', '"X-Goog-Api-Key"',
    '"Ocp-Apim-Subscription-Key"',
    '"Ocp-Apim-Subscription-Region"', '"Api-Key "',
    'u"folderId"_q', 'u"targetLanguageCode"_q',
    'u"api-version"_q, u"3.0"_q', 'u"to"_q, to',
    "QNetworkRequest::ManualRedirectPolicy", "Ui::LayerOption::KeepOther",
    "_network.post(",
    '"application/x-www-form-urlencoded; charset=utf-8"',
    "setTransferTimeout(", "kMaxResponseBytes", "ConsumeResponse(",
    "reply->read(qint64(remaining) + 1)", "response->overflow",
):
    require(token in cloud, f"cloud transport invariant missing: {token}")

consume = cloud[cloud.index("void ConsumeResponse("):
                cloud.index("std::optional<QString> ParseResponse(")]
require("readAll()" not in consume, "response cap uses an unbounded final read")
require(consume.index("reply->read(qint64(remaining) + 1)")
        < consume.index("state->overflow = true")
        < consume.index("state->body.append(chunk)"),
        "response bytes are appended before the hard cap check")
parse = cloud[cloud.index("std::optional<QString> ParseResponse("):
              cloud.index("QString PreviewText(")]
require(parse.count("size() == 1") >= 5,
        "provider responses are not correlated one-to-one")

deepl_target = cloud[cloud.index("QString DeepLTarget("):
                     cloud.index("std::optional<QString> CaiyunTarget(")]
for token in (
    "const auto base = code.section('-', 0, 0);",
    'base == u"en"_q', 'code == u"en-gb"_q',
    'u"EN-GB"_q : u"EN-US"_q', 'base == u"pt"_q',
    'code == u"pt-br"_q', 'u"PT-BR"_q : u"PT-PT"_q',
    'code == u"zh-cn"_q', 'code == u"zh-sg"_q',
    'code == u"zh-hans"_q', 'code == u"zh-tw"_q',
    'code == u"zh-hk"_q', 'code == u"zh-mo"_q',
    'code == u"zh-hant"_q', 'return u"ZH-HANS"_q;',
    'return u"ZH-HANT"_q;', 'base == u"no"_q', 'base == u"nb"_q',
    'return u"NB"_q;', "return base.toUpper();",
):
    require(token in deepl_target, f"DeepL target alias missing: {token}")
require("return code.toUpper();" not in deepl_target,
        "DeepL regional fallback does not strip the regional suffix")
provider_target = cloud[cloud.index("std::optional<QString> ProviderTarget("):
                        cloud.index("std::optional<PreparedRequest> "
                                    "PrepareRequest(")]
for token in (
    "Id::kGoogleCloudV2", "Id::kGoogleWeb", "Id::kYandexCloudV2",
    "Id::kMicrosoftV3",
    '== u"nb"_q) ? u"no"_q', 'return u"nb"_q;',
):
    require(token in provider_target,
            f"provider target alias missing: {token}")
require("code.section('-', 0, 0)" in provider_target,
        "provider aliases do not normalize regional language codes")

caiyun_target = cloud[cloud.index("std::optional<QString> CaiyunTarget("):
                      cloud.index("std::optional<QString> ProviderTarget(")]
for mapping in ('u"zh"_q', 'u"zh-Hant"_q', 'u"en"_q', 'u"ja"_q',
                'u"ko"_q'):
    require(mapping in caiyun_target,
            f"Caiyun target mapping is missing: {mapping}")
require("return ranges::contains(supported, base)" in caiyun_target
        and ": std::nullopt;" in caiyun_target,
        "unsupported Caiyun target language does not fail closed")
require('value(u"target"_q).toArray()' in parse
        and "translated.join('\\n')" in parse,
        "Caiyun target array is not correlated and joined safely")

caiyun_request = cloud[cloud.index("case Id::kCaiyunV1:"):
                       cloud.index("case Id::kDeeplFree:")]
require("result.url.setQuery" not in caiyun_request,
        "Caiyun credential or payload enters the URL")
require(caiyun_request.count("credential.key") == 1,
        "Caiyun token is not confined to its authorization header")

microsoft = cloud[cloud.index("case Id::kMicrosoftV3:"):
                  cloud.index("case Id::kYandexCloudV2:")]
query_items = re.findall(
    r'query\.addQueryItem\(u"([^"]+)"_q, ([^)]+)\);', microsoft)
require(query_items == [("api-version", 'u"3.0"_q'), ("to", "to")],
        f"Microsoft query allowlist changed: {query_items}")
require(microsoft.count("result.url.setQuery(query);") == 1,
        "Microsoft URL query is not set exactly once")
query_block = microsoft[:microsoft.index("result.url.setQuery(query);")]
for forbidden in ("credential.key", "credential.context", "api-key", "token"):
    require(forbidden not in query_block,
            f"Microsoft query contains secret input: {forbidden}")

google_web = cloud[cloud.index("case Id::kGoogleWeb:"):
                   cloud.index("case Id::kMicrosoftV3:")]
google_web_query = google_web[:google_web.index("result.url.setQuery(query);")]
require(re.findall(
    r'query\.addQueryItem\(u"([^"]+)"_q, ([^)]+)\);',
    google_web_query,
) == [
    ("dj", 'u"1"_q'), ("sl", 'u"auto"_q'), ("tl", "to"),
    ("ie", 'u"UTF-8"_q'), ("oe", 'u"UTF-8"_q'),
    ("client", 'u"at"_q'), ("dt", 'u"t"_q'), ("otf", 'u"2"_q'),
], "Google Web query allowlist changed")
require("text" not in google_web_query and 'u"q"_q' not in google_web_query,
        "Google Web message text enters the URL query")
require('form.addQueryItem(u"q"_q, text);' in google_web,
        "Google Web message text is not in the POST form body")
for forbidden in ("credential.key", "credential.context"):
    require(forbidden not in google_web,
            f"Google Web unexpectedly consumes a credential: {forbidden}")

route = cloud[cloud.index("CloudTranslateProvider::applyNetworkRoute("):
              cloud.index("CloudTranslateProvider::applyExactProxy(")]
require("applyNetworkRoute(prepared->url)" in cloud,
        "route resolution does not use the prepared request URL")
for token in (
    "settings.isDisabled()", "settings.isSystem()", "settings.isEnabled()",
    "QNetworkProxyFactory::systemProxyForQuery(", "QNetworkProxyQuery(url)",
    "proxies.isEmpty()", "proxies.front()", "Type::Socks5", "Type::Http",
    "applyExactProxy(MTP::ToNetworkProxy(selected))",
):
    require(token in route, f"network route invariant missing: {token}")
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
exact_proxy = cloud[cloud.index("CloudTranslateProvider::applyExactProxy("):
                    cloud.index("CloudTranslateProvider::cancelActiveRequests(")]
require(exact_proxy.count("_network.setProxy(proxy);") == 2,
        "exact HTTP/SOCKS or direct route is not pinned")
for unsupported in ("DefaultProxy", "HttpCachingProxy", "FtpCachingProxy"):
    require(unsupported in exact_proxy,
            f"unsupported proxy is not fail-closed: {unsupported}")
for token in (
    "QNetworkProxy::Socks5Proxy", "QNetworkProxy::HttpProxy",
    "QNetworkProxy::NoProxy", "QNetworkProxy::DefaultProxy",
    "QNetworkProxy::HttpCachingProxy", "QNetworkProxy::FtpCachingProxy",
    'return "proxy";', 'return "direct";',
):
    require(token in exact_proxy,
            f"exact proxy classification is missing: {token}")
unsupported_proxy = exact_proxy[
    exact_proxy.index("case QNetworkProxy::DefaultProxy:"):
    exact_proxy.rindex("return std::nullopt;")
]
require("_network.setProxy" not in unsupported_proxy,
        "unsupported proxy silently changes to another route")

manual_request = cloud[cloud.index("CloudTranslateProvider::request("):
                       cloud.index("CloudTranslateProvider::requestBatch(")]
for token in (
    "if (_automatic)", "const auto generation = ++_consentGeneration;",
    "cancelPendingConsent(true);", "Ui::MakeConfirmBox(",
    "consumePendingConsent(state)",
    "weak->_consentGeneration == state->generation",
):
    require(token in manual_request, f"manual consent guard missing: {token}")
require(manual_request.count("weak->_consentGeneration != generation") == 2,
        "reentrant manual cancellation can overwrite a newer consent request")
require(manual_request.index("consumePendingConsent(state)")
        < manual_request.index("close();")
        < manual_request.index("weak->_consentGeneration == state->generation")
        < manual_request.index("weak->performRequest("),
        "stale manual consent can dispatch after close")

consume_consent = cloud[cloud.index("CloudTranslateProvider::consumePendingConsent("):
                        cloud.index("CloudTranslateProvider::cancelPendingConsent(")]
for token in (
    "_pendingConsent != state", "state->finished",
    "state->generation != _consentGeneration", "_pendingConsent.reset();",
    "_pendingConsentBox.reset();",
):
    require(token in consume_consent,
            f"pending consent guard is missing: {token}")
cancel_consent = cloud[cloud.index("CloudTranslateProvider::cancelPendingConsent("):
                       cloud.index("CloudTranslateProvider::applyNetworkRoute(")]
for token in (
    "base::take(_pendingConsent)", "state->finished = true;",
    "box->closeBox();", "done(Failure());",
):
    require(token in cancel_consent,
            f"pending consent cancellation is incomplete: {token}")
require(cancel_consent.index("state->finished = true;")
        < cancel_consent.index("box->closeBox();")
        < cancel_consent.index("done(Failure());"),
        "old consent is not inert before close and completion")
require("cancelPendingConsent(false);" in cloud,
        "provider destruction does not invalidate pending consent")
require("SelectedProvider() != _provider" in cloud,
        "stale manual provider selection can reach cloud egress")
require(cloud.index("Ui::MakeConfirmBox")
        < cloud.index("NetworkGateway::EvaluateAttempt")
        < cloud.index("_network.post"),
        "manual consent, policy evaluation and POST ordering is unsafe")

batch = cloud[cloud.index("CloudTranslateProvider::requestBatch("):
              cloud.index("CloudTranslateProvider::performRequest(")]
for token in (
    "if (!_automatic || _automaticBatch)", "requests.empty()",
    "_automaticBatch = state", "pumpAutomaticBatch(state)",
):
    require(token in batch, f"automatic batch guard missing: {token}")
require("MakeConfirmBox" not in batch,
        "automatic batch unexpectedly opens per-message consent")
pump = cloud[cloud.index("CloudTranslateProvider::pumpAutomaticBatch("):
             cloud.index("CloudTranslateProvider::consumePendingConsent(")]
for token in (
    "kMaxConcurrentAutomaticRequests = 1",
    "state->finished[index]", "++state->completed",
    "const auto failed = !result.text.has_value();", "if (failed)",
    "state->doneOne(skipped, Failure())", "_automaticBatch.reset()",
    "doneAll();",
):
    require(token in pump, f"sequential batch invariant missing: {token}")
require(pump.count("++state->completed;") == 2,
        "batch completion accounting is not exact for result + skipped items")

perform = cloud[cloud.index("CloudTranslateProvider::performRequest("):
                cloud.index("CloudTranslateProvider::pumpAutomaticBatch(")]
for token in (
    "AutomaticCloudGrantFor(_session, _peerId, _provider)",
    "textSize > providerPolicy.maxTextCharacters",
    "const auto freshAutomaticGrant", "freshAutomaticGrant->binding",
    "automaticGrant->binding", "_automaticRequestValid(request, to)",
    "NetworkPurpose::kAutomaticTranslation", "policy.userAction = !_automatic",
    "freshAutomaticGrant->explicitOptIn", "freshAutomaticGrant->consent",
    "freshAutomaticGrant->previewShown", "EvaluateAttempt(policy)",
    "TextWithEntities{ .text = *translated }", "_network.post(",
):
    require(token in perform, f"automatic egress invariant missing: {token}")
require(perform.count("AutomaticCloudGrantFor(") == 2,
        "automatic grant is not revalidated at the egress boundary")
require(perform.index("const auto freshAutomaticGrant")
        < perform.index("NetworkGateway::DefaultRequest")
        < perform.index("EvaluateAttempt(policy)")
        < perform.index("_network.post("),
        "fresh grant, policy and POST ordering is unsafe")
require(perform.rindex("_automaticRequestValid(request, to)")
        < perform.index("auto networkRequest = QNetworkRequest")
        < perform.index("_network.post("),
        "queued source/target validity is not rechecked immediately before POST")
require("policy.userAction = true" not in perform,
        "background automatic egress is mislabeled as a user action")
destructor = cloud[cloud.index("CloudTranslateProvider::~CloudTranslateProvider"):
                   cloud.index("CloudTranslateProvider::supportsMessageId")]
require("_automaticBatch.reset();" in destructor
        and "reply->abort();" in destructor,
        "provider destruction does not cancel composite network work")

for token in (
    "kAutomaticProviderPreference", "AutomaticSelectedProvider()",
    "kAutomaticTranslationConsentVersion", "kTranslationCatalogSha256",
    'u"accountId"_q', 'u"peerId"_q', 'u"provider"_q',
    'u"endpoint"_q', 'u"activation"_q', 'u"explicitOptIn"_q',
    'u"consent"_q', 'u"previewShown"_q', "record.size() != 12",
    "QUuid::createUuid()", "CloseAutomaticCloudGate();",
    "clearPref(kAutomaticGrantStorePreference)", "Core::App().saveSettings();",
    "AutomaticCloudGrantFor(session, peerId, provider)",
):
    require(token in settings, f"automatic grant invariant missing: {token}")
automatic_selector = settings[
    settings.index("Contracts::TranslationProviderId "
                   "AutomaticSelectedProvider()"):
    settings.index("AutomaticSelectedProviderValue()")
]
require("kTelegram" in automatic_selector
        and "kProviderPreference" not in automatic_selector,
        "automatic selector is not independent/default Telegram")
enable = settings[settings.index("bool EnableAutomaticCloud("):
                  settings.index("void UseTelegramForAutomaticTranslation(")]
require("kProviderPreference" not in enable,
        "manual provider selector controls cloud automation")
require(enable.index("CloseAutomaticCloudGate();")
        < enable.index("QUuid::createUuid()")
        < enable.index("writePref<QByteArray>("),
        "provider transition does not close the old gate before rotation")
invalidate = settings[settings.index("void InvalidateAutomaticCloudConsent("):
                      settings.index("AutomaticCloudGrantFor(")]
require("CloseAutomaticCloudGate();" in invalidate
        and "kAutomaticProviderPreference" not in invalidate,
        "credential change switches provider instead of invalidating consent")
grant = settings[settings.index("bool GrantAutomaticCloudForDialog("):
                 settings.index("void RevokeAutomaticCloudForDialog(")]
require(grant.index("WriteGrantStore(grants);")
        < grant.index("AutomaticCloudGrantFor(session, peerId, provider)"),
        "grant is not re-read after its durable write")
require("return AutomaticSelectedProvider();" in settings,
        "missing cloud grant silently falls back to Telegram")
require("NX/translation" not in settings,
        "credential material may be stored in ordinary preferences")
require("writePref<QByteArray>" in settings,
        "provider id preference is missing")
require("saveSettingsDelayed()" in settings,
        "manual provider preference is not scheduled for persistence")

for phrase in (
    "standing opt-in", "separate ", "confirmation in each ",
    "all eligible message text", "without a per-message dialog",
    "Telegram server ", "flags never grant cloud access",
    "Unsupported or oversized content", "never falls back",
    "Fixed endpoint:", "QUrl::FullyEncoded", "base::make_weak(controller)",
    "Outgoing messages and rich-page content are not eligible.",
):
    require(phrase in consent_ui, f"standing consent disclosure missing: {phrase}")
for source, label in ((cloud, "manual consent"), (consent_ui, "automatic consent")):
    require("no-key compatibility endpoint is experimental" in source
            and "the supported Google Cloud Translation API" in source
            and "may stop working" in source,
            f"Google Web experimental disclosure missing from {label}")
attribution = "Translation provided by Caiyun LingoCloud"
chinese_attribution = "数据来自-彩云小译"
for source, label in ((cloud, "manual consent"), (consent_ui, "automatic consent"),
                      (settings_ui, "settings"), (manifest, "manifest")):
    require(attribution in source and chinese_attribution in source,
            f"Caiyun bilingual attribution missing from {label}")

for token in (
    "AutomaticTranslateProviderChanges(", "refreshAutomaticProvider();",
    "_provider.reset();", "cancelSentRequest(false)",
    "_api.request(base::take(_richRequestId)).cancel()",
    "item->richPage() && !_provider->supportsMessageId()",
    "== Nx::Contracts::TranslationProviderId::kTelegram",
    "checkSummaryToTranslate(",
    "AutomaticTranslateProviderCacheTag(", "providerCacheTag",
    "item->originalText().text != sourceTexts[index]",
    "prepared.peerId = uint64(id.peer.value)",
    "prepared.msgId = id.msg.bare",
    "_1 && (_2 || _3 || _4)",
    "AutomaticSelectedProviderValue(",
    "cloudAutomatic || !item->history()->peer->autoTranslation()",
):
    require(token in tracker, f"tracker policy invariant missing: {token}")
require("_providerCacheTag" in tracker_header
        and "mtpRequestId _richRequestId" in tracker_header,
        "tracker cancellation/provenance state is missing")
disabled_tracking = tracker[
    tracker.index("void TranslateTracker::trackTranslationDisabled()"):
    tracker.index("void TranslateTracker::checkRecognized()")
]
require(disabled_tracking.index("revokeIfDisabled();")
        < disabled_tracking.index("rpl::skip(1)")
        and "RevokeAutomaticCloudForDialog(" in disabled_tracking,
        "an initially disabled/reopened chat can retain a cloud grant")
for token in (
    "QByteArray providerTag;", "translation->providerTag == providerTag",
):
    require(token in history_components + history_item,
            f"translation cache provenance missing: {token}")
require("GrantAutomaticCloudForDialog" not in history_model,
        "a Telegram server/channel flag can mint a cloud grant")
for token in (
    "RequestAutomaticTranslationForDialog(",
    "RevokeAutomaticCloudForDialog(", "AutomaticCloudGrantFor(",
):
    require(token in translate_bar, f"chat consent surface missing: {token}")
require("RequestAutomaticTranslationForDialog(" in peer_menu,
        "alternate chat translation surface bypasses consent")
require("!_peer->session().premium() && !cloudAutomatic" in peer_menu,
        "non-Premium cloud automation cannot be re-enabled")
require("RevokeAutomaticCloudForAccount(" in account
        and account.index("RevokeAutomaticCloudForAccount(")
        < account.index("destroySession(DestroyReason::LoggedOut)"),
        "logout does not purge account grants before session destruction")

for field in ("Folder ID", "Region (optional)", "API key"):
    require(field in settings_ui, f"credential UI field missing: {field}")
for token in (
    "Manual provider", "Automatic provider", "ShowAutomaticProviderChoice",
    "Manual provider credential", "Automatic provider credential",
    "Enable automatic cloud translation in chats",
    "RequestAutomaticCloudEnable", "InvalidateAutomaticCloudConsent",
    "Secrets::Write(", "Local neural translation", "feasibility-gated",
    "Unavailable saved provider",
):
    require(token in settings_ui, f"translation settings invariant missing: {token}")
automatic_credential = settings_ui[
    settings_ui.index('u"nx/translation/provider/automatic-credential"_q'):
    settings_ui.index('u"nx/translation/provider/caiyun-attribution"_q')
]
require(automatic_credential.count("AutomaticSelectedProvider()") >= 2
        and "AutomaticSelectedProviderValue(" in automatic_credential,
        "automatic credential row is not bound to the automatic provider")
automatic_choice = settings_ui[
    settings_ui.index("void ShowAutomaticProviderChoice("):
    settings_ui.index("} // namespace")
]
require(automatic_choice.index("!CredentialReady(selected)")
        < automatic_choice.index("ShowCredentialBox(controller, selected)")
        < automatic_choice.index("RequestAutomaticCloudEnable("),
        "an unconfigured automatic-only cloud provider is unreachable")
global_toggle = settings_ui[
    settings_ui.index('u"nx/translation/provider/automatic-enabled"_q'):
    settings_ui.index("auto credentialUpdates")
]
for token in (
    "AutomaticSelectedProviderValue(", "translateChatEnabled()",
    "setTranslateChatEnabled(checked)", "AutomaticCloudEnabled()",
    "InvalidateAutomaticCloudConsent(provider)",
):
    require(token in global_toggle,
            f"cloud-aware global translation toggle missing: {token}")
require(global_toggle.index("InvalidateAutomaticCloudConsent(provider)")
        < global_toggle.index("setTranslateChatEnabled(checked)"),
        "global cloud disable does not close consent before stopping tracking")
require("re-enabling requires" in settings_ui
        and "fresh confirmations" in settings_ui,
        "global cloud disable/re-enable semantics are not disclosed")
require("Secrets::Slot::Caiyun" in credentials,
        "Caiyun credential is not mapped to an OS-vault slot")
require("case Id::kGoogleWeb:" in credentials
        and "ProviderUsesNoCredential" in credentials
        and 'policy.credentialLocation == "none"' in credentials,
        "Google Web is not the single explicit credentialless adapter")
require("No key — experimental web endpoint" in settings_ui,
        "Google Web keyless status is not visible in settings")
require("NXC1" not in credentials, "credential magic must remain binary")
require(not re.search(r'"token [^" ]{8,}"', cloud),
        "a concrete Caiyun token is embedded in the adapter")

for path in (
    "nx/translation/automatic_translation_consent.cpp",
    "nx/translation/cloud_translate_provider.cpp",
    "nx/translation/translation_credentials.cpp",
    "nx/translation/translation_provider.cpp",
    "nx/translation/translation_settings.cpp",
    "nx/settings/translation_settings_box.cpp",
):
    require(path in cmake, f"translation source missing from CMake: {path}")
for hook in (
    "nx-translation-provider-factory", "nx-translation-provider-header",
    "nx-translation-automatic-tracker",
    "nx-translation-automatic-tracker-header", "nx-translation-cache-source",
    "nx-translation-cache-source-header",
    "nx-translation-cache-source-component", "nx-translation-chat-consent",
    "nx-translation-peer-menu-consent", "nx-translation-logout-purge",
):
    require(f"- id: {hook}" in hooks, f"upstream hook is unregistered: {hook}")

print("translation checks passed")
