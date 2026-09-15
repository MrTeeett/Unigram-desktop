#pragma once
class PeerData;
namespace Window { class SessionController; }
namespace Nx::Translation {
void EnableChatTranslation(not_null<Window::SessionController*> controller,
    not_null<PeerData*> peer, Fn<void()> enabled);
} // namespace Nx::Translation
