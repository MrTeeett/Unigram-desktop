#!/usr/bin/env python3

from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]
NX = ROOT / "Telegram/SourceFiles/nx"
HEADER = NX / "connection_ledger.h"
SOURCE = NX / "connection_ledger.cpp"
CONTRACT_ENTRY = NX / "contracts/nx_connection_ledger_entry.h"
GATEWAY_HEADER = NX / "network_gateway.h"
GATEWAY_SOURCE = NX / "network_gateway.cpp"
PRIVACY_HEADER = NX / "privacy_policy.h"
PRIVACY_SOURCE = NX / "privacy_policy.cpp"
SETTINGS = NX / "settings/nx_settings.cpp"
CMAKE = ROOT / "Telegram/cmake/nx.cmake"
FEATURE = ROOT / ".fork/features/connection-ledger.yml"
HOOKS = ROOT / ".fork/hooks.yml"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


def body(text: str, declaration: str) -> str:
    start = text.index(declaration)
    opening = text.index("{", start)
    depth = 0
    for position in range(opening, len(text)):
        if text[position] == "{":
            depth += 1
        elif text[position] == "}":
            depth -= 1
            if depth == 0:
                return text[opening + 1:position]
    raise SystemExit("unterminated declaration: " + declaration)


header = HEADER.read_text(encoding="utf-8")
source = SOURCE.read_text(encoding="utf-8")
contract_entry = CONTRACT_ENTRY.read_text(encoding="utf-8")
gateway_header = GATEWAY_HEADER.read_text(encoding="utf-8")
gateway_source = GATEWAY_SOURCE.read_text(encoding="utf-8")
privacy_header = PRIVACY_HEADER.read_text(encoding="utf-8")
privacy_source = PRIVACY_SOURCE.read_text(encoding="utf-8")
settings = SETTINGS.read_text(encoding="utf-8")
cmake = CMAKE.read_text(encoding="utf-8")
feature = FEATURE.read_text(encoding="utf-8")
hooks = HOOKS.read_text(encoding="utf-8")

require(
    '#include "nx/contracts/nx_connection_ledger_entry.h"' in header
    and "using Entry = Contracts::ConnectionLedgerEntry;" in header,
    "platform ledger must store the shared generated entry type",
)
entry = body(contract_entry, "struct ConnectionLedgerEntry")
allowed_fields = (
    "sequence",
    "timestampSeconds",
    "purpose",
    "endpointClass",
    "route",
    "decision",
    "reason",
)
for field in allowed_fields:
    require(re.search(rf"\b{field}\b", entry) is not None,
            f"ledger entry is missing allowlisted field: {field}")

for forbidden in (
    "payload",
    "messageText",
    "rawUrl",
    "query",
    "headers",
    "authorization",
    "cookie",
    "token",
    "credential",
    "password",
    "apiKey",
    "userId",
    "accountId",
    "peerId",
    "chatId",
    "messageId",
    "phoneNumber",
    "username",
    "deviceId",
    "ipAddress",
    "host",
    "providerAlias",
):
    require(re.search(rf"\b{forbidden}\b", entry, re.IGNORECASE) is None,
            f"ledger entry contains forbidden field: {forbidden}")

require("kConnectionLedgerCapacity = 128" in contract_entry,
        "shared ledger capacity must be exactly 128")
require("std::deque<Entry> entries;" in source,
        "ledger needs a bounded FIFO")
require("std::mutex mutex;" in source and "std::lock_guard" in source,
        "ledger access must be synchronized")
require("state.entries.size() > Contracts::kConnectionLedgerCapacity" in source,
        "ledger capacity guard is missing")
require("state.entries.pop_front();" in source,
        "ledger must evict the oldest entry")
require("state.entries.push_back(std::move(*normalized.entry));" in source,
        "ledger must append in sequence order")
require("std::chrono::seconds" in source and "milliseconds" not in source,
        "ledger timestamps must use second-level precision")

record = body(source, "void RecordAttempt(")
require("&result) noexcept" in source,
        "ledger failures must not escape into the policy boundary")
require("try {" in record and "catch (...)" in record,
        "ledger allocation or locking failure must preserve the policy result")
require("Contracts::NormalizeConnectionLedgerEntry(" in record,
        "platform ledger must use the shared redaction normalizer")
require("if (!normalized.accepted())" in record,
        "rejected shared values must never enter the platform ledger")
require("IsKnownConnectionLedgerDecision(result.decision)" in record
        and "IsKnownConnectionLedgerReason(result.reason)" in record,
        "malformed result enums must not be laundered through wire fallbacks")
require(
    record.index("state.entries.push_back(")
    < record.index("++state.nextSequence")
    < record.index("state.entries.pop_front()"),
    "failed append must preserve the previous entries and sequence",
)
require("Entry{" not in record,
        "platform ledger must not reconstruct the shared entry shape")
for marker in (
    "kConnectionLedgerUnknownPurpose",
    "kConnectionLedgerUnclassifiedEndpoint",
    "kConnectionLedgerInvalidRoute",
    "IsKnownConnectionLedgerRoute",
    "ValidateConnectionLedgerEntry",
):
    require(marker in contract_entry,
            f"shared generated ledger guard is missing: {marker}")

clear = body(source, "void Clear()")
require("state.entries.clear();" in clear and "state.nextSequence = 1;" in clear,
        "clear must erase entries and reset sequence metadata")

require("EvaluateAttempt(" in gateway_header,
        "gateway is missing the explicit attempt API")
pure = body(gateway_source, "Contracts::NetworkPolicyResult Evaluate(")
attempt = body(gateway_source, "Contracts::NetworkPolicyResult EvaluateAttempt(")
require("RecordAttempt" not in pure,
        "pure policy evaluation must not write the ledger")
require("ConnectionLedger::RecordAttempt(request, result);" in attempt,
        "attempt evaluation must record exactly one redacted decision")
require(attempt.count("ConnectionLedger::RecordAttempt(") == 1,
        "attempt evaluation must not duplicate ledger entries")

require("IsOptionalTelemetryAttemptAllowed(" in privacy_header,
        "privacy policy is missing the attempt boundary")
require("NetworkGateway::Evaluate(request)" in privacy_source,
        "status checks must retain pure policy evaluation")
require("NetworkGateway::EvaluateAttempt(request)" in privacy_source,
        "real attempts must use the recording evaluation")
require(
    privacy_source.count(
        "request.enabled = request.enabled && Contracts::kTelemetryDefaultAllowed;"
    ) == 2,
    "category deny must be part of both pure and recorded policy results",
)

attempt_paths = (
    "Telegram/SourceFiles/settings/sections/settings_premium.cpp",
    "Telegram/SourceFiles/api/api_read_metrics.cpp",
    "Telegram/SourceFiles/calls/calls_call.cpp",
)
expected_attempt_counts = (1, 1, 1)
for relative, expected in zip(attempt_paths, expected_attempt_counts):
    text = (ROOT / relative).read_text(encoding="utf-8")
    require(text.count("Nx::IsOptionalTelemetryAttemptAllowed(") == expected,
            f"actual telemetry attempts are not recorded in {relative}")
read_metrics = (ROOT / attempt_paths[1]).read_text(encoding="utf-8")
require(read_metrics.count("Nx::IsOptionalTelemetryAllowed(") == 1,
        "read metrics must use one pure pre-collection policy check")
require(
    read_metrics.index("_requests.contains(i->first)")
    < read_metrics.index("Nx::IsOptionalTelemetryAttemptAllowed(")
    < read_metrics.index("MTPmessages_ReportReadMetrics"),
    "read metrics must record only after finding an eligible outbound RPC",
)

require(settings.count("IsOptionalTelemetryAllowed(category)") == 1,
        "settings must use the pure status API")
require("IsOptionalTelemetryAttemptAllowed" not in settings,
        "opening settings must not create ledger entries")
normalized_settings = " ".join(settings.split())
for marker in (
    "ConnectionLedger::CurrentSummary()",
    "Local network decisions",
    "Redacted entries",
    "Last decision reason",
    "attempts only",
):
    require(marker in normalized_settings,
            f"settings ledger summary is missing: {marker}")

for relative in (
    "nx/contracts/nx_connection_ledger_entry.h",
    "nx/connection_ledger.cpp",
    "nx/connection_ledger.h",
):
    require(cmake.count(relative) == 1,
            f"missing unique CMake ledger source: {relative}")
    if not relative.startswith("nx/contracts/"):
        full = relative.replace("nx/", "Telegram/SourceFiles/nx/")
        require(full in feature, f"ledger source is not feature-owned: {full}")

for marker in (
    "F-PRIV-003",
    "hooks:\n",
    "external_endpoints: []",
    "bounded to 128 drop-oldest entries",
    "future allowed optional egress requires an explicit user setting",
):
    require(marker in feature, f"ledger manifest is missing: {marker}")

for integration in (
    "Telegram/SourceFiles/nx/network_gateway.cpp",
    "Telegram/SourceFiles/nx/privacy_policy.cpp",
    "Telegram/SourceFiles/nx/privacy_policy.h",
    "Telegram/SourceFiles/nx/settings/nx_settings.cpp",
):
    require(integration in feature,
            f"ledger integration path is missing: {integration}")

for hook_id in (
    "optional-telemetry-premium-app-log",
    "optional-telemetry-read-metrics",
    "optional-telemetry-call-debug-upload",
):
    start = hooks.index("  - id: " + hook_id)
    end = hooks.find("\n  - id: ", start + 1)
    block = hooks[start:] if end < 0 else hooks[start:end]
    require("      - connection-ledger" in block,
            f"ledger feature is missing from hook: {hook_id}")
    require("      - connection-ledger-static-regression" in block,
            f"ledger acceptance is missing from hook: {hook_id}")
    require(hook_id in feature,
            f"hook is missing from ledger feature manifest: {hook_id}")

print("NX desktop connection ledger: valid")
