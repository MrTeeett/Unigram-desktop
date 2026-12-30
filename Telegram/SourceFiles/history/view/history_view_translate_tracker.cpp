/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "unigram/translation/message_translation.h"
#include "history/view/history_view_translate_tracker.h"

#include "api/api_transcribes.h"
#include "apiwrap.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_changes.h"
#include "data/data_channel.h"
#include "data/data_flags.h"
#include "data/data_peer.h"
#include "data/data_media_types.h"
#include "data/data_peer_values.h" // Data::AmPremiumValue.
#include "data/data_session.h"
#include "history/view/history_view_element.h"
#include "history/history.h"
#include "history/history_item.h"
#include "history/history_item_components.h"
#include "iv/iv_rich_page.h"
#include "lang/translate_provider.h"
#include "main/main_session.h"
#include "unigram/translation/translation_settings.h"
#include "spellcheck/platform/platform_language.h"

namespace HistoryView {
namespace {

constexpr auto kEnoughForRecognition = 10;
constexpr auto kEnoughForTranslation = 6;
constexpr auto kMaxCheckInBunch = 100;
constexpr auto kRequestLengthLimit = 24 * 1024;
constexpr auto kRequestCountLimit = 20;

struct TranslationSource {
	TextWithEntities text;
	std::shared_ptr<const Iv::RichPage> page;

	friend inline bool operator==(
		const TranslationSource &,
		const TranslationSource &) = default;
};

[[nodiscard]] HistoryItem *LookupTranslatable(
		not_null<Data::Session*> owner,
		FullMsgId id,
		LanguageId to) {
	const auto item = owner->message(id);
	const auto translation = item ? item->translation() : nullptr;
	if (!translation || !translation->requested) {
		return nullptr;
	} else if (item->history()->translatedTo() == to
		&& item->computeUnavailableReason().isEmpty()) {
		return (translation->to == to) ? item : nullptr;
	}
	item->translationShowRequiresRequest({});
	return nullptr;
}

[[nodiscard]] TranslationSource LookupSource(not_null<HistoryItem*> item) {
	auto text = item->originalText();
	// Syntax highlighting adds these without an edit.
	text.entities.erase(
		ranges::remove(
			text.entities,
			EntityType::Colorized,
			&EntityInText::type),
		text.entities.end());
	return { .text = std::move(text), .page = item->richPage() };
}

} // namespace

TranslateTracker::TranslateTracker(not_null<History*> history)
: _history(history)
, _provider(Ui::CreateAutomaticTranslateProvider(
	&_history->session(),
	_history))
, _providerCacheTag(Ui::AutomaticTranslateProviderCacheTag(
	&_history->session(),
	_history->peer))
, _api(&_history->session().mtp())
, _shownTo(_history->translatedTo())
, _limit(kEnoughForRecognition) {
	setup();
}

TranslateTracker::~TranslateTracker() {
	cancelToRequest();
	cancelSentRequest(false);
}

void TranslateTracker::setup() {
	const auto peer = _history->peer;
	peer->updateFull();

	const auto channel = peer->asChannel();
	auto autoTranslationValue = (channel
		? (channel->flagsValue() | rpl::type_erased)
		: rpl::single(Data::Flags<ChannelDataFlags>::Change({}, {}))
		) | rpl::map([=](Data::Flags<ChannelDataFlags>::Change data) {
		return (data.value & ChannelDataFlag::AutoTranslation);
	}) | rpl::distinct_until_changed();

	_tracking = rpl::combine(
		Core::App().settings().translateChatEnabledValue(),
		Data::AmPremiumValue(&_history->session()),
		std::move(autoTranslationValue),
		Unigram::Translation::SelectedProviderValue(),
		rpl::single(
			rpl::empty
		) | rpl::then(_history->session().changes().realtimeHistoryUpdates(
			Data::HistoryUpdate::Flag::TranslatedTo
		) | rpl::filter([=](const Data::HistoryUpdate &update) {
			return (update.history == _history);
		}) | rpl::to_empty)
	) | rpl::map([=](
			bool enabled,
			bool premium,
			const auto &automatic,
			Unigram::Translation::Provider provider,
			rpl::empty_value) {
		return _history->newsTranslateTo()
			? Tracking::News
			: (enabled && Unigram::Translation::Option(u"TelegramUIAutoTranslate"_q).toBool(true)
				&& (premium || automatic || Unigram::Translation::IsCloudProvider(provider)))
			? Tracking::Chat
			: Tracking::None;
	});
	_tracking.value() | rpl::on_next([=](Tracking tracking) {
		_trackingLifetime.destroy();
		if (tracking != Tracking::None) {
			cancelToRequest();
			cancelSentRequest();
			if (tracking == Tracking::Chat) {
				recognizeCollected();
				trackSkipLanguages();
			}
			trackTranslationDisabled();
		} else {
			checkRecognized({});
			stopAndRevert();
		}
	}, _lifetime);
	Ui::AutomaticTranslateProviderChanges(
		&_history->session(),
		_history->peer
	) | rpl::on_next([=] {
		refreshAutomaticProvider();
	}, _lifetime);
}

bool TranslateTracker::enoughForRecognition() const {
	return _itemsForRecognize.size() >= kEnoughForRecognition;
}

void TranslateTracker::startBunch() {
	_addedInBunch = 0;
	++_generation;
}

bool TranslateTracker::add(not_null<Element*> view) {
	const auto text = _history->newsTranslateTo()
		? view->textItem()
		: nullptr;
	const auto item = text ? not_null(text) : view->data();
	const auto only = view->isOnlyEmojiAndSpaces();
	if (only != OnlyEmojiAndSpaces::Unknown) {
		item->cacheOnlyEmojiAndSpaces(only == OnlyEmojiAndSpaces::Yes);
	}
	return add(item, false);
}

bool TranslateTracker::add(not_null<HistoryItem*> item) {
	return add(item, false);
}

bool TranslateTracker::add(
		not_null<HistoryItem*> item,
		bool skipDependencies) {
	Expects(_addedInBunch >= 0);

	const auto cloudAutomatic = Unigram::Translation::IsCloudProvider(Unigram::Translation::SelectedProvider());
	const auto news = !!_history->newsTranslateTo();
	if (news && item->history() != _history) {
		return false;
	} else if ((item->out() && (cloudAutomatic || !item->history()->peer->autoTranslation()))
		|| item->isService()
		|| !item->isRegular()
		|| (item->isOnlyEmojiAndSpaces() && !Unigram::Translation::HasAuxiliarySource(item))) {
		return false;
	}
	if (!skipDependencies) {
		if (const auto reply = item->Get<HistoryMessageReply>()) {
			if (const auto to = reply->resolvedMessage.get()) {
				add(to, true);
			}
		}
#if 0 // I hope this is not needed, although I'm not sure.
		if (item->groupId()) {
			if (const auto group = _history->owner().groups().find(item)) {
				for (const auto &other : group->items) {
					if (other != item) {
						add(other, true);
					}
				}
			}
		}
#endif
	}
	if (!item->computeUnavailableReason().isEmpty()) {
		return false;
	}
	const auto [i, added] = _itemsForRecognize.emplace(item->fullId());
	auto &entry = i->second;
	entry.generation = _generation;
	if (entry.text != Unigram::Translation::MessageSource(item).text) {
		entry.text = Unigram::Translation::MessageSource(item).text;
		entry.language = std::nullopt;
	}
	if (_tracking.current() != Tracking::None) {
		recognize(entry);
	}
	if (added) {
		++_addedInBunch;
	}
	const auto excluded = news
		&& !_history->offerNewsTranslation(recognize(entry));
	if (_shownTo != _history->translatedTo()) {
		_shownTo = _history->translatedTo();
		_shownToChanged = true;
	}
	const auto to = excluded ? LanguageId() : _shownTo;
	if (item->history()->translatedTo() == _shownTo
		&& (item->translationShowRequiresCheck(to, _providerCacheTag)
			|| (_shownToChanged && entry.shown != to))) {
		_switchTranslations[item] = {
			.to = to,
			.summary = (news && !excluded)
				|| !item->history()->newsTranslateTo(),
		};
	}
	entry.shown = to;
	return true;
}

void TranslateTracker::switchTranslation(
		not_null<HistoryItem*> item,
		TranslationSwitch data) {
	if (data.summary && Unigram::Translation::SelectedProvider() == Unigram::Translation::Provider::kTelegram) {
		_history->session().api().transcribes().checkSummaryToTranslate(
			item->fullId());
	}
	const auto translation = item->translation();
	const auto shown = data.to && translation && translation->used;
	const auto id = data.to;
	if (item->translationShowRequiresRequest(id, _providerCacheTag)) {
		_itemsToRequest.emplace(item->fullId(), ItemToRequest{
			.length = int(item->originalText().text.size()),
		});
	} else if (shown) {
		// This list could lay the text out while its language was not shown.
		_history->owner().requestItemTextRefresh(item);
	}
}

void TranslateTracker::finishBunch() {
	if (_addedInBunch > 0) {
		accumulate_max(_limit, _addedInBunch + kEnoughForRecognition);
		_addedInBunch = -1;
		applyLimit();
		if (_tracking.current() == Tracking::Chat) {
			checkRecognized();
		}
	}
	if (!_switchTranslations.empty()) {
		auto switching = base::take(_switchTranslations);
		for (const auto &[item, data] : switching) {
			switchTranslation(item, data);
		}
		_switchTranslations = std::move(switching);
		_switchTranslations.clear();
	}
	requestSome();
}

void TranslateTracker::addBunchFromBlocks() {
	if (enoughForRecognition()) {
		return;
	}
	startBunch();
	const auto guard = gsl::finally([&] {
		finishBunch();
	});

	auto check = kMaxCheckInBunch;
	for (const auto &block : _history->blocks) {
		for (const auto &view : block->messages) {
			if (!check-- || (add(view.get()) && enoughForRecognition())) {
				return;
			}
		}
	}
}

void TranslateTracker::addBunchFrom(
		const std::vector<not_null<Element*>> &views) {
	if (enoughForRecognition()) {
		return;
	}
	startBunch();
	const auto guard = gsl::finally([&] {
		finishBunch();
	});

	auto check = kMaxCheckInBunch;
	for (const auto &view : views) {
		if (!check-- || (add(view.get()) && enoughForRecognition())) {
			return;
		}
	}
}

void TranslateTracker::cancelToRequest() {
	if (!_itemsToRequest.empty()) {
		const auto owner = &_history->owner();
		for (const auto &[id, entry] : base::take(_itemsToRequest)) {
			if (const auto item = owner->message(id)) {
				item->translationShowRequiresRequest({});
			}
		}
	}
}

void TranslateTracker::cancelSentRequest(bool recreateProvider) {
	const auto hadRequest = _requestInProcess || (_richRequestId != 0);
	if (_requestInProcess) {
		const auto owner = &_history->owner();
		for (const auto &id : base::take(_requested)) {
			if (const auto item = owner->message(id)) {
				item->translationShowRequiresRequest({});
			}
		}
		++_requestToken;
		_requestInProcess = false;
	}
	if (_richRequestId) {
		_api.request(base::take(_richRequestId)).cancel();
	}
	if (hadRequest && recreateProvider) {
		_provider.reset();
		_provider = Ui::CreateAutomaticTranslateProvider(
			&_history->session(),
			_history);
	}
}

void TranslateTracker::refreshAutomaticProvider() {
	const auto translatedTo = _history->translatedTo();
	cancelToRequest();
	cancelSentRequest(false);
	_provider.reset();
	_provider = Ui::CreateAutomaticTranslateProvider(
		&_history->session(),
		_history);
	_providerCacheTag = Ui::AutomaticTranslateProviderCacheTag(
		&_history->session(),
		_history->peer);
	if (!translatedTo) {
		return;
	}
	const auto owner = &_history->owner();
	for (const auto &[id, entry] : _itemsForRecognize) {
		if (const auto item = owner->message(id)) {
			switchTranslation(item, {
				.to = _history->newsTranslateTo() ? entry.shown : translatedTo,
				.summary = !_history->newsTranslateTo() || bool(entry.shown),
			});
		}
	}
	requestSome();
}

void TranslateTracker::stopAndRevert() {
	cancelToRequest();
	cancelSentRequest();
	const auto owner = &_history->owner();
	for (const auto &[id, entry] : _itemsForRecognize) {
		if (const auto item = owner->message(id)) {
			if (item->translation()
				&& item->translationShowRequiresCheck({})) {
				item->translationShowRequiresRequest({});
			}
		}
	}
	_history->translateTo({});
	if (const auto migrated = _history->migrateFrom()) {
		migrated->translateTo({});
	}
}

void TranslateTracker::requestSome() {
	if (_requestInProcess || _itemsToRequest.empty()) {
		return;
	}
	const auto to = _history->translatedTo();
	if (!to) {
		cancelToRequest();
		return;
	} else if (_history->newsTranslateTo()
		&& (_history->peer->translationFlag()
			!= PeerData::TranslationFlag::Enabled)) {
		return;
	}
	_requested.clear();
	_requested.reserve(_itemsToRequest.size());
	const auto session = &_history->session();
	const auto owner = &session->data();
	const auto isRich = [&](FullMsgId id) {
		const auto item = owner->message(id);
		return _provider->supportsMessageId() && item && item->richPage();
	};
	const auto peerId = _itemsToRequest.back().first.peer;
	const auto rich = isRich(_itemsToRequest.back().first);
	auto length = 0;
	for (auto i = _itemsToRequest.end(); i != _itemsToRequest.begin();) {
		--i;
		if (i->first.peer != peerId
			|| isRich(i->first) != rich) {
			break;
		}
		length += i->second.length;
		_requested.push_back(i->first);
		i = _itemsToRequest.erase(i);
		if (_requested.size() >= kRequestCountLimit
			|| length >= kRequestLengthLimit) {
			break;
		}
	}
	if (_requested.empty()) {
		return;
	}
	if (rich) {
		requestSomeRich(to, peerId);
		return;
	}
	auto requests = std::vector<Ui::TranslateProviderRequest>();
	requests.reserve(_requested.size());
	auto ids = std::vector<FullMsgId>();
	ids.reserve(_requested.size());
	auto sources = std::vector<TranslationSource>();
	sources.reserve(_requested.size());
	for (const auto &id : _requested) {
		if (const auto item = LookupTranslatable(owner, id, to)) {
			if (!_provider->supportsMessageId()
					&& (item->richPage() || (item->media() && item->media()->poll())
						|| Unigram::Translation::HasAuxiliarySource(item))) {
				const auto tag = _providerCacheTag;
				const auto fullId = item->fullId();
				const auto provider = Unigram::Translation::AutomaticProviderFor(session, peerId);
				Unigram::Translation::TranslateMessage(item, to, provider, false, [=](bool success) {
					if (const auto current = LookupTranslatable(owner, fullId, to)) {
						current->translationDone(to, success
							? current->originalText() : TextWithEntities(), tag);
					}
				});
				continue;
			}
			const auto original = item->originalText();
			auto prepared = Ui::PrepareTranslateProviderRequest(
				_provider.get(),
				session->data().peer(id.peer),
				id.msg,
				original);
			prepared.peerId = uint64(id.peer.value);
			prepared.msgId = id.msg.bare;
			requests.push_back(std::move(prepared));
			ids.push_back(id);
			sources.push_back(LookupSource(item));
		}
	}
	_requested = std::move(ids);
	if (_requested.empty()) {
		requestSome();
		return;
	}
	_requestInProcess = true;
	const auto requestToken = ++_requestToken;
	const auto providerCacheTag = _providerCacheTag;
	_provider->requestBatch(
		std::move(requests),
		to,
		[=](int index, Ui::TranslateProviderResult result) {
			if (!_requestInProcess || (_requestToken != requestToken)) {
				return;
			}
			if (index < 0 || index >= _requested.size()) {
				return;
			}
			const auto item = owner->message(_requested[index]);
			if (item && _providerCacheTag == providerCacheTag && LookupSource(item) == sources[index]) {
				item->translationDone(
					to,
					Unigram::Translation::WithOriginal(item->originalText(), result.text.value_or(TextWithEntities()), false),
					providerCacheTag);
			}
		},
		[=] {
			if (!_requestInProcess || (_requestToken != requestToken)) {
				return;
			}
			_requestInProcess = false;
			_requested.clear();
			requestSome();
		});
}

void TranslateTracker::requestSomeRich(LanguageId to, PeerId peerId) {
	const auto session = &_history->session();
	const auto owner = &session->data();
	const auto providerCacheTag = _providerCacheTag;
	const auto peer = owner->peerLoaded(peerId);
	if (!peer) {
		for (const auto &id : base::take(_requested)) {
			if (const auto item = owner->message(id)) {
				item->translationDone(
					to,
					TextWithEntities(),
					providerCacheTag);
			}
		}
		requestSome();
		return;
	}
	auto mtpIds = QVector<MTPint>();
	mtpIds.reserve(_requested.size());
	auto ids = std::vector<FullMsgId>();
	ids.reserve(_requested.size());
	auto sources = std::vector<TranslationSource>();
	sources.reserve(_requested.size());
	for (const auto &id : _requested) {
		const auto item = LookupTranslatable(owner, id, to);
		if (item && item->richPage()) {
			mtpIds.push_back(MTP_int(id.msg));
			ids.push_back(id);
			sources.push_back(LookupSource(item));
		}
	}
	_requested = std::move(ids);
	if (_requested.empty()) {
		requestSome();
		return;
	}
	_requestInProcess = true;
	const auto requestToken = ++_requestToken;
	const auto finish = [=](const QVector<MTPRichMessage> &list) {
		if (!_requestInProcess || (_requestToken != requestToken)) {
			return;
		}
		for (auto i = 0, count = int(_requested.size()); i != count; ++i) {
			const auto item = owner->message(_requested[i]);
			if (item && _providerCacheTag == providerCacheTag && LookupSource(item) == sources[i]) {
				item->translationDone(to, (i < list.size())
					? Iv::ParseRichPage(session, list[i])
					: nullptr, providerCacheTag);
			}
		}
		_richRequestId = 0;
		_requestInProcess = false;
		_requested.clear();
		requestSome();
	};
	using Flag = MTPmessages_TranslateRichMessage::Flag;
	const auto ref = this->ref();
	_richRequestId = _api.request(MTPmessages_TranslateRichMessage(
		MTP_flags(Flag::f_peer
			| Flag::f_id
			| (ref.isEmpty() ? Flag() : Flag::f_ref)),
		peer->input(),
		MTP_vector<MTPint>(mtpIds),
		MTPVector<MTPInputRichMessage>(),
		MTP_string(to.twoLetterCode()),
		MTPstring(), // tone
		MTP_string(ref)
	)).done([=](const MTPmessages_TranslatedRichMessage &result) {
		finish(result.data().vresult().v);
	}).fail([=] {
		finish({});
	}).send();
}

void TranslateTracker::applyLimit() {
	const auto generationProjection = [](const auto &pair) {
		return pair.second.generation;
	};
	const auto owner = &_history->owner();

	// Erase starting with oldest generation till items count is not too big.
	while (_itemsForRecognize.size() > _limit) {
		const auto oldest = ranges::min_element(
			_itemsForRecognize,
			ranges::less(),
			generationProjection
		)->second.generation;
		for (auto i = begin(_itemsForRecognize)
			; i != end(_itemsForRecognize);) {
			if (i->second.generation == oldest) {
				if (const auto j = _itemsToRequest.find(i->first)
					; j != end(_itemsToRequest)) {
					if (const auto item = owner->message(i->first)) {
						item->translationShowRequiresRequest({});
					}
					_itemsToRequest.erase(j);
				}
				i = _itemsForRecognize.erase(i);
			} else {
				++i;
			}
		}
	}
}

void TranslateTracker::recognizeCollected() {
	for (auto &[id, entry] : _itemsForRecognize) {
		recognize(entry);
	}
}

LanguageId TranslateTracker::recognize(ItemForRecognize &entry) {
	if (!entry.language) {
		entry.language = Platform::Language::Recognize(entry.text);
	}
	return *entry.language;
}

QString TranslateTracker::ref() const {
	return _history->newsTranslateTo() ? u"news"_q : QString();
}

void TranslateTracker::trackSkipLanguages() {
	Core::App().settings().skipTranslationLanguagesValue(
	) | rpl::on_next([=](const std::vector<LanguageId> &skip) {
		const auto wasOfferedFrom = _history->translateOfferedFrom();
		const auto wasTranslatedTo = _history->translatedTo();
		checkRecognized(skip);
		if (wasTranslatedTo
			&& wasOfferedFrom
			&& !_history->translateOfferedFrom()) {
			stopAndRevert();
			Unigram::Translation::CancelDialogTranslation(
				&_history->session(),
				_history->peer->id);
		}
	}, _trackingLifetime);
}

void TranslateTracker::trackTranslationDisabled() {
	using PeerFlag = Data::PeerUpdate::Flag;
	const auto revokeIfDisabled = [=] {
		using TranslationFlag = PeerData::TranslationFlag;
		if (_history->peer->translationFlag() == TranslationFlag::Disabled) {
			if (_history->translatedTo()) {
				stopAndRevert();
			}
			Unigram::Translation::CancelDialogTranslation(
				&_history->session(),
				_history->peer->id);
		}
	};
	revokeIfDisabled();
	_history->session().changes().peerFlagsValue(
		_history->peer,
		PeerFlag::TranslationDisabled
	) | rpl::skip(1) | rpl::on_next([=] {
		using TranslationFlag = PeerData::TranslationFlag;
		if (_history->peer->translationFlag() == TranslationFlag::Disabled) {
			_history->finishNewsTranslation();
			revokeIfDisabled();
		} else {
			requestSome();
		}
	}, _trackingLifetime);
}

void TranslateTracker::checkRecognized() {
	checkRecognized(Core::App().settings().skipTranslationLanguages());
}

void TranslateTracker::checkRecognized(const std::vector<LanguageId> &skip) {
	if (_tracking.current() == Tracking::None) {
		_history->translateOfferFrom({});
		return;
	}
	auto languages = base::flat_map<LanguageId, int>();
	for (const auto &[id, entry] : _itemsForRecognize) {
		if (const auto language = entry.language.value_or(LanguageId())) {
			if (!ranges::contains(skip, language)) {
				++languages[language];
			}
		}
	}
	using namespace base;
	const auto count = int(_itemsForRecognize.size());
	constexpr auto p = &flat_multi_map_pair_type<LanguageId, int>::second;
	const auto threshold = (count > kEnoughForRecognition)
		? (count * kEnoughForTranslation / kEnoughForRecognition)
		: _allLoaded
		? std::min(count, kEnoughForTranslation)
		: kEnoughForTranslation;
	const auto translatable = ranges::accumulate(
		languages,
		0,
		ranges::plus(),
		p);
	if (count < kEnoughForTranslation) {
		// Don't change offer by small amount of messages.
	} else if (translatable >= threshold) {
		_history->translateOfferFrom(
			ranges::max_element(languages, ranges::less(), p)->first);
	} else {
		_history->translateOfferFrom({});
	}
}

} // namespace HistoryView
