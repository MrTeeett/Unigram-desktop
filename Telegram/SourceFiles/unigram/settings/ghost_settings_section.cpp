#include "unigram/settings/ghost_settings_section.h"

#include "data/data_peer.h"
#include "data/data_session.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "unigram/settings/cloud_sync_box.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/ghost_mode.h"
#include "unigram/settings/unigram_settings.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/layers/generic_box.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;
namespace Policy = Ghost::Contract;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title() { return Label(u"Режим призрака"_q, u"Ghost mode"_q); }

template <typename Callback>
auto Value(not_null<Main::Session*> session, Callback callback) {
	const auto account = SettingsTransfer::Account(session);
	return rpl::single(callback()) | rpl::then(Ghost::Changes()
		| rpl::filter([=](const Ghost::Account &changed) { return account.matches(changed); })
		| rpl::map([=](const Ghost::Account &) { return callback(); }));
}

void Change(
		not_null<Window::SessionController*> controller,
		Fn<void(Ghost::Config&)> edit) {
	auto config = Ghost::Get(&controller->session());
	edit(config);
	if (config.locked == Policy::kAll) {
		controller->showToast(Label(u"Оставьте хотя бы одну незакреплённую опцию"_q, u"Leave at least one option unpinned"_q));
	} else if (!Ghost::Set(&controller->session(), config)) {
		controller->showToast(Label(u"Не удалось сохранить режим призрака"_q, u"Could not save ghost mode"_q));
	}
}

QString PeerTitle(not_null<Main::Session*> session, std::string_view key) {
	const auto colon = key.find(':');
	const auto kind = key.substr(0, colon);
	const auto bare = Policy::Number(key.substr(colon + 1));
	if (!bare) return Label(u"Чат"_q, u"Chat"_q);
	if (kind != "secret") {
		const auto id = kind == "user" ? PeerId(UserId(*bare)) : kind == "chat" ? PeerId(ChatId(*bare)) : PeerId(ChannelId(*bare));
		if (const auto peer = session->data().peerLoaded(id)) return peer->name();
	}
	return (kind == "user" ? Label(u"Пользователь "_q, u"User "_q)
		: kind == "channel" ? Label(u"Канал "_q, u"Channel "_q)
		: kind == "secret" ? Label(u"Секретный чат "_q, u"Secret chat "_q)
		: Label(u"Группа "_q, u"Group "_q)) + QString::number(*bare);
}

void ExceptionsContent(
		not_null<Ui::GenericBox*> box,
		not_null<Window::SessionController*> controller,
		const std::string &peer) {
	box->setTitle(Label(u"Исключения режима призрака"_q, u"Ghost mode exceptions"_q));
	const auto session = &controller->session();
	auto builder = Builder(::Settings::Builder::WidgetContext{
		.container = box->verticalLayout(), .controller = controller, .showOther = [](auto) {},
	});
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(PeerTitle(session, peer)));
	for (const auto typing : { false, true }) {
		AddSettingsRow(builder, {
			.id = typing ? u"unigram/ghost/typing-exception"_q : u"unigram/ghost/read-exception"_q,
			.title = rpl::single(typing
				? Label(u"Разрешать индикаторы ввода"_q, u"Allow typing indicators"_q)
				: Label(u"Разрешать отправку прочтения"_q, u"Allow read receipts"_q)),
			.toggled = Value(session, [=] { return Ghost::Get(session).excludes(peer, typing); }),
			.toggleLocked = true,
			.onClick = [=] {
				Change(controller, [=](Ghost::Config &config) {
					const auto flag = typing ? 2 : 1;
					auto value = config.exceptions[peer] ^ flag;
					if (value) config.exceptions[peer] = value; else config.exceptions.erase(peer);
				});
			},
		});
	}
	AddSettingsRow(builder, {
		.id = u"unigram/ghost/remove-exception"_q,
		.title = rpl::single(Label(u"Удалить исключения"_q, u"Remove exceptions"_q)),
		.onClick = [=] { Change(controller, [=](Ghost::Config &config) { config.exceptions.erase(peer); }); },
	});
	builder.addDividerText(rpl::single(Label(
		u"Исключения действуют для сообщений и историй этого чата и синхронизируются с устройствами этого аккаунта."_q,
		u"Exceptions apply to this chat's messages and stories and sync with this account's devices."_q)));
	box->addButton(rpl::single(Label(u"Закрыть"_q, u"Close"_q)), [=] { box->closeBox(); });
}

void ShowExceptions(not_null<Window::SessionController*> controller, std::string peer) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		ExceptionsContent(box, controller, peer);
	}));
}

class GhostSection final : public ::Settings::Section<GhostSection> {
public:
	GhostSection(QWidget *parent, not_null<Window::SessionController*> controller);
	[[nodiscard]] rpl::producer<QString> title() override;

};

void Content(Builder &builder) {
	const auto controller = builder.controller();
	const auto session = builder.session();
	const auto container = builder.container();
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(Title()));
	AddSettingsRow(builder, {
		.id = u"unigram/ghost/enabled"_q,
		.title = rpl::single(Label(u"Включить режим призрака"_q, u"Enable ghost mode"_q)),
		.label = Value(session, [=] { return Ghost::Status(Ghost::Get(session)); }),
		.toggled = Value(session, [=] { return Ghost::Get(session).active(); }),
		.toggleLocked = true,
		.onClick = [=] { Change(controller, [](Ghost::Config &config) { config = config.toggle(!config.active()); }); },
	});
	const auto options = std::array{
		std::pair{Policy::kRead, Label(u"Не отправлять прочтение сообщений"_q, u"Hide message read receipts"_q)},
		std::pair{Policy::kStories, Label(u"Не отправлять просмотры историй"_q, u"Hide story views"_q)},
		std::pair{Policy::kOnline, Label(u"Не отправлять онлайн-статус"_q, u"Hide online status"_q)},
		std::pair{Policy::kTyping, Label(u"Не отправлять индикаторы ввода"_q, u"Hide typing indicators"_q)},
		std::pair{Policy::kAutoOffline, Label(u"Автоматический офлайн после отправки"_q, u"Automatically go offline after sending"_q)},
	};
	for (const auto &[flag, title] : options) {
		const auto row = AddSettingsRow(builder, {
			.id = u"unigram/ghost/option/"_q + QString::number(flag),
			.title = rpl::single(title),
			.label = Value(session, [=] { return (Ghost::Get(session).locked & flag)
				? Label(u"Закреплено"_q, u"Pinned"_q) : QString(); }),
			.toggled = Value(session, [=] { return Ghost::Get(session).hides(flag); }),
			.toggleLocked = true,
			.onClick = [=] { Change(controller, [=](Ghost::Config &config) { if (!(config.locked & flag)) config.mask ^= flag; }); },
		});
		if (row) {
			row->setContextMenuPolicy(Qt::CustomContextMenu);
			QObject::connect(row, &QWidget::customContextMenuRequested, row, [=] {
				Change(controller, [=](Ghost::Config &config) { config.locked ^= flag; });
			});
		}
	}
	builder.addDividerText(rpl::single(Label(
		u"Нажмите правой кнопкой на опцию, чтобы закрепить или открепить её. Общий переключатель сохраняет закреплённые опции."_q,
		u"Right click an option to pin or unpin it. The main switch preserves pinned options."_q)));
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(Label(u"После отправки"_q, u"After sending"_q)));
	AddSettingsRow(builder, {
		.id = u"unigram/ghost/read-after-send"_q,
		.title = rpl::single(Label(u"Отмечать чат прочитанным после отправки"_q, u"Mark the chat read after sending"_q)),
		.toggled = Value(session, [=] { return Ghost::Get(session).readAfterSend; }),
		.toggleLocked = true,
		.onClick = [=] { Change(controller, [](Ghost::Config &config) { config.readAfterSend = !config.readAfterSend; }); },
	});
	builder.addDividerText(rpl::single(Label(
		u"При отправке сообщения прочтение этого чата будет передано собеседнику, даже если скрыто обычное прочтение."_q,
		u"Sending a message shares this chat's read receipt even when normal read receipts are hidden."_q)));
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(Label(u"Исключения для чатов"_q, u"Chat exceptions"_q)));
	if (container) {
		const auto list = container->add(object_ptr<Ui::VerticalLayout>(container));
		const auto refresh = [=] {
			list->clear();
			for (const auto &[peer, flags] : Ghost::Get(session).exceptions) {
				list->add(object_ptr<SettingsRow>(list, rpl::single(PeerTitle(session, peer))))->addClickHandler([=] { ShowExceptions(controller, peer); });
			}
		};
		Ghost::Changes() | rpl::on_next(refresh, list->lifetime());
		refresh();
	}
	builder.addDividerText(rpl::single(Label(
		u"Чтобы добавить исключение, откройте меню нужного чата → «Режим призрака». Опции и исключения текущего аккаунта применяются на других устройствах автоматически при включённой синхронизации."_q,
		u"To add an exception, open the chat menu → Ghost mode. This account's options and exceptions apply automatically on other devices when sync is enabled."_q)));
	AddSettingsRow(builder, {
		.id = u"unigram/ghost/sync"_q,
		.title = rpl::single(Label(u"Настроить синхронизацию"_q, u"Set up synchronization"_q)),
		.onClick = [=] { ShowCloudSettings(controller); },
	});
}

const auto kSection = ::Settings::Builder::BuildHelper({
	.id = GhostSection::Id(),
	.parentId = RootId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::unigramGhostMenuIcon,
	.localizedTitle = Title,
}, Content);

GhostSection::GhostSection(QWidget *parent, not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kSection.build);
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> GhostSection::title() { return rpl::single(Title()); }

} // namespace

void AddGhostSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(Title()),
		.targetSection = GhostSection::Id(),
		.icon = { &st::unigramGhostMenuIcon },
		.keywords = { u"ghost"_q, u"призрак"_q, u"privacy"_q, u"online"_q },
	});
}

void ShowGhostSettings(not_null<Window::SessionController*> controller) {
	controller->showSettings(GhostSection::Id());
}

void ShowGhostChatExceptions(
		not_null<Window::SessionController*> controller,
		not_null<PeerData*> peer) {
	ShowExceptions(controller, Ghost::PeerKey(peer));
}

} // namespace Unigram::Settings
