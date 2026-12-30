#include "unigram/settings/unigram_settings.h"

#include "boxes/stickers_box.h"
#include "lang/lang_keys.h"
#include "unigram/settings/app_updates.h"
#include "unigram/settings/chat_settings_section.h"
#include "unigram/settings/cloud_sync_box.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/general_settings_section.h"
#include "unigram/settings/ghost_settings_section.h"
#include "unigram/settings/premium_settings_section.h"
#include "unigram/settings/security_settings_section.h"
#include "unigram/settings/server_sync_section.h"
#include "unigram/settings/translation_settings_box.h"
#include "unigram/proxy/xray_settings.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "settings/settings_search.h"
#include "settings/sections/settings_main.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Unigram::Settings {
namespace {

using ::Settings::Builder::SectionBuilder;

QString RootTitle() {
	return General::Localized({
		{ u"ru"_q, u"Настройки Unigram"_q },
		{ u"en"_q, u"Unigram settings"_q },
	});
}

class Root final : public ::Settings::Section<Root> {
public:
	Root(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
	void fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) override;

private:
	void setupContent();

};

const auto kRootSection = ::Settings::Builder::BuildHelper({
	.id = Root::Id(),
	.parentId = ::Settings::MainId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::unigramSettingsMenuIcon,
	.localizedTitle = RootTitle,
}, [](SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addSectionButton({
		.title = tr::lng_dlg_filter(),
		.targetSection = ::Settings::Search::Id(),
		.icon = { &st::menuIconSearch },
		.keywords = { u"nx"_q, u"search"_q, u"поиск"_q },
	});
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({
		.id = u"unigram/features"_q,
		.title = rpl::single(General::Localized({
			{ u"ru"_q, u"Возможности Unigram"_q },
			{ u"en"_q, u"Unigram features"_q },
		})),
	});
	AddGeneralSectionButton(builder);
	AddTranslationSectionButton(builder);
	AddChatSectionButton(builder);
	AddGhostSectionButton(builder);
	AddPremiumSectionButton(builder);
	AddSecuritySectionButton(builder);
	if (controller) {
		AddXraySectionButton(builder, controller);
		AddCloudSettingsSectionButton(builder, controller);
	}
	builder.add([](const ::Settings::Builder::BuildContext &context) {
		const auto search = std::get_if<::Settings::Builder::SearchContext>(&context);
		if (!search) return;
		search->entries->push_back({
			.id = u"unigram/cloud"_q,
			.title = General::Localized({
				{ u"ru"_q, u"Облачные настройки"_q },
				{ u"en"_q, u"Cloud settings"_q },
			}),
			.keywords = { u"cloud"_q, u"sync"_q, u"синхронизация"_q, u"перенос"_q, u"экспорт"_q, u"импорт"_q },
			.icon = { &st::unigramCloudMenuIcon },
			.activate = ShowCloudSettings,
		});
		search->entries->push_back({
			.id = u"unigram/sync"_q,
			.title = General::Localized({
				{ u"ru"_q, u"Сервер синхронизации"_q },
				{ u"en"_q, u"Sync server"_q },
			}),
			.keywords = { u"server"_q, u"сервер"_q, u"VPS"_q, u"SSH"_q, u"TLS"_q, u"пинг"_q, u"ping"_q, u"подключение"_q, u"автообмен"_q },
			.icon = { &st::unigramCloudMenuIcon },
			.activate = ShowServerSync,
		});
	});
	if (General::Bool(u"ShowStickersRowToplevel"_q)) {
		builder.addButton({
			.id = u"unigram/stickers"_q,
			.title = tr::lng_stickers_you_have(),
			.icon = { &st::menuIconStickers },
			.onClick = [=] {
				controller->show(Box<StickersBox>(
					controller->uiShow(),
					StickersBox::Section::Installed));
			},
		});
	}
	Unigram::Updates::AddControls(builder);
});

Root::Root(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> Root::title() {
	return rpl::single(RootTitle());
}

void Root::fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) {
	addAction(
		General::Localized({
			{ u"ru"_q, u"Облачные настройки"_q },
			{ u"en"_q, u"Cloud settings"_q },
		}),
		[=] { ShowCloudSettings(controller()); },
		&st::unigramCloudMenuIcon);
}

void Root::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kRootSection.build);
	Ui::ResizeFitChild(this, content);
}

} // namespace

void AddMainSectionButton(::Settings::Builder::SectionBuilder &builder) {
	builder.addSectionButton({
		.title = rpl::single(RootTitle()),
		.targetSection = RootId(),
		.icon = { &st::unigramSettingsMenuIcon },
		.keywords = { u"unigram"_q, u"nx"_q, u"settings"_q, u"настройки"_q },
	});
}

::Settings::Type RootId() {
	return Root::Id();
}

} // namespace Unigram::Settings
