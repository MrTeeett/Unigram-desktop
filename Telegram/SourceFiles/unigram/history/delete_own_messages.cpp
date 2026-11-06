#include "unigram/history/message_history.h"

#include "apiwrap.h"
#include "base/unixtime.h"
#include "data/data_channel.h"
#include "data/data_chat.h"
#include "lang/lang_keys.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "mtproto/sender.h"
#include "unigram/settings/chat_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"

namespace Unigram::History {
namespace {

QString Text(const QString &ru, const QString &en) {
	return Chats::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

class DeleteJob final {
public:
	DeleteJob(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer,
		MsgId topic,
		not_null<Ui::FlatLabel*> label)
	: _controller(controller)
	, _peer(peer)
	, _topic(topic)
	, _label(label)
	, _api(&controller->session().mtp())
	, _cutoff(base::unixtime::now()) {
	}

	void search() {
		using Flag = MTPmessages_Search::Flag;
		_api.request(MTPmessages_Search(
			MTP_flags(Flag::f_from_id | (_topic ? Flag::f_top_msg_id : Flag())),
			_peer->input(),
			MTP_string(QString()),
			_controller->session().user()->input(),
			MTP_inputPeerEmpty(),
			MTP_vector<MTPReaction>(),
			MTP_int(_topic.bare),
			MTP_inputMessagesFilterEmpty(),
			MTP_int(0),
			MTP_int(_cutoff),
			MTP_int(_offset),
			MTP_int(0),
			MTP_int(100),
			MTP_int(0),
			MTP_int(0),
			MTP_long(0)
		)).done(crl::guard(_controller, [=](const MTPmessages_Messages &result) {
			result.match([&](const MTPDmessages_messagesNotModified &) {
				finish(true);
			}, [&](const auto &data) {
				auto &session = _controller->session();
				session.data().processUsers(data.vusers());
				session.data().processChats(data.vchats());
				if (data.vmessages().v.empty()) {
					if (const auto migrated = _peer->migrateFrom()) {
						_peer = migrated;
						_offset = 0;
						_topic = MsgId();
						search();
					} else finish(true);
					return;
				}
				auto ids = QVector<MTPint>();
				auto next = std::numeric_limits<int>::max();
				for (const auto &value : data.vmessages().v) {
					if (value.type() != mtpc_message) continue;
					const auto &message = value.c_message();
					next = std::min(next, int(message.vid().v));
					const auto from = message.vfrom_id();
					if (message.vid().v <= 0 || !from || !message.is_out() || message.is_post()
						|| peerFromMTP(*from) != session.userPeerId() || message.vdate().v >= _cutoff
						|| peerFromMTP(message.vpeer_id()) != _peer->id) continue;
					if (!ranges::any_of(ids, [&](MTPint id) { return id.v == message.vid().v; })) {
						ids.push_back(message.vid());
					}
				}
				if (next <= 0 || next == std::numeric_limits<int>::max() || (_offset && next >= _offset)) {
					finish(false);
					return;
				}
				_offset = next;
				if (ids.empty()) search();
				else remove(std::move(ids));
			});
		})).fail(crl::guard(_controller, [=](const MTP::Error &) {
			finish(false);
		})).handleFloodErrors().send();
	}

private:
	void remove(QVector<MTPint> ids) {
		const auto done = crl::guard(_controller, [=](const MTPmessages_AffectedMessages &result) {
			_controller->session().api().applyAffectedMessages(_peer, result);
			_controller->session().data().processMessagesDeleted(_peer->id, ids);
			_deleted += ids.size();
			_label->setText(Text(u"Удалено: "_q, u"Deleted: "_q) + QString::number(_deleted));
			search();
		});
		const auto fail = crl::guard(_controller, [=](const MTP::Error &) { finish(false); });
		if (const auto channel = _peer->asChannel()) {
			_api.request(MTPchannels_DeleteMessages(channel->inputChannel(), MTP_vector<MTPint>(ids)))
				.done(done).fail(fail).handleFloodErrors().send();
		} else {
			_api.request(MTPmessages_DeleteMessages(MTP_flags(MTPmessages_DeleteMessages::Flag::f_revoke),
				MTP_vector<MTPint>(ids))).done(done).fail(fail).handleFloodErrors().send();
		}
	}

	void finish(bool success) {
		_label->setText(Text(u"Удалено: "_q, u"Deleted: "_q) + QString::number(_deleted)
			+ (success ? QString() : Text(u". Операция остановлена из-за ошибки сервера. Можно повторить позже."_q,
				u". The operation stopped after a server error. You can retry later."_q)));
	}

	not_null<Window::SessionController*> _controller;
	not_null<PeerData*> _peer;
	MsgId _topic;
	not_null<Ui::FlatLabel*> _label;
	MTP::Sender _api;
	TimeId _cutoff = 0;
	int _offset = 0;
	int _deleted = 0;

};

} // namespace

void DeleteOwn(not_null<Window::SessionController*> controller, not_null<PeerData*> peer, MsgId topic) {
	if (!peer->isChat() && !peer->isMegagroup()) return;
	controller->show(Ui::MakeConfirmBox({
		.text = rpl::single(Text(u"Удалить ваши сообщения в этом чате для всех участников? Сообщения от имени каналов не затрагиваются. Удаление нельзя отменить."_q,
			u"Delete your messages in this chat for everyone? Messages sent as channels are excluded. This cannot be undone."_q)),
		.confirmed = crl::guard(controller, [=](Fn<void()> close) {
			close();
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				box->setTitle(Text(u"Удаление своих сообщений"_q, u"Deleting my messages"_q));
				const auto label = box->addRow(object_ptr<Ui::FlatLabel>(box,
					tr::lng_contacts_loading(tr::now), st::boxLabel));
				box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
				const auto job = box->lifetime().make_state<DeleteJob>(controller, peer, topic, label);
				job->search();
			}));
		}),
		.confirmText = tr::lng_box_delete(),
		.confirmStyle = &st::attentionBoxButton,
	}));
}

} // namespace Unigram::History
