/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <translate_provider.h>

#include <QtCore/QByteArray>

class PeerData;
class History;
struct MsgId;

namespace Main {
class Session;
} // namespace Main

namespace Ui {

[[nodiscard]] std::unique_ptr<TranslateProvider> CreateTranslateProvider(
	not_null<Main::Session*> session,
	Fn<QString()> ref = nullptr);

[[nodiscard]] auto CreateAutomaticTranslateProvider(
	not_null<Main::Session*> session,
	not_null<History*> history)
-> std::unique_ptr<TranslateProvider>;

[[nodiscard]] rpl::producer<> AutomaticTranslateProviderChanges(
	not_null<Main::Session*> session,
	not_null<PeerData*> peer);

[[nodiscard]] QByteArray AutomaticTranslateProviderCacheTag(
	not_null<Main::Session*> session,
	not_null<PeerData*> peer);

[[nodiscard]] TranslateProviderRequest PrepareTranslateProviderRequest(
	not_null<TranslateProvider*> provider,
	not_null<PeerData*> peer,
	MsgId msgId,
	TextWithEntities text);

} // namespace Ui
