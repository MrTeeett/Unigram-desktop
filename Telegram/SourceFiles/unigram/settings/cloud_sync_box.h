#pragma once

namespace Window { class SessionController; }
namespace Settings::Builder { class SectionBuilder; }

namespace Unigram::Settings {

void ShowCloudSettings(not_null<Window::SessionController*> controller);
void AddCloudSettingsSectionButton(
	::Settings::Builder::SectionBuilder &builder,
	not_null<Window::SessionController*> controller);

} // namespace Unigram::Settings
