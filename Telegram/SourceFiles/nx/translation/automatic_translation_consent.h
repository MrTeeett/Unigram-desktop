#pragma once

#include "nx/contracts/nx_translation_provider.h"

class PeerData;

namespace Window {
class SessionController;
} // namespace Window

namespace Nx::Translation {

void RequestAutomaticCloudEnable(
	not_null<Window::SessionController*> controller,
	Contracts::TranslationProviderId provider);

void RequestAutomaticTranslationForDialog(
	not_null<Window::SessionController*> controller,
	not_null<PeerData*> peer,
	Fn<void()> enabled);

} // namespace Nx::Translation
