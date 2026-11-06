#pragma once

#include <QtCore/QJsonObject>
#include <QtNetwork/QNetworkAccessManager>

namespace Unigram::ServerSync {

struct Reply {
	int status = 0;
	QByteArray etag;
	QJsonObject body;
	QString error;
};

class Http final : public QObject {
public:
	explicit Http(QJsonObject config, QObject *parent = nullptr);
	~Http() override;
	void request(QByteArray method, QString path, QJsonObject body, QByteArray etag, Fn<void(Reply)> done);
	void watch(QString path, Fn<void()> changed, Fn<void(int)> closed);
	void cancel();
	[[nodiscard]] static bool ValidOrigin(const QUrl &url);
private:
	bool route(const QUrl &url);
	QJsonObject _config;
	QNetworkAccessManager _network;

};

} // namespace Unigram::ServerSync
