#pragma once

#include "unigram/contracts/unigram_sync_client.h"
#include <QtCore/QJsonObject>
#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <stdexcept>

namespace Unigram::ServerSync::Wire {

using Object = QJsonObject;
using Bytes = Sync::File::Bytes;
[[nodiscard]] QString Text(std::string_view value);
[[nodiscard]] Bytes Vector(const QByteArray &value);
[[nodiscard]] QByteArray Array(const Bytes &value);
void Wipe(QByteArray &value);
[[nodiscard]] QByteArray Raw(const Object &value, const char *key);
[[nodiscard]] std::int64_t Number(const Object &value, const char *key);
[[nodiscard]] QString RandomId();
[[nodiscard]] QByteArray Random(int size);
[[nodiscard]] QByteArray Hash(const QByteArray &value);
[[nodiscard]] Object DecodeCode(const QString &prefix, const QString &value);
[[nodiscard]] QString Code(const QString &prefix, const Object &value);
[[nodiscard]] QString Scope(Sync::File::Account account);
[[nodiscard]] Sync::File::Account Account(const Object &config);
void Bind(Object &config, Sync::File::Account account);
[[nodiscard]] Object Keys(Sync::File::Account account);
[[nodiscard]] QByteArray Sign(const Object &config, const char *seed, const QByteArray &message);
[[nodiscard]] QByteArray Crypt(const Object &config, const char *key, int context,
	const QByteArray &aad, const QByteArray &input, bool seal);
[[nodiscard]] QByteArray ControlBytes(const Object &control);
[[nodiscard]] Object Bootstrap(const Object &config);
[[nodiscard]] std::map<std::string, QByteArray> VerifyControl(
	const Object &config,
	const Object &control,
	std::int64_t revision,
	bool allowNewModeEpoch = false);
[[nodiscard]] Object Envelope(const Object &config, const QByteArray &plaintext, std::int64_t revision, std::int64_t sequence);
[[nodiscard]] QString HistoryChat(const Object &config, const QString &peer);
[[nodiscard]] QByteArray HistoryBytes(const Object &manifest);
[[nodiscard]] QByteArray HistoryAAD(const Object &manifest, int index);
void VerifyHistory(const Object &config, const Object &manifest, const Object &head,
	const QString &chat, const std::map<std::string, QByteArray> &writers);
[[nodiscard]] Sync::Client::Entries Open(const Object &config, const Object &envelope,
	const Object &head, const std::map<std::string, QByteArray> &writers);
class InvalidData final : public std::runtime_error {
public:
	InvalidData() : std::runtime_error("Invalid sync identity or data") { }

};
[[noreturn]] void Invalid();

} // namespace Unigram::ServerSync::Wire
