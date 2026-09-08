#include "nx/translation/translation_settings.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_session.h"

#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtCore/QUuid>

namespace Nx::Translation {
namespace {

constexpr auto kProviderPreference = "nx-translation-provider"_cs;
constexpr auto kAutomaticProviderPreference
	= "nx-translation-automatic-provider"_cs;
constexpr auto kAutomaticConsentPreference
	= "nx-translation-automatic-cloud-consent"_cs;
constexpr auto kAutomaticGrantStorePreference
	= "nx-translation-automatic-cloud-grants"_cs;
constexpr auto kAutomaticConsentSchemaVersion = 1;
constexpr auto kTranslationCatalogSha256 = std::string_view{
	"dfb4b7bae656b700d97b434d4a748b281040b000dbf731d5716fa7a2bf0ac8a3"
};

struct AutomaticActivation {
	Contracts::TranslationProviderId provider
		= Contracts::TranslationProviderId::kUnknown;
	QString endpoint;
	QString id;
};

struct AutomaticPolicyScope {
	uint64 accountId = 0;
	uint64 peerId = 0;
	bool global = false;
};

rpl::event_stream<Contracts::TranslationProviderId> ProviderChanges;
rpl::event_stream<Contracts::TranslationProviderId>
	AutomaticSelectedProviderChanges;
rpl::event_stream<bool> AutomaticCloudEnabledChanges;
rpl::event_stream<AutomaticPolicyScope> AutomaticPolicyChanges;
rpl::event_stream<> CredentialChanges;

[[nodiscard]] QByteArray WireName(
		Contracts::TranslationProviderId provider) {
	const auto wire = Contracts::ToWireName(provider);
	return QByteArray(wire.data(), int(wire.size()));
}

[[nodiscard]] QString FromUtf8(std::string_view value) {
	return QString::fromUtf8(value.data(), int(value.size()));
}

[[nodiscard]] QString GrantKey(uint64 accountId, PeerId peerId) {
	return QString::number(accountId) + '/' + QString::number(peerId.value);
}

[[nodiscard]] std::optional<QJsonObject> ParseRecord(
		const QByteArray &serialized,
		int expectedSize) {
	if (serialized.isEmpty()) {
		return std::nullopt;
	}
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(serialized, &error);
	if (error.error != QJsonParseError::NoError
		|| !document.isObject()
		|| document.object().size() != expectedSize) {
		return std::nullopt;
	}
	return document.object();
}

[[nodiscard]] bool CommonRecordIsCurrent(
		const QJsonObject &record,
		Contracts::TranslationProviderId provider,
		const QString &endpoint) {
	return record.value(u"schemaVersion"_q).toInt(-1)
			== kAutomaticConsentSchemaVersion
		&& record.value(u"consentVersion"_q).toInt(-1)
			== Contracts::kAutomaticTranslationConsentVersion
		&& record.value(u"catalogVersion"_q).toInt(-1)
			== Contracts::kTranslationProviderContractVersion
		&& record.value(u"catalogFingerprint"_q).toString()
			== QString::fromLatin1(
				kTranslationCatalogSha256.data(),
				int(kTranslationCatalogSha256.size()))
		&& record.value(u"provider"_q).toString()
			== FromUtf8(Contracts::ToWireName(provider))
		&& record.value(u"endpoint"_q).toString() == endpoint;
}

[[nodiscard]] std::optional<AutomaticActivation> ReadActivation() {
	const auto serialized = Core::App().settings().readPref<QByteArray>(
		kAutomaticConsentPreference);
	const auto record = ParseRecord(serialized, 7);
	if (!record) {
		return std::nullopt;
	}
	const auto rawProvider = record->value(u"provider"_q).toString().toUtf8();
	const auto provider = Contracts::TranslationProviderFromWireName(
		std::string_view(rawProvider.constData(), rawProvider.size()));
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	const auto endpoint = FromUtf8(policy.fixedEndpoint);
	const auto id = record->value(u"activation"_q).toString();
	const auto uuid = QUuid(id);
	if (provider != AutomaticSelectedProvider()
		|| !policy.isCloud()
		|| endpoint.isEmpty()
		|| !CommonRecordIsCurrent(*record, provider, endpoint)
		|| uuid.isNull()
		|| uuid.toString(QUuid::WithoutBraces) != id) {
		return std::nullopt;
	}
	return AutomaticActivation{
		.provider = provider,
		.endpoint = endpoint,
		.id = id,
	};
}

[[nodiscard]] QJsonObject CommonRecord(
		Contracts::TranslationProviderId provider,
		const QString &endpoint,
		const QString &activation) {
	return {
		{ u"schemaVersion"_q, kAutomaticConsentSchemaVersion },
		{ u"consentVersion"_q,
			Contracts::kAutomaticTranslationConsentVersion },
		{ u"catalogVersion"_q,
			Contracts::kTranslationProviderContractVersion },
		{ u"catalogFingerprint"_q,
			QString::fromLatin1(
				kTranslationCatalogSha256.data(),
				int(kTranslationCatalogSha256.size())) },
		{ u"provider"_q, FromUtf8(Contracts::ToWireName(provider)) },
		{ u"endpoint"_q, endpoint },
		{ u"activation"_q, activation },
	};
}

[[nodiscard]] QJsonObject ReadGrantStore() {
	const auto serialized = Core::App().settings().readPref<QByteArray>(
		kAutomaticGrantStorePreference);
	const auto root = ParseRecord(serialized, 2);
	if (!root
		|| root->value(u"schemaVersion"_q).toInt(-1)
			!= kAutomaticConsentSchemaVersion
		|| !root->value(u"grants"_q).isObject()) {
		return {};
	}
	return root->value(u"grants"_q).toObject();
}

void WriteGrantStore(const QJsonObject &grants) {
	if (grants.isEmpty()) {
		Core::App().settings().clearPref(kAutomaticGrantStorePreference);
	} else {
		Core::App().settings().writePref<QByteArray>(
			kAutomaticGrantStorePreference,
			QJsonDocument(QJsonObject{
				{ u"schemaVersion"_q, kAutomaticConsentSchemaVersion },
				{ u"grants"_q, grants },
			}).toJson(QJsonDocument::Compact));
	}
	Core::App().saveSettings();
}

void CloseAutomaticCloudGate() {
	Core::App().settings().clearPref(kAutomaticConsentPreference);
	Core::App().settings().clearPref(kAutomaticGrantStorePreference);
	Core::App().saveSettings();
}

void FireGlobalAutomaticPolicyChange() {
	AutomaticPolicyChanges.fire({ .global = true });
}

void FireDialogAutomaticPolicyChange(
		not_null<Main::Session*> session,
		PeerId peerId) {
	AutomaticPolicyChanges.fire({
		.accountId = session->uniqueId(),
		.peerId = peerId.value,
	});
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

Contracts::TranslationProviderId AutomaticSelectedProvider() {
	const auto stored = Core::App().settings().readPref<QByteArray>(
		kAutomaticProviderPreference);
	return stored.isEmpty()
		? Contracts::TranslationProviderId::kTelegram
		: Contracts::TranslationProviderFromWireName(std::string_view(
			stored.constData(),
			stored.size()));
}

rpl::producer<Contracts::TranslationProviderId>
AutomaticSelectedProviderValue() {
	return AutomaticSelectedProviderChanges.events_starting_with(
		AutomaticSelectedProvider());
}

bool AutomaticCloudEnabled() {
	return ReadActivation().has_value();
}

rpl::producer<bool> AutomaticCloudEnabledValue() {
	return AutomaticCloudEnabledChanges.events_starting_with(
		AutomaticCloudEnabled());
}

bool EnableAutomaticCloud(Contracts::TranslationProviderId provider) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	if (!policy.isCloud() || policy.fixedEndpoint.empty()) {
		return false;
	} else if (const auto active = ReadActivation();
		active && active->provider == provider) {
		return true;
	}
	const auto old = AutomaticSelectedProvider();
	CloseAutomaticCloudGate();
	const auto endpoint = FromUtf8(policy.fixedEndpoint);
	const auto activation = QUuid::createUuid().toString(
		QUuid::WithoutBraces);
	Core::App().settings().writePref<QByteArray>(
		kAutomaticProviderPreference,
		WireName(provider));
	Core::App().settings().writePref<QByteArray>(
		kAutomaticConsentPreference,
		QJsonDocument(CommonRecord(provider, endpoint, activation)).toJson(
			QJsonDocument::Compact));
	Core::App().saveSettings();
	if (old != provider) {
		AutomaticSelectedProviderChanges.fire_copy(provider);
	}
	AutomaticCloudEnabledChanges.fire_copy(true);
	FireGlobalAutomaticPolicyChange();
	return true;
}

void UseTelegramForAutomaticTranslation() {
	const auto old = AutomaticSelectedProvider();
	const auto hadCloudData = !Core::App().settings().readPref<QByteArray>(
		kAutomaticConsentPreference).isEmpty()
		|| !Core::App().settings().readPref<QByteArray>(
			kAutomaticGrantStorePreference).isEmpty();
	CloseAutomaticCloudGate();
	Core::App().settings().writePref<QByteArray>(
		kAutomaticProviderPreference,
		WireName(Contracts::TranslationProviderId::kTelegram));
	Core::App().saveSettings();
	if (old != Contracts::TranslationProviderId::kTelegram) {
		AutomaticSelectedProviderChanges.fire_copy(
			Contracts::TranslationProviderId::kTelegram);
	}
	if (hadCloudData || old != Contracts::TranslationProviderId::kTelegram) {
		AutomaticCloudEnabledChanges.fire_copy(false);
		FireGlobalAutomaticPolicyChange();
	}
}

void InvalidateAutomaticCloudConsent(Contracts::TranslationProviderId provider) {
	if (AutomaticSelectedProvider() != provider) {
		return;
	}
	const auto hadCloudData = !Core::App().settings().readPref<QByteArray>(
		kAutomaticConsentPreference).isEmpty()
		|| !Core::App().settings().readPref<QByteArray>(
			kAutomaticGrantStorePreference).isEmpty();
	if (!hadCloudData) {
		return;
	}
	CloseAutomaticCloudGate();
	AutomaticCloudEnabledChanges.fire_copy(false);
	FireGlobalAutomaticPolicyChange();
}

std::optional<AutomaticCloudGrant> AutomaticCloudGrantFor(
		not_null<Main::Session*> session,
		PeerId peerId,
		Contracts::TranslationProviderId provider) {
	const auto active = ReadActivation();
	if (!active || active->provider != provider) {
		return std::nullopt;
	}
	const auto grants = ReadGrantStore();
	const auto value = grants.value(GrantKey(session->uniqueId(), peerId));
	if (!value.isObject()) {
		return std::nullopt;
	}
	const auto record = value.toObject();
	if (record.size() != 12
		|| !CommonRecordIsCurrent(record, provider, active->endpoint)
		|| record.value(u"activation"_q).toString() != active->id
		|| record.value(u"accountId"_q).toString()
			!= QString::number(session->uniqueId())
		|| record.value(u"peerId"_q).toString()
			!= QString::number(peerId.value)
		|| !record.value(u"explicitOptIn"_q).toBool(false)
		|| !record.value(u"consent"_q).toBool(false)
		|| !record.value(u"previewShown"_q).toBool(false)) {
		return std::nullopt;
	}
	return AutomaticCloudGrant{
		.provider = provider,
		.binding = active->id.toUtf8(),
		.explicitOptIn = true,
		.consent = true,
		.previewShown = true,
	};
}

bool GrantAutomaticCloudForDialog(
		not_null<Main::Session*> session,
		PeerId peerId,
		Contracts::TranslationProviderId provider) {
	const auto active = ReadActivation();
	if (!active || active->provider != provider) {
		return false;
	}
	auto record = CommonRecord(provider, active->endpoint, active->id);
	record.insert(u"accountId"_q, QString::number(session->uniqueId()));
	record.insert(u"peerId"_q, QString::number(peerId.value));
	record.insert(u"explicitOptIn"_q, true);
	record.insert(u"consent"_q, true);
	record.insert(u"previewShown"_q, true);
	auto grants = ReadGrantStore();
	grants.insert(GrantKey(session->uniqueId(), peerId), record);
	WriteGrantStore(grants);
	if (!AutomaticCloudGrantFor(session, peerId, provider)) {
		return false;
	}
	FireDialogAutomaticPolicyChange(session, peerId);
	return true;
}

void RevokeAutomaticCloudForDialog(
		not_null<Main::Session*> session,
		PeerId peerId) {
	auto grants = ReadGrantStore();
	const auto key = GrantKey(session->uniqueId(), peerId);
	if (!grants.contains(key)) {
		return;
	}
	grants.remove(key);
	WriteGrantStore(grants);
	FireDialogAutomaticPolicyChange(session, peerId);
}

void RevokeAutomaticCloudForAccount(uint64 accountId) {
	auto grants = ReadGrantStore();
	auto changed = false;
	for (auto i = grants.begin(); i != grants.end();) {
		const auto record = i.value().toObject();
		if (record.value(u"accountId"_q).toString()
				== QString::number(accountId)) {
			i = grants.erase(i);
			changed = true;
		} else {
			++i;
		}
	}
	if (changed) {
		WriteGrantStore(grants);
		FireGlobalAutomaticPolicyChange();
	}
}

Contracts::TranslationProviderId AutomaticProviderFor(
		not_null<Main::Session*>,
		PeerId) {
	return AutomaticSelectedProvider();
}

QByteArray AutomaticProviderCacheTag(
		not_null<Main::Session*> session,
		PeerId peerId) {
	const auto provider = AutomaticSelectedProvider();
	const auto wire = WireName(provider);
	if (provider == Contracts::TranslationProviderId::kTelegram) {
		return QByteArrayLiteral("automatic/telegram");
	}
	const auto active = ReadActivation();
	if (!active || active->provider != provider) {
		return QByteArrayLiteral("automatic/unavailable/") + wire;
	}
	return QByteArrayLiteral("automatic/cloud/")
		+ wire
		+ '/'
		+ active->id.toUtf8()
		+ (AutomaticCloudGrantFor(session, peerId, provider)
			? QByteArrayLiteral("/granted")
			: QByteArrayLiteral("/ungranted"));
}

rpl::producer<> AutomaticProviderChanges(
		not_null<Main::Session*> session,
		PeerId peerId) {
	const auto accountId = session->uniqueId();
	const auto rawPeerId = peerId.value;
	return AutomaticPolicyChanges.events(
	) | rpl::filter([=](AutomaticPolicyScope scope) {
		return scope.global
			|| (scope.accountId == accountId && scope.peerId == rawPeerId);
	}) | rpl::to_empty;
}

void NotifyCredentialsChanged(Contracts::TranslationProviderId provider) {
	InvalidateAutomaticCloudConsent(provider);
	CredentialChanges.fire({});
}

rpl::producer<> CredentialsChanged() {
	return CredentialChanges.events();
}

} // namespace Nx::Translation
