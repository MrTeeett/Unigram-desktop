#pragma once

#include "nx/contracts/nx_translation_provider.h"

#include <memory>

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class TranslateProvider;
} // namespace Ui

namespace Nx::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateProvider(
	not_null<Main::Session*> session);

} // namespace Nx::Translation
