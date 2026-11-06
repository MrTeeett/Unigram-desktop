#pragma once

#include "data/data_peer_id.h"
#include "unigram/translation/translation_settings.h"

#include <memory>

struct LanguageId;

namespace Main {
class Session;
} // namespace Main

namespace Ui {
class TranslateProvider;
struct TranslateProviderRequest;
} // namespace Ui

namespace Unigram::Translation {

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateProvider(
	not_null<Main::Session*> session);

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateAutomaticProvider(
	not_null<Main::Session*> session,
	PeerId peerId,
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
		automaticRequestValid);

} // namespace Unigram::Translation
