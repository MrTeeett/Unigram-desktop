#!/usr/bin/env python3
"""Exercise the production loader constructor without a live Telegram session."""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
group = next((line[3:] for line in Path('/proc/self/cgroup').read_text().splitlines()
              if line.startswith('0::')), None)
limit = (Path('/sys/fs/cgroup') / group.lstrip('/') / 'memory.max').read_text().strip() if group else ''
if not limit.isdigit() or not 0 < int(limit) <= 4 * 1024 ** 3:
    raise SystemExit('Refusing compilation: verified <=4 GiB cgroup required')
build = ROOT / 'out'
source = ROOT / 'Telegram/SourceFiles/storage/file_download.cpp'
target = 'Telegram/CMakeFiles/Telegram.dir/Debug/SourceFiles/storage/file_download.cpp.o'
commands = subprocess.check_output(['ninja', '-C', str(build), '-f', 'build-Debug.ninja',
                                    '-t', 'commands', target], text=True).splitlines()
command = next(shlex.split(line) for line in commands
               if f' -c {source}' in line)
compiler = command[0]
flags = []
position = 1
while position < len(command):
    value = command[position]
    if value in ('-o', '-c', '-MF', '-MT', '-MQ'):
        position += 2
        continue
    if value not in ('-MD', '-MMD'):
        flags.append(value)
    position += 1
flags += ['-ffunction-sections', '-fdata-sections']
libraries = shlex.split(subprocess.check_output(
    ['pkg-config', '--libs', 'Qt6Core', 'Qt6Gui', 'Qt6Network', 'Qt6DBus', 'gio-2.0'], text=True))
base = build / 'Telegram/lib_base/Debug'
with tempfile.TemporaryDirectory(prefix='unigram-memory-loader-') as directory:
    output = Path(directory)
    objects = []
    for index, path in enumerate([source, ROOT / '.fork/tests/native/memory_loader_tests.cpp']):
        obj = output / f'{index}.o'
        subprocess.run([compiler, *flags, '-c', str(path), '-o', str(obj)], cwd=build, check=True)
        objects.append(obj)
    executable = output / 'memory-loader-test'
    subprocess.run([compiler, *map(str, objects), '-Wl,--gc-sections', '-o', str(executable),
                    *map(str, sorted(base.glob('liblib_base*.a'))), *libraries,
                    '-lcrypto', '-lfmt', '-lxxhash'], check=True)
    subprocess.run([str(executable)], check=True)
