#!/usr/bin/env python3
import hashlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
FILES = {'Telegram/SourceFiles/unigram/contracts/unigram_sync_client.h': 'e4437a54b13a6910c0e9efb1cd66ff6c74d2d2fb29237f12e7365be90dc760c6'}
for name, expected in FILES.items():
    if hashlib.sha256((ROOT / name).read_bytes().replace(b"\r\n", b"\n")).hexdigest() != expected:
        raise SystemExit("Sync client snapshot mismatch: " + name)
print("Sync client snapshots match")
ui = (ROOT / 'Telegram/SourceFiles/unigram/settings/server_sync_section.cpp').read_text(encoding='utf-8')
assert 'LegacyConnection' not in ui and 'older Unigram version' not in ui
assert 'unigram/sync/request-qr' in ui and 'unigram/sync/read-qr' in ui
assert 'ActionFor(code, connected)' in ui and 'HandleConnectionCode(controller' in ui
assert 'SyncServer::DeviceRequest(' not in ui and 'SyncServer::AddDevice(' not in ui
print('Both QR enrollment directions exposed; obsolete manual device enrollment removed')
