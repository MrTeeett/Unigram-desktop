#pragma once

#include "nx/contracts/nx_translation_provider.h"
#include "nx/secrets/secret_store.h"

#include <optional>

namespace Nx::Translation {

struct Credential {
	Secrets::Value key;
	Secrets::Value context;
};

[[nodiscard]] std::optional<Secrets::Slot> CredentialSlot(
	Contracts::TranslationProviderId provider);

[[nodiscard]] bool ProviderUsesNoCredential(
	Contracts::TranslationProviderId provider);

[[nodiscard]] Secrets::Value SerializeCredential(
	Secrets::Value key,
	Secrets::Value context);

[[nodiscard]] std::optional<Credential> ParseCredential(
	const Secrets::Value &serialized,
	Contracts::TranslationProviderId provider);

} // namespace Nx::Translation
