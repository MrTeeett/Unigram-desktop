#!/usr/bin/env python3
"""Compile and run field-selection regressions under a verified cgroup limit."""
from pathlib import Path
import os
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
group = next(line[3:] for line in Path("/proc/self/cgroup").read_text().splitlines()
             if line.startswith("0::"))
control = Path("/sys/fs/cgroup") / group.lstrip("/")
limit = (control / "memory.max").read_text().strip()
swap = (control / "memory.swap.max").read_text().strip()
if limit == "max" or int(limit) > 4 * 1024 ** 3 or swap != "0":
    raise SystemExit("Run inside an OS cgroup with MemoryMax <= 4 GiB and MemorySwapMax=0.")
with tempfile.TemporaryDirectory(prefix="unigram-transfer-selection-") as directory:
    dest = Path(directory)
    executable = dest / "selection-tests"
    subprocess.run([os.environ.get("CXX", "c++"), "-std=c++17", "-O0", "-g0",
                    "-I", str(ROOT / "Telegram/SourceFiles"),
                    str(ROOT / ".fork/tests/native/settings_transfer_selection_tests.cpp"),
                    "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
