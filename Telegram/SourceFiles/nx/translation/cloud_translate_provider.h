#pragma once

#include "data/data_peer_id.h"
#include "nx/contracts/nx_translation_provider.h"

#include <memory>

struct LanguageId;

namespace Ui {
class TranslateProvider;
struct TranslateProviderRequest;
} // namespace Ui

namespace Main {
class Session;
} // namespace Main

namespace Nx::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateCloudTranslateProvider(Contracts::TranslationProviderId provider);

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider>
CreateAutomaticCloudTranslateProvider(
	not_null<Main::Session*> session,
	PeerId peerId,
	Contracts::TranslationProviderId provider,
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
		automaticRequestValid);

} // namespace Nx::Translation
