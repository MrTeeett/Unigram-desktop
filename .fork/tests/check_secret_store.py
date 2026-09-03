#!/usr/bin/env python3

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def require(value: bool, message: str) -> None:
    if not value:
        raise SystemExit(message)


header = read("Telegram/SourceFiles/nx/secrets/secret_store.h")
common = read("Telegram/SourceFiles/nx/secrets/secret_store.cpp")
windows = read("Telegram/SourceFiles/nx/secrets/secret_store_win.cpp")
linux = read("Telegram/SourceFiles/nx/secrets/secret_store_linux.cpp")
mac = read("Telegram/SourceFiles/nx/secrets/secret_store_mac.mm")
cmake = read("Telegram/cmake/nx.cmake")

for token in (
    "class Value final",
    "Value(const Value &other) = delete",
    "Caiyun,",
    "volatile unsigned char",
    "bytes.detach()",
):
    require(token in header + common, f"missing secure-value invariant: {token}")

for token in (
    "CredReadW(",
    "CredWriteW(",
    "CredDeleteW(",
    "CRED_TYPE_GENERIC",
    "CRED_PERSIST_LOCAL_MACHINE",
    "CRED_MAX_CREDENTIAL_BLOB_SIZE",
    "SecureZeroMemory(",
    "CredFree(",
    'L"NX/translation/caiyun"',
):
    require(token in windows, f"missing Windows vault invariant: {token}")

for source, name in ((linux, "Linux"), (mac, "macOS")):
    require("return false;" in source, f"{name} vault must report unavailable")
    require(
        source.count("Status::Unavailable") >= 4,
        f"{name} vault must fail closed",
    )
    for forbidden in ("QFile", "writePref", "readPref", "QSettings"):
        require(forbidden not in source, f"{name} has plaintext fallback: {forbidden}")

for forbidden in ("writePref", "readPref", "QSettings"):
    require(forbidden not in common + windows, f"vault uses prefs: {forbidden}")

for path in (
    "nx/secrets/secret_store.cpp",
    "nx/secrets/secret_store_linux.cpp",
    "nx/secrets/secret_store_mac.mm",
    "nx/secrets/secret_store_win.cpp",
):
    require(path in cmake, f"secret-store source missing from CMake: {path}")
require("target_link_libraries(Telegram PRIVATE advapi32)" in cmake,
        "Windows Credential Manager library is not linked")

print("secret-store checks passed")
