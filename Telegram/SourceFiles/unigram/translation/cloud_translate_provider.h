#pragma once

#include "data/data_peer_id.h"
#include "unigram/translation/translation_settings.h"

#include <memory>

struct LanguageId;

namespace Ui {
class TranslateProvider;
struct TranslateProviderRequest;
} // namespace Ui

namespace Main {
class Session;
} // namespace Main

namespace Unigram::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateCloudTranslateProvider(not_null<Main::Session*> session, Provider provider, bool automatic = false);

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateAutomaticCloudTranslateProvider(
	not_null<Main::Session*> session,
	PeerId peerId,
	Provider provider,
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
		automaticRequestValid);

} // namespace Unigram::Translation
