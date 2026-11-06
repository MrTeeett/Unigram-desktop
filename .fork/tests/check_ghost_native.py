#!/usr/bin/env python3
"""Exercise actual ghost request policy against the configured Telegram TL code.

Uses existing Debug schema/PCH/base objects; does not build the full client.
All new compilations run sequentially in a verified cgroup.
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
print("Verified memory.max=" + limit + ", swap=0, compiler workers=1", flush=True)
os.environ["OMP_NUM_THREADS"] = "1"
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
base = BUILD / "Telegram/lib_base/Debug/liblib_base.a"
objects = [BUILD / "Telegram/CMakeFiles/td_scheme.dir/Debug/gen/scheme.cpp.o",
           BUILD / "Telegram/lib_crl/CMakeFiles/lib_crl.dir/Debug/crl/crl_time.cpp.o",
           BUILD / "Telegram/lib_crl/CMakeFiles/lib_crl.dir/Debug/crl/linux/crl_linux_time.cpp.o"]
if not all(path.is_file() for path in (base, *objects)):
    raise SystemExit("Configured Debug schema/base/crl objects are required; no full build is started by this test")
libraries = shlex.split(subprocess.check_output(["pkg-config", "--libs", "Qt6Core", "Qt6Gui", "Qt6Network", "Qt6DBus", "gio-2.0"], text=True))
dbus = sorted((BUILD / "Telegram/lib_base").glob("Debug/liblib_base_*_dbus.a"))
with tempfile.TemporaryDirectory(prefix="unigram-ghost-desktop-") as temporary:
    destination = Path(temporary)
    sources = [ROOT / ".fork/tests/native/ghost_requests_tests.cpp",
               ROOT / "Telegram/SourceFiles/unigram/settings/ghost_requests.cpp",
               ROOT / "Telegram/SourceFiles/mtproto/details/mtproto_serialized_request.cpp"]
    compiled = []
    for i, source in enumerate(sources):
        obj = destination / (str(i) + ".o")
        subprocess.run([*arguments, "-O0", "-g0", "-ffunction-sections", "-fdata-sections", "-c", str(source), "-o", str(obj)], cwd=BUILD, check=True)
        compiled.append(obj)
    executable = destination / "ghost-requests"
    subprocess.run([arguments[0], "-pthread", "-Wl,--gc-sections", *map(str, (*compiled, *objects)),
                    "-Wl,--start-group", str(base), *map(str,dbus), "-Wl,--end-group",
                    *libraries, "-lcrypto", "-o", str(executable)], cwd=BUILD, check=True)
    subprocess.run([str(executable)], check=True)
