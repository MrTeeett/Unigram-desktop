#pragma once

#include "nx/contracts/nx_translation_provider.h"

#include <memory>

namespace Ui {
class TranslateProvider;
} // namespace Ui

namespace Nx::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateCloudTranslateProvider(Contracts::TranslationProviderId provider);

} // namespace Nx::Translation
