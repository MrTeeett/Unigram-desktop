#include "unigram/translation/input_translation.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/translation/translation_provider.h"
#include "unigram/translation/cloud_translate_provider.h"
#include "boxes/translate_box.h"
#include "main/session/session_show.h"
#include "history/history.h"
#include "data/data_peer.h"
#include "lang/translate_mtproto_provider.h"
#include "lang/translate_provider.h"
#include "main/main_session.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/popup_menu.h"
#include "ui/text/text_utilities.h"
#include "styles/style_menu_icons.h"
#include <QtCore/QPointer>
#include <QtGui/QTextCursor>
#include <map>

namespace Unigram::Translation {
namespace {
std::map<Ui::InputField*, Fn<History*()>> CurrentHistory;
std::map<Ui::InputField*, std::shared_ptr<Main::SessionShow>> CurrentShow;
TextWithEntities Slice(const TextWithEntities &text, int from, int till) {
	from = std::clamp(from, 0, int(text.text.size()));
	till = std::clamp(till, from, int(text.text.size()));
	auto result = TextWithEntities{ .text = text.text.mid(from, till - from) };
	for (const auto &entity : text.entities) {
		const auto start = std::max(from, entity.offset());
		const auto end = std::min(till, entity.offset() + entity.length());
		if (end > start) result.entities.push_back(EntityInText(entity.type(), start - from, end - start, entity.data()));
	}
	return result;
}
void TranslateInput(std::shared_ptr<Main::SessionShow> show,
		not_null<Ui::InputField*> field, History *history,
		LanguageId language, Provider provider, bool selection) {
	if (!history) return;
	const auto snapshot = field->getTextWithTags();
	const auto cursor = field->textCursor();
	const auto from = selection ? cursor.selectionStart() : 0;
	const auto till = selection ? cursor.selectionEnd() : int(snapshot.text.size());
	if (from == till) return;
	auto source = TextWithEntities{ snapshot.text, TextUtilities::ConvertTextTagsToEntities(snapshot.tags) };
	source = Slice(source, from, till);
	const auto peerId = history->peer->id;
	const auto session = &history->session();
	const auto weak = QPointer<Ui::InputField>(field);
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(String(u"Loading"_q));
		box->setCloseByOutsideClick(false);
		box->addButton(rpl::single(String(u"Cancel"_q)), [=] { box->closeBox(); });
		struct State { std::unique_ptr<Ui::TranslateProvider> provider; };
		const auto state = box->lifetime().make_state<State>();
		state->provider = provider == Provider::kTelegram ? Ui::CreateMTProtoTranslateProvider(session)
			: CreateCloudTranslateProvider(session, provider);
		state->provider->request({ .peerId = uint64(peerId.value), .text = source }, language,
			crl::guard(box, [=](Ui::TranslateProviderResult result) {
				if (result.error != Ui::TranslateProviderError::None || !result.text) {
					box->showToast(String(u"TranslateFailed"_q));
				} else if (weak && field->getTextWithTags() == snapshot
						&& CurrentHistory.contains(field) && CurrentHistory[field]() == history) {
					auto text = TextWithEntities{ snapshot.text, TextUtilities::ConvertTextTagsToEntities(snapshot.tags) };
					auto translated = Slice(text, 0, from).append(*result.text).append(Slice(text, till, text.text.size()));
					field->setTextWithTags({ translated.text, TextUtilities::ConvertEntitiesToTextTags(translated.entities) },
						Ui::InputField::HistoryAction::NewEntry);
				}
				// Closing on the next event avoids destroying the provider in its own callback.
				crl::on_main(box, [=] { box->closeBox(); });
			}));
	}));
}
} // namespace

void AddInputTranslationActions(not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<Main::SessionShow> show, not_null<Ui::InputField*> field,
		History *history, bool selection) {
	if (!history || field->getLastText().trimmed().isEmpty()
			|| (selection && !field->textCursor().hasSelection())) return;
	const auto weak = QPointer<Ui::InputField>(field);
	const auto scope = u"InputLanguage/%1/%2"_q.arg(history->session().uniqueId()).arg(history->peer->id.value);
	const auto saved = Option(scope).toString(Option(u"TransInputToLang"_q).toString(u"en"_q));
	const auto target = LanguageId::FromName(saved);
	const auto run = [=](LanguageId language, Provider provider) {
		if (weak && CurrentHistory.contains(field) && CurrentHistory[field]() == history) {
			TranslateInput(show, field, history, language, provider, selection);
		}
	};
	if (AiAvailable()) menu->addAction(String(u"Translate"_q) + u" (AI)"_q, [=] { run(target, Provider::kAI); }, &st::menuIconTranslate);
	menu->addAction(String(u"Translate"_q), [=] { run(target, SelectedProvider()); }, &st::menuIconTranslate);
	menu->addAction(String(u"TranslateTo"_q), [=] {
		show->showBox(Ui::ChooseTranslateToBox(target, [=](LanguageId language) {
			SetOption(scope, language.twoLetterCode());
			run(language, SelectedProvider());
		}));
	});
}

void InstallInputTranslation(std::shared_ptr<Main::SessionShow> show,
		not_null<Ui::InputField*> field, Fn<History*()> history) {
	if (CurrentHistory.contains(field)) return;
	CurrentHistory[field] = history;
	CurrentShow[field] = show;
	QObject::connect(field, &QObject::destroyed, [=] {
		CurrentHistory.erase(field);
		CurrentShow.erase(field);
	});
	field->addContextMenuHook([=](Ui::InputField::ContextMenuRequest request) {
		request.customizePopupMenu([=](not_null<Ui::PopupMenu*> menu) {
			if (field->textCursor().hasSelection()) return;
			AddInputTranslationActions(menu, show, field, history(), field->textCursor().hasSelection());
		});
	});
}

bool CanTranslateSelection(not_null<Ui::InputField*> field) {
	const auto i = CurrentHistory.find(field);
	return i != CurrentHistory.end() && i->second()
		&& field->textCursor().hasSelection();
}

void TranslateSelection(not_null<Ui::InputField*> field) {
	if (!CanTranslateSelection(field)) return;
	const auto history = CurrentHistory.at(field)();
	const auto scope = u"InputLanguage/%1/%2"_q.arg(history->session().uniqueId()).arg(history->peer->id.value);
	const auto target = LanguageId::FromName(Option(scope).toString(
		Option(u"TransInputToLang"_q).toString(u"en"_q)));
	TranslateInput(CurrentShow.at(field), field, history, target, SelectedProvider(), true);
}
} // namespace Unigram::Translation
