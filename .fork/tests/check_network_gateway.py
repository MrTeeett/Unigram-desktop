#!/usr/bin/env python3

import json
import re
from pathlib import Path
import subprocess


ROOT = Path(__file__).resolve().parents[2]
GATEWAY_HEADER = ROOT / "Telegram/SourceFiles/unigram/network_gateway.h"
GATEWAY_SOURCE = ROOT / "Telegram/SourceFiles/unigram/network_gateway.cpp"
PRIVACY_HEADER = ROOT / "Telegram/SourceFiles/unigram/privacy_policy.h"
PRIVACY_SOURCE = ROOT / "Telegram/SourceFiles/unigram/privacy_policy.cpp"
CONTRACT = ROOT / "Telegram/SourceFiles/unigram/contracts/unigram_network_policy.h"
PURPOSES = ROOT / "Telegram/SourceFiles/unigram/contracts/unigram_network_purpose.h"
CMAKE = ROOT / "Telegram/cmake/unigram.cmake"
FEATURE = ROOT / ".fork/features/network-policy.yml"
OPTIONAL_TELEMETRY = ROOT / ".fork/features/optional-telemetry.yml"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


header = GATEWAY_HEADER.read_text(encoding="utf-8")
source = GATEWAY_SOURCE.read_text(encoding="utf-8")
privacy_header = PRIVACY_HEADER.read_text(encoding="utf-8")
privacy_source = PRIVACY_SOURCE.read_text(encoding="utf-8")
contract = CONTRACT.read_text(encoding="utf-8")
purposes = PURPOSES.read_text(encoding="utf-8")
cmake = CMAKE.read_text(encoding="utf-8")
feature = FEATURE.read_text(encoding="utf-8")
optional_telemetry = OPTIONAL_TELEMETRY.read_text(encoding="utf-8")

for declaration in (
    "DefaultRequest(",
    "Evaluate(",
    "EvaluateAttempt(",
    "PurposeForTelemetry(",
):
    require(declaration in header, f"missing gateway declaration: {declaration}")

require(
    source.count("Contracts::EvaluateNetworkPolicy(request)") == 1,
    "gateway must delegate exactly once to the shared evaluator",
)
require(
    "result.enabled = policy.defaultEnabled;" in source,
    "gateway defaults must come from the shared purpose catalog",
)
require(
    "result.endpointClass = policy.endpointClass;" in source,
    "gateway endpoint class must come from the shared purpose catalog",
)
require(
    'std::string_view route = "none";' in contract
    and 'result.route = "direct";' not in source
    and 'result.route = "proxy";' not in source,
    "gateway must not invent a platform route",
)
require(
    "return Contracts::NetworkPurpose::kUnknown;" in source,
    "unknown telemetry categories must map to an unknown purpose",
)
require(
    "input.purpose == NetworkPurpose::kUnknown" in contract
    and "NetworkDecisionReason::kUnknownPurpose" in contract,
    "shared evaluator must deny unknown purposes",
)
require(
    "case NetworkPurpose::kCrashReport:\n"
    "      return {purpose, \"CrashReport\", \"deny\", false" in purposes,
    "crash transport must remain disabled by default",
)
require(
    "case NetworkPurpose::kTelegramMtproto:\n"
    "      return {purpose, \"TelegramMtproto\", \"allow\", true" in purposes,
    "mandatory MTProto must remain enabled by the shared default catalog",
)

mappings = {
    "kCrashReportUpload": "kCrashReport",
    "kCallDebugUpload": "kTelegramMtproto",
    "kPremiumAppLog": "kTelegramMtproto",
    "kReadMetrics": "kTelegramMtproto",
}
for category, purpose in mappings.items():
    require(category in source, f"missing telemetry category mapping: {category}")
    require(purpose in source, f"missing telemetry purpose mapping: {purpose}")

gateway_callers = []
for candidate in (ROOT / "Telegram/SourceFiles/unigram").glob("*.cpp"):
    if "Contracts::EvaluateNetworkPolicy(" in candidate.read_text(encoding="utf-8"):
        gateway_callers.append(candidate.name)
require(
    gateway_callers == ["network_gateway.cpp"],
    "shared evaluator must be reached only through the platform gateway",
)

require(
    "NetworkGateway::DefaultRequest(" in privacy_source
    and "NetworkGateway::PurposeForTelemetry(category)" in privacy_source
    and "NetworkGateway::Evaluate(request)" in privacy_source,
    "optional telemetry must pass through the network gateway",
)
require(
    privacy_source.count(
        "request.enabled = request.enabled && Contracts::kTelemetryDefaultAllowed;"
    ) == 2
    and "return NetworkGateway::Evaluate(request).allowed();" in privacy_source
    and "return NetworkGateway::EvaluateAttempt(request).allowed();" in privacy_source,
    "category authorization must be included in pure and recorded decisions",
)
require(
    "IsMandatoryTelegramProtocol(" in privacy_header
    and "NetworkPurpose::kTelegramBootstrap" in privacy_source
    and "NetworkPurpose::kTelegramMtproto" in privacy_source,
    "mandatory Telegram protocol must remain a separate policy boundary",
)
require(
    "IsMandatoryTelegramProtocol(" not in privacy_source.split(
        "bool IsOptionalTelemetryAllowed", 1
    )[1],
    "mandatory transport status must not authorize optional telemetry",
)

for relative in (
    "unigram/network_gateway.cpp",
    "unigram/network_gateway.h",
):
    require(cmake.count(relative) == 1, f"missing unique CMake source: {relative}")
    require(relative.replace("unigram/", "Telegram/SourceFiles/unigram/") in feature,
            f"gateway source is not feature-owned: {relative}")
require("F-PRIV-002" in feature, "network feature is missing F-PRIV-002")
require("network-policy" in optional_telemetry, "telemetry dependency is missing")
require(
    "TelegramBootstrap" in optional_telemetry
    and "TelegramMtproto" in optional_telemetry,
    "mandatory protocol protection is not declared",
)

upstream = json.loads((ROOT / ".fork/upstream.json").read_text(encoding="utf-8"))
baseline = upstream["integrated"]["commit"]
transport_diff = subprocess.run(
    [
        "/usr/bin/git",
        "diff",
        "--no-ext-diff",
        baseline,
        "--",
        "Telegram/SourceFiles/mtproto",
    ],
    cwd=ROOT,
    check=True,
    capture_output=True,
    text=True,
).stdout
allowed = {
    "Telegram/SourceFiles/mtproto/details/mtproto_domain_resolver.cpp",
    "Telegram/SourceFiles/mtproto/details/mtproto_domain_resolver.h",
    "Telegram/SourceFiles/mtproto/special_config_request.cpp",
    "Telegram/SourceFiles/mtproto/session.cpp",
    "Telegram/SourceFiles/mtproto/session.h",
    "Telegram/SourceFiles/mtproto/session_private.cpp",
}
changed = set(re.findall(r"(?m)^\+\+\+ b/(.+)$", transport_diff))
require(changed <= allowed, "unregistered change to mandatory Telegram transport")
hooks = (ROOT / ".fork/hooks.yml").read_text()
for path in changed:
    require("    path: " + path in hooks, "General transport hook must be registered")
    text = (ROOT / path).read_text()
    require("IsOptionalTelemetryAttemptAllowed" not in text
            and "Unigram::PrivacyPolicy" not in text,
            "mandatory protocol must not be gated by optional telemetry")

print("Unigram desktop network gateway: valid")
