#pragma once

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Unigram::Settings {
void AddChatSectionButton(::Settings::Builder::SectionBuilder &builder);
void AddPremiumChatSettings(::Settings::Builder::SectionBuilder &builder);
} // namespace Unigram::Settings
