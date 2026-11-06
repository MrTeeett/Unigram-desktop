#!/usr/bin/env python3
"""Source gates for vault-backed tdata. Does not compile or run the client."""

from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SOURCES = "Telegram/SourceFiles/"


def read(path):
    return (ROOT / path).read_text(encoding="utf-8")


def require(condition, message):
    if not condition:
        raise SystemExit(message)


profile = read(SOURCES + "unigram/profile/device_profile.cpp")
domain = read(SOURCES + "storage/storage_domain.cpp")
local = read(SOURCES + "storage/localstorage.cpp")
windows = read(SOURCES + "unigram/secrets/secret_store_win.cpp")
mac = read(SOURCES + "unigram/secrets/secret_store_mac.mm")
linux = read(SOURCES + "unigram/secrets/secret_store_linux.cpp")

require("base::RandomFill(key.data(), key.size())" in profile
        and "Secrets::Write(" in profile and "Secrets::Slot::DeviceProfile" in profile,
        "Random device keys must be stored in the OS vault")
existing_marker = profile[profile.index("if (marker.exists())"):profile.index("// A new vault record")]
require("Secrets::Read(" in existing_marker and "Secrets::Write(" not in existing_marker,
        "An existing profile must never generate a replacement for an unavailable vault key")
require("EVP_aes_256_gcm()" in profile and "base::RandomFill(iv.data(), iv.size())" in profile
        and "EVP_CTRL_GCM_SET_TAG" in profile and "Clear(output)" in profile,
        "Key wrappers must authenticate data, randomize IVs and wipe failed plaintext")
require("stream << header << _name.toUtf8() << salt" in profile,
        "Key wrapper authentication must bind the profile name and native salt")
start = domain[domain.index("StartResult Domain::start("):domain.index("void Domain::startAdded(")]
require("StartResult::DeviceKeyUnavailable" in start and "startFromScratch" not in start,
        "Startup errors must not create an empty profile")
require("Local::retryDeviceSettings()" in start, "Global settings must unlock before account startup")
modern = domain[domain.index("Domain::StartModernResult Domain::startModern("):
                domain.index("void Domain::writeAccounts()")]
require("ReadKeyData(file.stream, parsed, infoEncrypted, *_deviceKey)" in modern
        and "Unigram::Profile::OpenRootKey(" in domain
        and "return !device.protectedProfile()" in profile,
        "Account startup must authenticate the vault wrapper and reject legacy downgrade")
require(modern.index("Unigram::Profile::CommitRoot") < modern.index("account->start("),
        "Legacy root keys must be protected before starting accounts")
writer = domain[domain.index("bool Domain::writeKeyData("):domain.index("bool Domain::writeKeyDataChecked(")]
require(writer.index("if (Unigram::Profile::EncryptionEnabled())") < writer.index("return Unigram::Profile::CommitRoot")
        < writer.index("FileWriteDescriptor key(")
        and "KeyDataTrailer(data)" in writer,
        "Protected account-root writes must seal the complete key trailer before the native fallback")
require("Unigram::Profile::OpenSettings" in local and "Unigram::Profile::WriteSettings" in local,
        "Native global settings must use their independent vault wrapper")
settings_write = local[local.index("void writeSettings() {"):local.index("void rewriteSettingsIfNeeded()")]
require("FileWriteDescriptor" not in settings_write, "Settings have an unprotected native write path")
require("file.writeData(QByteArray())" in profile
        and 'RemoveOldFiles(path + u"map"_q)' in profile,
        "Obsolete passcode-only root keys and native 0/1 backups must be removed")
require("CRED_PERSIST_LOCAL_MACHINE" in windows and 'L"Unigram/profile/"' in windows,
        "Windows profile secrets must use a local credential scope")
require("kSecAttrSynchronizable" in mac and "@NO" in mac,
        "macOS profile keys must opt out of Keychain synchronization")
require('u"profile-key-id"_q' in linux,
        "Linux profiles must have distinct Secret Service records")
for source in (windows, mac, linux):
    require("QFile" not in source and "QSettings" not in source,
            "Vault providers must not persist a plaintext fallback key")
cmake = read("Telegram/cmake/unigram.cmake")
require("unigram/profile/device_profile.cpp" in cmake and "unigram/profile/device_profile.h" in cmake,
        "Device profile source registration is missing")

print("device-profile Desktop source gates passed (no build/runtime verification)")
require('settings.unwrap(*request, "encryption-mode")' in profile
        and 'SettingsDevice->wrap("disable", "encryption-mode")' in profile,
        "Disabling device encryption requires an authenticated request")
require(local.index("Unigram::Profile::PrepareEncryptionMode(_basePath)")
        < local.index("Unigram::Profile::StartSettings(_basePath)"),
        "First-run choice and profile conversion must precede opening the device key")
application = read(SOURCES + "core/application.cpp")
require("Unigram::Profile::EncryptionChoiceRequired()" in application
        and "box->setCloseByEscape(false)" in application
        and "box->setCloseByOutsideClick(false)" in application,
        "First-run encryption choice must be explicit")
