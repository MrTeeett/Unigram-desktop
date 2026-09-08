#pragma once

#include "data/data_peer_id.h"
#include "nx/contracts/nx_translation_provider.h"

#include <memory>

struct LanguageId;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class TranslateProvider;
struct TranslateProviderRequest;
} // namespace Ui

namespace Nx::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateProvider(
	not_null<Main::Session*> session);

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateAutomaticProvider(
	not_null<Main::Session*> session,
	PeerId peerId,
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
		automaticRequestValid);

} // namespace Nx::Translation
