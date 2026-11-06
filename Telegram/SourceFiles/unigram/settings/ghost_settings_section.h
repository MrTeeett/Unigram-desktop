#pragma once

namespace Settings::Builder { class SectionBuilder; }
namespace Window { class SessionController; }
class PeerData;

namespace Unigram::Settings {

void AddGhostSectionButton(::Settings::Builder::SectionBuilder &builder);
void ShowGhostSettings(not_null<Window::SessionController*> controller);
void ShowGhostChatExceptions(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer);

} // namespace Unigram::Settings
