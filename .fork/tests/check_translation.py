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
provider = read("Telegram/SourceFiles/nx/translation/translation_provider.cpp")
cloud = read("Telegram/SourceFiles/nx/translation/cloud_translate_provider.cpp")
credentials = read(
    "Telegram/SourceFiles/nx/translation/translation_credentials.cpp"
)
settings = read("Telegram/SourceFiles/nx/translation/translation_settings.cpp")
settings_ui = read(
    "Telegram/SourceFiles/nx/settings/translation_settings_box.cpp"
)
cmake = read("Telegram/cmake/nx.cmake")

providers = {item["id"]: item for item in catalog["providers"]}
expected = {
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
require("CreateUrlTranslateProvider" not in factory,
        "unsafe URL provider remains reachable from the factory")
require("CreateMTProtoTranslateProvider(session)" in provider,
        "Telegram provider adapter is missing")
require("std::make_unique<UnavailableProvider>()" in provider,
        "unknown/local provider does not fail closed")
require("std::make_unique<RegistryProvider>(session)" in provider,
        "provider factory does not return the runtime registry")
require(provider.count("backend(SelectedProvider())") == 2,
        "provider selection is not re-evaluated for requests and batches")

for token in (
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

require("DeepLTarget" in cloud, "DeepL target mapping is missing")
for mapping in ("EN-US", "PT-PT", "ZH-HANS", "ZH-HANT"):
    require(mapping in cloud, f"DeepL target mapping is missing: {mapping}")
require("code.section('-', 0, 0)" in cloud,
        "Yandex regional suffix is not stripped")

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
    require(forbidden not in batch, f"cloud batch is not fail closed: {forbidden}")

require("_network.setProxy(MTP::ToNetworkProxy(selected))" in cloud,
        "ledger proxy route is not backed by the HTTP manager proxy")
require('_network.setProxy(QNetworkProxy::NoProxy)' in cloud,
        "direct route is not made explicit")
require("selected.type != Type::Socks5" in cloud,
        "unsupported Telegram/Web proxies are not rejected")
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

for path in (
    "nx/translation/cloud_translate_provider.cpp",
    "nx/translation/translation_credentials.cpp",
    "nx/translation/translation_provider.cpp",
    "nx/translation/translation_settings.cpp",
    "nx/settings/translation_settings_box.cpp",
):
    require(path in cmake, f"translation source missing from CMake: {path}")

print("translation checks passed")
