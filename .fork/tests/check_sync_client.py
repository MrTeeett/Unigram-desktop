#!/usr/bin/env python3
import hashlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
FILES = {'Telegram/SourceFiles/nx/contracts/nx_sync_client.h': '562e15135590c74972c56e6c64c7b15d8bd308386395ae087ade2d4c258d0385'}
for name, expected in FILES.items():
    if hashlib.sha256((ROOT / name).read_bytes()).hexdigest() != expected:
        raise SystemExit("Sync client snapshot mismatch: " + name)
print("Sync client snapshots match")
