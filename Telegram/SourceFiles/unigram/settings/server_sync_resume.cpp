#include "unigram/settings/server_sync_resume.h"

#include <QtCore/QJsonArray>

namespace Unigram::ServerSync::Resume {

bool CanRestore(
		const Wire::Object &config,
		const Wire::Object &metadata,
		const Wire::Object &serverState) {
	if (Wire::Number(metadata, "revision") != 0
		|| Wire::Number(metadata, "sequence") != 0
		|| !metadata[u"cursors"_q].isObject()
		|| !metadata[u"cursors"_q].toObject().isEmpty()
		|| metadata.contains(u"pending"_q)
		|| metadata.contains(u"abandoned"_q)) {
		return false;
	}
	const auto device = config[u"device_id"_q].toString();
	auto ownHead = Wire::Object();
	for (const auto value : serverState[u"heads"_q].toArray()) {
		const auto head = value.toObject();
		if (head[u"device_id"_q].toString() == device) {
			if (!ownHead.isEmpty()) Wire::Invalid();
			ownHead = head;
		}
	}
	if (serverState.contains(u"resume"_q)) {
		const auto resume = serverState[u"resume"_q].toObject();
		const auto head = resume[u"head"_q];
		if (resume[u"device_id"_q].toString() != device
			|| (ownHead.isEmpty() ? !head.isNull() : !head.isObject() || head.toObject() != ownHead)) {
			Wire::Invalid();
		}
	}
	return !ownHead.isEmpty();
}

Sync::Client::Entries ReceiveEnvelope(
		const Wire::Object &config,
		const Wire::Object &envelope,
		const Wire::Object &head,
		const std::map<std::string, QByteArray> &writers,
		Wire::Object &metadata,
		bool restore) {
	auto entries = Wire::Open(config, envelope, head, writers);
	if (head[u"device_id"_q] != config[u"device_id"_q]) return entries;
	const auto sequence = Wire::Number(head, "sequence");
	const auto revision = Wire::Number(head, "revision");
	if (sequence < Wire::Number(metadata, "sequence")
		|| revision < Wire::Number(metadata, "revision")) {
		Wire::Invalid();
	}
	auto updated = metadata;
	const auto pending = updated.value(u"pending"_q).toObject();
	if (!pending.isEmpty() && pending[u"sequence"_q] == head[u"sequence"_q]
		&& pending[u"payload"_q] == envelope[u"payload"_q]) {
		updated[u"sent_hash"_q] = updated.value(u"pending_hash"_q);
		updated.remove(u"pending"_q);
	} else if (sequence > Wire::Number(updated, "sequence")) {
		const auto abandoned = updated.value(u"abandoned"_q).toObject();
		if (!abandoned.isEmpty() && abandoned[u"payload"_q] == envelope[u"payload"_q]) {
			updated.remove(u"pending"_q);
			updated.remove(u"abandoned"_q);
		} else if (restore && Wire::Number(updated, "sequence") == 0
			&& Wire::Number(updated, "revision") == 0
			&& !updated.contains(u"pending"_q)
			&& !updated.contains(u"abandoned"_q)) {
			updated[u"review"_q] = true;
			updated.remove(u"policy"_q);
		} else {
			Wire::Invalid();
		}
	}
	updated[u"revision"_q] = head[u"revision"_q];
	updated[u"sequence"_q] = head[u"sequence"_q];
	metadata = std::move(updated);
	return entries;
}

} // namespace Unigram::ServerSync::Resume
