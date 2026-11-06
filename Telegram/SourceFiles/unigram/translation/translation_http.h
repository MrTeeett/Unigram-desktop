#pragma once
#include "unigram/translation/donor_protocol.h"
#include <QtNetwork/QNetworkAccessManager>
class QNetworkReply;
namespace Unigram::Translation {
class TranslationHttp final : public QObject {
public:
	explicit TranslationHttp(QObject *parent = nullptr);
	~TranslationHttp() override;
	QNetworkReply *send(WireRequest request, Fn<void(QByteArray, int, QUrl)> done);
	void cancel(uint64 peerId = 0);
private:
	bool route(const QUrl &url);
	QNetworkAccessManager _network;
};
} // namespace Unigram::Translation
