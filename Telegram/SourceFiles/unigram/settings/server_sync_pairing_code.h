#pragma once

#include "unigram/settings/server_sync_wire.h"
#include <QtCore/QUrl>

namespace Unigram::ServerSync::Pairing::Code {

enum class Action { JoinOffer, ApproveRequest, AcceptInvitation, Invalid };

inline Action ActionFor(const QString &code, bool connected) {
	if (code.startsWith(u"nxpair-offer1:"_q)) return connected ? Action::Invalid : Action::JoinOffer;
	if (code.startsWith(u"nxpair1:"_q)) return connected ? Action::ApproveRequest : Action::Invalid;
	if (code.startsWith(u"nxsync1:"_q) && !connected) return Action::AcceptInvitation;
	return Action::Invalid;
}

inline QByteArray OfferAad(const QJsonObject &value) {
	using namespace std::literals;
	return Wire::Array(Sync::Client::Writer("NX-SYNC-QR-OFFER\0v1\0"sv)
		.Field(value[u"user_id"_q].toString().toStdString())
		.Flag(value[u"test"_q].toBool())
		.Field(value[u"profile_id"_q].toString().toStdString())
		.Field(value[u"generation"_q].toString().toStdString())
		.Field(value[u"endpoint"_q].toString().toStdString())
		.Field(value[u"request_id"_q].toString().toStdString())
		.Counter(Wire::Number(value,"expires_at")).Finish());
}

inline QJsonObject ParseOffer(const QString &code, Sync::File::Account account, qint64 now) {
	const auto value = Wire::DecodeCode(u"nxpair-offer1:"_q,code);
	const auto remaining = Wire::Number(value,"expires_at")-now;
	const auto url = QUrl(value[u"endpoint"_q].toString());
	if (!Wire::Account(value).matches(account)
		|| !url.isValid() || url.scheme() != u"https"_q || url.host().isEmpty()
		|| !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()
		|| (url.port(-1) != -1 && url.port() <= 0)
		|| (!url.path().isEmpty() && url.path() != u"/"_q)
		|| Wire::Raw(value,"reply_key").size() != 32 || remaining <= 0 || remaining > 360
		|| (value[u"platform"_q] != u"desktop"_q && value[u"platform"_q] != u"android"_q)) Wire::Invalid();
	for (const auto key : {"profile_id","generation","request_id"}) {
		if (!Sync::Client::ValidId(value[QLatin1String(key)].toString().toStdString())) Wire::Invalid();
	}
	return value;
}

inline void BindTarget(QJsonObject &request, const QJsonObject &offer) {
	for (const auto key : {"profile_id","generation","endpoint"}) request[u"target_"_q+QLatin1String(key)] = offer[QLatin1String(key)];
}

inline void VerifyTarget(const QJsonObject &request, const QJsonObject &config) {
	for (const auto key : {"profile_id","generation","endpoint"}) {
		if (!request[u"target_"_q+QLatin1String(key)].isString()
			|| request[u"target_"_q+QLatin1String(key)] != config[QLatin1String(key)]) Wire::Invalid();
	}
}

inline void VerifyReply(const QJsonObject &invitation, const QJsonObject &offer) {
	for (const auto key : {"profile_id","generation","endpoint"}) {
		if (invitation[QLatin1String(key)] != offer[QLatin1String(key)]) Wire::Invalid();
	}
}

} // namespace Unigram::ServerSync::Pairing::Code
