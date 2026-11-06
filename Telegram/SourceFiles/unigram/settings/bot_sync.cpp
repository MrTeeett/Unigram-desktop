#include "unigram/settings/bot_sync.h"
#include "unigram/settings/ghost_mode.h"
#include "unigram/settings/local_premium.h"

#include "apiwrap.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "main/main_domain.h"
#include "mtproto/sender.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "unigram/translation/translation_settings.h"
#include "storage/localstorage.h"
#include "rpl/event_stream.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <atomic>
#include <limits>
#include <sstream>

namespace Unigram::BotSync {
namespace {

namespace File = Sync::File;
namespace Transfer = SettingsTransfer;
namespace Wire = ServerSync::Wire;
using Object = QJsonObject;
constexpr auto kBotId = 1433866570ULL;
constexpr auto kChunkSize = 3000;
constexpr auto kMaxChunks = 100;
constexpr auto kMaxBytes = 225000;
constexpr auto kBatchSize = 50;
constexpr auto kRequestTimeout = 45000;
constexpr auto kDeadline = 300000;
constexpr auto kDebounce = 5000;
const auto kHeadKey = u"nx_settings_v3"_q;
const auto kHeadKeys = QStringList{ kHeadKey, u"nx_settings_v2"_q, u"nx_settings_v1"_q };
std::atomic<bool> CryptoBusy = false;
rpl::event_stream<> StatusEvents;

std::string Pref(const QString &scope, const char *key) {
	return std::string("nx-bot-sync-") + key + "-" + scope.toStdString();
}

QByteArray Read(const QString &scope, const char *key) {
	return Core::App().settings().readPref<QByteArray>(Pref(scope, key));
}

QString Text(const QString &scope, const char *key) {
	return QString::fromUtf8(Read(scope, key));
}

qint64 Number(const QString &scope, const char *key, qint64 fallback = 0) {
	auto ok = false;
	const auto result = Read(scope, key).toLongLong(&ok);
	return ok && result >= 0 ? result : fallback;
}

void Write(const QString &scope, const char *key, const QByteArray &value) {
	Core::App().settings().writePref<QByteArray>(Pref(scope, key), value);
}

void Clear(const QString &scope, const char *key) {
	Core::App().settings().clearPref(Pref(scope, key));
}

void Baseline(const QString &scope, const QString &head,
		const QString &fingerprint, const QString &sent) {
	Write(scope, "head", head.toUtf8());
	Write(scope, "fingerprint", fingerprint.toUtf8());
	Write(scope, "sent", sent.toUtf8());
	for (const auto key : { "blocked-head", "blocked-fingerprint", "blocked-result" }) Clear(scope, key);
	if (!Local::writeSettingsForImport()) Wire::Invalid();
}

std::string Flag(const QString &scope) {
	return "nx-bot-sync-enabled-" + scope.toStdString();
}

bool SaveEnabled(const QString &scope, bool enabled) {
	Core::App().settings().writePref<bool>(Flag(scope), enabled);
	return Local::writeSettingsForImport();
}

QString Fingerprint(const File::Document &document) {
	auto encoded = File::Encode(document);
	if (!encoded) Wire::Invalid();
	auto value = Secrets::Value(Wire::Array(*encoded));
	unigram_settings_file_wipe(encoded->data(), encoded->size());
	return QString::fromLatin1(Wire::Hash(value.bytes()).toHex());
}

struct ReviewBaseline {
	explicit ReviewBaseline(not_null<Main::Session*> session, const QString &scope) {
		selection = Transfer::Selection();
		const auto full = Transfer::SyncSnapshot(session);
		const auto outgoing = Transfer::Snapshot(session);
		if (!selection || !full || !outgoing) Wire::Invalid();
		local = Fingerprint(*full); sent = Fingerprint(*outgoing);
		knownLocal = Text(scope, "fingerprint"); knownSent = Text(scope, "sent");
	}

	static QString pending(const QString &before, const QString &known, const QString &current) {
		return current != before || (!known.isEmpty() && current != known)
			? known.isEmpty() ? before : known : QString();
	}

	void prepare(not_null<Main::Session*> session) {
		prepared = false;
		const auto current = Transfer::Selection();
		const auto full = Transfer::SyncSnapshot(session);
		const auto outgoing = Transfer::Snapshot(session);
		if (!current || !full || !outgoing || current->categories != selection->categories || current->fields != selection->fields) Wire::Invalid();
		pendingLocal = pending(local, knownLocal, Fingerprint(*full));
		pendingSent = pending(sent, knownSent, Fingerprint(*outgoing));
		prepared = true;
	}

	void apply(not_null<Main::Session*> session, const QString &scope, const QString &head) const {
		const auto full = Transfer::SyncSnapshot(session);
		const auto outgoing = Transfer::Snapshot(session);
		if (!prepared || !full || !outgoing) Wire::Invalid();
		Baseline(scope, head, pendingLocal.isEmpty() ? Fingerprint(*full) : pendingLocal,
			pendingSent.isEmpty() ? Fingerprint(*outgoing) : pendingSent);
	}

	std::optional<Sync::Contracts::Selection> selection;
	QString local, sent, knownLocal, knownSent, pendingLocal, pendingSent;
	bool prepared = false;
};

int Integer(const Object &value, const QString &key) {
	const auto entry = value.value(key);
	const auto result = entry.toInt(-1);
	if (!entry.isDouble() || result < 0 || entry.toDouble() != result) {
		Wire::Invalid();
	}
	return result;
}

struct Head {
	QString prefix = kHeadKey;
	QString raw;
	QString generation;
	QString hash;
	int chunks = 0;
	int bytes = 0;

	explicit Head(QString text, QString source = kHeadKey) : prefix(std::move(source)), raw(std::move(text)) {
		if (raw.size() > 4096) Wire::Invalid();
		const auto parsed = QJsonDocument::fromJson(raw.toUtf8());
		if (!parsed.isObject()) Wire::Invalid();
		const auto value = parsed.object();
		generation = value.value(u"generation"_q).toString();
		hash = value.value(u"sha256"_q).toString();
		chunks = Integer(value, u"chunks"_q);
		bytes = Integer(value, u"bytes"_q);
		if (value.size() != 5 || Integer(value, u"version"_q) != 1
			|| !QRegularExpression(u"^[a-f0-9]{32}$"_q).match(generation).hasMatch()
			|| !QRegularExpression(u"^[a-f0-9]{64}$"_q).match(hash).hasMatch()
			|| bytes < 160 || bytes > kMaxBytes
			|| chunks < 1 || chunks > kMaxChunks
			|| chunks != ((bytes + 2) / 3 * 4 + kChunkSize - 1) / kChunkSize) {
			Wire::Invalid();
		}
	}

	QString key(int index) const {
		return prefix + u"_"_q + generation + u"_"_q + QString::number(index);
	}

	QStringList keys() const {
		auto result = QStringList();
		for (auto i = 0; i < chunks; ++i) result.push_back(key(i));
		return result;
	}
};

enum class Action { Configure, Send, Receive, Delete, Enable, EnableReceive, Automatic, Check };
class Operation;

class Service final : public QObject {
public:
	Service();
	OperationId begin(not_null<Main::Session*> session, Action action,
		std::shared_ptr<Secrets::Value> password, Progress progress, Callback done);
	void cancel(OperationId id);
	void cancelAutomatic(not_null<Main::Session*> session);
	void forget(not_null<Main::Session*> session, Callback done);
	void finished(Operation *operation, const QString &scope,
		bool automatic, QString status, qint64 floodWait);
	void schedulePolling(bool opening = false);
	void endReview(const QString &scope) {
		if (!reviews.erase(scope)) return;
		schedule(); schedulePolling();
	}

	QString status = u"ready"_q;
	std::set<QString> reviews;

private:
	void changed();
	void schedule();
	void automatic();
	void check();

	OperationId _nextId = 0;
	QPointer<Operation> _active;
	std::set<QString> _dirty;
	QTimer _debounce;
	QTimer _polling;
	rpl::lifetime _lifetime;

};

class Operation final : public QObject {
public:
	Operation(Service *service, OperationId id, not_null<Main::Session*> session,
			Action action, std::shared_ptr<Secrets::Value> password,
			Progress progress, Callback done)
	: QObject(service)
	, id(id)
	, _service(service)
	, _session(base::make_weak(session))
	, _account(Transfer::Account(session))
	, _scope(Wire::Scope(_account))
	, _api(std::make_unique<MTP::Sender>(&session->mtp()))
	, _action(action)
	, _password(std::move(password))
	, _progress(std::move(progress))
	, _done(std::move(done)) {
		_timeout.setSingleShot(true);
		_deadline.setSingleShot(true);
		QObject::connect(&_timeout, &QTimer::timeout, this, [=] { fail(u"timeout"_q); });
		QObject::connect(&_deadline, &QTimer::timeout, this, [=] { fail(u"timeout"_q); });
		const auto guard = QPointer(this);
		session->lifetime().add([=] { if (guard) guard->cancel(); });
	}

	void start() {
		try {
			if (!valid()) return;
			if (_account.test) { fail(u"test_backend"_q); return; }
			if (_action != Action::Delete && !_password) {
				auto stored = Secrets::Read(Secrets::Slot::BotSettingsSync, _scope);
				if (stored.status == Secrets::Status::Missing) { fail(u"password_required"_q); return; }
				if (stored.status != Secrets::Status::Success) { fail(u"secure_store_failed"_q); return; }
				_password = std::make_shared<Secrets::Value>(std::move(stored.value));
			}
			if (_password && (_password->bytes().size() > 1024
				|| QString::fromUtf8(_password->bytes()).size() < 8)) {
				fail(u"password_required"_q); return;
			}
			if (automatic() || _action == Action::EnableReceive) {
				_localAtStart = localFingerprint();
				const auto snapshot = Transfer::Snapshot(_session.get());
				if (!snapshot) Wire::Invalid();
				if (!ReceiveEnabled(_session.get()) && _action != Action::EnableReceive
					&& Fingerprint(*snapshot) == Text(_scope, "sent")) {
					finish({ u"up_to_date"_q }); return;
				}
			}
			_deadline.start(kDeadline);
			update(u"reading"_q);
			if (const auto bot = _session->data().userLoaded(UserId(kBotId))) {
				if (bot->isBot() && bot->inputUser().type() == mtpc_inputUser) {
					_bot = bot->inputUser(); cleanupThenReady(); return;
				}
			}
			_timeout.start(kRequestTimeout);
			_request = _api->request(MTPcontacts_ResolveUsername(
				MTP_flags(0), MTP_string(u"NextAloneBot"_q), MTP_string()
			)).done([=](const MTPcontacts_ResolvedPeer &result) {
				_timeout.stop(); _request = 0;
				if (!valid()) return;
				try {
					const auto &data = result.c_contacts_resolvedPeer();
					if (peerFromMTP(data.vpeer()) != peerFromUser(UserId(kBotId))) {
						fail(u"bot_unavailable"_q); return;
					}
					_session->data().processUsers(data.vusers());
					const auto bot = _session->data().userLoaded(UserId(kBotId));
					if (!bot || !bot->isBot() || bot->inputUser().type() != mtpc_inputUser) {
						fail(u"bot_unavailable"_q); return;
					}
					_bot = bot->inputUser(); cleanupThenReady();
				} catch (...) { fail(u"invalid_data"_q); }
			}).fail([=](const MTP::Error &error) { requestFailed(error); }).handleAllErrors().send();
		} catch (...) { fail(u"secure_store_failed"_q); }
	}

	void cancel() { fail(u"paused"_q); }
	bool isAutomatic(Main::Session *session) const {
		return automatic() && _session.get() == session;
	}
	bool belongsTo(Main::Session *session) const { return _session.get() == session; }
	const OperationId id = 0;

private:
	bool automatic() const { return _action == Action::Automatic || _action == Action::Check; }

	QString localFingerprint() const {
		const auto snapshot = Transfer::SyncSnapshot(_session.get());
		if (!snapshot) Wire::Invalid();
		return Fingerprint(*snapshot);
	}

	bool valid() {
		if (_finished) return false;
		const auto session = _session.get();
		if (session && Core::App().maybePrimarySession() == session
			&& _account.matches(Transfer::Account(session))) return true;
		fail(u"paused"_q);
		return false;
	}

	void update(QString stage, int current = 0, int total = 0) {
		if (_progress) _progress(std::move(stage), current, total);
	}

	void ready() {
		if (_action == Action::Delete) {
			remove(kHeadKeys, [=] {
				invoke(u"getStorageKeys"_q, {}, [=](QString data) {
					const auto parsed = QJsonDocument::fromJson(data.toUtf8());
					if (!parsed.isArray() || parsed.array().size() > 1024) Wire::Invalid();
					auto keys = QStringList();
					for (const auto &entry : parsed.array()) {
						if (!entry.isString() || entry.toString().size() > 128) Wire::Invalid();
						const auto key = entry.toString();
						if (kHeadKeys.contains(key) || QRegularExpression(
								u"^nx_settings_v[123]_[a-f0-9]{32}_([0-9]|[1-9][0-9])$"_q).match(key).hasMatch()) keys.push_back(key);
					}
					remove(std::move(keys), [=] { saveCleanup({}); finish({ u"deleted"_q }); });
				});
			});
		} else {
			readHead([=](QString raw) {
				_previous = raw;
				if (raw.isEmpty()) {
					if (_action == Action::Receive) fail(u"empty"_q);
					else if (automatic() || _action == Action::EnableReceive) automaticPrepared(std::nullopt);
					else prepared(std::nullopt);
				} else {
					_remote.emplace(raw, _readingPrefix);
					if (automatic() || _action == Action::EnableReceive) {
						if (raw == Text(_scope, "head") && _action != Action::EnableReceive) {
							automaticPrepared(std::nullopt); return;
						}
						if (_action != Action::EnableReceive && raw == Text(_scope, "blocked-head")
							&& _localAtStart == Text(_scope, "blocked-fingerprint")) {
							fail(Text(_scope, "blocked-result")); return;
						}
					}
					readChunks(0, {}, [=](QByteArray file) {
						recheck([=] { decrypt(file); });
					});
				}
			});
		}
	}

	void readHead(Fn<void(QString)> done) {
		get(kHeadKeys, [=](Object values) {
			_readingPrefix = kHeadKey;
			for (const auto &prefix : kHeadKeys) {
				const auto raw = values.value(prefix).toString();
				if (!raw.isEmpty()) { _readingPrefix = prefix; done(raw); return; }
			}
			done({});
		});
	}

	void get(QStringList keys, Fn<void(Object)> done) {
		invoke(u"getStorageValues"_q, { { u"keys"_q, QJsonArray::fromStringList(keys) } }, [=](QString data) {
			const auto parsed = QJsonDocument::fromJson(data.toUtf8());
			if (!parsed.isObject()) Wire::Invalid();
			const auto values = parsed.object();
			if (values.size() > keys.size()) Wire::Invalid();
			for (const auto &key : keys) {
				const auto entry = values.value(key);
				if (!entry.isUndefined() && !entry.isNull()
					&& (!entry.isString() || entry.toString().size() > 4096)) Wire::Invalid();
			}
			done(values);
		});
	}

	void readChunks(int offset, QByteArray data, Fn<void(QByteArray)> done) {
		const auto end = std::min(_remote->chunks, offset + kBatchSize);
		auto keys = QStringList();
		for (auto i = offset; i < end; ++i) keys.push_back(_remote->key(i));
		get(keys, [=, data = std::move(data)](Object values) mutable {
			for (auto i = offset; i < end; ++i) {
				const auto raw = values.value(_remote->key(i));
				if (!raw.isString()) Wire::Invalid();
				const auto part = raw.toString();
				const auto expected = (i + 1 == _remote->chunks)
					? (_remote->bytes + 2) / 3 * 4 - i * kChunkSize : kChunkSize;
				if (part.size() != expected) Wire::Invalid();
				data.append(part.toLatin1());
			}
			if (end < _remote->chunks) readChunks(end, std::move(data), done);
			else {
				const auto file = QByteArray::fromBase64(data, QByteArray::AbortOnBase64DecodingErrors);
				if (file.size() != _remote->bytes || file.toBase64() != data
					|| QString::fromLatin1(Wire::Hash(file).toHex()) != _remote->hash) Wire::Invalid();
				done(file);
			}
		});
	}

	void recheck(Fn<void()> done) {
		readHead([=](QString raw) {
			if (raw != _previous) fail(u"cloud_changed"_q);
			else done();
		});
	}

	void decrypt(QByteArray file) {
		if (CryptoBusy.exchange(true)) { fail(u"busy"_q); return; }
		update(u"decrypting"_q);
		const auto password = _password;
		const auto cancelled = _cancelled;
		const auto guard = QPointer(this);
		crl::async([=] {
			auto document = std::optional<File::Document>();
			try {
				if (!cancelled->load()) {
					auto input = std::istringstream(file.toStdString());
					document = File::ImportEncrypted(input, password->bytes().toStdString());
				}
			} catch (...) { }
			CryptoBusy.store(false);
			crl::on_main([=, document = std::move(document)]() mutable {
				if (!guard || !guard->valid()) return;
				if (!document || !document->account.matches(guard->_account)) {
					if (guard->automatic()) guard->block(u"decrypt_failed"_q);
					else guard->fail(u"decrypt_failed"_q);
					return;
				}
				try {
					if (guard->automatic() || guard->_action == Action::EnableReceive) guard->automaticPrepared(std::move(document));
					else guard->prepared(std::move(document));
				}
				catch (...) { guard->fail(u"invalid_data"_q); }
			});
		});
	}

	void block(QString reason) {
		Write(_scope, "blocked-head", _previous.toUtf8());
		Write(_scope, "blocked-fingerprint", _localAtStart.toUtf8());
		Write(_scope, "blocked-result", reason.toUtf8());
		if (!Local::writeSettingsForImport()) { fail(u"secure_store_failed"_q); return; }
		fail(std::move(reason));
	}

	void automaticPrepared(std::optional<File::Document> document) {
		if (!valid()) return;
		auto current = localFingerprint();
		auto saved = Text(_scope, "fingerprint");
		if (saved.isEmpty()) saved = _localAtStart;
		const auto localChanged = current != saved;
		const auto changedDuringRead = current != _localAtStart;
		const auto remoteChanged = !_previous.isEmpty() && _previous != Text(_scope, "head");
		if (document) {
			const auto preview = Transfer::Preview(_session.get(), *document, {});
			if (!preview) Wire::Invalid();
			auto approved = std::set<std::string>();
			for (const auto &change : preview->changes()) {
				if (change.group == File::Group::Preferences) approved.emplace(change.id);
			}
			if ((localChanged || changedDuringRead) && remoteChanged && !approved.empty()) {
				block(u"review_required"_q); return;
			}
			if (ReceiveEnabled(_session.get()) || _action == Action::EnableReceive) {
				if (changedDuringRead && !approved.empty()) { block(u"review_required"_q); return; }
				const auto result = Transfer::Apply(_session.get(), *preview, approved);
				if (result != File::ApplyResult::Applied && result != File::ApplyResult::NoChanges) Wire::Invalid();
				current = localFingerprint();
			}
		}
		const auto snapshot = Transfer::Snapshot(_session.get());
		if (!snapshot) Wire::Invalid();
		const auto sent = Fingerprint(*snapshot);
		if (_action == Action::EnableReceive) {
			Baseline(_scope, _previous, current, sent);
			Core::App().settings().writePref<bool>(Pref(_scope, "receive"), true);
			if (!Local::writeSettingsForImport()) Wire::Invalid();
			finish({ u"receive_on"_q }); return;
		}
		if (Enabled(_session.get()) && sent != Text(_scope, "sent")
			&& !(document && ReceiveEnabled(_session.get()) && !localChanged)) {
			prepared(std::nullopt); return;
		}
		if (document || _previous.isEmpty()) Baseline(_scope, _previous, current, sent);
		finish({ document ? u"synced"_q : u"up_to_date"_q });
	}

	void prepared(std::optional<File::Document> document) {
		if (_action == Action::Receive) { finish({ u"received"_q, std::move(document) }); return; }
		const auto snapshot = Transfer::Snapshot(_session.get());
		if (!snapshot) { fail(u"secure_store_failed"_q); return; }
		_fingerprint = localFingerprint();
		_sentFingerprint = Fingerprint(*snapshot);
		if (CryptoBusy.exchange(true)) { fail(u"busy"_q); return; }
		update(u"encrypting"_q);
		const auto password = _password;
		const auto cancelled = _cancelled;
		const auto guard = QPointer(this);
		crl::async([=] {
			auto file = std::optional<File::Bytes>();
			try { if (!cancelled->load()) file = File::ExportEncrypted(*snapshot, password->bytes().toStdString()); }
			catch (...) { }
			CryptoBusy.store(false);
			crl::on_main([=, file = std::move(file)]() mutable {
				if (!guard || !guard->valid()) return;
				if (!file) { guard->fail(u"encrypt_failed"_q); return; }
				if (file->size() > kMaxBytes) { guard->fail(u"too_large"_q); return; }
				try {
					if (guard->_action == Action::Configure) {
						if (Secrets::Write(Secrets::Slot::BotSettingsSync,
								Secrets::Value(guard->_password->bytes()), guard->_scope) != Secrets::Status::Success) {
							guard->fail(u"secure_store_failed"_q); return;
						}
						for (const auto key : { "blocked-head", "blocked-fingerprint", "blocked-result", "retry", "failures" }) Clear(guard->_scope, key);
						if (!Local::writeSettingsForImport()) Wire::Invalid();
						guard->finish({ u"configured"_q }); return;
					}
					const auto bytes = Wire::Array(*file);
					guard->_encoded = bytes.toBase64();
					const auto head = Object{
						{ u"version"_q, 1 }, { u"generation"_q, Wire::RandomId() },
						{ u"chunks"_q, int((guard->_encoded.size() + kChunkSize - 1) / kChunkSize) },
						{ u"bytes"_q, int(bytes.size()) },
						{ u"sha256"_q, QString::fromLatin1(Wire::Hash(bytes).toHex()) },
					};
					guard->_outgoing.emplace(QString::fromUtf8(QJsonDocument(head).toJson(QJsonDocument::Compact)));
					guard->writeChunk(0);
				} catch (...) { guard->fail(u"secure_store_failed"_q); }
			});
		});
	}

	void writeChunk(int index) {
		if (index == _outgoing->chunks) {
			recheck([=] {
				_publishing = true;
				put(kHeadKey, _outgoing->raw, [=] {
					if (_remote) rememberCleanup(*_remote);
					Baseline(_scope, _outgoing->raw, _fingerprint, _sentFingerprint);
					if (_action == Action::Enable && !SaveEnabled(_scope, true)) {
						Core::App().settings().writePref<bool>(Flag(_scope), false);
						finish({ u"saved_auto_failed"_q }); return;
					}
					finish({ _action == Action::Enable ? u"automatic_on"_q : u"saved"_q });
				});
			});
			return;
		}
		update(u"uploading"_q, index + 1, _outgoing->chunks);
		_wroteChunks = true;
		put(_outgoing->key(index), QString::fromLatin1(_encoded.mid(index * kChunkSize, kChunkSize)), [=] { writeChunk(index + 1); });
	}

	void put(QString key, QString value, Fn<void()> done) {
		invoke(u"saveStorageValue"_q, { { u"key"_q, key }, { u"value"_q, value } }, [=](QString data) {
			if (data.trimmed() != u"true"_q) Wire::Invalid();
			done();
		});
	}

	void remove(QStringList keys, Fn<void()> done) {
		if (keys.empty()) { done(); return; }
		const auto count = std::min(int(keys.size()), kBatchSize);
		const auto batch = QJsonArray::fromStringList(keys.mid(0, count));
		invoke(u"deleteStorageValues"_q, { { u"keys"_q, batch } }, [=](QString data) {
			if (data.trimmed() != u"true"_q) Wire::Invalid();
			remove(keys.mid(count), done);
		});
	}

	std::vector<Head> pendingCleanup() const {
		const auto raw = Core::App().settings().readPref<QByteArray>("nx-bot-sync-cleanup-v3-" + _scope.toStdString());
		if (raw.isEmpty()) return {};
		if (raw.size() > 4096) Wire::Invalid();
		const auto parsed = QJsonDocument::fromJson(raw);
		if (!parsed.isArray() || parsed.array().size() > 10) Wire::Invalid();
		auto result = std::vector<Head>();
		for (const auto &entry : parsed.array()) {
			if (!entry.isString()) Wire::Invalid();
			result.emplace_back(entry.toString());
		}
		return result;
	}

	void saveCleanup(const std::vector<Head> &values) {
		auto array = QJsonArray();
		for (const auto &value : values) array.push_back(value.raw);
		Core::App().settings().writePref<QByteArray>("nx-bot-sync-cleanup-v3-" + _scope.toStdString(), QJsonDocument(array).toJson(QJsonDocument::Compact));
		if (!Local::writeSettingsForImport()) Wire::Invalid();
	}

	void rememberCleanup(const Head &value) {
		if (value.prefix != kHeadKey) return;
		try {
			auto values = pendingCleanup();
			for (const auto &old : values) if (old.generation == value.generation) return;
			values.push_back(value);
			if (values.size() > 10) values.erase(values.begin());
			saveCleanup(values);
		} catch (...) { }
	}

	void cleanupThenReady() {
		if (_action == Action::Delete) { ready(); return; }
		auto values = pendingCleanup();
		if (values.empty()) { ready(); return; }
		readHead([=](QString raw) {
			auto generation = QString();
			if (!raw.isEmpty()) {
				try { generation = Head(raw).generation; }
				catch (...) { ready(); return; }
			}
			drainCleanup(values, generation);
		});
	}

	void drainCleanup(std::vector<Head> values, QString current) {
		if (values.empty()) { ready(); return; }
		const auto value = values.front();
		if (value.generation == current) {
			values.erase(values.begin()); saveCleanup(values); drainCleanup(std::move(values), current); return;
		}
		update(u"cleaning"_q);
		remove(value.keys(), [=]() mutable {
			values.erase(values.begin()); saveCleanup(values); drainCleanup(std::move(values), current);
		});
	}

	void invoke(QString method, Object params, Fn<void(QString)> done) {
		if (!valid()) return;
		_timeout.start(kRequestTimeout);
		_request = _api->request(MTPbots_InvokeWebViewCustomMethod(
			_bot, MTP_string(method),
			MTP_dataJSON(MTP_string(QString::fromUtf8(QJsonDocument(params).toJson(QJsonDocument::Compact))))
		)).done([=](const MTPDataJSON &result) {
			_timeout.stop(); _request = 0;
			if (!valid()) return;
			try {
				const auto data = qs(result.c_dataJSON().vdata());
				if (data.size() > 200000) Wire::Invalid();
				done(data);
			} catch (...) { fail(u"invalid_data"_q); }
		}).fail([=](const MTP::Error &error) { requestFailed(error); }).handleAllErrors().send();
	}

	void requestFailed(const MTP::Error &error) {
		_timeout.stop(); _request = 0;
		if (!valid()) return;
		const auto limited = error.type().startsWith(u"FLOOD_WAIT"_q);
		if (limited) {
			auto ok = false;
			const auto seconds = error.type().mid(error.type().lastIndexOf('_') + 1).toLongLong(&ok);
			if (ok && seconds > 0 && seconds <= std::numeric_limits<qint64>::max() / 1000) _floodWait = seconds * 1000;
		}
		fail(limited ? u"flood_wait"_q : u"telegram_failed"_q);
	}

	void fail(QString reason) {
		if (_finished) return;
		if (_request) _api->request(_request).cancel();
		_request = 0;
		if (_wroteChunks && !_publishing && _outgoing) rememberCleanup(*_outgoing);
		finish({ std::move(reason) });
	}

	void finish(Result result) {
		if (_finished) return;
		_finished = true;
		_cancelled->store(true);
		_timeout.stop(); _deadline.stop();
		if (_request) _api->request(_request).cancel();
		_request = 0; _password.reset(); _encoded.clear();
		_service->finished(this, _scope, automatic(), result.message, _floodWait);
		result.message = _service->status;
		if (result.document && _done) {
			const auto scope = _scope;
			const auto head = _previous;
			const auto origin = _session;
			const auto account = _account;
			const auto service = _service;
			service->reviews.emplace(scope);
			result.reviewClosed = [=] { service->endReview(scope); };
			const auto review = [&]() -> std::shared_ptr<ReviewBaseline> {
				try {
					const auto session = origin.get();
					return session ? std::make_shared<ReviewBaseline>(session, scope) : nullptr;
				}
				catch (...) { return nullptr; }
			}();
			result.prepareApply = [=] {
				const auto session = origin.get();
				if (!review || !session || Core::App().maybePrimarySession() != session || !account.matches(Transfer::Account(session)) || !Configured(session)) Wire::Invalid();
				review->prepare(session);
			};
			result.applied = [=] {
				const auto session = origin.get();
				if (!session || Core::App().maybePrimarySession() != session || !account.matches(Transfer::Account(session)) || !Configured(session)) return;
				try {
					if (!review) Wire::Invalid();
					review->apply(session, scope, head);
					Write(scope, "checked", QByteArray::number(QDateTime::currentMSecsSinceEpoch()));
					Write(scope, "retry", "0"); Write(scope, "failures", "0"); Write(scope, "result", "synced");
					if (!Local::writeSettingsForImport()) Wire::Invalid();
					service->status = u"synced"_q;
				} catch (...) { service->status = u"secure_store_failed"_q; }
				StatusEvents.fire({});
			};
		}
		auto done = std::move(_done);
		if (done) done(std::move(result));
		deleteLater();
	}

	Service *_service = nullptr;
	base::weak_ptr<Main::Session> _session;
	File::Account _account;
	QString _scope;
	std::unique_ptr<MTP::Sender> _api;
	Action _action = Action::Send;
	std::shared_ptr<Secrets::Value> _password;
	Progress _progress;
	Callback _done;
	MTPInputUser _bot;
	mtpRequestId _request = 0;
	QTimer _timeout;
	QTimer _deadline;
	QString _readingPrefix = kHeadKey;
	QString _previous;
	QString _fingerprint;
	QString _sentFingerprint;
	QString _localAtStart;
	qint64 _floodWait = 0;
	QByteArray _encoded;
	std::optional<Head> _remote;
	std::optional<Head> _outgoing;
	bool _finished = false;
	bool _publishing = false;
	bool _wroteChunks = false;
	std::shared_ptr<std::atomic<bool>> _cancelled = std::make_shared<std::atomic<bool>>(false);

};

Service::Service() : QObject(QCoreApplication::instance()) {
	_debounce.setSingleShot(true);
	_polling.setSingleShot(true);
	QObject::connect(&_polling, &QTimer::timeout, this, [=] { check(); });
	QObject::connect(&_debounce, &QTimer::timeout, this, [=] { automatic(); });
	const auto changes = [=] { changed(); };
	General::Changes() | rpl::on_next(changes, _lifetime);
	Ghost::Changes() | rpl::on_next(changes, _lifetime);
	Premium::Changes() | rpl::on_next(changes, _lifetime);
	Chats::Changes() | rpl::on_next(changes, _lifetime);
	Translation::Changes() | rpl::on_next(changes, _lifetime);
	Core::App().domain().activeSessionValue() | rpl::on_next([=](Main::Session *session) {
		if (_active && !_active->belongsTo(session)) _active->cancel();
		_polling.stop();
		if (!session) return;
		const auto scope = Wire::Scope(Transfer::Account(session));
		if (_dirty.contains(scope)) schedule();
		schedulePolling(true);
	}, _lifetime);
	Transfer::SelectionChanges() | rpl::on_next([=] {
		if (_active) _active->cancel();
		changed(); schedulePolling(true);
	}, _lifetime);
}

OperationId Service::begin(not_null<Main::Session*> session, Action action,
		std::shared_ptr<Secrets::Value> password, Progress progress, Callback done) {
	if (_active || CryptoBusy.load()) { if (done) done({ u"busy"_q }); return 0; }
	try {
		if (action != Action::Delete && reviews.contains(Wire::Scope(Transfer::Account(session)))) { if (done) done({ u"busy"_q }); return 0; }
		const auto operation = new Operation(this, ++_nextId, session,
			action, std::move(password), std::move(progress), std::move(done));
		_active = operation;
		crl::on_main(operation, [=] { operation->start(); });
		return operation->id;
	} catch (...) { if (done) done({ u"secure_store_failed"_q }); return 0; }
}

void Service::cancel(OperationId id) {
	if (_active && _active->id == id) _active->cancel();
}

void Service::cancelAutomatic(not_null<Main::Session*> session) {
	if (_active && _active->isAutomatic(session)) _active->cancel();
}

void Service::forget(not_null<Main::Session*> session, Callback done) {
	if (_active && _active->belongsTo(session)) _active->cancel();
	try {
		const auto scope = Wire::Scope(Transfer::Account(session));
		if (!SaveEnabled(scope, false)) Wire::Invalid();
		_dirty.erase(scope); reviews.erase(scope);
		Core::App().settings().writePref<bool>(Pref(scope, "receive"), false);
		for (const auto key : { "head", "fingerprint", "sent", "blocked-head", "blocked-fingerprint", "blocked-result", "checked", "retry", "failures" }) Clear(scope, key);
		Write(scope, "result", "forgotten");
		if (!Local::writeSettingsForImport()) Wire::Invalid();
		schedulePolling(); StatusEvents.fire({});
		const auto result = Secrets::Remove(Secrets::Slot::BotSettingsSync, scope);
		if (result != Secrets::Status::Success && result != Secrets::Status::Missing) Wire::Invalid();
		status = u"forgotten"_q;
		done({ status });
	} catch (...) {
		status = u"secure_store_failed"_q;
		done({ status });
	}
}

void Service::finished(Operation *operation, const QString &scope,
		bool automatic, QString result, qint64 floodWait) {
	if (_active == operation) _active.clear();
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto success = result == u"saved"_q || result == u"synced"_q || result == u"up_to_date"_q
		|| result == u"automatic_on"_q || result == u"receive_on"_q || result == u"received"_q;
	Write(scope, "result", result.toUtf8());
	if ((automatic && result != u"paused"_q) || success || floodWait) {
		Write(scope, "checked", QByteArray::number(now));
		const auto failures = success ? 0 : std::min(8LL, Number(scope, "failures") + 1);
		const auto minutes = std::clamp(Number(scope, "interval", 30), 15LL, 1440LL);
		const auto delay = std::max(floodWait, success ? 0LL : std::min(86400000LL, minutes * 60000 * (1LL << failures)));
		Write(scope, "failures", QByteArray::number(failures));
		Write(scope, "retry", QByteArray::number(delay > std::numeric_limits<qint64>::max() - now ? std::numeric_limits<qint64>::max() : now + delay));
	}
	if (!Local::writeSettingsForImport()) result = u"secure_store_failed"_q;
	status = std::move(result);
	if (automatic && !success) _dirty.emplace(scope);
	else if (!_dirty.empty()) schedule();
	schedulePolling(); StatusEvents.fire({});
}

void Service::schedulePolling(bool opening) {
	_polling.stop();
	const auto session = Core::App().maybePrimarySession();
	if (!session || (!Enabled(session) && !ReceiveEnabled(session))) return;
	const auto scope = Wire::Scope(Transfer::Account(session));
	if (reviews.contains(scope)) return;
	const auto now = QDateTime::currentMSecsSinceEpoch();
	const auto next = opening
		? std::max(LastCheck(session) + 60000, Number(scope, "retry")) : NextCheck(session);
	_polling.start(int(std::clamp(next - now, 1000LL, 86400000LL)));
}

void Service::check() {
	const auto session = Core::App().maybePrimarySession();
	if (!session || (!Enabled(session) && !ReceiveEnabled(session))) return;
	const auto scope = Wire::Scope(Transfer::Account(session));
	if (QDateTime::currentMSecsSinceEpoch() < Number(scope, "retry")) { schedulePolling(); return; }
	if (reviews.contains(scope)) return;
	if (_active || CryptoBusy.load()) { _polling.start(60000); return; }
	begin(session, Action::Check, nullptr, nullptr, nullptr);
}

void Service::changed() {
	const auto session = Core::App().maybePrimarySession();
	if (!session || !Enabled(session)) return;
	_dirty.emplace(Wire::Scope(Transfer::Account(session)));
	schedule();
}

void Service::schedule() { _debounce.start(kDebounce); }

void Service::automatic() {
	const auto session = Core::App().maybePrimarySession();
	if (_active || CryptoBusy.load() || !session || !Enabled(session)) return;
	const auto scope = Wire::Scope(Transfer::Account(session));
	if (reviews.contains(scope) || QDateTime::currentMSecsSinceEpoch() < Number(scope, "retry") || !_dirty.erase(scope)) return;
	try {
		const auto snapshot = Transfer::Snapshot(session);
		if (!snapshot) { _dirty.emplace(scope); return; }
		if (Text(scope, "sent") == Fingerprint(*snapshot)) { status = u"up_to_date"_q; return; }
	} catch (...) { _dirty.emplace(scope); return; }
	begin(session, Action::Automatic, nullptr, nullptr, nullptr);
}

Service *Instance() { static const auto result = new Service(); return result; }

} // namespace

void Start() { Instance(); }
bool Configured(not_null<Main::Session*> session) {
	return Secrets::Contains(Secrets::Slot::BotSettingsSync, Wire::Scope(Transfer::Account(session))) == Secrets::Status::Success;
}
bool Enabled(not_null<Main::Session*> session) {
	return Core::App().settings().readPref<bool>(Flag(Wire::Scope(Transfer::Account(session))));
}
bool ReceiveEnabled(not_null<Main::Session*> session) {
	return Core::App().settings().readPref<bool>(Pref(Wire::Scope(Transfer::Account(session)), "receive"));
}
int IntervalMinutes(not_null<Main::Session*> session) {
	return int(std::clamp(Number(Wire::Scope(Transfer::Account(session)), "interval", 30), 15LL, 1440LL));
}
qint64 LastCheck(not_null<Main::Session*> session) { return Number(Wire::Scope(Transfer::Account(session)), "checked"); }
qint64 NextCheck(not_null<Main::Session*> session) {
	return std::max(LastCheck(session) ? LastCheck(session) + IntervalMinutes(session) * 60000LL : 0LL,
		Number(Wire::Scope(Transfer::Account(session)), "retry"));
}
bool SetInterval(not_null<Main::Session*> session, int minutes) {
	if (minutes < 15 || minutes > 1440) return false;
	Write(Wire::Scope(Transfer::Account(session)), "interval", QByteArray::number(minutes));
	if (!Local::writeSettingsForImport()) return false;
	Instance()->schedulePolling(); StatusEvents.fire({}); return true;
}
QString Status() { return Instance()->status; }
QString Status(not_null<Main::Session*> session) {
	const auto value = Text(Wire::Scope(Transfer::Account(session)), "result");
	return value.isEmpty() ? u"ready"_q : value;
}
rpl::producer<> StatusChanges() { return StatusEvents.events(); }
OperationId Configure(not_null<Main::Session*> session,
		std::shared_ptr<Secrets::Value> password, Progress progress, Callback done) {
	return Instance()->begin(session, Action::Configure, std::move(password), std::move(progress), std::move(done));
}
OperationId Send(not_null<Main::Session*> session, Progress progress, Callback done) {
	return Instance()->begin(session, Action::Send, nullptr, std::move(progress), std::move(done));
}
OperationId Receive(not_null<Main::Session*> session, Progress progress, Callback done) {
	return Instance()->begin(session, Action::Receive, nullptr, std::move(progress), std::move(done));
}
OperationId Delete(not_null<Main::Session*> session, Progress progress, Callback done) {
	Instance()->cancelAutomatic(session);
	const auto scope = Wire::Scope(Transfer::Account(session));
	Core::App().settings().writePref<bool>(Pref(scope, "receive"), false);
	if (!SaveEnabled(scope, false)) { done({ u"secure_store_failed"_q }); return 0; }
	return Instance()->begin(session, Action::Delete, nullptr, std::move(progress), std::move(done));
}
OperationId SetEnabled(not_null<Main::Session*> session, bool enabled,
		Progress progress, Callback done) {
	if (enabled) return Instance()->begin(session, Action::Enable, nullptr, std::move(progress), std::move(done));
	Instance()->cancelAutomatic(session);
	const auto scope = Wire::Scope(Transfer::Account(session));
	auto result = SaveEnabled(scope, false) ? u"automatic_off"_q : u"secure_store_failed"_q;
	Write(scope, "result", result.toUtf8());
	if (!Local::writeSettingsForImport()) result = u"secure_store_failed"_q;
	Instance()->status = result; Instance()->schedulePolling(); StatusEvents.fire({});
	done({ result });
	return 0;
}
OperationId SetReceiveEnabled(not_null<Main::Session*> session, bool enabled,
		Progress progress, Callback done) {
	if (enabled) return Instance()->begin(session, Action::EnableReceive, nullptr, std::move(progress), std::move(done));
	Instance()->cancelAutomatic(session);
	const auto scope = Wire::Scope(Transfer::Account(session));
	Core::App().settings().writePref<bool>(Pref(scope, "receive"), false);
	Write(scope, "result", "receive_off");
	const auto result = Local::writeSettingsForImport() ? u"receive_off"_q : u"secure_store_failed"_q;
	Instance()->status = result; Instance()->schedulePolling(); StatusEvents.fire({});
	done({ result }); return 0;
}
void Forget(not_null<Main::Session*> session, Callback done) { Instance()->forget(session, std::move(done)); }
void Cancel(OperationId id) { Instance()->cancel(id); }

} // namespace Unigram::BotSync
