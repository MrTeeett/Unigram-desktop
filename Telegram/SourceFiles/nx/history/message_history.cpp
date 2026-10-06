#include "nx/history/message_history.h"

#include "nx/history/history_archive.h"
#include "nx/settings/chat_settings.h"
#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "storage/details/storage_file_utilities.h"
#include "storage/storage_account.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "crl/crl_queue.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>
#include <atomic>

namespace Nx::History {
namespace {

QString Text(const QString &ru, const QString &en) {
	return Chats::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title(Kind kind) {
	return kind == Kind::Deleted ? Text(u"Удалённые сообщения"_q, u"Deleted messages"_q)
		: kind == Kind::Revision ? Text(u"История изменений"_q, u"Edit history"_q)
		: Text(u"Закладки"_q, u"Bookmarks"_q);
}

struct State {
	QString path;
	MTP::AuthKeyPtr key;
	quint64 owner = 0;
	std::atomic_bool active = true;
	bool loaded = false;
	std::vector<Record> records;

	bool load() {
		if (loaded) return true;
		auto file = QFile(path);
		if (!file.exists()) {
			loaded = true;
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
		return true;
	}

	bool write(std::vector<Record> next, int retention) {
		if (!active || !key || !Prune(next, QDateTime::currentSecsSinceEpoch(), retention, owner)) return false;
		const auto bytes = Serialize(next, owner);
		auto data = Storage::details::EncryptedDescriptor(bytes.size() + 8);
		data.stream << bytes;
		const auto encrypted = Storage::details::PrepareEncrypted(data, key);
		if (encrypted.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath())) return false;
		auto file = QSaveFile(path);
		file.setDirectWriteFallback(false);
		if (!file.open(QIODevice::WriteOnly)) return false;
		file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
		if (file.write(encrypted) != encrypted.size() || !file.commit()) return false;
		records = std::move(next);
		return true;
	}
};

crl::queue &HistoryQueue() {
	static const auto result = new crl::queue();
	return *result;
}

class Engine;
std::map<Main::Session*, Engine*> Engines;

class Engine final {
public:
	explicit Engine(not_null<Main::Session*> session)
	: state(std::make_shared<State>())
	, timer([=] { flush(); }) {
		state->path = QFileInfo(session->local().cachePath()).dir().filePath(u"nx-history.db"_q);
		state->key = session->local().peekLegacyLocalKey();
		state->owner = session->uniqueId();
		Engines[session] = this;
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

	void mutate(Fn<void(std::vector<Record>&)> change, Fn<void(bool)> done = {}) {
		flush();
		const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
		HistoryQueue().async([state = state, retention, change = std::move(change), done = std::move(done)] {
			auto success = false;
			if (state->active && state->load()) {
				auto next = state->records;
				change(next);
				success = state->write(std::move(next), retention);
			}
			if (done) crl::on_main([done, success] { done(success); });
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
		const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
		HistoryQueue().async([state = state, additions = std::move(pending), retention] {
			if (!state->active || !state->load()) return;
			auto next = state->records;
			for (const auto &record : additions) Add(next, record);
			state->write(std::move(next), retention);
		});
		pending.clear();
	}

	std::shared_ptr<State> state;
	std::vector<Record> pending;
	std::map<FullMsgId, QByteArray> live;
	base::Timer timer;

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
	const auto start = words.constData();
	auto from = start;
	auto result = MTPMessage();
	if (!result.read(from, start + words.size()) || from != start + words.size()) return std::nullopt;
	return result;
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

void Observe(not_null<Main::Session*> session, const MTPMessage &message, not_null<HistoryItem*> item) {
	if (!Eligible(item) || message.type() != mtpc_message) return;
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
	if (Chats::Bool(u"EnableSaveDeletedMessages"_q) || Chats::Bool(u"EnableSaveEditedMessages"_q)) {
		engine->observe(std::move(record));
	}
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
	auto loaded = std::vector<Record>();
	for (const auto id : ids) {
		const auto item = peer
			? session->data().message(FullMsgId(peer, MsgId(id.v)))
			: session->data().nonChannelMessage(MsgId(id.v));
		if (!item || !Eligible(item)) continue;
		auto record = Snapshot(item, Kind::Deleted);
		const auto payload = engine->live.find(item->fullId());
		if (payload != engine->live.end()) record.payload = payload->second;
		loaded.push_back(std::move(record));
	}
	engine->mutate([peer, ids, loaded = std::move(loaded)](auto &records) {
		auto additions = loaded;
		for (const auto &record : records) {
			if (record.kind != int(Kind::Observed)
				|| (peer ? record.peer != peer.value : record.channel)
				|| !ranges::any_of(ids, [&](MTPint id) { return id.v == record.message; })) continue;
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
				else controller->showToast(Text(u"Хранилище очищено"_q, u"Storage cleared"_q));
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
		const auto render = [=] {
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
				remove->setClickedCallback(crl::guard(controller, [=] {
					Get(&controller->session())->mutate([record](auto &records) {
						std::erase_if(records, [&](const Record &value) {
							return value.kind == record.kind && SameMessage(value, record) && value.savedAt == record.savedAt
								&& value.payload == record.payload && value.text == record.text;
						});
					}, crl::guard(controller, crl::guard(box, [=](bool success) {
						if (success) { box->closeBox(); Show(controller, peer, kind, message, topic); }
						else Error(controller);
					})));
				}));
			}
		};
		search->changes() | rpl::on_next([=] { *offset = 0; render(); }, box->lifetime());
		box->addButton(rpl::single(Text(u"Ещё"_q, u"More"_q)), [=] { *offset += 50; render(); });
		const auto engine = Get(&controller->session());
		engine->flush();
		const auto retention = Chats::Int(u"MessageHistoryRetention"_q);
		const auto migrated = peer->migrateFrom();
		const auto peerId = peer->id.value;
		const auto mergedId = migrated ? migrated->id.value : quint64(0);
		const auto done = crl::guard(controller, crl::guard(box, [=](std::vector<Record> records, bool success) {
			if (!success) { Error(controller); return; }
			*loaded = std::move(records);
			render();
		}));
		HistoryQueue().async([state = engine->state, done, peerId, mergedId, retention, kind, message, topic] {
			auto result = std::vector<Record>();
			auto success = state->active && state->load();
			if (success) {
				auto next = state->records;
				success = Prune(next, QDateTime::currentSecsSinceEpoch(), retention, state->owner);
				if (success && next.size() != state->records.size()) success = state->write(std::move(next), retention);
			}
			if (success) {
				for (auto i = state->records.rbegin(); i != state->records.rend(); ++i) {
					if (i->kind == int(kind) && (i->peer == peerId || i->peer == mergedId)
						&& (!message || i->message == message.bare) && (!topic || i->topic == topic.bare)) result.push_back(*i);
				}
			}
			crl::on_main([done, result = std::move(result), success]() mutable { done(std::move(result), success); });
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

} // namespace Nx::History
