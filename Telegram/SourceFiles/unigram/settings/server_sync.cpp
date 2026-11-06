#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_pairing_code.h"
#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/version.h"
#include "crl/crl_on_main.h"
#include "crl/crl_queue.h"
#include "data/data_peer.h"
#include "data/data_user.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "unigram/history/message_history.h"
#include "unigram/secrets/secret_store.h"
#include "unigram/settings/bot_sync.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/settings/cloud_sync_settings.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/ghost_mode.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/server_sync_http.h"
#include "unigram/settings/server_sync_pairing.h"
#include "unigram/settings/server_sync_resume.h"
#include "unigram/settings/server_sync_recovery.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "unigram/translation/translation_settings.h"
#include "rpl/event_stream.h"
#include "storage/localstorage.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QTimer>
#include <QtCore/QSysInfo>
#include <chrono>
#include <mutex>
#ifdef Q_OS_WIN
#include <windows.h>
#include <io.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Unigram::ServerSync {
namespace {

namespace Client = Sync::Client;
namespace File = Sync::File;
namespace Transfer = SettingsTransfer;
using namespace Sync::Contracts;
using Object = QJsonObject;
using namespace std::literals;
constexpr auto kInvitationRefreshSeconds = 60;
constexpr auto kPlatform = Platform::Desktop;
rpl::event_stream<> StateChanged;

qint64 Now() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
QString Flag(Main::Session *session) { return u"nx-sync-enabled-"_q+Wire::Scope(Transfer::Account(session)); }
QString HistoryFlag(Main::Session *session) { return Flag(session) + u"-history"_q; }
Object Read(Main::Session *session) {
	auto value = Secrets::Read(Secrets::Slot::SettingsSync,Wire::Scope(Transfer::Account(session)));
	if (value.status == Secrets::Status::Missing) return {};
	if (value.status != Secrets::Status::Success) Wire::Invalid();
	const auto parsed = QJsonDocument::fromJson(value.value.bytes());
	if (!parsed.isObject() || parsed.object()[u"version"_q].toInt() != 1 || !Wire::Account(parsed.object()).matches(Transfer::Account(session))) Wire::Invalid();
	return parsed.object();
}
void Save(Main::Session *session,const Object &config) {
	if (Secrets::Write(Secrets::Slot::SettingsSync,Secrets::Value(QJsonDocument(config).toJson(QJsonDocument::Compact)),Wire::Scope(Transfer::Account(session))) != Secrets::Status::Success) Wire::Invalid();
	Core::App().settings().writePref<bool>(Flag(session).toStdString(),config[u"enabled"_q].toBool());
	Core::App().settings().writePref<bool>(HistoryFlag(session).toStdString(),config[u"history_enabled"_q].toBool());
	if (!Local::writeSettingsForImport()) Wire::Invalid();
	StateChanged.fire({});
}
Selection Selected() {
	auto result = Transfer::Selection(); if (!result) Wire::Invalid(); result->enabled = true; return *result;
}
QString Policy() {
	const auto selected = Selected(); auto writer = Client::Writer("NX-SYNC-SELECTION");
	for (const auto &[id,direction] : selected.categories) writer.Field(id).Counter(int(direction));
	writer.Flag(true);
	for (const auto &[id,direction] : selected.fields) writer.Field(id).Counter(int(direction));
	return QString::fromLatin1(Wire::Hash(Wire::Array(writer.Finish())).toHex());
}
QString Path(const Object &config,const QString &suffix) {
	const auto id = config[u"profile_id"_q].toString(); if (!Client::ValidId(id.toStdString())) Wire::Invalid();
	return u"/v1/profiles/"_q+id+suffix;
}
QByteArray InvitationAAD(const Object &config) {
	return Wire::Array(Client::Writer("NX-SYNC-KEYS\0v1\0"sv).Field(config[u"profile_id"_q].toString().toStdString())
		.Field(config[u"generation"_q].toString().toStdString()).Field(config[u"device_id"_q].toString().toStdString()).Finish());
}
void CheckCredential(const Object &config,const Object &credential) {
	for (const auto key : {"profile_id","device_id","generation","token"}) if (config[QLatin1String(key)] != credential[QLatin1String(key)]) Wire::Invalid();
}
void ImportOwnerSeed(Object &config, const Object &share) {
	if (!share.contains(u"owner_seed"_q)) return;
	auto seed = Wire::Raw(share,"owner_seed");
	auto publicKey = QByteArray(32,'\0');
	const auto valid = seed.size() == 32
		&& unigram_sync_public(reinterpret_cast<const unsigned char*>(seed.constData()),
			reinterpret_cast<unsigned char*>(publicKey.data())) == 0
		&& publicKey == Wire::Raw(config,"owner_public_key");
	Wire::Wipe(seed);
	if (!valid) Wire::Invalid();
	config[u"owner_seed"_q] = share[u"owner_seed"_q];
}
QByteArray AdministrationAAD(const Object &packet) {
	auto writer = Client::Writer("NX-SYNC-ADMIN-BOX\0v1\0"sv);
	for (const auto key : {"profile_id","generation","device_id","operation_id"}) {
		writer.Field(packet[QLatin1String(key)].toString().toStdString());
	}
	writer.Counter(Wire::Number(packet,"expected_revision"))
		.Counter(Wire::Number(packet,"key_epoch"));
	return Wire::Array(writer.Finish());
}
QByteArray AdministrationBytes(const Object &packet) {
	auto writer = Client::Writer("NX-SYNC-ADMINISTRATION\0v1\0"sv);
	for (const auto key : {"profile_id","generation","device_id","operation_id"}) {
		writer.Field(packet[QLatin1String(key)].toString().toStdString());
	}
	writer.Counter(Wire::Number(packet,"expected_revision"))
		.Counter(Wire::Number(packet,"key_epoch"))
		.Raw(Wire::Vector(Wire::Hash(Wire::Raw(packet,"payload"))));
	return Wire::Array(writer.Finish());
}
bool SyncDirectory(const QString &path) {
#ifdef Q_OS_WIN
	return true;
#else
	const auto descriptor = ::open(QFile::encodeName(path).constData(),O_RDONLY | O_DIRECTORY | O_CLOEXEC);
	if (descriptor < 0) return false;
	const auto synced = ::fsync(descriptor) == 0; ::close(descriptor); return synced;
#endif
}

PeerId FocusedHistory(Main::Session *session) {
	const auto window = Core::App().activeWindow();
	const auto controller = window ? window->sessionController() : nullptr;
	if (!controller || &controller->session() != session) return PeerId();
	const auto peer = controller->activeChatCurrent().peer();
	return peer ? peer->id : PeerId();
}

struct PreparedHistory {
	Object manifest;
	std::vector<QByteArray> pages;
	QString digest;
	bool success = false;
};

struct PreparedSettings {
	Object pending;
	QString digest;
};

void PrepareHistory(Object config, QString chat, qint64 revision, qint64 sequence,
		QString previous, std::vector<QByteArray> pages, Fn<void(PreparedHistory)> done) {
	static const auto queue = new crl::queue();
	queue->async([config, chat, revision, sequence, previous, pages = std::move(pages), done = std::move(done)]() mutable {
		auto result = PreparedHistory();
		try {
			if (revision == INT64_MAX || sequence == INT64_MAX || pages.empty() || pages.size() > 1024) Wire::Invalid();
			auto writer = Client::Writer("NX-HISTORY-SNAPSHOT\0v1\0"sv).Count(pages.size());
			for (const auto &page : pages) writer.Raw(Wire::Vector(Wire::Hash(page)));
			result.digest = QString::fromLatin1(Wire::Hash(Wire::Array(writer.Finish())).toHex());
			if (result.digest != previous) {
				result.manifest = { {u"profile_id"_q,config[u"profile_id"_q]}, {u"device_id"_q,config[u"device_id"_q]},
					{u"generation"_q,config[u"generation"_q]}, {u"operation_id"_q,Wire::RandomId()}, {u"chat_id"_q,chat},
					{u"expected_revision"_q,QString::number(revision)}, {u"sequence"_q,QString::number(sequence+1)},
					{u"key_epoch"_q,config[u"key_epoch"_q]}, {u"mode_epoch"_q,config[u"mode_epoch"_q]}, {u"cipher_mode"_q,u"e2ee"_q} };
				auto parts = QJsonArray();
				for (auto i = 0; i != pages.size(); ++i) {
					auto encrypted = Wire::Crypt(config,"root_key",1,Wire::HistoryAAD(result.manifest,i),pages[i],true);
					Wire::Wipe(pages[i]); pages[i] = std::move(encrypted);
					parts.push_back(Object{ {u"size"_q,QString::number(pages[i].size())},
						{u"sha256"_q,QString::fromLatin1(Wire::Hash(pages[i]).toHex())} });
				}
				result.manifest[u"parts"_q] = parts;
				result.manifest[u"signature"_q] = QString::fromLatin1(Wire::Sign(config,"device_seed",Wire::HistoryBytes(result.manifest)).toBase64());
				result.pages = std::move(pages);
			}
			result.success = true;
		} catch (...) { }
		for (auto &page : pages) Wire::Wipe(page);
		crl::on_main([done, result = std::move(result)]() mutable { done(std::move(result)); });
	});
}

enum class CheckpointKind { State, LocalEdits };
std::recursive_mutex CheckpointMutex;

class Checkpoint {
public:
	Client::State state;
	Object metadata;
	explicit Checkpoint(
		Object config,
		bool reset = false,
		CheckpointKind kind = CheckpointKind::State)
	: _config(std::move(config))
	, _scope(Wire::Scope(Wire::Account(_config)))
	, _aad(_scope + (kind == CheckpointKind::LocalEdits ? u"/local-edits"_q : QString()))
	, _resetLocalEdits(reset && kind == CheckpointKind::State) {
		const auto lock = std::lock_guard(CheckpointMutex);
		const auto directory = cWorkingDir()+u"tdata/nx-sync-v1"_q;
		if (QFileInfo(directory).isSymLink() || !QDir().mkpath(directory)
			|| !QFile::setPermissions(directory,QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner)) Wire::Invalid();
		_path = directory + u"/"_q + _scope
			+ (kind == CheckpointKind::LocalEdits ? u".edits"_q : u".state"_q);
		if (QFileInfo(_path).isSymLink()) Wire::Invalid();
		if (reset || !QFile::exists(_path)) {
			initialize();
			return;
		}
		auto file = QFile(_path);
		if (!file.open(QIODevice::ReadOnly) || file.size() <= 40 || file.size() > UNIGRAM_SYNC_LOCAL_MAX_BYTES) Wire::Invalid();
		auto plaintext = Wire::Crypt(_config,"local_key",3,_aad.toUtf8(),file.read(UNIGRAM_SYNC_LOCAL_MAX_BYTES),false);
		const auto parsed = QJsonDocument::fromJson(plaintext);
		_savedDigest = Wire::Hash(plaintext); Wire::Wipe(plaintext);
		if (!parsed.isObject() || parsed.object()[u"version"_q].toInt() != 1) {
			Wire::Invalid();
		}
		metadata = parsed.object();
		if (metadata.contains(u"mode_epoch"_q)
			&& Wire::Number(metadata,"mode_epoch") != Wire::Number(_config,"mode_epoch")) {
			initialize();
			_savedDigest.clear();
			return;
		}
		const auto entries = Client::Decode(Wire::Vector(Wire::Raw(metadata,"entries")),Wire::Account(_config));
		const auto observed = Client::Decode(Wire::Vector(Wire::Raw(metadata,"observed")),Wire::Account(_config));
		if (!entries || !observed || !state.merge(*entries)) Wire::Invalid();
		state.counter = std::max(state.counter,Wire::Number(metadata,"counter"));
		for (const auto &[id,entry] : *observed) state.observed[id] = entry.value;
	}
	void save() {
		const auto lock = std::lock_guard(CheckpointMutex);
		metadata[u"mode_epoch"_q] = _config[u"mode_epoch"_q];
		const auto entries = Client::Encode(Wire::Account(_config),kPlatform,state.entries);
		auto observed = Client::Entries();
		for (const auto &[id,value] : state.observed) observed[id] = {1,_config[u"device_id"_q].toString().toStdString(),value};
		const auto baseline = Client::Encode(Wire::Account(_config),kPlatform,observed);
		if (!entries || !baseline) Wire::Invalid();
		metadata[u"entries"_q] = QString::fromLatin1(Wire::Array(*entries).toBase64());
		metadata[u"observed"_q] = QString::fromLatin1(Wire::Array(*baseline).toBase64());
		metadata[u"counter"_q] = QString::number(state.counter);
		auto plaintext = QJsonDocument(metadata).toJson(QJsonDocument::Compact);
		const auto digest = Wire::Hash(plaintext);
		if (digest == _savedDigest) {
			Wire::Wipe(plaintext);
			if (_resetLocalEdits) {
				Checkpoint(_config, true, CheckpointKind::LocalEdits).save();
				_resetLocalEdits = false;
			}
			return;
		}
		auto box = QByteArray();
		try { box = Wire::Crypt(_config,"local_key",3,_aad.toUtf8(),plaintext,true); } catch (...) { Wire::Wipe(plaintext); throw; }
		Wire::Wipe(plaintext);
		auto file = QSaveFile(_path); file.setDirectWriteFallback(false);
		if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
			|| file.write(box) != box.size() || !file.flush()) Wire::Invalid();
#ifdef Q_OS_WIN
		const auto handle = reinterpret_cast<HANDLE>(_get_osfhandle(file.handle()));
		if (handle == INVALID_HANDLE_VALUE || !FlushFileBuffers(handle)) Wire::Invalid();
#else
		if (::fsync(file.handle()) != 0) Wire::Invalid();
#endif
		if (!file.commit() || !SyncDirectory(QFileInfo(_path).absolutePath())) Wire::Invalid();
		_savedDigest = digest;
		if (_resetLocalEdits) {
			Checkpoint(_config, true, CheckpointKind::LocalEdits).save();
			_resetLocalEdits = false;
		}
	}
	void replayLocalEdits(const File::Document &local);
private:
	void initialize() {
		metadata = {
			{u"version"_q,1},
			{u"revision"_q,u"0"_q},
			{u"sequence"_q,u"0"_q},
			{u"control_revision"_q,u"0"_q},
			{u"cursors"_q,Object()},
			{u"review"_q,true},
			{u"mode_epoch"_q,_config[u"mode_epoch"_q]},
		};
	}

	Object _config;
	QString _scope;
	QString _aad;
	QString _path;
	bool _resetLocalEdits = false;
	QByteArray _savedDigest;

};

class Service final : public QObject {
public:
	Service() : QObject(QCoreApplication::instance()) {
		_timer.setSingleShot(true);
		QObject::connect(&_timer,&QTimer::timeout,this,[=] { tick(); });
		Transfer::SelectionChanges() | rpl::on_next([=] { if (!_applying) cancel(); },_lifetime);
		const auto changed = [=] { if (!_applying) { _requested = true; _next = std::min(_next,Now()+2000); armTimer(2000); } };
		General::Changes() | rpl::on_next(changed,_lifetime);
		General::LocalChanges() | rpl::on_next([=](const QString &key) {
			recordChanges("general", key);
		}, _lifetime);
		Premium::Changes() | rpl::on_next([=](const Premium::Account &) { changed(); }, _lifetime);
		Ghost::Changes() | rpl::on_next([=](const Ghost::Account &) {
			if (!_applying) {
				changed(); _next = 0;
				InvokeQueued(this, [=] { tick(); });
			}
		},_lifetime);
		Chats::LocalChanges() | rpl::on_next([=](const QString &key) {
			recordChanges("chats", key);
		}, _lifetime);
		Chats::Changes() | rpl::on_next([=] {
			if (_historyActive && _session.get() && !HistoryEnabled(_session.get())) cancel();
			changed();
		},_lifetime);
		Translation::Changes() | rpl::on_next(changed,_lifetime);
		Translation::LocalChanges() | rpl::on_next([=](const QString &key) {
			recordChanges("translator", key);
		}, _lifetime);
		History::Changes() | rpl::on_next([=](not_null<Main::Session*> session) {
			if (HistoryEnabled(session)) {
				_historyRequested = true; _historyNext = std::min(_historyNext,Now()+5000); armTimer(5000);
			}
		},_lifetime);
		CloudSync::BackendChanges() | rpl::on_next([=] { cancel(); },_lifetime);
		BotSync::StatusChanges() | rpl::on_next([=] {
			if (_historyActive && _session.get() && !HistoryEnabled(_session.get())) cancel();
		},_lifetime);
		Core::App().settings().proxy().connectionTypeChanges() | rpl::on_next([=] { cancel(); },_lifetime);
		Core::App().domain().activeSessionChanges() | rpl::on_next([=] {
			_focusLifetime.destroy(); _focusController = nullptr;
			cancel();
		},_lifetime);
		InvokeQueued(this, [=] { tick(); });
	}
	void recordEdit(not_null<Main::Session*> session, std::string_view id);
	void recordChanges(std::string_view source, const QString &key);
	bool recordAccountField(const File::Account &account, std::string_view id);
	void recordImported(
			not_null<Main::Session*> session,
			const File::Preview &preview,
			const std::set<std::string> &approved);
	void cancel() {
		++_generation; stopWatch(); _requested = true; _next = 0;
		_historyRequested = true; _historyNext = 0; armTimer(0);
		if (_historyAllowed) *_historyAllowed = false;
		if (_http) _http->cancel();
		if (_busy && !_checkpointWorking) finish({u"paused"_q});
	}
	void checkpointFailed(bool invalid, bool pauseInvalid) {
		if (invalid && pauseInvalid) {
			try {
				if (const auto session = _session.get()) {
					_config[u"enabled"_q] = false; _config[u"history_enabled"_q] = false;
					Save(session, _config); stopWatch();
				}
			} catch (...) { }
		}
		finish({u"unavailable"_q});
	}
	void withCheckpoint(Fn<void(Checkpoint&)> action, Fn<void()> next, bool pauseInvalid = false) {
		Expects(_busy && !_checkpointWorking);
		_checkpointWorking = true;
		const auto guard = QPointer(this);
		const auto generation = _generation;
		const auto config = _config;
		const auto checkpoint = _checkpoint;
		static const auto queue = new crl::queue();
		queue->async([=, action = std::move(action), next = std::move(next)]() mutable {
			auto ready = checkpoint;
			auto success = false;
			auto invalid = false;
			try {
				const auto lock = std::lock_guard(CheckpointMutex);
				if (!ready) ready = std::make_shared<Checkpoint>(config);
				action(*ready);
				success = true;
			} catch (const Wire::InvalidData&) { invalid = true; }
			catch (...) { }
			crl::on_main([=, ready = std::move(ready), next = std::move(next)]() mutable {
				if (!guard) return;
				guard->_checkpointWorking = false;
				if (generation != guard->_generation || !guard->_session.get()) {
					auto deferred = std::exchange(guard->_afterCheckpoint, std::vector<Fn<void()>>());
					guard->finish({u"paused"_q});
					for (auto &action : deferred) action();
					return;
				}
				if (!success) { guard->checkpointFailed(invalid, pauseInvalid); return; }
				guard->_checkpoint = std::move(ready);
				try { next(); }
				catch (const Wire::InvalidData&) { guard->checkpointFailed(true, pauseInvalid); }
				catch (...) { guard->checkpointFailed(false, pauseInvalid); }
			});
		});
	}
	bool begin(Main::Session *session,Callback done,bool settingsWork = true) {
		if (_busy) { if (done) done({u"busy"_q}); return false; }
		_busy = true; _settingsWork = settingsWork; _includeHistory = true; _session = base::make_weak(session); _done = std::move(done);
		try { _config = Read(session); return true; } catch (...) { finish({u"unavailable"_q}); return false; }
	}
	void forget(Main::Session *session,Callback done) {
		cancel();
		if (_checkpointWorking) {
			const auto weak = base::make_weak(session);
			_afterCheckpoint.push_back([=, done = std::move(done)]() mutable {
				if (const auto session = weak.get()) forget(session, std::move(done));
				else if (done) done({u"paused"_q});
			});
			return;
		}
		if (_busy) { if (done) done({u"busy"_q}); return; }
		try {
			Core::App().settings().writePref<bool>(Flag(session).toStdString(),false);
			Core::App().settings().writePref<bool>(HistoryFlag(session).toStdString(),false);
			if (!Local::writeSettingsForImport()) Wire::Invalid();
			const auto scope = Wire::Scope(Transfer::Account(session));
			const auto removed = Secrets::Remove(Secrets::Slot::SettingsSync,scope);
			if (removed != Secrets::Status::Success && removed != Secrets::Status::Missing) Wire::Invalid();
			const auto directory = cWorkingDir()+u"tdata/nx-sync-v1"_q;
			if (QFileInfo(directory).isSymLink()) Wire::Invalid();
			for (const auto &suffix : { u".state"_q, u".edits"_q }) {
				const auto path = directory + u"/"_q + scope + suffix;
				if (QFileInfo(path).isSymLink()) Wire::Invalid();
				if (QFile::exists(path) && (!QFile::remove(path) || !SyncDirectory(directory))) Wire::Invalid();
			}
			_config = {};
			StateChanged.fire({});
			if (done) done({u"disconnected"_q});
		} catch (...) { if (done) done({u"unavailable"_q}); }
	}
	void finish(Result result) {
		if (_busy && _includeHistory && !_historyActive && _config[u"history_enabled"_q].toBool()
			&& _session.get() && HistoryEnabled(_session.get()) && (!_review || _publish)
			&& (result.message == u"synced"_q || result.message == u"up_to_date"_q || result.message == u"review_required"_q)) {
			startHistory(std::move(result)); return;
		}
		const auto hadHistory = _historyActive || !_settingsWork;
		_busy = false;
		if (_historyAllowed) *_historyAllowed = false;
		_historyAllowed.reset(); _historyActive = false; _historyPages.clear(); _historyPeers.clear();
		if (const auto closing = _http.release()) { closing->cancel(); closing->deleteLater(); }
		_checkpoint.reset();
		if (result.message == u"unavailable"_q
			|| result.message == u"tls_pin_mismatch"_q) {
			_failures = std::min(_failures+1,7);
			const auto retry = Now()+std::min(300000,2000 << _failures);
			if (_settingsWork) _next = retry;
			if (hadHistory) _historyNext = retry;
		} else {
			_failures = 0;
			if (_settingsWork) _next = Now()+(_requested ? 2000 : (_streamReady ? 300000 : 120000));
			if (hadHistory) _historyNext = Now()+(_historyRequested ? 5000 : 120000);
		}
		auto done = std::exchange(_done,Callback()); if (done) done(std::move(result));
		armTimer(0);
	}
	void request(QByteArray method,QString path,Object body,QByteArray etag,Fn<void(Reply)> next) {
		if (!_http) _http = std::make_unique<Http>(_config,this);
		const auto generation = _generation;
		const auto joining = (path == u"/v1/join"_q || path == u"/v1/bootstrap"_q);
		const auto management = path.contains(u"/server"_q);
		_http->request(std::move(method),std::move(path),std::move(body),std::move(etag),[=, next = std::move(next)](Reply reply) {
			if (!_busy || generation != _generation) return;
			try {
				const auto session = _session.get(); if (!session || Core::App().maybePrimarySession() != session) { finish({u"paused"_q}); return; }
				if (!Wire::Account(_config).matches(Transfer::Account(session))) Wire::Invalid();
				if (_historyActive && !HistoryEnabled(session)) { finish({u"paused"_q}); return; }
				if (!reply.error.isEmpty()) {
					if (management && reply.error == u"invitation_expired"_q) {
						_config.remove(u"server_invitation"_q); Save(session,_config);
					}
					if (management && reply.error == u"revision_conflict"_q && _config.contains(u"administration_pending"_q)) {
						_config.remove(u"administration_pending"_q); Save(session,_config);
					}
					if (joining && reply.status == 401) { finish({u"invitation_expired"_q}); return; }
					if (management && reply.status == 404) {
						_config.remove(u"server_info"_q); Save(session,_config);
						finish({u"server_upgrade_required"_q}); return;
					}
					if (reply.error == u"account_revoked"_q) _config[u"access_revoked"_q] = true;
					if (reply.status == 401 || (reply.status == 403 && (!management || reply.error == u"account_revoked"_q)) || reply.status == 410 || reply.error == u"stale_epoch"_q || reply.error == u"server_reset"_q) {
						_config[u"enabled"_q] = false; _config[u"history_enabled"_q] = false; Save(session,_config); stopWatch();
					}
					finish({reply.error}); return;
				}
				next(std::move(reply));
			} catch (const Wire::InvalidData &) {
				try { if (const auto session = _session.get()) { _config[u"enabled"_q] = false; _config[u"history_enabled"_q] = false; Save(session,_config); stopWatch(); } } catch (...) { }
				finish({u"unavailable"_q});
			} catch (...) { finish({u"unavailable"_q}); }
		});
	}
	void setEnabled(Main::Session *session,bool enabled,Callback done) {
		if (!enabled) {
			cancel();
			if (_checkpointWorking) {
				const auto weak = base::make_weak(session);
				_afterCheckpoint.push_back([=, done = std::move(done)]() mutable {
					if (const auto session = weak.get()) setEnabled(session, false, std::move(done));
					else if (done) done({u"paused"_q});
				});
				return;
			}
			Core::App().settings().writePref<bool>(Flag(session).toStdString(),false);
			if (!Local::writeSettingsForImport()) { if (done) done({u"unavailable"_q}); return; }
		}
		if (!begin(session,std::move(done))) return;
		try {
			if (!_config[u"connected"_q].toBool()) { finish({u"not_connected"_q}); return; }
			if (enabled) {
				const auto checkpoint = Checkpoint(_config);
				if (checkpoint.metadata[u"review"_q].toBool(true)
					|| checkpoint.metadata[u"policy"_q].toString() != Policy()
					|| !checkpoint.metadata.contains(u"sent_hash"_q)) {
					_config[u"enabled"_q] = false;
					Save(session, _config);
					stopWatch();
					auto complete = std::exchange(_done,Callback());
					_busy = false;
					synchronize(
						session,
						true,
						true,
						crl::guard(session, [=](Result result) {
							if (result.message != u"synced"_q) {
								if (complete) {
									complete(std::move(result));
								}
								return;
							}
							setEnabled(session,true,complete);
					}));
					return;
				}
			}
			_config[u"enabled"_q] = enabled; Save(session,_config); _requested = true; finish({enabled ? u"enabled"_q : u"paused"_q});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void adoptModeEpoch(std::int64_t epoch, std::int64_t revision) {
		_config[u"mode_epoch"_q] = QString::number(epoch);
		_config[u"enabled"_q] = false;
		_config[u"history_enabled"_q] = false;
		_config.remove(u"pending_clear"_q);
		_checkpoint = std::make_unique<Checkpoint>(_config, true);
		_checkpoint->metadata[u"control_revision"_q] = QString::number(revision);
		_checkpoint->save();
		Save(_session.get(), _config);
		stopWatch();
	}
	void publishClear(Object control) {
		const auto expected = Wire::Number(control,"expected_revision");
		if (expected == INT64_MAX) Wire::Invalid();
		const auto writers = Wire::VerifyControl(_config,control,expected+1,true);
		if (!writers.contains(_config[u"device_id"_q].toString().toStdString())) Wire::Invalid();
		request(
			"PUT",
			Path(_config,u"/control"_q),
			control,
			{},
			[=](Reply reply) {
				if (reply.body[u"operation_id"_q] != control[u"operation_id"_q]
					|| Wire::Number(reply.body,"revision") != expected+1) Wire::Invalid();
				adoptModeEpoch(Wire::Number(control,"mode_epoch"),expected+1);
				finish({u"cloud_cleared"_q});
			});
	}
	void clearData(Main::Session *session, Callback done) {
		if (_busy) {
			if (done) done({u"busy"_q});
			return;
		}
		cancel();
		if (!begin(session,std::move(done))) return;
		try {
			if (!_config[u"connected"_q].toBool()) {
				finish({u"not_connected"_q});
				return;
			}
			if (!_config.contains(u"owner_seed"_q)) {
				finish({u"clear_owner_required"_q});
				return;
			}
			_config[u"enabled"_q] = false;
			_config[u"history_enabled"_q] = false;
			Save(session,_config);
			if (_config.contains(u"pending_clear"_q)) {
				if (!_config[u"pending_clear"_q].isObject()) Wire::Invalid();
				publishClear(_config[u"pending_clear"_q].toObject());
				return;
			}
			request(
				"GET",
				Path(_config,u"/control"_q),
				{},
				{},
				[=](Reply reply) {
					auto control = reply.body;
					const auto expected = Wire::Number(control,"expected_revision");
					if (expected >= INT64_MAX-1) Wire::Invalid();
					const auto revision = expected+1;
					const auto writers = Wire::VerifyControl(_config,control,revision,true);
					if (reply.etag != '"'+QByteArray::number(revision)+'"'
						|| !writers.contains(_config[u"device_id"_q].toString().toStdString())) Wire::Invalid();
					const auto epoch = Wire::Number(control,"mode_epoch");
					if (epoch == INT64_MAX) Wire::Invalid();
					control[u"expected_revision"_q] = QString::number(revision);
					control[u"mode_epoch"_q] = QString::number(epoch+1);
					control[u"operation_id"_q] = Wire::RandomId();
					control.remove(u"new_owner_signature"_q);
					control[u"signature"_q] = QString::fromLatin1(
						Wire::Sign(_config,"owner_seed",Wire::ControlBytes(control)).toBase64());
					_config[u"pending_clear"_q] = control;
					Save(_session.get(),_config);
					publishClear(std::move(control));
				});
		} catch (...) {
			finish({u"unavailable"_q});
		}
	}
	void deviceOffer(Main::Session *session,Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (!_config[u"connected"_q].toBool() || _config[u"access_revoked"_q].toBool()) { finish({u"not_connected"_q}); return; }
			if (!_config.contains(u"owner_seed"_q)) { finish({u"owner_required"_q}); return; }
			auto offer = Object{{u"version"_q,1}};
			for (const auto key : {"endpoint","profile_id","generation"}) offer[QLatin1String(key)] = _config[QLatin1String(key)];
			Wire::Bind(offer,Transfer::Account(session));
			finish({u"device_offer"_q,Wire::Code(u"nxpair-offer1:"_q,offer)});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void deviceRequest(Main::Session *session,Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (_config.value(u"connected"_q).toBool() && !_config[u"access_revoked"_q].toBool()) { finish({u"already_connected"_q}); return; }
			if (_config.isEmpty()) { _config = Wire::Keys(Transfer::Account(session)); Save(session,_config); }
			auto code = Object{{u"version"_q,1},{u"device_id"_q,_config[u"device_id"_q]},{u"public_key"_q,_config[u"device_public_key"_q]}};
			Wire::Bind(code,Transfer::Account(session)); finish({u"device_request"_q,Wire::Code(u"nxdevice1:"_q,code)});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void prepareRecovery(Main::Session *session, Object remote, QString endpoint, Callback done) {
		if (!begin(session, std::move(done), false)) return;
		try {
			if (!Http::ValidOrigin(QUrl(endpoint))) Wire::Invalid();
			const auto request = Recovery::Enroll(_config, Transfer::Account(session), remote);
			_config[u"endpoint"_q] = endpoint;
			_config[u"pin"_q] = remote[u"pin"_q];
			Save(session, _config);
			finish({u"recovery_prepared"_q, QString::fromUtf8(QJsonDocument(request).toJson(QJsonDocument::Compact))});
		} catch (...) { finish({u"recovery_invalid"_q}); }
	}
	void completeRecovery(Main::Session *session, Object credential, QString pin, QString endpoint, Callback done) {
		if (!begin(session, std::move(done), false)) return;
		try {
			const auto alreadyConnected = _config[u"connected"_q].toBool();
			CheckCredential(_config, credential);
			if (!Http::ValidOrigin(QUrl(endpoint))) Wire::Invalid();
			_config[u"pin"_q] = pin;
			_config[u"endpoint"_q] = endpoint;
			Save(session, _config);
			request("GET", Path(_config, u"/control"_q), {}, {}, [=](Reply reply) {
				const auto revision = reply.etag.mid(1, reply.etag.size()-2).toLongLong();
				if (Wire::VerifyControl(_config, reply.body, revision, true).empty()) Wire::Invalid();
				const auto epoch = Wire::Number(reply.body, "mode_epoch");
				_config.remove(u"recovery_control"_q);
				if (alreadyConnected) {
					if (epoch != Wire::Number(_config, "mode_epoch")) {
						adoptModeEpoch(epoch, revision);
					} else {
						Save(_session.get(), _config);
					}
					finish({u"connected"_q});
				} else {
					_config[u"mode_epoch"_q] = reply.body[u"mode_epoch"_q];
					connected();
				}
			});
		} catch (...) { finish({u"recovery_invalid"_q}); }
	}
	void connect(Main::Session *session,QString code,Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			const auto input = Wire::DecodeCode(u"nxsync1:"_q,code);
			if (!Http::ValidOrigin(QUrl(input[u"endpoint"_q].toString()))) Wire::Invalid();
			if (_config[u"connected"_q].toBool() && !_config[u"access_revoked"_q].toBool()) { finish({u"already_connected"_q}); return; }
			if (input[u"kind"_q].toString() == u"bootstrap"_q) {
				if (_config.isEmpty() || _config[u"ticket"_q] != input[u"ticket"_q]) {
					const auto administration = _config[u"administration"_q];
					_config = Wire::Keys(Transfer::Account(session));
					if (administration.isObject()) {
						_config[u"administration"_q] = administration;
						_config[u"administration_dirty"_q] = true;
					}
					for (const auto key : {"endpoint","pin","generation","ticket"}) _config[QLatin1String(key)] = input[QLatin1String(key)];
					_config[u"profile_id"_q] = Wire::RandomId(); _config[u"bootstrap_operation"_q] = Wire::RandomId();
					auto seed = Wire::Random(32), publicKey = QByteArray(32,'\0');
					if (unigram_sync_public(reinterpret_cast<const unsigned char*>(seed.constData()),reinterpret_cast<unsigned char*>(publicKey.data())) != 0) { Wire::Wipe(seed); Wire::Invalid(); }
					_config[u"owner_seed"_q] = QString::fromLatin1(seed.toBase64()); Wire::Wipe(seed);
					_config[u"owner_public_key"_q] = QString::fromLatin1(publicKey.toBase64());
					auto root = Wire::Random(32); _config[u"root_key"_q] = QString::fromLatin1(root.toBase64()); Wire::Wipe(root);
					_config[u"key_epoch"_q] = u"1"_q; _config[u"mode_epoch"_q] = u"1"_q; Save(session,_config);
				}
				request("POST",u"/v1/bootstrap"_q,Wire::Bootstrap(_config),{},[=](Reply reply) { CheckCredential(_config,reply.body); connected(); });
			} else if (input[u"kind"_q].toString() == u"join"_q) {
				if (_config.isEmpty() || _config[u"device_id"_q] != input[u"device_id"_q]) { finish({u"device_request_required"_q}); return; }
				for (const auto key : {"endpoint","pin","profile_id","generation"}) _config[QLatin1String(key)] = input[QLatin1String(key)];
				if (_config[u"join_ticket"_q] != input[u"ticket"_q]) { _config[u"join_ticket"_q] = input[u"ticket"_q]; _config[u"join_operation"_q] = Wire::RandomId(); Save(session,_config); }
				auto claim = Object{{u"profile_id"_q,_config[u"profile_id"_q]},{u"generation"_q,_config[u"generation"_q]},{u"device_id"_q,_config[u"device_id"_q]},
					{u"operation_id"_q,_config[u"join_operation"_q]},{u"ticket"_q,input[u"ticket"_q]},{u"token"_q,_config[u"token"_q]}};
				auto writer = Client::Writer("NX-SYNC-JOIN\0v1\0"sv);
				for (const auto key : {"profile_id","generation","device_id","operation_id","ticket","token"}) writer.Field(claim[QLatin1String(key)].toString().toStdString());
				claim[u"signature"_q] = QString::fromLatin1(Wire::Sign(_config,"device_seed",Wire::Array(writer.Finish())).toBase64());
				request("POST",u"/v1/join"_q,claim,{},[=](Reply reply) {
					CheckCredential(_config,reply.body[u"credential"_q].toObject());
					auto wrapping = Object{{u"key"_q,input[u"wrapping_key"_q]}};
					auto plaintext = Wire::Crypt(wrapping,"key",2,InvitationAAD(_config),Wire::Raw(reply.body,"box"),false);
					const auto share = QJsonDocument::fromJson(plaintext).object(); Wire::Wipe(plaintext);
					if (!Wire::Account(share).matches(Transfer::Account(session))) Wire::Invalid();
					for (const auto key : {"root_key","owner_public_key","key_epoch","mode_epoch"}) _config[QLatin1String(key)] = share[QLatin1String(key)];
					ImportOwnerSeed(_config,share);
					if (share[u"administration"_q].isObject()) _config[u"administration"_q] = share[u"administration"_q];
					request("GET",Path(_config,u"/control"_q),{},{},[=](Reply control) { const auto writers = Wire::VerifyControl(_config,control.body,control.etag.mid(1,control.etag.size()-2).toLongLong()); if (writers.empty()) Wire::Invalid(); connected(); });
				});
			} else Wire::Invalid();
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void connected() {
		_config[u"connected"_q] = true; _config[u"enabled"_q] = false;
		_config.remove(u"access_revoked"_q); Save(_session.get(),_config);
		auto checkpoint = Checkpoint(_config,true); checkpoint.save(); finish({u"connected"_q});
	}
	void rememberAdministration(Main::Session *session, Object options, Callback done, bool forget = false) {
		try {
			auto config = (_busy && _session.get() == session) ? _config : Read(session);
			if (config.isEmpty()) config = Wire::Keys(Transfer::Account(session));
			if (!Wire::Account(config).matches(Transfer::Account(session))) Wire::Invalid();
			config.remove(u"administration_pending"_q);
			config[u"administration_edit"_q] = Wire::RandomId();
			config[u"administration_dirty"_q] = !forget;
			config[u"administration_opt_out"_q] = forget;
			if (forget) config.remove(u"administration"_q);
			else config[u"administration"_q] = options;
			Save(session,config);
			if (_busy && _session.get() == session) _config = config;
			if (done) done({forget ? u"access_forgotten"_q : u"access_saved"_q});
		} catch (...) { if (done) done({u"secure_store_failed"_q}); }
	}
	Object serverCommand(const QString &action, const QString &target = {}, const QByteArray &hash = {}) {
		auto command = Object{{u"operation_id"_q,Wire::RandomId()}};
		if (!target.isEmpty()) command[u"target"_q] = target;
		if (!hash.isEmpty()) command[u"ticket_hash"_q] = QString::fromLatin1(hash.toBase64());
		auto writer = Client::Writer("NX-SYNC-SERVER\0v1\0"sv);
		writer.Field(action.toStdString())
			.Field(_config[u"profile_id"_q].toString().toStdString())
			.Field(_config[u"generation"_q].toString().toStdString())
			.Field(command[u"operation_id"_q].toString().toStdString())
			.Field(target.toStdString()).Field(Wire::Vector(hash));
		command[u"signature"_q] = QString::fromLatin1(
			Wire::Sign(_config,"device_seed",Wire::Array(writer.Finish())).toBase64());
		return command;
	}
	void serverInfo(Main::Session *session, Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (!_config[u"connected"_q].toBool()) { finish({u"not_connected"_q}); return; }
			auto label = session->user()->name().simplified().left(64);
			label.remove(QChar::Null);
			const auto metadata = Object{{u"account_label"_q,label},
				{u"label"_q,QSysInfo::machineHostName().simplified().left(32)},
				{u"platform"_q,u"desktop"_q},
				{u"version"_q,QString::fromLatin1(AppVersionStr)}};
			request("POST",Path(_config,u"/server/device"_q),metadata,{},[=](Reply) {
				request("GET",Path(_config,u"/server"_q),{},{},[=](Reply reply) {
					const auto info = reply.body;
					if (!info[u"version"_q].isString() || info[u"version"_q].toString().size() > 64
						|| !info[u"access"_q].isObject() || !info[u"updates"_q].isObject()) Wire::Invalid();
					_config[u"server_info"_q] = info; Save(_session.get(),_config);
					if (!info[u"access"_q].toObject()[u"owner"_q].toBool()
						&& !info[u"access"_q].toObject()[u"administrator"_q].toBool()) {
						finish({u"server_info"_q}); return;
					}
					exchangeAdministration();
				});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void exchangeAdministration() {
		request("GET",Path(_config,u"/server/administration"_q),{},{},[=](Reply reply) {
			const auto revision = Wire::Number(reply.body,"revision");
			const auto remote = reply.body[u"packet"_q].toObject();
			if (_config.contains(u"owner_seed"_q)
				&& (_config[u"administration_dirty"_q].toBool() || remote.isEmpty()
					|| _config[u"administration_pending"_q].isObject())) {
				auto packet = _config[u"administration_pending"_q].toObject();
				if (packet.isEmpty()) {
					if (revision == INT64_MAX) Wire::Invalid();
					packet = {{u"profile_id"_q,_config[u"profile_id"_q]},
						{u"generation"_q,_config[u"generation"_q]},
						{u"device_id"_q,_config[u"device_id"_q]},
						{u"operation_id"_q,Wire::RandomId()},
						{u"expected_revision"_q,QString::number(revision)},
						{u"key_epoch"_q,_config[u"key_epoch"_q]}};
					auto share = Object{{u"owner_seed"_q,_config[u"owner_seed"_q]}};
					Wire::Bind(share,Wire::Account(_config));
					if (_config[u"administration"_q].isObject()) share[u"administration"_q] = _config[u"administration"_q];
					auto plaintext = QJsonDocument(share).toJson(QJsonDocument::Compact);
					auto payload = QByteArray();
					try { payload = Wire::Crypt(_config,"root_key",2,AdministrationAAD(packet),plaintext,true); }
					catch (...) { Wire::Wipe(plaintext); throw; }
					Wire::Wipe(plaintext);
					packet[u"payload"_q] = QString::fromLatin1(payload.toBase64());
					packet[u"signature"_q] = QString::fromLatin1(Wire::Sign(_config,"device_seed",AdministrationBytes(packet)).toBase64());
					_config[u"administration_pending"_q] = packet; Save(_session.get(),_config);
				}
				const auto edit = _config[u"administration_edit"_q];
				request("PUT",Path(_config,u"/server/administration"_q),packet,{},[=](Reply receipt) {
					if (receipt.body[u"operation_id"_q] != packet[u"operation_id"_q]
						|| Wire::Number(receipt.body,"revision") != Wire::Number(packet,"expected_revision")+1) Wire::Invalid();
					if (_config[u"administration_edit"_q] == edit) {
						_config.remove(u"administration_pending"_q);
						_config[u"administration_dirty"_q] = false;
					}
					_config[u"administration_revision"_q] = receipt.body[u"revision"_q];
					Save(_session.get(),_config); finish({u"server_info"_q});
				});
				return;
			}
			const auto prior = _config.contains(u"administration_revision"_q) ? Wire::Number(_config,"administration_revision") : 0;
			if (revision < prior) Wire::Invalid();
			if (!remote.isEmpty() && (revision > prior || !_config.contains(u"owner_seed"_q))) {
				if (remote[u"profile_id"_q] != _config[u"profile_id"_q]
					|| remote[u"generation"_q] != _config[u"generation"_q]
					|| remote[u"key_epoch"_q] != _config[u"key_epoch"_q]
					|| Wire::Number(remote,"expected_revision") != revision-1) Wire::Invalid();
				auto plaintext = Wire::Crypt(_config,"root_key",2,AdministrationAAD(remote),Wire::Raw(remote,"payload"),false);
				const auto share = QJsonDocument::fromJson(plaintext).object(); Wire::Wipe(plaintext);
				if (!Wire::Account(share).matches(Wire::Account(_config))) Wire::Invalid();
				ImportOwnerSeed(_config,share);
				if (!_config[u"administration_opt_out"_q].toBool() && share[u"administration"_q].isObject()) _config[u"administration"_q] = share[u"administration"_q];
				_config[u"administration_revision"_q] = QString::number(revision); Save(_session.get(),_config);
			}
			finish({u"server_info"_q});
		});
	}
	void serverAccounts(Main::Session *session, QString after, Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (!after.isEmpty() && !Client::ValidId(after.toStdString())) Wire::Invalid();
			request("GET",Path(_config,u"/server/accounts"_q+(after.isEmpty() ? QString() : u"/"_q+after)),{},{},[=](Reply reply) {
				if (!reply.body[u"accounts"_q].isArray() || reply.body[u"accounts"_q].toArray().size() > 50) Wire::Invalid();
				finish({u"server_accounts"_q,QString::fromUtf8(QJsonDocument(reply.body).toJson(QJsonDocument::Compact))});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void inviteAccount(Main::Session *session, Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			auto pending = _config[u"server_invitation"_q].toObject();
			if (pending.isEmpty() || pending[u"created"_q].toVariant().toLongLong() < QDateTime::currentSecsSinceEpoch()-240) {
				const auto ticket = QString::fromLatin1(Wire::Random(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
				pending = {{u"ticket"_q,ticket},{u"created"_q,QString::number(QDateTime::currentSecsSinceEpoch())},
					{u"command"_q,serverCommand(u"invite"_q,{},Wire::Hash(ticket.toUtf8()))}};
				_config[u"server_invitation"_q] = pending; Save(session,_config);
			}
			request("POST",Path(_config,u"/server/invitations"_q),pending[u"command"_q].toObject(),{},[=](Reply) {
				const auto code = Object{{u"version"_q,1},{u"kind"_q,u"bootstrap"_q},
					{u"endpoint"_q,_config[u"endpoint"_q]},{u"pin"_q,_config[u"pin"_q]},
					{u"generation"_q,_config[u"generation"_q]},{u"ticket"_q,pending[u"ticket"_q]}};
				finish({u"account_invitation"_q,Wire::Code(u"nxsync1:"_q,code)});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void revokeAccount(Main::Session *session, QString target, Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (!target.isEmpty() && !Client::ValidId(target.toStdString())) Wire::Invalid();
			auto command = _config[u"server_revoke"_q].toObject();
			if (command.isEmpty() || command[u"target"_q].toString() != target) {
				command = serverCommand(u"revoke"_q,target);
				_config[u"server_revoke"_q] = command; Save(session,_config);
			}
			request("POST",Path(_config,u"/server/revoke"_q),command,{},[=](Reply) {
				_config.remove(u"server_revoke"_q); _config.remove(u"server_invitation"_q);
				Save(_session.get(),_config); finish({u"accounts_revoked"_q});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void ping(Main::Session *session,Callback done) {
		if (!begin(session,std::move(done))) return;
		if (!_config.contains(u"endpoint"_q)) { finish({u"not_connected"_q}); return; }
		const auto started = Now(); request("GET",u"/health"_q,{},{},[=](Reply reply) {
			finish({reply.body[u"status"_q].toString() == u"ready"_q && reply.body[u"protocol_version"_q].toInt() == 1 ? u"ping:"_q+QString::number(Now()-started) : u"not_ready"_q});
		});
	}
	void synchronize(Main::Session *session,bool review,bool publish,Callback done,bool includeHistory = true) {
		if (!begin(session,std::move(done))) return;
		_includeHistory = includeHistory;
		try {
			if (!_config[u"connected"_q].toBool()) { finish({u"not_connected"_q}); return; }
			if (!review && !_config[u"enabled"_q].toBool()) {
				_review = _publish = false;
				if (HistoryEnabled(session)) startHistory({u"synced"_q});
				else finish({u"paused"_q});
				return;
			}
			_requested = false; _review = review; _publish = publish;
			const auto fingerprint = Policy();
			withCheckpoint([fingerprint, review](Checkpoint &checkpoint) {
				if (checkpoint.metadata[u"policy"_q].toString() != fingerprint || checkpoint.metadata.contains(u"applying"_q)) checkpoint.metadata[u"review"_q] = true;
				if (checkpoint.metadata[u"review"_q].toBool() && !review) checkpoint.save();
			}, [=] {
				if (_checkpoint->metadata[u"review"_q].toBool() && !review) { finish({u"review_required"_q}); return; }
				const auto config = _config;
				const auto selected = Selected();
				const auto local = Transfer::SyncSnapshot(_session.get());
				if (!local) Wire::Invalid();
				const auto revision = _localRevision;
				withCheckpoint([config, selected, local](Checkpoint &checkpoint) {
					checkpoint.replayLocalEdits(*local);
					if (!checkpoint.state.observe(*local, selected, config[u"device_id"_q].toString().toStdString(), false, true)) Wire::Invalid();
					checkpoint.save();
				}, [=] {
					if (revision != _localRevision) { replayLocalEdits(); observe(false, true); _checkpoint->save(); }
					request("GET",Path(_config,u"/state"_q),{},_checkpoint->metadata[u"etag"_q].toString().toLatin1(),[=](Reply reply) {
						if (reply.status == 304) { finishPull(); return; }
						_stateReply = reply; const auto revision = Wire::Number(reply.body,"control_revision");
						if (revision < Wire::Number(_checkpoint->metadata,"control_revision")) Wire::Invalid();
						request("GET",Path(_config,u"/control"_q),{},{},[=](Reply control) {
							if (control.etag != '"'+QByteArray::number(revision)+'"') { finish({u"unavailable"_q}); return; }
							_writers = Wire::VerifyControl(_config,control.body,revision,true);
							const auto epoch = Wire::Number(control.body,"mode_epoch");
							if (epoch != Wire::Number(_config,"mode_epoch")) {
								adoptModeEpoch(epoch,revision);
								finish({u"cloud_cleared"_q});
								return;
							}
							_heads = _stateReply.body[u"heads"_q].toArray();
							_restoreCheckpoint = Resume::CanRestore(_config, _checkpoint->metadata, _stateReply.body);
							if (_heads.size() > 64) {
								Wire::Invalid();
							}
							_headIndex = 0;
							nextEnvelope();
						});
					});
				});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void observe(bool publish, bool deferFirstGhostEdit = false) {
		const auto snapshot = Transfer::SyncSnapshot(_session.get());
		if (!snapshot || !_checkpoint->state.observe(*snapshot,Selected(),_config[u"device_id"_q].toString().toStdString(),publish,deferFirstGhostEdit)) Wire::Invalid();
	}
	void replayLocalEdits();
	void nextEnvelope() {
		if (_headIndex == _heads.size()) {
			_checkpoint->metadata[u"control_revision"_q] = _stateReply.body[u"control_revision"_q];
			_checkpoint->metadata[u"etag"_q] = QString::fromLatin1(_stateReply.etag);
			withCheckpoint([](Checkpoint &checkpoint) { checkpoint.save(); }, [=] { finishPull(); }, true);
			return;
		}
		const auto head = _heads[_headIndex++].toObject(); const auto device = head[u"device_id"_q].toString();
		if (!_writers.contains(device.toStdString())) Wire::Invalid();
		const auto prior = _checkpoint->metadata[u"cursors"_q].toObject()[device].toObject();
		if (!prior.isEmpty()) {
			const auto before = Wire::Number(prior,"sequence"), after = Wire::Number(head,"sequence");
			if (after < before || (after == before && prior[u"sha256"_q] != head[u"sha256"_q])) Wire::Invalid();
			if (after == before) { nextEnvelope(); return; }
		}
		request("GET",Path(_config,u"/envelopes/"_q+device),{},{},[=](Reply envelope) {
			if (envelope.etag != '"'+head[u"revision"_q].toString().toLatin1()+'"') { finish({u"unavailable"_q}); return; }
			auto metadata = _checkpoint->metadata;
			const auto entries = Resume::ReceiveEnvelope(_config, envelope.body, head, _writers, metadata, _restoreCheckpoint);
			if (!_checkpoint->state.merge(entries)) Wire::Invalid();
			_checkpoint->metadata = std::move(metadata);
			auto cursors = _checkpoint->metadata[u"cursors"_q].toObject(); cursors[device] = head; _checkpoint->metadata[u"cursors"_q] = cursors;
			nextEnvelope();
		});
	}
	void abandon() {
		if (_checkpoint->metadata[u"policy"_q].toString() != Policy() && _checkpoint->metadata.contains(u"pending"_q)) {
			_checkpoint->metadata[u"abandoned"_q] = _checkpoint->metadata[u"pending"_q]; _checkpoint->metadata.remove(u"pending"_q);
		}
	}
	void finishPull() {
		const auto config = _config;
		const auto selected = Selected();
		const auto local = Transfer::SyncSnapshot(_session.get());
		if (!local) Wire::Invalid();
		const auto fingerprint = Policy();
		const auto publishing = _publish;
		const auto revision = _localRevision;
		withCheckpoint([config, selected, local, fingerprint, publishing](Checkpoint &checkpoint) {
			checkpoint.replayLocalEdits(*local);
			if (publishing && checkpoint.metadata[u"policy"_q].toString() != fingerprint && checkpoint.metadata.contains(u"pending"_q)) {
				checkpoint.metadata[u"abandoned"_q] = checkpoint.metadata[u"pending"_q]; checkpoint.metadata.remove(u"pending"_q);
			}
			if (!checkpoint.state.observe(*local, selected, config[u"device_id"_q].toString().toStdString(), publishing, !publishing)) Wire::Invalid();
			if (publishing) {
				checkpoint.metadata[u"review"_q] = false; checkpoint.metadata[u"policy"_q] = fingerprint; checkpoint.metadata.remove(u"applying"_q);
			}
			checkpoint.save();
		}, [=] {
			if (revision != _localRevision) { replayLocalEdits(); observe(_publish, !_publish); _checkpoint->save(); }
			finishPreparedPull();
		}, true);
	}
	void finishPreparedPull() {
		if (!_publish) {
			const auto preview = Transfer::SyncPreview(_session.get(),_checkpoint->state.received(Wire::Account(_config),kPlatform,Selected()),_checkpoint->state.deleted(kPlatform,Selected()));
			if (!preview) Wire::Invalid();
			if (_review) { finish({u"preview"_q,{},*preview}); return; }
			auto approved = std::set<std::string>();
			for (const auto &change : preview->changes()) if (change.group != File::Group::Network && change.group != File::Group::Resources) approved.insert(change.id);
			if (!approved.empty()) applyPreview(*preview,approved,false);
		}
		if (_checkpoint->metadata[u"policy"_q].toString() != Policy()) { finish({u"review_required"_q}); return; }
		const auto config = _config;
		const auto selected = Selected();
		const auto prepared = std::make_shared<PreparedSettings>();
		withCheckpoint([config, selected, prepared](Checkpoint &checkpoint) {
			const auto encoded = Client::Encode(Wire::Account(config), kPlatform,
				checkpoint.state.outgoing(config[u"device_id"_q].toString().toStdString(), kPlatform, selected));
			if (!encoded) Wire::Invalid();
			auto bytes = Wire::Array(*encoded);
			const auto wipe = gsl::finally([&] { Wire::Wipe(bytes); });
			prepared->digest = QString::fromLatin1(Wire::Hash(bytes).toHex());
			if (checkpoint.metadata[u"sent_hash"_q].toString() == prepared->digest) return;
			prepared->pending = checkpoint.metadata[u"pending"_q].toObject();
			if (prepared->pending.isEmpty()) {
				const auto sequence = Wire::Number(checkpoint.metadata, "sequence");
				if (sequence == INT64_MAX) Wire::Invalid();
				prepared->pending = Wire::Envelope(config, bytes, Wire::Number(checkpoint.metadata, "revision"), sequence + 1);
				checkpoint.metadata[u"pending"_q] = prepared->pending; checkpoint.metadata[u"pending_hash"_q] = prepared->digest;
				checkpoint.save();
			}
		}, [=] {
			if (prepared->pending.isEmpty()) { finish({u"synced"_q}); return; }
			const auto pending = prepared->pending;
			request("PUT", Path(_config, u"/envelopes/"_q + _config[u"device_id"_q].toString()), pending, {}, [=](Reply receipt) {
				if (receipt.body[u"operation_id"_q] != pending[u"operation_id"_q] || Wire::Number(receipt.body,"revision") != Wire::Number(pending,"expected_revision")+1) Wire::Invalid();
				_checkpoint->metadata[u"revision"_q] = receipt.body[u"revision"_q]; _checkpoint->metadata[u"sequence"_q] = pending[u"sequence"_q];
				_checkpoint->metadata[u"sent_hash"_q] = _checkpoint->metadata[u"pending_hash"_q]; _checkpoint->metadata.remove(u"pending"_q);
				withCheckpoint([](Checkpoint &checkpoint) { checkpoint.save(); }, [=] {
					_requested = _requested || (prepared->digest != _checkpoint->metadata[u"sent_hash"_q].toString());
					finish({u"synced"_q});
				}, true);
			});
		}, true);
	}
	void applyPreview(const File::Preview &preview,const std::set<std::string> &approved,bool acceptPolicy) {
		_checkpoint->metadata[u"applying"_q] = true; _checkpoint->save();
		_applying = true;
		const auto restore = gsl::finally([&] { _applying = false; });
		const auto result = Transfer::Apply(_session.get(),preview,approved);
		if (result != File::ApplyResult::Applied && result != File::ApplyResult::NoChanges) Wire::Invalid();
		if (acceptPolicy) {
			for (const auto &change : preview.changes()) if (!approved.contains(change.id) && change.group != File::Group::Network && change.group != File::Group::Resources) {
				if (!Transfer::Select(change.id,false,Direction::Off)) Wire::Invalid();
			}
			_checkpoint->metadata[u"review"_q] = false; _checkpoint->metadata[u"policy"_q] = Policy();
		}
		_checkpoint->state.observed.clear(); observe(false, true); _checkpoint->metadata.remove(u"applying"_q); _checkpoint->save();
	}
	void apply(Main::Session *session,File::Preview preview,std::set<std::string> approved,Callback done) {
		if (!begin(session,std::move(done))) return;
		try { _checkpoint = std::make_unique<Checkpoint>(_config); abandon(); applyPreview(preview,approved,true); _requested = true; finish({u"applied"_q}); }
		catch (...) { _applying = false; finish({u"unavailable"_q}); }
	}
	void addDevice(Main::Session *session,QString code,Callback done) {
		if (!begin(session,std::move(done))) return;
		try {
			if (!_config.contains(u"owner_seed"_q)) { finish({u"owner_required"_q}); return; }
			const auto device = Wire::DecodeCode(u"nxdevice1:"_q,code);
			if (!Wire::Account(device).matches(Transfer::Account(session)) || !Client::ValidId(device[u"device_id"_q].toString().toStdString()) || Wire::Raw(device,"public_key").size() != 32) Wire::Invalid();
			if (device.contains(u"target_profile_id"_q)) Pairing::Code::VerifyTarget(device,_config);
			_checkpoint = std::make_unique<Checkpoint>(_config);
			const auto pending = _checkpoint->metadata[u"enrollment"_q].toObject();
			const auto expired = pending.contains(u"expires_at"_q) && Wire::Number(pending,"expires_at") <= QDateTime::currentSecsSinceEpoch()+kInvitationRefreshSeconds;
			if (!pending.isEmpty() && !expired && pending[u"device_id"_q] == device[u"device_id"_q]) { issueInvitation(); return; }
			request("GET",Path(_config,u"/control"_q),{},{},[=](Reply reply) {
				const auto revision = reply.etag.mid(1,reply.etag.size()-2).toLongLong();
				const auto writers = Wire::VerifyControl(_config,reply.body,revision); if (writers.empty() || revision == INT64_MAX) Wire::Invalid();
				auto control = reply.body; auto members = control[u"members"_q].toArray(); auto found = false;
				for (const auto value : members) { const auto member = value.toObject(); if (member[u"device_id"_q] == device[u"device_id"_q]) { if (member[u"public_key"_q] != device[u"public_key"_q]) Wire::Invalid(); found = true; } }
				if (!found) members.append(Object{{u"device_id"_q,device[u"device_id"_q]},{u"public_key"_q,device[u"public_key"_q]},{u"role"_q,u"writer"_q}});
				control[u"members"_q] = members; control[u"operation_id"_q] = Wire::RandomId(); control[u"expected_revision"_q] = QString::number(revision);
				control[u"signature"_q] = QString::fromLatin1(Wire::Sign(_config,"owner_seed",Wire::ControlBytes(control)).toBase64());
				auto share = Object(); Wire::Bind(share,Transfer::Account(session));
				for (const auto key : {"root_key","owner_public_key","key_epoch","mode_epoch"}) share[QLatin1String(key)] = _config[QLatin1String(key)];
				share[u"owner_seed"_q] = _config[u"owner_seed"_q];
				if (_config[u"administration"_q].isObject()) share[u"administration"_q] = _config[u"administration"_q];
				const auto ticket = QString::fromLatin1(Wire::Random(32).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
				auto wrapping = Wire::Random(32); const auto wrappingCode = QString::fromLatin1(wrapping.toBase64());
				auto key = Object{{u"key"_q,wrappingCode}}; Wire::Wipe(wrapping); auto target = _config; target[u"device_id"_q] = device[u"device_id"_q];
				auto plaintext = QJsonDocument(share).toJson(QJsonDocument::Compact); auto box = QByteArray();
				try { box = Wire::Crypt(key,"key",2,InvitationAAD(target),plaintext,true); } catch (...) { Wire::Wipe(plaintext); throw; } Wire::Wipe(plaintext);
				auto invitation = Object{{u"profile_id"_q,_config[u"profile_id"_q]},{u"generation"_q,_config[u"generation"_q]},{u"operation_id"_q,Wire::RandomId()},
					{u"expected_revision"_q,QString::number(revision+1)},{u"device_id"_q,device[u"device_id"_q]},
					{u"ticket_hash"_q,QString::fromLatin1(Wire::Hash(ticket.toUtf8()).toBase64())},{u"box"_q,QString::fromLatin1(box.toBase64())}};
				const auto signedBytes = Client::Writer("NX-SYNC-INVITE\0v1\0"sv).Field(_config[u"profile_id"_q].toString().toStdString()).Field(_config[u"generation"_q].toString().toStdString())
					.Field(invitation[u"operation_id"_q].toString().toStdString()).Field(device[u"device_id"_q].toString().toStdString()).Counter(revision+1)
					.Raw(Wire::Vector(Wire::Raw(invitation,"ticket_hash"))).Raw(Wire::Vector(Wire::Hash(box))).Finish();
				invitation[u"signature"_q] = QString::fromLatin1(Wire::Sign(_config,"owner_seed",Wire::Array(signedBytes)).toBase64());
				auto code = Object{{u"version"_q,1},{u"kind"_q,u"join"_q},{u"endpoint"_q,_config[u"endpoint"_q]},{u"pin"_q,_config[u"pin"_q]},
					{u"profile_id"_q,_config[u"profile_id"_q]},{u"generation"_q,_config[u"generation"_q]},{u"device_id"_q,device[u"device_id"_q]},{u"ticket"_q,ticket},{u"wrapping_key"_q,wrappingCode}};
				_checkpoint->metadata[u"enrollment"_q] = Object{{u"device_id"_q,device[u"device_id"_q]},{u"control"_q,control},{u"invitation"_q,invitation},{u"code"_q,code}};
				_checkpoint->save(); issueInvitation();
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void issueInvitation() {
		const auto pending = _checkpoint->metadata[u"enrollment"_q].toObject();
		request("PUT",Path(_config,u"/control"_q),pending[u"control"_q].toObject(),{},[=](Reply control) {
			if (control.body.isEmpty()) Wire::Invalid();
			request("POST",Path(_config,u"/invitations"_q),pending[u"invitation"_q].toObject(),{},[=](Reply issued) {
				if (Wire::Number(issued.body,"expires_at") <= QDateTime::currentSecsSinceEpoch()) {
					_checkpoint->metadata.remove(u"enrollment"_q); _checkpoint->save(); finish({u"invitation_expired"_q}); return;
				}
				auto saved = pending; saved[u"expires_at"_q] = issued.body[u"expires_at"_q];
				_checkpoint->metadata[u"enrollment"_q] = saved; _checkpoint->save();
				auto code = pending[u"code"_q].toObject(); code[u"expires_at"_q] = issued.body[u"expires_at"_q]; finish({u"invitation"_q,Wire::Code(u"nxsync1:"_q,code)});
			});
		});
	}
	void stopWatch() { _watch.reset(); _streamReady = false; _streamRetry = 0; }
	void setHistoryEnabled(Main::Session *session, bool enabled, Callback done) {
		if (!enabled) {
			cancel();
			if (_checkpointWorking) {
				const auto weak = base::make_weak(session);
				_afterCheckpoint.push_back([=, done = std::move(done)]() mutable {
					if (const auto session = weak.get()) setHistoryEnabled(session, false, std::move(done));
					else if (done) done({u"paused"_q});
				});
				return;
			}
		}
		if (!begin(session, std::move(done))) return;
		try {
			if (enabled && (CloudSync::CurrentBackend(session) != CloudSync::Backend::Server || BotSync::Enabled(session) || BotSync::ReceiveEnabled(session))) { finish({u"history_server_only"_q}); return; }
			if (enabled && !_config[u"connected"_q].toBool()) { finish({u"not_connected"_q}); return; }
			if (!_config.isEmpty()) { _config[u"history_enabled"_q] = enabled; Save(session, _config); }
			else {
				Core::App().settings().writePref<bool>(HistoryFlag(session).toStdString(), false);
				if (!Local::writeSettingsForImport()) Wire::Invalid();
			}
			_requested = true; _review = _publish = false;
			finish({enabled ? u"history_enabled"_q : u"history_paused"_q});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void startHistory(Result result) {
		_historyActive = true; _historyResult = std::move(result);
		_historyAllowed = std::make_shared<std::atomic_bool>(true);
		_historyRequested = false;
		try {
			withCheckpoint([](Checkpoint&) { }, [=] {
				request("GET", Path(_config, u"/control"_q), {}, {}, [=](Reply control) {
					const auto expected = Wire::Number(control.body, "expected_revision");
					if (expected == INT64_MAX) Wire::Invalid();
					const auto revision = expected + 1;
					if (control.etag != '"' + QByteArray::number(revision) + '"'
						|| revision < Wire::Number(_checkpoint->metadata, "control_revision")) Wire::Invalid();
					_writers = Wire::VerifyControl(_config, control.body, revision, true);
					const auto epoch = Wire::Number(control.body, "mode_epoch");
					if (epoch != Wire::Number(_config, "mode_epoch")) { adoptModeEpoch(epoch, revision); finish({u"cloud_cleared"_q}); return; }
					_checkpoint->metadata[u"control_revision"_q] = QString::number(revision);
					const auto allowed = _historyAllowed;
					History::SyncChats(_session.get(), [=](std::optional<std::vector<PeerId>> peers) {
						if (!*allowed || !_busy) return;
						resumeHistory([&] {
							if (!peers) { finish({u"unavailable"_q}); return; }
							_historyFocus = FocusedHistory(_session.get());
							_historyPeers = std::move(*peers);
							if (_historyFocus) {
								std::erase(_historyPeers, _historyFocus);
								_historyPeers.insert(_historyPeers.begin(), _historyFocus);
							}
							_historyChatIndex = 0; nextHistoryChat();
						});
					});
				});
			});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void resumeHistory(Fn<void()> next) {
		try {
			const auto session = _session.get();
			if (!session || session != Core::App().maybePrimarySession() || !HistoryEnabled(session)) { finish({u"paused"_q}); return; }
			next();
		} catch (const Wire::InvalidData &) {
			try {
				if (const auto session = _session.get()) {
					_config[u"enabled"_q] = false; _config[u"history_enabled"_q] = false; Save(session,_config);
				}
			} catch (...) { }
			finish({u"unavailable"_q});
		} catch (...) { finish({u"unavailable"_q}); }
	}
	void saveHistoryCache(Fn<void()> next) {
		auto history = _checkpoint->metadata[u"history"_q].toObject();
		if (!history.contains(_historyChat) && history.size() >= 256) history.erase(history.begin());
		history[_historyChat] = _historyCache; _checkpoint->metadata[u"history"_q] = history;
		withCheckpoint([](Checkpoint &checkpoint) { checkpoint.save(); }, std::move(next), true);
	}
	bool historyReceiving() const {
		return _historyPeer && _session.get() && _historyPeer == FocusedHistory(_session.get());
	}
	QString historyPath(const QString &suffix) const { return Path(_config, u"/history/"_q + _historyChat + suffix); }
	void nextHistoryChat() {
		if (_historyChatIndex == _historyPeers.size()) {
			withCheckpoint([](Checkpoint &checkpoint) { checkpoint.save(); }, [=] { finish(std::move(_historyResult)); }, true);
			return;
		}
		_historyPeer = _historyPeers[_historyChatIndex++];
		_historyChat = Wire::HistoryChat(_config, History::CanonicalPeer(_historyPeer));
		_historyCache = _checkpoint->metadata[u"history"_q].toObject()[_historyChat].toObject();
		_historyCache[u"receive_policy"_q] = QString::number(Chats::Int(u"MessageHistoryRetention"_q)) + u":"_q
			+ Chats::Get(u"MessageHistoryLimitMB"_q).toString() + u":"_q + QString::number(Chats::Int(u"SaveDeletedMessagesMode"_q))
			+ u":"_q + QString::number(Chats::Bool(u"EnableSaveDeletedMessages"_q));
		_historyRevision = _historySequence = 0;
		request("GET", historyPath(u"/heads"_q), {}, {}, [=](Reply reply) {
			_historyHeads = reply.body[u"heads"_q].toArray();
			if (!reply.body[u"heads"_q].isArray() || _historyHeads.size() > 64) Wire::Invalid();
			auto seen = std::set<QString>();
			for (const auto &value : _historyHeads) {
				const auto id = value.toObject()[u"device_id"_q].toString();
				if (!_writers.contains(id.toStdString()) || !seen.insert(id).second) Wire::Invalid();
			}
			_historyHeadIndex = 0; nextHistoryHead();
		});
	}
	void nextHistoryHead() {
		if (_historyHeadIndex == _historyHeads.size()) { exportHistory(); return; }
		const auto head = _historyHeads[_historyHeadIndex++].toObject();
		const auto device = head[u"device_id"_q].toString();
		const auto own = device == _config[u"device_id"_q].toString();
		const auto prior = _historyCache[u"cursors"_q].toObject()[device].toObject();
		if (!prior.isEmpty()) {
			const auto before = Wire::Number(prior, "sequence"), after = Wire::Number(head, "sequence");
			if (after < before || (after == before && head[u"sha256"_q] != prior[u"sha256"_q])) Wire::Invalid();
			if (after == before && head[u"revision"_q] == prior[u"revision"_q] && prior[u"policy"_q] == _historyCache[u"receive_policy"_q]) {
				if (own) { _historyRevision = Wire::Number(head, "revision"); _historySequence = after; }
				nextHistoryHead(); return;
			}
		}
		if (!historyReceiving() && !own) { nextHistoryHead(); return; }
		request("GET", historyPath(u"/"_q + device + u"/manifest"_q), {}, {}, [=](Reply reply) {
			if (reply.etag != '"' + head[u"revision"_q].toString().toLatin1() + '"') { finish({u"unavailable"_q}); return; }
			Wire::VerifyHistory(_config, reply.body, head, _historyChat, _writers);
			if (own) { _historyRevision = Wire::Number(head, "revision"); _historySequence = Wire::Number(head, "sequence"); }
			if (!historyReceiving()) { nextHistoryHead(); return; }
			_historyManifest = reply.body; _historyHead = head; _historyPartIndex = 0; nextHistoryPart();
		});
	}
	void nextHistoryPart() {
		if (!historyReceiving()) { nextHistoryHead(); return; }
		const auto parts = _historyManifest[u"parts"_q].toArray();
		if (_historyPartIndex == parts.size()) {
			auto cursors = _historyCache[u"cursors"_q].toObject();
			auto cursor = _historyHead; cursor[u"policy"_q] = _historyCache[u"receive_policy"_q];
			cursors[_historyHead[u"device_id"_q].toString()] = cursor; _historyCache[u"cursors"_q] = cursors;
			saveHistoryCache([=] { nextHistoryHead(); }); return;
		}
		const auto index = _historyPartIndex++;
		const auto manifest = _historyManifest, head = _historyHead;
		const auto expected = parts[index].toObject();
		const auto suffix = u"/"_q + manifest[u"device_id"_q].toString() + u"/"_q + manifest[u"operation_id"_q].toString() + u"/"_q + QString::number(index);
		request("GET", historyPath(suffix), {}, {}, [=](Reply reply) {
			if (!historyReceiving()) { nextHistoryHead(); return; }
			auto box = Wire::Raw(reply.body, "payload");
			if (reply.etag != '"' + head[u"revision"_q].toString().toLatin1() + '"' || box.size() != Wire::Number(expected, "size")
				|| QString::fromLatin1(Wire::Hash(box).toHex()) != expected[u"sha256"_q].toString()) Wire::Invalid();
			auto plain = Wire::Crypt(_config, "root_key", 1, Wire::HistoryAAD(manifest, index), box, false);
			Wire::Wipe(box);
			const auto allowed = _historyAllowed;
			History::ImportChat(_session.get(), _historyPeer, plain, allowed, [=](bool success) {
				if (!*allowed || !_busy) return;
				if (!success) { finish({u"unavailable"_q}); return; }
				resumeHistory([&] { nextHistoryPart(); });
			});
			Wire::Wipe(plain);
		});
	}
	void exportHistory() {
		const auto allowed = _historyAllowed;
		_historyCache[u"receive_policy"_q] = QString::number(Chats::Int(u"MessageHistoryRetention"_q)) + u":"_q
			+ Chats::Get(u"MessageHistoryLimitMB"_q).toString() + u":"_q + QString::number(Chats::Int(u"SaveDeletedMessagesMode"_q))
			+ u":"_q + QString::number(Chats::Bool(u"EnableSaveDeletedMessages"_q));
		const auto previous = _historyExportRevisions.find(historyExportKey());
		History::ExportChat(_session.get(), _historyPeer,
			previous == _historyExportRevisions.end() ? 0 : previous->second,
			[=](std::optional<History::ChatExport> exported) {
			if (!*allowed || !_busy) return;
			if (!exported) { finish({u"unavailable"_q}); return; }
			_historyExportRevision = exported->revision;
			if (exported->pages.empty()) {
				resumeHistory([&] { saveHistoryCache([=] { nextHistoryChat(); }); }); return;
			}
			PrepareHistory(_config, _historyChat, _historyRevision, _historySequence, _historyCache[u"sent_hash"_q].toString(), std::move(exported->pages), [=](PreparedHistory ready) {
				if (!*allowed || !_busy) return;
				resumeHistory([&] {
				if (!ready.success) { finish({u"unavailable"_q}); return; }
				if (ready.manifest.isEmpty()) { saveHistoryCache([=] { rememberHistoryExport(); nextHistoryChat(); }); return; }
				_historyManifest = std::move(ready.manifest); _historyPages = std::move(ready.pages); _historyDigest = std::move(ready.digest);
				request("PUT", historyPath(u"/"_q + _config[u"device_id"_q].toString() + u"/manifest"_q), _historyManifest, {}, [=](Reply reply) {
					if (reply.body[u"operation_id"_q] != _historyManifest[u"operation_id"_q]) Wire::Invalid();
					_historyPartIndex = 0; uploadHistoryPart();
				});
				});
			});
		});
	}
	QString historyExportKey() const {
		return _config[u"profile_id"_q].toString() + u":"_q + _config[u"generation"_q].toString()
			+ u":"_q + _config[u"device_id"_q].toString() + u":"_q + _config[u"key_epoch"_q].toString()
			+ u":"_q + _config[u"mode_epoch"_q].toString() + u":"_q + _historyChat
			+ u":"_q + _historyCache[u"receive_policy"_q].toString() + u":"_q + _historyCache[u"sent_hash"_q].toString();
	}
	void rememberHistoryExport() {
		const auto key = historyExportKey();
		if (!_historyExportRevisions.contains(key) && _historyExportRevisions.size() >= 256) {
			_historyExportRevisions.erase(_historyExportRevisions.begin());
		}
		_historyExportRevisions[key] = _historyExportRevision;
	}
	void uploadHistoryPart() {
		const auto own = u"/"_q + _config[u"device_id"_q].toString();
		if (_historyPartIndex == _historyPages.size()) {
			request("POST", historyPath(own + u"/commit"_q), _historyManifest, {}, [=](Reply reply) {
				if (reply.body[u"operation_id"_q] != _historyManifest[u"operation_id"_q]
					|| Wire::Number(reply.body,"revision") != Wire::Number(_historyManifest,"expected_revision")+1) Wire::Invalid();
				_historyCache[u"sent_hash"_q] = _historyDigest;
				saveHistoryCache([=] {
					rememberHistoryExport();
					_historyPages.clear(); nextHistoryChat();
				});
			}); return;
		}
		const auto index = _historyPartIndex++;
		request("PUT", historyPath(own + u"/"_q + _historyManifest[u"operation_id"_q].toString() + u"/"_q + QString::number(index)),
			Object{ {u"payload"_q,QString::fromLatin1(_historyPages[index].toBase64())} }, {}, [=](Reply reply) {
				if (!reply.body[u"stored"_q].toBool()) Wire::Invalid();
				uploadHistoryPart();
			});
	}
	void tick() {
		const auto session = Core::App().maybePrimarySession();
		if (session && !_cleanupSessions[session->uniqueId()].get()) {
			_cleanupSessions[session->uniqueId()] = base::make_weak(session);
			Pairing::RestoreCleanup(session);
		}
		if (!session || (!Enabled(session) && !HistoryEnabled(session))) {
			stopWatch(); _timer.stop(); _focusLifetime.destroy(); _focusController = nullptr; return;
		}
		const auto window = Core::App().activeWindow();
		const auto controller = window ? window->sessionController() : nullptr;
		if (_focusController.get() != controller) {
			_focusLifetime.destroy(); _focusController = base::make_weak(controller);
			if (controller) controller->activeChatChanges() | rpl::on_next([=] {
				_historyRequested = true; _historyNext = 0; armTimer(0);
			},_focusLifetime);
		}
		const auto focused = FocusedHistory(session);
		if (_historyFocus != focused) { _historyFocus = focused; _historyRequested = true; _historyNext = 0; }
		if (_watchSession.get() != session) stopWatch();
		if (!_watch && Now() >= _streamRetry) {
			try {
				const auto config = Read(session); _watchSession = base::make_weak(session); _watch = std::make_unique<Http>(config,this);
				_watch->watch(Path(config,u"/events"_q),[=] {
					_streamReady = true; _requested = true; _next = 0;
					_historyRequested = true; _historyNext = 0; armTimer(0);
				},[=](int status) {
					if (const auto closing = _watch.release()) {
						closing->deleteLater();
					}
					_streamReady = false;
					_streamRetry = Now()+30000;
					armTimer(30000);
					if ((status == 401 || status == 403 || status == 410) && _watchSession.get()) {
						const auto session = _watchSession.get();
						setEnabled(session,false,{}); setHistoryEnabled(session,false,{});
					}
				});
			} catch (...) { _watch.reset(); _streamRetry = Now()+30000; }
		}
		const auto settings = Enabled(session) && Now() >= _next;
		const auto history = HistoryEnabled(session) && Now() >= _historyNext;
		if (!_busy && settings) {
			synchronize(session,false,false,{},history);
		} else if (!_busy && history) {
			if (begin(session,{},false)) {
				_review = _publish = false;
				if (!_config[u"connected"_q].toBool()) finish({u"not_connected"_q});
				else startHistory({u"up_to_date"_q});
			}
		} else {
			auto due = Now()+30000;
			if (!_busy) {
				if (Enabled(session)) due = std::min(due,_next);
				if (HistoryEnabled(session)) due = std::min(due,_historyNext);
				if (!_watch) due = std::min(due,_streamRetry);
			}
			armTimer(int(std::clamp(due-Now(),qint64(1000),qint64(30000))));
		}
	}
	void armTimer(int delay) {
		if (!_timer.isActive() || _timer.remainingTime() > delay) _timer.start(delay);
	}
private:
	QTimer _timer;
	rpl::lifetime _lifetime;
	rpl::lifetime _focusLifetime;
	base::weak_ptr<Window::SessionController> _focusController;
	base::weak_ptr<Main::Session> _session;
	base::weak_ptr<Main::Session> _watchSession;
	std::map<uint64,base::weak_ptr<Main::Session>> _cleanupSessions;
	Object _config;
	std::unique_ptr<Http> _http;
	std::unique_ptr<Http> _watch;
	std::shared_ptr<Checkpoint> _checkpoint;
	std::vector<Fn<void()>> _afterCheckpoint;
	Callback _done;
	std::map<std::string,QByteArray> _writers;
	std::map<QString,quint64> _historyExportRevisions;
	quint64 _historyExportRevision = 0;
	QJsonArray _heads;
	QJsonArray _historyHeads;
	Object _historyCache, _historyManifest, _historyHead;
	QString _historyChat, _historyDigest;
	PeerId _historyFocus, _historyPeer;
	std::vector<PeerId> _historyPeers;
	std::vector<QByteArray> _historyPages;
	std::shared_ptr<std::atomic_bool> _historyAllowed;
	Result _historyResult;
	qint64 _historyRevision = 0, _historySequence = 0;
	int _historyChatIndex = 0, _historyHeadIndex = 0, _historyPartIndex = 0;
	bool _historyActive = false;
	Reply _stateReply;
	int _headIndex = 0;
	int _failures = 0;
	int _generation = 0;
	qint64 _next = 0;
	qint64 _historyNext = 0;
	qint64 _streamRetry = 0;
	bool _busy = false;
	bool _checkpointWorking = false;
	uint64 _localRevision = 0;
	bool _review = false;
	bool _publish = false;
	bool _restoreCheckpoint = false;
	bool _applying = false;
	bool _requested = true;
	bool _historyRequested = true;
	bool _settingsWork = true;
	bool _includeHistory = true;
	bool _streamReady = false;

};

void Checkpoint::replayLocalEdits(const File::Document &local) {
	const auto lock = std::lock_guard(CheckpointMutex);
	const auto edits = Checkpoint(_config, false, CheckpointKind::LocalEdits);
	if (edits.state.entries.empty()) return;
	if (!state.replayLocalEdits(
			edits.state.entries,
			local,
			_config[u"device_id"_q].toString().toStdString())) Wire::Invalid();
	save();
	Checkpoint(_config, true, CheckpointKind::LocalEdits).save();
}

void Service::recordEdit(not_null<Main::Session*> session, std::string_view id) {
	if (_applying) return;
	const auto lock = std::lock_guard(CheckpointMutex);
	const auto config = Read(session);
	if (!config[u"connected"_q].toBool() || config[u"access_revoked"_q].toBool()) return;
	const auto field = Find(id);
	const auto selected = Selected();
	if (!field || !Client::Allowed(*field, kPlatform, Operation::Send, selected)) return;
	const auto baseline = Checkpoint(config);
	auto edits = Checkpoint(config, false, CheckpointKind::LocalEdits);
	const auto snapshot = Transfer::SyncSnapshot(session);
	if (!snapshot) Wire::Invalid();
	const auto key = std::string(id);
	const auto &section = field->secret ? snapshot->secrets : snapshot->preferences;
	const auto i = section.find(key);
	const auto value = i == section.end() ? Value() : i->second;
	const auto prior = edits.state.entries.find(key);
	const auto observed = baseline.state.observed.find(key);
	if (prior != edits.state.entries.end()
		? File::Details::Same(prior->second.value, value)
		: observed != baseline.state.observed.end() && File::Details::Same(observed->second, value)) return;
	edits.state.counter = std::max(edits.state.counter, baseline.state.counter);
	const auto recorded = edits.state.recordField(
		id,
		*snapshot,
		selected,
		config[u"device_id"_q].toString().toStdString());
	if (!recorded) Wire::Invalid();
	if (*recorded) { edits.save(); ++_localRevision; }
}

void Service::recordChanges(std::string_view source, const QString &key) {
	if (_applying) return;
	const auto field = ResolveBinding(source, key.toStdString());
	if (!field) return;
	for (const auto &entry : Core::App().domain().accounts()) {
		if (const auto session = entry.account->maybeSession()) {
			try { recordEdit(session, field->id); }
			catch (...) { _requested = true; _next = 0; }
		}
	}
}

bool Service::recordAccountField(const File::Account &account, std::string_view id) {
	try {
		for (const auto &entry : Core::App().domain().accounts()) {
			if (const auto session = entry.account->maybeSession()) {
				if (Transfer::Account(session).matches(account)) recordEdit(session, id);
			}
		}
		return true;
	} catch (...) { return false; }
}

void Service::recordImported(
		not_null<Main::Session*> session,
		const File::Preview &preview,
		const std::set<std::string> &approved) {
	if (_applying) return;
	for (const auto &change : preview.changes()) {
		if (approved.contains(change.id)) {
			try { recordEdit(session, change.id); }
			catch (...) { _requested = true; }
		}
	}
	_requested = true; _next = 0;
}

void Service::replayLocalEdits() {
	const auto snapshot = Transfer::SyncSnapshot(_session.get());
	if (!snapshot) Wire::Invalid();
	_checkpoint->replayLocalEdits(*snapshot);
}

Service *Instance() { static auto instance = new Service(); return instance; }

} // namespace

void Start() { Instance(); BotSync::Start(); }
void Cancel() { Instance()->cancel(); }
bool RecordGhost(const Sync::File::Account &account) { return Instance()->recordAccountField(account, "ghost.State"); }
bool RecordAccountField(const Sync::File::Account &account, std::string_view id) { return Instance()->recordAccountField(account, id); }
void RecordImported(
		not_null<Main::Session*> session,
		const Sync::File::Preview &preview,
		const std::set<std::string> &approved) {
	Instance()->recordImported(session, preview, approved);
}
void Forget(not_null<Main::Session*> session,Callback done) { Instance()->forget(session,std::move(done)); }
bool Enabled(not_null<Main::Session*> session) { return Core::App().settings().readPref<bool>(Flag(session).toStdString(),false); }
rpl::producer<> StateChanges() { return StateChanged.events(); }
void SetEnabled(not_null<Main::Session*> session,bool enabled,Callback done) { Instance()->setEnabled(session,enabled,std::move(done)); }
bool HistoryEnabled(not_null<Main::Session*> session) {
	return CloudSync::CurrentBackend(session) == CloudSync::Backend::Server && !BotSync::Enabled(session) && !BotSync::ReceiveEnabled(session) && Chats::Bool(u"EnableSaveDeletedMessages"_q)
		&& Core::App().settings().readPref<bool>(HistoryFlag(session).toStdString(),false);
}
void SetHistoryEnabled(not_null<Main::Session*> session,bool enabled,Callback done) { Instance()->setHistoryEnabled(session,enabled,std::move(done)); }
void ClearData(not_null<Main::Session*> session,Callback done) { Instance()->clearData(session,std::move(done)); }
void PauseForServer(not_null<Main::Session*> session,QString pin,Callback done) {
	try {
		if (pin.isEmpty() || Read(session).value(u"pin"_q).toString() != pin) {
			if (done) done({u"different_server"_q});
			return;
		}
		SetEnabled(session,false,std::move(done));
	} catch (...) { if (done) done({u"unavailable"_q}); }
}
QJsonObject RecoveryRequest(not_null<Main::Session*> session) {
	return {{u"account_scope"_q, Wire::Scope(Transfer::Account(session))}};
}
QJsonObject RecoveryBackup(not_null<Main::Session*> session, const QJsonObject &remote) {
	return Recovery::Backup(Read(session), Transfer::Account(session), remote);
}
void PrepareRecovery(not_null<Main::Session*> session, QJsonObject remote, QString endpoint, Callback done) {
	Instance()->prepareRecovery(session, std::move(remote), std::move(endpoint), std::move(done));
}
void CompleteRecovery(not_null<Main::Session*> session, QJsonObject credential, QString pin, QString endpoint, Callback done) {
	Instance()->completeRecovery(session, std::move(credential), std::move(pin), std::move(endpoint), std::move(done));
}
void Connect(not_null<Main::Session*> session,QString code,Callback done) { Instance()->connect(session,std::move(code),std::move(done)); }
QJsonObject CachedServerInfo(not_null<Main::Session*> session) {
	try {
		const auto config = Read(session);
		auto info = config[u"server_info"_q].toObject();
		info[u"connected"_q] = config[u"connected"_q];
		info[u"endpoint"_q] = config[u"endpoint"_q];
		info[u"access_revoked"_q] = config[u"access_revoked"_q];
		return info;
	} catch (...) { return {}; }
}
QJsonObject Administration(not_null<Main::Session*> session) {
	try { return Read(session)[u"administration"_q].toObject(); }
	catch (...) { return {}; }
}
QJsonObject Credential(not_null<Main::Session*> session) {
	const auto config = Read(session);
	if (!config[u"connected"_q].toBool() || config[u"access_revoked"_q].toBool()) Wire::Invalid();
	return {{u"profile_id"_q,config[u"profile_id"_q]},
		{u"generation"_q,config[u"generation"_q]},{u"token"_q,config[u"token"_q]}};
}
void RememberAdministration(not_null<Main::Session*> session,QJsonObject options,Callback done) { Instance()->rememberAdministration(session,std::move(options),std::move(done)); }
void ForgetAdministration(not_null<Main::Session*> session,Callback done) { Instance()->rememberAdministration(session,{},std::move(done),true); }
void ServerInfo(not_null<Main::Session*> session,Callback done) { Instance()->serverInfo(session,std::move(done)); }
void ServerAccounts(not_null<Main::Session*> session,QString after,Callback done) { Instance()->serverAccounts(session,std::move(after),std::move(done)); }
void InviteAccount(not_null<Main::Session*> session,Callback done) { Instance()->inviteAccount(session,std::move(done)); }
void RevokeAccount(not_null<Main::Session*> session,QString target,Callback done) { Instance()->revokeAccount(session,std::move(target),std::move(done)); }
void DeviceOffer(not_null<Main::Session*> session,Callback done) { Instance()->deviceOffer(session,std::move(done)); }
void DeviceRequest(not_null<Main::Session*> session,Callback done) { Instance()->deviceRequest(session,std::move(done)); }
void AddDevice(not_null<Main::Session*> session,QString request,Callback done) { Instance()->addDevice(session,std::move(request),std::move(done)); }
void Ping(not_null<Main::Session*> session,Callback done) { Instance()->ping(session,std::move(done)); }
void Synchronize(not_null<Main::Session*> session,bool review,bool publishLocal,Callback done) { Instance()->synchronize(session,review,publishLocal,std::move(done)); }
void Apply(not_null<Main::Session*> session,File::Preview preview,std::set<std::string> approved,Callback done) { Instance()->apply(session,std::move(preview),std::move(approved),std::move(done)); }

} // namespace Unigram::ServerSync
