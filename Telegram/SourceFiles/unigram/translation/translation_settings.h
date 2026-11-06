#pragma once
#include "data/data_peer_id.h"
#include "unigram/contracts/unigram_nagram_translation.h"
#include <QtCore/QJsonValue>
namespace Main { class Session; }
namespace Unigram::Translation {
using Provider = Donor::Provider;
[[nodiscard]] QJsonValue Option(const QString &key);
void PrepareProviderSecrets(Provider provider, Fn<void()> done);
bool SetOption(const QString &key, const QJsonValue &value, bool notify = true);
[[nodiscard]] std::optional<QJsonObject> TransferSecrets();
void NotifySettingsImport();
[[nodiscard]] rpl::producer<> Changes();
[[nodiscard]] rpl::producer<QString> LocalChanges();
[[nodiscard]] uint64 Revision();
struct Cancellation { uint64 accountId = 0; uint64 peerId = 0; };
[[nodiscard]] rpl::producer<Cancellation> Cancellations();
[[nodiscard]] uint64 ScopeRevision(not_null<Main::Session*> session, uint64 peerId);
[[nodiscard]] QString String(const QString &key);
[[nodiscard]] QString ProviderName(Provider provider);
[[nodiscard]] bool IsCloudProvider(Provider provider);
[[nodiscard]] Provider SelectedProvider();
void SetSelectedProvider(Provider provider);
[[nodiscard]] rpl::producer<Provider> SelectedProviderValue();
[[nodiscard]] Provider ArticleProvider();
[[nodiscard]] QJsonObject AiPreset();
[[nodiscard]] QString AiKey();
[[nodiscard]] QString AiModel();
[[nodiscard]] QString AiUrl();
[[nodiscard]] bool AiAvailable();
[[nodiscard]] bool IsAutomaticTranslationAvailable(not_null<Main::Session*> session, PeerId peerId, Provider provider);
void CancelDialogTranslation(not_null<Main::Session*> session, PeerId peerId);
void CancelAccountTranslation(uint64 accountId);
[[nodiscard]] Provider AutomaticProviderFor(not_null<Main::Session*> session, PeerId peerId);
[[nodiscard]] QByteArray AutomaticProviderCacheTag(not_null<Main::Session*> session, PeerId peerId);
[[nodiscard]] rpl::producer<> AutomaticProviderChanges(not_null<Main::Session*> session, PeerId peerId);
} // namespace Unigram::Translation
