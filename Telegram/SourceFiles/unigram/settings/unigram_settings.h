#pragma once

#include "settings/settings_type.h"

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Unigram::Settings {

void AddMainSectionButton(::Settings::Builder::SectionBuilder &builder);

[[nodiscard]] ::Settings::Type RootId();

} // namespace Unigram::Settings
