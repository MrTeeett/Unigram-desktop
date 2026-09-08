#include "nx/translation/translation_provider.h"

#include "lang/translate_mtproto_provider.h"
#include "lang/translate_provider.h"
#include "nx/translation/cloud_translate_provider.h"
#include "nx/translation/translation_settings.h"

#include <utility>
#include <vector>

namespace Nx::Translation {
namespace {

using Provider = Contracts::TranslationProviderId;

class UnavailableProvider final : public Ui::TranslateProvider {
public:
	[[nodiscard]] bool supportsMessageId() const override;
	void request(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) override;

};

class RegistryProvider final : public Ui::TranslateProvider {
public:
	explicit RegistryProvider(not_null<Main::Session*> session);

	[[nodiscard]] bool supportsMessageId() const override;
	void request(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) override;
	void requestBatch(
		std::vector<Ui::TranslateProviderRequest> requests,
		const LanguageId &to,
		Fn<void(int, Ui::TranslateProviderResult)> doneOne,
		Fn<void()> doneAll) override;

private:
	[[nodiscard]] not_null<Ui::TranslateProvider*> backend(Provider provider);

	const not_null<Main::Session*> _session;
	std::vector<std::pair<
		Provider,
		std::unique_ptr<Ui::TranslateProvider>>> _backends;

};

[[nodiscard]] std::unique_ptr<Ui::TranslateProvider> CreateBackend(
		not_null<Main::Session*> session,
		Provider provider) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	if (provider == Provider::kTelegram) {
		return Ui::CreateMTProtoTranslateProvider(session);
	} else if (policy.isCloud()) {
		return CreateCloudTranslateProvider(provider);
	}
	return std::make_unique<UnavailableProvider>();
}

bool UnavailableProvider::supportsMessageId() const {
	return false;
}

void UnavailableProvider::request(
		Ui::TranslateProviderRequest,
		LanguageId,
		Fn<void(Ui::TranslateProviderResult)> done) {
	done({ .error = Ui::TranslateProviderError::Unknown });
}

RegistryProvider::RegistryProvider(not_null<Main::Session*> session)
: _session(session) {
}

bool RegistryProvider::supportsMessageId() const {
	return SelectedProvider() == Provider::kTelegram;
}

void RegistryProvider::request(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) {
	backend(SelectedProvider())->request(
		std::move(request),
		to,
		std::move(done));
}

void RegistryProvider::requestBatch(
		std::vector<Ui::TranslateProviderRequest> requests,
		const LanguageId &to,
		Fn<void(int, Ui::TranslateProviderResult)> doneOne,
		Fn<void()> doneAll) {
	backend(Provider::kTelegram)->requestBatch(
		std::move(requests),
		to,
		std::move(doneOne),
		std::move(doneAll));
}

not_null<Ui::TranslateProvider*> RegistryProvider::backend(
		Provider provider) {
	for (const auto &[registered, backend] : _backends) {
		if (registered == provider) {
			return backend.get();
		}
	}
	auto backend = CreateBackend(_session, provider);
	const auto result = not_null{ backend.get() };
	_backends.emplace_back(provider, std::move(backend));
	return result;
}

} // namespace

std::unique_ptr<Ui::TranslateProvider> CreateProvider(
		not_null<Main::Session*> session) {
	return std::make_unique<RegistryProvider>(session);
}

std::unique_ptr<Ui::TranslateProvider> CreateAutomaticProvider(
		not_null<Main::Session*> session,
		PeerId peerId,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
			automaticRequestValid) {
	const auto provider = AutomaticProviderFor(session, peerId);
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	if (provider == Provider::kTelegram) {
		return Ui::CreateMTProtoTranslateProvider(session);
	} else if (policy.isCloud()) {
		return CreateAutomaticCloudTranslateProvider(
			session,
			peerId,
			provider,
			std::move(automaticRequestValid));
	}
	return std::make_unique<UnavailableProvider>();
}

} // namespace Nx::Translation
