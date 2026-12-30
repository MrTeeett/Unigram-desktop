#include "unigram/translation/message_translation.h"
#include "unigram/translation/cloud_translate_provider.h"
#include "unigram/translation/rich_translation.h"
#include "boxes/translate_box.h"
#include "apiwrap.h"
#include "api/api_transcribes.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_document.h"
#include "data/data_media_types.h"
#include "data/data_peer.h"
#include "data/data_poll.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "history/view/history_view_element.h"
#include "history/view/history_view_context_menu.h"
#include "lang/translate_mtproto_provider.h"
#include "main/main_session.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QJsonArray>
#include <map>

namespace Unigram::Translation {
namespace {
enum class Surface { Message, Transcript, Summary };
struct Entry {
	Surface surface = Surface::Message;
	uint64 revision = 0;
	uint64 serial = 0;
	LanguageId to;
	bool manual = false;
	bool pending = false;
	TextWithEntities source;
	TextWithEntities text;
	std::shared_ptr<const Iv::RichPage> originalPage;
	std::shared_ptr<const Iv::RichPage> page;
	std::map<QByteArray, std::pair<TextWithEntities, TextWithEntities>> poll;
};
Surface CurrentSurface(not_null<const HistoryItem*> item) {
	const auto &summary = item->summaryEntry();
	if (summary.shown && !summary.loading && !summary.result.empty()) return Surface::Summary;
	const auto media = item->media();
	const auto document = media ? media->document() : nullptr;
	if (document && (document->isVoiceMessage() || document->isVideoMessage())) {
		const auto &entry = item->history()->session().api().transcribes().entry(const_cast<HistoryItem*>(item.get()));
		if (entry.shown && !entry.pending && !entry.failed && !entry.result.isEmpty()) return Surface::Transcript;
	}
	return Surface::Message;
}
bool LocalTranscript(not_null<HistoryItem*> item) {
	if (CurrentSurface(item) != Surface::Transcript) return false;
	const auto &voice = item->history()->session().api().transcribes().entry(item);
	return voice.local || voice.unigram;
}
void Refresh(not_null<HistoryItem*> item);
class Engine;
std::map<Main::Session*, Engine*> Engines;
class Engine final : public QObject {
public:
	explicit Engine(not_null<Main::Session*> session) : session(session) {
		Engines[session] = this;
		Changes() | rpl::on_next([=] {
			auto changed = std::exchange(entries, {});
			for (const auto &[id, entry] : changed) {
				if (const auto item = session->data().message(id)) Refresh(item);
			}
		}, lifetime);
		Cancellations() | rpl::on_next([=](Cancellation event) {
			if (event.accountId != session->uniqueId()) return;
			auto removed = std::vector<FullMsgId>();
			for (const auto &[id, entry] : entries) {
				if (!event.peerId || id.peer.value == event.peerId) removed.push_back(id);
			}
			for (const auto id : removed) {
				entries.erase(id);
				if (const auto item = session->data().message(id)) Refresh(item);
			}
		}, lifetime);
	}
	~Engine() override { Engines.erase(session); }
	not_null<Ui::TranslateProvider*> provider(Provider id, bool automatic) {
		auto &result = providers[{ id, automatic }];
		if (!result) result = id == Provider::kTelegram
			? Ui::CreateMTProtoTranslateProvider(session) : CreateCloudTranslateProvider(session, id, automatic);
		return result.get();
	}
	not_null<Main::Session*> session;
	std::map<FullMsgId, std::shared_ptr<Entry>> entries;
	std::map<std::pair<Provider, bool>, std::unique_ptr<Ui::TranslateProvider>> providers;
	uint64 serial = 0;
	rpl::lifetime lifetime;
};
Engine *Existing(not_null<const HistoryItem*> item) {
	const auto i = Engines.find(&item->history()->session());
	return i == Engines.end() ? nullptr : i->second;
}
Engine *Get(not_null<Main::Session*> session) {
	const auto i = Engines.find(session);
	return i == Engines.end() ? session->lifetime().make_state<Engine>(session) : i->second;
}
const Entry *Lookup(not_null<const HistoryItem*> item) {
	const auto engine = Existing(item);
	if (!engine) return nullptr;
	const auto i = engine->entries.find(item->fullId());
	if (i == engine->entries.end()) return nullptr;
	const auto entry = i->second.get();
	return entry->revision == Revision() && !entry->pending
		&& entry->source == MessageSource(item) && entry->surface == CurrentSurface(item)
		&& entry->originalPage == item->richPage()
		&& (entry->manual || item->history()->translatedTo() == entry->to) ? entry : nullptr;
}
void Refresh(not_null<HistoryItem*> item) {
	item->history()->owner().requestItemTextRefresh(item);
	item->history()->owner().updateDependentMessages(item);
}
} // namespace

bool HasAuxiliarySource(not_null<const HistoryItem*> item) {
	return CurrentSurface(item) != Surface::Message;
}
bool IsMessageTranslationPending(not_null<const HistoryItem*> item) {
	if (const auto engine = Existing(item)) {
		const auto i = engine->entries.find(item->fullId());
		if (i != engine->entries.end()) {
			const auto &entry = *i->second;
			if (entry.revision == Revision()
				&& entry.surface == CurrentSurface(item)
				&& entry.source == MessageSource(item)
				&& entry.originalPage == item->richPage()
				&& (entry.manual || item->history()->translatedTo() == entry.to)) {
				return entry.pending;
			}
		}
	}
	const auto translation = item->translation();
	return translation
		&& translation->requested
		&& !translation->failed
		&& translation->text.empty()
		&& translation->to == item->history()->translatedTo();
}
TextWithEntities AuxiliaryText(not_null<const HistoryItem*> item, const TextWithEntities &source) {
	const auto entry = Lookup(item);
	return entry && entry->surface != Surface::Message && entry->source == source ? entry->text : source;
}
TextWithEntities MessageSource(not_null<const HistoryItem*> item) {
	if (!item->computeUnavailableReason().isEmpty()) return {};
	switch (CurrentSurface(item)) {
	case Surface::Summary: return item->summaryEntry().result;
	case Surface::Transcript: return { item->history()->session().api().transcribes().entry(const_cast<HistoryItem*>(item.get())).result };
	case Surface::Message: break;
	}
	if (const auto media = item->media()) {
		if (const auto poll = media->poll()) return poll->question;
	}
	if (const auto page = item->richPage()) return Iv::FlattenRichPageToSimpleText(*page);
	return item->originalText();
}

TextWithEntities WithOriginal(const TextWithEntities &source, TextWithEntities translated, bool manual) {
	if (translated.empty()) return translated;
	const auto mode = Option(u"TranslatorMode"_q).toInt();
	return mode == 2 || (manual && mode == 1)
		? TextWithEntities(source).append(u"\n\n--------\n\n"_q).append(translated) : translated;
}

const TextWithEntities *ManualText(not_null<const HistoryItem*> item) {
	const auto entry = Lookup(item);
	return entry && entry->surface == Surface::Message && entry->manual && !entry->text.empty() && entry->poll.empty() ? &entry->text : nullptr;
}
std::shared_ptr<const Iv::RichPage> ManualRichPage(not_null<const HistoryItem*> item) {
	const auto entry = Lookup(item);
	return entry ? entry->page : nullptr;
}
const TextWithEntities &PollText(not_null<const HistoryItem*> item, const QByteArray &option, const TextWithEntities &original) {
	if (const auto entry = Lookup(item)) {
		const auto i = entry->poll.find(option);
		if (i != entry->poll.end() && i->second.first == original) return i->second.second;
	}
	return original;
}
uint64 PollTranslationVersion(not_null<const HistoryItem*> item) {
	const auto entry = Lookup(item);
	return entry ? entry->serial : 0;
}

void TranslateMessage(not_null<HistoryItem*> item, LanguageId to, Provider provider, bool manual, Fn<void(bool)> done) {
	const auto history = item->history();
	if (!item->computeUnavailableReason().isEmpty()
		|| (!manual && (history->translatedTo() != to
			|| !Core::App().settings().translateChatEnabled()
			|| history->peer->translationFlag() == PeerData::TranslationFlag::Disabled
			|| LocalTranscript(item)))) {
		if (done) done(false);
		return;
	}
	const auto engine = Get(&item->history()->session());
	const auto weak = QPointer<Engine>(engine);
	const auto id = item->fullId();
	const auto entry = std::make_shared<Entry>();
	entry->revision = Revision();
	entry->serial = ++engine->serial;
	entry->to = to;
	entry->manual = manual;
	entry->surface = CurrentSurface(item);
	entry->pending = true;
	entry->source = MessageSource(item);
	entry->originalPage = item->richPage();
	engine->entries[id] = entry;
	while (engine->entries.size() > 1000) engine->entries.erase(engine->entries.begin());
	item->history()->owner().requestItemRepaint(item);
	const auto finish = [=](bool success) {
		if (!weak) return;
		const auto current = engine->session->data().message(id);
		const auto found = engine->entries.find(id);
		if (!current || found == engine->entries.end() || found->second != entry
				|| entry->revision != Revision() || MessageSource(current) != entry->source
				|| CurrentSurface(current) != entry->surface
				|| current->richPage() != entry->originalPage) return;
		entry->pending = false;
		if (!success) engine->entries.erase(found);
		Refresh(current);
		if (done) done(success);
	};
	auto request = Ui::TranslateProviderRequest{
		.peerId = uint64(id.peer.value), .msgId = id.msg.bare, .text = entry->source,
	};
	// The donor uses Google for rich messages independently of the text provider.
	if (entry->originalPage && entry->surface == Surface::Message) {
		TranslateRichPage(engine->provider(Provider::kGoogle, !manual), request, to, entry->originalPage, [=](std::shared_ptr<const Iv::RichPage> page) {
			entry->page = page;
			entry->text = page ? Iv::FlattenRichPageSummary(page) : TextWithEntities();
			finish(page != nullptr);
		});
	} else if (const auto poll = item->media() && entry->surface == Surface::Message ? item->media()->poll() : nullptr) {
		auto requests = std::vector<Ui::TranslateProviderRequest>();
		auto options = std::vector<QByteArray>();
		const auto add = [&](QByteArray option, TextWithEntities text) {
			if (text.empty()) return;
			options.push_back(option);
			entry->poll[option].first = text;
			auto part = request;
			if (provider == Provider::kTelegram) part.msgId = 0;
			part.text = std::move(text);
			requests.push_back(std::move(part));
		};
		add({}, poll->question);
		for (const auto &answer : poll->answers) add(answer.option, answer.text);
		const auto success = std::make_shared<bool>(true);
		engine->provider(provider, !manual)->requestBatch(std::move(requests), to, [=](int index, Ui::TranslateProviderResult result) {
			if (index < 0 || index >= options.size() || !result.text || result.error != Ui::TranslateProviderError::None) {
				*success = false;
			} else {
				auto &text = entry->poll[options[index]];
				text.second = WithOriginal(text.first, *result.text, manual);
			}
		}, [=] { finish(*success); });
	} else {
		if (entry->surface != Surface::Message && provider == Provider::kTelegram) request.msgId = 0;
		engine->provider(provider, !manual)->request(request, to, [=](Ui::TranslateProviderResult result) {
			entry->text = WithOriginal(entry->source, result.text.value_or(TextWithEntities()), manual);
			finish(result.error == Ui::TranslateProviderError::None && !entry->text.empty());
		});
	}
}

void AddMessageTranslationActions(not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller, not_null<HistoryItem*> item) {
	if (!Option(u"showTranslate"_q).toBool(true) || MessageSource(item).empty()) return;
	const auto session = &item->history()->session();
	const auto weak = base::make_weak(session);
	const auto id = item->fullId();
	const auto translated = Lookup(item);
	const auto run = [=](LanguageId language, Provider provider) {
		if (!weak) return;
		if (const auto item = session->data().message(id)) {
			TranslateMessage(item, language, provider, true, crl::guard(controller, [=](bool success) {
				if (!success) controller->showToast(String(u"TranslateFailed"_q));
			}));
		}
	};
	menu->addAction(String(translated && translated->manual ? u"UndoTranslate"_q : u"Translate"_q), [=] {
		if (!weak) return;
		if (const auto item = session->data().message(id)) {
			if (const auto entry = Lookup(item); entry && entry->manual) {
				Get(session)->entries.erase(id);
				Refresh(item);
			} else {
				const auto saved = Option(u"TransToLang"_q).toString();
				run(saved.isEmpty() ? Ui::ChooseTranslateTo(item->history()) : LanguageId::FromName(saved), SelectedProvider());
			}
		}
	}, &st::menuIconTranslate);
	const auto submenu = menu->ensureSubmenu(
		menu->addAction(String(u"ChangeTranslateProvider"_q), [] {}), menu->st());
	submenu->addAction(String(u"TranslateTo"_q), crl::guard(controller, [=] {
		controller->show(Ui::ChooseTranslateToBox({}, crl::guard(controller, [=](LanguageId language) {
			if (Option(u"KeepTranslatorPreferences"_q).toBool()) SetOption(u"TransToLang"_q, language.twoLetterCode());
			run(language, SelectedProvider());
		})));
	}));
	for (const auto &row : Donor::Catalog()[u"providers"_q].toArray()) {
		const auto provider = Provider(row.toObject()[u"id"_q].toInt());
		const auto add = crl::guard(submenu, [=] {
			if (provider == Provider::kAI && !AiAvailable()) return;
			submenu->addAction(ProviderName(provider), [=] {
				if (!weak) return;
				if (const auto item = session->data().message(id)) {
					if (Option(u"KeepTranslatorPreferences"_q).toBool()) SetSelectedProvider(provider);
					run(Ui::ChooseTranslateTo(item->history()), provider);
				}
			});
		});
		if (provider == Provider::kAI) {
			PrepareProviderSecrets(provider, add);
		} else {
			add();
		}
	}
}

void AddSelectedTranslationAction(not_null<Ui::PopupMenu*> menu,
		not_null<Window::SessionController*> controller, std::vector<FullMsgId> ids) {
	if (ids.empty() || !Option(u"showTranslate"_q).toBool(true)) return;
	const auto session = &controller->session();
	const auto weak = base::make_weak(session);
	const auto allTranslated = std::all_of(ids.begin(), ids.end(), [=](FullMsgId id) {
		const auto item = session->data().message(id);
		const auto entry = item ? Lookup(item) : nullptr;
		return entry && entry->manual;
	});
	menu->addAction(String(allTranslated ? u"UndoTranslate"_q : u"Translate"_q), crl::guard(controller, [=] {
		if (!weak) return;
		const auto failed = std::make_shared<bool>(false);
		for (const auto id : ids) {
			if (const auto item = session->data().message(id)) {
				if (allTranslated) {
					Get(session)->entries.erase(id);
					Refresh(item);
				} else {
					TranslateMessage(item, Ui::ChooseTranslateTo(item->history()), SelectedProvider(), true,
						crl::guard(controller, [=](bool success) {
							if (!success && !*failed) { *failed = true; controller->showToast(String(u"TranslateFailed"_q)); }
						}));
				}
			}
		}
	}), &st::menuIconTranslate);
}

QString MessageContext(not_null<Main::Session*> session, uint64 peerId, int64 msgId, bool automatic) {
	if (!Option(u"LlmUseContext"_q).toBool()
			|| (automatic && !Option(u"LlmUseContextInAutoTranslate"_q).toBool())) return {};
	const auto history = session->data().historyLoaded(PeerId(peerId));
	if (!history) return {};
	constexpr auto sizes = std::array{ 1, 3, 5, 7, 10 };
	const auto limit = sizes[std::clamp(Option(u"LlmContextSize"_q).toInt(2), 0, 4)];
	auto context = QStringList();
	for (const auto &block : history->blocks) {
		for (const auto &view : block->messages) {
			const auto item = view->data();
			if (item->isService() || (msgId && item->id.bare >= msgId) || LocalTranscript(item)) continue;
			const auto text = MessageSource(item).text;
			if (text.trimmed().isEmpty()) continue;
			context.push_back(text);
			while (context.size() > limit) context.removeFirst();
		}
	}
	return context.isEmpty() ? QString() : u"<CONTEXT>\n"_q + context.join(u"\n\n"_q) + u"\n</CONTEXT>"_q;
}
} // namespace Unigram::Translation
