/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "lang/translate_provider.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "data/data_msg_id.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/translate_mtproto_provider.h"
#include "unigram/translation/translation_provider.h"
#include "unigram/translation/translation_settings.h"

namespace Ui {

std::unique_ptr<TranslateProvider> CreateTranslateProvider(
		not_null<Main::Session*> session,
		Fn<QString()> ref) {
	if (ref && Unigram::Translation::SelectedProvider() == Unigram::Translation::Provider::kTelegram) {
		return CreateMTProtoTranslateProvider(session, std::move(ref));
	}
	return Unigram::Translation::CreateProvider(session);
}

auto CreateAutomaticTranslateProvider(
		not_null<Main::Session*> session,
		not_null<History*> history)
-> std::unique_ptr<TranslateProvider> {
	const auto weak = base::make_weak(history);
	const auto peerId = history->peer->id;
	if (Unigram::Translation::AutomaticProviderFor(session, peerId) == Unigram::Translation::Provider::kTelegram) {
		return CreateMTProtoTranslateProvider(session, [=] {
			return weak && weak->newsTranslateTo() ? u"news"_q : QString();
		});
	}
	const auto providerTag = Unigram::Translation::AutomaticProviderCacheTag(
		session,
		peerId);
	return Unigram::Translation::CreateAutomaticProvider(
		session,
		peerId,
		[=](const TranslateProviderRequest &request, LanguageId to) {
			if (!weak
				|| weak->translatedTo() != to
				|| !Core::App().settings().translateChatEnabled()
				|| weak->peer->translationFlag()
					== PeerData::TranslationFlag::Disabled
				|| request.peerId != uint64(peerId.value)
				|| !request.msgId
				|| Unigram::Translation::AutomaticProviderCacheTag(
					&weak->session(),
					peerId) != providerTag) {
				return false;
			}
			const auto item = weak->owner().message(
				FullMsgId(peerId, MsgId(request.msgId)));
			return item
				&& item->history() == weak.get()
				&& !item->out()
				&& !item->richPage()
				&& item->isRegular()
				&& !item->isService()
				&& item->originalText().text == request.text.text;
		});
}

rpl::producer<> AutomaticTranslateProviderChanges(
		not_null<Main::Session*> session,
		not_null<PeerData*> peer) {
	return Unigram::Translation::AutomaticProviderChanges(session, peer->id);
}

QByteArray AutomaticTranslateProviderCacheTag(
		not_null<Main::Session*> session,
		not_null<PeerData*> peer) {
	return Unigram::Translation::AutomaticProviderCacheTag(session, peer->id);
}

TranslateProviderRequest PrepareTranslateProviderRequest(
		not_null<TranslateProvider*> provider,
		not_null<PeerData*> peer,
		MsgId msgId,
		TextWithEntities text) {
	auto result = TranslateProviderRequest{
		.peerId = uint64(peer->id.value),
		.msgId = IsServerMsgId(msgId) ? msgId.bare : 0,
		.text = std::move(text),
	};
	if (provider->supportsMessageId()) {
		return result;
	}
	if (result.msgId) {
		if (const auto i = peer->owner().message(peer, MsgId(result.msgId))) {
			result.text = i->originalText();
		}
		result.msgId = 0;
	}
	return result;
}

} // namespace Ui
