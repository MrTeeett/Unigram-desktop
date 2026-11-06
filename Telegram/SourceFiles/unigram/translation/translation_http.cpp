#include "unigram/translation/translation_http.h"
#include "unigram/translation/donor_protocol.h"
#include "core/application.h"
#include "core/core_settings.h"
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtCore/QPointer>

namespace Unigram::Translation {

TranslationHttp::TranslationHttp(QObject *parent) : QObject(parent) { }

TranslationHttp::~TranslationHttp() {
	for (const auto reply : _network.findChildren<QNetworkReply*>()) {
		QObject::disconnect(reply, nullptr, this, nullptr);
		reply->abort();
	}
}

bool TranslationHttp::route(const QUrl &url) {
	if (url.scheme() == u"http"_q && IsSecureEndpoint(url)) {
		_network.setProxy(QNetworkProxy::NoProxy);
		return true;
	}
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
	} else if (!settings.isDisabled()) {
		return false;
	}
	if (proxy.type() != QNetworkProxy::Socks5Proxy
			&& proxy.type() != QNetworkProxy::HttpProxy && proxy.type() != QNetworkProxy::NoProxy) return false;
	_network.setProxy(proxy);
	return true;
}

QNetworkReply *TranslationHttp::send(WireRequest request, Fn<void(QByteArray, int, QUrl)> done) {
	if (!IsSecureEndpoint(request.url)
			|| !route(request.url)) {
		done({}, 0, request.url);
		return nullptr;
	}
	auto networkRequest = QNetworkRequest(request.url);
	networkRequest.setHeader(QNetworkRequest::ContentTypeHeader, request.contentType);
	networkRequest.setTransferTimeout(60000);
	networkRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
		request.url.host().endsWith(u"bing.com"_q) && request.get
			? QNetworkRequest::NoLessSafeRedirectPolicy : QNetworkRequest::SameOriginRedirectPolicy);
	for (auto it = request.headers.begin(); it != request.headers.end(); ++it) networkRequest.setRawHeader(it.key(), it.value());
	const auto reply = request.get ? _network.get(networkRequest) : _network.post(networkRequest, request.body);
	const auto body = std::make_shared<QByteArray>();
	reply->setReadBufferSize(64 * 1024);
	const auto consume = [=] {
		body->append(reply->readAll());
		if (body->size() > 4 * 1024 * 1024) { body->clear(); reply->abort(); }
	};
	QObject::connect(reply, &QNetworkReply::readyRead, this, consume);
	QObject::connect(reply, &QNetworkReply::finished, this, [=] {
		consume();
		const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		reply->deleteLater();
		done(std::move(*body), status, reply->url());
	});
	return reply;
}

void TranslationHttp::cancel(uint64 peerId) {
	const auto weak = QPointer<TranslationHttp>(this);
	auto replies = std::vector<QPointer<QNetworkReply>>();
	for (const auto reply : _network.findChildren<QNetworkReply*>()) replies.push_back(reply);
	for (const auto &reply : replies) {
		if (reply && (!peerId || reply->property("unigramTranslationPeer").toULongLong() == peerId)) reply->abort();
		if (!weak) return;
	}
}

} // namespace Unigram::Translation
