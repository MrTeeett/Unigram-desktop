#pragma once

#include "unigram/settings/server_sync.h"
#include "base/weak_ptr.h"
#include <QtCore/QObject>
#include <QtCore/QJsonObject>
#include <QtCore/QTimer>
#include <memory>

namespace MTP { class Sender; }

namespace Unigram::ServerSync::Pairing {

[[nodiscard]] QJsonObject Parse(not_null<Main::Session*> session, const QString &code);
void Approve(not_null<Main::Session*> session, QString code, Callback done);
void RestoreCleanup(not_null<Main::Session*> session);

class Waiting final : public QObject {
public:
	Waiting(not_null<Main::Session*> session, QObject *parent);
	~Waiting();
	void start(Fn<void(QString)> ready, Callback done);
	void offer(Fn<void(QString)> ready, Callback done);
	void join(QString code, Fn<void()> sent, Callback done);
	void stop();

private:
	void listen();
	void fetch();
	void accept(MsgId id, const QString &message);
	void finish(Result result);
	base::weak_ptr<Main::Session> _session;
	std::unique_ptr<MTP::Sender> _api;
	QJsonObject _request;
	QJsonObject _offer;
	bool _offering = false;
	QTimer _expiry;
	rpl::lifetime _lifetime;
	Callback _done;
	crl::time _deadline = 0;
	mtpRequestId _historyRequest = 0;
	bool _stopped = false;
	bool _joining = false;
};

} // namespace Unigram::ServerSync::Pairing
