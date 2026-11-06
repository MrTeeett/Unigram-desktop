#include "unigram/settings/server_sync_pairing.h"

#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/server_sync_pairing_code.h"
#include "unigram/settings/settings_transfer.h"
#include "apiwrap.h"
#include "api/api_updates.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_changes.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "storage/localstorage.h"
#include "base/random.h"
#include "base/timer.h"
#include "crl/crl_on_main.h"
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <chrono>

namespace Unigram::ServerSync::Pairing {
namespace {

using Object = QJsonObject;
using namespace std::literals;
constexpr auto kLifetime = 300000;
const auto kRequest = u"nxpair1:"_q;
const auto kReply = u"nxpair-reply1:"_q;

QByteArray Aad(const Object &value) {
	return Wire::Array(Sync::Client::Writer("NX-SYNC-QR\0v1\0"sv)
		.Field(value[u"user_id"_q].toString().toStdString()).Flag(value[u"test"_q].toBool())
		.Field(value[u"device_id"_q].toString().toStdString()).Field(Wire::Vector(Wire::Raw(value,"public_key")))
		.Field(value[u"request_id"_q].toString().toStdString()).Counter(Wire::Number(value,"expires_at")).Finish());
}

std::string CleanupKey(Main::Session *session) {
	return "nx-sync-pairing-cleanup-" + Wire::Scope(SettingsTransfer::Account(session)).toStdString();
}
Object Cleanup(Main::Session *session) {
	return QJsonDocument::fromJson(Core::App().settings().readPref<QByteArray>(CleanupKey(session))).object();
}
bool SaveCleanup(Main::Session *session, const Object &value) {
	Core::App().settings().writePref<QByteArray>(CleanupKey(session),QJsonDocument(value).toJson(QJsonDocument::Compact));
	return Local::writeSettingsForImport();
}
void Delete(not_null<Main::Session*> session, MsgId id, Fn<void()> done = {}) {
	session->api().request(MTPmessages_DeleteMessages(
		MTP_flags(MTPmessages_DeleteMessages::Flag::f_revoke),MTP_vector<MTPint>({MTP_int(id)})
	)).done([=](const MTPmessages_AffectedMessages &) {
		if (const auto item = session->data().message(session->userPeerId(),id)) item->destroy();
		if (done) done();
	}).send();
}
void ScheduleDelete(not_null<Main::Session*> session, MsgId id, qint64 expires) {
	const auto delay = std::clamp<qint64>(expires*1000-QDateTime::currentMSecsSinceEpoch(),0,kLifetime);
	const auto timer = session->lifetime().make_state<base::Timer>(crl::guard(session,[=] {
		Delete(session,id,[=] {
			auto value = Cleanup(session); value.remove(QString::number(id.bare)); SaveCleanup(session,value);
		});
	}));
	timer->callOnce(delay);
}
void Remember(not_null<Main::Session*> session, MsgId id) {
	const auto expires = QDateTime::currentSecsSinceEpoch()+kLifetime/1000;
	auto value = Cleanup(session); value[QString::number(id.bare)] = QString::number(expires);
	if (SaveCleanup(session,value)) ScheduleDelete(session,id,expires);
	else Delete(session,id);
}

void Send(not_null<Main::Session*> session, const QString &text, Callback done) {
	const auto random = base::RandomValue<int64>();
	using Flag = MTPmessages_SendMessage::Flag;
	session->api().request(MTPmessages_SendMessage(
		MTP_flags(Flag::f_silent | Flag::f_no_webpage),MTP_inputPeerSelf(),MTPInputReplyTo(),
		MTP_string(text),MTP_long(random),MTPReplyMarkup(),MTP_vector<MTPMessageEntity>(),
		MTP_int(0),MTP_int(0),MTPInputPeer(),MTPInputQuickReplyShortcut(),MTP_long(0),MTP_long(0),MTPSuggestedPost(),MTPInputRichMessage()
	)).done([=](const MTPUpdates &updates) {
		auto id = MsgId();
		updates.match([&](const MTPDupdateShortSentMessage &data) { id = data.vid().v; },[&](const auto &data) {
			if constexpr (requires { data.vupdates(); }) for (const auto &update : data.vupdates().v) {
				update.match([&](const MTPDupdateMessageID &data) { if (data.vrandom_id().v == random) id = data.vid().v; },
					[&](const MTPDupdateNewMessage &data) { if (data.vmessage().type() == mtpc_message && qs(data.vmessage().c_message().vmessage()) == text) id = data.vmessage().c_message().vid().v; },[](const auto &) { });
			}
		});
		if (id > 0) Remember(session,id);
		session->updates().applyUpdates(updates);
		done({u"pairing_sent"_q});
	}).fail([=] { done({u"pairing_delivery_failed"_q}); }).send();
}

} // namespace

Object Parse(not_null<Main::Session*> session, const QString &code) {
	const auto value = Wire::DecodeCode(kRequest,code);
	const auto remaining = Wire::Number(value,"expires_at")-QDateTime::currentSecsSinceEpoch();
	if (!Wire::Account(value).matches(SettingsTransfer::Account(session))
		|| !Sync::Client::ValidId(value[u"device_id"_q].toString().toStdString())
		|| !Sync::Client::ValidId(value[u"request_id"_q].toString().toStdString())
		|| Wire::Raw(value,"public_key").size() != 32 || Wire::Raw(value,"reply_key").size() != 32
		|| remaining <= 0 || remaining > 360
		|| (value[u"platform"_q] != u"desktop"_q && value[u"platform"_q] != u"android"_q)) Wire::Invalid();
	return value;
}

void Approve(not_null<Main::Session*> session, QString code, Callback done) {
	try {
		const auto value = Parse(session,code);
		AddDevice(session,Wire::Code(u"nxdevice1:"_q,value),crl::guard(session,[=](Result result) {
			if (result.code.isEmpty()) { done(std::move(result)); return; }
			try {
				const auto fresh = Parse(session,code);
				const auto encrypted = Wire::Crypt(fresh,"reply_key",2,Aad(fresh),result.code.toUtf8(),true);
				const auto text = kReply+value[u"request_id"_q].toString()+u":"_q+QString::fromLatin1(encrypted.toBase64());
				Send(session,text,done);
			} catch (...) { done({u"pairing_expired"_q}); }
		}));
	} catch (...) { done({u"pairing_invalid"_q}); }
}

void RestoreCleanup(not_null<Main::Session*> session) {
	const auto value = Cleanup(session);
	for (auto i = value.begin(); i != value.end(); ++i) {
		bool valid = false;
		const auto id = i.key().toInt(&valid);
		const auto expires = i.value().toString().toLongLong();
		if (valid && id > 0) ScheduleDelete(session,id,expires);
	}
}

Waiting::Waiting(not_null<Main::Session*> session, QObject *parent)
: QObject(parent), _session(base::make_weak(session)), _api(std::make_unique<MTP::Sender>(&session->mtp())) {
	_expiry.setSingleShot(true);
	QObject::connect(&_expiry,&QTimer::timeout,this,[=] { finish({u"pairing_expired"_q}); });
	const auto guard = QPointer(this);
	session->lifetime().add([=] { if (guard) guard->stop(); });
}
Waiting::~Waiting() { stop(); }

void Waiting::start(Fn<void(QString)> ready, Callback done) {
	_done = std::move(done);
	const auto session = _session.get(); if (!session || _stopped) return;
	DeviceRequest(session,crl::guard(this,[=](Result result) {
		if (_stopped) return;
		if (result.code.isEmpty()) { finish(std::move(result)); return; }
		try {
			_request = Wire::DecodeCode(u"nxdevice1:"_q,result.code);
			_request[u"request_id"_q] = Wire::RandomId();
			_request[u"reply_key"_q] = QString::fromLatin1(Wire::Random(32).toBase64());
			_request[u"expires_at"_q] = QString::number(QDateTime::currentSecsSinceEpoch()+kLifetime/1000);
			_request[u"platform"_q] = u"desktop"_q;
			listen();
			ready(Wire::Code(kRequest,_request)); fetch();
		} catch (...) { finish({u"unavailable"_q}); }
	}));
}

void Waiting::listen() {
	const auto session = _session.get();
	_deadline = crl::now()+kLifetime; _expiry.start(kLifetime);
	session->changes().messageUpdates(Data::MessageUpdate::Flag::NewAdded | Data::MessageUpdate::Flag::NewMaybeAdded)
		| rpl::on_next([=](const Data::MessageUpdate &update) {
			if (update.item->history()->peer->isSelf()) accept(update.item->id,update.item->originalText().text);
		},_lifetime);
}

void Waiting::offer(Fn<void(QString)> ready, Callback done) {
	_done = std::move(done); _offering = true;
	const auto session = _session.get(); if (!session || _stopped) return;
	DeviceOffer(session,crl::guard(this,[=](Result result) {
		if (_stopped) return;
		if (result.code.isEmpty()) { finish(std::move(result)); return; }
		try {
			_request = Wire::DecodeCode(u"nxpair-offer1:"_q,result.code);
			_request[u"request_id"_q] = Wire::RandomId();
			_request[u"reply_key"_q] = QString::fromLatin1(Wire::Random(32).toBase64());
			_request[u"expires_at"_q] = QString::number(QDateTime::currentSecsSinceEpoch()+kLifetime/1000);
			_request[u"platform"_q] = u"desktop"_q;
			listen(); ready(Wire::Code(u"nxpair-offer1:"_q,_request)); fetch();
		} catch (...) { finish({u"unavailable"_q}); }
	}));
}

void Waiting::join(QString code, Fn<void()> sent, Callback done) {
	if (_stopped || !_session.get()) { done({u"paused"_q}); return; }
	try {
		_offer = Code::ParseOffer(code,SettingsTransfer::Account(_session.get()),QDateTime::currentSecsSinceEpoch());
	} catch (...) { done({u"pairing_invalid"_q}); return; }
	start(crl::guard(this,[=](QString) {
		try {
			const auto offer = Code::ParseOffer(code,SettingsTransfer::Account(_session.get()),QDateTime::currentSecsSinceEpoch());
			Code::BindTarget(_request,offer);
			const auto encrypted = Wire::Crypt(offer,"reply_key",2,Code::OfferAad(offer),Wire::Code(kRequest,_request).toUtf8(),true);
			Send(_session.get(),u"nxpair-request1:"_q+offer[u"request_id"_q].toString()+u":"_q+QString::fromLatin1(encrypted.toBase64()),
				crl::guard(this,[=](Result result) {
					if (_stopped) return;
					if (result.message != u"pairing_sent"_q) finish(std::move(result));
					else sent();
				}));
		} catch (...) { finish({u"pairing_invalid"_q}); }
	}),std::move(done));
}

void Waiting::fetch() {
	if (_stopped || _joining || _historyRequest || !_session.get()) return;
	const auto guard = QPointer(this);
	_historyRequest = _api->request(MTPmessages_GetHistory(
		MTP_inputPeerSelf(),MTP_int(0),MTP_int(0),MTP_int(0),MTP_int(16),MTP_int(0),MTP_int(0),MTP_long(0)
	)).done([=](const MTPmessages_Messages &result) {
		_historyRequest = 0;
		result.match([](const MTPDmessages_messagesNotModified &) { },[&](const auto &data) {
			for (const auto &message : data.vmessages().v) message.match([&](const MTPDmessage &data) {
				if (!guard || guard->_stopped || guard->_joining) return;
				const auto session = guard->_session.get();
				if (session && peerFromMTP(data.vpeer_id()) == session->userPeerId()) guard->accept(data.vid().v,qs(data.vmessage()));
			},[](const auto &) { });
		});
	}).fail([=] { _historyRequest = 0; }).send();
}

void Waiting::accept(MsgId id, const QString &message) {
	if (_stopped || _joining || !_session.get() || id <= 0 || message.size() > 4096) return;
	const auto prefix = (_offering ? u"nxpair-request1:"_q : kReply)+_request[u"request_id"_q].toString()+u":"_q;
	if (!message.startsWith(prefix)) return;
	if (crl::now() >= _deadline) { finish({u"pairing_expired"_q}); return; }
	try {
		const auto bytes = message.mid(prefix.size()).toLatin1();
		const auto encrypted = QByteArray::fromBase64(bytes,QByteArray::AbortOnBase64DecodingErrors);
		if (encrypted.toBase64() != bytes) Wire::Invalid();
		auto plain = Wire::Crypt(_request,"reply_key",2,_offering ? Code::OfferAad(_request) : Aad(_request),encrypted,false);
		const auto code = QString::fromUtf8(plain); Wire::Wipe(plain);
		if (_offering) {
			const auto offer = Code::ParseOffer(Wire::Code(u"nxpair-offer1:"_q,_request),SettingsTransfer::Account(_session.get()),QDateTime::currentSecsSinceEpoch());
			const auto request = Parse(_session.get(),code);
			Code::VerifyTarget(request,offer);
			Delete(_session.get(),id);
			finish({u"pairing_request"_q,code}); return;
		}
		const auto invitation = Wire::DecodeCode(u"nxsync1:"_q,code);
		if (invitation[u"kind"_q] != u"join"_q || invitation[u"device_id"_q] != _request[u"device_id"_q]) Wire::Invalid();
		if (!_offer.isEmpty()) Code::VerifyReply(invitation,_offer);
		_joining = true;
		Delete(_session.get(),id);
		Connect(_session.get(),code,crl::guard(this,[=](Result result) { finish(std::move(result)); }));
	} catch (...) { }
}

void Waiting::finish(Result result) {
	if (_stopped) return;
	_joining = false; stop(); auto done = std::move(_done); if (done) done(std::move(result));
}
void Waiting::stop() {
	if (_stopped) return;
	_stopped = true;
	if (_joining) Cancel();
	_expiry.stop(); _lifetime.destroy(); _api.reset(); _historyRequest = 0;
	_request.remove(u"reply_key"_q); _request = {}; _offer = {};
}

} // namespace Unigram::ServerSync::Pairing
