#!/usr/bin/env python3
"""Run the native folder-tag gates, RPL subscriptions and request routing."""
from pathlib import Path
import os
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Telegram/SourceFiles"


def body(source, signature):
    start = source.index("{", source.index(signature))
    depth = 1
    end = start + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start + 1:end - 1]


def expression(source, prefix):
    start = source.index(prefix) + len(prefix)
    depth = 0
    for end in range(start, len(source)):
        char = source[end]
        if char in "({[":
            depth += 1
        elif char in ")}]":
            depth -= 1
        elif char == ";" and depth == 0:
            return source[start:end]
    raise SystemExit("Unterminated tag-control expression")


group = next(line[3:] for line in Path("/proc/self/cgroup").read_text().splitlines()
             if line.startswith("0::"))
control = Path("/sys/fs/cgroup") / group.lstrip("/")
limit = (control / "memory.max").read_text().strip()
if limit == "max" or not 0 < int(limit) <= 4 * 1024 ** 3 or (control / "memory.swap.max").read_text().strip() != "0":
    raise SystemExit("Run with a verified process-tree MemoryMax <= 4 GiB and MemorySwapMax=0.")

settings = (SOURCES / "settings/sections/settings_folders.cpp").read_text()
section = body(settings, "void BuildTagsSection(")
value = expression(section, "auto premium = ")
gate = expression(section, "const auto premium = ")
helpers = ""
for name in ("bool TagsEditable(", "rpl::producer<bool> TagsEditableValue("):
    if name in settings:
        start = settings.index(name)
        opening = settings.index("{", start)
        helpers += settings[start:opening + 1] + body(settings, name) + "}\n"
filters = (SOURCES / "data/data_chat_filters.cpp").read_text()
request = body(filters, "void ChatFilters::requestToggleTags(")
local_route = request[:request.index("\tif (_toggleTagsRequestId)")]

fixture = r'''
#include <cstdlib>
#include <cstdio>
#include <utility>
#include <gsl/pointers>
#include <rpl/rpl.h>
using gsl::not_null;
template <typename T> using Fn = std::function<T>;
namespace base::assertion {
void log(const char *message, const char *, int) { std::fprintf(stderr, "%s\n", message); }
}
namespace Unigram::Premium {
struct Account {
    int userId = 1;
    bool matches(const Account &other) const { return userId == other.userId; }
};
struct Config { bool enabled = false; };
inline rpl::event_stream<Account> changed;
rpl::producer<Account> Changes() { return changed.events(); }
}
namespace Main {
struct Session {
    rpl::variable<bool> official = false;
    bool unigramPremium = false;
    bool localFolders = false;
    bool tags = false;
    bool enableSucceeds = true;
    bool saveSucceeds = true;
    int enables = 0;
    int saves = 0;
    int remote = 0;
    int account = 1;
    bool premium() const { return official.current(); }
};
}
namespace Unigram::Premium {
Config Get(Main::Session *s) { return { s->unigramPremium }; }
}
namespace Unigram::SettingsTransfer {
Premium::Account Account(Main::Session *s) { return { s->account }; }
}
namespace Unigram::LocalFolders {
bool Enabled(Main::Session *s) { return s->localFolders; }
bool SetEnabled(Main::Session *s, bool value) {
    ++s->enables;
    if (!s->enableSucceeds) return false;
    s->localFolders = value;
    return true;
}
bool SetTags(Main::Session *s, bool value) {
    ++s->saves;
    if (!s->saveSucceeds) return false;
    s->tags = value;
    return true;
}
}
namespace Data {
rpl::producer<bool> AmPremiumValue(Main::Session *s) { return s->official.value(); }
}
struct Owner {
    Main::Session *value;
    Main::Session &session() const { return *value; }
};
@HELPERS@
rpl::producer<bool> Capability(Main::Session *session) { return @VALUE@; }
bool ClickAllowed(Main::Session *session) { return @GATE@; }
void Toggle(Main::Session *input, bool value, Fn<void()> fail) {
    auto owner = Owner{ input };
    auto _owner = &owner;
@ROUTE@
    ++input->remote;
}
void Require(bool condition, const char *message) {
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
int main() {
    for (auto flags = 0; flags != 8; ++flags) {
        auto s = Main::Session();
        s.official = (flags & 1) != 0;
        s.unigramPremium = (flags & 2) != 0;
        s.localFolders = (flags & 4) != 0;
        auto available = false;
        auto lifetime = rpl::lifetime();
        Capability(&s) | rpl::on_next([&](bool value) { available = value; }, lifetime);
        Require(available == (flags != 0), "native switch lock ignores Unigram Premium or local folders");
        Require(ClickAllowed(&s) == available, "native click guard disagrees with the switch lock");
    }
    {
        auto s = Main::Session();
        auto available = false;
        auto lifetime = rpl::lifetime();
        Capability(&s) | rpl::on_next([&](bool value) { available = value; }, lifetime);
        s.unigramPremium = true;
        Unigram::Premium::changed.fire({ 2 });
        Require(!available, "another account changed the open native switch");
        Unigram::Premium::changed.fire({ 1 });
        Require(available, "open native switch did not unlock after enabling Unigram Premium");
        s.unigramPremium = false;
        Unigram::Premium::changed.fire({ 1 });
        Require(!available, "open native switch did not lock after disabling Unigram Premium");
        s.localFolders = true;
        Unigram::Premium::changed.fire({ 1 });
        Require(available, "independent local-folders mode did not unlock the native switch");
        s.localFolders = false;
        Unigram::Premium::changed.fire({ 1 });
        Require(!available, "open native switch retained disabled local-folders access");
        s.official = true;
        Require(available, "open native switch ignored an official Premium upgrade");
        s.official = false;
        Require(!available, "open native switch ignored an official Premium downgrade");
    }
    for (const auto official : { false, true }) {
        auto s = Main::Session();
        s.official = official;
        s.unigramPremium = true;
        auto failures = 0;
        Toggle(&s, true, [&] { ++failures; });
        Require(!failures && !s.remote && s.localFolders && s.tags,
            "native enable did not activate and save local tags without Telegram RPC");
        Require(s.enables == 1 && s.saves == 1, "native enable did not initialize local mode once");
        Toggle(&s, false, [&] { ++failures; });
        Require(!failures && !s.remote && !s.tags && s.localFolders && s.enables == 1,
            "native disable left local routing or reinitialized folders");
    }
    {
        auto s = Main::Session();
        s.unigramPremium = true;
        s.enableSucceeds = false;
        auto failures = 0;
        Toggle(&s, true, [&] { ++failures; });
        Require(failures == 1 && !s.remote && !s.saves && !s.localFolders,
            "failed activation sent a Telegram RPC or saved tags");
    }
    {
        auto s = Main::Session();
        s.localFolders = true;
        s.saveSucceeds = false;
        auto failures = 0;
        Toggle(&s, true, [&] { ++failures; });
        Require(failures == 1 && !s.remote, "failed local tag save reached Telegram RPC");
    }
    {
        auto s = Main::Session();
        s.official = true;
        Toggle(&s, true, [] { Require(false, "ordinary Telegram route failed"); });
        Require(s.remote == 1 && !s.enables && !s.saves,
            "ordinary Telegram mode unexpectedly activated local folders");
    }
    std::puts("PASS: native tag switch gates, account-scoped live updates and local request routing");
}
'''
for marker, replacement in (("@HELPERS@", helpers), ("@VALUE@", value),
                            ("@GATE@", gate), ("@ROUTE@", local_route)):
    fixture = fixture.replace(marker, replacement)
with tempfile.TemporaryDirectory(prefix="unigram-folder-tags-") as directory:
    target = Path(directory)
    source = target / "tags.cpp"
    executable = target / "tags"
    source.write_text(fixture)
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O0", "-g0",
                    "-DCOMPILER_GCC", "-DRPL_PRODUCER_TYPE_ERASED_ALWAYS",
                    "-I", str(ROOT / "Telegram/lib_rpl"),
                    "-I", str(ROOT / "Telegram/lib_base"),
                    "-I", str(ROOT / "Telegram/ThirdParty/GSL/include"),
                    str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
