#include "nx/settings/security_settings_section.h"
#include "nx/settings/settings_row.h"

#include "core/application.h"
#include "core/file_utilities.h"
#include "core/launcher.h"
#include "nx/profile/device_profile.h"
#include "nx/settings/general_settings.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "storage/localstorage.h"
#include "ui/boxes/confirm_box.h"
#include "ui/widgets/buttons.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

#include <QtCore/QJsonObject>

namespace Nx::Settings {
namespace {

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

class SecuritySection final : public ::Settings::Section<SecuritySection> {
public:

	SecuritySection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	[[nodiscard]] rpl::producer<QString> title() override;

};

SecuritySection::SecuritySection(
		QWidget *parent,
		not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, [](
			not_null<Ui::VerticalLayout*> container,
			not_null<Window::SessionController*> controller,
			Fn<void(::Settings::Type)> showOther,
			rpl::producer<>) {
		auto builder = ::Settings::Builder::SectionBuilder(
			::Settings::Builder::WidgetContext{
				.container = container,
				.controller = controller,
				.showOther = std::move(showOther),
			});
		const auto enabled = Profile::EncryptionEnabled();
		builder.addSkip();
		AddSettingsRow(builder, {
			.id = u"nx/security/encryption"_q,
			.title = rpl::single(Label(
				u"Шифрование данных"_q,
				u"Data encryption"_q)),
			.toggled = rpl::single(enabled),
			.toggleLocked = true,
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = enabled
						? Label(
							u"Отключить шифрование? Данные профиля будут храниться "
							"без защиты системным ключом. NX перезапустится "
							"для переноса данных."_q,
							u"Disable encryption? Profile data will no longer be "
							"protected by the system key. NX will restart "
							"to convert the saved data."_q)
						: Label(
							u"Включить шифрование? NX перезапустится и защитит "
							"сохранённые данные ключом этого устройства."_q,
							u"Enable encryption? NX will restart and protect "
							"the saved data with this device's key."_q),
					.confirmed = [=] {
						Local::writeSettings();
						if (Profile::RequestEncryptionChange(
								cWorkingDir() + u"tdata/"_q,
								!enabled)) {
							Core::Restart();
						} else {
							controller->show(Ui::MakeInformBox(Label(
								u"Не удалось изменить режим шифрования. "
								"Данные сохранены."_q,
								u"Could not change encryption mode. "
								"Your data was preserved."_q)));
						}
					},
					.confirmText = Label(
						u"Применить и перезапустить"_q,
						u"Apply and restart"_q),
				}));
			},
			.keywords = { u"encryption"_q, u"шифрование"_q, u"security"_q },
		});
		builder.addDividerText(rpl::single(Label(
			u"Защищает локальный профиль, настройки, темы и фон. "
			"При включении данные доступны только с системным ключом "
			"этого устройства. Изменение применяется ко всем аккаунтам "
			"в приложении."_q,
			u"Protects the local profile, settings, themes and wallpapers. "
			"When enabled, saved data requires this device's system key. "
			"The choice applies to all accounts in this app."_q)));
	});
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> SecuritySection::title() {
	return rpl::single(Label(u"Безопасность"_q, u"Security"_q));
}

} // namespace

void AddSecuritySectionButton(::Settings::Builder::SectionBuilder &builder) {
	builder.addSectionButton({
		.title = rpl::single(Label(u"Безопасность"_q, u"Security"_q)),
		.targetSection = SecuritySection::Id(),
		.icon = { &st::menuIconLock },
		.keywords = { u"security"_q, u"encryption"_q, u"безопасность"_q },
	});
}

} // namespace Nx::Settings
