#include "nx/secrets/secret_store.h"

#include "base/gsl.h"

#include <windows.h>
#include <wincred.h>

#include <limits>

namespace Nx::Secrets {
namespace {

[[nodiscard]] const wchar_t *TargetName(Slot slot) {
	switch (slot) {
	case Slot::NagramTranslation: return L"NX/translation/nagram";
	case Slot::Caiyun: return L"NX/translation/caiyun";
	case Slot::DeepL: return L"NX/translation/deepl";
	case Slot::GoogleCloud: return L"NX/translation/google-cloud";
	case Slot::Microsoft: return L"NX/translation/microsoft";
	case Slot::YandexCloud: return L"NX/translation/yandex-cloud";
	}
	Unexpected("Unknown NX secret slot.");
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

ReadResult Read(Slot slot) {
	auto credential = PCREDENTIALW(nullptr);
	if (!CredReadW(
			TargetName(slot),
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

Status Write(Slot slot, Value value) {
	const auto &bytes = value.bytes();
	if (bytes.isEmpty()
		|| bytes.size() > int(CRED_MAX_CREDENTIAL_BLOB_SIZE)) {
		return Status::InvalidValue;
	}
	auto credential = CREDENTIALW();
	credential.Type = CRED_TYPE_GENERIC;
	credential.TargetName = const_cast<wchar_t*>(TargetName(slot));
	credential.CredentialBlobSize = DWORD(bytes.size());
	credential.CredentialBlob = reinterpret_cast<LPBYTE>(
		const_cast<char*>(bytes.constData()));
	credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
	credential.UserName = const_cast<wchar_t*>(L"NX");
	return CredWriteW(&credential, 0)
		? Status::Success
		: (GetLastError() == ERROR_NO_SUCH_LOGON_SESSION)
		? Status::Unavailable
		: Status::Failed;
}

Status Remove(Slot slot) {
	if (CredDeleteW(TargetName(slot), CRED_TYPE_GENERIC, 0)) {
		return Status::Success;
	}
	const auto error = GetLastError();
	return (error == ERROR_NOT_FOUND)
		? Status::Missing
		: (error == ERROR_NO_SUCH_LOGON_SESSION)
		? Status::Unavailable
		: Status::Failed;
}

Status Contains(Slot slot) {
	return Read(slot).status;
}

} // namespace Nx::Secrets
