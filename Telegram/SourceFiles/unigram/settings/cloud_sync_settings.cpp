#include "unigram/settings/cloud_sync_settings.h"

#include "core/application.h"
#include "core/core_settings.h"
#include "crl/crl_on_main.h"
#include "main/main_session.h"
#include "unigram/settings/bot_sync.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_wire.h"
#include "unigram/settings/settings_transfer.h"
#include "rpl/event_stream.h"
#include "storage/localstorage.h"

namespace Unigram::CloudSync {
namespace {

rpl::event_stream<> Changed;

std::string PreferenceKey(not_null<Main::Session*> session) {
	return "nx-cloud-sync-server-"
		+ ServerSync::Wire::Scope(SettingsTransfer::Account(session)).toStdString();
}

} // namespace

Backend CurrentBackend(not_null<Main::Session*> session) {
	return Core::App().settings().readPref<bool>(PreferenceKey(session), false)
		? Backend::Server : Backend::Bot;
}

QString BackendTitle(not_null<Main::Session*> session) {
	return CurrentBackend(session) == Backend::Server
		? General::Localized({ { u"ru"_q, u"Свой сервер"_q }, { u"en"_q, u"Own server"_q } })
		: General::Localized({ { u"ru"_q, u"Бот Telegram"_q }, { u"en"_q, u"Telegram bot"_q } });
}

rpl::producer<> BackendChanges() {
	return Changed.events();
}

void SelectBackend(
		not_null<Main::Session*> session,
		Backend backend,
		Fn<void(bool)> done) {
	const auto key = PreferenceKey(session);
	const auto save = crl::guard(session, [=] {
		const auto previous = Core::App().settings().readPref<bool>(key, false);
		Core::App().settings().writePref<bool>(key, backend == Backend::Server);
		if (!Local::writeSettingsForImport()) {
			Core::App().settings().writePref<bool>(key, previous);
			done(false);
			return;
		}
		Changed.fire({});
		done(true);
	});
	if (backend == Backend::Bot) {
		ServerSync::SetHistoryEnabled(
			session,
			false,
			crl::guard(session, [=](ServerSync::Result result) {
				if (result.message != u"history_paused"_q) { done(false); return; }
				if (!ServerSync::Enabled(session)) { save(); return; }
				ServerSync::SetEnabled(session, false, crl::guard(session, [=](ServerSync::Result paused) {
					if (paused.message == u"paused"_q) save(); else done(false);
				}));
			}));
	} else {
		if (!BotSync::Enabled(session) && !BotSync::ReceiveEnabled(session)) {
			save();
			return;
		}
		BotSync::SetEnabled(
			session,
			false,
			nullptr,
			crl::guard(session, [=](BotSync::Result result) {
				if (result.message != u"automatic_off"_q) {
					done(false);
					return;
				}
				BotSync::SetReceiveEnabled(
					session,
					false,
					nullptr,
					crl::guard(session, [=](BotSync::Result received) {
						if (received.message == u"receive_off"_q) {
							save();
						} else {
							done(false);
						}
					}));
			}));
	}
}

} // namespace Unigram::CloudSync
