#include "unigram/proxy/xray.h"

#include "unigram/proxy/xray_config.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "crl/crl_on_main.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "mtproto/facade.h"
#include "unigram/network_gateway.h"
#include "storage/localstorage.h"
#include "rpl/event_stream.h"
#include "webview/webview_embed.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QJsonDocument>
#include <QtCore/QLibrary>
#include <QtCore/QPointer>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QSslConfiguration>
#include <algorithm>
#include <limits>
#include <atomic>
#include <utility>
#include <QtCore/QElapsedTimer>
#include <QtCore/QHash>
#include <QtCore/QSet>

namespace Unigram::Xray {
namespace {

constexpr auto kRetryDelay = 5 * 60000;
constexpr auto kStateKey = "nx-xray-state-v1";
rpl::event_stream<> Events;

QString Random() {
	return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

QJsonObject Invoke(const QString &method, const QJsonObject &payload = {}) {
#ifdef Q_OS_WIN
	static auto library = QLibrary(QCoreApplication::applicationDirPath() + u"/unigram-xray/libXray.dll"_q);
#elif defined Q_OS_MAC
	static auto library = QLibrary(QCoreApplication::applicationDirPath() + u"/../Frameworks/libXray.dylib"_q);
#else
	static auto library = QLibrary(QCoreApplication::applicationDirPath() + u"/unigram-xray/libXray.so"_q);
#endif
	library.setLoadHints(QLibrary::PreventUnloadHint);
	using Call = char *(*)(char*);
	using Free = void (*)(char*);
	const auto call = reinterpret_cast<Call>(library.resolve("CGoInvoke"));
	const auto free = reinterpret_cast<Free>(library.resolve("CGoFree"));
	if (!call || !free) return { { u"failed"_q, true } };
	auto request = QJsonDocument(QJsonObject{
		{ u"apiVersion"_q, 3 }, { u"method"_q, method }, { u"payload"_q, payload },
	}).toJson(QJsonDocument::Compact);
	const auto response = std::unique_ptr<char, Free>(call(request.data()), free);
	if (!response) return { { u"failed"_q, true } };
	const auto parsed = QJsonDocument::fromJson(QByteArray(response.get())).object();
	return parsed.value(u"success"_q).toBool()
		? parsed.value(u"data"_q).toObject() : QJsonObject{ { u"failed"_q, true } };
}

class Manager final : public QObject {
public:

	Manager();
	~Manager();
	void enable(bool enabled);
	void automatic(bool enabled);
	void autoUpdate(bool enabled);
	void interval(int hours);
	void autoDelay(int seconds);
	void webviews(bool enabled);
	void edit(const QString &key, QString text);
	void resetEdit(const QString &key);
	void checkNodes(const QString &key);
	QJsonObject node(const QString &key) const;
	std::optional<int> delay(const QString &key) const;
	bool checking() const { return _testing; }
	bool webviews() const { return _state.value(u"webviews"_q).toBool(); }
	int autoDelay() const { return std::clamp(_state.value(u"autoDelay"_q).toInt(15), 1, 300); }
	void add(QString input);
	void updateUrl(const QString &id, QString url);
	void refresh();
	void cancelUpdate();
	void remove(const QString &id);
	void select(const QString &key);
	void connectionChanged();
	void proxyChanged();
	bool enabled() const { return _state.value(u"enabled"_q).toBool(); }
	bool automatic() const { return _state.value(u"automatic"_q).toBool(); }
	bool autoUpdate() const { return _state.value(u"autoUpdate"_q).toBool(); }
	bool active() const { return !_route.user.isEmpty(); }
	bool busy() const { return _starting || _updating || _testing; }
	int interval() const { return std::clamp(_state.value(u"interval"_q).toInt(12), 1, 168); }
	QString status() const { return _status; }
	QString selected() const { return _state.value(u"selected"_q).toString(); }
	QJsonArray sources() const { return _state.value(u"sources"_q).toArray(); }

private:
	bool save(const QJsonObject &state);
	void status(QString value);
	void launch(bool manual);
	void disable(bool resetCooldown);
	void restore();
	bool install(const MTP::ProxyData &proxy);
	bool shouldActivate() const;
	QJsonObject selectedNode() const;
	void ensureSelection(QJsonObject &state);
	void scheduleRefresh();
	void refreshDue();
	void updateSource(QJsonObject source, QString input, bool remote);
	void convertSource(QJsonObject source, QString text, int generation);
	void updateDone(QJsonObject source, int generation, bool ok);
	bool nextRefresh();
	void work(Fn<void()> callback);
	void saveOverride(const QString &key, const QJsonObject &value);
	void updateWebviewProxy() const;

	QJsonObject _state;
	QString _status = u"off"_q;
	MTP::ProxyData _route;
	HttpEndpoint _http;
	QJsonObject _runningConfig;
	QHash<QString, int> _delays;
	QThread _thread;
	QObject *_worker = nullptr;
	QNetworkAccessManager _network;
	QPointer<QNetworkReply> _reply;
	QTimer _autoTimer;
	QTimer _refreshTimer;
	QStringList _refreshQueue;
	bool _applying = false;
	bool _starting = false;
	bool _updating = false;
	bool _testing = false;
	int _pendingLaunch = 0;
	std::atomic<int> _epoch = 0;
	std::atomic<int> _probeEpoch = 0;
	int _updateEpoch = 0;
	crl::time _retryAt = 0;
	rpl::lifetime _lifetime;

};

std::unique_ptr<Manager> Instance;

void Manager::work(Fn<void()> callback) {
	QMetaObject::invokeMethod(_worker, [callback = std::move(callback)] { callback(); }, Qt::QueuedConnection);
}

Manager::Manager() {
	const auto stored = Core::App().settings().readPref<QByteArray>(kStateKey);
	if (!stored.isEmpty()) {
		_state = QJsonDocument::fromJson(stored).object();
		if (_state.isEmpty()) _status = u"storage_failed"_q;
	}
	_worker = new QObject();
	_worker->moveToThread(&_thread);
	QObject::connect(&_thread, &QThread::finished, _worker, &QObject::deleteLater);
	_thread.start();
	restore();
	_autoTimer.setSingleShot(true);
	_refreshTimer.setSingleShot(true);
	QObject::connect(&_autoTimer, &QTimer::timeout, this, [=] {
		if (automatic() && !enabled() && shouldActivate()) launch(false);
	});
	QObject::connect(&_refreshTimer, &QTimer::timeout, this, [=] { refreshDue(); });
	Core::App().domain().accountsChanges() | rpl::on_next([=] {
		connectionChanged();
	}, _lifetime);
	if (enabled()) launch(true);
	connectionChanged();
	scheduleRefresh();
}

Manager::~Manager() {
	_autoTimer.stop(); _refreshTimer.stop();
	cancelUpdate();
	++_epoch;
	_route = {}; updateWebviewProxy();
	restore();
	QMetaObject::invokeMethod(_worker, [] {
		Invoke(u"stopXray"_q);
	}, Qt::BlockingQueuedConnection);
	_thread.quit(); _thread.wait();
}

bool Manager::save(const QJsonObject &state) {
	const auto data = QJsonDocument(state).toJson(QJsonDocument::Compact);
	if (data.size() > 8 * 1024 * 1024) return false;
	auto &settings = Core::App().settings();
	const auto previous = settings.readPref<QByteArray>(kStateKey);
	settings.writePref<QByteArray>(kStateKey, data);
	if (!Local::writeSettingsForImport()) {
		settings.writePref<QByteArray>(kStateKey, previous);
		return false;
	}
	_state = state;
	auto valid = QSet<QString>();
	for (const auto &item : sources()) {
		const auto source = item.toObject();
		for (const auto &node : source.value(u"nodes"_q).toArray()) valid.insert(
			source.value(u"id"_q).toString() + u":"_q + node.toObject().value(u"id"_q).toString());
	}
	for (auto i = _delays.begin(); i != _delays.end();) {
		if (!valid.contains(i.key())) i = _delays.erase(i); else ++i;
	}
	return true;
}

void Manager::status(QString value) {
	_status = std::move(value);
	Events.fire({});
}

void Manager::enable(bool value) {
	auto state = _state;
	state.insert(u"enabled"_q, value);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	if (value) launch(true);
	else {
		disable(true);
		connectionChanged();
	}
}

void Manager::automatic(bool value) {
	auto state = _state;
	state.insert(u"automatic"_q, value);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	_autoTimer.stop();
	if (!value && !enabled()) disable(false);
	connectionChanged();
	Events.fire({});
}

void Manager::autoUpdate(bool value) {
	auto state = _state;
	state.insert(u"autoUpdate"_q, value);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	scheduleRefresh(); Events.fire({});
}

void Manager::interval(int value) {
	if (value < 1 || value > 168) return;
	auto state = _state;
	state.insert(u"interval"_q, value);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	scheduleRefresh(); Events.fire({});
}

void Manager::autoDelay(int seconds) {
	if (seconds < 1 || seconds > 300) return;
	auto state = _state; state.insert(u"autoDelay"_q, seconds);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	_autoTimer.stop(); connectionChanged(); Events.fire({});
}

void Manager::webviews(bool value) {
	auto state = _state; state.insert(u"webviews"_q, value);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	updateWebviewProxy();
	Events.fire({});
}

void Manager::updateWebviewProxy() const {
#if defined(Q_OS_WIN) && defined(UNIGRAM_XRAY_SUPPORTED)
	if (!webviews() || !active() || !_http.port) {
		Webview::SetProxyForNewWindows(std::nullopt); return;
	}
	Webview::SetProxyForNewWindows(Webview::Proxy{
		.url = "http://127.0.0.1:" + std::to_string(_http.port),
		.user = _http.user.toStdString(), .password = _http.password.toStdString(),
	});
#endif
}

QJsonObject Manager::selectedNode() const {
	return node(selected());
}

QJsonObject Manager::node(const QString &key) const {
	for (const auto &source : sources()) {
		const auto object = source.toObject();
		for (const auto &entry : object.value(u"nodes"_q).toArray()) {
			const auto node = entry.toObject();
			if (object.value(u"id"_q).toString() + u":"_q + node.value(u"id"_q).toString() == key) return EffectiveNode(object, node);
		}
	}
	return {};
}

void Manager::ensureSelection(QJsonObject &state) {
	const auto list = state.value(u"sources"_q).toArray();
	for (const auto &item : list) {
		const auto source = item.toObject();
		for (const auto &entry : source.value(u"nodes"_q).toArray()) {
			const auto key = source.value(u"id"_q).toString() + u":"_q
				+ entry.toObject().value(u"id"_q).toString();
			if (state.value(u"selected"_q).toString() == key) return;
		}
	}
	state.remove(u"selected"_q);
	if (!list.isEmpty()) {
		const auto source = list.first().toObject();
		const auto nodes = source.value(u"nodes"_q).toArray();
		if (!nodes.isEmpty()) state.insert(u"selected"_q,
			source.value(u"id"_q).toString() + u":"_q + nodes.first().toObject().value(u"id"_q).toString());
	}
}

void Manager::select(const QString &key) {
	auto state = _state;
	state.insert(u"selected"_q, key);
	ensureSelection(state);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	if (active() || enabled() || _starting) { disable(false); launch(true); }
	else status(u"ready"_q);
}

void Manager::launch(bool manual) {
	if (_testing) { _pendingLaunch = manual ? 1 : 2; return; }
	if (_starting || active()) return;
	const auto node = selectedNode();
	if (node.isEmpty()) { status(u"no_nodes"_q); return; }
	const auto token = ++_epoch;
	const auto previousHttp = _http;
	_starting = true; status(u"starting"_q);
	work([=] {
		auto proxy = MTP::ProxyData();
		auto http = previousHttp;
		auto running = QJsonObject();
		for (auto attempt = 0; attempt < 3; ++attempt) {
			if (token != _epoch) return;
			const auto ports = Invoke(u"getFreePorts"_q, {
				{ u"count"_q, http.port ? 1 : 2 },
				{ u"excludePorts"_q, http.port ? QJsonArray{ http.port } : QJsonArray{} },
			}).value(u"ports"_q).toArray();
			if (ports.size() != (http.port ? 1 : 2)) break;
			if (!http.port) http = { ports[1].toInt(), u"unigram-web-"_q + Random(), Random() };
			proxy.type = MTP::ProxyData::Type::Socks5;
			proxy.host = u"127.0.0.1"_q; proxy.port = ports.first().toInt();
			proxy.user = u"unigram-xray-"_q + Random(); proxy.password = Random();
			const auto config = Configuration(node, proxy.port, proxy.user, proxy.password, http);
			if (!config) { proxy = {}; break; }
			const auto reply = Invoke(u"runXray"_q, { { u"xrayJson"_q,
				QString::fromUtf8(QJsonDocument(*config).toJson(QJsonDocument::Compact)) } });
			if (!reply.value(u"failed"_q).toBool() && !reply.contains(u"unavailable"_q)) { running = *config; break; }
			Invoke(u"stopXray"_q); proxy = {}; http = {};
		}
		crl::on_main(this, [=] {
			if (token != _epoch) return;
			_starting = false;
			if (!proxy) {
				_retryAt = crl::now() + kRetryDelay;
				status(u"start_failed"_q); connectionChanged(); return;
			}
			if (!manual && (!automatic() || !shouldActivate())) { disable(false); return; }
			if (!install(proxy)) { disable(false); status(u"storage_failed"_q); return; }
			_route = proxy;
			_http = http; _runningConfig = running;
			updateWebviewProxy();
			status(manual ? u"on"_q : u"auto_on"_q);
		});
	});
}

bool Manager::install(const MTP::ProxyData &proxy) {
	auto &settings = Core::App().settings().proxy();
	auto state = _state;
	if (!state.contains(u"previous"_q)) {
		const auto previous = settings.selected();
		state.insert(u"previous"_q, QJsonObject{
			{ u"type"_q, int(previous.type) }, { u"host"_q, previous.host },
			{ u"port"_q, int(previous.port) }, { u"user"_q, previous.user },
			{ u"password"_q, previous.password }, { u"mode"_q, int(settings.settings()) },
			{ u"calls"_q, settings.useProxyForCalls() },
			{ u"rotation"_q, settings.proxyRotationEnabled() },
		});
	}
	state.insert(u"owner"_q, proxy.user);
	state.insert(u"ownerPort"_q, int(proxy.port));
	state.insert(u"ownerPassword"_q, proxy.password);
	if (!save(state)) return false;
	_applying = true;
	settings.setProxyRotationEnabled(false);
	settings.setUseProxyForCalls(true);
	Core::App().setCurrentProxy(proxy, MTP::ProxyData::Settings::Enabled);
	_applying = false;
	Core::App().saveSettingsDelayed();
	return true;
}

void Manager::restore() {
	if (!_state.contains(u"previous"_q)) return;
	auto &settings = Core::App().settings().proxy();
	if (settings.isEnabled()
		&& settings.selected().user == _state.value(u"owner"_q).toString()
		&& settings.selected().port == _state.value(u"ownerPort"_q).toInt()
		&& settings.selected().password == _state.value(u"ownerPassword"_q).toString()
		&& settings.selected().host == u"127.0.0.1"_q) {
		const auto previous = _state.value(u"previous"_q).toObject();
		auto proxy = MTP::ProxyData();
		proxy.type = MTP::ProxyData::Type(previous.value(u"type"_q).toInt());
		proxy.host = previous.value(u"host"_q).toString();
		proxy.port = previous.value(u"port"_q).toInt();
		proxy.user = previous.value(u"user"_q).toString();
		proxy.password = previous.value(u"password"_q).toString();
		_applying = true;
		settings.setProxyRotationEnabled(previous.value(u"rotation"_q).toBool());
		settings.setUseProxyForCalls(previous.value(u"calls"_q).toBool());
		Core::App().setCurrentProxy(proxy,
			MTP::ProxyData::Settings(previous.value(u"mode"_q).toInt()));
		_applying = false;
	}
	auto state = _state;
	state.remove(u"previous"_q); state.remove(u"owner"_q);
	state.remove(u"ownerPort"_q); state.remove(u"ownerPassword"_q);
	if (!save(state)) status(u"storage_failed"_q);
}

void Manager::disable(bool resetCooldown) {
	++_epoch; _starting = false; _route = {};
	_runningConfig = {}; _pendingLaunch = 0;
	updateWebviewProxy();
	_autoTimer.stop(); cancelUpdate(); restore();
	work([] { Invoke(u"stopXray"_q); });
	_retryAt = resetCooldown ? 0 : crl::now() + kRetryDelay;
	status(u"off"_q);
}

bool Manager::shouldActivate() const {
	auto pending = false;
	for (const auto &entry : Core::App().domain().accounts()) {
		const auto account = entry.account.get();
		if (account->mtp().isTestMode()) continue;
		const auto state = account->mtp().dcstate();
		if (state == MTP::ConnectedState) return false;
		pending = true;
	}
	return pending;
}

void Manager::connectionChanged() {
	if (_testing) { _autoTimer.stop(); return; }
	if (enabled() && !active() && !_starting && crl::now() >= _retryAt) {
		for (const auto &entry : Core::App().domain().accounts()) {
			if (entry.account->sessionExists()) { launch(true); return; }
		}
	}
	if (!automatic() || enabled() || active() || _starting || !shouldActivate()) {
		_autoTimer.stop(); return;
	}
	if (!_autoTimer.isActive()) _autoTimer.start(int(std::max<crl::time>(autoDelay() * 1000, _retryAt - crl::now())));
}

void Manager::proxyChanged() {
	if (_applying || (!active() && !_starting)) return;
	const auto &settings = Core::App().settings().proxy();
	if (_starting || !settings.isEnabled() || settings.selected() != _route) enable(false);
}

bool ValidUrl(const QUrl &url) {
	return url.isValid() && url.scheme() == u"https"_q && !url.host().isEmpty()
		&& url.userInfo().isEmpty() && !url.hasFragment() && url.port(443) > 0;
}

void Manager::add(QString input) {
	if (_updating || _testing || sources().size() >= 8) { status(u"busy"_q); return; }
	input = input.trimmed();
	const auto remote = input.startsWith(u"https://"_q);
	if ((remote && !ValidUrl(QUrl(input))) || input.startsWith(u"http://"_q)) {
		status(u"invalid_url"_q); return;
	}
	if (input.toUtf8().size() > kMaxSubscriptionBytes) { status(u"update_failed"_q); return; }
	updateSource({ { u"id"_q, Random() } }, std::move(input), remote);
}

void Manager::updateSource(QJsonObject source, QString input, bool remote) {
	_updating = true;
	const auto generation = ++_updateEpoch;
	status(u"updating"_q);
	if (!remote) {
		source.insert(u"url"_q, QString());
		convertSource(std::move(source), std::move(input), generation); return;
	}
	const auto url = QUrl(input);
	if (!ValidUrl(url)) { updateDone(source, generation, false); return; }
	const auto &settings = Core::App().settings().proxy();
	auto proxy = QNetworkProxy(QNetworkProxy::NoProxy);
	if (settings.isEnabled()) {
		const auto selected = settings.selected();
		if (selected.type != MTP::ProxyData::Type::Socks5
			&& selected.type != MTP::ProxyData::Type::Http) { updateDone(source, generation, false); return; }
		proxy = MTP::ToNetworkProxy(selected);
	}
	else if (settings.isSystem()) {
		const auto list = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
		if (list.empty()) { updateDone(source, generation, false); return; }
		proxy = list.front();
	}
	if (proxy.type() != QNetworkProxy::NoProxy && proxy.type() != QNetworkProxy::Socks5Proxy
		&& proxy.type() != QNetworkProxy::HttpProxy) { updateDone(source, generation, false); return; }
	auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kProxySubscription);
	policy.enabled = policy.selected = policy.explicitOptIn = policy.consent = policy.integrityVerified = true;
	policy.userAction = true;
	policy.route = proxy.type() == QNetworkProxy::NoProxy ? "direct" : "proxy";
	if (NetworkGateway::EvaluateAttempt(policy).decision != Contracts::NetworkDecision::kAllow) {
		updateDone(source, generation, false); return;
	}
	_network.setProxy(proxy);
	auto request = QNetworkRequest(url);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
	request.setRawHeader("Accept", "text/plain, application/json");
	const auto etag = RevalidationEtag(source);
	const auto conditional = !etag.isEmpty();
	if (conditional) request.setRawHeader("If-None-Match", etag.toUtf8());
	auto ssl = QSslConfiguration::defaultConfiguration();
	ssl.setProtocol(QSsl::TlsV1_2OrLater); request.setSslConfiguration(ssl);
	const auto reply = _network.get(request); _reply = reply;
	reply->setReadBufferSize(32768);
	const auto bytes = std::make_shared<QByteArray>();
	const auto timer = new QTimer(reply); timer->setSingleShot(true); timer->start(30000);
	QObject::connect(timer, &QTimer::timeout, reply, [=] { reply->abort(); });
	QObject::connect(reply, &QNetworkReply::readyRead, this, [=] {
		if (bytes->size() + reply->bytesAvailable() > kMaxSubscriptionBytes) reply->abort();
		else *bytes += reply->readAll();
	});
	source.insert(u"url"_q, input);
	QObject::connect(reply, &QNetworkReply::finished, this, [=]() mutable {
		timer->stop();
		const auto code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto ok = reply->error() == QNetworkReply::NoError;
		if (bytes->size() + reply->bytesAvailable() <= kMaxSubscriptionBytes) *bytes += reply->readAll();
		else bytes->clear();
		source.insert(u"etag"_q, QString::fromUtf8(reply->rawHeader("ETag")));
		reply->deleteLater();
		if (_reply == reply) _reply = nullptr;
		if (generation != _updateEpoch) return;
		if (code == 304 && conditional && !source.value(u"nodes"_q).toArray().isEmpty()) updateDone(source, generation, true);
		else if (ok && code == 200 && !bytes->isEmpty()) convertSource(source, QString::fromUtf8(*bytes), generation);
		else updateDone(source, generation, false);
	});
}

void Manager::updateUrl(const QString &id, QString url) {
	if (busy()) { status(u"busy"_q); return; }
	url = url.trimmed();
	if (!ValidUrl(QUrl(url)) || url.toUtf8().size() > kMaxSubscriptionBytes) { status(u"invalid_url"_q); return; }
	for (const auto &entry : sources()) {
		auto source = entry.toObject();
		if (source.value(u"id"_q).toString() != id) continue;
		source.remove(u"etag"_q); updateSource(std::move(source), std::move(url), true); return;
	}
}

void Manager::convertSource(QJsonObject source, QString text, int generation) {
	work([=]() mutable {
		const auto received = InputNodeCount(text);
		if (received > kMaxNodes) {
			crl::on_main(this, [=] { updateDone(source, generation, false); }); return;
		}
		const auto reply = Invoke(u"convertShareLinksToXrayJson"_q, { { u"text"_q, text } });
		const auto nodes = ParseNodes(reply);
		if (nodes) {
			source.insert(u"nodes"_q, *nodes);
			source.insert(u"received"_q, std::max(received, int(nodes->size())));
			source.insert(u"projectionVersion"_q, kProjectionVersion);
		}
		crl::on_main(this, [=] { updateDone(source, generation, nodes.has_value()); });
	});
}

void Manager::updateDone(QJsonObject source, int generation, bool ok) {
	if (generation != _updateEpoch) return;
	_updating = false;
	auto state = _state;
	const auto before = selected();
	auto list = sources();
	auto index = -1;
	for (auto i = 0; i < list.size(); ++i) {
		if (list[i].toObject().value(u"id"_q) == source.value(u"id"_q)) { index = i; break; }
	}
	if (ok) {
		if (index >= 0) source = PreserveOverrides(list[index].toObject(), std::move(source));
		source.insert(u"checked"_q, double(QDateTime::currentMSecsSinceEpoch()));
		source.insert(u"retry"_q, 0); source.insert(u"failures"_q, 0);
		if (index < 0) list.push_back(source); else list[index] = source;
	} else if (index >= 0) {
		source = list[index].toObject();
		const auto failures = std::min(6, source.value(u"failures"_q).toInt() + 1);
		source.insert(u"failures"_q, failures);
		source.insert(u"retry"_q, double(QDateTime::currentMSecsSinceEpoch()
			+ std::min<qint64>(6 * 3600000, qint64(15 * 60000) << (failures - 1))));
		list[index] = source;
	}
	state.insert(u"sources"_q, list); ensureSelection(state);
	if (!save(state)) {
		if (index >= 0) {
			auto deferred = _state;
			auto retained = sources();
			auto previous = retained[index].toObject();
			const auto failures = std::min(6, previous.value(u"failures"_q).toInt() + 1);
			previous.insert(u"failures"_q, failures);
			previous.insert(u"retry"_q, double(QDateTime::currentMSecsSinceEpoch()
				+ std::min<qint64>(6 * 3600000, qint64(15 * 60000) << (failures - 1))));
			retained[index] = previous; deferred.insert(u"sources"_q, retained);
			if (!save(deferred)) _state = deferred;
		}
		status(u"storage_failed"_q);
	}
	else {
		status(ok ? u"updated"_q : u"update_failed"_q);
		if (before != selected() && (active() || enabled())) { disable(false); launch(true); }
	}
	if (!nextRefresh()) scheduleRefresh();
}

void Manager::refresh() {
	if (_updating || _testing) { status(u"busy"_q); return; }
	_refreshQueue.clear();
	for (const auto &item : sources()) {
		const auto source = item.toObject();
		if (!source.value(u"url"_q).toString().isEmpty()) _refreshQueue.push_back(source.value(u"id"_q).toString());
	}
	if (!nextRefresh()) status(u"up_to_date"_q);
}

bool Manager::nextRefresh() {
	while (!_refreshQueue.isEmpty()) {
		const auto id = _refreshQueue.takeFirst();
		for (const auto &item : sources()) {
			const auto source = item.toObject();
			if (source.value(u"id"_q).toString() == id) {
				updateSource(source, source.value(u"url"_q).toString(), true); return true;
			}
		}
	}
	return false;
}

void Manager::scheduleRefresh() {
	_refreshTimer.stop();
	if (!autoUpdate()) return;
	auto next = std::numeric_limits<qint64>::max();
	for (const auto &item : sources()) {
		const auto source = item.toObject();
		if (source.value(u"url"_q).toString().isEmpty()) continue;
		next = std::min(next, std::max(qint64(source.value(u"retry"_q).toDouble()),
			qint64(source.value(u"checked"_q).toDouble()) + interval() * 3600000LL));
	}
	if (next != std::numeric_limits<qint64>::max()) _refreshTimer.start(int(std::clamp<qint64>(
		next - QDateTime::currentMSecsSinceEpoch(), 60000, std::numeric_limits<int>::max())));
}

void Manager::refreshDue() {
	if (_updating || _testing) { scheduleRefresh(); return; }
	const auto now = QDateTime::currentMSecsSinceEpoch();
	_refreshQueue.clear();
	for (const auto &item : sources()) {
		const auto source = item.toObject();
		if (source.value(u"url"_q).toString().isEmpty()) continue;
		const auto next = std::max(qint64(source.value(u"retry"_q).toDouble()),
			qint64(source.value(u"checked"_q).toDouble()) + interval() * 3600000LL);
		if (now >= next) _refreshQueue.push_back(source.value(u"id"_q).toString());
	}
	if (!nextRefresh()) scheduleRefresh();
}

void Manager::cancelUpdate() {
	++_probeEpoch;
	++_updateEpoch; _updating = false; _refreshQueue.clear();
	if (_reply) { _reply->abort(); _reply = nullptr; }
	status(u"cancelled"_q); scheduleRefresh();
}

void Manager::remove(const QString &id) {
	cancelUpdate();
	const auto before = selected();
	auto list = QJsonArray();
	for (const auto &source : sources()) {
		if (source.toObject().value(u"id"_q).toString() != id) list.push_back(source);
	}
	auto state = _state;
	state.insert(u"sources"_q, list); ensureSelection(state);
	if (!save(state)) { status(u"storage_failed"_q); return; }
	if (before != selected() && (active() || _starting)) {
		disable(false); if (!selectedNode().isEmpty()) launch(true);
	}
	status(u"removed"_q); scheduleRefresh();
}

void Manager::saveOverride(const QString &key, const QJsonObject &value) {
	auto state = _state;
	auto list = sources();
	for (auto i = 0; i < list.size(); ++i) {
		auto source = list[i].toObject();
		for (const auto &entry : source.value(u"nodes"_q).toArray()) {
			const auto id = entry.toObject().value(u"id"_q).toString();
			if (source.value(u"id"_q).toString() + u":"_q + id != key) continue;
			auto overrides = source.value(u"overrides"_q).toObject();
			if (value.isEmpty()) overrides.remove(id); else overrides.insert(id, value);
			source.insert(u"overrides"_q, overrides); list[i] = source;
			state.insert(u"sources"_q, list);
			if (!save(state)) { status(u"storage_failed"_q); return; }
			_delays.remove(key);
			const auto restart = selected() == key && (active() || _starting);
			status(u"edited"_q);
			if (restart) { disable(false); launch(true); }
			return;
		}
	}
	status(u"edit_failed"_q);
}

void Manager::edit(const QString &key, QString text) {
	if (busy() || node(key).isEmpty()) { status(u"busy"_q); return; }
	if (text.toUtf8().size() > kMaxSubscriptionBytes) { status(u"edit_failed"_q); return; }
	const auto projected = ParseNodes(QJsonDocument::fromJson(text.toUtf8()).object());
	if (!projected || projected->size() != 1) { status(u"edit_failed"_q); return; }
	auto outbound = projected->first().toObject().value(u"outbound"_q).toObject();
	outbound.insert(u"tag"_q, projected->first().toObject().value(u"name"_q));
	_updating = true;
	const auto generation = ++_updateEpoch;
	status(u"updating"_q);
	work([=] {
		const auto result = ParseNodes(Invoke(u"convertShareLinksToXrayJson"_q, {
			{ u"text"_q, QString::fromUtf8(QJsonDocument(QJsonObject{ { u"outbounds"_q, QJsonArray{ outbound } } }).toJson(QJsonDocument::Compact)) },
		}));
		crl::on_main(this, [=] {
			if (generation != _updateEpoch) return;
			_updating = false;
			if (!result || result->size() != 1) { status(u"edit_failed"_q); return; }
			saveOverride(key, result->first().toObject());
		});
	});
}

void Manager::resetEdit(const QString &key) {
	if (busy()) { status(u"busy"_q); return; }
	saveOverride(key, {});
}

std::optional<int> Manager::delay(const QString &key) const {
	const auto i = _delays.constFind(key);
	return i == _delays.cend() ? std::nullopt : std::make_optional(i.value());
}

void Manager::checkNodes(const QString &key) {
	if (busy()) { status(u"busy"_q); return; }
	auto configs = QJsonArray();
	auto keys = QStringList();
	for (const auto &item : sources()) {
		const auto source = item.toObject();
		for (const auto &entry : source.value(u"nodes"_q).toArray()) {
			const auto current = source.value(u"id"_q).toString() + u":"_q + entry.toObject().value(u"id"_q).toString();
			if (!key.isEmpty() && key != current) continue;
			const auto effective = EffectiveNode(source, entry.toObject());
			configs.push_back(QJsonObject{ { u"xrayJson"_q, QString::fromUtf8(QJsonDocument(QJsonObject{
				{ u"log"_q, QJsonObject{ { u"loglevel"_q, u"none"_q } } },
				{ u"outbounds"_q, QJsonArray{ effective.value(u"outbound"_q) } },
			}).toJson(QJsonDocument::Compact)) } });
			keys.push_back(current); _delays.insert(current, -3);
		}
	}
	if (keys.isEmpty()) { status(u"no_nodes"_q); return; }
	auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kProxySubscription);
	policy.enabled = policy.selected = policy.explicitOptIn = policy.consent = policy.integrityVerified = policy.userAction = true;
	policy.route = "proxy";
	if (NetworkGateway::EvaluateAttempt(policy).decision != Contracts::NetworkDecision::kAllow) {
		for (const auto &key : keys) _delays.remove(key);
		status(u"check_failed"_q); return;
	}
	const auto generation = ++_probeEpoch;
	const auto life = _epoch.load();
	const auto wasActive = active();
	const auto restoreConfig = _runningConfig;
	_testing = true; _autoTimer.stop(); status(u"checking"_q);
	work([=] {
		auto elapsed = QElapsedTimer(); elapsed.start();
		auto accepted = true;
		auto completed = 0;
		const auto paused = wasActive && generation == _probeEpoch && life == _epoch;
		if (paused) accepted = !Invoke(u"stopXray"_q).value(u"failed"_q).toBool();
		for (auto offset = 0; accepted && offset < configs.size(); offset += 5) {
			if (generation != _probeEpoch || life != _epoch || elapsed.elapsed() >= 60000) break;
			auto batch = QJsonArray();
			for (auto i = offset; i < std::min(offset + 5, int(configs.size())); ++i) batch.push_back(configs[i]);
			const auto reply = Invoke(u"pingBatch"_q, {
				{ u"configs"_q, batch }, { u"timeout"_q, 3 }, { u"url"_q, u"https://cp.cloudflare.com/"_q },
			});
			const auto results = reply.value(u"results"_q).toArray();
			accepted = !reply.value(u"failed"_q).toBool() && results.size() == batch.size();
			if (accepted) completed += batch.size();
			crl::on_main(this, [=] {
				if (generation != _probeEpoch || life != _epoch) return;
				for (auto i = 0; i < batch.size(); ++i) {
					const auto result = i < results.size() ? results[i].toObject() : QJsonObject();
					_delays.insert(keys[offset + i], accepted && result.value(u"success"_q).toBool()
						? std::max(0, result.value(u"delay"_q).toInt())
						: result.value(u"delay"_q).toInt() == 11000 ? -2 : -1);
				}
				Events.fire({});
			});
		}
		auto resumed = true;
		if (paused && life == _epoch) {
			resumed = !Invoke(u"runXray"_q, { { u"xrayJson"_q,
				QString::fromUtf8(QJsonDocument(restoreConfig).toJson(QJsonDocument::Compact)) } }).value(u"failed"_q).toBool();
		}
		crl::on_main(this, [=] {
			_testing = false;
			for (const auto &key : keys) if (_delays.value(key) == -3) _delays.remove(key);
			const auto pending = std::exchange(_pendingLaunch, 0);
			if (life == _epoch && !resumed) { disable(false); status(u"start_failed"_q); }
			else if (generation == _probeEpoch) status(!accepted ? u"check_failed"_q : completed == keys.size() ? u"checked"_q : u"check_partial"_q);
			if (pending) launch(pending == 1);
			else if (enabled() && !active()) launch(true);
			connectionChanged(); scheduleRefresh(); Events.fire({});
		});
	});
}

} // namespace

bool Supported() {
#ifdef UNIGRAM_XRAY_SUPPORTED
	return true;
#else
	return false;
#endif
}
void Start() { if (Supported() && !Instance) Instance = std::make_unique<Manager>(); }
void Finish() { Instance = nullptr; }
void ConnectionChanged() { if (Instance) Instance->connectionChanged(); }
void ProxyChanged() { if (Instance) Instance->proxyChanged(); }
void SetEnabled(bool value) { if (Instance) Instance->enable(value); }
void SetAutomatic(bool value) { if (Instance) Instance->automatic(value); }
void SetAutoUpdate(bool value) { if (Instance) Instance->autoUpdate(value); }
void SetIntervalHours(int value) { if (Instance) Instance->interval(value); }
void SetAutoDelaySeconds(int value) { if (Instance) Instance->autoDelay(value); }
void SetWebviews(bool value) { if (Instance) Instance->webviews(value); }
void Edit(const QString &key, QString text) { if (Instance) Instance->edit(key, std::move(text)); }
void ResetEdit(const QString &key) { if (Instance) Instance->resetEdit(key); }
QString EditText(const QString &key) {
	if (!Instance) return {};
	const auto node = Instance->node(key);
	if (node.isEmpty()) return {};
	auto outbound = node.value(u"outbound"_q).toObject();
	outbound.insert(u"tag"_q, node.value(u"name"_q));
	return QString::fromUtf8(QJsonDocument(QJsonObject{ { u"outbounds"_q, QJsonArray{ outbound } } }).toJson(QJsonDocument::Indented));
}
void CheckNodes(const QString &key) { if (Instance) Instance->checkNodes(key); }
std::optional<int> Delay(const QString &key) { return Instance ? Instance->delay(key) : std::nullopt; }
bool Checking() { return Instance && Instance->checking(); }
bool Webviews() { return Instance && Instance->webviews(); }
bool WebviewsSupported() {
#ifdef Q_OS_WIN
	return Supported();
#else
	return false;
#endif
}
int AutoDelaySeconds() { return Instance ? Instance->autoDelay() : 15; }
void Add(QString value) { if (Instance) Instance->add(std::move(value)); }
void UpdateSourceUrl(const QString &id, QString value) { if (Instance) Instance->updateUrl(id, std::move(value)); }
void Refresh() { if (Instance) Instance->refresh(); }
void CancelUpdate() { if (Instance) Instance->cancelUpdate(); }
void Remove(const QString &id) { if (Instance) Instance->remove(id); }
void Select(const QString &key) { if (Instance) Instance->select(key); }
bool Enabled() { return Instance && Instance->enabled(); }
bool Automatic() { return Instance && Instance->automatic(); }
bool Active() { return Instance && Instance->active(); }
bool AutoUpdate() { return Instance && Instance->autoUpdate(); }
bool Busy() { return Instance && Instance->busy(); }
int IntervalHours() { return Instance ? Instance->interval() : 12; }
QString Status() { return Instance ? Instance->status() : u"off"_q; }
QString Selected() { return Instance ? Instance->selected() : QString(); }
QJsonArray Sources() {
	auto result = Instance ? Instance->sources() : QJsonArray();
	for (auto i = 0; i < result.size(); ++i) {
		auto source = result[i].toObject();
		auto nodes = source.value(u"nodes"_q).toArray();
		for (auto j = 0; j < nodes.size(); ++j) nodes[j] = EffectiveNode(source, nodes[j].toObject());
		source.insert(u"nodes"_q, nodes); result[i] = source;
	}
	return result;
}
rpl::producer<> Changes() { return Events.events(); }

} // namespace Unigram::Xray
