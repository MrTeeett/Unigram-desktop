#!/usr/bin/env python3
"""Exercise the production inline-history menu and its local archive mutation."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "Telegram/SourceFiles"
group = next(line[3:] for line in Path("/proc/self/cgroup").read_text().splitlines()
             if line.startswith("0::"))
control = Path("/sys/fs/cgroup") / group.lstrip("/")
limit = (control / "memory.max").read_text().strip()
if not limit.isdigit() or not 0 < int(limit) <= 4 * 1024 ** 3 or (control / "memory.swap.max").read_text().strip() != "0":
    raise SystemExit("Run with verified MemoryMax <= 4 GiB, swap 0 and one job.")


def function(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


history = (SOURCE / "unigram/history/message_history.cpp").read_text()
menu = (SOURCE / "history/view/history_view_context_menu.cpp").read_text()
main_menu = (SOURCE / "history/history_inner_widget.cpp").read_text()
helper = function(history, "void AddContextMenuActions(") if "void AddContextMenuActions(" in history else ""
route = function(menu, "void AddChatActions(")
route = route[:route.index("\tconst auto id = item->fullId();")] + "}\n"
main_route = function(main_menu, "const auto addItemActions = [&](")
main_route = main_route[:main_route.index("\t\tif (!item")] + "\t};\n"
code = r'''
#include "unigram/history/history_archive.h"
#include <functional>
#include <map>
#include <optional>
#include <cstdio>
#include <cstdlib>
template <typename T> using not_null = T;
template <typename T> using Fn = std::function<T>;
namespace Main { struct Session { }; }
struct PeerId { quint64 value = 0; auto operator<=>(const PeerId &) const = default; };
struct MsgId { int bare = 0; auto operator<=>(const MsgId &) const = default; };
struct FullMsgId { PeerId peer; MsgId msg; auto operator<=>(const FullMsgId &) const = default; };
struct History {
    Main::Session *owner = nullptr;
    Main::Session &session() const { return *owner; }
};
struct HistoryItem {
    History *owner = nullptr;
    FullMsgId id;
    History *history() const { return owner; }
    FullMsgId fullId() const { return id; }
    bool isRegular() const { return false; }
};
namespace rpl { template <typename T> T single(T value) { return value; } }
namespace crl { template <typename T, typename F> F guard(T *, F callback) { return callback; } }
namespace st { inline int menuIconDelete, attentionBoxButton; }
namespace tr { QString lng_box_delete() { return u"Delete"_q; } }
namespace Ui {
struct ConfirmBox {
    QString text;
    Fn<void(Fn<void()>)> confirmed;
    QString confirmText;
    int *confirmStyle = nullptr;
};
ConfirmBox MakeConfirmBox(ConfirmBox args) { return args; }
struct PopupMenu {
    std::vector<Fn<void()>> callbacks;
    template <typename F> void addAction(QString, F callback, int *) { callbacks.push_back(callback); }
};
}
namespace Window {
struct SessionController {
    Main::Session owner;
    std::optional<Ui::ConfirmBox> confirmation;
    Main::Session &session() { return owner; }
    void show(Ui::ConfirmBox box) { confirmation = std::move(box); }
};
}
namespace Unigram::History {
enum class Kind { Observed, Deleted, Revision, Bookmark };
struct Engine {
    std::map<FullMsgId, FullMsgId> originals;
    std::map<FullMsgId, QByteArray> live;
    std::vector<Record> records;
    bool fail = false;
    int writes = 0;
    void mutate(Fn<void(std::vector<Record>&)> change, Fn<void(bool)> done) {
        auto next = records;
        change(next);
        if (!fail) {
            const auto bytes = Serialize(next, 7);
            if (!Deserialize(bytes, 7, records)) std::abort();
            ++writes;
        }
        done(!fail);
    }
};
std::map<Main::Session*, Engine*> Engines;
Engine *Get(Main::Session *session) { return Engines.at(session); }
int errors = 0;
void Error(Window::SessionController *) { ++errors; }
QString Text(const QString &ru, const QString &) { return ru; }
@IS_DELETED@
@HELPER@
}
enum class PointState { Outside, Inside, GroupPart };
struct ContextMenuRequest {
    HistoryItem *item = nullptr;
    std::vector<int> selectedItems;
    bool overSelection = false;
    PointState pointState = PointState::Inside;
};
struct ListWidget {
    Window::SessionController *owner = nullptr;
    Window::SessionController *controller() const { return owner; }
};
@ROUTE@
struct MenuPointer {
    Ui::PopupMenu *menu = nullptr;
    Ui::PopupMenu *get() const { return menu; }
};
void AddMainChatActions(
        Ui::PopupMenu *menu,
        Window::SessionController *controller,
        HistoryItem *item,
        HistoryItem *albumPartItem,
        int isUponSelected) {
    const auto _menu = MenuPointer{ menu };
    @MAIN_ROUTE@
    addItemActions(item, albumPartItem);
}
void Check(bool value, const char *message) {
    if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
int main() {
    using namespace Unigram::History;
    auto controller = Window::SessionController();
    auto engine = Engine();
    Engines[&controller.session()] = &engine;
    auto history = ::History{ &controller.session() };
    const auto original = FullMsgId{ {100}, {7} };
    auto item = HistoryItem{ &history, {{100}, {-11}} };
    engine.originals[item.fullId()] = original;
    engine.live[original] = "snapshot";
    const auto saved = Record{ .kind=1, .peer=100, .message=7, .savedAt=1800000000, .text=u"saved"_q };
    engine.records = { saved };
    auto other = saved;
    other.peer = 200;
    engine.records.push_back(other);
    other = saved;
    other.message = 8;
    engine.records.push_back(other);
    other = saved;
    other.kind = 2;
    engine.records.push_back(other);
    other.kind = 3;
    engine.records.push_back(other);
    auto list = ListWidget{ &controller };
    auto request = ContextMenuRequest{ .item=&item };
    auto popup = Ui::PopupMenu();
    AddMainChatActions(&popup, &controller, &item, nullptr, 0);
    Check(popup.callbacks.size()==1, "main chat deleted message has no local-copy removal action");
    popup.callbacks.front()();
    Check(controller.confirmation.has_value() && engine.writes==0, "click must ask before removing storage");
    const auto localId = item.id;
    item.id = {{200},{-12}};
    auto closed = false;
    controller.confirmation->confirmed([&] { closed=true; });
    item.id = localId;
    Check(closed && engine.writes==1 && engine.records.size()==4, "confirmed removal must persist one snapshot deletion");
    Check(std::none_of(engine.records.begin(),engine.records.end(),[](const Record &r) {
        return r.kind==1 && r.peer==100 && r.message==7;
    }), "removal must use the original server ID, not the negative local display ID");
    Check(!engine.live.contains(original), "successful removal retains the RAM snapshot");
    Check(engine.records[0].peer==200 && engine.records[1].message==8
        && engine.records[2].kind==2 && engine.records[3].kind==3,
        "another peer, message, revision or bookmark was removed");
    engine.records.insert(engine.records.begin(),saved);
    engine.live[original]="snapshot";
    engine.fail=true;
    controller.confirmation->confirmed([] {});
    Check(engine.records.size()==5 && engine.live.contains(original) && errors==1,
        "failed write must keep the saved snapshot and report its error");
    auto textSelection = request;
    textSelection.overSelection = true;
    auto selectedMenu = Ui::PopupMenu();
    AddChatActions(&selectedMenu, textSelection, &list);
    Check(selectedMenu.callbacks.size()==1, "text selection hides local-copy removal");
    for (auto variant=0; variant!=4; ++variant) {
        auto hidden = request;
        auto regular = HistoryItem{ &history, {{100},{7}} };
        if (variant==0) hidden.item=&regular;
        if (variant==1) hidden.item=nullptr;
        if (variant==2) hidden.selectedItems={1};
        if (variant==3) hidden.pointState=PointState::Outside;
        auto menu = Ui::PopupMenu();
        AddChatActions(&menu,hidden,&list);
        Check(menu.callbacks.empty(), "local removal leaked into another context");
    }
    auto otherController = Window::SessionController();
    auto otherList = ListWidget{ &otherController };
    auto otherMenu = Ui::PopupMenu();
    AddChatActions(&otherMenu,request,&otherList);
    Check(otherMenu.callbacks.empty(), "another account can remove this account's snapshot");
    for (const auto selection : {-2, -1, 0, 1, 2}) {
        auto mainMenu = Ui::PopupMenu();
        AddMainChatActions(&mainMenu, &controller, &item, nullptr, selection);
        Check(mainMenu.callbacks.size() == ((selection == -2 || selection == 2) ? 0 : 1),
            "main chat text/whole-message selection has the wrong archive actions");
    }
    auto regular = HistoryItem{ &history, {{100}, {7}} };
    for (auto variant=0; variant!=3; ++variant) {
        auto mainMenu = Ui::PopupMenu();
        AddMainChatActions(&mainMenu, variant==2 ? &otherController : &controller,
            variant==0 ? &regular : variant==1 ? nullptr : &item, nullptr, 0);
        Check(mainMenu.callbacks.empty(), "main chat removal leaked into another message or account");
    }
    auto albumMenu = Ui::PopupMenu();
    AddMainChatActions(&albumMenu, &controller, &regular, &item, 0);
    Check(albumMenu.callbacks.size()==1, "main chat ignored the clicked archived album part");
    auto regularPartMenu = Ui::PopupMenu();
    AddMainChatActions(&regularPartMenu, &controller, &item, &regular, 0);
    Check(regularPartMenu.callbacks.empty(), "main chat offered removal for an unarchived album part");
    std::puts("PASS: main/list menus, text/whole selection, album part, confirmation, original ID, archive roundtrip, isolation and failed-write retention");
}
'''
for marker, replacement in (("@IS_DELETED@", function(history, "bool IsDeleted(")),
                            ("@HELPER@", helper), ("@ROUTE@", route),
                            ("@MAIN_ROUTE@", main_route)):
    code = code.replace(marker, replacement)
flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", "Qt6Core"], text=True))
with tempfile.TemporaryDirectory(prefix="unigram-history-menu-") as directory:
    target = Path(directory)
    source = target / "menu.cpp"
    executable = target / "menu"
    source.write_text(code)
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-O0", "-g0",
                    "-include", str(ROOT / ".fork/tests/native/prelude.h"),
                    "-I", str(SOURCE), str(source), "-o", str(executable), *flags], check=True)
    subprocess.run([str(executable)], check=True)
