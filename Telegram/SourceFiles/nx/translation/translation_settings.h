#pragma once

#include "data/data_peer_id.h"
#include "nx/contracts/nx_translation_provider.h"

#include <QtCore/QByteArray>

#include <optional>

namespace Main {
class Session;
} // namespace Main

namespace Nx::Translation {

struct AutomaticCloudGrant {
	Contracts::TranslationProviderId provider
		= Contracts::TranslationProviderId::kUnknown;
	QByteArray binding;
	bool explicitOptIn = false;
	bool consent = false;
	bool previewShown = false;
};

[[nodiscard]] Contracts::TranslationProviderId SelectedProvider();
void SetSelectedProvider(Contracts::TranslationProviderId provider);
[[nodiscard]] rpl::producer<Contracts::TranslationProviderId>
SelectedProviderValue();

[[nodiscard]] Contracts::TranslationProviderId AutomaticSelectedProvider();
[[nodiscard]] rpl::producer<Contracts::TranslationProviderId>
AutomaticSelectedProviderValue();
[[nodiscard]] bool AutomaticCloudEnabled();
[[nodiscard]] rpl::producer<bool> AutomaticCloudEnabledValue();
[[nodiscard]] bool EnableAutomaticCloud(
	Contracts::TranslationProviderId provider);
void UseTelegramForAutomaticTranslation();
void InvalidateAutomaticCloudConsent(
	Contracts::TranslationProviderId provider);

[[nodiscard]] std::optional<AutomaticCloudGrant> AutomaticCloudGrantFor(
	not_null<Main::Session*> session,
	PeerId peerId,
	Contracts::TranslationProviderId provider);
[[nodiscard]] bool GrantAutomaticCloudForDialog(
	not_null<Main::Session*> session,
	PeerId peerId,
	Contracts::TranslationProviderId provider);
void RevokeAutomaticCloudForDialog(
	not_null<Main::Session*> session,
	PeerId peerId);
void RevokeAutomaticCloudForAccount(uint64 accountId);
[[nodiscard]] Contracts::TranslationProviderId AutomaticProviderFor(
	not_null<Main::Session*> session,
	PeerId peerId);
[[nodiscard]] QByteArray AutomaticProviderCacheTag(
	not_null<Main::Session*> session,
	PeerId peerId);
[[nodiscard]] rpl::producer<> AutomaticProviderChanges(
	not_null<Main::Session*> session,
	PeerId peerId);

void NotifyCredentialsChanged(Contracts::TranslationProviderId provider);
[[nodiscard]] rpl::producer<> CredentialsChanged();

} // namespace Nx::Translation
