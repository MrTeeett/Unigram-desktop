#include "nx/translation/translation_settings.h"

#include "core/application.h"
#include "core/core_settings.h"

#include <QtCore/QByteArray>

namespace Nx::Translation {
namespace {

constexpr auto kProviderPreference = "nx-translation-provider"_cs;

rpl::event_stream<Contracts::TranslationProviderId> ProviderChanges;
rpl::event_stream<> CredentialChanges;

[[nodiscard]] QByteArray WireName(
		Contracts::TranslationProviderId provider) {
	const auto wire = Contracts::ToWireName(provider);
	return QByteArray(wire.data(), int(wire.size()));
}

} // namespace

Contracts::TranslationProviderId SelectedProvider() {
	const auto stored = Core::App().settings().readPref<QByteArray>(
		kProviderPreference);
	if (stored.isEmpty()) {
		return Contracts::TranslationProviderFromWireName(
			Contracts::kDefaultTranslationProvider);
	}
	return Contracts::TranslationProviderFromWireName(std::string_view(
		stored.constData(),
		stored.size()));
}

void SetSelectedProvider(Contracts::TranslationProviderId provider) {
	if (provider == Contracts::TranslationProviderId::kUnknown
		|| provider == SelectedProvider()) {
		return;
	}
	Core::App().settings().writePref<QByteArray>(
		kProviderPreference,
		WireName(provider));
	Core::App().saveSettingsDelayed();
	ProviderChanges.fire_copy(provider);
}

rpl::producer<Contracts::TranslationProviderId> SelectedProviderValue() {
	return ProviderChanges.events_starting_with(SelectedProvider());
}

void NotifyCredentialsChanged() {
	CredentialChanges.fire({});
}

rpl::producer<> CredentialsChanged() {
	return CredentialChanges.events();
}

} // namespace Nx::Translation
