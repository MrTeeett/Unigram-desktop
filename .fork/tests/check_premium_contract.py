#!/usr/bin/env python3
"""Check the shared Premium state codec snapshot without compiling."""
import hashlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
FILES = {'Telegram/SourceFiles/unigram/contracts/unigram_local_premium.h': 'b785d92078cfc950c343b63f175465ffe4057b3544cea2883dac083d87a74340', 'Telegram/SourceFiles/unigram/contracts/unigram_quick_reply.h': '0b9715e7d154416678e7d1791eb4913eba806c815a374b3fa50d5d8e8e5bb6f2', 'Telegram/SourceFiles/unigram/contracts/unigram_local_folders.h': '9450887a5b8487ecc35a23d74a9babb99c5c910fb6700f8f7eecb0e4fd9d278d', 'Telegram/SourceFiles/unigram/contracts/unigram_message_table.h': 'dabae28c53b46b33d68cf6176a9d748789c94b5def896af86892bf8c18934998'}
for name, expected in FILES.items():
    if hashlib.sha256((ROOT / name).read_bytes().replace(b"\r\n", b"\n")).hexdigest() != expected:
        raise SystemExit("Premium state snapshot mismatch: " + name)
print("Premium state snapshot matches")
