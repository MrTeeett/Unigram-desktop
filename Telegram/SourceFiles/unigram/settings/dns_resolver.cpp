#include "unigram/settings/dns_resolver.h"

#include "unigram/settings/general_settings.h"
#include "base/random.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkInterface>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkReply>
#include <limits>

namespace Unigram::General {
namespace {

std::vector<QUrl> Providers() {
	auto result = std::vector<QUrl>();
	if (Int(u"DnsType"_q) == 3) {
		for (const auto &entry : Get(u"CustomDoH"_q).toString().split(',')) {
			const auto url = QUrl(entry.trimmed());
			if (url.isValid() && url.scheme() == u"https"_q && !url.host().isEmpty()) {
				result.push_back(url);
			}
		}
	}
	if (result.empty()) {
		for (const auto &url : {
			u"https://1.1.1.1/dns-query"_q,
			u"https://1.0.0.1/dns-query"_q,
			u"https://8.8.8.8/dns-query"_q,
			u"https://8.8.4.4/dns-query"_q,
			u"https://[2606:4700:4700::1001]/dns-query"_q,
			u"https://[2001:4860:4860::8844]/dns-query"_q,
		}) result.emplace_back(url);
	}
	return result;
}

void Append16(QByteArray &wire, int value) {
	wire.append(char((value >> 8) & 255));
	wire.append(char(value & 255));
}

QByteArray Question(const QString &domain, int type, int id) {
	auto name = QUrl::toAce(domain);
	if (name.endsWith('.')) name.chop(1);
	if (name.isEmpty() || name.size() > 253) return {};
	auto wire = QByteArray();
	Append16(wire, id);
	Append16(wire, 0x100); // Recursion desired, as in dnsjava Message.newQuery.
	Append16(wire, 1);
	wire.append(QByteArray(6, char(0)));
	for (const auto &label : name.split('.')) {
		if (label.isEmpty() || label.size() > 63) return {};
		wire.append(char(label.size()));
		wire.append(label);
	}
	wire.append(char(0));
	Append16(wire, type);
	Append16(wire, 1);
	return wire;
}

class WireReader {
public:
	explicit WireReader(const QByteArray &wire) : wire(wire) {}
	int u16() {
		if (offset + 2 > wire.size()) { valid = false; return 0; }
		const auto value = (uchar(wire[offset]) << 8) | uchar(wire[offset + 1]);
		offset += 2;
		return value;
	}
	uint32 u32() {
		const auto hi = uint32(u16());
		return (hi << 16) | uint32(u16());
	}
	QString name() {
		auto result = QByteArray();
		auto cursor = offset;
		auto resume = -1;
		for (auto step = 0; step != 128; ++step) {
			if (cursor >= wire.size()) break;
			const auto count = uchar(wire[cursor++]);
			if ((count & 0xC0) == 0xC0) {
				if (cursor >= wire.size()) break;
				const auto pointer = ((count & 0x3F) << 8) | uchar(wire[cursor++]);
				if (pointer >= cursor - 2) break;
				if (resume < 0) resume = cursor;
				cursor = pointer;
			} else if (!count) {
				offset = resume < 0 ? cursor : resume;
				return QString::fromLatin1(result).toLower();
			} else if (count <= 63 && cursor + count <= wire.size()) {
				if (!result.isEmpty()) result.append('.');
				result.append(wire.constData() + cursor, count);
				cursor += count;
				if (result.size() > 253) break;
			} else {
				break;
			}
		}
		valid = false;
		return {};
	}
	const QByteArray &wire;
	int offset = 0;
	bool valid = true;
};

DnsResult Parse(const QByteArray &wire, const QString &domain, int type, int id) {
	if (wire.size() < 12 || wire.size() > 65535) return {};
	auto reader = WireReader(wire);
	if (reader.u16() != id) return {};
	const auto flags = reader.u16();
	if (!(flags & 0x8000) || (flags & 0x7A0F)) return {};
	const auto questions = reader.u16();
	const auto answers = reader.u16();
	reader.u16(); reader.u16();
	auto expected = QString::fromLatin1(QUrl::toAce(domain)).toLower();
	if (expected.endsWith('.')) expected.chop(1);
	if (questions != 1 || reader.name() != expected
		|| reader.u16() != type || reader.u16() != 1 || !reader.valid) return {};
	struct Record { QString owner; int type; QStringList data; uint32 ttl; };
	auto records = std::vector<Record>();
	for (auto i = 0; i != answers; ++i) {
		const auto owner = reader.name();
		const auto recordType = reader.u16();
		const auto recordClass = reader.u16();
		const auto ttl = reader.u32();
		const auto size = reader.u16();
		const auto finish = reader.offset + size;
		if (!reader.valid || finish > wire.size()) return {};
		auto data = QStringList();
		if (recordClass == 1) {
			if (recordType == 1 && size == 4) {
				data.push_back(QHostAddress(reader.u32()).toString());
			} else if (recordType == 28 && size == 16) {
				auto address = Q_IPV6ADDR();
				for (auto j = 0; j != 16; ++j) address[j] = uchar(wire[reader.offset++]);
				data.push_back(QHostAddress(address).toString());
			} else if (recordType == 5) {
				data.push_back(reader.name());
			} else if (recordType == 16) {
				while (reader.offset < finish) {
					const auto count = uchar(wire[reader.offset++]);
					if (reader.offset + count > finish) return {};
					data.push_back(QString::fromLatin1(wire.constData() + reader.offset, count));
					reader.offset += count;
				}
			}
		}
		if (!reader.valid || reader.offset > finish) return {};
		reader.offset = finish;
		records.push_back({ owner, recordType, std::move(data), ttl });
	}
	auto result = DnsResult();
	auto ttl = std::numeric_limits<uint32>::max();
	auto current = expected;
	for (auto depth = 0; depth != 16; ++depth) {
		auto next = QString();
		for (const auto &record : records) {
			if (record.owner != current || record.data.isEmpty()) continue;
			if (record.type == type) {
				result.records.append(record.data);
				ttl = std::min(ttl, record.ttl);
			} else if (record.type == 5) {
				next = record.data.front();
				ttl = std::min(ttl, record.ttl);
			}
		}
		if (!result.records.isEmpty() || next.isEmpty() || next == current) break;
		current = next;
	}
	if (result.records.isEmpty() && current != expected) result.canonicalName = current;
	result.expires = crl::now() + crl::time(ttl) * 1000;
	return result;
}

struct Query final : QObject {
	using QObject::QObject;
	std::vector<QPointer<QNetworkReply>> replies;
	Fn<void(DnsResult)> callback;
	bool finished = false;
	int remaining = 0;
	void finish(DnsResult result) {
		if (finished) return;
		finished = true;
		for (const auto &reply : replies) {
			if (!reply) continue;
			QObject::disconnect(reply, nullptr, this, nullptr);
			reply->abort();
			reply->deleteLater();
		}
		deleteLater();
		auto done = std::move(callback);
		done(std::move(result));
	}
	~Query() {
		for (const auto &reply : replies) {
			if (reply) {
				QObject::disconnect(reply, nullptr, this, nullptr);
				reply->abort();
				reply->deleteLater();
			}
		}
	}
};

} // namespace

DnsResolver::DnsResolver(QObject *parent) : QObject(parent), _manager(this) {
	_manager.setProxy(QNetworkProxy::NoProxy);
}

void DnsResolver::system(const QString &domain, Fn<void(DnsResult)> done) {
	QHostInfo::lookupHost(domain, this, [done = std::move(done)](const QHostInfo &info) {
		auto result = DnsResult();
		for (const auto &ip : info.addresses()) result.records.push_back(ip.toString());
		result.expires = crl::now() + (result.records.isEmpty() ? 0 : 300000);
		done(std::move(result));
	});
}

void DnsResolver::lookup(const QString &domain, Fn<void(DnsResult)> done) {
	if (Int(u"DnsType"_q) == 2) { system(domain, std::move(done)); return; }
	auto ipv4 = false;
	auto ipv6 = false;
	auto strangeIpv4 = false;
	for (const auto &network : QNetworkInterface::allInterfaces()) {
		if (!(network.flags() & QNetworkInterface::IsUp)
			|| (network.flags() & QNetworkInterface::IsLoopBack)) continue;
		for (const auto &entry : network.addressEntries()) {
			const auto ip = entry.ip();
			if (ip.isLoopback() || ip.isLinkLocal() || ip.isMulticast()) continue;
			if (ip.protocol() == QAbstractSocket::IPv6Protocol) ipv6 = true;
			else if (ip.protocol() == QAbstractSocket::IPv4Protocol) {
				if (ip.toString().startsWith(u"192.0.0."_q)) strangeIpv4 = true;
				else ipv4 = true;
			}
		}
	}
	const auto prefer6 = Bool(u"IPv6"_q);
	const auto type = !ipv4 ? 28 : !ipv6 ? 1
		: prefer6 ? 28 : strangeIpv4 ? 28 : 1;
	query(domain, type, [=, done = std::move(done)](DnsResult result) mutable {
		if (!result.records.isEmpty()) { done(std::move(result)); return; }
		if (ipv4 && ipv6 && strangeIpv4 && !prefer6) {
			query(domain, 1, [=, done = std::move(done)](DnsResult fallback) mutable {
				if (!fallback.records.isEmpty()) done(std::move(fallback));
				else system(domain, std::move(done));
			});
		} else {
			system(domain, std::move(done));
		}
	});
}

void DnsResolver::txt(const QString &domain, Fn<void(DnsResult)> done) {
	query(domain, 16, std::move(done));
}

void DnsResolver::query(const QString &domain, int type, Fn<void(DnsResult)> done, int depth) {
	const auto configuration = QString::number(Int(u"DnsType"_q)) + ':' + Get(u"CustomDoH"_q).toString();
	if (_configuration != configuration) { _cache.clear(); _configuration = configuration; }
	const auto key = std::make_pair(domain, type);
	if (const auto i = _cache.find(key); i != end(_cache) && i->second.expires > crl::now()) {
		const auto result = i->second;
		QTimer::singleShot(0, this, [done = std::move(done), result] { done(result); });
		return;
	}
	const auto id = int(base::RandomValue<uint16>());
	const auto wire = Question(domain, type, id);
	if (wire.isEmpty() || depth >= 16) {
		QTimer::singleShot(0, this, [done = std::move(done)] { done({}); });
		return;
	}
	const auto state = new Query(this);
	state->callback = [=, done = std::move(done)](DnsResult result) mutable {
		if (!result.records.isEmpty()) {
			if (_configuration == configuration) _cache[key] = result;
			done(std::move(result));
		} else if (!result.canonicalName.isEmpty()) {
			query(result.canonicalName, type, std::move(done), depth + 1);
		} else {
			done({});
		}
	};
	const auto providers = Providers();
	state->remaining = int(providers.size());
	for (const auto &provider : providers) {
		auto request = QNetworkRequest(provider);
		request.setRawHeader("accept", "application/dns-message");
		request.setRawHeader("content-type", "application/dns-message");
		request.setTransferTimeout(5000);
		const auto reply = _manager.post(request, wire);
		state->replies.push_back(reply);
		connect(reply, &QNetworkReply::readyRead, state, [=] {
			if (reply->bytesAvailable() > 65535) reply->abort();
		});
		connect(reply, &QNetworkReply::finished, state, [=] {
			if (state->finished) return;
			auto result = reply->error() == QNetworkReply::NoError
				? Parse(reply->readAll(), domain, type, id) : DnsResult();
			if (!result.records.isEmpty() || !result.canonicalName.isEmpty()) {
				state->finish(std::move(result));
			} else if (!--state->remaining) {
				state->finish({});
			}
		});
	}
	QTimer::singleShot(5000, state, [=] { state->finish({}); });
}

} // namespace Unigram::General
