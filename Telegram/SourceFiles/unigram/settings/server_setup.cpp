#include "unigram/settings/server_setup.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "main/main_session.h"
#include "base/weak_ptr.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_http.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/server_sync_section.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/settings_transfer.h"
#include "unigram/network_gateway.h"
#include "unigram/secrets/secret_store.h"
#include "storage/localstorage.h"
#include "ui/layers/generic_box.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/slide_wrap.h"
#include "window/window_session_controller.h"
#include "crl/crl_on_main.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QProcess>
#include <QtCore/QPointer>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimer>
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtGui/QPainter>
#include <array>
#include <cstdio>
#include <vector>
#include "styles/style_layers.h"
#include "styles/style_widgets.h"

namespace Unigram::ServerSync {

std::optional<int> RunSetupHelper(int argc,char *argv[]) {
	if (qEnvironmentVariable("UNIGRAM_SYNC_ASKPASS_MODE") != u"1"_q) return std::nullopt;
	QCoreApplication application(argc,argv);
	const auto server = qEnvironmentVariable("UNIGRAM_SYNC_ASKPASS_SOCKET");
	if (!QRegularExpression(u"^unigram-sync-askpass-[0-9a-f]{32}$"_q).match(server).hasMatch()) return 1;
	auto socket = QLocalSocket(); socket.connectToServer(server);
	const auto keyPrompt = argc > 1 && QString::fromLocal8Bit(argv[1]).contains(u"passphrase"_q,Qt::CaseInsensitive);
	const auto request = keyPrompt ? QByteArray("key\n") : QByteArray("password\n");
	if (!socket.waitForConnected(4000) || socket.write(request) != request.size() || !socket.waitForBytesWritten(4000)) return 1;
	auto password = QByteArray();
	while (!password.endsWith('\n')) {
		if (!socket.bytesAvailable() && !socket.waitForReadyRead(4000)) { Wire::Wipe(password); return 1; }
		password.append(socket.readAll());
		if (password.size() > 1025) { Wire::Wipe(password); return 1; }
	}
	const auto written = std::fwrite(password.constData(),1,password.size(),stdout);
	const auto flushed = std::fflush(stdout); const auto size = password.size(); Wire::Wipe(password);
	return written == size && flushed == 0 ? 0 : 1;
}

namespace {

using Object = QJsonObject;
QString Quote(const QString &value) {
	if (value.contains(u'\0') || value.contains(u'\n') || value.contains(u'\r')) Wire::Invalid();
	auto escaped = value; escaped.replace(u"'"_q,u"'\\''"_q); return u"'"_q+escaped+u"'"_q;
}

enum class SetupAction { Install, Connect, Update, Configure, Uninstall };

struct SetupOptions {
	base::weak_ptr<Main::Session> session;
	QString host;
	QString user;
	QString tlsHost;
	QString identity;
	Secrets::Value password;
	Secrets::Value sudoPassword;
	Secrets::Value keyPassword;
	Secrets::Value identityData;
	QString sshFingerprint;
	QString sshHostKey;
	QString sshAlgorithm;
	int sshPort = 22;
	int syncPort = 18443;
	bool blockWebPorts = true;
	bool useDev = false;
	bool autoUpdate = false;
	bool purgeData = false;
	int updateHours = 24;
	SetupAction action = SetupAction::Install;
};

void RestoreOptions(SetupOptions &options,const Object &saved) {
	if (saved.isEmpty()) return;
	options.host = saved[u"host"_q].toString(); options.user = saved[u"user"_q].toString(u"root"_q);
	options.tlsHost = saved[u"tls_host"_q].toString();
	options.sshPort = saved[u"ssh_port"_q].toInt(22); options.syncPort = saved[u"sync_port"_q].toInt(18443);
	options.blockWebPorts = saved[u"block_web_ports"_q].toBool(true);
	options.useDev = saved[u"channel"_q].toString() == u"dev"_q;
	options.autoUpdate = saved[u"auto_update"_q].toBool(); options.updateHours = saved[u"interval_hours"_q].toInt(24);
	options.sshFingerprint = saved[u"ssh_fingerprint"_q].toString();
	options.sshHostKey = saved[u"ssh_host_key"_q].toString(); options.sshAlgorithm = saved[u"ssh_algorithm"_q].toString();
	for (const auto key : {"password","sudo_password","key_password","identity_data"}) {
		if (!saved.contains(QLatin1String(key))) continue;
		auto value = QByteArray::fromBase64(saved[QLatin1String(key)].toString().toLatin1(),QByteArray::AbortOnBase64DecodingErrors);
		if (value.size() > (QByteArray(key) == "identity_data" ? 8192 : 1024)) { Wire::Wipe(value); Wire::Invalid(); }
		const auto target = QByteArray(key) == "password" ? &options.password
			: QByteArray(key) == "sudo_password" ? &options.sudoPassword
			: QByteArray(key) == "key_password" ? &options.keyPassword : &options.identityData;
		*target = Secrets::Value(std::move(value));
	}
}

class Setup final : public QObject {
public:
	using Done = Fn<void(Object,QString)>;
	using Confirm = Fn<void(QString,Fn<void(bool)>)>;
	using UnsignedConfirm = Fn<void(Fn<void(bool)>)>;
	using Progress = Fn<void(QString)>;
	void onProgress(Progress progress) { _progress = std::move(progress); }
	explicit Setup(std::shared_ptr<SetupOptions> options,QObject *parent)
	: QObject(parent), _options(std::make_shared<SetupOptions>()) {
		_options->session = options->session;
		_options->host = options->host; _options->user = options->user; _options->tlsHost = options->tlsHost;
		_options->identity = options->identity;
		_options->password = Secrets::Value(options->password.bytes()); _options->sudoPassword = Secrets::Value(options->sudoPassword.bytes());
		_options->keyPassword = Secrets::Value(options->keyPassword.bytes()); _options->identityData = Secrets::Value(options->identityData.bytes());
		_options->sshFingerprint = options->sshFingerprint; _options->sshHostKey = options->sshHostKey; _options->sshAlgorithm = options->sshAlgorithm;
		_options->sshPort = options->sshPort; _options->syncPort = options->syncPort; _options->blockWebPorts = options->blockWebPorts;
		_options->useDev = options->useDev; _options->autoUpdate = options->autoUpdate;
		_options->purgeData = options->purgeData;
		_options->updateHours = options->updateHours; _options->action = options->action;
		_server.setSocketOptions(QLocalServer::UserAccessOption);
		_name = u"unigram-sync-askpass-"_q+Wire::RandomId();
		if (!_server.listen(_name)) Wire::Invalid();
		QObject::connect(&_server,&QLocalServer::newConnection,this,[=] {
			while (_server.hasPendingConnections()) {
				const auto socket = _server.nextPendingConnection(); socket->setParent(this);
				const auto timeout = new QTimer(socket); timeout->setSingleShot(true); timeout->start(4000);
				QObject::connect(timeout,&QTimer::timeout,socket,&QLocalSocket::abort);
				const auto input = std::make_shared<QByteArray>();
				QObject::connect(socket,&QIODevice::readyRead,this,[=] {
					input->append(socket->readAll());
					if (input->size() > 9 || (!QByteArray("password\n").startsWith(*input) && !QByteArray("key\n").startsWith(*input))) { socket->abort(); return; }
					if (*input != "password\n" && *input != "key\n") return;
					const auto &secret = *input == "key\n" && !_options->keyPassword.empty() ? _options->keyPassword : _options->password;
					if (secret.empty()) { socket->abort(); return; }
					auto password = secret.bytes(); password.append('\n');
					const auto accepted = socket->write(password) == password.size(); Wire::Wipe(password);
					if (accepted) socket->disconnectFromServer(); else socket->abort();
				});
				QObject::connect(socket,&QLocalSocket::disconnected,socket,&QObject::deleteLater);
			}
		});
		_timer.setSingleShot(true); QObject::connect(&_timer,&QTimer::timeout,this,[=] { fail(); });
	}
	~Setup() override { cancel(); }
	void cancel() {
		_cancelled = true;
		if (_clientOperation) { _clientOperation = false; Cancel(); }
		if (_removalIssued && !_pauseRequested) pauseAfterRemoval({});
		_timer.stop();
		if (const auto process = _process.release()) { QObject::disconnect(process,nullptr,this,nullptr); process->kill(); process->deleteLater(); }
		_options->password = Secrets::Value(); _options->sudoPassword = Secrets::Value();
		_options->keyPassword = Secrets::Value(); _options->identityData = Secrets::Value();
	}
	void prepare(Confirm confirm,UnsignedConfirm unsignedWarning,Done done) {
		_done = std::move(done); _confirm = std::move(confirm);
		try {
			const auto validHost = QRegularExpression(u"^[A-Za-z0-9][A-Za-z0-9.:-]{0,252}$"_q);
			const auto usesSyncPort = _options->action == SetupAction::Install || _options->action == SetupAction::Connect;
			if (!validHost.match(_options->host).hasMatch() || !validHost.match(_options->tlsHost).hasMatch()
				|| !QRegularExpression(u"^[A-Za-z0-9_-]{1,64}$"_q).match(_options->user).hasMatch()
				|| _options->sshPort < 1 || _options->sshPort > 65535
				|| (usesSyncPort && (_options->syncPort < 0 || _options->syncPort > 65535 || _options->syncPort == _options->sshPort
					|| (_options->blockWebPorts && (_options->syncPort == 80 || _options->syncPort == 443))))
				|| _options->password.bytes().size() > 1024 || _options->password.bytes().contains('\n') || _options->password.bytes().contains('\r')
				|| _options->sudoPassword.bytes().size() > 1024 || _options->sudoPassword.bytes().contains('\n') || _options->sudoPassword.bytes().contains('\r')
				|| _options->updateHours < 1 || _options->updateHours > 720) Wire::Invalid();
			if (!directRoute()) { fail(u"proxy_route"_q); return; }
			stage(u"network_policy"_q);
			auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kSyncSetupSsh);
			policy.enabled = policy.userAction = policy.consent = policy.previewShown = policy.integrityVerified = true;
			policy.endpointClass = "configured_sync_ssh"; policy.route = "direct";
			if (NetworkGateway::EvaluateAttempt(policy).decision != Contracts::NetworkDecision::kAllow) Wire::Invalid();
			stage(u"local_ssh"_q);
			_ssh = QStandardPaths::findExecutable(u"ssh"_q);
			if (_ssh.isEmpty() || !_directory.isValid()) Wire::Invalid();
			if (!_options->identity.isEmpty()) {
				auto file = QFile(_options->identity);
				if (!file.open(QIODevice::ReadOnly) || file.size() < 1 || file.size() > 8192) Wire::Invalid();
				_options->identityData = Secrets::Value(file.read(8193));
			}
			if (!_options->identityData.empty()) {
				_identityPath = _directory.path()+u"/identity"_q;
				auto file = QFile(_identityPath);
				auto key = _options->identityData.bytes();
				const auto written = file.open(QIODevice::WriteOnly)
					&& file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
					&& file.write(key) == key.size();
				Wire::Wipe(key); if (!written) Wire::Invalid();
			}
#ifndef Q_OS_WIN
			const auto scan = QStandardPaths::findExecutable(u"ssh-keyscan"_q);
			if (scan.isEmpty()) Wire::Invalid();
#endif
			const auto start = [=] {
				try {
					stage(u"host_key"_q);
#ifdef Q_OS_WIN
					probeHost(0, std::make_shared<QByteArray>());
#else
					run(scan,{u"-T"_q,u"5"_q,u"-p"_q,QString::number(_options->sshPort),u"-t"_q,u"ed25519,ecdsa,rsa"_q,u"--"_q,_options->host},{},[=](QByteArray bytes) {
						scannedHost(bytes);
					});
#endif
				} catch (...) { fail(); }
			};
			if (_options->action == SetupAction::Install || _options->action == SetupAction::Update
				|| (_options->action == SetupAction::Configure && _options->autoUpdate)) {
				unsignedWarning(crl::guard(this,[=](bool accepted) {
					if (!accepted || _cancelled) { fail(u"cancelled"_q); return; }
					_unsignedAccepted = true; start();
				}));
			} else {
				start();
			}
		} catch (...) { fail(); }
	}
	void install(Done done) {
		_done = std::move(done);
		try {
			if (_options->action == SetupAction::Uninstall) {
				if (_uninstallId.isEmpty() || _uninstallPin.isEmpty()) Wire::Invalid();
				stage(u"uninstall"_q);
				ssh(u"/opt/nx-syncd/current/nx-syncctl status"_q, true, [=](QByteArray bytes) {
					const auto current = object(bytes);
					const auto installation = current.value(u"installation"_q).toObject();
					if (installation.value(u"installation_id"_q).toString() != _uninstallId
						|| installation.value(u"pin"_q).toString() != _uninstallPin
						|| installation.value(u"state"_q).toString() != u"installed"_q
						|| current.value(u"operation"_q).toObject().value(u"stage"_q).toString() != u"complete"_q) Wire::Invalid();
					_removalIssued = true;
					ssh(u"/opt/nx-syncd/current/nx-syncctl uninstall"_q
						+ (_options->purgeData ? u" --purge-data"_q : QString()), true, [=](QByteArray removed) {
						const auto result = object(removed);
						const auto expected = _options->purgeData ? u"purged"_q : u"removed_data_retained"_q;
						if (result.value(u"state"_q).toString() != expected
							|| result.value(u"installation_id"_q).toString() != _uninstallId
							|| result.value(u"pin"_q).toString() != (_options->purgeData ? QString() : _uninstallPin)) Wire::Invalid();
						pauseAfterRemoval([=](Result paused) {
							complete(Object{{u"maintenance_complete"_q, true}, {u"uninstalled"_q, true},
								{u"purged"_q, _options->purgeData}, {u"paused"_q, paused.message == u"paused"_q},
								{u"pause_failed"_q, paused.message == u"unavailable"_q}}, {});
						});
					});
				});
				return;
			}
			if (_remote.isEmpty()) Wire::Invalid();
			if (_options->action == SetupAction::Update) {
				stage(u"update"_q);
				ssh(command(u"update"_q, 0), true, [=](QByteArray bytes) {
					const auto response = object(bytes);
					const auto updated = !response.contains(u"updated"_q) || response[u"updated"_q].toBool();
					stage(u"update_settings"_q);
					ssh(settingsCommand(Quote(_remote+u"/nx-syncctl"_q)), true, [=](QByteArray policy) {
						object(policy);
						cleanup([=] { complete(Object{{u"maintenance_complete"_q, true}, {u"updated"_q, updated}}, {}); });
					});
				});
				return;
			}
			if (!_selectedPort) Wire::Invalid();
			stage(u"install"_q);
			ssh(command(u"setup"_q, _selectedPort), true, [=](QByteArray bytes) {
				const auto code = object(bytes)[u"connection_code"_q].toString();
				if (code.isEmpty()) Wire::Invalid();
				cleanup([=] { complete({}, code); });
			});
		} catch (...) { fail(); }
	}
private:
	void pauseAfterRemoval(Callback done) {
		_pauseRequested = true;
		// Operation cleanup also runs when the owning box is closed or SSH
		// loses the acknowledgement after the removal command was issued.
		if (const auto session = _options->session.get()) PauseForServer(session,_uninstallPin,std::move(done));
		else if (done) done({u"unavailable"_q});
	}
	void probeHost(int index, std::shared_ptr<QByteArray> keys) {
		// Windows ssh-keyscan 9.5 advertises a KEX it cannot implement. Use
		// ssh's supported negotiation to collect keys without authenticating.
		// Only this private file accepts an untrusted key; actual authentication
		// still waits for fingerprint approval and uses StrictHostKeyChecking=yes.
		static const auto algorithms = std::array{
			u"ssh-ed25519"_q,
			u"ecdsa-sha2-nistp256"_q,
			u"rsa-sha2-512,rsa-sha2-256"_q,
		};
		if (index == int(algorithms.size())) { scannedHost(*keys); return; }
		const auto path = _directory.path() + u"/probe_hosts"_q;
		auto file = QFile(path);
		if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)
			|| !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)) Wire::Invalid();
		file.close();
		auto args = QStringList{u"-F"_q, u"none"_q, u"-T"_q,
			u"-p"_q, QString::number(_options->sshPort), u"-l"_q, _options->user,
			u"-o"_q, u"BatchMode=yes"_q,
			u"-o"_q, u"PreferredAuthentications=none"_q,
			u"-o"_q, u"PubkeyAuthentication=no"_q,
			u"-o"_q, u"PasswordAuthentication=no"_q,
			u"-o"_q, u"KbdInteractiveAuthentication=no"_q,
			u"-o"_q, u"StrictHostKeyChecking=accept-new"_q,
			u"-o"_q, u"UserKnownHostsFile="_q + path,
			u"-o"_q, u"GlobalKnownHostsFile=none"_q,
			u"-o"_q, u"UpdateHostKeys=no"_q,
			u"-o"_q, u"HashKnownHosts=no"_q,
			u"-o"_q, u"HostKeyAlgorithms="_q + algorithms[index],
			u"-o"_q, u"ConnectTimeout=10"_q,
			u"--"_q, _options->host, u"exit"_q};
		run(_ssh, std::move(args), {}, [=](QByteArray) {
			auto file = QFile(path);
			if (!file.open(QIODevice::ReadOnly) || file.size() > 8192) Wire::Invalid();
			keys->append(file.read(8193));
			probeHost(index + 1, keys);
		}, true);
	}
	void stage(QString value) {
		_stage = std::move(value);
		if (_progress) _progress(_stage);
	}
	bool directRoute() const {
		const auto &settings = Core::App().settings().proxy();
		if (settings.isDisabled()) return true;
		if (!settings.isSystem()) return false;
		const auto proxies = QNetworkProxyFactory::systemProxyForQuery(
			QNetworkProxyQuery(_options->host, _options->sshPort, u"ssh"_q));
		// Resolve System just like the HTTPS transport. OpenSSH may only use
		// the direct route when it is the system's first choice for this VPS.
		return !proxies.empty() && proxies.front().type() == QNetworkProxy::NoProxy;
	}
	void scannedHost(const QByteArray &bytes) {
		struct Key {
			QByteArray type;
			QByteArray encoded;
			QByteArray fingerprint;
		};
		auto keys = std::vector<Key>();
		for (const auto &line : bytes.split('\n')) {
			const auto parts = line.simplified().split(' ');
			if (parts.size() != 3 || parts[0].startsWith('#')
				|| (parts[1] != "ssh-ed25519" && parts[1] != "ecdsa-sha2-nistp256" && parts[1] != "ssh-rsa")) continue;
			const auto blob = QByteArray::fromBase64(parts[2], QByteArray::AbortOnBase64DecodingErrors);
			if (blob.isEmpty() || blob.size() > 8192 || blob.toBase64() != parts[2]) Wire::Invalid();
			keys.push_back({parts[1], parts[2], "SHA256:" + Wire::Hash(blob).toBase64(QByteArray::OmitTrailingEquals)});
		}
		if (keys.empty()) Wire::Invalid();
		_pinKey = "nx-sync-ssh-host-" + Wire::Hash(_options->host.toUtf8() + ':' + QByteArray::number(_options->sshPort)).toHex();
		auto prior = Core::App().settings().readPref<QByteArray>(_pinKey.toStdString());
		if (prior.isEmpty()) prior = _options->sshFingerprint.toLatin1();
		const Key *selected = nullptr;
		if (!prior.isEmpty()) {
			for (const auto &key : keys) {
				if (key.fingerprint == prior) { selected = &key; break; }
			}
			if (!selected) { fail(u"host_key_changed"_q); return; }
		} else {
			for (const auto &type : {QByteArray("ssh-ed25519"), QByteArray("ecdsa-sha2-nistp256"), QByteArray("ssh-rsa")}) {
				for (const auto &key : keys) {
					if (key.type == type) { selected = &key; break; }
				}
				if (selected) break;
			}
		}
		if (!selected) Wire::Invalid();
		_options->sshFingerprint = QString::fromLatin1(selected->fingerprint);
		_options->sshHostKey = QString::fromLatin1(selected->encoded);
		_options->sshAlgorithm = QString::fromLatin1(selected->type);
		_type = selected->type == "ssh-rsa" ? u"rsa-sha2-512,rsa-sha2-256"_q : QString::fromLatin1(selected->type);
		const auto host = _options->sshPort == 22 ? _options->host : u"["_q + _options->host + u"]:"_q + QString::number(_options->sshPort);
		const auto record = host.toUtf8() + ' ' + selected->type + ' ' + selected->encoded + '\n';
		auto known = QFile(_directory.path() + u"/known_hosts"_q);
		if (!known.open(QIODevice::WriteOnly)
			|| !known.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
			|| known.write(record) != record.size()) Wire::Invalid();
		known.close();
		if (!prior.isEmpty()) { checkedHost(); return; }
		const auto fingerprint = selected->fingerprint;
		_confirm(QString::fromLatin1(fingerprint), crl::guard(this, [=](bool accepted) {
			if (!accepted || _cancelled) { fail(u"cancelled"_q); return; }
			stage(u"save_host_key"_q);
			Core::App().settings().writePref<QByteArray>(_pinKey.toStdString(), fingerprint);
			if (!Local::writeSettingsForImport()) { fail(); return; }
			checkedHost();
		}));
	}
	Object object(const QByteArray &bytes) { const auto parsed = QJsonDocument::fromJson(bytes); if (!parsed.isObject()) Wire::Invalid(); return parsed.object(); }
	QString channel() const { return _options->useDev ? u"dev"_q : u"stable"_q; }
	QString settingsCommand(const QString &helper) {
		if (_options->autoUpdate && !_unsignedAccepted) Wire::Invalid();
		return helper+u" update-settings --channel "_q+channel()
			+u" --enabled="_q+(_options->autoUpdate ? u"true"_q : u"false"_q)
			+u" --interval "_q+QString::number(_options->updateHours)+u"h"_q
			+(_unsignedAccepted ? u" --allow-unsigned"_q : QString());
	}
	void checkedHost() {
		if (_options->action == SetupAction::Configure || _options->action == SetupAction::Uninstall) {
			authorizeOwner(u"/opt/nx-syncd/current/nx-syncctl"_q,[=] { rememberOptions([=] { proceedCheckedHost(); }); });
		} else proceedCheckedHost();
	}
	void authorizeOwner(const QString &helper, Fn<void()> next) {
		stage(u"owner_authorization"_q);
		const auto session = _options->session.get();
		if (!session) { fail(u"owner_required"_q); return; }
		auto proof = Object();
		try {
			proof = Credential(session);
		} catch (...) {
			fail(u"owner_required"_q);
			return;
		}
		ssh(Quote(helper)+u" authorize-owner"_q,true,[=](QByteArray bytes) {
			const auto response = object(bytes);
			if (response[u"authorized"_q].toBool()) { next(); return; }
			if (!response[u"migration_required"_q].toBool()) { fail(u"owner_required"_q); return; }
			stage(u"owner_assignment"_q);
			_confirm(u"owner_assignment"_q,crl::guard(this,[=](bool accepted) {
				if (!accepted || _cancelled) { fail(u"cancelled"_q); return; }
				ssh(Quote(helper)+u" assign-owner --profile "_q+Quote(proof[u"profile_id"_q].toString()),true,[=](QByteArray assigned) {
					object(assigned); authorizeOwner(helper,next);
				});
			}));
		},QJsonDocument(proof).toJson(QJsonDocument::Compact));
	}
	void rememberOptions(Fn<void()> next) {
		stage(u"save_access"_q);
		const auto session = _options->session.get(); if (!session) Wire::Invalid();
		auto saved = Object{{u"host"_q,_options->host},{u"user"_q,_options->user},{u"tls_host"_q,_options->tlsHost},
			{u"ssh_port"_q,_options->sshPort},{u"sync_port"_q,_selectedPort ? _selectedPort : _options->syncPort},
			{u"block_web_ports"_q,_options->blockWebPorts},{u"channel"_q,channel()},
			{u"auto_update"_q,_options->autoUpdate},{u"interval_hours"_q,_options->updateHours},
			{u"ssh_fingerprint"_q,_options->sshFingerprint},{u"ssh_host_key"_q,_options->sshHostKey},
			{u"ssh_algorithm"_q,_options->sshAlgorithm}};
		const auto add = [&](const QString &key,const Secrets::Value &secret) {
			if (secret.empty()) return;
			auto bytes = secret.bytes(); saved[key] = QString::fromLatin1(bytes.toBase64()); Wire::Wipe(bytes);
		};
		add(u"password"_q,_options->password); add(u"sudo_password"_q,_options->sudoPassword);
		add(u"key_password"_q,_options->keyPassword); add(u"identity_data"_q,_options->identityData);
		RememberAdministration(session,std::move(saved),crl::guard(this,[=](Result result) {
			if (_cancelled) return;
			if (result.message != u"access_saved"_q) { fail(u"secure_store_failed"_q); return; }
			next();
		}));
	}
	void proceedCheckedHost() {
		try {
			if (_options->action == SetupAction::Uninstall) {
				stage(u"uninstall_preflight"_q);
				ssh(u"/opt/nx-syncd/current/nx-syncctl status"_q, true, [=](QByteArray bytes) {
					const auto status = object(bytes);
					const auto installation = status.value(u"installation"_q).toObject();
					_uninstallId = installation.value(u"installation_id"_q).toString();
					_uninstallPin = installation.value(u"pin"_q).toString();
					if (_uninstallId.isEmpty() || _uninstallPin.isEmpty()
						|| installation.value(u"state"_q).toString() != u"installed"_q
						|| status.value(u"operation"_q).toObject().value(u"stage"_q).toString() != u"complete"_q) {
						fail(u"operation_pending"_q); return;
					}
					complete(Object{{u"uninstall_operation"_q, true}, {u"purge_data"_q, _options->purgeData},
						{u"version"_q, installation.value(u"version"_q)},
						{u"listen"_q, installation.value(u"config"_q).toObject().value(u"listen"_q)}}, {});
				});
				return;
			}
			if (_options->action == SetupAction::Configure) {
				stage(u"update_settings"_q);
				ssh(settingsCommand(u"/opt/nx-syncd/current/nx-syncctl"_q), true, [=](QByteArray bytes) {
					object(bytes);
					complete(Object{{u"maintenance_complete"_q, true}, {u"settings_only"_q, true}}, {});
				});
				return;
			}
			if (_options->action == SetupAction::Connect) {
				rememberOptions([=] { recoverAccount(); });
				return;
			}
			_remote = u"/tmp/unigram-sync-setup-"_q+Wire::RandomId();
			stage(u"bootstrap_resource"_q);
			auto resource = QFile(u":/gui/unigram/sync-bootstrap"_q);
			if (!resource.open(QIODevice::ReadOnly)) Wire::Invalid();
			const auto script = resource.read(65537);
			if (script.isEmpty() || script.size() > 65536) Wire::Invalid();
			const auto upload = u"umask 077; mkdir -- "_q+Quote(_remote)+u" && cat > "_q+Quote(_remote+u"/bootstrap-online"_q);
			stage(u"bootstrap_upload"_q);
			run(_ssh, arguments(upload), script, [=](QByteArray bytes) {
				if (!bytes.trimmed().isEmpty()) Wire::Invalid();
				stage(u"download"_q);
				ssh(u"sh "_q+Quote(_remote+u"/bootstrap-online"_q)+u" "_q+channel()+u" "_q+Quote(_remote), false, [=](QByteArray downloaded) {
					object(downloaded);
					const auto update = _options->action == SetupAction::Update;
					const auto preflight = [=] {
					stage(u"preflight"_q);
					ssh(command(update ? u"update-preflight"_q : u"preflight"_q, _options->syncPort), true, [=](QByteArray result) {
						auto preview = object(result);
						preview[u"channel"_q] = channel();
						preview[u"update_operation"_q] = update;
						if (!update) {
							const auto proposed = preview[u"proposed_listen"_q].toString();
							_selectedPort = proposed.mid(proposed.lastIndexOf(u':')+1).toInt();
							if (_selectedPort <= 0 || _selectedPort == _options->sshPort) Wire::Invalid();
							preview[u"sync_port"_q] = _selectedPort;
						}
						rememberOptions([=] { complete(preview,{}); });
					});
					};
					if (update) authorizeOwner(_remote+u"/nx-syncctl"_q,preflight);
					else preflight();
				});
			});
		} catch (...) { fail(); }
	}
	void recoveryConnected(const Object &credential, const Object &remote, const QString &endpoint) {
		const auto session = _options->session.get();
		if (!session) { fail(); return; }
		stage(u"recovery_connect"_q);
		_clientOperation = true;
		CompleteRecovery(session, credential, remote[u"pin"_q].toString(), endpoint,
			crl::guard(this, [=](Result result) {
				_clientOperation = false;
				if (_cancelled) return;
				if (result.message != u"connected"_q) { fail(result.message); return; }
				const auto current = _options->session.get();
				if (!current) { fail(); return; }
				_clientOperation = true;
				ServerInfo(current, crl::guard(this, [=](Result info) {
					_clientOperation = false;
					if (!_cancelled) complete(Object{{u"root_connected"_q, true}}, {});
				}));
			}));
	}
	void recoverAccount() {
		stage(u"account_recovery"_q);
		const auto session = _options->session.get();
		if (!session) { fail(); return; }
		const auto payload = QJsonDocument(RecoveryRequest(session)).toJson(QJsonDocument::Compact);
		ssh(u"/opt/nx-syncd/current/nx-syncctl account-recovery"_q, true, [=](QByteArray bytes) {
			const auto session = _options->session.get();
			if (!session) { fail(); return; }
			const auto remote = object(bytes);
			Wire::Wipe(bytes);
			const auto listen = remote[u"listen"_q].toString();
			auto port = _selectedPort ? _selectedPort : _options->syncPort;
			if (!port) port = listen.mid(listen.lastIndexOf(u':') + 1).toInt();
			if (port < 1 || port > 65535 || port == _options->sshPort) Wire::Invalid();
			auto url = QUrl();
			url.setScheme(u"https"_q); url.setHost(_options->tlsHost); url.setPort(port);
			const auto endpoint = url.toString();
			const auto backup = RecoveryBackup(session, remote);
			if (!backup.isEmpty()) {
				stage(u"save_recovery"_q);
				ssh(u"/opt/nx-syncd/current/nx-syncctl save-account-recovery"_q, true,
					[=](QByteArray saved) {
						if (!object(saved)[u"saved"_q].toBool()) Wire::Invalid();
						recoveryConnected(backup[u"proof"_q].toObject(), remote, endpoint);
					}, QJsonDocument(backup).toJson(QJsonDocument::Compact));
				return;
			}
			if (!remote[u"backup"_q].isObject()) { fail(u"recovery_not_configured"_q); return; }
			_clientOperation = true;
			PrepareRecovery(session, remote, endpoint, crl::guard(this, [=](Result result) {
				_clientOperation = false;
				if (_cancelled) return;
				if (result.message != u"recovery_prepared"_q) { fail(result.message); return; }
				stage(u"recover_device"_q);
				ssh(u"/opt/nx-syncd/current/nx-syncctl recover-device"_q, true,
					[=](QByteArray enrolled) {
						const auto credential = object(enrolled);
						Wire::Wipe(enrolled);
						recoveryConnected(credential, remote, endpoint);
					}, result.code.toUtf8());
			}));
		}, payload);
	}
	void cleanup(Fn<void()> next) {
		stage(u"cleanup"_q);
		const auto names = QStringList{u"nx-syncd"_q, u"nx-syncctl"_q, u"release.json"_q, u"bootstrap-online"_q};
		auto command = u"rm -f --"_q;
		for (const auto &name : names) command += u" "_q+Quote(_remote+u"/"_q+name);
		command += u" && rmdir -- "_q+Quote(_remote);
		ssh(command, false, [=](QByteArray bytes) {
			if (!bytes.trimmed().isEmpty()) Wire::Invalid();
			next();
		});
	}
	QString command(const QString &operation, int port) {
		if (!_unsignedAccepted) Wire::Invalid();
		auto result = Quote(_remote+u"/nx-syncctl"_q)+u" "_q+operation
			+u" --bundle "_q+Quote(_remote)+u" --channel "_q+channel()+u" --allow-unsigned"_q;
		if (operation == u"update"_q) return result+u" --if-newer"_q;
		if (operation == u"update-preflight"_q) return result;
		result += u" --tls-host "_q+Quote(_options->tlsHost)+u" --port "_q+QString::number(port)
			+u" --block-web-ports="_q+(_options->blockWebPorts ? u"true"_q : u"false"_q);
		if (operation == u"setup"_q) {
			result += u" --auto-update="_q+(_options->autoUpdate ? u"true"_q : u"false"_q)
				+u" --update-interval "_q+QString::number(_options->updateHours)+u"h"_q;
		}
		return result;
	}
	QStringList arguments(const QString &command) {
		auto args = QStringList{u"-F"_q,u"none"_q,u"-T"_q,u"-p"_q,QString::number(_options->sshPort),u"-l"_q,_options->user,
			u"-o"_q,u"StrictHostKeyChecking=yes"_q,u"-o"_q,u"UserKnownHostsFile="_q+_directory.path()+u"/known_hosts"_q,
			u"-o"_q,u"GlobalKnownHostsFile=none"_q,u"-o"_q,u"UpdateHostKeys=no"_q,u"-o"_q,u"HostKeyAlgorithms="_q+_type,
			u"-o"_q,u"PreferredAuthentications=publickey,password"_q,u"-o"_q,u"NumberOfPasswordPrompts=1"_q,
			u"-o"_q,u"ConnectTimeout=10"_q,u"-o"_q,u"ServerAliveInterval=30"_q,u"-o"_q,u"ServerAliveCountMax=2"_q};
		if (!_identityPath.isEmpty()) args << u"-i"_q << _identityPath << u"-o"_q << u"IdentitiesOnly=yes"_q;
		args << u"--"_q << _options->host << command; return args;
	}
	void ssh(QString command,bool administrative,Fn<void(QByteArray)> next,QByteArray payload = {}) {
		auto input = QByteArray();
		if (administrative && _options->user != u"root"_q) {
			if (!_options->sudoPassword.empty()) { command = u"sudo -S -p '' -- "_q+command; input = _options->sudoPassword.bytes(); input.append('\n'); }
			else command = u"sudo -n -- "_q+command;
		}
		input.append(payload); Wire::Wipe(payload);
		run(_ssh,arguments(command),std::move(input),std::move(next));
	}
	void run(QString program,QStringList args,QByteArray input,Fn<void(QByteArray)> next,bool hostKeyProbe = false) {
		if (_cancelled || _process || !_options->session.get()) Wire::Invalid();
		if (!directRoute()) { fail(u"proxy_route"_q); return; }
		_process = std::make_unique<QProcess>(this); const auto process = _process.get();
		auto environment = QProcessEnvironment::systemEnvironment();
		environment.insert(u"SSH_ASKPASS"_q,QCoreApplication::applicationFilePath()); environment.insert(u"SSH_ASKPASS_REQUIRE"_q,u"force"_q);
		environment.insert(u"UNIGRAM_SYNC_ASKPASS_MODE"_q,u"1"_q); environment.insert(u"UNIGRAM_SYNC_ASKPASS_SOCKET"_q,_name);
		if (!environment.contains(u"DISPLAY"_q)) environment.insert(u"DISPLAY"_q,u":0"_q);
		environment.insert(u"LC_ALL"_q,u"C.UTF-8"_q); process->setProcessEnvironment(environment);
		const auto output = std::make_shared<QByteArray>();
		const auto errors = std::shared_ptr<QByteArray>(new QByteArray(), [](QByteArray *value) {
			Wire::Wipe(*value);
			delete value;
		});
		QObject::connect(process,&QProcess::readyReadStandardOutput,this,[=] { output->append(process->readAllStandardOutput()); if (output->size() > 65536) fail(u"output_limit"_q); });
		QObject::connect(process,&QProcess::readyReadStandardError,this,[=] {
			errors->append(process->readAllStandardError());
			if (errors->size() > 65536) { Wire::Wipe(*errors); fail(u"output_limit"_q); }
		});
		QObject::connect(process,&QProcess::errorOccurred,this,[=](QProcess::ProcessError error) { if (error == QProcess::FailedToStart) fail(); });
		QObject::connect(process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[=](int code,QProcess::ExitStatus status) {
			_timer.stop();
			if (!_process || _process.get() != process) return;
			output->append(process->readAllStandardOutput()); errors->append(process->readAllStandardError());
			const auto errorSize = errors->size();
			const auto reason = processFailure(*errors);
			Wire::Wipe(*errors);
			const auto closing = _process.release(); closing->deleteLater();
			if (output->size() > 65536 || errorSize > 65536) { fail(u"output_limit"_q); return; }
			if ((code != 0 && !(hostKeyProbe && code == 255)) || status != QProcess::NormalExit) { fail(reason); return; }
			try { next(std::move(*output)); } catch (...) { fail(); }
		});
		QObject::connect(process,&QProcess::started,this,[=, input = std::move(input)]() mutable {
			const auto accepted = input.isEmpty() || process->write(input) == input.size();
			Wire::Wipe(input);
			if (!accepted) { fail(); return; }
			process->closeWriteChannel();
		});
		_timer.start(600000); process->start(program,args);
	}
	QString processFailure(const QByteArray &errors) const {
		// Only fixed error identifiers reach the UI. Remote stderr can contain
		// private data and must never be displayed or logged verbatim.
		if (errors.contains("Permission denied (") || errors.contains("Permission denied, please try again") || errors.contains("Too many authentication failures")) return u"ssh_auth"_q;
		if (errors.contains("Could not resolve hostname")) return u"ssh_dns"_q;
		if (errors.contains("Connection refused") || errors.contains("Connection timed out") || errors.contains("No route to host")) return u"ssh_unreachable"_q;
		if (errors.contains("Host key verification failed")) return u"host_key_changed"_q;
		if (errors.contains("insufficient memory reserve")) return u"server_memory"_q;
		if (errors.contains("requested URL returned error: 404") || errors.contains("release has no unique architecture checksum")) return u"release_missing"_q;
		return _stage;
	}
	void complete(Object preview,QString code) {
		if (!code.isEmpty()) {
			const auto session = _options->session.get();
			if (!session) { fail(); return; }
			stage(u"recovery_connect"_q);
			_clientOperation = true;
			Connect(session, code, crl::guard(this, [=](Result result) {
				_clientOperation = false;
				if (_cancelled) return;
				if (result.message != u"connected"_q) { fail(result.message); return; }
				recoverAccount();
			}));
			return;
		}
		const auto finished = !code.isEmpty() || preview[u"maintenance_complete"_q].toBool() || preview[u"root_connected"_q].toBool();
		if (finished) cancel();
		auto done = std::exchange(_done,Done()); if (done) done(std::move(preview),std::move(code));
	}
	void fail(QString reason = {}) {
		cancel();
		auto done = std::exchange(_done, Done());
		if (done && reason != u"cancelled"_q) done(Object{{u"setup_error"_q, reason.isEmpty() ? _stage : reason}}, QString());
	}
	std::shared_ptr<SetupOptions> _options;
	std::unique_ptr<QProcess> _process;
	QTemporaryDir _directory;
	QLocalServer _server;
	QTimer _timer;
	QString _name;
	QString _ssh;
	QString _type;
	QString _remote;
	QString _identityPath;
	QString _uninstallId;
	QString _uninstallPin;
	bool _removalIssued = false;
	bool _pauseRequested = false;
	QString _stage = u"validation"_q;
	QByteArray _pinKey;
	Done _done;
	Progress _progress;
	Confirm _confirm;
	int _selectedPort = 0;
	bool _unsignedAccepted = false;
	bool _cancelled = false;
	bool _clientOperation = false;

};

} // namespace
} // namespace Unigram::ServerSync

namespace Unigram::Settings {
namespace {

QString SetupLabel(const QString &ru,const QString &en) { return General::Localized({{u"ru"_q,ru},{u"en"_q,en}}); }

QString SetupStage(const QString &stage) {
	if (stage == u"account_recovery"_q) return SetupLabel(u"Поиск группы вашего аккаунта…"_q,u"Finding your account’s group…"_q);
	if (stage == u"save_recovery"_q) return SetupLabel(u"Сохранение резервной копии ключей…"_q,u"Saving the key backup…"_q);
	if (stage == u"recover_device"_q) return SetupLabel(u"Подключение к прежней группе…"_q,u"Joining the existing group…"_q);
	if (stage == u"recovery_connect"_q) return SetupLabel(u"Проверка защищённого подключения…"_q,u"Checking the secure connection…"_q);
	if (stage == u"owner_authorization"_q) return SetupLabel(u"Проверка прав управления сервером…"_q,u"Checking server management permissions…"_q);
	if (stage == u"owner_assignment"_q) return SetupLabel(u"Подтверждение владельца старой установки…"_q,u"Confirming the owner of an existing installation…"_q);
	if (stage == u"save_access"_q) return SetupLabel(u"Сохранение защищённого доступа…"_q,u"Saving access securely…"_q);
	if (stage == u"validation"_q) return SetupLabel(u"Проверка параметров…"_q, u"Checking parameters…"_q);
	if (stage == u"network_policy"_q || stage == u"local_ssh"_q) return SetupLabel(u"Подготовка подключения…"_q, u"Preparing connection…"_q);
	if (stage == u"host_key"_q) return SetupLabel(u"Проверка SSH-ключа сервера…"_q, u"Checking the server SSH key…"_q);
	if (stage == u"bootstrap_upload"_q) return SetupLabel(u"Передача установщика…"_q, u"Uploading the installer…"_q);
	if (stage == u"download"_q) return SetupLabel(u"Загрузка пакета на VPS…"_q, u"Downloading the package on the VPS…"_q);
	if (stage == u"preflight"_q) return SetupLabel(u"Проверка пакета и сервера…"_q, u"Checking the package and server…"_q);
	if (stage == u"uninstall_preflight"_q) return SetupLabel(u"Проверка установленной службы…"_q, u"Checking the installed service…"_q);
	if (stage == u"uninstall"_q) return SetupLabel(u"Удаление службы синхронизации с VPS…"_q, u"Removing the synchronization service from the VPS…"_q);
	if (stage == u"install"_q) return SetupLabel(u"Установка службы синхронизации…"_q, u"Installing the synchronization service…"_q);
	if (stage == u"update"_q) return SetupLabel(u"Обновление службы синхронизации…"_q, u"Updating the synchronization service…"_q);
	if (stage == u"update_settings"_q) return SetupLabel(u"Сохранение настроек обновления…"_q, u"Saving update settings…"_q);
	if (stage == u"connection_code"_q) return SetupLabel(u"Получение кода подключения…"_q, u"Getting the connection code…"_q);
	if (stage == u"cleanup"_q) return SetupLabel(u"Завершение настройки…"_q, u"Finishing setup…"_q);
	return SetupLabel(u"Настройка сервера…"_q, u"Setting up the server…"_q);
}

int SetupStep(const QString &stage) {
	if (stage == u"validation"_q) return 0;
	if (stage == u"network_policy"_q || stage == u"local_ssh"_q) return 1;
	if (stage == u"host_key"_q) return 2;
	if (stage == u"bootstrap_upload"_q || stage == u"download"_q) return 3;
	if (stage == u"preflight"_q || stage == u"uninstall_preflight"_q) return 4;
	if (stage == u"install"_q || stage == u"update"_q || stage == u"uninstall"_q) return 5;
	if (stage == u"update_settings"_q || stage == u"cleanup"_q) return 6;
	return 7;
}

class SetupProgressBar final : public Ui::RpWidget {
public:
	explicit SetupProgressBar(QWidget *parent) : RpWidget(parent) {
		resize(width(), st::lineWidth * 4);
	}
	void setProgress(int value) {
		_value = value ? std::max(_value, std::clamp(value, 0, 8)) : 0;
		update();
	}
	int resizeGetHeight(int) override { return st::lineWidth * 4; }
private:
	void paintEvent(QPaintEvent *) override {
		auto painter = QPainter(this);
		painter.fillRect(rect(), st::windowBgOver->c);
		painter.fillRect(0, 0, width() * _value / 8, height(), st::activeButtonBg->c);
	}
	int _value = 0;
};

QString SetupError(const QString &reason) {
	if (reason == u"owner_required"_q || reason == u"owner_authorization"_q) return SetupLabel(u"Для управления нужен аккаунт владельца или администратора. Подключите текущий аккаунт к серверу через VPS."_q,u"Management requires an owner or administrator account. Connect your current account to the server through VPS."_q);
	if (reason == u"secure_store_failed"_q) return SetupLabel(u"Не удалось сохранить SSH-доступ в защищённом хранилище."_q,u"Could not save SSH access in secure storage."_q);
	if (reason == u"operation_pending"_q) return SetupLabel(
		u"Служба не установлена полностью или прежняя операция не завершена. Проверьте status и recover через SSH перед удалением."_q,
		u"The service is not fully installed or a previous operation is pending. Check status and recover over SSH before removal."_q);
	if (reason == u"uninstall"_q || reason == u"uninstall_preflight"_q) return SetupLabel(
		u"Удаление не подтверждено. Служба уже могла быть остановлена или удалена. Проверьте её состояние через SSH; при незавершённой операции используйте recover из доверенного пакета."_q,
		u"Removal could not be confirmed. The service may already be stopped or removed. Check its status over SSH; use recover from a trusted bundle for a pending operation."_q);
	if (reason == u"proxy_route"_q) return SetupLabel(
		u"Выбранный маршрут SSH использует прокси, который мастер пока не поддерживает. Выберите прямое соединение в настройках подключения. Системный режим разрешён, если для VPS он выбирает прямое соединение."_q,
		u"The selected SSH route uses a proxy that this wizard does not support yet. Choose a direct connection in Connection settings. System mode is supported when it selects a direct route to the VPS."_q);
	if (reason == u"host_key_changed"_q) return SetupLabel(
		u"SSH-ключ VPS не совпал с сохранённым отпечатком или не был получен. Подключение остановлено. Проверьте ключ сервера и повторите проверку."_q,
		u"The VPS SSH key did not match the saved fingerprint or was not received. The connection was stopped. Verify the server key and retry."_q);
	if (reason == u"ssh_auth"_q) return SetupLabel(
		u"Сервер отклонил вход по SSH. Проверьте пользователя, сохранённый пароль или ключ."_q,
		u"The server rejected SSH authentication. Check the username, saved password or key."_q);
	if (reason == u"ssh_dns"_q || reason == u"ssh_unreachable"_q) return SetupLabel(
		u"Не удалось подключиться к SSH. Проверьте адрес VPS, SSH-порт и доступность сервера."_q,
		u"Could not reach SSH. Check the VPS address, SSH port and server availability."_q);
	if (reason == u"server_memory"_q) return SetupLabel(
		u"На VPS недостаточно свободной памяти для службы и существующих программ. Освободите память или выберите меньший лимит через nx-syncctl."_q,
		u"The VPS has insufficient available memory for the daemon and existing services. Free memory or choose a smaller budget through nx-syncctl."_q);
	if (reason == u"release_missing"_q) return SetupLabel(
		u"В GitHub не найден пакет выбранного канала для этой архитектуры. Для stable нужен опубликованный стабильный релиз; dev выбирается только галочкой."_q,
		u"GitHub has no package for the selected channel and architecture. Stable requires a published stable release; dev must be selected explicitly."_q);
	if (reason == u"recovery_not_configured"_q) return SetupLabel(
		u"На VPS ещё нет резервной копии ключей этого Telegram-аккаунта. Откройте «Подключиться через VPS» на уже подключённом устройстве и сохраните копию. Затем повторите здесь. Новая группа не создана."_q,
		u"The VPS has no key backup for this Telegram account yet. Open ‘Connect through VPS’ on an enrolled device to save the copy, then retry here. No new group was created."_q);
	if (reason == u"recovery_invalid"_q) return SetupLabel(
		u"Не удалось проверить резервную копию ключей. Обновите её через VPS на подключённом устройстве и повторите подключение."_q,
		u"The key backup could not be verified. Refresh it through VPS on an enrolled device and retry."_q);
	if (reason == u"account_recovery"_q || reason == u"save_recovery"_q || reason == u"recover_device"_q) return SetupLabel(
		u"Восстановление через VPS не завершено. Обновите nx-sync-server до версии с поддержкой восстановления аккаунта и проверьте root-доступ."_q,
		u"VPS recovery did not complete. Update nx-sync-server to a version supporting account recovery and check root access."_q);
	if (reason == u"validation"_q) return SetupLabel(
		u"Проверьте адрес VPS, пользователя, SSH-порт, порт синхронизации и интервал обновлений. Порт синхронизации не должен совпадать с SSH-портом."_q,
		u"Check the VPS address, username, SSH port, sync port and update interval. The sync port must differ from the SSH port."_q);
	if (reason == u"local_ssh"_q) return SetupLabel(
		u"Не удалось запустить OpenSSH или создать временную папку. Проверьте наличие ssh и ssh-keyscan и права на временную папку."_q,
		u"Could not start OpenSSH or create a temporary directory. Check ssh and ssh-keyscan availability and temporary directory permissions."_q);
	if (reason == u"network_policy"_q) return SetupLabel(
		u"Проверка сервера заблокирована сетевой политикой приложения."_q,
		u"The application's network policy blocked server setup."_q);
	if (reason == u"bootstrap_resource"_q) return SetupLabel(
		u"В сборке приложения отсутствует скрипт загрузки сервера. Обновите приложение."_q,
		u"This application build is missing the server download script. Update the application."_q);
	if (reason == u"save_host_key"_q) return SetupLabel(
		u"Не удалось сохранить подтверждённый SSH-ключ в настройках приложения."_q,
		u"Could not save the verified SSH key in application settings."_q);
	if (reason == u"output_limit"_q) return SetupLabel(
		u"Операция остановлена: ответ SSH превысил допустимый размер."_q,
		u"The operation was stopped because the SSH response exceeded its size limit."_q);
	const auto stage = reason == u"host_key"_q ? SetupLabel(u"получение SSH-ключа"_q, u"SSH key retrieval"_q)
		: reason == u"bootstrap_upload"_q ? SetupLabel(u"передача скрипта по SSH"_q, u"script upload over SSH"_q)
		: reason == u"download"_q ? SetupLabel(u"загрузка пакета на VPS"_q, u"package download on the VPS"_q)
		: reason == u"preflight"_q ? SetupLabel(u"предварительная проверка установщика"_q, u"installer preflight"_q)
		: reason == u"install"_q ? SetupLabel(u"установка службы"_q, u"service installation"_q)
		: reason == u"update"_q ? SetupLabel(u"обновление службы"_q, u"service update"_q)
		: reason == u"update_settings"_q ? SetupLabel(u"настройка автообновления"_q, u"automatic update configuration"_q)
		: reason == u"connection_code"_q ? SetupLabel(u"получение кода подключения"_q, u"connection code retrieval"_q)
		: reason == u"cleanup"_q ? SetupLabel(u"удаление временного пакета"_q, u"temporary package removal"_q)
		: SetupLabel(u"настройка сервера"_q, u"server setup"_q);
	return SetupLabel(u"Операция не завершена. Этап: "_q, u"Operation did not complete. Stage: "_q) + stage + u"."_q;
}

Ui::PasswordInput *PasswordField(not_null<Ui::VerticalLayout*> box, const QString &hint) {
	const auto row = box->add(object_ptr<Ui::RpWidget>(box));
	row->resize(row->width(), st::defaultInputField.heightMin);
	const auto field = Ui::CreateChild<Ui::PasswordInput>(
		row,
		st::defaultInputField,
		rpl::single(hint));
	row->sizeValue() | rpl::on_next([=](QSize size) {
		field->resize(size.width(), field->height());
	}, row->lifetime());
	return field;
}

} // namespace

void ShowServerSetup(not_null<Window::SessionController*> controller, ServerSetupMode mode) {
	const auto manage = mode == ServerSetupMode::Manage;
	const auto update = mode == ServerSetupMode::Update || manage;
	const auto remove = mode == ServerSetupMode::Uninstall;
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(manage ? SetupLabel(u"Доступ и автообновления"_q,u"Access and automatic updates"_q) : remove ? SetupLabel(u"Удаление службы с VPS"_q, u"Remove service from VPS"_q) : update
			? SetupLabel(u"Обновление сервера по SSH"_q, u"Server updates over SSH"_q)
			: SetupLabel(u"Настройка сервера по SSH"_q, u"Server setup over SSH"_q));
		box->setWidth(st::boxWideWidth);
		struct State {
			QPointer<ServerSync::Setup> actor;
			bool busy = false;
			bool connecting = false;
			bool removing = false;
			Fn<void()> showForm;
		};
		const auto state = box->lifetime().make_state<State>();
		const auto options = std::make_shared<ServerSync::SetupOptions>();
		options->session = base::make_weak(&controller->session());
		options->user = u"root"_q;
		ServerSync::RestoreOptions(*options,ServerSync::Administration(&controller->session()));
		const auto updates = ServerSync::CachedServerInfo(&controller->session())[u"updates"_q].toObject();
		if (updates[u"known"_q].toBool()) {
			options->autoUpdate = updates[u"enabled"_q].toBool();
			options->useDev = updates[u"channel"_q].toString() == u"dev"_q;
			options->updateHours = std::clamp(updates[u"interval_seconds"_q].toString().toInt()/3600,1,720);
		}
		const auto formWrap = box->addRow(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			box, object_ptr<Ui::VerticalLayout>(box)));
		const auto form = formWrap->entity();
		const auto input = [&](const QString &hint, const QString &initial) {
			const auto field = form->add(object_ptr<Ui::InputField>(form, st::defaultInputField, rpl::single(hint)));
			field->setText(initial);
			return field;
		};
		const auto check = [&](const QString &text, bool initial) {
			const auto result = form->add(object_ptr<Ui::Checkbox>(form, text, initial, st::defaultBoxCheckbox));
			result->setAllowTextLines(0);
			return result;
		};
		const auto host = input(SetupLabel(u"IP или имя VPS"_q, u"VPS hostname or IP"_q), options->host);
		const auto sshPort = input(u"SSH port"_q, QString::number(options->sshPort));
		const auto user = input(SetupLabel(u"Пользователь SSH"_q, u"SSH username"_q), options->user);
		const auto password = PasswordField(form, SetupLabel(u"Пароль SSH"_q, u"SSH password"_q));
		const auto keyPassword = PasswordField(form, SetupLabel(u"Пароль SSH-ключа"_q,u"SSH key passphrase"_q));
		const auto sudoPassword = PasswordField(form, SetupLabel(u"Отдельный пароль sudo, если нужен"_q, u"Separate sudo password, if needed"_q));
		const auto identity = input(SetupLabel(u"Путь к SSH-ключу (необязательно)"_q, u"SSH key path (optional)"_q), {});
		const auto tls = update || remove ? nullptr : input(SetupLabel(u"Имя HTTPS (по умолчанию адрес VPS)"_q, u"HTTPS name (defaults to VPS address)"_q), options->tlsHost);
		const auto port = update || remove ? nullptr : input(SetupLabel(u"Порт синхронизации; 0 = автоматически"_q, u"Sync port; 0 = automatic"_q), QString::number(options->host.isEmpty() ? 0 : options->syncPort));
		const auto block = update || remove ? nullptr : check(SetupLabel(u"Запретить порты 80 и 443"_q, u"Prohibit ports 80 and 443"_q), options->blockWebPorts);
		const auto dev = remove ? nullptr : check(SetupLabel(u"Использовать dev-версию"_q, u"Use development version"_q), options->useDev);
		const auto autoUpdate = remove ? nullptr : check(SetupLabel(u"Автоматически обновлять сервер"_q, u"Automatically update the server"_q), options->autoUpdate);
		const auto interval = remove ? nullptr : input(SetupLabel(u"Интервал проверки обновлений, часы (1–720)"_q, u"Update check interval, hours (1–720)"_q), QString::number(options->updateHours));
		if (!options->password.empty() || !options->identityData.empty()) form->add(object_ptr<Ui::FlatLabel>(form,SetupLabel(u"Доступ сохранён. Пустые поля пароля и ключа сохраняют прежние значения."_q,u"Access is saved. Empty password and key fields retain their saved values."_q),st::boxLabel));
		const auto purge = remove ? check(SetupLabel(u"Также удалить данные, TLS-ключи и резервные копии"_q, u"Also delete data, TLS keys and backups"_q), false) : nullptr;
		form->add(object_ptr<Ui::FlatLabel>(form, remove ? SetupLabel(
			u"Удаление остановит обмен на всех устройствах и уберёт службу синхронизации, её автообновление и правило firewall с VPS. По умолчанию данные и TLS-ключи сохраняются для повторной установки. Полное удаление потребует заново подключить устройства. Другие службы VPS сохраняются."_q,
			u"Removal stops sync on every device and removes its service, automatic updates and firewall rule from the VPS. Data and TLS keys are retained for reinstallation by default. Full deletion requires connecting devices again. Other VPS services are retained."_q) : SetupLabel(
			u"Доступ хранится зашифрованно и передаётся только доверенным устройствам вашего аккаунта. Пакет загружается на VPS из GitHub. Для SSH нужен OpenSSH и прямое соединение; системный маршрут без прокси поддерживается."_q,
			u"Access is stored encrypted and shared only with trusted devices of your account. The package is downloaded on the VPS from GitHub. SSH requires OpenSSH and a direct connection; a system route without a proxy is supported."_q), st::boxLabel));
		if (!update && !remove) form->add(object_ptr<Ui::FlatLabel>(form, SetupLabel(
			u"Подключение через VPS находит группу по вашему Telegram-аккаунту и восстанавливает её ключи. Root-доступ даёт права администратора и доступ к резервной копии ключей. Для старой группы сначала выполните это подключение на уже доверенном устройстве, чтобы сохранить копию."_q,
			u"Connecting through VPS finds your Telegram account’s group and restores its keys. Root access grants administration and access to the key backup. For a legacy group, first connect through VPS on an enrolled device to save its copy."_q), st::boxLabel));
		const auto progressWrap = box->addRow(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(
			box, object_ptr<Ui::VerticalLayout>(box)));
		const auto progress = progressWrap->entity();
		const auto bar = progress->add(object_ptr<SetupProgressBar>(progress));
		const auto status = progress->add(object_ptr<Ui::FlatLabel>(progress, QString(), st::boxLabel));
		progressWrap->hide(anim::type::instant);
		const auto finishedStatus = [=](QString text, bool success) {
			state->busy = state->connecting = false;
			status->setText(std::move(text));
			if (success) bar->setProgress(8);
			box->clearButtons();
			box->addButton(rpl::single(SetupLabel(u"Готово"_q, u"Done"_q)), [=] { box->closeBox(); });
			box->addButton(rpl::single(SetupLabel(u"Изменить параметры"_q, u"Edit parameters"_q)), [=] { state->showForm(); });
		};
		const auto stop = [=] {
			if (state->actor) state->actor->cancel();
			if (state->connecting) ServerSync::Cancel();
			finishedStatus(state->removing
				? SetupLabel(u"Соединение остановлено. Удаление уже могло выполниться; проверьте состояние службы через SSH."_q, u"Connection stopped. Removal may already have completed; check service status over SSH."_q)
				: SetupLabel(u"Операция отменена."_q, u"Operation cancelled."_q), false);
		};
		const auto runningButtons = [=] {
			box->clearButtons();
			box->addButton(rpl::single(SetupLabel(u"Остановить"_q, u"Stop"_q)), stop);
		};
		box->boxClosing() | rpl::on_next([=] {
			if (state->actor) state->actor->cancel();
			if (state->connecting) ServerSync::Cancel();
			options->password = Secrets::Value(); options->sudoPassword = Secrets::Value();
			options->keyPassword = Secrets::Value(); options->identityData = Secrets::Value();
		}, box->lifetime());
		const auto finished = crl::guard(box, [=](QJsonObject result, QString code) {
			if (!state->busy) return;
			if (result.contains(u"setup_error"_q)) {
				finishedStatus(SetupError(result[u"setup_error"_q].toString()), false);
			} else if (result[u"root_connected"_q].toBool()) {
				finishedStatus(SetupLabel(u"Аккаунт подключён к прежней группе. Права администратора и восстановление через VPS включены. Выберите настройки для синхронизации."_q, u"Account connected to its existing group. Administrator access and VPS recovery are enabled. Select settings to synchronize."_q), true);
			} else if (result[u"maintenance_complete"_q].toBool()) {
				if (result.value(u"uninstalled"_q).toBool()) {
					const auto text = result.value(u"purged"_q).toBool()
						? SetupLabel(u"Служба, данные, TLS-ключи и резервные копии удалены с VPS. Для нового сервера заново подключите устройства."_q, u"The service, data, TLS keys and backups were removed from the VPS. Connect devices again for a new server."_q)
						: SetupLabel(u"Служба удалена с VPS. Данные и TLS-ключи сохранены: повторная установка восстановит прежние подключения."_q, u"The service was removed from the VPS. Data and TLS keys are retained: reinstallation restores existing connections."_q);
					finishedStatus(text + (result.value(u"pause_failed"_q).toBool()
						? SetupLabel(u"\nНе удалось сохранить паузу автообмена; отключите его на странице сервера."_q, u"\nCould not save the automatic sync pause; disable it on the server page."_q)
						: result.value(u"paused"_q).toBool() ? SetupLabel(u"\nАвтообмен на этом устройстве приостановлен."_q, u"\nAutomatic sync on this device is paused."_q) : QString()),true);
					return;
				}
				finishedStatus(result[u"settings_only"_q].toBool()
					? SetupLabel(u"Настройки обновления сервера сохранены"_q, u"Server update settings saved"_q)
					: result[u"updated"_q].toBool()
						? SetupLabel(u"Сервер обновлён. Настройки автообновления сохранены."_q, u"Server updated. Automatic update settings saved."_q)
						: SetupLabel(u"Новая версия не требуется. Настройки автообновления сохранены."_q, u"No newer version is needed. Automatic update settings saved."_q), true);
			} else if (!code.isEmpty()) {
				state->connecting = true;
				bar->setProgress(7);
				status->setText(SetupLabel(u"Защищённое подключение приложения…"_q, u"Connecting the application securely…"_q));
				ServerSync::Connect(&controller->session(), code, crl::guard(box, [=](ServerSync::Result result) {
					if (!state->busy || !state->connecting) return;
					const auto connected = result.message == u"connected"_q;
					const auto existing = result.message == u"already_connected"_q;
					finishedStatus(connected
						? SetupLabel(u"Сервер готов и подключён. Выберите настройки для синхронизации."_q, u"Server ready and connected. Select settings to synchronize."_q)
						: existing
							? SetupLabel(u"Служба готова. Это устройство уже подключено; для смены сервера сначала забудьте прежнее подключение."_q, u"Service ready. This device is already connected; forget its previous connection before switching servers."_q)
							: SetupLabel(u"Служба готова, но HTTPS-подключение не прошло. Проверьте публичный адрес и firewall провайдера VPS."_q, u"Service ready, but HTTPS connection failed. Check the public address and provider firewall."_q), connected || existing);
				}));
			} else {
				finishedStatus(SetupError(u"setup"_q), false);
			}
		});
		const auto prepare = [=](ServerSync::SetupAction action) {
			if (state->busy) return;
			try {
				auto sshValid = false, portValid = true, intervalValid = true;
				const auto previousPort = options->sshPort;
				options->sshPort = sshPort->getLastText().toInt(&sshValid);
				options->syncPort = port ? port->getLastText().toInt(&portValid) : options->syncPort;
				options->updateHours = interval ? interval->getLastText().toInt(&intervalValid) : 24;
				if (!sshValid || options->sshPort < 1 || options->sshPort > 65535) { sshPort->showError(); return; }
				if (!portValid || options->syncPort < 0 || options->syncPort > 65535) { if (port) port->showError(); return; }
				if (!intervalValid || options->updateHours < 1 || options->updateHours > 720) { if (interval) interval->showError(); return; }
				if (options->host != host->getLastText().trimmed() || previousPort != options->sshPort) {
					options->sshFingerprint = {}; options->sshHostKey = {}; options->sshAlgorithm = {};
				}
				options->host = host->getLastText().trimmed(); options->user = user->getLastText().trimmed();
				options->tlsHost = tls ? tls->getLastText().trimmed() : options->tlsHost;
				if (options->tlsHost.isEmpty()) options->tlsHost = options->host;
				options->blockWebPorts = block ? block->checked() : true;
				options->identity = identity->getLastText().trimmed(); options->useDev = dev && dev->checked();
				options->autoUpdate = autoUpdate && autoUpdate->checked(); options->action = action;
				options->purgeData = purge && purge->checked();
				if (!password->getLastText().isEmpty()) options->password = Secrets::Value(password->getLastText().toUtf8());
				if (!keyPassword->getLastText().isEmpty()) options->keyPassword = Secrets::Value(keyPassword->getLastText().toUtf8());
				if (!sudoPassword->getLastText().isEmpty()) options->sudoPassword = Secrets::Value(sudoPassword->getLastText().toUtf8());
				password->setText({}); keyPassword->setText({}); sudoPassword->setText({});
				if (state->actor) { state->actor->cancel(); state->actor->deleteLater(); }
				state->actor = new ServerSync::Setup(options, box);
				state->busy = true;
				formWrap->hide(anim::type::instant); progressWrap->show(anim::type::instant);
				bar->setProgress(0); status->setText(SetupStage(u"validation"_q)); runningButtons();
				state->actor->onProgress(crl::guard(box, [=](QString stage) {
					if (!state->busy) return;
					status->setText(SetupStage(stage)); bar->setProgress(SetupStep(stage));
				}));
				state->actor->prepare(crl::guard(box, [=](QString fingerprint, Fn<void(bool)> confirm) {
					if (fingerprint == u"owner_assignment"_q) {
						status->setText(SetupLabel(u"В старой установке несколько профилей, поэтому первого владельца определить нельзя. Закрепить управление этой установкой за вашим текущим аккаунтом на всех его доверенных устройствах?"_q,u"This existing installation has several profiles, so its first owner cannot be determined. Assign this installation to your current account on all its trusted devices?"_q));
						box->clearButtons();
						box->addButton(rpl::single(SetupLabel(u"Назначить владельцем"_q,u"Assign as owner"_q)),[=] { runningButtons(); confirm(true); });
						box->addButton(rpl::single(SetupLabel(u"Отмена"_q,u"Cancel"_q)),stop); return;
					}
					status->setText(options->host+u":"_q+QString::number(options->sshPort)+u"\n\n"_q+fingerprint+u"\n\n"_q+SetupLabel(u"Сравните отпечаток с ключом вашей VPS."_q, u"Compare the fingerprint with your VPS host key."_q));
					box->clearButtons();
					box->addButton(rpl::single(SetupLabel(u"Совпадает"_q, u"Matches"_q)), [=] { runningButtons(); confirm(true); });
					box->addButton(rpl::single(SetupLabel(u"Отмена"_q, u"Cancel"_q)), stop);
				}), crl::guard(box, [=](Fn<void(bool)> confirm) {
					status->setText(SetupLabel(
						u"Установщик будет скачан из MrTeeett/nx-sync-server. Для неподписанного пакета невозможно подтвердить автора; запуск с правами администратора небезопасен без доверия к источнику. Если включено автообновление, это согласие распространяется и на будущие неподписанные версии выбранного канала."_q,
						u"The installer is downloaded from MrTeeett/nx-sync-server. An unsigned package cannot establish its author; administrator execution is unsafe unless you trust the source. Enabling automatic updates also authorizes future unsigned releases from the selected channel."_q));
					box->clearButtons();
					box->addButton(rpl::single(SetupLabel(u"Продолжить"_q, u"Continue"_q)), [=] { runningButtons(); confirm(true); });
					box->addButton(rpl::single(SetupLabel(u"Отмена"_q, u"Cancel"_q)), stop);
				}), crl::guard(box, [=](QJsonObject preview, QString code) {
					if (!state->busy) return;
					if (!code.isEmpty() || preview.isEmpty() || preview.contains(u"setup_error"_q) || preview[u"maintenance_complete"_q].toBool() || preview[u"root_connected"_q].toBool()) { finished(preview, code); return; }
					const auto updating = preview[u"update_operation"_q].toBool();
					const auto removing = preview.value(u"uninstall_operation"_q).toBool();
					status->setText(removing
						? options->host + u":"_q + QString::number(options->sshPort) + u"\n"_q + preview.value(u"version"_q).toString() + u"\n"_q + preview.value(u"listen"_q).toString() + u"\n\n"_q
							+ (preview.value(u"purge_data"_q).toBool()
								? SetupLabel(u"Удалить службу, все данные, TLS-ключи и резервные копии? Прежние подключения перестанут действовать."_q, u"Remove the service, all data, TLS keys and backups? Existing connections will stop working."_q)
								: SetupLabel(u"Удалить службу синхронизации с этой VPS? Данные и TLS-ключи останутся для повторной установки."_q, u"Remove the sync service from this VPS? Data and TLS keys will remain for reinstallation."_q))
						: updating
						? preview[u"current_version"_q].toString()+u" → "_q+preview[u"version"_q].toString()+u"\n"_q+preview[u"channel"_q].toString()
						: SetupLabel(u"Пакет проверен. Порт: "_q, u"Package verified. Port: "_q)+QString::number(preview[u"sync_port"_q].toInt())+u"\nFirewall: "_q+preview[u"firewall"_q].toString()+u"\n"_q+preview[u"channel"_q].toString()
							+ (preview.value(u"retained_data"_q).toBool() ? SetupLabel(u"\nСохранённые данные и подключения будут восстановлены."_q, u"\nRetained data and connections will be restored."_q) : QString()));
					box->clearButtons();
					box->addButton(rpl::single(removing ? SetupLabel(u"Удалить службу"_q, u"Remove service"_q) : updating ? SetupLabel(u"Обновить"_q, u"Update"_q) : SetupLabel(u"Установить"_q, u"Install"_q)), [=] {
						if (state->actor) { state->removing = removing; runningButtons(); state->actor->install(finished); }
					});
					box->addButton(rpl::single(SetupLabel(u"Отмена"_q, u"Cancel"_q)), stop);
				}));
			} catch (...) {
				formWrap->hide(anim::type::instant); progressWrap->show(anim::type::instant);
				finishedStatus(SetupError(u"validation"_q), false);
			}
		};
		state->showForm = [=] {
			if (state->actor) { state->actor->cancel(); state->actor->deleteLater(); state->actor = nullptr; }
			state->busy = state->connecting = false;
			state->removing = false;
			progressWrap->hide(anim::type::instant); formWrap->show(anim::type::instant);
			box->clearButtons();
			box->addButton(rpl::single(manage ? SetupLabel(u"Сохранить"_q,u"Save"_q) : remove ? SetupLabel(u"Проверить перед удалением"_q, u"Check before removal"_q) : update ? SetupLabel(u"Проверить обновление"_q, u"Check for update"_q) : SetupLabel(u"Проверить новый сервер"_q, u"Check a new server"_q)), [=] { prepare(manage ? ServerSync::SetupAction::Configure : remove ? ServerSync::SetupAction::Uninstall : update ? ServerSync::SetupAction::Update : ServerSync::SetupAction::Install); });
			if (update && !manage) box->addButton(rpl::single(SetupLabel(u"Сохранить настройки автообновления"_q, u"Save automatic update settings"_q)), [=] { prepare(ServerSync::SetupAction::Configure); });
			if (manage) {
				box->addButton(rpl::single(SetupLabel(u"Забыть доступ"_q,u"Forget access"_q)),[=] {
					ServerSync::ForgetAdministration(&controller->session(),crl::guard(box,[=](ServerSync::Result result) {
						if (result.message == u"access_forgotten"_q) box->closeBox();
						else controller->show(Ui::MakeInformBox(SetupError(u"secure_store_failed"_q)));
					}));
				});
				box->addButton(rpl::single(SetupLabel(u"Удалить службу"_q,u"Remove service"_q)),[=] { box->closeBox(); ShowServerSetup(controller,ServerSetupMode::Uninstall); });
			}
			else if (!remove && !update) box->addButton(rpl::single(SetupLabel(u"Подключиться через VPS"_q, u"Connect through VPS"_q)), [=] { prepare(ServerSync::SetupAction::Connect); });
			box->addButton(rpl::single(SetupLabel(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
		};
		state->showForm();
	}));
}

} // namespace Unigram::Settings
