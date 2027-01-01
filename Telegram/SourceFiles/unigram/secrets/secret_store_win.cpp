#include "unigram/secrets/secret_store.h"

#include "base/assertion.h"

#include <gsl/gsl>

#include <windows.h>
#include <wincred.h>

#include <limits>
#include <string>

namespace Unigram::Secrets {
namespace {

[[nodiscard]] std::wstring TargetName(Slot slot, const QString &scope) {
	switch (slot) {
	case Slot::NagramTranslation: return L"Unigram/translation/nagram";
	case Slot::Caiyun: return L"Unigram/translation/caiyun";
	case Slot::DeepL: return L"Unigram/translation/deepl";
	case Slot::GoogleCloud: return L"Unigram/translation/google-cloud";
	case Slot::Microsoft: return L"Unigram/translation/microsoft";
	case Slot::YandexCloud: return L"Unigram/translation/yandex-cloud";
	case Slot::DeviceProfile: return L"Unigram/profile/" + scope.toStdWString();
	case Slot::SettingsSync: return L"Unigram/settings-sync/" + scope.toStdWString();
	case Slot::BotSettingsSync: return L"Unigram/bot-settings-sync/" + scope.toStdWString();
	}
	Unexpected("Unknown Unigram secret slot.");
}

[[nodiscard]] Status StatusFromReadError(DWORD error) {
	return (error == ERROR_NOT_FOUND)
		? Status::Missing
		: (error == ERROR_NO_SUCH_LOGON_SESSION)
		? Status::Unavailable
		: Status::Failed;
}

} // namespace

bool IsAvailable() noexcept {
	return true;
}

ReadResult Read(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return { .status = Status::InvalidValue };
	const auto target = TargetName(slot, scope);
	auto credential = PCREDENTIALW(nullptr);
	if (!CredReadW(
			target.c_str(),
			CRED_TYPE_GENERIC,
			0,
			&credential)) {
		return { .status = StatusFromReadError(GetLastError()) };
	}
	const auto guard = gsl::finally([&] {
		if (credential->CredentialBlob && credential->CredentialBlobSize) {
			SecureZeroMemory(
				credential->CredentialBlob,
				credential->CredentialBlobSize);
		}
		CredFree(credential);
	});
	if (!credential->CredentialBlob || !credential->CredentialBlobSize) {
		return { .status = Status::InvalidValue };
	}
	if (credential->CredentialBlobSize
			> DWORD(std::numeric_limits<int>::max())) {
		return { .status = Status::InvalidValue };
	}
	return {
		.status = Status::Success,
		.value = Value(QByteArray(
			reinterpret_cast<const char*>(credential->CredentialBlob),
			int(credential->CredentialBlobSize))),
	};
}

Status Write(Slot slot, Value value, const QString &scope) {
	if (!IsValidScope(slot, scope)) return Status::InvalidValue;
	const auto &bytes = value.bytes();
	if (bytes.isEmpty()
		|| bytes.size() > int(CRED_MAX_CREDENTIAL_BLOB_SIZE)) {
		return Status::InvalidValue;
	}
	auto credential = CREDENTIALW();
	const auto target = TargetName(slot, scope);
	credential.Type = CRED_TYPE_GENERIC;
	credential.TargetName = const_cast<wchar_t*>(target.c_str());
	credential.CredentialBlobSize = DWORD(bytes.size());
	credential.CredentialBlob = reinterpret_cast<LPBYTE>(
		const_cast<char*>(bytes.constData()));
	credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
	credential.UserName = const_cast<wchar_t*>(L"Unigram");
	return CredWriteW(&credential, 0)
		? Status::Success
		: (GetLastError() == ERROR_NO_SUCH_LOGON_SESSION)
		? Status::Unavailable
		: Status::Failed;
}

Status Remove(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return Status::InvalidValue;
	const auto target = TargetName(slot, scope);
	if (CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0)) {
		return Status::Success;
	}
	const auto error = GetLastError();
	return (error == ERROR_NOT_FOUND)
		? Status::Missing
		: (error == ERROR_NO_SUCH_LOGON_SESSION)
		? Status::Unavailable
		: Status::Failed;
}

Status Contains(Slot slot, const QString &scope) {
	return Read(slot, scope).status;
}

} // namespace Unigram::Secrets
