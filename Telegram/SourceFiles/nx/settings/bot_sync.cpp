#include "nx/settings/bot_sync.h"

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
#include "nx/settings/chat_settings.h"
#include "nx/settings/general_settings.h"
#include "nx/settings/server_sync_wire.h"
#include "nx/settings/settings_transfer.h"
#include "nx/translation/translation_settings.h"
#include "storage/localstorage.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QTimer>
#include <atomic>
#include <sstream>

namespace Nx::BotSync {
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
const auto kHeadKey = u"nx_settings_v1"_q;
std::atomic<bool> CryptoBusy = false;
std::map<QString, QString> Fingerprints;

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
	nx_settings_file_wipe(encoded->data(), encoded->size());
	return QString::fromLatin1(Wire::Hash(value.bytes()).toHex());
}

int Integer(const Object &value, const QString &key) {
	const auto entry = value.value(key);
	const auto result = entry.toInt(-1);
	if (!entry.isDouble() || result < 0 || entry.toDouble() != result) {
		Wire::Invalid();
	}
	return result;
}

struct Head {
	QString raw;
	QString generation;
	QString hash;
	int chunks = 0;
	int bytes = 0;

	explicit Head(QString text) : raw(std::move(text)) {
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
		return kHeadKey + u"_"_q + generation + u"_"_q + QString::number(index);
	}

	QStringList keys() const {
		auto result = QStringList();
		for (auto i = 0; i < chunks; ++i) result.push_back(key(i));
		return result;
	}
};

enum class Action { Configure, Send, Receive, Delete, Enable, Automatic };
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
		bool automatic, const QString &status);

	QString status = u"ready"_q;

private:
	void changed();
	void schedule();
	void automatic();

	OperationId _nextId = 0;
	QPointer<Operation> _active;
	std::set<QString> _dirty;
	QTimer _debounce;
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
		return _action == Action::Automatic && _session.get() == session;
	}
	bool belongsTo(Main::Session *session) const { return _session.get() == session; }
	const OperationId id = 0;

private:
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
			remove({ kHeadKey }, [=] {
				invoke(u"getStorageKeys"_q, {}, [=](QString data) {
					const auto parsed = QJsonDocument::fromJson(data.toUtf8());
					if (!parsed.isArray() || parsed.array().size() > 1024) Wire::Invalid();
					auto keys = QStringList();
					for (const auto &entry : parsed.array()) {
						if (!entry.isString() || entry.toString().size() > 128) Wire::Invalid();
						const auto key = entry.toString();
						if (key == kHeadKey || QRegularExpression(
								u"^nx_settings_v1_[a-f0-9]{32}_([0-9]|[1-9][0-9])$"_q).match(key).hasMatch()) keys.push_back(key);
					}
					remove(std::move(keys), [=] { saveCleanup({}); finish({ u"deleted"_q }); });
				});
			});
		} else {
			readHead([=](QString raw) {
				_previous = raw;
				if (raw.isEmpty()) {
					if (_action == Action::Receive) fail(u"empty"_q);
					else prepared(std::nullopt);
				} else {
					_remote.emplace(raw);
					readChunks(0, {}, [=](QByteArray file) {
						recheck([=] { decrypt(file); });
					});
				}
			});
		}
	}

	void readHead(Fn<void(QString)> done) {
		get({ kHeadKey }, [=](Object values) { done(values.value(kHeadKey).toString()); });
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
					guard->fail(u"decrypt_failed"_q); return;
				}
				try { guard->prepared(std::move(document)); }
				catch (...) { guard->fail(u"invalid_data"_q); }
			});
		});
	}

	void prepared(std::optional<File::Document> document) {
		if (_action == Action::Receive) { finish({ u"received"_q, std::move(document) }); return; }
		const auto snapshot = Transfer::Snapshot(_session.get());
		if (!snapshot) { fail(u"secure_store_failed"_q); return; }
		_fingerprint = Fingerprint(*snapshot);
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
					Fingerprints[_scope] = _fingerprint;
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
		const auto raw = Core::App().settings().readPref<QByteArray>("nx-bot-sync-cleanup-" + _scope.toStdString());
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
		Core::App().settings().writePref<QByteArray>("nx-bot-sync-cleanup-" + _scope.toStdString(), QJsonDocument(array).toJson(QJsonDocument::Compact));
		if (!Local::writeSettingsForImport()) Wire::Invalid();
	}

	void rememberCleanup(const Head &value) {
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
		if (valid()) fail(error.type().startsWith(u"FLOOD_WAIT"_q) ? u"flood_wait"_q : u"telegram_failed"_q);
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
		_service->finished(this, _scope, _action == Action::Automatic, result.message);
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
	QString _previous;
	QString _fingerprint;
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
	QObject::connect(&_debounce, &QTimer::timeout, this, [=] { automatic(); });
	const auto changes = [=] { changed(); };
	General::Changes() | rpl::on_next(changes, _lifetime);
	Chats::Changes() | rpl::on_next(changes, _lifetime);
	Translation::Changes() | rpl::on_next(changes, _lifetime);
	Core::App().domain().activeSessionValue() | rpl::on_next([=](Main::Session *session) {
		if (_active && !_active->belongsTo(session)) _active->cancel();
		if (!session || !Enabled(session)) return;
		const auto scope = Wire::Scope(Transfer::Account(session));
		if (!Fingerprints.contains(scope)) {
			try {
				if (const auto snapshot = Transfer::Snapshot(session)) Fingerprints[scope] = Fingerprint(*snapshot);
			} catch (...) { }
		}
		if (_dirty.contains(scope)) schedule();
	}, _lifetime);
	Transfer::SelectionChanges() | rpl::on_next([=] {
		if (_active) _active->cancel();
		changed();
	}, _lifetime);
}

OperationId Service::begin(not_null<Main::Session*> session, Action action,
		std::shared_ptr<Secrets::Value> password, Progress progress, Callback done) {
	if (_active || CryptoBusy.load()) { if (done) done({ u"busy"_q }); return 0; }
	try {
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
		_dirty.erase(scope);
		Fingerprints.erase(scope);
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
		bool automatic, const QString &result) {
	if (_active == operation) _active.clear();
	status = result;
	if (automatic && result != u"saved"_q) _dirty.emplace(scope);
	else if (!_dirty.empty()) schedule();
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
	if (!_dirty.erase(scope)) return;
	try {
		const auto snapshot = Transfer::Snapshot(session);
		if (!snapshot) { _dirty.emplace(scope); return; }
		const auto found = Fingerprints.find(scope);
		if (found != Fingerprints.end() && found->second == Fingerprint(*snapshot)) { status = u"up_to_date"_q; return; }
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
QString Status() { return Instance()->status; }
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
	if (!SaveEnabled(Wire::Scope(Transfer::Account(session)), false)) { done({ u"secure_store_failed"_q }); return 0; }
	return Instance()->begin(session, Action::Delete, nullptr, std::move(progress), std::move(done));
}
OperationId SetEnabled(not_null<Main::Session*> session, bool enabled,
		Progress progress, Callback done) {
	if (enabled) return Instance()->begin(session, Action::Enable, nullptr, std::move(progress), std::move(done));
	Instance()->cancelAutomatic(session);
	done({ SaveEnabled(Wire::Scope(Transfer::Account(session)), false) ? u"automatic_off"_q : u"secure_store_failed"_q });
	return 0;
}
void Forget(not_null<Main::Session*> session, Callback done) { Instance()->forget(session, std::move(done)); }
void Cancel(OperationId id) { Instance()->cancel(id); }

} // namespace Nx::BotSync
