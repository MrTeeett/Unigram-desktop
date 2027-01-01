#!/usr/bin/env python3
"""Static general-settings checks. Does not invoke a compiler or build tool."""
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Telegram/SourceFiles"


def require(value, message):
    if not value:
        raise SystemExit(message)


contracts = SOURCES / "unigram/contracts"
for header in contracts.glob("*.h"):
    for literal in re.findall(r'R"unigram\((.*?)\)unigram"', header.read_text(), re.DOTALL):
        require(len(literal.encode()) < 16380, f"MSVC string literal limit exceeded in {header.name}")

catalog_source = (contracts / "unigram_nagram_general.h").read_text()
catalog = json.loads(''.join(re.findall(r'R"unigram\((.*?)\)unigram"', catalog_source)))
rows = [row for group in catalog["groups"] for row in group["settings"]]
require(len([r for r in rows if not r.get("dependent")]) == 54, "Missing general settings")
require([r["default"] for r in rows if r["key"] == "HideNewsFeed"] == [False], "News visibility must be opt-in")
news = (SOURCES / "api/api_news_feed.cpp").read_text()
require('General::Bool(u"HideNewsFeed"_q)' in news and 'General::Changes()' in news, "News visibility must react to settings")
restore = (SOURCES / "window/window_saved_windows.cpp").read_text()
finish = restore.split("void SavedWindows::finishStep(", 1)[1].split("void SavedWindows::finishStepWhenUnlocked(", 1)[0]
require(finish.index("!Api::NewsAvailable(step->session)") < finish.index("abortStep(step, false)")
        < finish.index("finishStepWhenUnlocked(step)"), "Hidden news must not wait on passcode unlock")
settings = (SOURCES / "unigram/settings/general_settings.cpp").read_text()
section = (SOURCES / "unigram/settings/general_settings_section.cpp").read_text()
row_widget = (SOURCES / "unigram/settings/settings_row.cpp").read_text()
dialogs_widget = (SOURCES / "dialogs/dialogs_widget.cpp").read_text()
require('#include "unigram/settings/general_settings.h"' in dialogs_widget,
        "Dialogs widget must include the Unigram settings declarations it uses")
require("!Available(key)" in settings, "Unavailable options must reject writes")
require("General::Available(key)" in section and "setDisabled(true)" in section,
        "UI must disable unavailable options")
require('"nx-general-v1"' in settings and "auto values = Stored()" in settings,
        "Use native preferences and preserve unknown stored keys")
require("setTryIPv6" in settings and "setDownloadPath" in settings and "setCustomFontFamily" in settings,
        "Reuse native platform settings")
require(re.search(r"if \(account->sessionExists\(\)\)\s*\{\s*account->mtp\(\)\.restart\(\);", settings),
        "Restart connections only for accounts with a session")
require(re.search(r"if \(const auto session = account->maybeSession\(\)\)\s*\{\s*"
                  r"session->data\(\)\.refreshChatListUnreadOnTop\(\);", settings),
        "Use the nullable session pointer when refreshing unread ordering")
require(settings.count("value.toDouble() != value.toInt()") == 2,
        "Both reads and writes must validate integer choices")
require("PlatformDefault(row)" in settings
        and 'u"Android"_q' not in settings.split("ClientMetadata ReadClientMetadata()", 1)[1],
        "Desktop MTProto metadata must use desktop-specific private defaults")
require("object_ptr<SettingsRow>" in section
        and "_title.countHeight(_titleWidth)" in row_widget
        and "std::min(_label.maxWidth(), available)" in row_widget
        and "available * 2 / 5" not in row_widget
        and 'row[u"description"_q]' in section
        and "DownloadPathLabel" in section,
        "Unigram setting rows must wrap titles and render donor descriptions")
window = (SOURCES / "window/main_window.cpp").read_text()
window_constructor = window.split("MainWindow::MainWindow(", 1)[1].split("\n}\n", 1)[0]
window_init = window.split("void MainWindow::init() {", 1)[1].split("\n}\n", 1)[0]
require("sessionControllerValue(" not in window_constructor
        and "sessionControllerChanges(" not in window_constructor
        and "Unigram::General::Changes()" not in window_constructor,
        "Title subscriptions must not access the controller during window construction")
require(window.count("_controller->sessionControllerValue(") == 1
        and "_controller->sessionControllerValue(" in window_init
        and "Unigram::General::Changes()" in window_init,
        "Install title subscriptions once in MainWindow::init after controller construction")
require(window_init.index("refreshTitleWidget();")
        < window_init.index("_controller->sessionControllerValue("),
        "Prepare the title widget before subscribing to immediate session values")
require("if (session)" in window_init and "session->activeChatsFilter()" in window_init
        and "return rpl::single(rpl::empty);" in window_init
        and re.search(r"rpl::flatten_latest\(\)\s*\|\s*rpl::on_next\(\[=\]\s*\{\s*"
                      r"updateTitle\(\);\s*\}, lifetime\(\)\);", window_init),
        "Keep null-session handling, folder switching and the window subscription lifetime")
auto_download = (SOURCES / "data/data_auto_download.cpp").read_text()
require(auto_download.count("Unigram::General::BlockAutomaticDownload") == 2,
        "Missing automatic document download guards")
document_header = (SOURCES / "data/data_document.h").read_text()
require('#include "data/data_file_origin.h"' in document_header,
        "Data::FileOrigin default arguments require the complete type")
folder = (SOURCES / "ui/widgets/chat_filters_tabs_strip.cpp").read_text()
require('Unigram::General::Int(u"IgnoreUnreadCount"_q)' in folder, "Missing folder counter hook")
require('"IgnoreUnreadCount"' not in (SOURCES / "dialogs/ui/dialogs_layout.cpp").read_text(),
        "Folder setting must not suppress individual chat badges")
main_settings = (SOURCES / "settings/sections/settings_main.cpp").read_text()
unigram_settings = (SOURCES / "unigram/settings/unigram_settings.cpp").read_text()
require("ShowStickersRowToplevel" not in main_settings and 'u"unigram/stickers"' not in main_settings,
        "The fork sticker shortcut must not appear in standard Telegram settings")
require('General::Bool(u"ShowStickersRowToplevel"_q)' in unigram_settings
        and 'u"unigram/stickers"_q' in unigram_settings and "StickersBox::Section::Installed" in unigram_settings,
        "Keep the sticker shortcut inside the Unigram settings root")
print("Unigram Desktop general settings: static checks passed (not compiled)")
