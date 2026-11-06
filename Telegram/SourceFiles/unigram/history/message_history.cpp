#include "unigram/history/message_history.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "crl/crl_on_main.h"
#include "crl/crl_queue.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_groups.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "unigram/history/history_archive.h"
#include "unigram/settings/chat_settings.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <atomic>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Unigram::History {
namespace {

QString Text(const QString &ru, const QString &en) {
	return Chats::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title(Kind kind) {
	return kind == Kind::Deleted ? Text(u"Удалённые сообщения"_q, u"Deleted messages"_q)
		: kind == Kind::Revision ? Text(u"История изменений"_q, u"Edit history"_q)
		: Text(u"Закладки"_q, u"Bookmarks"_q);
}

int StorageLimit() {
	return Chats::Get(u"MessageHistoryLimitMB"_q).toString().toInt()
		* 1024 * 1024;
}

std::optional<MTPMessage> ReadPayload(const QByteArray &payload);

quint64 NextArchiveRevision() {
	static auto result = quint64(0);
	return ++result;
}

struct State {
	QString path;
	MTP::AuthKeyPtr key;
	quint64 owner = 0;
	std::atomic_bool active = true;
	bool loaded = false;
	quint64 revision = 0;
	std::vector<Record> records;

	bool load() {
		if (loaded) return true;
		auto file = QFile(path);
		if (!file.exists()) {
			loaded = true;
			revision = NextArchiveRevision();
			return true;
		}
		if (file.size() > kMaxBytes + 1024 || !file.open(QIODevice::ReadOnly)) return false;
		auto data = Storage::details::EncryptedDescriptor();
		if (!key || !Storage::details::DecryptLocal(data, file.readAll(), key)) return false;
		auto bytes = QByteArray();
		data.stream >> bytes;
		if (data.stream.status() != QDataStream::Ok || !data.stream.atEnd()
			|| !Deserialize(bytes, owner, records)) return false;
		loaded = true;
		revision = NextArchiveRevision();
		return true;
	}

	bool write(std::vector<Record> next, int retention, int limitBytes,
			std::shared_ptr<std::atomic_bool> consent = {}) {
		if (!active || (consent && !*consent) || !key || !Prune(next, QDateTime::currentSecsSinceEpoch(), retention, owner, limitBytes)) return false;
		const auto bytes = Serialize(next, owner);
		auto data = Storage::details::EncryptedDescriptor(bytes.size() + 8);
		data.stream << bytes;
		const auto encrypted = Storage::details::PrepareEncrypted(data, key);
		if (encrypted.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
		auto file = QSaveFile(path);
		file.setDirectWriteFallback(false);
		if (!file.open(QIODevice::WriteOnly)) return false;
		file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
		if (file.write(encrypted) != encrypted.size() || !active || (consent && !*consent)) { file.cancelWriting(); return false; }
		if (!file.commit()) return false;
		records = std::move(next);
		revision = NextArchiveRevision();
		return true;
	}
};

crl::queue &HistoryQueue() {
	static const auto result = new crl::queue();
	return *result;
}

class Engine;
std::map<Main::Session*, Engine*> Engines;
rpl::event_stream<not_null<Main::Session*>> HistoryChanges;

class Engine final {
public:
	explicit Engine(not_null<Main::Session*> session)
	: session(session)
	, state(std::make_shared<State>())
	, timer([=] { flush(); }) {
		state->path = QFileInfo(session->local().cachePath()).dir().filePath(u"nx-history.db"_q);
		state->key = session->local().peekLegacyLocalKey();
		state->owner = session->uniqueId();
		Engines[session] = this;
		Chats::Changes() | rpl::on_next([=] {
			mutate([](auto &) {});
		}, lifetime);
		mutate([](auto &) {});
	}

	~Engine() {
		flush();
		for (auto i = Engines.begin(); i != Engines.end(); ++i) {
			if (i->second == this) {
				Engines.erase(i);
				break;
			}
		}
	}

	void mutate(Fn<void(std::vector<Record>&)> change, Fn<void(bool)> done = {},
			std::shared_ptr<std::atomic_bool> consent = {}) {
		flush();
		refreshAfter = QDateTime::currentSecsSinceEpoch() + 60;
		const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
		const auto limitBytes = StorageLimit();
		const auto update = crl::guard(session, [=](std::vector<Record> records) {
			publish(std::move(records));
		});
		HistoryQueue().async([state = state, retention, limitBytes, update, consent, change = std::move(change), done = std::move(done)] {
			auto success = false;
			auto deleted = std::vector<Record>();
			if (state->active && (!consent || *consent) && state->load()) {
				auto next = state->records;
				change(next);
				success = state->write(std::move(next), retention, limitBytes, consent);
				if (success) {
					for (const auto &record : state->records) {
						if (record.kind == int(Kind::Deleted)) deleted.push_back(record);
					}
				}
			}
			crl::on_main([state, update, done, success, deleted = std::move(deleted)]() mutable {
				if (success && state->active) update(std::move(deleted));
				if (done) done(success && state->active);
			});
		});
	}

	void observe(Record record) {
		Add(pending, std::move(record));
		if (pending.size() >= 100) flush();
		else if (!timer.isActive()) timer.callOnce(300);
	}

	void flush() {
		timer.cancel();
		if (pending.empty()) return;
		auto additions = std::exchange(pending, std::vector<Record>());
		mutate([additions = std::move(additions)](auto &records) {
			for (const auto &record : additions) Add(records, record);
		});
	}

	void publish(std::vector<Record> records) {
		auto next = std::map<FullMsgId, Record>();
		for (auto &record : records) {
			next.emplace(FullMsgId(PeerId(record.peer), MsgId(record.message)), std::move(record));
		}
		const auto changed = next.size() != deleted.size() || std::any_of(next.begin(), next.end(), [&](const auto &entry) {
			const auto previous = deleted.find(entry.first);
			return previous == deleted.end() || previous->second.savedAt != entry.second.savedAt || previous->second.payload != entry.second.payload;
		});
		for (auto i = ghosts.begin(); i != ghosts.end();) {
			if (next.contains(i->first)) {
				++i;
				continue;
			}
			const auto local = i->second;
			if (const auto item = session->data().message(local)) item->destroy();
			originals.erase(local);
			i = ghosts.erase(i);
		}
		deleted = std::move(next);
		std::erase_if(visibleDeleted, [&](const FullMsgId &id) { return !deleted.contains(id); });
		auto histories = std::set<not_null<::History*>>();
		for (const auto &[id, record] : deleted) {
			if (const auto history = session->data().historyLoaded(id.peer)) histories.emplace(history);
		}
		for (const auto &history : histories) {
			RestoreInline(history);
			history->checkLocalMessages();
			session->data().notifyHistoryChangeDelayed(history);
		}
		if (changed) HistoryChanges.fire_copy(session);
	}

	not_null<Main::Session*> session;
	std::shared_ptr<State> state;
	std::map<FullMsgId, Record> deleted;
	std::map<FullMsgId, FullMsgId> ghosts;
	std::map<FullMsgId, FullMsgId> originals;
	std::set<FullMsgId> visibleDeleted;
	std::vector<Record> pending;
	std::map<FullMsgId, QByteArray> live;
	base::Timer timer;
	rpl::lifetime lifetime;
	bool restoring = false;
	qint64 refreshAfter = 0;

};

Engine *Get(not_null<Main::Session*> session) {
	const auto i = Engines.find(session);
	return i == Engines.end() ? session->lifetime().make_state<Engine>(session) : i->second;
}

bool Eligible(not_null<HistoryItem*> item) {
	return item->isRegular() && !item->isSending() && !item->isScheduled()
		&& !item->isEphemeral() && !item->ttlDestroyAt()
		&& (!item->media() || !item->media()->ttlSeconds());
}

Record Snapshot(not_null<HistoryItem*> item, Kind kind) {
	return Record{
		.kind = int(kind),
		.peer = item->history()->peer->id.value,
		.message = int(item->id.bare),
		.topic = int(item->topicRootId().bare),
		.savedAt = QDateTime::currentSecsSinceEpoch(),
		.sentAt = item->date(),
		.channel = item->history()->peer->isChannel(),
		.author = item->from()->name(),
		.text = item->originalText().text,
		.media = item->media() ? item->media()->notificationText().text : QString(),
	};
}

void Error(not_null<Window::SessionController*> controller) {
	controller->showToast(Text(u"Не удалось открыть или записать зашифрованную историю."_q,
		u"Encrypted history could not be read or saved."_q));
}

QByteArray Content(const MTPDmessage &message) {
	auto buffer = mtpBuffer();
	message.vmessage().write(buffer);
	if (const auto media = message.vmedia()) media->write(buffer);
	if (const auto entities = message.ventities()) entities->write(buffer);
	return QByteArray(reinterpret_cast<const char*>(buffer.constData()), buffer.size() * sizeof(mtpPrime));
}

std::optional<MTPMessage> ReadPayload(const QByteArray &payload) {
	if (payload.isEmpty() || payload.size() % sizeof(mtpPrime)) return std::nullopt;
	auto words = QVector<mtpPrime>(payload.size() / sizeof(mtpPrime));
	memcpy(words.data(), payload.constData(), payload.size());
	const auto start = words.data();
	const auto end = start + words.size();
	const mtpPrime *from = start;
	auto result = MTPMessage();
	if (!result.read(from, end)) {
		// Pre-7.4 reply headers have the same fields, without the new quote_rich bit.
		if (from <= start || from >= end
			|| from[-1] != mtpPrime(0x1b97dd66)
			|| (*from & ~mtpPrime(0x3fff))) return std::nullopt;
		start[from - start - 1] = mtpPrime(mtpc_messageReplyHeader);
		from = start;
		result = MTPMessage();
		if (!result.read(from, end)) return std::nullopt;
	}
	if (from != end) return std::nullopt;
	return result;
}

constexpr auto kHistoryPartBytes = 768 * 1024;

bool Portable(const MTPMessage &message) {
	if (message.type() != mtpc_message) return false;
	const auto &data = message.c_message();
	if (data.vid().v <= 0 || data.is_from_scheduled() || data.is_offline()
		|| data.vttl_period().value_or(0) != 0) return false;
	if (const auto media = data.vmedia()) {
		return media->match([](const MTPDmessageMediaPhoto &value) {
			return !value.vttl_seconds();
		}, [](const MTPDmessageMediaDocument &value) {
			return !value.vttl_seconds();
		}, [](const auto &) { return true; });
	}
	return true;
}

QByteArray NetworkPayload(const MTPMessage &message) {
	auto words = mtpBuffer();
	message.write(words);
	return QByteArray(reinterpret_cast<const char*>(words.constData()), words.size() * sizeof(mtpPrime));
}

QJsonObject HistoryPage(quint64 user, bool test, PeerId peer, const QJsonArray &records) {
	return { { u"version"_q, 1 }, { u"user_id"_q, QString::number(user) },
		{ u"test"_q, test }, { u"peer"_q, CanonicalPeer(peer) }, { u"records"_q, records } };
}

void ShowMedia(not_null<Window::SessionController*> controller, const Record &record) {
	const auto message = ReadPayload(record.payload);
	if (!message || message->type() != mtpc_message) return;
	const auto media = message->c_message().vmedia();
	if (!media) return;
	auto &data = controller->session().data();
	const auto context = Window::SessionController::MessageContext{
		.id = FullMsgId(PeerId(record.peer), MsgId(record.message)),
	};
	if (media->type() == mtpc_messageMediaPhoto) {
		if (const auto photo = media->c_messageMediaPhoto().vphoto()) controller->openPhoto(data.processPhoto(*photo), context);
	} else if (media->type() == mtpc_messageMediaDocument) {
		if (const auto document = media->c_messageMediaDocument().vdocument()) controller->openDocument(data.processDocument(*document), true, context);
	}
}

} // namespace

bool IsDeleted(not_null<const HistoryItem*> item) {
	const auto i = Engines.find(&item->history()->session());
	return i != Engines.end() && i->second->originals.contains(item->fullId());
}

MsgId OriginalMessageId(not_null<const HistoryItem*> item) {
	const auto i = Engines.find(&item->history()->session());
	if (i != Engines.end()) {
		const auto original = i->second->originals.find(item->fullId());
		if (original != i->second->originals.end()) return original->second.msg;
	}
	return item->id;
}

void AddContextMenuActions(
		not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller,
		not_null<HistoryItem*> item) {
	if (&item->history()->session() != &controller->session()
		|| !IsDeleted(item)) {
		return;
	}
	const auto engine = Get(&controller->session());
	const auto original = engine->originals.at(item->fullId());
	menu->addAction(
		Text(u"Удалить локальную копию"_q, u"Remove local copy"_q),
		crl::guard(controller, [=] {
			controller->show(Ui::MakeConfirmBox({
				.text = rpl::single(Text(
					u"Удалить сохранённую копию этого сообщения с этого устройства?"_q,
					u"Remove this message's saved copy from this device?"_q)),
				.confirmed = crl::guard(controller, [=](Fn<void()> close) {
					close();
					const auto done = crl::guard(controller, [=](bool success) {
						if (!success) Error(controller);
					});
					engine->mutate([=](auto &records) {
						std::erase_if(records, [&](const Record &record) {
							return record.kind == int(Kind::Deleted)
								&& record.peer == original.peer.value
								&& record.message == original.msg.bare;
							});
					}, crl::guard(&controller->session(), [=](bool success) {
						if (success) engine->live.erase(original);
						done(success);
					}));
				}),
				.confirmText = tr::lng_box_delete(),
				.confirmStyle = &st::attentionBoxButton,
			}));
		}),
		&st::menuIconDelete);
}

void SetStorageLimit(
		not_null<Main::Session*> session,
		QString value,
		Fn<void(bool)> done) {
	auto valid = false;
	const auto limit = value.trimmed().toInt(&valid);
	if (!valid || limit < 1 || limit > 256) {
		done(false);
		return;
	}
	auto states = std::vector<std::shared_ptr<State>>();
	for (const auto &[index, account] : Core::App().domain().accounts()) {
		if (const auto current = account->maybeSession()) {
			const auto engine = Get(current);
			engine->flush();
			states.push_back(engine->state);
		}
	}
	const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
	const auto apply = crl::guard(session, [=](bool success) {
		done(success && Chats::Set(u"MessageHistoryLimitMB"_q, QString::number(limit)));
	});
	HistoryQueue().async([states = std::move(states), retention, limit, apply] {
		auto success = true;
		for (const auto &state : states) {
			if (!state->active || !state->load()) {
				success = false;
				break;
			}
			auto next = state->records;
			if (!Prune(next, QDateTime::currentSecsSinceEpoch(), retention, state->owner, limit * 1024 * 1024)) {
				success = false;
				break;
			}
		}
		crl::on_main([apply, success] { apply(success); });
	});
}

void RestoreInline(not_null<::History*> history) {
	const auto engine = Get(&history->session());
	if (engine->restoring || !engine->state->active) return;
	if (QDateTime::currentSecsSinceEpoch() >= engine->refreshAfter) {
		engine->mutate([](auto &) {});
	}
	engine->restoring = true;
	const auto finish = gsl::finally([&] { engine->restoring = false; });
	for (const auto &[original, record] : engine->deleted) {
		if (original.peer != history->peer->id) continue;
		const auto existing = engine->ghosts.find(original);
		if (existing != engine->ghosts.end()
			&& history->owner().message(existing->second)) continue;
		const auto message = ReadPayload(record.payload);
		if (!message || message->type() != mtpc_message
			|| message->c_message().vid().v != record.message
			|| peerFromMTP(message->c_message().vpeer_id()) != original.peer) continue;
		if (const auto stale = history->owner().message(original)) stale->destroy();
		if (existing != engine->ghosts.end()) engine->originals.erase(existing->second);
		const auto local = FullMsgId(original.peer, history->owner().nextLocalMessageId());
		engine->ghosts[original] = local;
		engine->originals[local] = original;
		const auto item = history->addNewMessage(
			local.msg,
			*message,
			MessageFlag::Local,
			NewMessageType::Existing);
		if (engine->visibleDeleted.erase(original)) history->insertLocalMessage(item);
	}
}

QString CanonicalPeer(PeerId peer) {
	return peerIsUser(peer) ? u"user:"_q + QString::number(peerToUser(peer).bare)
		: peerIsChat(peer) ? u"chat:"_q + QString::number(peerToChat(peer).bare)
		: peerIsChannel(peer) ? u"channel:"_q + QString::number(peerToChannel(peer).bare) : QString();
}

rpl::producer<not_null<Main::Session*>> Changes() { return HistoryChanges.events(); }

bool DisplayDeletedBadge(not_null<const HistoryItem*> item) {
	if (IsDeleted(item)) return true;
	const auto group = item->history()->owner().groups().find(item);
	return group && std::any_of(group->items.begin(), group->items.end(), [](const auto &part) { return IsDeleted(part); });
}

void SyncChats(not_null<Main::Session*> session, Fn<void(std::optional<std::vector<PeerId>>)> done) {
	const auto engine = Get(session);
	engine->flush();
	const auto deliver = crl::guard(session, std::move(done));
	HistoryQueue().async([state = engine->state, deliver] {
		auto result = std::optional<std::vector<PeerId>>();
		if (state->active && state->load()) {
			auto peers = std::set<PeerId>();
			for (const auto &record : state->records) {
				if (record.kind == int(Kind::Deleted)) peers.insert(PeerId(record.peer));
			}
			result.emplace(peers.begin(), peers.end());
		}
		crl::on_main([deliver, result = std::move(result)]() mutable { deliver(std::move(result)); });
	});
}

void ExportChat(not_null<Main::Session*> session, PeerId peer, quint64 knownRevision,
		Fn<void(std::optional<ChatExport>)> done) {
	const auto engine = Get(session);
	engine->flush();
	const auto user = session->userId().bare;
	const auto test = session->isTestMode();
	const auto mode = Chats::Int(u"SaveDeletedMessagesMode"_q);
	const auto enabled = Chats::Bool(u"EnableSaveDeletedMessages"_q);
	const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
	const auto limit = StorageLimit();
	const auto deliver = crl::guard(session, std::move(done));
	HistoryQueue().async([state = engine->state, user, test, peer, enabled, mode, retention, limit, knownRevision, deliver] {
		auto result = std::optional<ChatExport>();
		try {
			if (!state->active || !state->load()) throw std::runtime_error("history unavailable");
			const auto cutoff = QDateTime::currentSecsSinceEpoch() - retention * qint64(86400);
			const auto expired = std::any_of(state->records.begin(), state->records.end(), [&](const Record &record) {
				return record.kind != int(Kind::Bookmark) && record.savedAt < cutoff;
			});
			if (knownRevision == state->revision && !expired) {
				crl::on_main([deliver, revision = state->revision] { deliver(ChatExport{revision, {}}); });
				return;
			}
			auto records = state->records;
			if (!Prune(records, QDateTime::currentSecsSinceEpoch(), retention, state->owner, limit)) throw std::runtime_error("history quota");
			std::sort(records.begin(), records.end(), [](const Record &a, const Record &b) { return a.message < b.message; });
			auto parts = std::vector<QByteArray>();
			auto page = QJsonArray();
			auto size = QJsonDocument(HistoryPage(user, test, peer, page)).toJson(QJsonDocument::Compact).size();
			for (const auto &record : records) {
				if (record.kind != int(Kind::Deleted) || record.peer != peer.value) continue;
				const auto message = ReadPayload(record.payload);
				if (record.payload.isEmpty()) continue;
				if (!message || !Portable(*message)) throw std::runtime_error("invalid history message");
				if (!SaveDeleted(enabled, mode, message->c_message().is_out())) continue;
				const auto payload = NetworkPayload(*message);
				if (payload.size() > kMaxMessageBytes) throw std::runtime_error("history message too large");
				const auto entry = QJsonObject{ { u"id"_q, record.message }, { u"topic"_q, record.topic },
					{ u"saved_at"_q, QString::number(record.savedAt) },
					{ u"payload"_q, QString::fromLatin1(payload.toBase64()) } };
				const auto bytes = QJsonDocument(entry).toJson(QJsonDocument::Compact).size() + 1;
				if (size + bytes > kHistoryPartBytes && !page.isEmpty()) {
					parts.push_back(QJsonDocument(HistoryPage(user, test, peer, page)).toJson(QJsonDocument::Compact));
					page = {}; size = QJsonDocument(HistoryPage(user, test, peer, page)).toJson(QJsonDocument::Compact).size();
				}
				if (size + bytes > kHistoryPartBytes) throw std::runtime_error("history message too large");
				page.push_back(entry); size += bytes;
			}
			parts.push_back(QJsonDocument(HistoryPage(user, test, peer, page)).toJson(QJsonDocument::Compact));
			result = ChatExport{state->revision, std::move(parts)};
		} catch (...) { }
		crl::on_main([deliver, result = std::move(result)]() mutable { deliver(std::move(result)); });
	});
}

void ImportChat(not_null<Main::Session*> session, PeerId peer, QByteArray part,
		std::shared_ptr<std::atomic_bool> allowed, Fn<void(bool)> done) {
	const auto engine = Get(session);
	const auto user = session->userId().bare;
	const auto test = session->isTestMode();
	const auto mode = Chats::Int(u"SaveDeletedMessagesMode"_q);
	const auto enabled = Chats::Bool(u"EnableSaveDeletedMessages"_q);
	if (!*allowed || part.size() > kHistoryPartBytes) { done(false); return; }
	auto error = QJsonParseError();
	const auto root = QJsonDocument::fromJson(part, &error).object();
	if (error.error != QJsonParseError::NoError || root[u"version"_q].toInt() != 1
		|| root[u"user_id"_q].toString() != QString::number(user) || !root[u"test"_q].isBool()
		|| root[u"test"_q].toBool() != test || root[u"peer"_q].toString() != CanonicalPeer(peer)
		|| !root[u"records"_q].isArray() || root[u"records"_q].toArray().size() > kMaxRecords) { done(false); return; }
	auto incoming = std::vector<Record>();
	auto seen = std::set<int>();
	for (const auto &value : root[u"records"_q].toArray()) {
		const auto entry = value.toObject();
		const auto encoded = entry[u"payload"_q].toString().toLatin1();
		const auto payload = QByteArray::fromBase64(encoded, QByteArray::AbortOnBase64DecodingErrors);
		const auto message = ReadPayload(payload);
		auto valid = false;
		const auto savedAt = entry[u"saved_at"_q].toString().toLongLong(&valid);
		if (payload.size() > kMaxMessageBytes || payload.toBase64() != encoded || !message || !Portable(*message)
			|| peerFromMTP(message->c_message().vpeer_id()) != peer || message->c_message().vid().v != entry[u"id"_q].toInt()
			|| !seen.insert(entry[u"id"_q].toInt()).second || !entry[u"topic"_q].isDouble()
			|| (peerIsChannel(peer) && (entry[u"topic"_q].toInteger(-1) < 0 || entry[u"topic"_q].toInteger() > INT_MAX))
			|| !valid || savedAt <= 0 || QString::number(savedAt) != entry[u"saved_at"_q].toString()
			|| savedAt > QDateTime::currentSecsSinceEpoch() + 86400) { done(false); return; }
		if (!SaveDeleted(enabled, mode, message->c_message().is_out())) continue;
		const auto from = message->c_message().vfrom_id();
		const auto author = from ? session->data().peerLoaded(peerFromMTP(*from)) : nullptr;
		incoming.push_back(Record{ .kind = int(Kind::Deleted), .peer = peer.value,
			.message = entry[u"id"_q].toInt(), .topic = peerIsChannel(peer) ? entry[u"topic"_q].toInt() : 0,
			.savedAt = savedAt, .sentAt = message->c_message().vdate().v, .channel = peerIsChannel(peer),
			.author = author ? author->name() : QString(), .text = qs(message->c_message().vmessage()), .payload = payload });
	}
	engine->mutate([allowed, incoming = std::move(incoming)](auto &records) {
		if (!*allowed) return;
		for (const auto &record : incoming) {
			if (std::none_of(records.begin(), records.end(), [&](const Record &existing) {
				return existing.kind == int(Kind::Deleted) && SameMessage(existing, record);
			})) Add(records, record);
		}
		std::stable_sort(records.begin(), records.end(), [](const Record &a, const Record &b) { return a.savedAt < b.savedAt; });
	}, [allowed, done = std::move(done)](bool success) { done(success && *allowed); }, allowed);
}

void Observe(not_null<Main::Session*> session, const MTPMessage &message, not_null<HistoryItem*> item) {
	if (!Eligible(item) || message.type() != mtpc_message) return;
	if (!SaveDeleted(
			Chats::Bool(u"EnableSaveDeletedMessages"_q),
			Chats::Int(u"SaveDeletedMessagesMode"_q),
			item->out())
		&& !Chats::Bool(u"EnableSaveEditedMessages"_q)) {
		return;
	}
	if (const auto ttl = message.c_message().vttl_period()) {
		if (ttl->v != 0) return;
	}
	auto record = Snapshot(item, Kind::Observed);
	auto bytes = mtpBuffer();
	message.write(bytes);
	if (bytes.size() * sizeof(mtpPrime) > kMaxMessageBytes) return;
	record.payload = QByteArray(reinterpret_cast<const char*>(bytes.constData()), bytes.size() * sizeof(mtpPrime));
	const auto engine = Get(session);
	engine->live[item->fullId()] = record.payload;
	auto liveBytes = qint64(0);
	for (const auto &[id, bytes] : engine->live) liveBytes += bytes.size();
	while (!engine->live.empty() && (engine->live.size() > 512 || liveBytes > 8 * 1024 * 1024)) {
		liveBytes -= engine->live.begin()->second.size();
		engine->live.erase(engine->live.begin());
	}
	engine->observe(std::move(record));
}

void Edited(not_null<HistoryItem*> item, const MTPMessage &incoming) {
	if (!Chats::Bool(u"EnableSaveEditedMessages"_q) || !Eligible(item)
		|| incoming.type() != mtpc_message) return;
	const auto &data = incoming.c_message();
	if (!data.vedit_date()) return;
	if (const auto ttl = data.vttl_period()) {
		if (ttl->v != 0) return;
	}
	const auto engine = Get(&item->history()->session());
	auto revision = Snapshot(item, Kind::Revision);
	const auto live = engine->live.find(item->fullId());
	if (live != engine->live.end()) {
		revision.payload = live->second;
		const auto previous = ReadPayload(revision.payload);
		if (previous && previous->type() == mtpc_message
			&& Content(previous->c_message()) == Content(data)) return;
	}
	engine->mutate([revision](auto &records) { Add(records, revision); });
}

void Deleted(not_null<Main::Session*> session, PeerId peer, const QVector<MTPint> &ids) {
	if (!Chats::Bool(u"EnableSaveDeletedMessages"_q)) return;
	const auto engine = Get(session);
	const auto incomingOnly = Chats::Int(u"SaveDeletedMessagesMode"_q) == 1;
	auto loaded = std::vector<Record>();
	for (const auto id : ids) {
		const auto item = peer
			? session->data().message(FullMsgId(peer, MsgId(id.v)))
			: session->data().nonChannelMessage(MsgId(id.v));
		if (!item || !Eligible(item) || (incomingOnly && item->out())) continue;
		if (item->mainView()) engine->visibleDeleted.emplace(item->fullId());
		auto record = Snapshot(item, Kind::Deleted);
		const auto payload = engine->live.find(item->fullId());
		if (payload != engine->live.end()) record.payload = payload->second;
		loaded.push_back(std::move(record));
	}
	engine->mutate([peer, ids, incomingOnly, loaded = std::move(loaded)](auto &records) {
		auto additions = loaded;
		for (const auto &record : records) {
			if (record.kind != int(Kind::Observed)
				|| (peer ? record.peer != peer.value : record.channel)
				|| !ranges::any_of(ids, [&](MTPint id) { return id.v == record.message; })) continue;
			if (incomingOnly) {
				const auto message = ReadPayload(record.payload);
				if (!message || message->type() != mtpc_message || message->c_message().is_out()) continue;
			}
			const auto saved = std::find_if(additions.begin(), additions.end(), [&](const Record &value) {
				return SameMessage(value, record);
			});
			if (saved != additions.end()) {
				if (saved->payload.isEmpty()) saved->payload = record.payload;
				continue;
			}
			auto deleted = record;
			deleted.kind = int(Kind::Deleted);
			deleted.savedAt = QDateTime::currentSecsSinceEpoch();
			additions.push_back(std::move(deleted));
		}
		for (auto &record : additions) Add(records, std::move(record));
		std::erase_if(records, [&](const Record &record) {
			return record.kind == int(Kind::Observed)
				&& (peer ? record.peer == peer.value : !record.channel)
				&& ranges::any_of(ids, [&](MTPint id) { return id.v == record.message; });
		});
	});
}

void Logout(not_null<Main::Session*> session) {
	const auto engine = Get(session);
	engine->state->active = false;
	HistoryQueue().async([state = engine->state] {
		state->records.clear();
		QFile::remove(state->path);
	});
}

void Reset(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeConfirmBox({
		.text = rpl::single(Text(u"Удалить всю локальную историю и закладки текущего аккаунта?"_q,
			u"Delete all local history and bookmarks for this account?"_q)),
		.confirmed = crl::guard(controller, [=](Fn<void()> close) {
			close();
			const auto engine = Get(&controller->session());
			engine->pending.clear();
			engine->timer.cancel();
			const auto done = crl::guard(controller, [=](bool success) {
				if (!success) Error(controller);
				else {
					engine->publish({});
					controller->showToast(Text(u"Хранилище очищено"_q, u"Storage cleared"_q));
				}
			});
			HistoryQueue().async([state = engine->state, done] {
				state->records.clear();
				const auto success = !QFile::exists(state->path) || QFile::remove(state->path);
				state->loaded = success;
				crl::on_main([done, success] { done(success); });
			});
		}),
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

void Bookmark(not_null<Window::SessionController*> controller, not_null<HistoryItem*> item) {
	if (!Eligible(item)) return;
	auto record = Snapshot(item, Kind::Bookmark);
	const auto engine = Get(&controller->session());
	const auto snapshot = engine->live.find(item->fullId());
	if (snapshot != engine->live.end()) record.payload = snapshot->second;
	const auto done = crl::guard(controller, [=](bool success) {
		if (!success) Error(controller);
		else controller->showToast(Text(u"Закладка сохранена на этом устройстве"_q, u"Bookmark saved on this device"_q));
	});
	Get(&controller->session())->mutate([record](auto &records) {
		auto bookmark = record;
		const auto i = std::find_if(records.begin(), records.end(), [&](const Record &previous) {
			return previous.kind == int(Kind::Observed) && SameMessage(previous, record);
		});
		if (bookmark.payload.isEmpty() && i != records.end()) bookmark.payload = i->payload;
		Add(records, std::move(bookmark));
	}, done);
}

void Show(not_null<Window::SessionController*> controller, not_null<PeerData*> peer, Kind kind, MsgId message, MsgId topic) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title(kind));
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		const auto search = box->addRow(object_ptr<Ui::InputField>(box, st::defaultInputField,
			Ui::InputField::Mode::SingleLine, rpl::single(Text(u"Поиск"_q, u"Search"_q))));
		box->addRow(object_ptr<Ui::FlatLabel>(box,
			Text(u"История хранится только на этом устройстве. Файлы медиа не копируются; их доступность зависит от кэша и Telegram."_q,
				u"History is stored only on this device. Media files are not copied; availability depends on the cache and Telegram."_q), st::boxLabel));
		const auto rows = box->addRow(object_ptr<Ui::VerticalLayout>(box));
		rows->add(object_ptr<Ui::FlatLabel>(rows, tr::lng_contacts_loading(tr::now), st::boxLabel));
		const auto loaded = std::make_shared<std::vector<Record>>();
		const auto offset = std::make_shared<int>(0);
		const auto render = box->lifetime().make_state<Fn<void()>>();
		*render = [=] {
			rows->clear();
			const auto query = search->getLastText();
			auto matches = std::vector<Record>();
			for (const auto &record : *loaded) {
				if (query.isEmpty() || record.text.contains(query, Qt::CaseInsensitive)
					|| record.author.contains(query, Qt::CaseInsensitive)) matches.push_back(record);
			}
			if (matches.empty()) {
				rows->add(object_ptr<Ui::FlatLabel>(rows, Text(u"Сохранённых сообщений нет"_q, u"No saved messages"_q), st::boxLabel));
			}
			const auto limit = std::min(int(matches.size()), *offset + 50);
			for (auto i = 0; i < limit; ++i) {
				const auto record = matches[i];
				const auto title = record.author + u" · "_q + QDateTime::fromSecsSinceEpoch(record.sentAt).toString(Qt::ISODate);
				rows->add(object_ptr<Ui::FlatLabel>(rows, title, st::boxLabel));
				const auto label = rows->add(object_ptr<Ui::FlatLabel>(rows,
					record.text + (record.media.isEmpty() ? QString() : u"\n"_q + record.media), st::boxLabel));
				label->setSelectable(true);
				const auto open = rows->add(object_ptr<Ui::LinkButton>(rows,
					Text(u"Открыть чат"_q, u"Open chat"_q), st::defaultLinkButton));
				open->setClickedCallback(crl::guard(controller, [=] {
					controller->showPeerHistory(PeerId(record.peer), Window::SectionShow::Way::Forward,
						kind == Kind::Bookmark ? MsgId(record.message) : ShowAtUnreadMsgId);
				}));
				if (!record.payload.isEmpty() && !record.media.isEmpty()) {
					const auto media = rows->add(object_ptr<Ui::LinkButton>(rows,
						Text(u"Просмотреть медиа"_q, u"View media"_q), st::defaultLinkButton));
					media->setClickedCallback(crl::guard(controller, [=] { ShowMedia(controller, record); }));
				}
				const auto remove = rows->add(object_ptr<Ui::LinkButton>(rows,
					Text(u"Удалить из хранилища"_q, u"Remove from storage"_q), st::defaultLinkButton));
				const auto removeRecord = crl::guard(controller, crl::guard(box, [=] {
					controller->show(Ui::MakeConfirmBox({
						.text = Text(u"Удалить эту запись из хранилища на этом устройстве?"_q,
							u"Remove this record from storage on this device?"_q),
						.confirmed = crl::guard(controller, crl::guard(box, [=](Fn<void()> close) {
							close();
							const auto matches = [=](const Record &value) {
								return value.kind == record.kind && SameMessage(value, record) && value.savedAt == record.savedAt
									&& value.payload == record.payload && value.text == record.text;
							};
							const auto engine = Get(&controller->session());
							const auto done = crl::guard(controller, crl::guard(box, [=](bool success) {
									if (!success) { Error(controller); return; }
									const auto top = box->scrollTop();
									std::erase_if(*loaded, matches); (*render)(); box->scrollToY(top);
								}));
							engine->mutate([=](auto &records) { std::erase_if(records, matches); },
								crl::guard(&controller->session(), [=](bool success) {
									if (success && record.kind == int(Kind::Deleted)) engine->live.erase(FullMsgId{ PeerId(record.peer), MsgId(record.message) });
									done(success);
								}));
						})),
						.confirmText = tr::lng_box_delete(),
						.confirmStyle = &st::attentionBoxButton,
					}));
				}));
				remove->setClickedCallback(removeRecord);
				label->setContextMenuHook([=](Ui::FlatLabel::ContextMenuRequest request) {
					label->fillContextMenu(request);
					request.menu->addAction(Text(u"Удалить из хранилища"_q, u"Remove from storage"_q), removeRecord, &st::menuIconDelete);
				});
			}
		};
		search->changes() | rpl::on_next([=] { *offset = 0; (*render)(); }, box->lifetime());
		box->addButton(rpl::single(Text(u"Ещё"_q, u"More"_q)), [=] { *offset += 50; (*render)(); });
		const auto engine = Get(&controller->session());
		engine->flush();
		const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
		const auto limitBytes = StorageLimit();
		const auto migrated = peer->migrateFrom();
		const auto peerId = peer->id.value;
		const auto mergedId = migrated ? migrated->id.value : quint64(0);
		const auto done = crl::guard(controller, crl::guard(box, [=](std::vector<Record> records, bool success) {
			if (!success) { Error(controller); return; }
			*loaded = std::move(records);
			(*render)();
		}));
		const auto update = crl::guard(&controller->session(), [=](std::vector<Record> records) {
			engine->publish(std::move(records));
		});
		HistoryQueue().async([state = engine->state, done, update, peerId, mergedId, retention, limitBytes, kind, message, topic] {
			auto result = std::vector<Record>();
			auto deleted = std::vector<Record>();
			auto success = state->active && state->load();
			if (success) {
				for (const auto &record : state->records) {
					if (record.kind == int(Kind::Deleted)) deleted.push_back(record);
				}
				auto next = state->records;
				success = Prune(next, QDateTime::currentSecsSinceEpoch(), retention, state->owner, limitBytes);
				if (success && next.size() != state->records.size()) success = state->write(std::move(next), retention, limitBytes);
			}
			if (success) {
				for (auto i = state->records.rbegin(); i != state->records.rend(); ++i) {
					if (i->kind == int(kind) && (i->peer == peerId || i->peer == mergedId)
						&& (!message || i->message == message.bare) && (!topic || i->topic == topic.bare)) result.push_back(*i);
				}
			}
			crl::on_main([state, done, update, deleted = std::move(deleted), result = std::move(result), success]() mutable {
				if (success && state->active) update(std::move(deleted));
				done(std::move(result), success && state->active);
			});
		});
	}));
}

void ClearDeleted(not_null<Window::SessionController*> controller, not_null<PeerData*> peer) {
	controller->show(Ui::MakeConfirmBox({
		.text = rpl::single(Text(u"Очистить локальную историю удалений и правок этого чата? Закладки сохранятся."_q,
			u"Clear this chat's local deletion and edit history? Bookmarks will be kept."_q)),
		.confirmed = crl::guard(controller, [=](Fn<void()> close) {
			close();
			const auto peerId = peer->id.value;
			const auto migrated = peer->migrateFrom();
			const auto mergedId = migrated ? migrated->id.value : quint64(0);
			Get(&controller->session())->mutate([=](auto &records) {
				std::erase_if(records, [&](const Record &record) {
					return (record.peer == peerId || record.peer == mergedId)
						&& (record.kind == int(Kind::Deleted) || record.kind == int(Kind::Revision));
				});
			}, crl::guard(controller, [=](bool success) {
				if (!success) Error(controller);
				else controller->showToast(Text(u"История очищена"_q, u"History cleared"_q));
			}));
		}),
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

} // namespace Unigram::History
