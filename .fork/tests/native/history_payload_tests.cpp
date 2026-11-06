#include "mtproto/core_types.h"
#include "scheme.h"
#include <cstdio>
#include <cstdlib>
#include <optional>
#include "history_payload_function.h"

namespace {

void Check(bool value, const char *message) {
	if (!value) {
		std::fprintf(stderr, "FAILED: %s\n", message);
		std::exit(1);
	}
}

QByteArray Payload(mtpPrime header, mtpPrime flags = 1 << 4) {
	const auto words = QVector<mtpPrime>{
		mtpPrime(mtpc_message), 1 << 3, 0, 1,
		mtpPrime(mtpc_peerUser), 42, 0,
		header, flags, 6, 123, 0,
	};
	return QByteArray(reinterpret_cast<const char*>(words.constData()), words.size() * sizeof(mtpPrime));
}

} // namespace

int main() {
	constexpr auto legacy = mtpPrime(0x1b97dd66);
	const auto current = Payload(mtpPrime(mtpc_messageReplyHeader));
	const auto old = Payload(legacy);
	const auto saved = old;
	auto oldWords = QVector<mtpPrime>(old.size() / sizeof(mtpPrime));
	memcpy(oldWords.data(), old.constData(), old.size());
	const auto oldStart = oldWords.constData();
	auto oldFrom = oldStart;
	auto raw = MTPMessage();
	Check(!raw.read(oldFrom, oldStart + oldWords.size()) && oldFrom == oldStart + 8,
		"upstream parser rejects legacy reply exactly at its constructor");
	for (const auto &payload : { current, old }) {
		const auto message = ReadPayload(payload);
		Check(message && message->type() == mtpc_message, "current and legacy replies decode");
		const auto &data = message->c_message();
		Check(data.vid().v == 1 && data.vpeer_id().c_peerUser().vuser_id().v == 42,
			"message identity survives");
		Check(data.vreply_to() && data.vreply_to()->c_messageReplyHeader().vreply_to_msg_id()->v == 6,
			"reply target survives");
	}
	Check(old == saved, "archive bytes are never modified");
	Check(!ReadPayload(Payload(legacy, (1 << 4) | (1 << 14))), "legacy header cannot claim new rich quote fields");
	Check(!ReadPayload(Payload(legacy, (1 << 4) | (1 << 30))), "unknown legacy flags rejected");
	Check(!ReadPayload(Payload(0x12345678)), "unknown constructors rejected");
	Check(!ReadPayload(old.left(old.size() - 4)), "truncated legacy reply rejected");
	Check(!ReadPayload(old + QByteArray(4, '\0')), "trailing words rejected");
	Check(!ReadPayload(old.left(old.size() - 1)), "unaligned payload rejected");
	Check(!ReadPayload({}), "empty payload rejected");
	std::puts("History payload: current/legacy replies, identity, immutable bytes and malformed inputs passed");
}
