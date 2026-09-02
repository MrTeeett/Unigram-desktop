#!/usr/bin/env python3

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / "Telegram/SourceFiles/nx/settings/nx_settings.h"
SOURCE = ROOT / "Telegram/SourceFiles/nx/settings/nx_settings.cpp"
MAIN = ROOT / "Telegram/SourceFiles/settings/sections/settings_main.cpp"
CMAKE = ROOT / "Telegram/cmake/nx.cmake"
HOOKS = ROOT / ".fork/hooks.yml"
FEATURE = ROOT / ".fork/features/nx-settings.yml"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


header = HEADER.read_text(encoding="utf-8")
source = SOURCE.read_text(encoding="utf-8")
main = MAIN.read_text(encoding="utf-8")
cmake = CMAKE.read_text(encoding="utf-8")
hooks = HOOKS.read_text(encoding="utf-8")
feature = FEATURE.read_text(encoding="utf-8")

include = '#include "nx/settings/nx_settings.h"'
entry = "Nx::Settings::AddMainSectionButton(builder);"
require(main.count(include) == 1, "main settings needs one NX include")
require(main.count(entry) == 1, "main settings needs one NX entry call")
require(
    main.index("void BuildSectionButtons") < main.index(entry),
    "NX entry must be registered by BuildSectionButtons",
)
require(
    main.index(entry) < main.index("void BuildInterfaceScale"),
    "NX entry escaped the main settings button builder",
)

for path in (
    "nx/settings/nx_settings.cpp",
    "nx/settings/nx_settings.h",
):
    require(cmake.count(path) == 1, f"missing unique CMake source: {path}")

require("void AddMainSectionButton" in header, "missing NX main-entry API")
require("::Settings::Type RootId()" in header, "missing NX section id API")
require("class Root final" in source, "missing NX settings section")
require("DefaultPolicyStatus()" in source, "missing default policy status")
require(
    "Contracts::kTelemetryDefaultAllowed" in source,
    "default policy status must come from the shared contract",
)
require(
    source.count("IsOptionalTelemetryAllowed(category)") == 1,
    "category statuses must come from the enforced privacy policy",
)
require(
    "ConnectionLedger::CurrentSummary()" in source
    and "Local network decisions" in source
    and "Last decision reason" in source,
    "settings must expose the redacted local ledger summary",
)
require(
    "IsOptionalTelemetryAttemptAllowed" not in source,
    "opening settings must not be recorded as a network attempt",
)

categories = (
    "kPremiumAppLog",
    "kReadMetrics",
    "kCallDebugUpload",
)
for category in categories:
    require(source.count(category) == 1, f"unexpected {category} row count")

for text in (
    "Premium promotion app log",
    "Message read metrics",
    "Call debug upload",
    "indicators, not switches",
):
    require(text in source, f"missing honest UI copy: {text}")

for forbidden in (
    ".toggled =",
    "writePref",
    "MTP",
    "premium()",
    "updater",
):
    require(forbidden not in source, f"NX status UI must not use {forbidden}")

require("id: nx-settings-main-entry" in hooks, "settings hook is unregistered")
require(
    "path: Telegram/SourceFiles/settings/sections/settings_main.cpp" in hooks,
    "settings hook path is missing",
)
require("max_hunks: 2" in hooks, "settings hook hunk budget is missing")
require("max_added_lines: 2" in hooks, "settings hook line budget is missing")
require("F-UI-001" in feature, "feature manifest is missing F-UI-001")
require("optional-telemetry" in feature, "feature dependency is missing")
require("connection-ledger" in feature, "ledger dependency is missing")

print("NX settings entry: valid")
