#include "unigram/translation/automatic_translation_consent.h"
#include "unigram/translation/translation_settings.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_peer.h"
#include "main/main_session.h"
namespace Unigram::Translation {
void EnableChatTranslation(not_null<Window::SessionController*>,
        not_null<PeerData*> peer, Fn<void()> enabled) {
    if (IsAutomaticTranslationAvailable(&peer->session(), peer->id, SelectedProvider())) {
        Core::App().settings().setTranslateChatEnabled(true);
        enabled();
    }
}
} // namespace Unigram::Translation
