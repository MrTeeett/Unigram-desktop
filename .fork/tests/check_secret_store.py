#!/usr/bin/env python3

from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def read(path: str) -> str:
    return (ROOT / path).read_text(encoding="utf-8")


def require(value: bool, message: str) -> None:
    if not value:
        raise SystemExit(message)


header = read("Telegram/SourceFiles/unigram/secrets/secret_store.h")
common = read("Telegram/SourceFiles/unigram/secrets/secret_store.cpp")
windows = read("Telegram/SourceFiles/unigram/secrets/secret_store_win.cpp")
linux = read("Telegram/SourceFiles/unigram/secrets/secret_store_linux.cpp")
mac = read("Telegram/SourceFiles/unigram/secrets/secret_store_mac.mm")
cmake = read("Telegram/cmake/unigram.cmake")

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
    'L"Unigram/translation/caiyun"',
):
    require(token in windows, f"missing Windows vault invariant: {token}")

for source, name, operations in (
    (linux, "Linux", ("OpenSession", "GetSecret", "SetSecret", "CreateItem", "SearchItems")),
    (mac, "macOS", ("SecItemCopyMatching", "SecItemAdd", "SecItemUpdate", "SecItemDelete")),
):
    for operation in operations:
        require(operation in source, f"{name} native vault operation missing: {operation}")
    require("Status::Unavailable" in source, f"{name} vault must handle unavailable storage")
    for forbidden in ("QFile", "writePref", "readPref", "QSettings"):
        require(forbidden not in source, f"{name} has plaintext fallback: {forbidden}")
require("Qt6::DBus" in cmake, "Linux Secret Service transport is not linked")
dbus_call = linux[linux.index("QDBusMessage Call("):linux.index("QDBusMessage Service(")]
for dbus_type in ("QMap<QString, QString>", "LinuxSecret"):
    registration = "qDBusRegisterMetaType<" + dbus_type + ">()"
    require(registration in dbus_call
            and dbus_call.index(registration) < dbus_call.index(".call(message"),
            f"Linux must register {dbus_type} before sending Secret Service arguments")
require("Security" in cmake, "macOS Keychain framework is not linked")

for path in (
    "unigram/secrets/secret_store.cpp",
    "unigram/secrets/secret_store_linux.cpp",
    "unigram/secrets/secret_store_mac.mm",
    "unigram/secrets/secret_store_win.cpp",
):
    require(path in cmake, f"secret-store source missing from CMake: {path}")
require("target_link_libraries(Telegram PRIVATE advapi32 dnsapi)" in cmake,
        "Windows Credential Manager or Qt Network DNS library is not linked")

print("secret-store checks passed")
