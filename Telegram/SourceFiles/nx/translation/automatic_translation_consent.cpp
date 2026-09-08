#include "nx/translation/automatic_translation_consent.h"

#include "data/data_peer.h"
#include "main/main_session.h"
#include "nx/secrets/secret_store.h"
#include "nx/translation/translation_credentials.h"
#include "nx/translation/translation_settings.h"
#include "ui/boxes/confirm_box.h"
#include "window/window_session_controller.h"

#include <QtCore/QUrl>

namespace Nx::Translation {
namespace {

using Provider = Contracts::TranslationProviderId;

uint64 GlobalConsentGeneration = 0;

[[nodiscard]] QString FromUtf8(std::string_view value) {
	return QString::fromUtf8(value.data(), int(value.size()));
}

[[nodiscard]] bool CredentialReady(Provider provider) {
	const auto slot = CredentialSlot(provider);
	if (!slot) {
		return ProviderUsesNoCredential(provider);
	} else if (!Secrets::IsAvailable()) {
		return false;
	}
	const auto stored = Secrets::Read(*slot);
	return stored.status == Secrets::Status::Success
		&& ParseCredential(stored.value, provider).has_value();
}

[[nodiscard]] QString Attribution(Provider provider) {
	if (provider == Provider::kCaiyunV1) {
		return u"\n\nTranslation provided by Caiyun LingoCloud · "
			u"数据来自-彩云小译"_q;
	} else if (provider == Provider::kGoogleWeb) {
		return u"\n\nThis no-key compatibility endpoint is experimental, is not "
			u"the supported Google Cloud Translation API, and may stop working "
			u"without notice."_q;
	}
	return QString();
}

[[nodiscard]] QString GlobalPreview(Provider provider) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	const auto endpoint = QUrl(FromUtf8(policy.fixedEndpoint));
	return u"Automatic cloud translation provider: %1\n"
		u"Fixed endpoint: %2\n\n"
		u"This is a standing opt-in. After a separate confirmation in each "
		u"chat, all eligible message text in that enabled chat will be sent "
		u"automatically to this provider without a per-message dialog. "
		u"Outgoing messages and rich-page content are not eligible. "
		u"Telegram server flags never grant cloud access. Unsupported content "
		u"is left untranslated, and provider failures never fall back to "
		u"another service."_q
		.arg(FromUtf8(policy.displayName))
		.arg(endpoint.toString(QUrl::FullyEncoded))
		+ Attribution(provider);
}

[[nodiscard]] QString DialogPreview(
		Provider provider,
		not_null<PeerData*> peer) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	const auto endpoint = QUrl(FromUtf8(policy.fixedEndpoint));
	return u"Chat: %1\nProvider: %2\nFixed endpoint: %3\n\n"
		u"Grant automatic cloud translation for this chat? All eligible "
		u"message text in this chat will be sent automatically to this "
		u"provider while translation is enabled, without a per-message dialog. "
		u"Outgoing messages and rich-page content are not eligible. "
		u"Turning translation off revokes this chat grant. Telegram server "
		u"flags never grant cloud access. Unsupported or oversized content is "
		u"left untranslated, and a provider failure never falls back to "
		u"Telegram or another service."_q
		.arg(peer->name())
		.arg(FromUtf8(policy.displayName))
		.arg(endpoint.toString(QUrl::FullyEncoded))
		+ Attribution(provider);
}

void ShowUnavailable(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeInformBox(
		u"Automatic cloud translation is unavailable until the selected "
		u"provider is ready. Providers that require an API credential use the "
		u"operating-system vault."_q));
}

} // namespace

void RequestAutomaticCloudEnable(
		not_null<Window::SessionController*> controller,
		Provider provider) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	if (!policy.isCloud() || !CredentialReady(provider)) {
		ShowUnavailable(controller);
		return;
	}
	const auto generation = ++GlobalConsentGeneration;
	const auto selectorBefore = AutomaticSelectedProvider();
	const auto weak = base::make_weak(controller);
	controller->show(Ui::MakeConfirmBox({
		.text = GlobalPreview(provider),
		.confirmed = [=](Fn<void()> close) {
			close();
			if (!weak
				|| generation != GlobalConsentGeneration
				|| AutomaticSelectedProvider() != selectorBefore
				|| !CredentialReady(provider)
				|| !EnableAutomaticCloud(provider)) {
				return;
			}
		},
		.cancelled = [=](Fn<void()> close) {
			close();
		},
		.confirmText = u"Enable cloud automation"_q,
	}));
}

void RequestAutomaticTranslationForDialog(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		Fn<void()> enabled) {
	const auto provider = AutomaticSelectedProvider();
	if (provider == Provider::kTelegram) {
		enabled();
		return;
	}
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	if (!policy.isCloud()
		|| !AutomaticCloudEnabled()
		|| !CredentialReady(provider)) {
		ShowUnavailable(controller);
		return;
	}
	const auto session = &controller->session();
	const auto peerId = peer->id;
	if (AutomaticCloudGrantFor(session, peerId, provider)) {
		enabled();
		return;
	}
	const auto scopeBefore = AutomaticProviderCacheTag(session, peerId);
	const auto weak = base::make_weak(controller);
	controller->show(Ui::MakeConfirmBox({
		.text = DialogPreview(provider, peer),
		.confirmed = [=, enabled = std::move(enabled)](
				Fn<void()> close) mutable {
			close();
			if (!weak) {
				return;
			}
			const auto currentSession = &weak->session();
			if (AutomaticSelectedProvider() != provider
				|| AutomaticProviderCacheTag(currentSession, peerId) != scopeBefore
				|| !CredentialReady(provider)
				|| !GrantAutomaticCloudForDialog(
					currentSession,
					peerId,
					provider)) {
				return;
			}
			enabled();
		},
		.cancelled = [=](Fn<void()> close) {
			close();
		},
		.confirmText = u"Grant for this chat"_q,
	}));
}

} // namespace Nx::Translation
