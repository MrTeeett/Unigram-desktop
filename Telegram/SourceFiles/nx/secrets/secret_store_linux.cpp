#include "nx/secrets/secret_store.h"
#include <QtCore/QMap>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusMessage>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusVariant>

// https://specifications.freedesktop.org/secret-service/latest-single/
namespace Nx::Secrets {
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
} // namespace Nx::Secrets
Q_DECLARE_METATYPE(Nx::Secrets::LinuxSecret)
namespace Nx::Secrets {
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
	}
	Unexpected("Unknown NX secret slot.");
}
QMap<QString, QString> Attributes(Slot slot, const QString &scope) {
	if (slot == Slot::DeviceProfile) {
		return { { u"application"_q, u"NX"_q }, { u"profile-key-id"_q, scope } };
	}
	return { { u"application"_q, u"NX"_q }, { u"translation-provider"_q, Name(slot) } };
}
QDBusMessage Call(const QString &path, const QString &interface, const QString &method,
		QList<QVariant> arguments = {}) {
	[[maybe_unused]] static const auto registeredAttributes =
		qDBusRegisterMetaType<QMap<QString, QString>>();
	[[maybe_unused]] static const auto registered = qDBusRegisterMetaType<LinuxSecret>();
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
	if (!Success(reply, 2)) return { Status::Unavailable, {} };
	const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments()[0]);
	if (!unlocked.empty()) return { Status::Success, unlocked.front() };
	const auto locked = qdbus_cast<QList<QDBusObjectPath>>(reply.arguments()[1]);
	return { locked.empty() ? Status::Missing : Status::Unavailable, {} };
}
} // namespace
bool IsAvailable() noexcept { return QDBusConnection::sessionBus().isConnected(); }
ReadResult Read(Slot slot, const QString &scope) {
	const auto match = Find(slot, scope);
	if (match.status != Status::Success) return { .status = match.status };
	const auto session = Session();
	if (!session.valid()) return { .status = Status::Unavailable };
	const auto reply = Call(match.item.path(), u"org.freedesktop.Secret.Item"_q, u"GetSecret"_q,
		{ QVariant::fromValue(session.path) });
	if (!Success(reply, 1)) return { .status = Status::Failed };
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
		return Success(reply, 0) ? Status::Success : Status::Failed;
	}
	const auto alias = Service(u"ReadAlias"_q, { u"default"_q });
	if (!Success(alias, 1)) return Status::Unavailable;
	const auto collection = qvariant_cast<QDBusObjectPath>(alias.arguments()[0]);
	if (collection.path().isEmpty() || collection.path() == u"/"_q) return Status::Unavailable;
	const auto properties = QVariantMap{
		{ u"org.freedesktop.Secret.Item.Label"_q, slot == Slot::DeviceProfile ? u"NX device profile"_q : u"NX translation"_q },
		{ u"org.freedesktop.Secret.Item.Attributes"_q, QVariant::fromValue(Attributes(slot, scope)) },
	};
	const auto reply = Call(collection.path(), u"org.freedesktop.Secret.Collection"_q, u"CreateItem"_q,
		{ properties, secret, true });
	if (!Success(reply, 2)) return Status::Failed;
	return qvariant_cast<QDBusObjectPath>(reply.arguments()[1]).path() == u"/"_q
		? Status::Success : Status::Unavailable;
}
Status Remove(Slot slot, const QString &scope) {
	const auto match = Find(slot, scope);
	if (match.status != Status::Success) return match.status;
	const auto reply = Call(match.item.path(), u"org.freedesktop.Secret.Item"_q, u"Delete"_q);
	return Success(reply, 1) && qvariant_cast<QDBusObjectPath>(reply.arguments()[0]).path() == u"/"_q
		? Status::Success : Status::Failed;
}
Status Contains(Slot slot, const QString &scope) { return Find(slot, scope).status; }
} // namespace Nx::Secrets
