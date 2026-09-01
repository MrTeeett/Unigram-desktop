#pragma once

#include "settings/settings_type.h"

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Nx::Settings {

void AddMainSectionButton(::Settings::Builder::SectionBuilder &builder);

[[nodiscard]] ::Settings::Type RootId();

} // namespace Nx::Settings
