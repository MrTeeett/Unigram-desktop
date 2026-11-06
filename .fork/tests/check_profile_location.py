#!/usr/bin/env python3
"""Run the actual startup directory route as Debug and Release on temporary profiles."""
from pathlib import Path
import os
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SOURCES = ROOT / "Telegram/SourceFiles"
group = next(line[3:] for line in Path("/proc/self/cgroup").read_text().splitlines()
             if line.startswith("0::"))
control = Path("/sys/fs/cgroup") / group.lstrip("/")
limit = (control / "memory.max").read_text().strip()
if not limit.isdigit() or not 0 < int(limit) <= 4 * 1024 ** 3 or (control / "memory.swap.max").read_text().strip() != "0":
    raise SystemExit("Run with verified MemoryMax <= 4 GiB, swap 0 and one job.")
logs = (SOURCES / "logs.cpp").read_text()
start = logs.index("void start() {")
opening = logs.index("{", start)
route = logs[opening + 1:logs.index("// WinRT build requires", opening)]
helper = SOURCES / "unigram/profile/working_directory.cpp"
code = r'''
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <cassert>
#include <cstdio>
#include <cstdlib>
@HELPER_INCLUDE@
QString Working, Executable, Explicit, Portable;
bool LogWritable = true;
QString cWorkingDir() { return Working; }
QString cExeDir() { return Executable; }
QString psAppDataPath() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + u"/TelegramDesktop/"_q;
}
void cForceWorkingDir(const QString &value) {
    Working = QDir(value).absolutePath() + '/';
    QDir().mkpath(Working);
}
struct LogsDataFields { bool openMain() const { return LogWritable; } };
LogsDataFields *LogsData = nullptr;
void Assert(bool value) { assert(value); }
namespace Core {
struct Launcher {
    static Launcher &Instance() { static auto value=Launcher(); return value; }
    bool customWorkingDir() const { return !Explicit.isEmpty(); }
    bool checkPortableVersionFolder() {
        if (!Portable.isEmpty()) cForceWorkingDir(Portable);
        return true;
    }
    bool validateCustomWorkingDir() {
        if (Explicit.isEmpty()) return false;
        cForceWorkingDir(Explicit);
        return true;
    }
};
}
void Start() {
@ROUTE@
}
void Check(bool value, const char *message) {
    if (!value) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
void Write(const QString &path, const QByteArray &value) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    auto file=QFile(path);
    Check(file.open(QIODevice::WriteOnly),"fixture write");
    Check(file.write(value)==value.size(),"fixture contents");
}
QByteArray Read(const QString &path) {
    auto file=QFile(path);
    Check(file.open(QIODevice::ReadOnly),"fixture read");
    return file.readAll();
}
void Reset() {
    delete LogsData;
    LogsData=nullptr;
    Working.clear(); Explicit.clear(); Portable.clear();
    LogWritable=true;
}
int main(int argc,char **argv) {
    auto temporary=QTemporaryDir();
    Check(temporary.isValid(),"temporary test root");
    qputenv("XDG_DATA_HOME",temporary.path().toUtf8());
    auto app=QCoreApplication(argc,argv);
    app.setApplicationName(u"UnigramDesktop"_q);
    const auto current=temporary.path()+u"/UnigramDesktop/"_q;
    const auto common=temporary.path()+u"/NXDesktop/"_q;
    Reset();
    Start();
    Check(Working==current,"fresh installation must select UnigramDesktop");
    Check(!QDir(common).exists(),"fresh installation must not create an NXDesktop profile");
    Reset();
    Check(QDir().rmdir(current),"fresh fixture directory cleanup");
    const auto old=temporary.path()+u"/old-build/Debug/"_q;
    const auto official=temporary.path()+u"/TelegramDesktop/tdata/settingss"_q;
    Write(official,"foreign newer Telegram profile");
    Write(old+u"tdata/nx-encryption-mode"_q,"enabled");
    Write(old+u"tdata/nx-device-fixture.key-id"_q,"existing Debug vault marker");
    Write(common+u"tdata/nx-device-fixture.key-id"_q,"existing shared vault marker");
    for (const auto &path : {old,temporary.path()+u"/new-build/Release/"_q}) {
        Reset(); Executable=path;
        Start();
        Check(Working==current,"Unigram must select a separate profile even when NXDesktop exists");
        Check(Read(common+u"tdata/nx-device-fixture.key-id"_q)=="existing shared vault marker",
            "switching build must leave the old profile key identity untouched");
    }
    Reset();
    Explicit=temporary.path()+u"/explicit profile/"_q;
    Start();
    Check(Working==Explicit,"explicit -workdir must retain precedence");
    Reset();
    Portable=temporary.path()+u"/portable profile/"_q;
    Explicit=temporary.path()+u"/explicit profile/"_q;
    Start();
    Check(Working==Explicit,"explicit -workdir must override a portable folder");
    Reset();
    Portable=temporary.path()+u"/TelegramForcePortable/"_q;
    Start();
    Check(Working==Portable,"explicit portable profile must retain precedence");
    Reset(); LogWritable=false;
    Start();
    Check(Working==current,"an unwritable Unigram profile must never fall back to Telegram or the executable folder");
    Check(Read(official)=="foreign newer Telegram profile","official Telegram profile changed");
    Check(Read(old+u"tdata/nx-device-fixture.key-id"_q)=="existing Debug vault marker",
        "old Debug profile was overwritten or removed");
    Write(current+u"tdata/unigram-device-fixture.key-id"_q,"existing Unigram vault marker");
    Reset();
    Start();
    Check(Working==current,"an existing Unigram profile must take precedence over a legacy profile");
    Check(Read(current+u"tdata/unigram-device-fixture.key-id"_q)=="existing Unigram vault marker",
        "existing Unigram vault identity changed");
    Check(Read(common+u"tdata/nx-device-fixture.key-id"_q)=="existing shared vault marker",
        "legacy profile must remain untouched when both directories exist");
    Reset();
    std::puts("PASS: fresh Unigram directory, no legacy adoption, vault identity, overrides and isolation");
}
'''
code = code.replace("@ROUTE@", route).replace("@HELPER_INCLUDE@", '#include "unigram/profile/working_directory.h"' if helper.exists() else "")
flags = shlex.split(subprocess.check_output(["pkg-config", "--cflags", "--libs", "Qt6Core"], text=True))
with tempfile.TemporaryDirectory(prefix="unigram-profile-location-") as directory:
    target = Path(directory)
    source = target / "profile.cpp"
    source.write_text(code)
    for mode, definition in (("Debug", "-D_DEBUG"), ("Release", "-DNDEBUG")):
        executable = target / mode
        subprocess.run([os.environ.get("CXX", "c++"), "-std=c++20", "-O0", "-g0", definition,
                        "-include", str(ROOT / ".fork/tests/native/prelude.h"),
                        "-I", str(SOURCES), str(source), *([str(helper)] if helper.exists() else []),
                        "-o", str(executable), *flags], check=True)
        print("Startup configuration: " + mode, flush=True)
        subprocess.run([str(executable)], check=True)
