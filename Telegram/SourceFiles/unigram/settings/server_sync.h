#pragma once

#include "unigram/contracts/unigram_settings_file.h"
#include "rpl/producer.h"
#include <QtCore/QString>
#include <QtCore/QJsonObject>

namespace Main { class Session; }

namespace Unigram::ServerSync {

struct Result {
	QString message;
	QString code;
	std::optional<Sync::File::Preview> preview;
};
using Callback = Fn<void(Result)>;
void Start();
void Cancel();
[[nodiscard]] bool RecordGhost(const Sync::File::Account &account);
[[nodiscard]] bool RecordAccountField(const Sync::File::Account &account, std::string_view id);
void RecordImported(
	not_null<Main::Session*> session,
	const Sync::File::Preview &preview,
	const std::set<std::string> &approved);
void Forget(not_null<Main::Session*> session, Callback done);
[[nodiscard]] bool Enabled(not_null<Main::Session*> session);
[[nodiscard]] rpl::producer<> StateChanges();
void SetEnabled(not_null<Main::Session*> session, bool enabled, Callback done);
[[nodiscard]] bool HistoryEnabled(not_null<Main::Session*> session);
void SetHistoryEnabled(not_null<Main::Session*> session, bool enabled, Callback done);
void ClearData(not_null<Main::Session*> session, Callback done);
void PauseForServer(not_null<Main::Session*> session, QString pin, Callback done);
[[nodiscard]] QJsonObject CachedServerInfo(not_null<Main::Session*> session);
[[nodiscard]] QJsonObject Administration(not_null<Main::Session*> session);
[[nodiscard]] QJsonObject Credential(not_null<Main::Session*> session);
void RememberAdministration(not_null<Main::Session*> session, QJsonObject options, Callback done);
void ForgetAdministration(not_null<Main::Session*> session, Callback done);
void ServerInfo(not_null<Main::Session*> session, Callback done);
void ServerAccounts(not_null<Main::Session*> session, QString after, Callback done);
void InviteAccount(not_null<Main::Session*> session, Callback done);
void RevokeAccount(not_null<Main::Session*> session, QString target, Callback done);
[[nodiscard]] QJsonObject RecoveryRequest(not_null<Main::Session*> session);
[[nodiscard]] QJsonObject RecoveryBackup(not_null<Main::Session*> session, const QJsonObject &remote);
void PrepareRecovery(not_null<Main::Session*> session, QJsonObject remote, QString endpoint, Callback done);
void CompleteRecovery(not_null<Main::Session*> session, QJsonObject credential, QString pin, QString endpoint, Callback done);
void Connect(not_null<Main::Session*> session, QString code, Callback done);
void DeviceOffer(not_null<Main::Session*> session, Callback done);
void DeviceRequest(not_null<Main::Session*> session, Callback done);
void AddDevice(not_null<Main::Session*> session, QString request, Callback done);
void Ping(not_null<Main::Session*> session, Callback done);
void Synchronize(not_null<Main::Session*> session, bool review, bool publishLocal, Callback done);
void Apply(not_null<Main::Session*> session, Sync::File::Preview preview, std::set<std::string> approved, Callback done);

} // namespace Unigram::ServerSync
