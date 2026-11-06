#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <algorithm>
#include <vector>

namespace Unigram::History {

constexpr auto kMaxRecords = 65536;
constexpr auto kDefaultBytes = 16 * 1024 * 1024;
constexpr auto kMaxBytes = 256 * 1024 * 1024;
constexpr auto kMaxMessageBytes = 256 * 1024;

inline bool SaveDeleted(bool enabled, int mode, bool outgoing) {
	return enabled && (mode == 0 || (mode == 1 && !outgoing));
}

struct Record {
	int kind = 0;
	quint64 peer = 0;
	int message = 0;
	int topic = 0;
	qint64 savedAt = 0;
	qint64 sentAt = 0;
	bool channel = false;
	QString author;
	QString text;
	QString media;
	QByteArray payload;
};

inline bool SameMessage(const Record &a, const Record &b) {
	return a.peer == b.peer && a.message == b.message;
}

inline void Add(std::vector<Record> &records, Record record) {
	for (auto i = records.begin(); i != records.end();) {
		if (i->kind != record.kind || !SameMessage(*i, record)) {
			++i;
		} else if (record.kind == 2) {
			if (i->text == record.text && i->payload == record.payload) {
				return;
			}
			++i;
		} else {
			i = records.erase(i);
		}
	}
	records.push_back(std::move(record));
}

inline QByteArray Serialize(const std::vector<Record> &records, quint64 owner) {
	auto array = QJsonArray();
	for (const auto &record : records) {
		array.push_back(QJsonObject{
			{ u"kind"_q, record.kind },
			{ u"peer"_q, QString::number(record.peer) },
			{ u"message"_q, record.message },
			{ u"topic"_q, record.topic },
			{ u"savedAt"_q, record.savedAt },
			{ u"sentAt"_q, record.sentAt },
			{ u"channel"_q, record.channel },
			{ u"author"_q, record.author },
			{ u"text"_q, record.text },
			{ u"media"_q, record.media },
			{ u"payload"_q, QString::fromLatin1(record.payload.toBase64()) },
		});
	}
	return QJsonDocument(QJsonObject{
		{ u"version"_q, 1 },
		{ u"owner"_q, QString::number(owner) },
		{ u"records"_q, array },
	}).toJson(QJsonDocument::Compact);
}

inline bool Deserialize(const QByteArray &bytes, quint64 owner, std::vector<Record> &records) {
	if (bytes.size() > kMaxBytes) {
		return false;
	}
	auto error = QJsonParseError();
	const auto document = QJsonDocument::fromJson(bytes, &error);
	const auto root = document.object();
	if (error.error != QJsonParseError::NoError
		|| root[u"version"_q].toInt() != 1
		|| root[u"owner"_q].toString() != QString::number(owner)
		|| !root[u"records"_q].isArray()) {
		return false;
	}
	const auto array = root[u"records"_q].toArray();
	if (array.size() > kMaxRecords) {
		return false;
	}
	auto result = std::vector<Record>();
	for (const auto &value : array) {
		const auto entry = value.toObject();
		auto valid = false;
		auto record = Record{
			.kind = entry[u"kind"_q].toInt(-1),
			.peer = entry[u"peer"_q].toString().toULongLong(&valid),
			.message = entry[u"message"_q].toInt(),
			.topic = entry[u"topic"_q].toInt(),
			.savedAt = entry[u"savedAt"_q].toInteger(),
			.sentAt = entry[u"sentAt"_q].toInteger(),
			.channel = entry[u"channel"_q].toBool(),
			.author = entry[u"author"_q].toString(),
			.text = entry[u"text"_q].toString(),
			.media = entry[u"media"_q].toString(),
			.payload = QByteArray::fromBase64(entry[u"payload"_q].toString().toLatin1()),
		};
		if (!valid || !record.peer || record.message <= 0
			|| record.kind < 0 || record.kind > 3
			|| record.payload.size() > kMaxMessageBytes) {
			return false;
		}
		result.push_back(std::move(record));
	}
	records = std::move(result);
	return true;
}

inline bool Prune(
		std::vector<Record> &records,
		qint64 now,
		int days,
		quint64 owner,
		int limitBytes = kDefaultBytes) {
	if (limitBytes < 1024 * 1024 || limitBytes > kMaxBytes) {
		return false;
	}
	std::erase_if(records, [&](const Record &record) {
		return record.kind != 3 && record.savedAt < now - days * qint64(86400);
	});
	auto sizes = std::vector<qsizetype>();
	sizes.reserve(records.size());
	const auto headerBytes = Serialize({}, owner).size();
	auto bytes = headerBytes;
	for (const auto &record : records) {
		const auto size = Serialize({ record }, owner).size()
			- headerBytes + 1;
		sizes.push_back(size);
		bytes += size;
	}
	auto remaining = records.size();
	auto index = size_t(0);
	std::erase_if(records, [&](const Record &record) {
		const auto size = sizes[index++];
		if (record.kind == 3 || (remaining <= kMaxRecords && bytes <= limitBytes - 1024)) {
			return false;
		}
		--remaining;
		bytes -= size;
		return true;
	});
	return remaining <= kMaxRecords && bytes <= limitBytes - 1024;
}

} // namespace Unigram::History
