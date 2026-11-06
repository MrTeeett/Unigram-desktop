#!/usr/bin/env python3

import hashlib
import json
from pathlib import Path, PurePosixPath
import re


ROOT = Path(__file__).resolve().parents[2]
LOCK_PATH = ROOT / ".fork/contracts.lock.json"


def require(condition: bool, message: str) -> None:
    if not condition:
        raise SystemExit(message)


lock = json.loads(LOCK_PATH.read_text(encoding="utf-8"))
require(set(lock) == {"schemaVersion", "source", "files"}, "invalid lock fields")
require(lock["schemaVersion"] == 1, "unsupported contract lock version")
source = lock["source"]
require(set(source) == {"repository", "commit"}, "invalid contract source")
require(source["repository"] == "nx-shared", "unexpected contract repository")
require(
    isinstance(source["commit"], str)
    and re.fullmatch(r"[0-9a-f]{40}", source["commit"]) is not None,
    "contract source must be a full Git commit",
)

files = lock["files"]
require(isinstance(files, list) and files, "contract lock must contain files")
paths = []
source_paths = []
for item in files:
    require(
        set(item) == {"path", "sourcePath", "sha256"},
        "invalid contract file entry",
    )
    path = PurePosixPath(item["path"])
    source_path = PurePosixPath(item["sourcePath"])
    require(not path.is_absolute() and ".." not in path.parts, f"unsafe path: {path}")
    require(
        not source_path.is_absolute() and ".." not in source_path.parts,
        f"unsafe source path: {source_path}",
    )
    require(
        re.fullmatch(r"[0-9a-f]{64}", item["sha256"]) is not None,
        f"invalid SHA-256: {path}",
    )
    destination = ROOT.joinpath(*path.parts)
    require(destination.is_file(), f"missing contract file: {path}")
    actual = hashlib.sha256(destination.read_bytes().replace(b"\r\n", b"\n")).hexdigest()
    require(actual == item["sha256"], f"contract hash mismatch: {path}")
    paths.append(str(path))
    source_paths.append(str(source_path))

require(len(paths) == len(set(paths)), "duplicate contract destination")
require(len(source_paths) == len(set(source_paths)), "duplicate contract source")
require(paths == sorted(paths), "contract files must be sorted by destination")

print("shared contract lock: valid")
