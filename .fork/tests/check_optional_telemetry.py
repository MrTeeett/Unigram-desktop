#!/usr/bin/env python3

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
POLICY_HEADER = ROOT / "Telegram/SourceFiles/unigram/privacy_policy.h"
POLICY_SOURCE = ROOT / "Telegram/SourceFiles/unigram/privacy_policy.cpp"
CONTRACT_HEADER = (
    ROOT / "Telegram/SourceFiles/unigram/contracts/unigram_telemetry_category.h"
)
HOOKS = ROOT / ".fork/hooks.yml"
FEATURE = ROOT / ".fork/features/optional-telemetry.yml"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


header = POLICY_HEADER.read_text(encoding="utf-8")
source = POLICY_SOURCE.read_text(encoding="utf-8")
contract = CONTRACT_HEADER.read_text(encoding="utf-8")
hooks = HOOKS.read_text(encoding="utf-8")
feature = FEATURE.read_text(encoding="utf-8")

categories = (
    "kPremiumAppLog",
    "kReadMetrics",
    "kCallDebugUpload",
    "kCrashReportUpload",
)
for category in categories:
    require(category in contract, f"missing policy category: {category}")
require(
    "using OptionalTelemetry = Contracts::TelemetryCategory;" in header,
    "privacy policy must use the shared telemetry contract",
)
require(
    "kTelemetryDefaultAllowed = false" in contract,
    "shared telemetry contract must default to deny",
)
require("NetworkGateway::Evaluate(request)" in source,
        "optional telemetry must use the network gateway")
require(
    source.count(
        "request.enabled = request.enabled && Contracts::kTelemetryDefaultAllowed;"
    ) == 2,
    "optional telemetry category deny must be part of both policy decisions",
)

checks = (
    (
        "Telegram/SourceFiles/settings/sections/settings_premium.cpp",
        "kPremiumAppLog",
        "MTPhelp_SaveAppLog",
        1,
        0,
    ),
    (
        "Telegram/SourceFiles/api/api_read_metrics.cpp",
        "kReadMetrics",
        "MTPmessages_ReportReadMetrics",
        1,
        1,
    ),
    (
        "Telegram/SourceFiles/calls/calls_call.cpp",
        "kCallDebugUpload",
        "MTPphone_SaveCallDebug",
        1,
        0,
    ),
)
for relative, category, rpc, attempt_checks, pure_checks in checks:
    text = (ROOT / relative).read_text(encoding="utf-8")
    marker = f"Unigram::OptionalTelemetry::{category}"
    require(text.count(rpc) == 1, f"unexpected {rpc} call count in {relative}")
    require(
        text.count(marker) == attempt_checks + pure_checks,
        f"unexpected {category} guard count in {relative}",
    )
    require(
        text.count("Unigram::IsOptionalTelemetryAttemptAllowed(") == attempt_checks,
        f"unexpected attempt check count in {relative}",
    )
    require(
        text.count("Unigram::IsOptionalTelemetryAllowed(") == pure_checks,
        f"unexpected pure policy check count in {relative}",
    )
    require(
        text.count('#include "unigram/privacy_policy.h"') == 1,
        f"missing unique privacy policy include in {relative}",
    )
    require(text.index(marker) < text.index(rpc), f"{rpc} is not guarded in {relative}")
    require(relative in hooks, f"unregistered upstream touch: {relative}")

call_source = (ROOT / checks[2][0]).read_text(encoding="utf-8")
require(
    call_source.index("getDebugInfo()") < call_source.index("kCallDebugUpload"),
    "call debug capture must remain before the upload policy check",
)
read_source = (ROOT / checks[1][0]).read_text(encoding="utf-8")
first_read_guard = read_source.index("Unigram::OptionalTelemetry::kReadMetrics")
second_read_guard = read_source.index(
    "Unigram::OptionalTelemetry::kReadMetrics",
    first_read_guard + 1,
)
require(
    first_read_guard < read_source.index("_pending[peer].push_back"),
    "read metrics must be denied before buffering",
)
require(
    second_read_guard < read_source.index("MTPmessages_ReportReadMetrics"),
    "read metrics upload needs a defense-in-depth policy check",
)
require("F-PRIV-001" in feature, "feature manifest is missing F-PRIV-001")
require("network-policy" in feature, "feature manifest is missing gateway dependency")

print("optional telemetry hooks: valid")
