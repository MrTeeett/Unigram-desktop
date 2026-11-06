#include "unigram/settings/quick_replies_box.h"

#include "data/data_peer.h"
#include "history/history.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "main/session/session_show.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/widgets/popup_menu.h"
#include "ui/wrap/vertical_layout.h"

#include <QtCore/QPointer>
#include <QtWidgets/QTextEdit>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Unigram::Premium {
namespace {

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title() {
	return Label(u"Локальные быстрые ответы"_q, u"Local quick replies"_q);
}

QString Text(std::string_view value) {
	return QString::fromUtf8(value.data(), value.size());
}

void EditReply(std::shared_ptr<Main::SessionShow> show, int slot) {
	const auto session = base::make_weak(&show->session());
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		const auto owner = session.get();
		if (!owner) { box->closeBox(); return; }
		box->setTitle(Label(u"Шаблон "_q, u"Template "_q) + QString::number(slot));
		box->setWidth(st::boxWideWidth);
		const auto reply = QuickReply(owner, slot);
		const auto name = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			Ui::InputField::Mode::SingleLine,
			rpl::single(Label(u"Название"_q, u"Title"_q)),
			Text(reply.title)));
		const auto text = box->addRow(object_ptr<Ui::InputField>(
			box,
			st::defaultInputField,
			Ui::InputField::Mode::MultiLine,
			rpl::single(Label(u"Текст ответа"_q, u"Reply text"_q)),
			Text(reply.text)));
		name->setMaxLength(128);
		text->setMaxLength(Replies::kMaxBytes);
		text->setMinHeight(st::defaultInputField.heightMin * 4);
		text->setMaxHeight(st::defaultInputField.heightMin * 7);
		box->setFocusCallback([=] { name->setFocusFast(); });
		box->addButton(tr::lng_settings_save(), [=] {
			const auto owner = session.get();
			if (!owner) { box->closeBox(); return; }
			const auto changed = Replies::Reply{
				name->getLastText().trimmed().toUtf8().toStdString(),
				text->getLastText().toUtf8().toStdString(),
			};
			if (!Replies::Parse(changed.serialize())) {
				text->showError();
				box->showToast(Label(
					u"Заполните название и текст. Шаблон должен помещаться в 4 КБ; название — в 128 байт."_q,
					u"Enter a title and text. The template must fit in 4 KB; the title in 128 bytes."_q));
			} else if (SetReply(owner, slot, changed)) {
				box->closeBox();
			} else {
				box->showToast(Label(u"Не удалось сохранить шаблон"_q, u"Could not save the template"_q));
			}
		});
		box->addLeftButton(tr::lng_recent_clear(), [=] {
			const auto owner = session.get();
			if (!owner) { box->closeBox(); return; }
			if (SetReply(owner, slot, Replies::Reply())) box->closeBox();
			else box->showToast(Label(u"Не удалось очистить шаблон"_q, u"Could not clear the template"_q));
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void PickReply(std::shared_ptr<Main::SessionShow> show, Fn<void(QString)> insert) {
	const auto session = base::make_weak(&show->session());
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		const auto owner = session.get();
		if (!owner) { box->closeBox(); return; }
		box->setTitle(Title());
		box->setWidth(st::boxWideWidth);
		auto count = 0;
		for (auto slot = 1; slot <= Replies::kSlots; ++slot) {
			const auto reply = QuickReply(owner, slot);
			if (reply.empty()) continue;
			++count;
			const auto row = box->verticalLayout()->add(object_ptr<Settings::SettingsRow>(
				box->verticalLayout(),
				rpl::single(QString::number(slot) + u". "_q + Text(reply.title))));
			row->addClickHandler([=] {
				if (const auto owner = session.get()) {
					if (Get(owner).enabled) insert(Text(reply.text));
				}
				box->closeBox();
			});
		}
		if (!count) box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Label(u"Добавьте первый шаблон."_q, u"Add your first template."_q),
			st::boxLabel));
		box->addLeftButton(rpl::single(Label(u"Изменить шаблоны"_q, u"Edit templates"_q)), [=] {
			box->closeBox();
			if (session.get()) ShowQuickReplies(show);
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

} // namespace

void ShowQuickReplies(std::shared_ptr<Main::SessionShow> show) {
	const auto session = base::make_weak(&show->session());
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		if (!session.get()) { box->closeBox(); return; }
		box->setTitle(Title());
		box->setWidth(st::boxWideWidth);
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Label(
				u"32 шаблона. Выберите быстрый ответ в меню поля ввода, проверьте текст и отправьте обычной кнопкой. Синхронизация шаблонов выбирается в настройках переноса."_q,
				u"32 templates. Choose a quick reply in the input field menu, review it and send with the normal button. Select template sync in settings transfer."_q),
			st::boxLabel));
		for (auto slot = 1; slot <= Replies::kSlots; ++slot) {
			const auto read = [=] {
				const auto owner = session.get();
				const auto reply = owner ? QuickReply(owner, slot) : Replies::Reply();
				return reply.empty() ? Label(u"Добавить"_q, u"Add"_q) : Text(reply.title);
			};
			const auto row = box->verticalLayout()->add(object_ptr<Settings::SettingsRow>(
				box->verticalLayout(),
				rpl::single(Label(u"Шаблон "_q, u"Template "_q) + QString::number(slot)),
				rpl::producer<QString>(),
				rpl::single(read()) | rpl::then(Changes() | rpl::map(read))));
			row->addClickHandler([=] { if (session.get()) EditReply(show, slot); });
		}
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void AddInputQuickReplyAction(
		not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show,
		not_null<Ui::InputField*> field,
		Fn<History*()> history) {
	const auto current = history();
	if (!current || !Get(&current->session()).enabled || !field->isEnabled()
		|| field->rawTextEdit()->isReadOnly()) return;
	const auto peer = current->peer->id;
	const auto account = SettingsTransfer::Account(&current->session());
	const auto session = base::make_weak(&current->session());
	const auto weak = QPointer<Ui::InputField>(field);
	menu->addAction(Label(u"Быстрый ответ"_q, u"Quick reply"_q), [=] {
		if (!weak || !session.get()) return;
		const auto active = history();
		if (!active || active->peer->id != peer
			|| !SettingsTransfer::Account(&active->session()).matches(account)) return;
		const auto snapshot = field->getTextWithTags();
		PickReply(show, [=](QString text) {
			if (!weak || !field->isEnabled() || field->rawTextEdit()->isReadOnly()
				|| field->getTextWithTags() != snapshot) return;
			const auto current = history();
			if (!current || current->peer->id != peer
				|| !SettingsTransfer::Account(&current->session()).matches(account)) return;
			field->insertTag(text);
			field->setFocus();
		});
	}, &st::menuIconCopy);
}

void InstallQuickReplies(
		std::shared_ptr<Main::SessionShow> show,
		not_null<Ui::InputField*> field,
		Fn<History*()> history) {
	field->addContextMenuHook([=](Ui::InputField::ContextMenuRequest request) {
		request.customizePopupMenu([=](not_null<Ui::PopupMenu*> menu) {
			AddInputQuickReplyAction(menu, show, field, history);
		});
	});
}

} // namespace Unigram::Premium
