#include "unigram/settings/server_sync_resume.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <cstdio>
#include <cstdlib>

namespace {

namespace Wire = Unigram::ServerSync::Wire;
namespace Resume = Unigram::ServerSync::Resume;
namespace Client = Unigram::Sync::Client;
using Object = QJsonObject;

void Check(bool condition, const char *name) {
	if (!condition) {
		std::fprintf(stderr, "FAILED: %s\n", name);
		std::exit(1);
	}
}

template <typename Callback>
void Rejected(Callback callback, const char *name) {
	try {
		callback();
	} catch (const Wire::InvalidData &) {
		return;
	}
	Check(false, name);
}

Object EmptyCheckpoint() {
	return {
		{ u"revision"_q, u"0"_q },
		{ u"sequence"_q, u"0"_q },
		{ u"cursors"_q, Object() },
		{ u"review"_q, true },
	};
}

} // namespace

int main(int argc, char **argv) {
	const auto application = QCoreApplication(argc, argv);
	const auto account = Unigram::Sync::File::Account{ 123456, false };
	auto config = Wire::Keys(account);
	config[u"profile_id"_q] = Wire::RandomId();
	config[u"generation"_q] = Wire::RandomId();
	config[u"bootstrap_operation"_q] = Wire::RandomId();
	config[u"ticket"_q] = Wire::RandomId();
	config[u"key_epoch"_q] = u"1"_q;
	config[u"mode_epoch"_q] = u"1"_q;
	config[u"owner_seed"_q] = config[u"device_seed"_q];
	config[u"owner_public_key"_q] = config[u"device_public_key"_q];
	config[u"root_key"_q] = QString::fromLatin1(Wire::Random(32).toBase64());
	const auto control = Wire::Bootstrap(config)[u"control"_q].toObject();
	const auto writers = Wire::VerifyControl(config, control, 1);
	const auto device = config[u"device_id"_q].toString();
	const auto field = std::string("general.AlwaysShowDownloadIcon");
	const auto remote = Client::Entries{
		{ field, { 7, device.toStdString(), true } },
	};
	const auto encoded = Client::Encode(account, Unigram::Sync::Contracts::Platform::Desktop, remote);
	Check(encoded.has_value(), "fixture settings use the real shared codec");
	const auto envelope = Wire::Envelope(config, Wire::Array(*encoded), 34, 35);
	const auto head = Object{
		{ u"device_id"_q, device },
		{ u"revision"_q, u"35"_q },
		{ u"sequence"_q, u"35"_q },
		{ u"sha256"_q, QString::fromLatin1(Wire::Hash(Wire::Raw(envelope, "payload")).toHex()) },
	};
	const auto state = Object{
		{ u"heads"_q, QJsonArray{ head } },
		{ u"resume"_q, Object{ { u"device_id"_q, device }, { u"head"_q, head } } },
	};
	auto metadata = EmptyCheckpoint();
	Check(Resume::CanRestore(config, metadata, state), "server authorizes recovery for the authenticated device");
	try {
		const auto entries = Resume::ReceiveEnvelope(config, envelope, head, writers, metadata, true);
		Check(entries.size() == 1 && metadata[u"sequence"_q] == u"35"_q
			&& metadata[u"revision"_q] == u"35"_q && metadata[u"review"_q].toBool(),
			"lost checkpoint resumes at signed sequence 35 and retains review");
		Client::State local;
		local.entries[field] = { 50, device.toStdString(), false };
		Check(local.merge(entries) && !std::get<bool>(local.entries[field].value),
			"receiving a recovered envelope preserves a newer queued local edit");
		const auto next = Wire::Envelope(config, Wire::Array(*encoded), Wire::Number(metadata, "revision"),
			Wire::Number(metadata, "sequence") + 1);
		Check(Wire::Number(next, "expected_revision") == 35 && Wire::Number(next, "sequence") == 36,
			"next upload continues the existing signed device slot");
	} catch (const Wire::InvalidData &) {
		Check(false, "valid lost checkpoint must resume instead of returning unavailable");
	}
	metadata = EmptyCheckpoint();
	auto legacy = state;
	legacy.remove(u"resume"_q);
	Check(Resume::CanRestore(config, metadata, legacy), "older servers support verified recovery through heads");
	auto mismatched = state;
	mismatched[u"resume"_q] = Object{ { u"device_id"_q, Wire::RandomId() }, { u"head"_q, head } };
	Rejected([&] { return Resume::CanRestore(config, metadata, mismatched); }, "another device cannot supply the recovery hint");
	auto damaged = envelope;
	auto signature = Wire::Raw(damaged, "signature");
	signature[0] ^= 1;
	damaged[u"signature"_q] = QString::fromLatin1(signature.toBase64());
	const auto before = metadata;
	Rejected([&] { return Resume::ReceiveEnvelope(config, damaged, head, writers, metadata, true); }, "bad signature cannot restore counters");
	Check(metadata == before, "failed authentication leaves checkpoint unchanged");
	Rejected([&] { return Resume::ReceiveEnvelope(config, envelope, head, {}, metadata, true); }, "revoked writer cannot restore counters");
	auto wrongAccount = config;
	Wire::Bind(wrongAccount, { account.userId + 1, false });
	Rejected([&] { return Resume::ReceiveEnvelope(wrongAccount, envelope, head, writers, metadata, true); }, "another Telegram account cannot recover this envelope");
	auto wrongKey = config;
	wrongKey[u"root_key"_q] = QString::fromLatin1(Wire::Random(32).toBase64());
	Rejected([&] { return Resume::ReceiveEnvelope(wrongKey, envelope, head, writers, metadata, true); }, "a valid signature without the root key cannot recover counters");
	metadata[u"revision"_q] = u"10"_q;
	metadata[u"sequence"_q] = u"10"_q;
	Check(!Resume::CanRestore(config, metadata, state), "a known device history retains strict reconciliation");
	Rejected([&] { return Resume::ReceiveEnvelope(config, envelope, head, writers, metadata, false); }, "unexplained advancement of known history is rejected");
	metadata[u"revision"_q] = u"36"_q;
	metadata[u"sequence"_q] = u"36"_q;
	Rejected([&] { return Resume::ReceiveEnvelope(config, envelope, head, writers, metadata, true); }, "recovery never lowers known counters");
	metadata = EmptyCheckpoint();
	metadata[u"pending"_q] = Object{ { u"sequence"_q, u"36"_q }, { u"payload"_q, u"pending"_q } };
	Check(!Resume::CanRestore(config, metadata, state), "an unresolved upload is not a lost empty checkpoint");
	Rejected([&] { return Resume::ReceiveEnvelope(config, envelope, head, writers, metadata, true); }, "recovery must not discard a pending upload");
	metadata[u"revision"_q] = u"34"_q;
	metadata[u"sequence"_q] = u"34"_q;
	metadata[u"pending"_q] = envelope;
	metadata[u"pending_hash"_q] = u"confirmed"_q;
	const auto acknowledged = Resume::ReceiveEnvelope(config, envelope, head, writers, metadata, false);
	Check(!acknowledged.empty() && !metadata.contains(u"pending"_q) && metadata[u"sent_hash"_q] == u"confirmed"_q,
		"lost upload acknowledgements retain their existing recovery path");
	std::puts("sync resume: signed sequence recovery, account/key isolation, local edits and strict replay checks passed");
}
