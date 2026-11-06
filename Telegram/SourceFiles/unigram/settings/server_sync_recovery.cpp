#include "unigram/settings/server_sync_recovery.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>

namespace Unigram::ServerSync::Recovery {
namespace {

using Object = Wire::Object;
using namespace std::literals;

void CheckRemote(const Object &remote, Sync::File::Account account) {
	if (remote[u"version"_q].toInt() != 1
		|| remote[u"account_scope"_q].toString() != Wire::Scope(account)
		|| !Sync::Client::ValidId(remote[u"generation"_q].toString().toStdString())
		|| !QRegularExpression(u"^[0-9a-f]{64}$"_q).match(remote[u"pin"_q].toString()).hasMatch()
		|| Wire::Raw(remote, "wrapping_key").size() != 32) {
		Wire::Invalid();
	}
}

QByteArray AAD(const Object &copy) {
	auto writer = Sync::Client::Writer("NX-ROOT-RECOVERY-BOX\0v1\0"sv);
	for (const auto key : { "account_scope", "profile_id", "generation" }) {
		const auto id = copy[QLatin1String(key)].toString();
		if (!Sync::Client::ValidId(id.toStdString())) Wire::Invalid();
		writer.Field(id.toStdString());
	}
	return Wire::Array(writer.Counter(Wire::Number(copy, "key_epoch"))
		.Field(Wire::Vector(Wire::Raw(copy, "owner_public_key"))).Finish());
}

void CheckKeys(const Object &config) {
	auto seed = Wire::Raw(config, "owner_seed");
	auto root = Wire::Raw(config, "root_key");
	auto key = QByteArray(32, '\0');
	const auto valid = seed.size() == 32 && root.size() == 32
		&& unigram_sync_public(reinterpret_cast<const unsigned char*>(seed.constData()),
			reinterpret_cast<unsigned char*>(key.data())) == 0
		&& key == Wire::Raw(config, "owner_public_key");
	Wire::Wipe(seed);
	Wire::Wipe(root);
	if (!valid) Wire::Invalid();
}

} // namespace

Object Backup(const Object &config, Sync::File::Account account, const Object &remote) {
	CheckRemote(remote, account);
	if (!config[u"connected"_q].toBool()
		|| config[u"access_revoked"_q].toBool()
		|| config[u"generation"_q] != remote[u"generation"_q]) {
		return {};
	}
	if (!Wire::Account(config).matches(account)) Wire::Invalid();
	CheckKeys(config);
	auto copy = Object{
		{ u"version"_q, 1 },
		{ u"account_scope"_q, remote[u"account_scope"_q] },
	};
	auto share = Object{{ u"version"_q, 1 }};
	Wire::Bind(share, account);
	for (const auto key : { "profile_id", "generation", "key_epoch", "owner_public_key" }) {
		copy[QLatin1String(key)] = config[QLatin1String(key)];
		share[QLatin1String(key)] = config[QLatin1String(key)];
	}
	for (const auto key : { "root_key", "owner_seed", "mode_epoch" }) {
		share[QLatin1String(key)] = config[QLatin1String(key)];
	}
	auto plaintext = QJsonDocument(share).toJson(QJsonDocument::Compact);
	const auto box = Wire::Crypt(remote, "wrapping_key", 2, AAD(copy), plaintext, true);
	Wire::Wipe(plaintext);
	copy[u"box"_q] = QString::fromLatin1(box.toBase64());
	return {
		{ u"account_scope"_q, remote[u"account_scope"_q] },
		{ u"backup"_q, copy },
		{ u"proof"_q, Object{
			{ u"profile_id"_q, config[u"profile_id"_q] },
			{ u"generation"_q, config[u"generation"_q] },
			{ u"device_id"_q, config[u"device_id"_q] },
			{ u"token"_q, config[u"token"_q] },
		} },
	};
}

Object Enroll(Object &config, Sync::File::Account account, const Object &remote) {
	CheckRemote(remote, account);
	const auto copy = remote[u"backup"_q].toObject();
	if (copy[u"version"_q].toInt() != 1
		|| copy[u"account_scope"_q] != remote[u"account_scope"_q]
		|| copy[u"generation"_q] != remote[u"generation"_q]) {
		Wire::Invalid();
	}
	auto plaintext = Wire::Crypt(remote, "wrapping_key", 2, AAD(copy), Wire::Raw(copy, "box"), false);
	const auto share = QJsonDocument::fromJson(plaintext).object();
	Wire::Wipe(plaintext);
	if (share[u"version"_q].toInt() != 1 || !Wire::Account(share).matches(account)) Wire::Invalid();
	for (const auto key : { "profile_id", "generation", "key_epoch", "owner_public_key" }) {
		if (share[QLatin1String(key)] != copy[QLatin1String(key)]) Wire::Invalid();
	}
	CheckKeys(share);
	if (config[u"connected"_q].toBool()) Wire::Invalid();
	if (!config.contains(u"recovery_control"_q)
		|| config[u"profile_id"_q] != copy[u"profile_id"_q]
		|| config[u"generation"_q] != copy[u"generation"_q]) {
		const auto administration = config[u"administration"_q];
		config = Wire::Keys(account);
		if (administration.isObject()) {
			config[u"administration"_q] = administration;
			config[u"administration_dirty"_q] = true;
		}
	}
	for (const auto key : { "profile_id", "generation", "key_epoch", "owner_public_key", "root_key", "owner_seed", "mode_epoch" }) {
		config[QLatin1String(key)] = share[QLatin1String(key)];
	}
	const auto state = remote[u"state"_q].toObject();
	auto control = state[u"control"_q].toObject();
	const auto revision = Wire::Number(state, "revision");
	auto verifier = config;
	verifier[u"device_id"_q] = control[u"owner_device_id"_q];
	for (const auto value : control[u"members"_q].toArray()) {
		const auto member = value.toObject();
		if (member[u"device_id"_q] == verifier[u"device_id"_q]) {
			verifier[u"device_public_key"_q] = member[u"public_key"_q];
		}
	}
	if (Wire::VerifyControl(verifier, control, revision, true).empty() || revision == INT64_MAX) Wire::Invalid();
	config[u"mode_epoch"_q] = control[u"mode_epoch"_q];
	const auto pending = config[u"recovery_control"_q].toObject();
	auto members = control[u"members"_q].toArray();
	auto enrolled = false;
	for (const auto value : members) {
		const auto member = value.toObject();
		if (member[u"device_id"_q] != config[u"device_id"_q]) continue;
		if (pending.isEmpty()
			|| member[u"public_key"_q] != config[u"device_public_key"_q]
			|| member[u"role"_q].toString() != u"writer"_q) {
			Wire::Invalid();
		}
		enrolled = true;
	}
	if (!enrolled) {
		members.append(Object{
			{ u"device_id"_q, config[u"device_id"_q] },
			{ u"public_key"_q, config[u"device_public_key"_q] },
			{ u"role"_q, u"writer"_q },
		});
		control[u"members"_q] = members;
		control[u"operation_id"_q] = Wire::RandomId();
		control[u"expected_revision"_q] = QString::number(revision);
		control.remove(u"new_owner_signature"_q);
		control[u"signature"_q] = QString::fromLatin1(Wire::Sign(config, "owner_seed", Wire::ControlBytes(control)).toBase64());
	}
	config[u"recovery_control"_q] = control;
	return {
		{ u"account_scope"_q, remote[u"account_scope"_q] },
		{ u"control"_q, control },
		{ u"device_id"_q, config[u"device_id"_q] },
		{ u"token"_q, config[u"token"_q] },
	};
}

} // namespace Unigram::ServerSync::Recovery
