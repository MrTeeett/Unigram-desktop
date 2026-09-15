#include "nx/translation/translation_settings.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/lang_instance.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "nx/secrets/secret_store.h"
#include <QtCore/QJsonArray>
#include <QtCore/QtEndian>
#include <map>
namespace Nx::Translation {
namespace {
constexpr auto kSettings = "nx-nagram-translation"_cs;
rpl::event_stream<> Changed;
rpl::event_stream<Cancellation> Cancelled;
std::map<std::pair<uint64, uint64>, uint64> ScopeGenerations;
uint64 Generation = 0;
std::optional<QJsonObject> SecretValues;
Secrets::Status SecretStatus = Secrets::Status::Missing;
QJsonObject ReadSettings() {
	return QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(kSettings)).object();
}
bool Secret(const QString &key) {
	return Donor::Catalog()[u"settings"_q].toObject()[key].toObject()[u"secret"_q].toBool();
}
QJsonObject ReadSecrets() {
	if (SecretValues) return *SecretValues;
	const auto result = Secrets::Read(Secrets::Slot::NagramTranslation);
	SecretStatus = result.status;
	if (result.status != Secrets::Status::Success && result.status != Secrets::Status::Missing) return {};
	const auto document = QJsonDocument::fromJson(result.value.bytes());
	if (result.status == Secrets::Status::Success && !document.isObject()) {
		SecretStatus = Secrets::Status::InvalidValue;
		return {};
	}
	auto values = document.object();
	// Read the old NXC1 record without removing it. Migration is committed only
	// after the new vault item has been saved successfully.
	if (!values[u"migrated"_q].toBool()) {
		for (const auto &[slot, key] : { std::pair{ Secrets::Slot::DeepL, u"DeepLTranslateKey"_q },
				std::pair{ Secrets::Slot::GoogleCloud, u"GoogleCloudTransKey"_q } }) {
			if (values.contains(key)) continue;
			const auto old = Secrets::Read(slot);
			const auto &bytes = old.value.bytes();
			if (old.status != Secrets::Status::Success || bytes.size() < 12 || !bytes.startsWith("NXC1")) continue;
			const auto length = qFromBigEndian<quint32>(bytes.constData() + 4);
			const auto context = qFromBigEndian<quint32>(bytes.constData() + 8);
			if (length == 0 || length > 2048 || context > 256 || bytes.size() != 12 + length + context) continue;
			values.insert(key, QString::fromUtf8(bytes.constData() + 12, length));
		}
		values.insert(u"migrated"_q, true);
		if (Secrets::Write(Secrets::Slot::NagramTranslation, Secrets::Value(QJsonDocument(values).toJson(QJsonDocument::Compact))) != Secrets::Status::Success) return values;
	}
	SecretValues = values;
	return values;
}
} // namespace
QJsonValue Option(const QString &key) {
	const auto values = Secret(key) ? ReadSecrets() : ReadSettings();
	return values.contains(key) ? values[key]
		: Donor::Catalog()[u"settings"_q].toObject()[key].toObject()[u"default"_q];
}
bool SetOption(const QString &key, const QJsonValue &value) {
	if (Secret(key)) {
		auto values = ReadSecrets();
		if (SecretStatus != Secrets::Status::Success && SecretStatus != Secrets::Status::Missing) return false;
		values.insert(key, value);
		if (Secrets::Write(Secrets::Slot::NagramTranslation,
				Secrets::Value(QJsonDocument(values).toJson(QJsonDocument::Compact))) != Secrets::Status::Success) return false;
		SecretValues = values;
		SecretStatus = Secrets::Status::Success;
	} else {
		auto values = ReadSettings();
		values.insert(key, value);
		Core::App().settings().writePref<QByteArray>(kSettings, QJsonDocument(values).toJson(QJsonDocument::Compact));
	}
	if (key == u"showTranslate"_q) Core::App().settings().setTranslateButtonEnabled(value.toBool());
	if (key == u"TelegramUIAutoTranslate"_q) Core::App().settings().setTranslateChatEnabled(value.toBool());
	Core::App().saveSettingsDelayed();
	++Generation;
	Changed.fire({});
	return true;
}
rpl::producer<> Changes() { return Changed.events(); }
uint64 Revision() { return Generation; }
QString String(const QString &key) {
	if (key == u"Cancel"_q) return tr::lng_cancel(tr::now);
	if (key == u"Save"_q) return tr::lng_settings_save(tr::now);
	if (key == u"Search"_q) return tr::lng_dlg_filter(tr::now);
	if (key == u"Loading"_q) return tr::lng_contacts_loading(tr::now);
	if (key == u"TranslateTo"_q) return tr::lng_translate_menu_to(tr::now);
	if (key == u"DoNotTranslate"_q) return tr::lng_translate_settings_choose(tr::now);
	if (key == u"ShowMore"_q) return tr::lng_stories_show_more(tr::now);

	const auto strings = Donor::Catalog()[u"strings"_q].toObject();
	const auto language = Lang::GetInstance().id();
	auto translated = strings[language].toObject()[key].toString();
	if (translated.isEmpty()) {
		for (auto i = strings.begin(); i != strings.end(); ++i) {
			if (i.key().section('-', 0, 0) == language.section('-', 0, 0)) {
				translated = i.value().toObject()[key].toString();
				if (!translated.isEmpty()) break;
			}
		}
	}
	return translated.isEmpty() ? strings[u"en"_q].toObject()[key].toString(key) : translated;
}
QString ProviderName(Provider provider) {
	for (const auto &value : Donor::Catalog()[u"providers"_q].toArray()) {
		const auto row = value.toObject();
		if (row[u"id"_q].toInt() == int(provider)) return String(row[u"label"_q].toString());
	}
	return {};
}
bool IsCloudProvider(Provider provider) { return provider != Provider::kTelegram; }
Provider SelectedProvider() {
	const auto id = Option(u"translationProvider"_q).toInt(1);
	for (const auto &row : Donor::Catalog()[u"providers"_q].toArray()) {
		if (row.toObject()[u"id"_q].toInt() == id) return Provider(id);
	}
	return Provider::kGoogle;
}
void SetSelectedProvider(Provider provider) { SetOption(u"translationProvider"_q, int(provider)); }
rpl::producer<Provider> SelectedProviderValue() {
	return rpl::single(SelectedProvider()) | rpl::then(Changes() | rpl::map([] { return SelectedProvider(); }));
}
Provider ArticleProvider() {
	const auto result = Option(u"EnableSeparateArticleTranslator"_q).toBool()
		? Provider(Option(u"ArticleTranslationProvider"_q).toInt(1)) : SelectedProvider();
	return result == Provider::kAI ? Provider::kGoogle : result;
}
QJsonObject AiPreset() {
	const auto presets = Donor::Catalog()[u"presets"_q].toArray();
	return presets.at(std::clamp(Option(u"LlmProviderPreset"_q).toInt(), 0, int(presets.size()) - 1)).toObject();
}
QString AiKey() { return Option(AiPreset()[u"key"_q].toString()).toString().trimmed(); }
QString AiModel() {
	const auto preset = AiPreset();
	const auto saved = Option(preset[u"modelKey"_q].toString()).toString().trimmed();
	return saved.isEmpty() ? preset[u"model"_q].toString() : saved;
}
QString AiUrl() {
	const auto preset = AiPreset();
	const auto saved = Option(u"LlmApiUrl"_q).toString().trimmed();
	return preset[u"id"_q].toInt() == 0 && !saved.isEmpty() ? saved : preset[u"url"_q].toString();
}
bool AiAvailable() { return !AiKey().isEmpty() && !AiModel().isEmpty() && !AiUrl().isEmpty(); }
bool IsAutomaticTranslationAvailable(not_null<Main::Session*>, PeerId, Provider provider) {
	return Option(u"TelegramUIAutoTranslate"_q).toBool(true)
		&& (provider != Provider::kAI || AiAvailable());
}
rpl::producer<Cancellation> Cancellations() { return Cancelled.events(); }
uint64 ScopeRevision(not_null<Main::Session*> session, uint64 peerId) {
	return ScopeGenerations[{ session->uniqueId(), 0 }]
		+ ScopeGenerations[{ session->uniqueId(), peerId }];
}
void CancelDialogTranslation(not_null<Main::Session*> session, PeerId peerId) {
	++ScopeGenerations[{ session->uniqueId(), peerId.value }];
	Cancelled.fire({ session->uniqueId(), peerId.value });
}
void CancelAccountTranslation(uint64 accountId) {
	++ScopeGenerations[{ accountId, 0 }];
	Cancelled.fire({ accountId, 0 });
}
Provider AutomaticProviderFor(not_null<Main::Session*>, PeerId) {
	return SelectedProvider();
}
QByteArray AutomaticProviderCacheTag(not_null<Main::Session*> session, PeerId peerId) {
	return QByteArray::number(session->uniqueId()) + '/' + QByteArray::number(peerId.value)
		+ '/' + QByteArray::number(int(AutomaticProviderFor(session, peerId))) + '/' + QByteArray::number(Revision())
		+ '/' + QByteArray::number(ScopeRevision(session, peerId.value));
}
rpl::producer<> AutomaticProviderChanges(not_null<Main::Session*> session, PeerId peerId) {
	return rpl::merge(Changes(), Cancellations()
		| rpl::filter([=](Cancellation event) {
			return event.accountId == session->uniqueId()
				&& (!event.peerId || event.peerId == peerId.value);
		}) | rpl::to_empty);
}
} // namespace Nx::Translation
