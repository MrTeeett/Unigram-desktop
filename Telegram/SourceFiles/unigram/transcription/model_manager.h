#pragma once

#include "unigram/contracts/unigram_local_transcription.h"
#include "rpl/event_stream.h"

#include <QtCore/QFile>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QUrl>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <atomic>
#include <vector>

class QNetworkReply;

namespace Unigram::Transcription {

[[nodiscard]] QString Text(const char *key);
[[nodiscard]] const Model &SelectedModel();
[[nodiscard]] const Model &RecommendedModel();
[[nodiscard]] QString ModelName(const Model &model);
[[nodiscard]] std::vector<const Model*> ModelChoices();
[[nodiscard]] std::vector<const Model*> OtherModels();
[[nodiscard]] QString ModelPath(const Model &model);
[[nodiscard]] bool Installed(const Model &model);
[[nodiscard]] bool Supported(const Model &model);
[[nodiscard]] QByteArray ModelFileStamp(const QFile &file);
[[nodiscard]] QByteArray HashModel(QFile &file, const std::atomic_bool *cancelled = nullptr);

class ModelManager final : public QObject {
public:
	static ModelManager &Instance();
	~ModelManager() override;

	void download(const Model &model);
	void pause(const Model &model);
	void remove(const Model &model);
	void select(const Model &model);
	[[nodiscard]] bool busy(const Model &model) const;
	[[nodiscard]] QString status(const Model &model) const;
	[[nodiscard]] qint64 downloadedBytes(const Model &model) const;
	[[nodiscard]] QString downloadDetails(const Model &model) const;
	[[nodiscard]] rpl::producer<> changes() const;
	[[nodiscard]] rpl::producer<QString> errors() const;

private:
	ModelManager();
	void request(const QUrl &url, int redirects);
	void consume();
	void finished(int redirects);
	void verify();
	void finish(const QString &error = {});
	bool route(const QUrl &url);

	QNetworkAccessManager _network;
	QPointer<QNetworkReply> _reply;
	QFile _partial;
	QTimer _timeout;
	QTimer _progressTimer;
	QElapsedTimer _downloadClock;
	const Model *_model = nullptr;
	QString _error;
	qint64 _offset = 0;
	qint64 _downloadedBytes = 0;
	qint64 _initialBytes = 0;
	qint64 _lastDataAt = 0;
	bool _headersChecked = false;
	bool _cancelled = false;
	bool _deleteRequested = false;
	bool _verifying = false;
	rpl::event_stream<> _changes;
	rpl::event_stream<QString> _errors;

};

} // namespace Unigram::Transcription
