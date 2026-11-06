#include "unigram/settings/chat_formatting.h"

#include "unigram/settings/chat_settings.h"
#include "unigram/translation/input_translation.h"
#include "chat_helpers/message_field.h"
#include "data/data_session.h"
#include "data/data_user.h"
#include "main/main_session.h"
#include "lang/lang_keys.h"
#include "ui/layers/generic_box.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/integration.h"
#include "styles/style_layers.h"

#include <QtWidgets/QMenu>
#include <QtGui/QTextCursor>

namespace Unigram::Chats {
namespace {

const auto Names = QStringList{
	u"translate"_q, u"bold"_q, u"italic"_q, u"mono"_q, u"code"_q,
	u"strike"_q, u"underline"_q, u"quote"_q, u"spoiler"_q,
	u"link"_q, u"mention"_q, u"date"_q, u"regular"_q,
};
const auto Keys = QStringList{
	u"TextTranslate"_q, u"TextBold"_q, u"TextItalic"_q,
	u"TextMonospace"_q, u"TextMonoCode"_q, u"TextStrikethrough"_q,
	u"TextUnderline"_q, u"TextQuote"_q, u"TextSpoiler"_q,
	u"TextLink"_q, u"TextCreateMention"_q, u"TextCreateDate"_q,
	u"TextRegular"_q,
};

void AddCode(not_null<Ui::InputField*> field, std::shared_ptr<Ui::Show> show) {
	const auto snapshot = field->getTextWithTags();
	const auto cursor = field->textCursor();
	const auto range = field->selectionEditMarkdownTagRange(
		{ cursor.selectionStart(), cursor.selectionEnd() }, Ui::InputField::kTagPre);
	const auto text = field->getTextWithTagsPart(range.from, range.till).text;
	DefaultEditLanguageCallback(show)(QString(), crl::guard(field, [=](QString language) {
		if (field->getTextWithTags() == snapshot) {
			field->commitMarkdownTagEdit(range, Ui::InputField::kTagPre + language, text);
		}
	}));
}

void AddMention(not_null<Ui::InputField*> field, std::shared_ptr<Ui::Show> show,
		not_null<Main::Session*> session) {
	const auto snapshot = field->getTextWithTags();
	const auto cursor = field->textCursor();
	const auto range = Ui::InputFieldTextRange{ cursor.selectionStart(), cursor.selectionEnd() };
	const auto selected = field->getTextWithTagsPart(range.from, range.till).text;
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(FormattingTitle(u"mention"_q));
		const auto input = box->addRow(object_ptr<Ui::InputField>(box, st::defaultInputField,
			Ui::InputField::Mode::SingleLine, rpl::single(u"User ID"_q)));
		input->setMaxLength(20);
		box->setFocusCallback([=] { input->setFocusFast(); });
		const auto save = crl::guard(field, crl::guard(session, [=] {
			const auto id = input->getLastText().trimmed().toULongLong();
			const auto user = id ? session->data().userLoaded(UserId(id)) : nullptr;
			if (!user || field->getTextWithTags() != snapshot) {
				input->showError();
				return;
			}
			const auto data = TextUtilities::MentionNameDataFromFields({
				.selfId = session->userId().bare, .userId = id, .accessHash = user->accessHash(),
			});
			const auto tags = TextUtilities::ConvertEntitiesToTextTags({
				EntityInText(EntityType::MentionName, 0, selected.size(), data),
			});
			if (!tags.empty()) field->commitMarkdownTagEdit(range, tags.front().id, selected);
			box->closeBox();
		}));
		box->addButton(tr::lng_settings_save(), save);
		input->submits() | rpl::on_next(save, input->lifetime());
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void CustomizeFormatting(not_null<QMenu*> menu, not_null<Ui::InputField*> field,
		std::shared_ptr<Ui::Show> show, not_null<Main::Session*> session) {
	auto &ui = Ui::Integration::Instance();
	const auto phrases = std::vector<std::pair<QString, QString>>{
		{ ui.phraseFormattingBold(), u"bold"_q },
		{ ui.phraseFormattingItalic(), u"italic"_q },
		{ ui.phraseFormattingUnderline(), u"underline"_q },
		{ ui.phraseFormattingStrikeOut(), u"strike"_q },
		{ ui.phraseFormattingBlockquote(), u"quote"_q },
		{ ui.phraseFormattingMonospace(), u"mono"_q },
		{ ui.phraseFormattingSpoiler(), u"spoiler"_q },
		{ ui.phraseFormattingLinkCreate(), u"link"_q },
		{ ui.phraseFormattingLinkEdit(), u"link"_q },
		{ ui.phraseFormattingDate(), u"date"_q },
		{ ui.phraseFormattingClear(), u"regular"_q },
	};
	for (const auto parent : menu->actions()) {
		const auto submenu = parent->menu();
		if (!submenu || parent->text() != ui.phraseFormattingTitle()) {
			continue;
		}
		auto actions = QMap<QString, QAction*>();
		for (const auto action : submenu->actions()) {
			if (action->isSeparator()) {
				submenu->removeAction(action);
				continue;
			}
			const auto title = action->text().section('\t', 0, 0);
			for (const auto &[phrase, name] : phrases) {
				if (title == phrase) {
					actions.insert(name, action);
					submenu->removeAction(action);
					break;
				}
			}
		}
		const auto add = [&](const QString &name, Fn<void()> callback) {
			const auto action = new QAction(FormattingTitle(name), submenu);
			QObject::connect(action, &QAction::triggered, field, crl::guard(field, std::move(callback)));
			actions.insert(name, action);
		};
		if (show && field->textCursor().hasSelection()) {
			if (actions.contains(u"mono"_q)) add(u"code"_q, [=] { AddCode(field, show); });
			if (actions.contains(u"link"_q)) add(u"mention"_q, [=] { AddMention(field, show, session); });
			if (Translation::CanTranslateSelection(field)) {
				add(u"translate"_q, [=] { Translation::TranslateSelection(field); });
			}
		}
		for (const auto &name : FormattingOrder()) {
			const auto action = actions.value(name);
			if (action && Bool(Keys[Names.indexOf(name)])) {
				submenu->addAction(action);
			}
		}
		parent->setVisible(!submenu->actions().empty());
	}
}

} // namespace

QStringList FormattingOrder() {
	auto result = QStringList();
	for (const auto &name : Get(u"TextStyleOrder"_q).toString().split(',')) {
		if (Names.contains(name) && !result.contains(name)) {
			result.push_back(name);
		}
	}
	for (const auto &name : Names) {
		if (!result.contains(name)) {
			result.push_back(name);
		}
	}
	return result;
}

QString FormattingTitle(const QString &name) {
	const auto index = Names.indexOf(name);
	return index < 0
		? QString()
		: Localized(Metadata(Keys[index])[u"title"_q].toObject());
}

void SetupFormatting(not_null<Ui::InputField*> field,
		std::shared_ptr<Ui::Show> show, not_null<Main::Session*> session) {
	field->addContextMenuHook([=](Ui::InputField::ContextMenuRequest request) {
		CustomizeFormatting(request.menu, field, show, session);
	});
}

} // namespace Unigram::Chats
