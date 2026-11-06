#pragma once
class PeerData;
namespace Window { class SessionController; }
namespace Unigram::Translation {
void EnableChatTranslation(not_null<Window::SessionController*> controller,
    not_null<PeerData*> peer, Fn<void()> enabled);
} // namespace Unigram::Translation
