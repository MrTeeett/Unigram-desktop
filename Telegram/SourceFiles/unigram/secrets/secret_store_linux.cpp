#include "unigram/secrets/secret_store.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QMap>
#include <QtCore/QTimer>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusVariant>

#include <chrono>

// https://specifications.freedesktop.org/secret-service/latest-single/
namespace Unigram::Secrets {
struct LinuxSecret {
	QDBusObjectPath session;
	QByteArray parameters;
	QByteArray value;
	QString type;
};
QDBusArgument &operator<<(QDBusArgument &argument, const LinuxSecret &secret) {
	argument.beginStructure();
	argument << secret.session << secret.parameters << secret.value << secret.type;
	argument.endStructure();
	return argument;
}
const QDBusArgument &operator>>(const QDBusArgument &argument, LinuxSecret &secret) {
	argument.beginStructure();
	argument >> secret.session >> secret.parameters >> secret.value >> secret.type;
	argument.endStructure();
	return argument;
}
} // namespace Unigram::Secrets
Q_DECLARE_METATYPE(Unigram::Secrets::LinuxSecret)
namespace Unigram::Secrets {
namespace {
constexpr auto kService = "org.freedesktop.secrets";
constexpr auto kRoot = "/org/freedesktop/secrets";
constexpr auto kInterface = "org.freedesktop.Secret.Service";
QString Name(Slot slot) {
	switch (slot) {
	case Slot::NagramTranslation: return u"nagram"_q;
	case Slot::Caiyun: return u"caiyun"_q;
	case Slot::DeepL: return u"deepl"_q;
	case Slot::GoogleCloud: return u"google-cloud"_q;
	case Slot::Microsoft: return u"microsoft"_q;
	case Slot::YandexCloud: return u"yandex-cloud"_q;
	case Slot::DeviceProfile: return u"device-profile"_q;
	case Slot::SettingsSync: return u"settings-sync"_q;
	case Slot::BotSettingsSync: return u"bot-settings-sync"_q;
	}
	Unexpected("Unknown Unigram secret slot.");
}
QMap<QString, QString> Attributes(Slot slot, const QString &scope) {
	if (slot == Slot::BotSettingsSync) return { { u"application"_q, u"Unigram"_q }, { u"bot-settings-sync-id"_q, scope } };
	if (slot == Slot::SettingsSync) return { { u"application"_q, u"Unigram"_q }, { u"settings-sync-id"_q, scope } };
	if (slot == Slot::DeviceProfile) {
		return { { u"application"_q, u"Unigram"_q }, { u"profile-key-id"_q, scope } };
	}
	return { { u"application"_q, u"Unigram"_q }, { u"translation-provider"_q, Name(slot) } };
}
QDBusMessage Call(const QString &path, const QString &interface, const QString &method,
		QList<QVariant> arguments = {}) {
	[[maybe_unused]] static const auto registeredAttributes =
		qDBusRegisterMetaType<QMap<QString, QString>>();
	[[maybe_unused]] static const auto registered = qDBusRegisterMetaType<LinuxSecret>();
	[[maybe_unused]] static const auto registeredPaths =
		qDBusRegisterMetaType<QList<QDBusObjectPath>>();
	auto message = QDBusMessage::createMethodCall(QString::fromLatin1(kService), path, interface, method);
	message.setArguments(arguments);
	// Bounded local IPC. A locked/unavailable keyring never overwrites existing keys.
	return QDBusConnection::sessionBus().call(message, QDBus::Block, 1500);
}
QDBusMessage Service(const QString &method, QList<QVariant> arguments = {}) {
	return Call(QString::fromLatin1(kRoot), QString::fromLatin1(kInterface), method, arguments);
}
bool Success(const QDBusMessage &reply, int count) {
	return reply.type() == QDBusMessage::ReplyMessage && reply.arguments().size() >= count;
}
Status ErrorStatus(const QDBusMessage &reply) {
	if (reply.errorName() == u"org.freedesktop.Secret.Error.IsLocked"_q) {
		return Status::Locked;
	}
	return reply.errorName().startsWith(u"org.freedesktop.DBus.Error."_q)
		? Status::Unavailable
		: Status::Failed;
}

class SecretPrompt final : public QObject {
	Q_OBJECT

public:

	[[nodiscard]] Status run(const QDBusObjectPath &path) {
		if (path.path() == u"/"_q) return Status::Success;
		if (path.path().isEmpty()) return Status::Failed;
		auto bus = QDBusConnection::sessionBus();
		if (!bus.connect(QString::fromLatin1(kService), path.path(),
				u"org.freedesktop.Secret.Prompt"_q, u"Completed"_q,
				this, SLOT(completed(bool,QDBusVariant)))) {
			return Status::Unavailable;
		}
		auto timer = QTimer();
		timer.setSingleShot(true);
		QObject::connect(&timer, &QTimer::timeout, &_loop, &QEventLoop::quit);
		QObject::connect(QCoreApplication::instance(),
			&QCoreApplication::aboutToQuit, &_loop, &QEventLoop::quit);
		const auto reply = Call(path.path(), u"org.freedesktop.Secret.Prompt"_q,
			u"Prompt"_q, { QString() });
		if (!Success(reply, 0)) return ErrorStatus(reply);
		if (!_completed) {
			timer.start(std::chrono::minutes(2));
			_loop.exec(QEventLoop::ExcludeUserInputEvents);
		}
		if (!_completed) {
			Call(path.path(), u"org.freedesktop.Secret.Prompt"_q, u"Dismiss"_q);
		}
		return (_completed && !_dismissed) ? Status::Success : Status::Locked;
	}

private Q_SLOTS:
	void completed(bool dismissed, const QDBusVariant &) {
		_completed = true;
		_dismissed = dismissed;
		_loop.quit();
	}

private:
	QEventLoop _loop;
	bool _completed = false;
	bool _dismissed = true;

};

Status CollectionStatus(const QDBusObjectPath &collection) {
	const auto reply = Call(collection.path(), u"org.freedesktop.DBus.Properties"_q,
		u"Get"_q, { u"org.freedesktop.Secret.Collection"_q, u"Locked"_q });
	if (!Success(reply, 1)) return ErrorStatus(reply);
	const auto value = qvariant_cast<QDBusVariant>(reply.arguments()[0]).variant();
	if (value.metaType().id() != QMetaType::Bool) return Status::Failed;
	return value.toBool() ? Status::Locked : Status::Success;
}

class Session {
public:
	Session() {
		const auto reply = Service(u"OpenSession"_q, { u"plain"_q, QVariant::fromValue(QDBusVariant(QString())) });
		if (Success(reply, 2)) path = qvariant_cast<QDBusObjectPath>(reply.arguments()[1]);
	}
	~Session() {
		if (valid()) Call(path.path(), u"org.freedesktop.Secret.Session"_q, u"Close"_q);
	}
	bool valid() const { return !path.path().isEmpty() && path.path() != u"/"_q; }
	QDBusObjectPath path;
};
struct Match { Status status; QDBusObjectPath item; };
Match Find(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return { Status::InvalidValue, {} };
	const auto reply = Service(u"SearchItems"_q, { QVariant::fromValue(Attributes(slot, scope)) });
	if (!Success(reply, 2)) return { ErrorStatus(reply), {} };
	const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments()[0]);
	if (!unlocked.empty()) return { Status::Success, unlocked.front() };
	const auto locked = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments()[1]);
	return { locked.empty() ? Status::Missing : Status::Locked, {} };
}
} // namespace
bool IsAvailable() noexcept { return QDBusConnection::sessionBus().isConnected(); }
Status RequestAccess() {
	auto alias = Service(u"ReadAlias"_q, { u"default"_q });
	if (!Success(alias, 1)) return ErrorStatus(alias);
	auto collection = qvariant_cast<QDBusObjectPath>(alias.arguments()[0]);
	if (collection.path().isEmpty() || collection.path() == u"/"_q) {
		const auto properties = QVariantMap{
			{ u"org.freedesktop.Secret.Collection.Label"_q, u"Unigram"_q },
		};
		const auto created = Service(u"CreateCollection"_q,
			{ properties, u"default"_q });
		if (!Success(created, 2)) return ErrorStatus(created);
		auto prompt = SecretPrompt();
		const auto status = prompt.run(
			qvariant_cast<QDBusObjectPath>(created.arguments()[1]));
		if (status != Status::Success) return status;
		alias = Service(u"ReadAlias"_q, { u"default"_q });
		if (!Success(alias, 1)) return ErrorStatus(alias);
		collection = qvariant_cast<QDBusObjectPath>(alias.arguments()[0]);
		if (collection.path().isEmpty() || collection.path() == u"/"_q) {
			return Status::NotConfigured;
		}
	}
	const auto attributes = QMap<QString, QString>{ { u"application"_q, u"Unigram"_q } };
	const auto found = Service(u"SearchItems"_q, { QVariant::fromValue(attributes) });
	if (!Success(found, 2)) return ErrorStatus(found);
	auto locked = qdbus_cast<QList<QDBusObjectPath>>(found.arguments()[1]);
	locked.push_back(collection);
	const auto unlocked = Service(u"Unlock"_q, { QVariant::fromValue(locked) });
	if (!Success(unlocked, 2)) return ErrorStatus(unlocked);
	auto prompt = SecretPrompt();
	const auto status = prompt.run(
		qvariant_cast<QDBusObjectPath>(unlocked.arguments()[1]));
	if (status != Status::Success) return status;
	const auto check = Service(u"SearchItems"_q, { QVariant::fromValue(attributes) });
	if (!Success(check, 2)) return ErrorStatus(check);
	if (!qdbus_cast<QList<QDBusObjectPath>>(check.arguments()[1]).empty()) {
		return Status::Locked;
	}
	return CollectionStatus(collection);
}
ReadResult Read(Slot slot, const QString &scope) {
	const auto match = Find(slot, scope);
	if (match.status != Status::Success) return { .status = match.status };
	const auto session = Session();
	if (!session.valid()) return { .status = Status::Unavailable };
	const auto reply = Call(match.item.path(), u"org.freedesktop.Secret.Item"_q, u"GetSecret"_q,
		{ QVariant::fromValue(session.path) });
	if (!Success(reply, 1)) return { .status = ErrorStatus(reply) };
	auto secret = qdbus_cast<LinuxSecret>(reply.arguments()[0]);
	if (secret.session != session.path || !secret.parameters.isEmpty() || secret.value.isEmpty()) return { .status = Status::InvalidValue };
	return { .status = Status::Success, .value = Value(std::move(secret.value)) };
}
Status Write(Slot slot, Value value, const QString &scope) {
	if (value.empty() || value.bytes().size() > 64 * 1024) return Status::InvalidValue;
	const auto match = Find(slot, scope);
	if (match.status != Status::Success && match.status != Status::Missing) return match.status;
	const auto session = Session();
	if (!session.valid()) return Status::Unavailable;
	const auto secret = QVariant::fromValue(LinuxSecret{ session.path, {}, value.bytes(), u"application/octet-stream"_q });
	if (match.status == Status::Success) {
		const auto reply = Call(match.item.path(), u"org.freedesktop.Secret.Item"_q, u"SetSecret"_q, { secret });
		return Success(reply, 0) ? Status::Success : ErrorStatus(reply);
	}
	const auto alias = Service(u"ReadAlias"_q, { u"default"_q });
	if (!Success(alias, 1)) return Status::Unavailable;
	const auto collection = qvariant_cast<QDBusObjectPath>(alias.arguments()[0]);
	if (collection.path().isEmpty() || collection.path() == u"/"_q) return Status::NotConfigured;
	const auto collectionStatus = CollectionStatus(collection);
	if (collectionStatus != Status::Success) return collectionStatus;
	const auto properties = QVariantMap{
		{ u"org.freedesktop.Secret.Item.Label"_q, slot == Slot::BotSettingsSync ? u"NX bot settings sync"_q : slot == Slot::DeviceProfile ? u"NX device profile"_q : u"NX translation"_q },
		{ u"org.freedesktop.Secret.Item.Attributes"_q, QVariant::fromValue(Attributes(slot, scope)) },
	};
	const auto reply = Call(collection.path(), u"org.freedesktop.Secret.Collection"_q, u"CreateItem"_q,
		{ properties, secret, true });
	if (!Success(reply, 2)) return ErrorStatus(reply);
	return qvariant_cast<QDBusObjectPath>(reply.arguments()[1]).path() == u"/"_q
		? Status::Success : Status::Locked;
}
Status Remove(Slot slot, const QString &scope) {
	const auto match = Find(slot, scope);
	if (match.status != Status::Success) return match.status;
	const auto reply = Call(match.item.path(), u"org.freedesktop.Secret.Item"_q, u"Delete"_q);
	return Success(reply, 1) && qvariant_cast<QDBusObjectPath>(reply.arguments()[0]).path() == u"/"_q
		? Status::Success : Status::Failed;
}
Status Contains(Slot slot, const QString &scope) { return Find(slot, scope).status; }
} // namespace Unigram::Secrets

#include "secret_store_linux.moc"
