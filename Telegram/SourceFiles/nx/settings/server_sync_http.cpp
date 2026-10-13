#include "nx/settings/server_sync_http.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "nx/network_gateway.h"
#include "nx/settings/server_sync_wire.h"
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtNetwork/QSslCertificate>
#include <QtNetwork/QSslConfiguration>
#include <QtNetwork/QSslError>
#include <openssl/x509.h>

namespace Nx::ServerSync {
namespace {

bool Pinned(QNetworkReply *reply, const QString &pin) {
	const auto certificate = reply->sslConfiguration().peerCertificate();
	const auto now = QDateTime::currentDateTimeUtc();
	if (certificate.isNull() || now < certificate.effectiveDate() || now >= certificate.expiryDate()) return false;
	const auto der = certificate.toDer();
	const auto begin = reinterpret_cast<const unsigned char*>(der.constData());
	auto cursor = begin;
	const auto parsed = d2i_X509(nullptr,&cursor,der.size());
	if (!parsed) return false;
	const auto publicKey = X509_get_X509_PUBKEY(parsed);
	const auto length = publicKey ? i2d_X509_PUBKEY(publicKey,nullptr) : 0;
	auto encoded = QByteArray(std::max(length,0),'\0');
	auto output = reinterpret_cast<unsigned char*>(encoded.data());
	const auto written = length > 0 ? i2d_X509_PUBKEY(publicKey,&output) : 0;
	X509_free(parsed);
	return written == length && length > 0 && cursor == begin+der.size() && QString::fromLatin1(Wire::Hash(encoded).toHex()) == pin;
}

} // namespace

Http::Http(QJsonObject config, QObject *parent) : QObject(parent), _config(std::move(config)) { }
Http::~Http() { cancel(); }
bool Http::ValidOrigin(const QUrl &url) {
	return url.isValid() && url.scheme() == u"https"_q && !url.host().isEmpty() && url.userInfo().isEmpty()
		&& (url.path().isEmpty() || url.path() == u"/"_q) && !url.hasQuery() && !url.hasFragment() && (url.port(-1) == -1 || url.port() > 0);
}
bool Http::route(const QUrl &url) {
	const auto &settings = Core::App().settings().proxy();
	auto proxy = QNetworkProxy(QNetworkProxy::NoProxy);
	if (settings.isSystem()) {
		const auto proxies = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
		if (proxies.empty()) return false;
		proxy = proxies.front();
	} else if (settings.isEnabled()) {
		const auto selected = settings.selected();
		using Type = MTP::ProxyData::Type;
		if (selected.type != Type::Socks5 && selected.type != Type::Http) return false;
		proxy = MTP::ToNetworkProxy(selected);
	} else if (!settings.isDisabled()) return false;
	if (proxy.type() != QNetworkProxy::Socks5Proxy && proxy.type() != QNetworkProxy::HttpProxy && proxy.type() != QNetworkProxy::NoProxy) return false;
	auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kSyncServer);
	policy.enabled = policy.explicitOptIn = policy.consent = policy.integrityVerified = true;
	policy.endpointClass = "configured_sync"; policy.route = proxy.type() == QNetworkProxy::NoProxy ? "direct" : "proxy";
	if (NetworkGateway::EvaluateAttempt(policy).decision != Contracts::NetworkDecision::kAllow) return false;
	_network.setProxy(proxy); return true;
}
void Http::cancel() {
	for (const auto reply : _network.findChildren<QNetworkReply*>()) {
		QObject::disconnect(reply,nullptr,this,nullptr); reply->abort(); reply->deleteLater();
	}
}
void Http::watch(QString path, Fn<void()> changed, Fn<void(int)> closed) {
	auto url = QUrl(_config[u"endpoint"_q].toString());
	const auto pin = _config[u"pin"_q].toString();
	if (!ValidOrigin(url) || !QRegularExpression(u"^[0-9a-f]{64}$"_q).match(pin).hasMatch() || !route(url)) {
		QTimer::singleShot(0,this,[closed = std::move(closed)] { closed(0); }); return;
	}
	url.setPath(path);
	auto request = QNetworkRequest(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
	request.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
	request.setRawHeader("Accept","text/event-stream");
	request.setRawHeader("Authorization","Bearer "+_config[u"token"_q].toString().toLatin1());
	request.setRawHeader("X-NX-Generation",_config[u"generation"_q].toString().toLatin1());
	auto tls = QSslConfiguration::defaultConfiguration(); tls.setProtocol(QSsl::TlsV1_2OrLater); request.setSslConfiguration(tls);
	const auto reply = _network.get(request); reply->setReadBufferSize(8192);
	const auto timeout = new QTimer(reply); timeout->setSingleShot(true); timeout->start(65000);
	QObject::connect(timeout,&QTimer::timeout,this,[=] { reply->abort(); });
	QObject::connect(reply,&QNetworkReply::encrypted,this,[=] { if (!Pinned(reply,pin)) reply->abort(); });
	QObject::connect(reply,&QNetworkReply::sslErrors,this,[=](const QList<QSslError> &errors) {
		if (!Pinned(reply,pin)) { reply->abort(); return; }
		for (const auto &error : errors) if (error.error() != QSslError::SelfSignedCertificate
			&& error.error() != QSslError::SelfSignedCertificateInChain && error.error() != QSslError::CertificateUntrusted
			&& error.error() != QSslError::UnableToGetLocalIssuerCertificate && error.error() != QSslError::UnableToVerifyFirstCertificate) { reply->abort(); return; }
		reply->ignoreSslErrors(errors);
	});
	struct Frame { QByteArray line; bool event = false; bool data = false; };
	const auto frame = std::make_shared<Frame>();
	QObject::connect(reply,&QIODevice::readyRead,this,[=] {
		if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200
			|| reply->rawHeader("Content-Type") != "text/event-stream" || !Pinned(reply,pin)) { reply->abort(); return; }
		timeout->start(65000);
		const auto bytes = reply->readAll();
		for (const auto value : bytes) {
			if (value == '\n') {
				const auto line = std::exchange(frame->line,QByteArray());
				if (line.isEmpty()) { if (frame->event && frame->data) changed(); frame->event = frame->data = false; }
				else if (line == "event: changed") frame->event = true;
				else if (line.startsWith("data: ")) {
					const auto etag = QJsonDocument::fromJson(line.mid(6)).object()[u"etag"_q].toString();
					if (etag.size() != 66 || !etag.startsWith(u'"') || !etag.endsWith(u'"')
						|| !QRegularExpression(u"^[0-9a-f]{64}$"_q).match(etag.mid(1,64)).hasMatch()) { reply->abort(); return; }
					frame->data = true;
				} else if (!line.startsWith(':')) { reply->abort(); return; }
			} else if (frame->line.size() >= 1024) { reply->abort(); return; }
			else frame->line.append(value);
		}
	});
	QObject::connect(reply,&QNetworkReply::finished,this,[=, closed = std::move(closed)] {
		const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); reply->deleteLater(); closed(status);
	});
}

void Http::request(QByteArray method, QString path, QJsonObject body, QByteArray etag, Fn<void(Reply)> done) {
	const auto origin = QUrl(_config[u"endpoint"_q].toString());
	const auto pin = _config[u"pin"_q].toString();
	if (!ValidOrigin(origin) || !QRegularExpression(u"^[0-9a-f]{64}$"_q).match(pin).hasMatch()
		|| !path.startsWith(u"/"_q) || path.startsWith(u"//"_q) || !route(origin)) {
		QTimer::singleShot(0,this,[done = std::move(done)] { done({ .error = u"unavailable"_q }); }); return;
	}
	auto url = origin; url.setPath(path);
	auto request = QNetworkRequest(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
	request.setAttribute(QNetworkRequest::Http2AllowedAttribute,false);
	request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::AlwaysNetwork);
	request.setTransferTimeout(10000);
	request.setRawHeader("Content-Type","application/json");
	if (path.startsWith(u"/v1/profiles/"_q)) {
		request.setRawHeader("Authorization","Bearer "+_config[u"token"_q].toString().toLatin1());
		request.setRawHeader("X-NX-Generation",_config[u"generation"_q].toString().toLatin1());
	}
	if (!etag.isEmpty()) request.setRawHeader("If-None-Match",etag);
	auto tls = QSslConfiguration::defaultConfiguration(); tls.setProtocol(QSsl::TlsV1_2OrLater); request.setSslConfiguration(tls);
	// Verify every new handshake before sending credentials or request bodies.
	_network.clearConnectionCache();
	auto payload = body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
	const auto reply = _network.sendCustomRequest(request,method,payload);
	Wire::Wipe(payload); reply->setReadBufferSize(65536);
	const auto received = std::make_shared<QByteArray>();
	QObject::connect(reply,&QNetworkReply::encrypted,this,[=] { if (!Pinned(reply,pin)) reply->abort(); });
	QObject::connect(reply,&QNetworkReply::sslErrors,this,[=](const QList<QSslError> &errors) {
		if (!Pinned(reply,pin)) { reply->abort(); return; }
		for (const auto &error : errors) if (error.error() != QSslError::SelfSignedCertificate
			&& error.error() != QSslError::SelfSignedCertificateInChain && error.error() != QSslError::CertificateUntrusted
			&& error.error() != QSslError::UnableToGetLocalIssuerCertificate && error.error() != QSslError::UnableToVerifyFirstCertificate) { reply->abort(); return; }
		reply->ignoreSslErrors(errors);
	});
	QObject::connect(reply,&QIODevice::readyRead,this,[=] {
		received->append(reply->readAll()); if (received->size() > 2*1024*1024) reply->abort();
	});
	QObject::connect(reply,&QNetworkReply::finished,this,[=, done = std::move(done)]() mutable {
		auto result = Reply();
		result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(); result.etag = reply->rawHeader("ETag");
		received->append(reply->readAll());
		if (received->size() > 2*1024*1024
			|| !Pinned(reply,pin)
			|| ((result.status < 200 || result.status >= 300) && result.status != 304)) {
			result.error = u"unavailable"_q;
			const auto code = QJsonDocument::fromJson(*received).object()[u"code"_q].toString();
			if (code == u"unauthorized"_q || code == u"forbidden"_q || code == u"server_reset"_q || code == u"profile_deleted"_q || code == u"stale_epoch"_q || code == u"revision_conflict"_q || code == u"operation_conflict"_q || code == u"quota_exceeded"_q || code == u"not_found"_q || code == u"account_revoked"_q || code == u"owner_migration_required"_q || code == u"invitation_expired"_q) result.error = code;
		} else if (result.status != 304) {
			const auto document = QJsonDocument::fromJson(*received);
			if (reply->error() != QNetworkReply::NoError || !document.isObject()) result.error = u"unavailable"_q;
			else result.body = document.object();
		}
		Wire::Wipe(*received); reply->deleteLater(); done(std::move(result));
	});
}

} // namespace Nx::ServerSync
