"""Fetch the pinned official libXray artifact and verify it before extraction."""

import argparse
import hashlib
import io
import os
from pathlib import Path
import sys
import tempfile
import urllib.request
import zipfile

VERSION = "v26.10.10"
ARTIFACTS = {
    "android": ("libxray-android.zip", "aad01c82eb82e98702838f7b4ac3f33dba1ae5ff4102538e5ca7f05bbab57437", ".aar"),
    "windows-x64": ("libxray-windows-x64.zip", "b0f7907fe79eeb9d9ec61e88de2e2ca1a637a0a5499375d39e72c4864e27a904", ".dll"),
    "windows-arm64": ("libxray-windows-arm64.zip", "0fa2cc6c79624477ae23132207bb5378df7d0500f33d59b2149433607814bbde", ".dll"),
    "linux-x64": ("libxray-linux-x64.zip", "aeeffb921d5e2e9309d44d3f3b9cff90104c09ffe2531a6d66b2fedeac212f8d", ".so"),
    "linux-arm64": ("libxray-linux-arm64.zip", "fd34c46e937751df9b13ce9ddaaa833004b5ab36c0ae33e6ae1d093067e1ac82", ".so"),
}
MAX_ARCHIVE = 128 * 1024 * 1024
MAX_LIBRARY = 256 * 1024 * 1024


def library(archive, suffix):
    with zipfile.ZipFile(io.BytesIO(archive)) as package:
        matches = [entry for entry in package.infolist()
                   if Path(entry.filename).name.lower().startswith("libxray")
                   and entry.filename.lower().endswith(suffix)]
        if len(matches) != 1 or matches[0].file_size > MAX_LIBRARY:
            raise ValueError("Expected exactly one bounded libXray library")
        return package.read(matches[0])


def atomic_write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(prefix=path.name, dir=path.parent)
    try:
        with os.fdopen(descriptor, "wb") as output:
            output.write(data)
        os.replace(temporary, path)
    finally:
        if os.path.exists(temporary):
            os.unlink(temporary)


def fetch(platform, output, archive_path=None):
    name, digest, suffix = ARTIFACTS[platform]
    cache = output.parent / name
    if archive_path:
        data = archive_path.read_bytes()
    elif cache.is_file():
        data = cache.read_bytes()
    else:
        request = urllib.request.Request(
            f"https://github.com/XTLS/libXray/releases/download/{VERSION}/{name}",
            headers={"User-Agent": "Unigram-build"})
        with urllib.request.urlopen(request, timeout=90) as response:
            data = response.read(MAX_ARCHIVE + 1)
    if len(data) > MAX_ARCHIVE or hashlib.sha256(data).hexdigest() != digest:
        raise ValueError("Official libXray archive SHA256 mismatch")
    binary = library(data, suffix)
    if not output.is_file() or output.read_bytes() != binary:
        atomic_write(output, binary)
    # Keep offline provisioning usable by the normal Gradle/CMake task on its
    # first run, when no task-output history exists yet.
    if not cache.is_file() or (archive_path and cache.read_bytes() != data):
        atomic_write(cache, data)
    print(f"libXray {VERSION}: verified {platform}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=ARTIFACTS)
    parser.add_argument("output", type=Path)
    parser.add_argument("--archive", type=Path, help="Offline copy of the official release ZIP")
    args = parser.parse_args()
    try:
        fetch(args.platform, args.output, args.archive)
    except (OSError, ValueError, zipfile.BadZipFile) as error:
        print(f"libXray dependency unavailable: {type(error).__name__}. "
              "Allow HTTPS downloads or supply the official ZIP with --archive.", file=sys.stderr)
        sys.exit(1)
