#pragma once

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Unigram::Settings {
void AddSecuritySectionButton(::Settings::Builder::SectionBuilder &builder);
} // namespace Unigram::Settings
