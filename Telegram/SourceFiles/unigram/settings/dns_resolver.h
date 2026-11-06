#pragma once

#include <QtCore/QObject>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QHostInfo>
#include <map>

namespace Unigram::General {

struct DnsResult {
	QStringList records;
	QString canonicalName;
	crl::time expires = 0;
};

// NagramX DnsFactory transport for the Qt event loop.
class DnsResolver final : public QObject {
public:
	explicit DnsResolver(QObject *parent);
	void lookup(const QString &domain, Fn<void(DnsResult)> done);
	void txt(const QString &domain, Fn<void(DnsResult)> done);
private:
	void query(const QString &domain, int type, Fn<void(DnsResult)> done, int depth = 0);
	void system(const QString &domain, Fn<void(DnsResult)> done);
	QNetworkAccessManager _manager;
	QString _configuration;
	std::map<std::pair<QString, int>, DnsResult> _cache;
};

} // namespace Unigram::General
