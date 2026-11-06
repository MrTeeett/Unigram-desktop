#include "unigram/proxy/xray_config.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <iostream>

namespace {

int Checks = 0;

void Check(bool value, const char *name) {
	++Checks;
	if (!value) { std::cerr << "FAIL: " << name << '\n'; std::exit(1); }
}

QJsonObject Source(QJsonObject outbound) {
	return { { u"outbounds"_q, QJsonArray{ outbound } } };
}

} // namespace

int main(int argc, char *argv[]) {
	const auto app = QCoreApplication(argc, argv);
	auto outbound = QJsonObject{
		{ u"protocol"_q, u"vless"_q }, { u"tag"_q, u"Node"_q },
		{ u"settings"_q, QJsonObject{ { u"vnext"_q, QJsonArray{ QJsonObject{
			{ u"address"_q, u"example.com"_q }, { u"port"_q, 443 },
			{ u"users"_q, QJsonArray{ QJsonObject{ { u"id"_q, u"00000000-0000-4000-8000-000000000001"_q } } } },
		} } } } },
	};
	const auto nodes = Unigram::Xray::ParseNodes(Source(outbound));
	Check(nodes && nodes->size() == 1, "valid node imported");
	const auto originalId = nodes->first().toObject().value(u"id"_q);
	outbound.insert(u"tag"_q, u"Renamed"_q);
	const auto renamed = Unigram::Xray::ParseNodes(Source(outbound));
	Check(renamed && renamed->first().toObject().value(u"id"_q) == originalId, "name does not change selection identity");
	const auto duplicate = Unigram::Xray::ParseNodes({ { u"outbounds"_q, QJsonArray{ outbound, outbound } } });
	Check(duplicate && duplicate->size() == 2, "subscription entries are not silently collapsed");
	Check(duplicate->first().toObject().value(u"id"_q) != duplicate->last().toObject().value(u"id"_q), "duplicate entries have distinct identities");
	auto arbitraryRoot = Source(outbound);
	arbitraryRoot.insert(u"inbounds"_q, QJsonArray{ QJsonObject{ { u"protocol"_q, u"tun"_q } } });
	arbitraryRoot.insert(u"env"_q, QJsonObject{ { u"xray.tun.fd"_q, u"1"_q } });
	const auto projected = Unigram::Xray::ParseNodes(arbitraryRoot);
	Check(projected && projected->size() == 1, "root configuration ignored");
	const auto config = Unigram::Xray::Configuration(projected->first().toObject(), 20001, u"random-user"_q, u"random-password"_q);
	Check(config && !config->contains(u"env"_q) && !config->contains(u"routing"_q), "remote root cannot reach core configuration");
	const auto listeners = config->value(u"inbounds"_q).toArray();
	Check(listeners.size() == 1 && listeners.first().toObject().value(u"listen"_q) == u"127.0.0.1"_q, "listener is loopback only");
	const auto settings = listeners.first().toObject().value(u"settings"_q).toObject();
	Check(settings.value(u"auth"_q) == u"password"_q && settings.value(u"accounts"_q).toArray().size() == 1, "authentication required");
	Check(!settings.value(u"udp"_q).toBool(), "unneeded UDP listener disabled");
	Check(!Unigram::Xray::Configuration(nodes->first().toObject(), 0, u"u"_q, u"p"_q), "invalid port rejected");
	Check(!Unigram::Xray::Configuration(nodes->first().toObject(), 20001, QString(), u"p"_q), "empty authentication rejected");
	for (const auto &protocol : { u"wireguard"_q, u"tun"_q, u"freedom"_q, u"loopback"_q }) {
		auto invalid = outbound; invalid.insert(u"protocol"_q, protocol);
		Check(!Unigram::Xray::ParseNodes(Source(invalid)), "non-proxy protocol rejected");
	}
	for (const auto &key : { u"sockopt"_q, u"certificates"_q, u"reverse"_q, u"env"_q }) {
		auto invalid = outbound;
		invalid.insert(u"streamSettings"_q, QJsonObject{ { key, QJsonObject{} } });
		Check(!Unigram::Xray::ParseNodes(Source(invalid)), "process or device changing node option rejected");
	}
	auto insecure = outbound;
	insecure.insert(u"streamSettings"_q, QJsonObject{ { u"tlsSettings"_q, QJsonObject{ { u"allowInsecure"_q, true } } } });
	Check(!Unigram::Xray::ParseNodes(Source(insecure)), "TLS verification bypass rejected");
	Check(!Unigram::Xray::ParseNodes(QJsonObject()), "empty response does not replace nodes");
	auto excessive = QJsonArray();
	for (auto i = 0; i <= Unigram::Xray::kMaxNodes; ++i) excessive.push_back(outbound);
	Check(!Unigram::Xray::ParseNodes({ { u"outbounds"_q, excessive } }), "bounded node count");
	auto expanded = outbound;
	expanded.insert(u"padding"_q, QString(Unigram::Xray::kMaxSubscriptionBytes, QChar('x')));
	Check(!Unigram::Xray::ParseNodes(Source(expanded)), "converted node bytes bounded");
	auto seven = QJsonArray();
	for (auto i = 0; i < 6; ++i) {
		auto current = outbound;
		current.insert(u"tag"_q, u"Node "_q + QString::number(i));
		current.insert(u"streamSettings"_q, i == 1 || i == 2
			? QJsonObject{ { u"network"_q, u"grpc"_q }, { u"security"_q, u"reality"_q } }
			: QJsonObject{ { u"network"_q, u"xhttp"_q }, { u"security"_q, u"reality"_q },
				{ u"xhttpSettings"_q, QJsonObject{ { u"extra"_q, QJsonObject{
					{ u"downloadSettings"_q, QJsonObject{ { u"network"_q, u"xhttp"_q }, { u"address"_q, u"download.example.com"_q } } },
				} } } },
			});
		seven.push_back(current);
	}
	const auto mask = QJsonObject{ { u"udp"_q, QJsonArray{ QJsonObject{
		{ u"type"_q, u"salamander"_q }, { u"settings"_q, QJsonObject{ { u"password"_q, u"sample-password"_q } } },
	} } } };
	seven.push_back(QJsonObject{
		{ u"protocol"_q, u"hysteria"_q }, { u"tag"_q, u"Hysteria2"_q },
		{ u"settings"_q, QJsonObject{ { u"version"_q, 2 }, { u"address"_q, u"example.com"_q }, { u"port"_q, 443 } } },
		{ u"streamSettings"_q, QJsonObject{ { u"network"_q, u"hysteria"_q }, { u"security"_q, u"tls"_q }, { u"finalmask"_q, mask } } },
	});
	const auto allSeven = Unigram::Xray::ParseNodes({ { u"outbounds"_q, seven } });
	Check(allSeven && allSeven->size() == 7, "all seven XHTTP gRPC and Hysteria2 entries retained");
	auto unsafeDownload = seven.first().toObject();
	unsafeDownload.insert(u"streamSettings"_q, QJsonObject{ { u"xhttpSettings"_q, QJsonObject{
		{ u"downloadSettings"_q, QJsonObject{ { u"sockopt"_q, QJsonObject{ { u"interface"_q, u"eth0"_q } } } } },
	} } });
	Check(!Unigram::Xray::ParseNodes(Source(unsafeDownload)), "download settings cannot bind or bypass a VPN");
	auto activeMask = seven.last().toObject();
	activeMask.insert(u"streamSettings"_q, QJsonObject{ { u"finalmask"_q, QJsonObject{ { u"udp"_q, QJsonArray{ QJsonObject{ { u"type"_q, u"realm"_q } } } } } } });
	Check(!Unigram::Xray::ParseNodes(Source(activeMask)), "active or unsupported masks remain rejected");
	const auto http = Unigram::Xray::Configuration(nodes->first().toObject(), 20001, u"socks-user"_q, u"socks-password"_q,
		{ 20002, u"web-user"_q, u"web-password"_q });
	Check(http && http->value(u"inbounds"_q).toArray().size() == 2, "HTTP WebView listener added to same core");
	const auto httpListener = http->value(u"inbounds"_q).toArray().last().toObject();
	Check(httpListener.value(u"listen"_q) == u"127.0.0.1"_q && httpListener.value(u"protocol"_q) == u"http"_q,
		"WebView listener is app-local HTTP");
	Check(httpListener.value(u"settings"_q).toObject().value(u"accounts"_q).toArray().first().toObject().value(u"pass"_q) == u"web-password"_q,
		"WebView listener requires separate credentials");
	Check(!Unigram::Xray::Configuration(nodes->first().toObject(), 20001, u"u"_q, u"p"_q, { 20001, u"w"_q, u"p"_q }), "port collision rejected");
	const auto input = QString::fromUtf8(QJsonDocument(QJsonObject{ { u"outbounds"_q, seven } }).toJson(QJsonDocument::Compact));
	Check(Unigram::Xray::InputNodeCount(input) == 7, "raw JSON node count is visible");
	Check(Unigram::Xray::InputNodeCount(QString::fromLatin1(input.toUtf8().toBase64())) == 7, "Base64 JSON node count is visible");
	Check(Unigram::Xray::InputNodeCount(u"# subscription\nvless://user@example.com\nhy2://pass@example.com"_q) == 2, "share link count ignores headers");
	auto source = QJsonObject{ { u"nodes"_q, *nodes } };
	const auto id = originalId.toString();
	source.insert(u"overrides"_q, QJsonObject{
		{ id, QJsonObject{ { u"outbound"_q, seven.first() }, { u"name"_q, u"Local edit"_q } } },
		{ u"removed"_q, QJsonObject{} },
	});
	const auto effective = Unigram::Xray::EffectiveNode(source, nodes->first().toObject());
	Check(effective.value(u"id"_q) == originalId && effective.value(u"name"_q) == u"Local edit"_q && effective.value(u"edited"_q).toBool(), "local editing preserves source selection identity");
	const auto refreshed = Unigram::Xray::PreserveOverrides(source, QJsonObject{ { u"nodes"_q, *renamed } });
	Check(refreshed.value(u"overrides"_q).toObject().contains(id), "refresh retains local override after remote rename");
	Check(!refreshed.value(u"overrides"_q).toObject().contains(u"removed"_q), "refresh prunes orphan overrides");
	// An unchanged remote body still needs reprojection after an importer upgrade.
	auto cached = QJsonObject{ { u"nodes"_q, *nodes }, { u"etag"_q, u"\"server-v1\""_q } };
	Check(Unigram::Xray::RevalidationEtag(cached).isEmpty(), "legacy source requires a full refresh despite its ETag");
	cached.insert(u"projectionVersion"_q, Unigram::Xray::kProjectionVersion - 1);
	Check(Unigram::Xray::RevalidationEtag(cached).isEmpty(), "older projection cannot keep an incomplete list via HTTP 304");
	cached.insert(u"projectionVersion"_q, Unigram::Xray::kProjectionVersion);
	Check(Unigram::Xray::RevalidationEtag(cached) == u"\"server-v1\""_q, "current valid projection retains conditional revalidation");
	cached.insert(u"nodes"_q, QJsonArray());
	Check(Unigram::Xray::RevalidationEtag(cached).isEmpty(), "empty cached source cannot accept HTTP 304");
	if (argc == 3) {
		auto fixture = QFile(QString::fromLocal8Bit(argv[1]));
		Check(fixture.open(QIODevice::ReadOnly), "native-converted fixture is readable");
		const auto converted = Unigram::Xray::ParseNodes(QJsonDocument::fromJson(fixture.readAll()).object());
		Check(converted && converted->size() == QString::fromLocal8Bit(argv[2]).toInt(), "app sandbox retains every expected native-converted node");
		for (const auto &entry : *converted) {
			Check(Unigram::Xray::Configuration(entry.toObject(), 20001, u"socks-user"_q, u"socks-password"_q,
				{ 20002, u"web-user"_q, u"web-password"_q }).has_value(), "native-converted node builds an app-owned proxy configuration");
		}
	}
	std::cout << "PASS: " << Checks << " Xray configuration checks\n";
	return 0;
}
