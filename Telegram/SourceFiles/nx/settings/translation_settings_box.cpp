#include "nx/settings/translation_settings_box.h"

#include "core/application.h"
#include "nx/secrets/secret_store.h"
#include "nx/translation/translation_credentials.h"
#include "nx/translation/translation_settings.h"
#include "settings/settings_builder.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "window/window_session_controller.h"

#include "styles/style_layers.h"
#include "styles/style_settings.h"

#include <array>
#include <utility>
#include <vector>

namespace Nx::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;
using Provider = Contracts::TranslationProviderId;

constexpr auto kProviders = std::array{
	Provider::kUnknown,
	Provider::kTelegram,
	Provider::kCaiyunV1,
	Provider::kDeeplFree,
	Provider::kDeeplPro,
	Provider::kGoogleCloudV2,
	Provider::kYandexCloudV2,
	Provider::kMicrosoftV3,
	Provider::kLocalCt2,
};

[[nodiscard]] QString FromUtf8(std::string_view value) {
	return QString::fromUtf8(value.data(), int(value.size()));
}

[[nodiscard]] QString ProviderName(Provider provider) {
	if (provider == Provider::kUnknown) {
		return u"Unavailable saved provider"_q;
	}
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	return FromUtf8(policy.displayName)
		+ ((provider == Provider::kLocalCt2)
			? u" (not available)"_q
			: QString());
}

[[nodiscard]] int ProviderIndex(Provider provider) {
	const auto i = ranges::find(kProviders, provider);
	return (i == end(kProviders)) ? 0 : int(i - begin(kProviders));
}

[[nodiscard]] QString CredentialStatus(Provider provider) {
	const auto slot = Translation::CredentialSlot(provider);
	if (!slot) {
		return u"Not required"_q;
	}
	const auto stored = Secrets::Read(*slot);
	switch (stored.status) {
	case Secrets::Status::Success:
		return Translation::ParseCredential(stored.value, provider)
			? u"Configured"_q
			: u"Invalid record"_q;
	case Secrets::Status::Missing: return u"Not configured"_q;
	case Secrets::Status::Unavailable: return u"OS vault unavailable"_q;
	case Secrets::Status::InvalidValue: return u"Invalid record"_q;
	case Secrets::Status::Failed: return u"Vault error"_q;
	}
	Unexpected("Unknown NX secret status.");
}

[[nodiscard]] QString ContextPlaceholder(Provider provider) {
	return (provider == Provider::kYandexCloudV2)
		? u"Folder ID"_q
		: (provider == Provider::kMicrosoftV3)
		? u"Region (optional)"_q
		: QString();
}

void ShowCredentialResult(
		not_null<Ui::GenericBox*> box,
		Secrets::Status status) {
	if (status == Secrets::Status::Success
		|| status == Secrets::Status::Missing) {
		Translation::NotifyCredentialsChanged();
		box->closeBox();
	} else if (status == Secrets::Status::Unavailable) {
		box->showToast(u"The operating-system vault is unavailable."_q);
	} else {
		box->showToast(u"The credential could not be stored safely."_q);
	}
}

void ShowCredentialBox(
		not_null<Window::SessionController*> controller,
		Provider provider) {
	const auto slot = Translation::CredentialSlot(provider);
	if (!slot || !Secrets::IsAvailable()) {
		controller->show(Ui::MakeInformBox(
			u"The operating-system secret vault is unavailable. "
			u"NX will not save the key in ordinary settings."_q));
		return;
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(u"Provider credentials"_q);
		const auto key = box->addRow(object_ptr<Ui::PasswordInput>(
			box,
			st::defaultInputField,
			rpl::single(u"API key"_q)));
		const auto placeholder = ContextPlaceholder(provider);
		auto context = (Ui::InputField*)(nullptr);
		if (!placeholder.isEmpty()) {
			context = box->addRow(object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				rpl::single(placeholder)));
		}
		box->setFocusCallback([=] {
			key->setFocusFast();
		});
		const auto save = [=] {
			auto keyBytes = Secrets::Value(key->getLastText().toUtf8());
			auto contextBytes = Secrets::Value(
				context ? context->getLastText().trimmed().toUtf8() : QByteArray());
			if (keyBytes.empty()
				|| (provider == Provider::kYandexCloudV2
					&& contextBytes.empty())) {
				box->showToast(u"Fill in all required credential fields."_q);
				return;
			}
			auto serialized = Translation::SerializeCredential(
				std::move(keyBytes),
				std::move(contextBytes));
			if (serialized.empty()) {
				box->showToast(u"The credential format is invalid."_q);
				return;
			}
			ShowCredentialResult(
				box,
				Secrets::Write(*slot, std::move(serialized)));
		};
		QObject::connect(
			key,
			&Ui::MaskedInputField::submitted,
			save);
		box->addButton(rpl::single(u"Save securely"_q), save);
		box->addButton(rpl::single(u"Cancel"_q), [=] {
			box->closeBox();
		});
		box->addLeftButton(rpl::single(u"Remove stored credential"_q), [=] {
			ShowCredentialResult(box, Secrets::Remove(*slot));
		});
	}));
}

void ShowProviderChoice(
		not_null<Window::SessionController*> controller) {
	auto labels = std::vector<QString>();
	labels.reserve(kProviders.size());
	for (const auto provider : kProviders) {
		labels.push_back(ProviderName(provider));
	}
	controller->show(Box([=, labels = std::move(labels)](
			not_null<Ui::GenericBox*> box) {
		SingleChoiceBox(box, {
			.title = rpl::single(u"Translation provider"_q),
			.options = labels,
			.initialSelection = ProviderIndex(
				Translation::SelectedProvider()),
			.callback = [=](int index) {
				if (index < 0 || index >= int(kProviders.size())) {
					return;
				}
				const auto selected = kProviders[index];
				if (selected == Provider::kUnknown) {
					controller->show(Ui::MakeInformBox(
						u"The saved provider id is unknown. Choose an "
						u"explicit available provider instead."_q));
					return;
				} else if (selected == Provider::kLocalCt2) {
					controller->show(Ui::MakeInformBox(
						u"Local neural translation is visible as a "
						u"feasibility-gated option. No runtime or model is "
						u"bundled yet, and NX will not fall back to cloud."_q));
					return;
				}
				const auto policy = Contracts::PolicyForTranslationProvider(
					selected);
				if (policy.isCloud() && !Secrets::IsAvailable()) {
					controller->show(Ui::MakeInformBox(
						u"This provider needs an operating-system secret "
						u"vault. It is unavailable, so NX will not select "
						u"the provider or store a plaintext key."_q));
					return;
				}
				Translation::SetSelectedProvider(selected);
			},
		});
	}));
}

} // namespace

void AddTranslationContent(Builder &builder) {
	const auto controller = builder.controller();
	if (!controller) {
		return;
	}
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({
		.id = u"nx/translation/provider"_q,
		.title = rpl::single(u"Translation"_q),
		.keywords = { u"translation"_q, u"provider"_q, u"cloud"_q },
	});
	builder.addButton({
		.id = u"nx/translation/provider/selected"_q,
		.title = rpl::single(u"Provider"_q),
		.st = &st::settingsButtonNoIcon,
		.label = Translation::SelectedProviderValue(
		) | rpl::map(ProviderName),
		.onClick = [=] {
			ShowProviderChoice(controller);
		},
		.keywords = { u"telegram"_q, u"caiyun"_q, u"lingocloud"_q,
			u"deepl"_q, u"google"_q, u"yandex"_q, u"microsoft"_q,
			u"local"_q },
	});
	auto credentialUpdates = rpl::merge(
		Translation::SelectedProviderValue() | rpl::to_empty,
		Translation::CredentialsChanged());
	builder.addButton({
		.id = u"nx/translation/provider/credential"_q,
		.title = rpl::single(u"Provider credential"_q),
		.st = &st::settingsButtonNoIcon,
		.label = std::move(credentialUpdates) | rpl::map([] {
			return CredentialStatus(Translation::SelectedProvider());
		}),
		.onClick = [=] {
			ShowCredentialBox(
				controller,
				Translation::SelectedProvider());
		},
		.keywords = { u"api"_q, u"key"_q, u"credential"_q,
			u"secret"_q },
		.shown = Translation::SelectedProviderValue() | rpl::map([](
				Provider provider) {
			return Contracts::PolicyForTranslationProvider(
				provider).isCloud();
		}),
	});
	builder.addButton({
		.id = u"nx/translation/provider/caiyun-attribution"_q,
		.title = rpl::single(
			u"Translation provided by Caiyun LingoCloud · "
			u"数据来自-彩云小译"_q),
		.st = &st::settingsOptionDisabled,
		.keywords = { u"caiyun"_q, u"lingocloud"_q,
			u"attribution"_q },
		.shown = Translation::SelectedProviderValue() | rpl::map([](
				Provider provider) {
			return provider == Provider::kCaiyunV1;
		}),
	});
	builder.addButton({
		.id = u"nx/translation/local/status"_q,
		.title = rpl::single(u"Local neural translation"_q),
		.st = &st::settingsOptionDisabled,
		.label = rpl::single(u"Feasibility gate — unavailable"_q),
		.keywords = { u"local"_q, u"offline"_q, u"ct2"_q,
			u"neural"_q },
	});
	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"Cloud translation is manual only. Before every request NX shows "
		u"the provider, fixed host and character count. Automatic translation "
		u"always uses Telegram, independently of the manual provider. Provider "
		u"failures never trigger fallback."_q));
}

} // namespace Nx::Settings
