#include "unigram/proxy/xray_config.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QHash>

namespace Unigram::Xray {
namespace {

bool ProtocolAllowed(const QJsonObject &outbound) {
	static const auto allowed = QSet<QString>{
		u"vless"_q, u"vmess"_q, u"trojan"_q, u"shadowsocks"_q,
		u"socks"_q, u"http"_q, u"hysteria"_q,
	};
	return allowed.contains(outbound.value(u"protocol"_q).toString());
}

bool SafeMask(const QJsonValue &value) {
	if (!value.isObject()) return false;
	const auto mask = value.toObject();
	if (!mask.value(u"tcp"_q).toArray().isEmpty()
		|| mask.value(u"quicParams"_q).toObject().value(u"debug"_q).toBool()) return false;
	const auto udp = mask.value(u"udp"_q).toArray();
	if (udp.size() > 8) return false;
	for (const auto &entry : udp) {
		const auto type = entry.toObject().value(u"type"_q).toString();
		if (type != u"salamander"_q && type != u"udphop"_q) return false;
	}
	return true;
}

bool Safe(const QJsonValue &value, int depth = 0) {
	if (depth > 24) return false;
	static const auto forbidden = QSet<QString>{
		u"env"_q, u"inbounds"_q, u"routing"_q, u"reverse"_q,
		u"bridge"_q, u"bridges"_q, u"api"_q, u"metrics"_q,
		u"sockopt"_q, u"dialerProxy"_q, u"proxySettings"_q,
		u"sendThrough"_q, u"certificates"_q, u"certificateFile"_q,
		u"keyFile"_q, u"masterKeyLog"_q, u"keyLog"_q,
		u"interface"_q, u"tun"_q,
	};
	if (value.isObject()) {
		const auto object = value.toObject();
		for (auto i = object.begin(); i != object.end(); ++i) {
			if (forbidden.contains(i.key())
				|| ((i.key() == u"finalmask"_q || i.key() == u"finalMask"_q) && !SafeMask(i.value()))
				|| ((i.key() == u"allowInsecure"_q || i.key() == u"insecure"_q)
					&& i.value().toBool())
				|| !Safe(i.value(), depth + 1)) return false;
		}
	} else if (value.isArray()) {
		for (const auto &item : value.toArray()) {
			if (!Safe(item, depth + 1)) return false;
		}
	}
	return true;
}

} // namespace

int InputNodeCount(const QString &text) {
	auto plain = text.trimmed();
	if (!plain.startsWith('{') && !plain.contains(u"://"_q)) {
		auto encoded = plain.toUtf8();
		encoded.replace('-', '+').replace('_', '/');
		plain = QString::fromUtf8(QByteArray::fromBase64(encoded)).trimmed();
	}
	if (plain.startsWith('{')) {
		return QJsonDocument::fromJson(plain.toUtf8()).object().value(u"outbounds"_q).toArray().size();
	}
	auto count = 0;
	const auto scheme = QRegularExpression(u"^[a-zA-Z0-9+.-]+://"_q);
	for (const auto &line : plain.split('\n')) {
		if (scheme.match(line.trimmed()).hasMatch()) ++count;
	}
	return count;
}

QString RevalidationEtag(const QJsonObject &source) {
	return source.value(u"projectionVersion"_q).toInt() == kProjectionVersion
		&& !source.value(u"nodes"_q).toArray().isEmpty()
		? source.value(u"etag"_q).toString() : QString();
}

QJsonObject EffectiveNode(const QJsonObject &source, QJsonObject node) {
	const auto override = source.value(u"overrides"_q).toObject().value(node.value(u"id"_q).toString()).toObject();
	if (!override.isEmpty()) {
		node.insert(u"outbound"_q, override.value(u"outbound"_q));
		node.insert(u"name"_q, override.value(u"name"_q));
		node.insert(u"edited"_q, true);
	}
	return node;
}

QJsonObject PreserveOverrides(const QJsonObject &previous, QJsonObject source) {
	const auto old = previous.value(u"overrides"_q).toObject();
	auto retained = QJsonObject();
	for (const auto &entry : source.value(u"nodes"_q).toArray()) {
		const auto id = entry.toObject().value(u"id"_q).toString();
		if (old.contains(id)) retained.insert(id, old.value(id));
	}
	source.insert(u"overrides"_q, retained);
	return source;
}

std::optional<QJsonArray> ParseNodes(const QJsonObject &converted) {
	const auto input = converted.value(u"outbounds"_q).toArray();
	if (input.isEmpty() || input.size() > kMaxNodes) return std::nullopt;
	auto result = QJsonArray();
	auto identities = QHash<QString, int>();
	for (auto index = 0; index < input.size(); ++index) {
		auto outbound = input[index].toObject();
		if (!ProtocolAllowed(outbound) || !Safe(outbound)) continue;
		auto name = outbound.take(u"tag"_q).toString();
		if (name.isEmpty()) {
			name = outbound.value(u"protocol"_q).toString()
				+ u" "_q + QString::number(index + 1);
		}
		name.remove(QRegularExpression(u"[\\x00-\\x1f\\x7f]"_q));
		name = name.left(120);
		const auto bytes = QJsonDocument(outbound).toJson(QJsonDocument::Compact);
		auto id = QString::fromLatin1(QCryptographicHash::hash(
			bytes, QCryptographicHash::Sha256).toHex());
		const auto occurrence = ++identities[id];
		if (occurrence > 1) id += u"-"_q + QString::number(occurrence);
		result.push_back(QJsonObject{
			{ u"id"_q, id }, { u"name"_q, name }, { u"outbound"_q, outbound },
		});
	}
	return result.isEmpty()
		|| QJsonDocument(result).toJson(QJsonDocument::Compact).size() > kMaxSubscriptionBytes
		? std::nullopt : std::make_optional(result);
}

std::optional<QJsonObject> Configuration(
		const QJsonObject &node,
		int port,
		const QString &user,
		const QString &password,
		const HttpEndpoint &http) {
	auto outbound = node.value(u"outbound"_q).toObject();
	if (!ProtocolAllowed(outbound) || !Safe(outbound)
		|| port <= 0 || port > 65535 || user.isEmpty() || password.isEmpty()
		|| http.port < 0 || http.port > 65535 || http.port == port
		|| (http.port && (http.user.isEmpty() || http.password.isEmpty()))) {
		return std::nullopt;
	}
	outbound.insert(u"tag"_q, u"unigram-proxy"_q);
	auto result = QJsonObject{
		{ u"log"_q, QJsonObject{ { u"loglevel"_q, u"none"_q } } },
		{ u"inbounds"_q, QJsonArray{ QJsonObject{
			{ u"listen"_q, u"127.0.0.1"_q }, { u"port"_q, port },
			{ u"protocol"_q, u"socks"_q }, { u"tag"_q, u"unigram-socks"_q },
			{ u"settings"_q, QJsonObject{
				{ u"auth"_q, u"password"_q }, { u"udp"_q, false },
				{ u"accounts"_q, QJsonArray{ QJsonObject{
					{ u"user"_q, user }, { u"pass"_q, password },
				} } },
			} },
		} } },
		{ u"outbounds"_q, QJsonArray{ outbound } },
	};
	if (http.port) {
		auto listeners = result.value(u"inbounds"_q).toArray();
		listeners.push_back(QJsonObject{
			{ u"listen"_q, u"127.0.0.1"_q }, { u"port"_q, http.port },
			{ u"protocol"_q, u"http"_q }, { u"tag"_q, u"unigram-http"_q },
			{ u"settings"_q, QJsonObject{ { u"accounts"_q, QJsonArray{ QJsonObject{
				{ u"user"_q, http.user }, { u"pass"_q, http.password },
			} } } } },
		});
		result.insert(u"inbounds"_q, listeners);
	}
	return result;
}

} // namespace Unigram::Xray
