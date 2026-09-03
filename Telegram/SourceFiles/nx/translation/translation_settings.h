#pragma once

#include "nx/contracts/nx_translation_provider.h"

namespace Nx::Translation {

[[nodiscard]] Contracts::TranslationProviderId SelectedProvider();
void SetSelectedProvider(Contracts::TranslationProviderId provider);
[[nodiscard]] rpl::producer<Contracts::TranslationProviderId>
SelectedProviderValue();
void NotifyCredentialsChanged();
[[nodiscard]] rpl::producer<> CredentialsChanged();

} // namespace Nx::Translation
