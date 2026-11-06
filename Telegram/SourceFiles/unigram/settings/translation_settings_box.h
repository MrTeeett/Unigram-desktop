#pragma once

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Unigram::Settings {

void AddTranslationSectionButton(
	::Settings::Builder::SectionBuilder &builder);

void AddTranslationContent(
	::Settings::Builder::SectionBuilder &builder);

} // namespace Unigram::Settings
