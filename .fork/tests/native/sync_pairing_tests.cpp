#include "unigram/settings/server_sync_pairing_code.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <cstdio>
#include <cstdlib>

namespace {
namespace Wire = Unigram::ServerSync::Wire;
namespace Code = Unigram::ServerSync::Pairing::Code;
using Object = QJsonObject;
void Check(bool ok, const char *name) {
	if (!ok) { std::fprintf(stderr,"FAILED: %s\n",name); std::exit(1); }
}
template <typename Callback> void Reject(Callback callback, const char *name) {
	try { callback(); } catch (const Wire::InvalidData &) { return; }
	Check(false,name);
}
}

int main(int argc, char **argv) {
	const auto application = QCoreApplication(argc,argv);
	const auto account = Unigram::Sync::File::Account{123456,false};
	const auto now = qint64(1800000000);
	Check(Code::ActionFor(u"nxpair-offer1:fixture"_q, false) == Code::Action::JoinOffer,
		"new device accepts an enrolled device QR");
	Check(Code::ActionFor(u"nxpair1:fixture"_q, true) == Code::Action::ApproveRequest,
		"enrolled device approves a new device QR");
	Check(Code::ActionFor(u"nxsync1:fixture"_q, false) == Code::Action::AcceptInvitation,
		"other-account invitations remain available");
	Check(Code::ActionFor(u"nxpair-offer1:fixture"_q, true) == Code::Action::Invalid
		&& Code::ActionFor(u"nxpair1:fixture"_q, false) == Code::Action::Invalid
		&& Code::ActionFor(u"nxsync1:fixture"_q, true) == Code::Action::Invalid,
		"QR roles cannot silently replace an existing connection");
	for (const auto &code : { QString(), u"nxdevice1:fixture"_q, u"https://example.invalid"_q }) {
		Check(Code::ActionFor(code, true) == Code::Action::Invalid
			&& Code::ActionFor(code, false) == Code::Action::Invalid, "raw legacy requests and unrelated codes are rejected");
	}
	auto offer = Object{
		{u"version"_q,1}, {u"endpoint"_q,u"https://sync.example:18443"_q},
		{u"profile_id"_q,QString(32,u'a')}, {u"generation"_q,QString(32,u'b')},
		{u"request_id"_q,QString(32,u'c')}, {u"platform"_q,u"desktop"_q},
		{u"expires_at"_q,QString::number(now+300)},
		{u"reply_key"_q,QString::fromLatin1(QByteArray(32,'k').toBase64())},
	};
	Wire::Bind(offer,account);
	const auto code = Wire::Code(u"nxpair-offer1:"_q,offer);
	const auto parsed = Code::ParseOffer(code,account,now);
	Check(parsed == offer,"QR and pasted code decode to the same offer");
	Reject([&] { Code::ParseOffer(code,{654321,false},now); },"other Telegram account");
	Reject([&] { Code::ParseOffer(code,{123456,true},now); },"test environment");
	Reject([&] { Code::ParseOffer(code,account,now+300); },"expired offer");
	Reject([&] { Code::ParseOffer(code,account,now-61); },"unbounded future expiry");
	for (const auto endpoint : {u"http://sync.example"_q,u"https://user:pw@sync.example"_q,
		u"https://sync.example/path"_q,u"https://sync.example/?x=1"_q,u"https://sync.example/#x"_q}) {
		auto bad = offer; bad[u"endpoint"_q] = endpoint;
		Reject([&] { Code::ParseOffer(Wire::Code(u"nxpair-offer1:"_q,bad),account,now); },"invalid HTTPS origin");
	}
	for (const auto key : {"profile_id","generation","request_id","reply_key","platform"}) {
		auto bad = offer; bad[QLatin1String(key)] = u"invalid"_q;
		Reject([&] { Code::ParseOffer(Wire::Code(u"nxpair-offer1:"_q,bad),account,now); },"invalid offer identity/key/platform");
	}
	const auto keys = Wire::Keys(account);
	auto device = Object{{u"version"_q,1},{u"device_id"_q,keys[u"device_id"_q]},{u"public_key"_q,keys[u"device_public_key"_q]}};
	Wire::Bind(device,account);
	Code::BindTarget(device,offer);
	Code::VerifyTarget(device,offer);
	const auto request = Wire::Code(u"nxpair1:"_q,device).toUtf8();
	const auto aad = Code::OfferAad(offer);
	const auto encrypted = Wire::Crypt(offer,"reply_key",2,aad,request,true);
	Check(Wire::Crypt(offer,"reply_key",2,aad,encrypted,false) == request,"new device request encrypted for displayed offer");
	for (const auto key : {"profile_id","generation","endpoint","request_id","expires_at","user_id"}) {
		auto changed = offer;
		changed[QLatin1String(key)] = (std::string_view(key) == "expires_at") ? QString::number(now+301) : u"changed"_q;
		Reject([&] { Wire::Crypt(changed,"reply_key",2,Code::OfferAad(changed),encrypted,false); },"offer context tampering");
	}
	for (const auto key : {"profile_id","generation","endpoint"}) {
		auto changed = offer; changed[QLatin1String(key)] = u"changed"_q;
		Reject([&] { Code::VerifyTarget(device,changed); },"server/profile changed before confirmation");
		Reject([&] { Code::VerifyReply(changed,offer); },"reply from another server/profile");
	}
	auto damaged = encrypted; damaged[damaged.size()-1] ^= 1;
	Reject([&] { Wire::Crypt(offer,"reply_key",2,aad,damaged,false); },"damaged encrypted request");
	Code::VerifyReply(offer,offer);
	Check(Wire::Hash(aad).toHex() == "2b07433bc3113882d909d06f2d1cade9b046cb2676c8d6e5dcea52601146cd57","offer AAD matches the independent framing vector");
	if (argc == 2) {
		auto file = QFile(QString::fromLocal8Bit(argv[1]));
		Check(file.open(QIODevice::WriteOnly),"write interop fixture");
		const auto bytes = QJsonDocument(Object{{u"offer"_q,offer},{u"request"_q,QString::fromLatin1(request.toBase64())},{u"ciphertext"_q,QString::fromLatin1(encrypted.toBase64())}}).toJson(QJsonDocument::Compact);
		Check(file.write(bytes) == bytes.size(),"write complete interop fixture");
	}
	std::puts("sync pairing offer: PASS");
}
