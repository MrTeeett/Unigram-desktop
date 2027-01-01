#!/usr/bin/env python3
"""Generated settings-file snapshot check; does not compile code."""
import hashlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]
FILES = {'Telegram/SourceFiles/unigram/contracts/unigram_settings_file.h': 'ca200aead681f5b1ebfd148c08dbf3e4c2944199a82b99d7f37e65ae4208da87', 'Telegram/ThirdParty/unigram_settings_file/settings_file_crypto.c': '850268f4172805d2f34657d13836627243641be8375b39761ac7e50fd2db1c12', 'Telegram/ThirdParty/unigram_settings_file/settings_file_crypto.h': 'bfd5cff72050f2cb3e52fd928757cf045beecb0e826e1e0792eecaeaee29b153', 'Telegram/ThirdParty/unigram_settings_file/settings_sync_crypto.c': '5e3e221171052ebbad6f3393861a55d6f86a95e9b73926ee72766d7b6149ee7d', 'Telegram/ThirdParty/unigram_settings_file/settings_sync_crypto.h': '5d824b5f690bb9b663a08278cc0783d7bcaed21339687d8a53bf23eb98be265f', 'Telegram/ThirdParty/unigram_settings_file/CMakeLists.txt': '734a27f7394dfa610d39f751926fc072a84833b6f5ca17f9c481e953cd42e513', 'Telegram/ThirdParty/unigram_sodium/CMakeLists.txt': 'f75426a68630cae132def808cc2392d5a9fef8cb7d782c5af6829e1fb37fc374', 'Telegram/ThirdParty/unigram_sodium/LICENSE': '508a76d186356c0dd807a670ef510964f8724557024796a2c426c6c0e19ab683', 'Telegram/ThirdParty/unigram_sodium/libsodium-1.0.22.tar.gz': 'adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349', 'Telegram/ThirdParty/unigram_sodium/libsodium-1.0.22.tar.gz.minisig': 'c0186d6cf8c9c2ec5c6dbb6d4ff4f701e5592376490e8ad97a4ceeecabbff0f3', 'Telegram/ThirdParty/unigram_sodium/provenance.json': '141cc8abfb83d8666960eb35e0a4a8e7b7fc9764a5ae0a38e17052e980f6eb86', '.fork/contracts/settings-file-format.v1.json': '6ce898bf5916fcc8530d390e358fdc174ce3dba77f54096812119a54544284d5', '.fork/contracts/settings-file.v1.json': 'e3c6c2cd4ee2e27e17854150465dd64c10a12112d1305a072bf61ba391830b2c'}
for name, expected in FILES.items():
    data = (ROOT / name).read_bytes()
    if Path(name).suffix in (".h", ".c", ".txt", ".json", ".minisig") or Path(name).name == "LICENSE":
        data = data.replace(b"\r\n", b"\n")
    if hashlib.sha256(data).hexdigest() != expected:
        raise SystemExit("Settings file snapshot mismatch: " + name)
print("Settings file engine, format and pinned crypto snapshots match")
