#include "unigram/proxy/xray_node_fields.h"
#include <cstdio>
#include <cstdlib>

using namespace Unigram::Xray::Editor;

void Check(bool value, const char *message) {
	if (!value) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}

Field Find(const QJsonObject &outbound, const QString &path) {
	for (const auto &field : Fields(outbound)) if (field.path == path) return field;
	std::abort();
}

int main() {
	const auto parse = [](const char *text) { return QJsonDocument::fromJson(text).object(); };
	const auto modern = parse(R"({"tag":"Node","protocol":"vless","settings":{"address":"example.com","port":443,"id":"sample-id","encryption":"none","other":7},"streamSettings":{"network":"xhttp","security":"reality","realitySettings":{"password":"sample-key","shortId":"abcdef","serverName":"example.com"},"xhttpSettings":{"host":"example.com","path":"/old","mode":"auto","extra":{"downloadSettings":{"address":"download.example.com","port":443}}}},"mux":{"enabled":false,"concurrency":8}})");
	auto untouched = modern;
	for (const auto &field : Fields(modern)) untouched = Apply(untouched, field, Text(modern, field));
	Check(untouched == modern, "opening and saving unchanged fields must preserve exact outbound");
	auto changed = Apply(modern, Find(modern, QStringLiteral("settings/port")), QStringLiteral("8443"));
	changed = Apply(changed, Find(modern, QStringLiteral("streamSettings/xhttpSettings/path")), QStringLiteral("/new"));
	changed = Apply(changed, Find(modern, QStringLiteral("streamSettings/realitySettings/password")), QStringLiteral("replacement-key"));
	Check(Value(changed, QStringLiteral("settings/port").split('/')).toInt() == 8443, "port must be numeric");
	Check(Value(changed, QStringLiteral("streamSettings/xhttpSettings/extra").split('/')) == Value(modern, QStringLiteral("streamSettings/xhttpSettings/extra").split('/')), "XHTTP download settings lost");
	Check(Value(changed, QStringLiteral("settings/other").split('/')).toInt() == 7, "unknown account field lost");
	changed = Apply(changed, Find(changed, QStringLiteral("mux/concurrency")), QString());
	Check(!changed.value(QStringLiteral("mux")).toObject().contains(QStringLiteral("concurrency")), "clearing optional number must remove it");
	const auto legacy = parse(R"({"protocol":"vless","settings":{"vnext":[{"address":"example.com","port":443,"users":[{"id":"one","encryption":"none","flow":"xtls-rprx-vision"},{"id":"two"}]},{"address":"backup.example.com","port":443}]},"streamSettings":{"network":"grpc","security":"reality","grpcSettings":{"serviceName":"old","multiMode":true},"realitySettings":{"publicKey":"public","serverName":"example.com"}}})");
	changed = Apply(legacy, Find(legacy, QStringLiteral("settings/vnext/0/users/0/id")), QStringLiteral("edited"));
	Check(Value(changed, QStringLiteral("settings/vnext/0/users/1/id").split('/')).toString() == QStringLiteral("two"), "other legacy user lost");
	Check(Value(changed, QStringLiteral("settings/vnext/1/address").split('/')).toString() == QStringLiteral("backup.example.com"), "other endpoint lost");
	changed = Apply(changed, Find(changed, QStringLiteral("streamSettings/grpcSettings/multiMode")), QStringLiteral("false"));
	Check(Value(changed, QStringLiteral("streamSettings/grpcSettings/multiMode").split('/')).isBool(), "multiMode must remain boolean");
	const auto hy = parse(R"({"protocol":"hysteria","settings":{"address":"example.com","port":443,"version":2},"streamSettings":{"network":"hysteria","security":"tls","hysteriaSettings":{"auth":"old","version":2},"finalmask":{"udp":[{"type":"salamander","settings":{"password":"keep"}}]},"tlsSettings":{"alpn":["h3"]}}})");
	changed = Apply(hy, Find(hy, QStringLiteral("streamSettings/hysteriaSettings/auth")), QStringLiteral("new"));
	changed = Apply(changed, Find(changed, QStringLiteral("streamSettings/tlsSettings/alpn")), QStringLiteral("h3, h2"));
	Check(Value(changed, QStringLiteral("streamSettings/finalmask").split('/')) == Value(hy, QStringLiteral("streamSettings/finalmask").split('/')), "Hysteria masks lost");
	Check(Value(changed, QStringLiteral("streamSettings/tlsSettings/alpn").split('/')).toArray().size() == 2, "ALPN must remain an array");
	const auto socks = parse(R"({"protocol":"socks","settings":{"servers":[{"address":"example.com","port":1080,"users":[{"user":"old","pass":"keep"}]}]}})");
	changed = Apply(socks, Find(socks, QStringLiteral("settings/servers/0/users/0/user")), QStringLiteral("new"));
	Check(Value(changed, QStringLiteral("settings/servers/0/users/0/pass").split('/')).toString() == QStringLiteral("keep"), "SOCKS password lost");
	const auto ws = parse(R"({"protocol":"trojan","settings":{"address":"example.com","port":443,"password":"keep"},"streamSettings":{"network":"websocket","wsSettings":{"host":"modern.example.com","path":"/ws","headers":{"User-Agent":"keep"}}}})");
	changed = Apply(ws, Find(ws, QStringLiteral("streamSettings/wsSettings/host")), QStringLiteral("new.example.com"));
	Check(Value(changed, QStringLiteral("streamSettings/wsSettings/headers/User-Agent").split('/')).toString() == QStringLiteral("keep"), "WS headers lost");
	const auto oldWs = parse(R"({"protocol":"trojan","settings":{"address":"example.com","port":443,"password":"keep"},"streamSettings":{"network":"ws","wsSettings":{"headers":{"Host":"old.example.com","User-Agent":"keep"}}}})");
	changed = Apply(oldWs, Find(oldWs, QStringLiteral("streamSettings/wsSettings/headers/Host")), QStringLiteral("new.example.com"));
	Check(!Value(changed, QStringLiteral("streamSettings/wsSettings").split('/')).toObject().contains(QStringLiteral("host")), "legacy WS Host rewritten into another schema");
	const auto split = parse(R"({"protocol":"vless","settings":{"address":"example.com","port":443,"id":"id"},"streamSettings":{"network":"splithttp","splithttpSettings":{"path":"/old","extra":{"keep":true}}}})");
	changed = Apply(split, Find(split, QStringLiteral("streamSettings/splithttpSettings/path")), QStringLiteral("/new"));
	Check(Value(changed, QStringLiteral("streamSettings/splithttpSettings/extra/keep").split('/')).toBool(), "legacy XHTTP extra lost");
	Check(Network(QStringLiteral("websocket")) == QStringLiteral("ws") && Network(QStringLiteral("splithttp")) == QStringLiteral("xhttp"), "transport aliases hidden");
	std::puts("PASS: modern/legacy endpoints, Reality aliases, typed values, additional users, XHTTP extras and Hysteria masks");
}
