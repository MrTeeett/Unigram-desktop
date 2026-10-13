#include "nx/settings/cloud_sync_box.h"

#include "nx/settings/bot_sync.h"
#include "nx/settings/bot_sync_section.h"
#include "nx/settings/cloud_sync_settings.h"
#include "nx/settings/general_settings.h"
#include "nx/settings/server_sync.h"
#include "nx/settings/server_sync_section.h"
#include "nx/settings/settings_row.h"
#include "nx/settings/settings_transfer_section.h"
#include "settings/settings_builder.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/painter.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtGui/QPaintEvent>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Nx::Settings {
namespace {

class CloudHeader final : public Ui::RpWidget {
public:

	explicit CloudHeader(QWidget *parent);

protected:

	void paintEvent(QPaintEvent *event) override;
	int resizeGetHeight(int width) override;

};

CloudHeader::CloudHeader(QWidget *parent)
: RpWidget(parent) {
}

void CloudHeader::paintEvent(QPaintEvent *event) {
	auto p = Painter(this);
	p.fillRect(event->rect(), st::activeButtonBg);
	st::nxCloudHeroIcon.paint(
		p,
		(width() - st::nxCloudHeroIcon.width()) / 2,
		(height() - st::nxCloudHeroIcon.height()) / 2,
		width());
}

int CloudHeader::resizeGetHeight(int) {
	return st::nxCloudHeaderHeight;
}

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString CheckTime(not_null<Window::SessionController*> controller) {
	const auto checked = BotSync::LastCheck(&controller->session());
	return Label(u"Последняя проверка: "_q, u"Last check: "_q)
		+ (checked
			? QLocale().toString(
				QDateTime::fromMSecsSinceEpoch(checked),
				QLocale::ShortFormat)
			: Label(u"ещё не выполнялась"_q, u"not checked yet"_q));
}

} // namespace

void ShowCloudSettings(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto session = &controller->session();
		const auto server = CloudSync::CurrentBackend(session)
			== CloudSync::Backend::Server;
		box->setWidth(st::boxWideWidth);
		box->setNoContentMargin(true);
		box->addRow(object_ptr<CloudHeader>(box), style::margins());
		box->addSkip(st::nxCloudContentSkip);
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			Label(u"Облачные настройки"_q, u"Cloud settings"_q),
			st::boxTitle));
		box->addSkip(st::nxCloudContentSkip);
		box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			server
				? Label(
					u"Сохраните выбранные настройки NX на своём сервере."_q,
					u"Save your selected NX settings on your server."_q)
				: Label(
					u"Сохраните выбранные настройки NX в облаке Telegram."_q,
					u"Save your selected NX settings in Telegram's cloud."_q),
			st::boxLabel));
		box->addSkip(st::nxCloudContentSkip);
		const auto sync = box->addRow(object_ptr<Ui::RoundButton>(
			box,
			rpl::single(Label(
				u"Синхронизировать с облаком"_q,
				u"Sync with cloud"_q)),
			st::nxCloudSyncButton));
		box->verticalLayout()->widthValue() | rpl::on_next([=](int width) {
			sync->setFullWidth(std::max(
				1,
				width - st::boxRowPadding.left() - st::boxRowPadding.right()));
		}, sync->lifetime());
		const auto restore = box->addRow(
			object_ptr<SettingsRow>(
				box,
				rpl::single(Label(
					u"Восстановить из облака"_q,
					u"Restore from cloud"_q)),
				nullptr,
				nullptr,
				nullptr,
				false,
				&st::nxCloudActionButton),
			style::margins());
		const auto clear = box->addRow(
			object_ptr<SettingsRow>(
				box,
				rpl::single(Label(
					u"Очистить облачные данные"_q,
					u"Clear cloud data"_q)),
				nullptr,
				nullptr,
				nullptr,
				false,
				&st::settingsAttentionButton),
			style::margins());
		const auto details = box->addRow(
			object_ptr<SettingsRow>(
				box,
				rpl::single(Label(
					u"Детальные настройки синхронизации"_q,
					u"Detailed sync settings"_q)),
				nullptr,
				nullptr,
				nullptr,
				false,
				&st::nxCloudActionButton),
			style::margins());
		const auto enabled = [=] {
			return server ? ServerSync::Enabled(session) : BotSync::Enabled(session);
		};
		const auto automatic = box->addRow(
			object_ptr<SettingsRow>(
				box,
				rpl::single(Label(u"Автосинхронизация"_q, u"Automatic sync"_q)),
				rpl::single(Label(
					u"Сохранять изменения выбранных настроек в облаке автоматически."_q,
					u"Automatically save changes to selected settings in the cloud."_q)),
				nullptr,
				rpl::single(enabled()) | rpl::then(
					(server ? ServerSync::StateChanges() : BotSync::StatusChanges())
						| rpl::map(enabled)),
				true,
				&st::settingsButtonNoIcon),
			style::margins());
		const auto status = box->addRow(object_ptr<Ui::FlatLabel>(
			box,
			QString(),
			st::nxCloudStatusLabel));
		const auto refresh = crl::guard(box, [=] {
			automatic->setChecked(enabled());
			status->setText(CloudSync::BackendTitle(session)
				+ (server ? QString()
					: u"\n"_q + BotCloudStatus(controller)
						+ u"\n"_q + CheckTime(controller)));
		});
		const auto perform = crl::guard(box, [=](BotCloudAction action) {
			if (server) {
				const auto serverAction = (action == BotCloudAction::Send)
					? ServerCloudAction::Send
					: (action == BotCloudAction::Restore)
					? ServerCloudAction::Restore
					: (action == BotCloudAction::Delete)
					? ServerCloudAction::Delete
					: ServerCloudAction::Automatic;
				PerformServerCloudAction(
					controller,
					serverAction,
					crl::guard(box, [=](QString message) {
						refresh();
						status->setText(CloudSync::BackendTitle(session)
							+ u"\n"_q + message);
					}));
			} else {
				PerformBotCloudAction(controller, action, refresh);
			}
		});
		sync->addClickHandler([=] { perform(BotCloudAction::Send); });
		restore->addClickHandler([=] { perform(BotCloudAction::Restore); });
		clear->addClickHandler([=] { perform(BotCloudAction::Delete); });
		automatic->addClickHandler([=] { perform(BotCloudAction::Automatic); });
		details->addClickHandler([=] {
			box->closeBox();
			ShowSettingsTransfer(controller);
		});
		(server ? ServerSync::StateChanges() : BotSync::StatusChanges())
			| rpl::on_next(refresh, box->lifetime());
		refresh();
		box->addButton(rpl::single(Label(u"Закрыть"_q, u"Close"_q)), [=] { box->closeBox(); });
	}));
}

void AddCloudSettingsSectionButton(
		::Settings::Builder::SectionBuilder &builder,
		not_null<Window::SessionController*> controller) {
	builder.addButton({
		.id = u"nx/cloud"_q,
		.title = rpl::single(Label(u"Облачные настройки"_q, u"Cloud settings"_q)),
		.icon = { &st::nxCloudMenuIcon },
		.onClick = [=] { ShowCloudSettings(controller); },
	});
}

} // namespace Nx::Settings
