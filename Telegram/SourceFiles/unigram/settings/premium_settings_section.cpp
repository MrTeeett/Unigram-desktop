#include "unigram/settings/premium_settings_section.h"

#include "chat_helpers/compose/compose_show.h"
#include "main/main_session.h"
#include "lang/lang_keys.h"
#include "unigram/settings/chat_settings_section.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/local_folders.h"
#include "unigram/settings/unigram_settings.h"
#include "settings/sections/settings_folders.h"
#include "unigram/settings/quick_replies_box.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer.h"
#include "unigram/settings/translation_settings_box.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"

#include <array>
#include <utility>

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;
namespace Policy = Premium::Contract;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title() { return Label(u"Премиум"_q, u"Premium"_q); }

template <typename Callback>
auto Value(not_null<Main::Session*> session, Callback callback) {
	const auto account = SettingsTransfer::Account(session);
	return rpl::single(callback()) | rpl::then(Premium::Changes()
		| rpl::filter([=](const Premium::Account &changed) { return account.matches(changed); })
		| rpl::map([=] { return callback(); }));
}

void Change(not_null<Window::SessionController*> controller, Fn<void(Premium::Config&)> edit) {
	auto config = Premium::Get(&controller->session());
	edit(config);
	if (!Premium::Set(&controller->session(), config)) {
		controller->showToast(Label(u"Не удалось сохранить настройки"_q, u"Could not save settings"_q));
	}
}

class PremiumSection final : public ::Settings::Section<PremiumSection> {
public:
	PremiumSection(QWidget *parent, not_null<Window::SessionController*> controller);
	[[nodiscard]] rpl::producer<QString> title() override;

};

void Content(Builder &builder) {
	const auto controller = builder.controller();
	const auto session = builder.session();
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(Label(u"Локальный Premium"_q, u"Local Premium"_q)));
	AddSettingsRow(builder, {
		.id = u"unigram/premium/enabled"_q,
		.title = rpl::single(Label(u"Включить локальный Premium"_q, u"Enable local Premium"_q)),
		.toggled = Value(session, [=] { return Premium::Get(session).enabled; }),
		.toggleLocked = true,
		.onClick = [=] { Change(controller, [](Premium::Config &c) { c.enabled = !c.enabled; }); },
	});
	builder.addDividerText(rpl::single(Label(
		u"Оформление видно на ваших устройствах Unigram. Выбирайте статус и цвета в обычных настройках профиля Telegram."_q,
		u"Appearance is visible on your Unigram devices. Choose status and colors in Telegram's normal profile settings."_q)));
	const auto options = std::array{
		std::pair{Policy::kBadge, Label(u"Значок Premium"_q, u"Premium badge"_q)},
		std::pair{Policy::kStatus, Label(u"Эмодзи-статус"_q, u"Emoji status"_q)},
		std::pair{Policy::kColors, Label(u"Цвета и фоновые эмодзи"_q, u"Colors and background emojis"_q)},
		std::pair{Policy::kAnimatedAvatars, Label(u"Анимированные аватары"_q, u"Animated avatars"_q)},
		std::pair{Policy::kHideSponsored, Label(u"Скрывать спонсорские вставки"_q, u"Hide sponsored inserts"_q)},
	};
	for (const auto &[flag, title] : options) {
		AddSettingsRow(builder, {
			.id = u"unigram/premium/option/"_q + QString::number(flag),
			.title = rpl::single(title),
			.toggled = Value(session, [=] { return (Premium::Get(session).flags & flag) != 0; }),
			.toggleLocked = true,
			.onClick = [=] { Change(controller, [=](Premium::Config &c) { c.flags ^= flag; }); },
		});
	}
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle(rpl::single(Label(u"Папки и список чатов"_q, u"Folders and chat list"_q)));
	AddSettingsRow(builder, {
		.id = u"unigram/premium/local-folders"_q,
		.title = rpl::single(Label(u"Локальные папки, закрепления и теги"_q, u"Local folders, pins and tags"_q)),
		.toggled = Value(session, [=] { return LocalFolders::Enabled(session); }),
		.toggleLocked = true,
		.onClick = [=] {
			if (!LocalFolders::SetEnabled(session, !LocalFolders::Enabled(session))) controller->showToast(Label(
				u"Не удалось изменить локальные папки. Дождитесь загрузки чатов и папок."_q,
				u"Could not change local folders. Wait for your chats and folders to load."_q));
		},
	});
	builder.addSectionButton({
		.title = rpl::single(Label(u"Настроить папки и теги"_q, u"Edit folders and tags"_q)),
		.targetSection = ::Settings::FoldersId(),
		.icon = { &st::menuIconShowInFolder },
	});
	builder.addDividerText(rpl::single(Label(
		u"Настраиваются через обычные экраны Telegram. Изменения остаются в Unigram даже с официальным Premium. При первом включении создаётся локальная копия текущих папок и закреплений."_q,
		u"Use Telegram's normal screens. Changes stay in Unigram even with official Premium. The first activation creates a local copy of your current folders and pins."_q)));
	builder.addSubsectionTitle(rpl::single(Label(u"Редакторы сообщений"_q, u"Message editors"_q)));
	for (const auto &[flag, title] : std::array{
		std::pair{Policy::kEditor, Label(u"Расширенный редактор (бета)"_q, u"Expanded editor (beta)"_q)},
		std::pair{Policy::kAutoConvert, Label(u"Автопреобразование без Premium"_q, u"Auto-convert without Premium"_q)},
		std::pair{Policy::kAiEditor, Label(u"AI Editor: переводчик Unigram"_q, u"AI Editor: Unigram translator"_q)},
	}) {
		AddSettingsRow(builder, {
			.id = u"unigram/premium/editor/"_q + QString::number(flag),
			.title = rpl::single(title),
			.toggled = Value(session, [=] { return Premium::Get(session).has(flag); }),
			.toggleLocked = true,
			.onClick = [=] { Change(controller, [=](Premium::Config &c) { c.flags ^= flag; }); },
		});
	}
	AddTranslationSectionButton(builder);
	builder.addDividerText(rpl::single(Label(
		u"Редактор доступен без подписки. Разбор Markdown и преобразование таблиц находятся в бета-тестировании. Блоки, требующие серверного Premium, можно преобразовать в обычный текст."_q,
		u"The editor works without a subscription. Markdown parsing and table conversion are in beta. Blocks that require server Premium can be converted to ordinary text."_q)));
	builder.addDividerText(rpl::single(Label(
		u"Автопреобразование отправляет обычный текст при нажатии «Отправить», без предложения подписки. Работает без официального Premium; вложения не удаляются автоматически."_q,
		u"Automatic conversion sends ordinary text when you click Send, without a subscription prompt. It applies without official Premium; attachments are not removed automatically."_q)));
	builder.addDividerText(rpl::single(Label(
		u"Перевод использует выбранный провайдер Unigram. Стили, исправление текста, добавление эмодзи и локальная нейросеть — планируются."_q,
		u"Translation uses your selected Unigram provider. Styles, proofreading, emojify and an on-device model are planned."_q)));
	AddPremiumChatSettings(builder);
	AddSettingsRow(builder, {
		.id = u"unigram/premium/quick-replies"_q,
		.title = rpl::single(Label(u"Локальные быстрые ответы"_q, u"Local quick replies"_q)),
		.onClick = [=] { Premium::ShowQuickReplies(controller->uiShow()); },
	});
	AddSettingsRow(builder, {
		.id = u"unigram/premium/reset"_q,
		.title = rpl::single(Label(u"Сбросить локальное оформление"_q, u"Reset local appearance"_q)),
		.onClick = [=] { Change(controller, [](Premium::Config &c) {
			const auto editorFlags = Policy::kEditor | Policy::kAiEditor | Policy::kAutoConvert;
			const auto editors = c.flags & editorFlags;
			c = Premium::Config();
			c.flags = (c.flags & ~editorFlags) | editors;
		}); },
	});
}

const auto kSection = ::Settings::Builder::BuildHelper({
	.id = PremiumSection::Id(),
	.parentId = RootId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::menuIconPremium,
	.localizedTitle = Title,
}, Content);

PremiumSection::PremiumSection(QWidget *parent, not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kSection.build);
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> PremiumSection::title() { return rpl::single(Title()); }

} // namespace

void AddPremiumSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(Title()),
		.targetSection = PremiumSection::Id(),
		.icon = { &st::menuIconPremium },
		.keywords = { u"premium"_q, u"премиум"_q, u"редактор"_q, u"editor"_q },
	});
}

} // namespace Unigram::Settings
