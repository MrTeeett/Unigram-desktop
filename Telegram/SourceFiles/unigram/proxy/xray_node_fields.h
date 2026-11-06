#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>
#include <vector>

namespace Unigram::Xray::Editor {

enum class Type { Text, Port, Number, Boolean, List };

struct Field {
	QString path, ru, en, section;
	Type type = Type::Text;
	QStringList choices;
	QString network, security;
	bool required = false;
};

inline QString Network(QString value) {
	value = value.trimmed().toLower();
	return value == QStringLiteral("websocket") ? QStringLiteral("ws")
		: value == QStringLiteral("splithttp") ? QStringLiteral("xhttp") : value;
}

inline QJsonValue Value(QJsonValue value, const QStringList &path) {
	for (const auto &part : path) {
		if (value.isArray()) {
			const auto index = part.toInt();
			const auto array = value.toArray();
			value = index >= 0 && index < array.size() ? array.at(index) : QJsonValue();
		} else value = value.toObject().value(part);
	}
	return value;
}

inline QJsonValue Set(QJsonValue value, const QStringList &path, int offset, QJsonValue replacement) {
	if (offset == path.size()) return replacement;
	const auto part = path[offset];
	auto numeric = false;
	const auto index = part.toInt(&numeric);
	if (numeric) {
		auto array = value.toArray();
		while (array.size() <= index) array.push_back(QJsonValue());
		array[index] = Set(array[index], path, offset + 1, replacement);
		return array;
	}
	auto object = value.toObject();
	object.insert(part, Set(object.value(part), path, offset + 1, replacement));
	return object;
}

inline QString Text(const QJsonObject &outbound, const Field &field) {
	const auto value = Value(outbound, field.path.split('/'));
	if (field.type == Type::Boolean) return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
	if (value.isDouble()) return QString::number(value.toInt());
	if (field.type == Type::List) {
		auto list = QStringList();
		for (const auto &entry : value.toArray()) list.push_back(entry.toString());
		return list.join(',');
	}
	if (value.isString()) return value.toString();
	if (field.path == QStringLiteral("streamSettings/network")) return QStringLiteral("raw");
	if (field.path == QStringLiteral("streamSettings/security")) return QStringLiteral("none");
	return {};
}

inline std::vector<Field> Fields(const QJsonObject &outbound) {
	auto result = std::vector<Field>();
	const auto add = [&](QString path, QString ru, QString en, QString section,
			Type type = Type::Text, QStringList choices = {}, QString network = {}, QString security = {}, bool required = false) {
		result.push_back({ path, ru, en, section, type, choices, network, security, required });
	};
	const auto protocol = outbound.value(QStringLiteral("protocol")).toString();
	const auto settings = outbound.value(QStringLiteral("settings")).toObject();
	const auto vnext = settings.value(QStringLiteral("vnext")).isArray();
	const auto servers = settings.value(QStringLiteral("servers")).isArray();
	const auto endpoint = QStringLiteral("settings/") + (vnext ? QStringLiteral("vnext/0/") : servers ? QStringLiteral("servers/0/") : QString());
	const auto user = endpoint + ((vnext || ((protocol == QStringLiteral("socks") || protocol == QStringLiteral("http")) && servers)) ? QStringLiteral("users/0/") : QString());
	add(QStringLiteral("tag"), QStringLiteral("Название"), QStringLiteral("Name"), QStringLiteral("main"));
	add(endpoint + QStringLiteral("address"), QStringLiteral("Адрес"), QStringLiteral("Address"), QStringLiteral("main"), Type::Text, {}, {}, {}, true);
	add(endpoint + QStringLiteral("port"), QStringLiteral("Порт"), QStringLiteral("Port"), QStringLiteral("main"), Type::Port, {}, {}, {}, true);
	if (protocol == QStringLiteral("vless") || protocol == QStringLiteral("vmess")) {
		add(user + QStringLiteral("id"), QStringLiteral("UUID"), QStringLiteral("UUID"), QStringLiteral("account"), Type::Text, {}, {}, {}, true);
		if (protocol == QStringLiteral("vless")) {
			add(user + QStringLiteral("encryption"), QStringLiteral("Шифрование"), QStringLiteral("Encryption"), QStringLiteral("account"));
			add(user + QStringLiteral("flow"), QStringLiteral("Flow"), QStringLiteral("Flow"), QStringLiteral("account"), Type::Text, { {}, QStringLiteral("xtls-rprx-vision") });
		} else {
			add(user + QStringLiteral("security"), QStringLiteral("Шифрование"), QStringLiteral("Encryption"), QStringLiteral("account"), Type::Text,
				{ QStringLiteral("auto"), QStringLiteral("aes-128-gcm"), QStringLiteral("chacha20-poly1305"), QStringLiteral("none") });
			add(user + QStringLiteral("alterId"), QStringLiteral("Alter ID"), QStringLiteral("Alter ID"), QStringLiteral("account"), Type::Number);
		}
	} else if (protocol == QStringLiteral("hysteria")) {
		add(QStringLiteral("streamSettings/hysteriaSettings/auth"), QStringLiteral("Пароль"), QStringLiteral("Password"), QStringLiteral("account"));
	} else {
		if (protocol == QStringLiteral("socks") || protocol == QStringLiteral("http")) add(user + QStringLiteral("user"), QStringLiteral("Логин"), QStringLiteral("Username"), QStringLiteral("account"));
		add((protocol == QStringLiteral("socks") || protocol == QStringLiteral("http") ? user + QStringLiteral("pass") : endpoint + QStringLiteral("password")),
			QStringLiteral("Пароль"), QStringLiteral("Password"), QStringLiteral("account"));
		if (protocol == QStringLiteral("shadowsocks")) add(endpoint + QStringLiteral("method"), QStringLiteral("Шифрование"), QStringLiteral("Encryption"), QStringLiteral("account"));
	}
	const auto network = QStringLiteral("streamSettings/network");
	add(network, QStringLiteral("Транспорт"), QStringLiteral("Transport"), QStringLiteral("transport"), Type::Text,
		{ QStringLiteral("raw"), QStringLiteral("tcp"), QStringLiteral("ws"), QStringLiteral("grpc"), QStringLiteral("xhttp"), QStringLiteral("httpupgrade"), QStringLiteral("hysteria") });
	add(QStringLiteral("streamSettings/security"), QStringLiteral("Безопасность"), QStringLiteral("Security"), QStringLiteral("security"), Type::Text,
		{ QStringLiteral("none"), QStringLiteral("tls"), QStringLiteral("reality") });
	for (const auto &kind : { QStringLiteral("tls"), QStringLiteral("reality") }) {
		const auto prefix = QStringLiteral("streamSettings/") + kind + QStringLiteral("Settings/");
		add(prefix + QStringLiteral("serverName"), QStringLiteral("SNI"), QStringLiteral("SNI"), QStringLiteral("security"), Type::Text, {}, {}, kind);
		add(prefix + QStringLiteral("fingerprint"), QStringLiteral("Отпечаток (fingerprint)"), QStringLiteral("Fingerprint"), QStringLiteral("security"), Type::Text,
			{ {}, QStringLiteral("chrome"), QStringLiteral("firefox"), QStringLiteral("safari"), QStringLiteral("random"), QStringLiteral("randomized") }, {}, kind);
		if (kind == QStringLiteral("reality")) {
			const auto reality = outbound.value(QStringLiteral("streamSettings")).toObject().value(QStringLiteral("realitySettings")).toObject();
			const auto key = reality.contains(QStringLiteral("password")) ? QStringLiteral("password") : QStringLiteral("publicKey");
			add(prefix + key, QStringLiteral("Reality Public Key"), QStringLiteral("Reality Public Key"), QStringLiteral("security"), Type::Text, {}, {}, kind);
			add(prefix + QStringLiteral("shortId"), QStringLiteral("Reality Short ID"), QStringLiteral("Reality Short ID"), QStringLiteral("security"), Type::Text, {}, {}, kind);
			add(prefix + QStringLiteral("spiderX"), QStringLiteral("Reality SpiderX"), QStringLiteral("Reality SpiderX"), QStringLiteral("security"), Type::Text, {}, {}, kind);
		} else add(prefix + QStringLiteral("alpn"), QStringLiteral("ALPN (через запятую)"), QStringLiteral("ALPN (comma separated)"), QStringLiteral("security"), Type::List, {}, {}, kind);
	}
	for (const auto &kind : { QStringLiteral("ws"), QStringLiteral("xhttp"), QStringLiteral("httpupgrade") }) {
		const auto stream = outbound.value(QStringLiteral("streamSettings")).toObject();
		const auto section = kind == QStringLiteral("xhttp") && !stream.contains(QStringLiteral("xhttpSettings")) && stream.contains(QStringLiteral("splithttpSettings"))
			? QStringLiteral("splithttp") : kind;
		const auto prefix = QStringLiteral("streamSettings/") + section + QStringLiteral("Settings/");
		auto host = prefix + QStringLiteral("host");
		if (kind == QStringLiteral("ws") && !stream.value(QStringLiteral("wsSettings")).toObject().contains(QStringLiteral("host"))) {
			const auto headers = stream.value(QStringLiteral("wsSettings")).toObject().value(QStringLiteral("headers")).toObject();
			for (auto i = headers.begin(); i != headers.end(); ++i) if (i.key().compare(QStringLiteral("Host"), Qt::CaseInsensitive) == 0) host = prefix + QStringLiteral("headers/") + i.key();
		}
		add(host, QStringLiteral("Host"), QStringLiteral("Host"), QStringLiteral("transport"), Type::Text, {}, kind);
		add(prefix + QStringLiteral("path"), QStringLiteral("Путь"), QStringLiteral("Path"), QStringLiteral("transport"), Type::Text, {}, kind);
		if (kind == QStringLiteral("xhttp")) add(prefix + QStringLiteral("mode"), QStringLiteral("Режим XHTTP"), QStringLiteral("XHTTP mode"), QStringLiteral("transport"), Type::Text,
			{ QStringLiteral("auto"), QStringLiteral("packet-up"), QStringLiteral("stream-up"), QStringLiteral("stream-one") }, kind);
	}
	add(QStringLiteral("streamSettings/grpcSettings/authority"), QStringLiteral("Authority / Host"), QStringLiteral("Authority / Host"), QStringLiteral("transport"), Type::Text, {}, QStringLiteral("grpc"));
	add(QStringLiteral("streamSettings/grpcSettings/serviceName"), QStringLiteral("Имя сервиса (serviceName)"), QStringLiteral("Service name"), QStringLiteral("transport"), Type::Text, {}, QStringLiteral("grpc"));
	add(QStringLiteral("streamSettings/grpcSettings/multiMode"), QStringLiteral("Мульти-режим gRPC"), QStringLiteral("gRPC multi mode"), QStringLiteral("transport"), Type::Boolean, {}, QStringLiteral("grpc"));
	add(QStringLiteral("mux/enabled"), QStringLiteral("Мультиплексирование"), QStringLiteral("Multiplexing"), QStringLiteral("other"), Type::Boolean);
	add(QStringLiteral("mux/concurrency"), QStringLiteral("Число соединений mux"), QStringLiteral("Mux concurrency"), QStringLiteral("other"), Type::Number);
	return result;
}

// Only changed fields are replaced. Transport extras and unknown keys survive.
inline QJsonObject Apply(QJsonObject outbound, const Field &field, const QString &text) {
	if (text == Text(outbound, field)) return outbound;
	QJsonValue value = text;
	if (field.type == Type::Boolean) value = text == QStringLiteral("true");
	else if (field.type == Type::Number || field.type == Type::Port) value = text.isEmpty() ? QJsonValue(QJsonValue::Undefined) : QJsonValue(text.toInt());
	else if (field.type == Type::List) {
		auto list = QJsonArray();
		for (const auto &entry : text.split(',')) if (!entry.trimmed().isEmpty()) list.push_back(entry.trimmed());
		value = list;
	}
	return Set(outbound, field.path.split('/'), 0, value).toObject();
}

} // namespace Unigram::Xray::Editor
