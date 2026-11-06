#!/usr/bin/env python3
"""Read archived replies with the production reader and configured Telegram TL.

Like check_ghost_native.py, reuses an existing Linux Debug build in a capped job.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
BUILD = Path(os.environ.get("UNIGRAM_DESKTOP_BUILD", ROOT / "out"))
group = next(line[3:] for line in Path("/proc/self/cgroup").read_text().splitlines() if line.startswith("0::"))
scope = Path("/sys/fs/cgroup") / group.lstrip("/")
limit = (scope / "memory.max").read_text().strip()
if not limit.isdigit() or not 0 < int(limit) <= 4294967296 or (scope / "memory.swap.max").read_text().strip() != "0":
    raise SystemExit("Refusing compilation: memory.max <= 4 GiB and swap 0 required")
source = (ROOT / "Telegram/SourceFiles/unigram/history/message_history.cpp").read_text()
start = source.index("std::optional<MTPMessage> ReadPayload(const QByteArray &payload) {")
function = source[start:source.index("\n}\n", start) + 3]
ninja = (BUILD / "CMakeFiles/impl-Debug.ninja").read_text().splitlines()
entry = next(line for line in ninja if line.startswith("build ") and "/SourceFiles/unigram/settings/settings_row.cpp.o:" in line)
target = entry[6:].split(":", 1)[0]
commands = subprocess.check_output(["ninja", "-C", str(BUILD), "-f", "build-Debug.ninja", "-t", "commands", target], text=True)
arguments = shlex.split(commands.splitlines()[-1])
arguments = arguments[:arguments.index("-o")]
for flag in ("-MT", "-MF"):
    if flag in arguments:
        index = arguments.index(flag)
        del arguments[index:index + 2]
arguments = [arg for arg in arguments if arg != "-MD" and not arg.startswith("-DLANG_KEYS_SUBSET=")]
objects = [BUILD / "Telegram/CMakeFiles/td_scheme.dir/Debug/gen/scheme.cpp.o",
           BUILD / "Telegram/lib_crl/CMakeFiles/lib_crl.dir/Debug/crl/crl_time.cpp.o",
           BUILD / "Telegram/lib_crl/CMakeFiles/lib_crl.dir/Debug/crl/linux/crl_linux_time.cpp.o"]
base = BUILD / "Telegram/lib_base/Debug/liblib_base.a"
if not all(path.is_file() for path in (base, *objects)):
    raise SystemExit("Configured Debug schema/base/crl objects are required")
libraries = shlex.split(subprocess.check_output(["pkg-config", "--libs", "Qt6Core", "Qt6Gui", "Qt6Network", "Qt6DBus", "gio-2.0"], text=True))
with tempfile.TemporaryDirectory(prefix="unigram-history-payload-") as temporary:
    destination = Path(temporary)
    (destination / "history_payload_function.h").write_text(function)
    obj = destination / "payload.o"
    subprocess.run([*arguments, "-I" + str(destination), "-O0", "-g0", "-ffunction-sections", "-fdata-sections", "-c",
                    str(ROOT / ".fork/tests/native/history_payload_tests.cpp"), "-o", str(obj)], cwd=BUILD, check=True)
    executable = destination / "history-payload"
    dbus = sorted((BUILD / "Telegram/lib_base").glob("Debug/liblib_base_*_dbus.a"))
    subprocess.run([arguments[0], "-pthread", "-Wl,--gc-sections", str(obj), *map(str, objects),
                    "-Wl,--start-group", str(base), *map(str, dbus), "-Wl,--end-group", *libraries,
                    "-lcrypto", "-o", str(executable)], cwd=BUILD, check=True)
    subprocess.run([str(executable)], check=True)
