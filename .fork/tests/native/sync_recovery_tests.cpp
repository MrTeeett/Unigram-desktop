#include "unigram/settings/server_sync_recovery.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>
#include <cstdio>
#include <cstdlib>

namespace {

namespace Wire = Unigram::ServerSync::Wire;
namespace Recovery = Unigram::ServerSync::Recovery;
namespace Client = Unigram::Sync::Client;
using Object = QJsonObject;

void Check(bool value, const char *name) {
	if (value) return;
	std::fprintf(stderr, "FAILED: %s\n", name);
	std::exit(1);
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
	config[u"connected"_q] = true;
	const auto original = Wire::Bootstrap(config)[u"control"_q].toObject();
	auto remote = Object{
		{ u"version"_q, 1 },
		{ u"account_scope"_q, Wire::Scope(account) },
		{ u"generation"_q, config[u"generation"_q] },
		{ u"pin"_q, QString(64, u'a') },
		{ u"wrapping_key"_q, QString::fromLatin1(Wire::Random(32).toBase64()) },
	};
	const auto backup = Recovery::Backup(config, account, remote);
	remote[u"backup"_q] = backup[u"backup"_q];
	remote[u"state"_q] = Object{
		{ u"control"_q, original },
		{ u"revision"_q, u"1"_q },
	};
	auto fresh = Object();
	const auto enrollment = Recovery::Enroll(fresh, account, remote);
	Check(fresh[u"root_key"_q] == config[u"root_key"_q]
		&& fresh[u"owner_seed"_q] == config[u"owner_seed"_q]
		&& fresh[u"profile_id"_q] == config[u"profile_id"_q]
		&& fresh[u"device_id"_q] != config[u"device_id"_q],
		"root restores the same group with a fresh device identity");
	const auto joined = enrollment[u"control"_q].toObject();
	const auto writers = Wire::VerifyControl(fresh, joined, 2);
	Check(writers.size() == 2, "existing owner and recovered device remain writers");
	const auto field = std::string("general.AlwaysShowDownloadIcon");
	const auto entries = Client::Entries{
		{ field, { 7, config[u"device_id"_q].toString().toStdString(), true } },
	};
	const auto encoded = Client::Encode(account, Unigram::Sync::Contracts::Platform::Desktop, entries);
	Check(encoded.has_value(), "real settings codec accepts the fixture");
	const auto envelope = Wire::Envelope(config, Wire::Array(*encoded), 0, 1);
	const auto head = Object{
		{ u"device_id"_q, config[u"device_id"_q] },
		{ u"revision"_q, u"1"_q },
		{ u"sequence"_q, u"1"_q },
		{ u"sha256"_q, QString::fromLatin1(Wire::Hash(Wire::Raw(envelope, "payload")).toHex()) },
	};
	const auto received = Wire::Open(fresh, envelope, head, writers);
	Check(received.size() == 1 && std::get<bool>(received.at(field).value),
		"recovered keys decrypt settings published by the existing device");
	auto committed = remote;
	committed[u"state"_q] = Object{{ u"control"_q, joined }, { u"revision"_q, u"2"_q }};
	Check(Recovery::Enroll(fresh, account, committed) == enrollment,
		"lost root acknowledgement reuses the persisted device and operation");
	auto damaged = remote;
	auto copy = damaged[u"backup"_q].toObject();
	auto box = Wire::Raw(copy, "box");
	box[0] ^= 1;
	copy[u"box"_q] = QString::fromLatin1(box.toBase64());
	damaged[u"backup"_q] = copy;
	Rejected([&] { auto target = Object(); return Recovery::Enroll(target, account, damaged); },
		"tampered copy is rejected");
	Rejected([&] { auto target = Object(); return Recovery::Enroll(target, { 123457, false }, remote); },
		"another Telegram account cannot restore the copy");
	Rejected([&] { auto target = Object(); return Recovery::Enroll(target, { 123456, true }, remote); },
		"test and production Telegram accounts remain distinct");
	auto cleared = original;
	cleared[u"operation_id"_q] = Wire::RandomId();
	cleared[u"mode_epoch"_q] = u"2"_q;
	cleared[u"expected_revision"_q] = u"1"_q;
	cleared[u"signature"_q] = QString::fromLatin1(Wire::Sign(config, "owner_seed", Wire::ControlBytes(cleared)).toBase64());
	auto afterClear = remote;
	afterClear[u"state"_q] = Object{{ u"control"_q, cleared }, { u"revision"_q, u"2"_q }};
	auto cleanDevice = Object();
	const auto cleanEnrollment = Recovery::Enroll(cleanDevice, account, afterClear);
	Check(cleanDevice[u"mode_epoch"_q] == u"2"_q
		&& !Wire::VerifyControl(cleanDevice, cleanEnrollment[u"control"_q].toObject(), 3).empty(),
		"settings clear uses the current mode epoch with the existing recovery key");
	auto rotated = original;
	rotated[u"operation_id"_q] = Wire::RandomId();
	rotated[u"expected_revision"_q] = u"1"_q;
	rotated[u"key_epoch"_q] = u"2"_q;
	rotated[u"signature"_q] = QString::fromLatin1(Wire::Sign(config, "owner_seed", Wire::ControlBytes(rotated)).toBase64());
	auto stale = remote;
	stale[u"state"_q] = Object{{ u"control"_q, rotated }, { u"revision"_q, u"2"_q }};
	Rejected([&] { auto target = Object(); return Recovery::Enroll(target, account, stale); },
		"key rotation invalidates stale recovery keys");
	if (argc > 1) {
		auto output = QSaveFile(QString::fromLocal8Bit(argv[1]));
		const auto fixture = QJsonDocument(Object{
			{ u"config"_q, config }, { u"remote"_q, remote },
			{ u"envelope"_q, envelope }, { u"head"_q, head },
		}).toJson(QJsonDocument::Compact);
		Check(output.open(QIODevice::WriteOnly)
			&& output.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
			&& output.write(fixture) == fixture.size()
			&& output.commit(), "write synthetic Qt/Java interoperability fixture");
	}
	std::puts("sync recovery: account isolation, keys/settings restoration, tamper and retry cases passed");
}
