#!/usr/bin/env python3

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
HEADER = ROOT / "Telegram/SourceFiles/unigram/settings/unigram_settings.h"
SOURCE = ROOT / "Telegram/SourceFiles/unigram/settings/unigram_settings.cpp"
MAIN = ROOT / "Telegram/SourceFiles/settings/sections/settings_main.cpp"
CMAKE = ROOT / "Telegram/cmake/unigram.cmake"
HOOKS = ROOT / ".fork/hooks.yml"
FEATURE = ROOT / ".fork/features/unigram-settings.yml"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


header = HEADER.read_text(encoding="utf-8")
source = SOURCE.read_text(encoding="utf-8")
main = MAIN.read_text(encoding="utf-8")
cmake = CMAKE.read_text(encoding="utf-8")
hooks = HOOKS.read_text(encoding="utf-8")
feature = FEATURE.read_text(encoding="utf-8")

include = '#include "unigram/settings/unigram_settings.h"'
entry = "Unigram::Settings::AddMainSectionButton(builder);"
require(main.count(include) == 1, "main settings needs one Unigram include")
require(main.count(entry) == 1, "main settings needs one Unigram entry call")
require(
    main.index("void BuildSectionButtons") < main.index(entry),
    "Unigram entry must be registered by BuildSectionButtons",
)
require(
    main.index(entry) < main.index("void BuildInterfaceScale"),
    "Unigram entry escaped the main settings button builder",
)

for path in (
    "unigram/settings/unigram_settings.cpp",
    "unigram/settings/unigram_settings.h",
):
    require(cmake.count(path) == 1, f"missing unique CMake source: {path}")

require("void AddMainSectionButton" in header, "missing Unigram main-entry API")
require("::Settings::Type RootId()" in header, "missing Unigram section id API")
require("class Root final" in source, "missing Unigram settings section")
for forbidden in (
    ".toggled =",
    "writePref",
    "MTP",
    "premium()",
    "updater",
):
    require(forbidden not in source, f"Unigram settings UI must not use {forbidden}")

require("id: unigram-settings-main-entry" in hooks, "settings hook is unregistered")
require(
    "path: Telegram/SourceFiles/settings/sections/settings_main.cpp" in hooks,
    "settings hook path is missing",
)
require("max_hunks: 2" in hooks, "settings hook hunk budget is missing")
require("max_added_lines: 2" in hooks, "settings hook line budget is missing")
require("F-UI-001" in feature, "feature manifest is missing F-UI-001")

print("Unigram settings entry: valid")
