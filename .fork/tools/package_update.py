#!/usr/bin/env python3
"""Generate a target-specific Unigram feed from Packer and/or a portable archive."""
import argparse
import json
from pathlib import Path
import re
import struct

TARGETS = {
    "win-x86": (0, 0), "win-x64": (0, 1), "win-arm": (0, 2),
    "mac-x64": (1, 1), "mac-arm": (1, 2), "linux-x64": (2, 1),
}


def manifest(directory, target, build, version, channel, storage, portable):
    if storage == "branch" and channel != "dev":
        raise ValueError("Only dev packages can live on the branch")
    if not 1016 < build <= 999999999 or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._+-]{0,47}", version):
        raise ValueError("Invalid version or build number")
    beta = channel == "dev"
    name = f"td-update-{target}-{build}" + ("-beta" if beta else "")
    native = directory / name
    data = dict(channel=channel, storage=storage, target=target, version=version,
                build=build, native=native.is_file())
    if data["native"]:
        # Packer verifies the signature. Catch release mix-ups before upload.
        expected = struct.pack("<4sIBBBQ", b"TDUP", 2, beta, *TARGETS[target], build << 32)
        with native.open("rb") as stream:
            if stream.read(len(expected)) != expected or not len(expected) < native.stat().st_size <= 256 * 1024**2:
                raise ValueError("Wrong TDUP version, channel, target, or size")
    if portable:
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,180}\.(zip|tar\.xz|dmg|flatpak)", portable):
            raise ValueError("Use a portable archive filename from the same directory")
        path = directory / portable
        if not path.is_file() or not path.stat().st_size:
            raise ValueError("Missing or empty archive")
        data["portable"] = portable
    if not data["native"] and not portable:
        raise ValueError(f"Provide {name} or --portable ARCHIVE")
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--target", choices=TARGETS, required=True)
    parser.add_argument("--build", type=int, required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--channel", choices=("stable", "dev"), required=True)
    parser.add_argument("--storage", choices=("release", "branch"), default="release")
    parser.add_argument("--portable", help="Archive filename for installations without a native updater")
    args = parser.parse_args()
    output = args.directory / (args.target + ".json")
    output.write_text(json.dumps(manifest(**vars(args)), indent=2) + "\n", encoding="utf-8")
    print(output)
