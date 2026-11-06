#include "unigram/settings/server_sync_wire.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QRegularExpression>
#include <stdexcept>

namespace Unigram::ServerSync::Wire {
using namespace std::literals;
namespace {

const unsigned char *Data(const QByteArray &value) { return reinterpret_cast<const unsigned char*>(value.constData()); }
unsigned char *Data(QByteArray &value) { return reinterpret_cast<unsigned char*>(value.data()); }
QByteArray B64(const QByteArray &value) { return value.toBase64(); }
void Put(Object &value, const char *key, const QByteArray &bytes) { value[QLatin1String(key)] = QString::fromLatin1(B64(bytes)); }
bool Verify(const QByteArray &key, const QByteArray &message, const QByteArray &signature) {
	return key.size() == 32 && signature.size() == 64 && unigram_sync_verify(Data(key), Data(message), message.size(), Data(signature)) == 0;
}

} // namespace

[[noreturn]] void Invalid() { throw InvalidData(); }
QString Text(std::string_view value) { return QString::fromUtf8(value.data(), int(value.size())); }
Bytes Vector(const QByteArray &value) { return { value.begin(), value.end() }; }
QByteArray Array(const Bytes &value) { return QByteArray(reinterpret_cast<const char*>(value.data()), value.size()); }
QByteArray Array(const std::optional<Bytes> &value) { if (!value) Invalid(); return Array(*value); }
void Wipe(QByteArray &value) { unigram_settings_file_wipe(value.data(), value.size()); value.clear(); }
QByteArray Raw(const Object &value, const char *key) {
	const auto encoded = value[QLatin1String(key)].toString().toLatin1();
	const auto decoded = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
	if (decoded.toBase64() != encoded) Invalid();
	return decoded;
}
std::int64_t Number(const Object &value, const char *key) {
	const auto entry = value[QLatin1String(key)];
	if (!entry.isString() || !QRegularExpression(u"^(0|[1-9][0-9]{0,18})$"_q).match(entry.toString()).hasMatch()) Invalid();
	auto valid = false;
	const auto result = entry.toString().toLongLong(&valid);
	if (!valid || result < 0) Invalid();
	return result;
}
QByteArray Random(int size) {
	if (size < 1 || size > 1024) Invalid();
	auto result = QByteArray(size, '\0');
	if (unigram_sync_random(Data(result), result.size()) != 0) Invalid();
	return result;
}
QString RandomId() { return QString::fromLatin1(Random(16).toHex()); }
QByteArray Hash(const QByteArray &value) { return QCryptographicHash::hash(value, QCryptographicHash::Sha256); }
QString Scope(Sync::File::Account account) { return QString::fromLatin1(Hash(QByteArray::number(account.userId) + (account.test ? ":test" : ":production")).toHex().left(32)); }
Object DecodeCode(const QString &prefix, const QString &value) {
	if (!value.startsWith(prefix) || value.size() > 32768) Invalid();
	const auto encoded = value.mid(prefix.size()).trimmed().toLatin1();
	const auto bytes = QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
	if (bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals) != encoded) Invalid();
	const auto parsed = QJsonDocument::fromJson(bytes);
	if (!parsed.isObject() || parsed.object()[u"version"_q].toInt() != 1) Invalid();
	return parsed.object();
}
QString Code(const QString &prefix, const Object &value) { return prefix + QString::fromLatin1(QJsonDocument(value).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)); }
Sync::File::Account Account(const Object &config) {
	if (!config[u"test"_q].isBool()) Invalid();
	return { Number(config,"user_id"), config[u"test"_q].toBool() };
}
void Bind(Object &config, Sync::File::Account account) { config[u"user_id"_q] = QString::number(account.userId); config[u"test"_q] = account.test; }
Object Keys(Sync::File::Account account) {
	auto config = Object(); Bind(config,account);
	config[u"version"_q] = 1; config[u"device_id"_q] = RandomId(); config[u"enabled"_q] = false;
	auto seed = Random(32), publicKey = QByteArray(32,'\0');
	if (unigram_sync_public(Data(seed),Data(publicKey)) != 0) { Wipe(seed); Invalid(); }
	Put(config,"device_seed",seed); Wipe(seed); Put(config,"device_public_key",publicKey);
	auto local = Random(32); Put(config,"local_key",local); Wipe(local);
	config[u"token"_q] = QString::fromLatin1(Random(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
	return config;
}
QByteArray Sign(const Object &config, const char *key, const QByteArray &message) {
	auto seed = Raw(config,key), signature = QByteArray(64,'\0');
	const auto valid = seed.size() == 32 && unigram_sync_sign(Data(seed),Data(message),message.size(),Data(signature)) == 0;
	Wipe(seed); if (!valid) Invalid(); return signature;
}
QByteArray Crypt(const Object &config, const char *key, int context, const QByteArray &aad, const QByteArray &input, bool seal) {
	auto root = Raw(config,key);
	const auto size = seal ? input.size()+40 : input.size()-40;
	if (size < 0 || size > (context == 3 ? UNIGRAM_SYNC_LOCAL_MAX_BYTES : UNIGRAM_SYNC_MAX_BYTES)) { Wipe(root); Invalid(); }
	auto result = QByteArray(size,'\0');
	const auto valid = root.size() == 32 && (seal
		? unigram_sync_seal(Data(root),context,Data(aad),aad.size(),Data(input),input.size(),Data(result))
		: unigram_sync_open(Data(root),context,Data(aad),aad.size(),Data(input),input.size(),Data(result))) == 0;
	Wipe(root); if (!valid) { Wipe(result); Invalid(); } return result;
}
QByteArray ControlBytes(const Object &control) {
	auto writer = Sync::Client::Writer(std::string_view("NX-SYNC-CONTROL\0v1\0",19));
	for (const auto key : {"profile_id","generation","operation_id"}) writer.Field(control[QLatin1String(key)].toString().toStdString());
	for (const auto key : {"expected_revision","key_epoch","mode_epoch"}) writer.Counter(Number(control,key));
	writer.Field(control[u"cipher_mode"_q].toString().toStdString()).Field(control[u"owner_device_id"_q].toString().toStdString())
		.Field(Vector(Raw(control,"owner_public_key"))).Flag(control[u"closed"_q].toBool());
	auto members = std::map<QString,Object>();
	for (const auto value : control[u"members"_q].toArray()) {
		const auto member = value.toObject(); const auto id = member[u"device_id"_q].toString();
		if (!Sync::Client::ValidId(id.toStdString()) || Raw(member,"public_key").size() != 32 || members.contains(id)) Invalid();
		members[id] = member;
	}
	if (members.empty() || members.size() > 64) Invalid();
	writer.Count(members.size());
	for (const auto &[id,member] : members) writer.Field(id.toStdString()).Field(Vector(Raw(member,"public_key"))).Field(member[u"role"_q].toString().toStdString());
	return Array(writer.Finish());
}
Object Bootstrap(const Object &config) {
	auto member = Object{{u"device_id"_q,config[u"device_id"_q]},{u"public_key"_q,config[u"device_public_key"_q]},{u"role"_q,u"writer"_q}};
	auto control = Object{{u"profile_id"_q,config[u"profile_id"_q]},{u"generation"_q,config[u"generation"_q]},
		{u"operation_id"_q,config[u"bootstrap_operation"_q]},{u"expected_revision"_q,u"0"_q},{u"key_epoch"_q,u"1"_q},{u"mode_epoch"_q,u"1"_q},
		{u"cipher_mode"_q,u"e2ee"_q},{u"owner_device_id"_q,config[u"device_id"_q]},{u"owner_public_key"_q,config[u"owner_public_key"_q]},
		{u"members"_q,QJsonArray{member}},{u"closed"_q,false}};
	Put(control,"signature",Sign(config,"owner_seed",ControlBytes(control)));
	auto writer = Sync::Client::Writer(std::string_view("NX-SYNC-BOOTSTRAP\0v1\0",21));
	writer.Field(config[u"ticket"_q].toString().toStdString()).Field(config[u"token"_q].toString().toStdString()).Raw(Vector(Hash(ControlBytes(control))));
	auto result = Object{{u"ticket"_q,config[u"ticket"_q]},{u"token"_q,config[u"token"_q]},{u"control"_q,control}};
	Put(result,"signature",Sign(config,"device_seed",Array(writer.Finish()))); return result;
}
std::map<std::string,QByteArray> VerifyControl(
		const Object &config,
		const Object &control,
		std::int64_t revision,
		bool allowNewModeEpoch) {
	for (const auto key : {"profile_id","generation","owner_public_key","key_epoch"}) if (config[QLatin1String(key)] != control[QLatin1String(key)]) Invalid();
	const auto before = Number(config,"mode_epoch");
	const auto after = Number(control,"mode_epoch");
	if (after < before || (!allowNewModeEpoch && after != before)) Invalid();
	if (!Sync::Client::ValidId(control[u"operation_id"_q].toString().toStdString()) || !control[u"closed"_q].isBool()
		|| control[u"closed"_q].toBool() || control[u"cipher_mode"_q].toString() != u"e2ee"_q || Number(control,"expected_revision") == INT64_MAX
		|| Number(control,"expected_revision")+1 != revision || !Verify(Raw(config,"owner_public_key"),ControlBytes(control),Raw(control,"signature"))) Invalid();
	auto result = std::map<std::string,QByteArray>();
	for (const auto value : control[u"members"_q].toArray()) {
		const auto member = value.toObject(); if (member[u"role"_q].toString() == u"writer"_q) result[member[u"device_id"_q].toString().toStdString()] = Raw(member,"public_key");
	}
	if (result[config[u"device_id"_q].toString().toStdString()] != Raw(config,"device_public_key")) Invalid();
	return result;
}
Object Envelope(const Object &config, const QByteArray &plaintext, std::int64_t revision, std::int64_t sequence) {
	const auto profile = config[u"profile_id"_q].toString().toStdString(), device = config[u"device_id"_q].toString().toStdString(), generation = config[u"generation"_q].toString().toStdString(), operation = RandomId().toStdString();
	const auto keyEpoch = Number(config,"key_epoch"), modeEpoch = Number(config,"mode_epoch");
	auto payload = Crypt(config,"root_key",1,Array(Sync::Client::DataAAD(profile,device,generation,sequence,keyEpoch,modeEpoch)),plaintext,true);
	auto result = Object{{u"profile_id"_q,Text(profile)},{u"device_id"_q,Text(device)},{u"generation"_q,Text(generation)},{u"operation_id"_q,Text(operation)},
		{u"expected_revision"_q,QString::number(revision)},{u"sequence"_q,QString::number(sequence)},{u"key_epoch"_q,QString::number(keyEpoch)},
		{u"mode_epoch"_q,QString::number(modeEpoch)},{u"cipher_mode"_q,u"e2ee"_q}};
	Put(result,"payload",payload); Put(result,"signature",Sign(config,"device_seed",Array(Sync::Client::EnvelopeBytes(profile,device,generation,operation,revision,sequence,keyEpoch,modeEpoch,Vector(payload))))); Wipe(payload); return result;
}
Sync::Client::Entries Open(const Object &config, const Object &envelope, const Object &head, const std::map<std::string,QByteArray> &writers) {
	const auto device = head[u"device_id"_q].toString().toStdString(), profile = config[u"profile_id"_q].toString().toStdString(), generation = config[u"generation"_q].toString().toStdString();
	const auto revision = Number(head,"revision"), sequence = Number(head,"sequence"), keyEpoch = Number(config,"key_epoch"), modeEpoch = Number(config,"mode_epoch");
	if (!revision || !sequence || !writers.contains(device) || envelope[u"device_id"_q].toString().toStdString() != device
		|| envelope[u"profile_id"_q].toString().toStdString() != profile || envelope[u"generation"_q].toString().toStdString() != generation
		|| Number(envelope,"expected_revision") != revision-1 || Number(envelope,"sequence") != sequence || Number(envelope,"key_epoch") != keyEpoch
		|| Number(envelope,"mode_epoch") != modeEpoch || envelope[u"cipher_mode"_q].toString() != u"e2ee"_q
		|| !Sync::Client::ValidId(envelope[u"operation_id"_q].toString().toStdString())) Invalid();
	auto payload = Raw(envelope,"payload");
	if (payload.size() > UNIGRAM_SYNC_MAX_BYTES || QString::fromLatin1(Hash(payload).toHex()) != head[u"sha256"_q].toString()
		|| !Verify(writers.at(device),Array(Sync::Client::EnvelopeBytes(profile,device,generation,envelope[u"operation_id"_q].toString().toStdString(),revision-1,sequence,keyEpoch,modeEpoch,Vector(payload))),Raw(envelope,"signature"))) Invalid();
	auto plaintext = Crypt(config,"root_key",1,Array(Sync::Client::DataAAD(profile,device,generation,sequence,keyEpoch,modeEpoch)),payload,false);
	auto bytes = Vector(plaintext); Wipe(plaintext);
	const auto entries = Sync::Client::Decode(bytes,Account(config)); unigram_settings_file_wipe(bytes.data(),bytes.size());
	if (!entries) Invalid();
	for (const auto &[id,entry] : *entries) if (entry.writer != device) Invalid();
	return *entries;
}

QString HistoryChat(const Object &config, const QString &peer) {
	if (!QRegularExpression(u"^(user|chat|channel):[1-9][0-9]{0,14}$"_q).match(peer).hasMatch()) Invalid();
	auto root = Raw(config, "root_key");
	if (root.size() != 32) { Wipe(root); Invalid(); }
	// HMAC-SHA256 with an account-bound domain, truncated to a 128-bit name.
	auto inner = QByteArray(64, char(0x36)), outer = QByteArray(64, char(0x5c));
	for (auto i = 0; i < root.size(); ++i) { inner[i] = char(uchar(inner[i]) ^ uchar(root[i])); outer[i] = char(uchar(outer[i]) ^ uchar(root[i])); }
	Wipe(root);
	inner += Array(Sync::Client::Writer("NX-HISTORY-CHAT\0v1\0"sv).Field(config[u"user_id"_q].toString().toStdString())
		.Flag(config[u"test"_q].toBool()).Field(peer.toStdString()).Finish());
	outer += Hash(inner); Wipe(inner);
	const auto result = QString::fromLatin1(Hash(outer).toHex().left(32)); Wipe(outer);
	return result;
}

QByteArray HistoryBytes(const Object &manifest) {
	auto writer = Sync::Client::Writer("NX-SYNC-HISTORY\0v1\0"sv);
	for (const auto key : { "profile_id", "device_id", "generation", "operation_id", "chat_id" }) {
		const auto id = manifest[QLatin1String(key)].toString();
		if (!Sync::Client::ValidId(id.toStdString())) Invalid();
		writer.Field(id.toStdString());
	}
	for (const auto key : { "expected_revision", "sequence", "key_epoch", "mode_epoch" }) writer.Counter(Number(manifest, key));
	if (manifest[u"cipher_mode"_q].toString() != u"e2ee"_q || !manifest[u"parts"_q].isArray()) Invalid();
	writer.Field("e2ee");
	const auto parts = manifest[u"parts"_q].toArray();
	if (parts.isEmpty() || parts.size() > 1024) Invalid();
	writer.Count(parts.size());
	auto total = qint64(0);
	for (const auto &value : parts) {
		const auto part = value.toObject();
		const auto size = Number(part, "size");
		const auto hash = part[u"sha256"_q].toString();
		if (size < 40 || size > 1048576 || !QRegularExpression(u"^[0-9a-f]{64}$"_q).match(hash).hasMatch()) Invalid();
		total += size; if (total > 512 * 1048576LL) Invalid();
		writer.Counter(size).Raw(Vector(QByteArray::fromHex(hash.toLatin1())));
	}
	return Array(writer.Finish());
}

QByteArray HistoryAAD(const Object &manifest, int index) {
	auto writer = Sync::Client::Writer("NX-SYNC-HISTORY-DATA\0v1\0"sv);
	for (const auto key : { "profile_id", "device_id", "generation", "operation_id", "chat_id" }) writer.Field(manifest[QLatin1String(key)].toString().toStdString());
	for (const auto key : { "sequence", "key_epoch", "mode_epoch" }) writer.Counter(Number(manifest, key));
	return Array(writer.Counter(index).Finish());
}

void VerifyHistory(const Object &config, const Object &manifest, const Object &head,
		const QString &chat, const std::map<std::string, QByteArray> &writers) {
	const auto device = head[u"device_id"_q].toString().toStdString();
	const auto revision = Number(head, "revision"), sequence = Number(head, "sequence");
	const auto bytes = HistoryBytes(manifest);
	if (revision < 1 || sequence < 1 || !writers.contains(device) || manifest[u"device_id"_q].toString().toStdString() != device
		|| manifest[u"chat_id"_q].toString() != chat || manifest[u"profile_id"_q] != config[u"profile_id"_q]
		|| manifest[u"generation"_q] != config[u"generation"_q] || Number(manifest, "expected_revision") != revision - 1
		|| Number(manifest, "sequence") != sequence || Number(manifest, "key_epoch") != Number(config, "key_epoch")
		|| Number(manifest, "mode_epoch") != Number(config, "mode_epoch") || QString::fromLatin1(Hash(bytes).toHex()) != head[u"sha256"_q].toString()
		|| !Verify(writers.at(device), bytes, Raw(manifest, "signature"))) Invalid();
}

} // namespace Unigram::ServerSync::Wire
