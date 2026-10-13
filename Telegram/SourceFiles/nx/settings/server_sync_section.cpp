#include "nx/settings/server_sync_section.h"

#include "crl/crl_on_main.h"
#include "nx/settings/cloud_sync_settings.h"
#include "nx/settings/general_settings.h"
#include "nx/settings/chat_settings.h"
#include "nx/settings/bot_sync.h"
#include "nx/settings/server_sync.h"
#include "nx/settings/server_sync_pairing.h"
#include "nx/settings/settings_row.h"
#include "nx/settings/settings_transfer.h"
#include "qr/qr_generate.h"
#include "settings/settings_builder.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "window/window_session_controller.h"

#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Nx::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;
namespace SyncServer = ServerSync;
namespace Transfer = SettingsTransfer;
namespace File = Sync::File;
QString Label(const QString &ru,const QString &en) { return General::Localized({{u"ru"_q,ru},{u"en"_q,en}}); }
QString Title() { return Label(u"Сервер синхронизации"_q,u"Sync server"_q); }

class PairingQr final : public Ui::RpWidget {
public:
	PairingQr(QWidget *parent, const QString &code) : RpWidget(parent) {
		const auto data = Qr::Encode(code,Qr::Redundancy::Medium);
		constexpr auto quietModules = 4;
		const auto available = st::boxWideWidth-st::boxRowPadding.left()-st::boxRowPadding.right();
		const auto pixel = std::max(1,available/(data.size+2*quietModules))*style::DevicePixelRatio();
		const auto side = (data.size+2*quietModules)*pixel;
		_image = QImage(side,side,QImage::Format_ARGB32_Premultiplied);
		_image.fill(Qt::white);
		{
			auto painter = QPainter(&_image);
			for (auto y = 0; y != data.size; ++y) for (auto x = 0; x != data.size; ++x) {
				if (data.values[y*data.size+x]) painter.fillRect((x+quietModules)*pixel,(y+quietModules)*pixel,pixel,pixel,Qt::black);
			}
		}
		_image.setDevicePixelRatio(style::DevicePixelRatio());
		resize(available,available);
		paintRequest() | rpl::on_next([=] {
			auto painter = QPainter(this);
			const auto size = _image.size()/style::DevicePixelRatio();
			painter.drawImage(QPoint((width()-size.width())/2,(height()-size.height())/2),_image);
		},lifetime());
	}
	QAccessible::Role accessibilityRole() override { return QAccessible::Role::Graphic; }
	QString accessibilityName() override { return Label(u"QR подключения устройства"_q,u"Device pairing QR"_q); }
private:
	QImage _image;
};

void Input(not_null<Window::SessionController*> controller,const QString &title,Fn<void(QString)> done) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(title);
		const auto row = box->addRow(object_ptr<Ui::RpWidget>(box)); row->resize(row->width(),st::defaultInputField.heightMin);
		const auto field = Ui::CreateChild<Ui::PasswordInput>(row,st::defaultInputField,rpl::single(title));
		row->sizeValue() | rpl::on_next([=](QSize size) { field->resize(size.width(),field->height()); },row->lifetime());
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(rpl::single(Label(u"Продолжить"_q,u"Continue"_q)),[=] {
			const auto code = field->getLastText().trimmed();
			if (code.isEmpty() || code.size() > 32768) { field->showError(); return; }
			field->setText(QString()); box->closeBox(); done(code);
		});
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { box->closeBox(); });
	}));
}

QString Status(const QString &message) {
	if (message == u"history_enabled"_q) return Label(u"Синхронизация архива включена"_q,u"Message archive sync enabled"_q);
	if (message == u"history_paused"_q) return Label(u"Синхронизация архива выключена"_q,u"Message archive sync disabled"_q);
	if (message == u"history_server_only"_q) return Label(u"Архив доступен только через сервер"_q,u"Message archive sync requires the server"_q);
	if (message.startsWith(u"ping:"_q)) return Label(u"Сервер доступен: "_q,u"Server reachable: "_q)+message.mid(5)+u" ms"_q;
	if (message == u"connected"_q) return Label(
		u"Подключено. При первом включении автосинхронизация сохранит выбранные локальные настройки. Серверную копию можно сначала восстановить."_q,
		u"Connected. First-time automatic sync saves the selected local settings. You can restore the server copy beforehand."_q);
	if (message == u"synced"_q || message == u"applied"_q) return Label(u"Настройки синхронизированы"_q,u"Settings synchronized"_q);
	if (message == u"enabled"_q) return Label(u"Автоматическая синхронизация включена"_q,u"Automatic sync enabled"_q);
	if (message == u"paused"_q) return Label(u"Синхронизация приостановлена"_q,u"Sync paused"_q);
	if (message == u"cloud_cleared"_q) return Label(
		u"Облачные настройки и архивы очищены. Подключения и локальные данные сохранены; автоматический обмен выключен."_q,
		u"Cloud settings and archives cleared. Connections and local data are retained; automatic exchange is disabled."_q);
	if (message == u"clear_owner_required"_q) return Label(
		u"Очистить облачные настройки сервера можно только с главного устройства профиля."_q,
		u"Clear the server's cloud settings from the profile's main device."_q);
	if (message == u"disconnected"_q) return Label(u"Подключение забыто. Настройки приложения сохранены; можно подключиться заново."_q,u"Connection forgotten. App settings are retained; you can connect again."_q);
	if (message == u"invitation_expired"_q) return Label(u"Код больше не действует. Повторите добавление устройства, чтобы получить новый."_q,u"The code is no longer valid. Repeat Add a device to get a new one."_q);
	if (message == u"pairing_expired"_q) return Label(u"QR истёк. Откройте новый код и повторите сканирование."_q,u"The QR expired. Open a new code and scan again."_q);
	if (message == u"pairing_invalid"_q) return Label(u"Этот QR не подходит: проверьте срок действия и Telegram-аккаунт на обоих устройствах."_q,u"This QR is not valid. Check its expiry and the Telegram account on both devices."_q);
	if (message == u"pairing_sent"_q) return Label(u"Запрос подтверждён. Новое устройство подключится автоматически."_q,u"Request approved. The new device will connect automatically."_q);
	if (message == u"pairing_delivery_failed"_q) return Label(u"Не удалось передать ответ через «Избранное». Повторите подтверждение или используйте ручной код."_q,u"Could not deliver the reply through Saved Messages. Approve again or use a manual code."_q);
	if (message == u"review_required"_q) return Label(u"Проверьте изменения с сервера или явно отправьте локальные настройки."_q,u"Review server changes or explicitly publish local settings."_q);
	if (message == u"owner_required"_q) return Label(u"Добавьте устройство с главного устройства."_q,u"Add devices from the main device."_q);
	if (message == u"device_request_required"_q) return Label(u"Сначала создайте запрос этого устройства и подтвердите его на главном."_q,u"First create this device's request and approve it on the main device."_q);
	if (message == u"not_connected"_q) return Label(u"Сначала подключите сервер"_q,u"Connect a server first"_q);
	if (message == u"already_connected"_q) return Label(u"Это устройство уже подключено"_q,u"This device is already connected"_q);
	if (message == u"busy"_q) return Label(u"Дождитесь текущей операции"_q,u"Wait for the current operation"_q);
	if (message == u"unauthorized"_q || message == u"forbidden"_q || message == u"server_reset"_q || message == u"profile_deleted"_q || message == u"stale_epoch"_q) return Label(u"Доступ изменился. Синхронизация остановлена; проверьте профиль на главном устройстве."_q,u"Access changed. Sync stopped; check the profile on the main device."_q);
	return Label(u"Операция не завершена. Проверьте адрес сервера и доступ к защищённому хранилищу."_q,u"The operation did not complete. Check the server address and secure storage access."_q);
}

void Complete(not_null<Window::SessionController*> controller,SyncServer::Result result);

void ConnectQr(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Подключение по QR"_q,u"Connect by QR"_q)); box->setWidth(st::boxWideWidth);
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Создаётся запрос…"_q,u"Creating request…"_q),st::boxLabel));
		const auto waiting = new SyncServer::Pairing::Waiting(&controller->session(),box);
		box->addButton(rpl::single(Label(u"Без камеры — ручной код"_q,u"No camera — manual code"_q)),[=] {
			waiting->stop(); box->closeBox();
			SyncServer::DeviceRequest(&controller->session(),crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); }));
		});
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { waiting->stop(); box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { waiting->stop(); },box->lifetime());
		crl::on_main(box,[=] {
			waiting->start(crl::guard(box,[=](QString code) {
				text->setText(Label(u"На главном устройстве откройте сервер синхронизации и нажмите «Сканировать QR». Подтвердите подключение. QR действует 5 минут. Зашифрованный ответ придёт через «Избранное» и будет удалён автоматически."_q,
					u"Open Sync server on the main device and tap Scan QR. Approve the connection. This QR expires in 5 minutes. The encrypted reply is delivered through Saved Messages and deleted automatically."_q));
				box->addRow(object_ptr<PairingQr>(box,code));
			}),crl::guard(box,[=](SyncServer::Result result) {
				box->closeBox(); Complete(controller,std::move(result));
			}));
		});
	}));
}

void AddRequest(not_null<Window::SessionController*> controller, QString code, SyncServer::Callback done) {
	if (!code.startsWith(u"nxpair1:"_q)) { SyncServer::AddDevice(&controller->session(),std::move(code),std::move(done)); return; }
	try {
		const auto value = SyncServer::Pairing::Parse(&controller->session(),code);
		const auto device = (value[u"platform"_q] == u"android"_q) ? u"Android"_q : u"Desktop"_q;
		controller->show(Ui::MakeConfirmBox({
			.text = device+u" · "_q+value[u"device_id"_q].toString().left(8)+u"\n\n"_q+Label(
				u"Устройство получит доступ к выбранным настройкам этого Telegram-аккаунта. Зашифрованный ответ будет отправлен в «Избранное» и удалён автоматически."_q,
				u"The device will gain access to the selected settings for this Telegram account. An encrypted reply will be sent to Saved Messages and deleted automatically."_q),
			.confirmed = [=] { SyncServer::Pairing::Approve(&controller->session(),code,done); },
			.confirmText = Label(u"Подключить"_q,u"Connect"_q),
		}));
	} catch (...) { done({u"pairing_invalid"_q}); }
}
void Preview(not_null<Window::SessionController*> controller,File::Preview preview) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Изменения с сервера"_q,u"Changes from the server"_q)); box->setWidth(st::boxWideWidth);
		const auto approved = std::make_shared<std::set<std::string>>();
		for (const auto &change : preview.changes()) {
			const auto field = Sync::Contracts::Find(change.id); if (!field) continue;
			const auto title = Transfer::FieldTitle(*field);
			if (change.group == File::Group::Network || change.group == File::Group::Resources) {
				box->addRow(object_ptr<Ui::FlatLabel>(box,title+u": "_q+Label(u"требует отдельного применения"_q,u"requires separate application"_q),st::boxLabel)); continue;
			}
			const auto detail = title+u"\n"_q+Transfer::Display(*field,change.before)+u" → "_q+Transfer::Display(*field,change.after);
			const auto selected = change.group == File::Group::Preferences;
			const auto checkbox = box->addRow(object_ptr<Ui::Checkbox>(
				box,
				detail,
				selected,
				st::defaultBoxCheckbox));
			checkbox->setAllowTextLines(0);
			if (selected) {
				approved->insert(change.id);
			}
			checkbox->checkedChanges() | rpl::on_next([=](bool checked) { if (checked) approved->insert(change.id); else approved->erase(change.id); },checkbox->lifetime());
		}
		box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Общие настройки меняются во всём приложении. API-ключи скрыты. Снятые поля отключаются от синхронизации."_q,u"General settings affect the entire app. API keys are hidden. Unchecked fields are excluded from sync."_q),st::boxLabel));
		box->addButton(rpl::single(Label(u"Применить"_q,u"Apply"_q)),[=] {
			box->closeBox(); SyncServer::Apply(&controller->session(),preview,*approved,crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); }));
		});
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { box->closeBox(); });
	}));
}

void Complete(not_null<Window::SessionController*> controller,SyncServer::Result result) {
	if (result.preview) { Preview(controller,std::move(*result.preview)); return; }
	if (!result.code.isEmpty()) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(Title());
			box->addRow(object_ptr<Ui::FlatLabel>(box,result.message == u"device_request"_q
				? Label(u"Передайте запрос главному устройству."_q,u"Give this request to the main device."_q)
				: Label(u"Передайте код только устройству, запрос которого вы подтвердили. Код действует пять минут."_q,u"Give this code only to the device whose request you approved. It expires after five minutes."_q),st::boxLabel));
			box->addButton(rpl::single(Label(u"Копировать"_q,u"Copy"_q)),[=] { QGuiApplication::clipboard()->setText(result.code); box->closeBox(); });
			box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
		})); return;
	}
	controller->show(Ui::MakeInformBox(Status(result.message)));
}

} // namespace

void PerformServerCloudAction(
		not_null<Window::SessionController*> controller,
		ServerCloudAction action,
		Fn<void(QString)> changed) {
	const auto done = crl::guard(controller, [=](SyncServer::Result result) {
		if (changed) {
			changed(Status(result.message));
		}
		if (result.message == u"not_connected"_q) {
			ShowServerSync(controller);
		} else {
			Complete(controller, std::move(result));
		}
	});
	const auto start = [=] {
		if (action == ServerCloudAction::Delete) {
			SyncServer::ClearData(&controller->session(), done);
		} else if (action == ServerCloudAction::Automatic) {
			SyncServer::SetEnabled(
				&controller->session(),
				!SyncServer::Enabled(&controller->session()),
				done);
		} else {
			SyncServer::Synchronize(
				&controller->session(),
				true,
				action == ServerCloudAction::Send,
				done);
		}
	};
	if (action == ServerCloudAction::Automatic
		&& !SyncServer::Enabled(&controller->session())) {
		CloudSync::SelectBackend(
			&controller->session(),
			CloudSync::Backend::Server,
			crl::guard(controller, [=](bool success) {
				if (success) {
					start();
				} else {
					controller->show(Ui::MakeInformBox(Label(
						u"Не удалось сохранить способ синхронизации"_q,
						u"Could not save sync method"_q)));
				}
			}));
	} else if (action == ServerCloudAction::Send || action == ServerCloudAction::Delete) {
		controller->show(Ui::MakeConfirmBox({
			.text = action == ServerCloudAction::Delete
				? Label(
					u"Очистить настройки NX и архивы удалённых сообщений этого профиля на сервере? Подключения устройств, локальные настройки и сообщения сохранятся. Автосинхронизация и обмен архивом будут выключены."_q,
					u"Clear NX settings and deleted-message archives for this server profile? Device connections, local settings and messages are retained. Automatic settings and archive sync will be disabled."_q)
				: Label(
					u"Локальные значения выбранных настроек станут новыми изменениями на сервере."_q,
					u"Your selected local settings will become new changes on the server."_q),
			.confirmed = start,
			.confirmText = action == ServerCloudAction::Delete
				? Label(u"Очистить"_q, u"Clear"_q)
				: Label(u"Синхронизировать"_q, u"Sync"_q),
		}));
	} else {
		start();
	}
}

void ShowServerSync(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title()); box->setWidth(st::boxWideWidth);
		auto builder = Builder(::Settings::Builder::WidgetContext{.container = box->verticalLayout(),.controller = controller,.showOther = [](auto) {}});
		const auto done = crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); });
		const auto add = [&](const QString &id,const QString &title,Fn<void()> click) {
			AddSettingsRow(builder, {.id = id,.title = rpl::single(title),.onClick = std::move(click)});
		};
		add(u"nx/sync/qr"_q,Label(u"Подключить это устройство по QR"_q,u"Connect this device by QR"_q),[=] { ConnectQr(controller); });
		add(u"nx/sync/connect"_q,Label(u"Подключить по коду"_q,u"Connect using a code"_q),[=] { Input(controller,Label(u"Код подключения"_q,u"Connection code"_q),[=](QString code) { SyncServer::Connect(&controller->session(),std::move(code),done); }); });
		add(u"nx/sync/setup"_q,Label(u"Настроить сервер по SSH"_q,u"Set up a server over SSH"_q),[=] { ShowServerSetup(controller); });
		add(u"nx/sync/update"_q,Label(u"Обновить сервер синхронизации"_q,u"Update sync server"_q),[=] { ShowServerSetup(controller, ServerSetupMode::Update); });
		add(u"nx/sync/uninstall"_q,Label(u"Удалить службу синхронизации с VPS"_q,u"Remove the sync service from the VPS"_q),[=] { ShowServerSetup(controller, ServerSetupMode::Uninstall); });
		add(u"nx/sync/request"_q,Label(u"Создать запрос этого устройства"_q,u"Create this device's request"_q),[=] { SyncServer::DeviceRequest(&controller->session(),done); });
		add(u"nx/sync/add"_q,Label(u"Добавить устройство по коду"_q,u"Add a device using a code"_q),[=] { Input(controller,Label(u"Запрос нового устройства"_q,u"New device request"_q),[=](QString code) { AddRequest(controller,std::move(code),done); }); });
		add(u"nx/sync/ping"_q,Label(u"Пинг"_q,u"Ping"_q),[=] { SyncServer::Ping(&controller->session(),done); });
		add(u"nx/sync/review"_q,Label(u"Проверить изменения с сервера"_q,u"Review server changes"_q),[=] { SyncServer::Synchronize(&controller->session(),true,false,done); });
		add(u"nx/sync/publish"_q,Label(u"Отправить локальные настройки"_q,u"Publish local settings"_q),[=] {
			controller->show(Ui::MakeConfirmBox({.text = Label(u"Локальные значения выбранных полей, включая значения по умолчанию, станут новыми изменениями на сервере."_q,u"Selected local values, including defaults, become new changes on the server."_q),
				.confirmed = [=] { SyncServer::Synchronize(&controller->session(),true,true,done); },.confirmText = Label(u"Отправить"_q,u"Publish"_q)}));
		});
		add(u"nx/sync/automatic"_q,SyncServer::Enabled(&controller->session()) ? Label(u"Приостановить автообмен"_q,u"Pause automatic sync"_q) : Label(u"Включить автообмен"_q,u"Enable automatic sync"_q),[=] {
			box->closeBox(); SyncServer::SetEnabled(&controller->session(),!SyncServer::Enabled(&controller->session()),done);
		});
		const auto available = [=] { return CloudSync::CurrentBackend(&controller->session()) == CloudSync::Backend::Server && !BotSync::Enabled(&controller->session()) && !BotSync::ReceiveEnabled(&controller->session()) && Chats::Bool(u"EnableSaveDeletedMessages"_q); };
		const auto history = AddSettingsRow(builder, {
			.id = u"nx/sync/history"_q, .title = rpl::single(Label(u"Синхронизация архива"_q,u"Sync message archive"_q)),
			.toggled = rpl::single(SyncServer::HistoryEnabled(&controller->session())) | rpl::then(SyncServer::StateChanges() | rpl::map([=] { return SyncServer::HistoryEnabled(&controller->session()); })),
			.toggleLocked = true, .onClick = [=] { if (available()) SyncServer::SetHistoryEnabled(&controller->session(),!SyncServer::HistoryEnabled(&controller->session()),done); },
		});
		history->setDisabled(!available());
		rpl::merge(CloudSync::BackendChanges(), Chats::Changes(), BotSync::StatusChanges()) | rpl::on_next([=] { history->setDisabled(!available()); },history->lifetime());
		builder.addDividerText(rpl::single(Label(u"Архив доступен только через сервер; включите сохранение удалённых сообщений. Загружается только открытый чат."_q,u"Archive sync requires the server and saving deleted messages. Only the open chat is downloaded."_q)));
		add(u"nx/sync/forget"_q,Label(u"Забыть подключение на этом устройстве"_q,u"Forget this device's connection"_q),[=] {
			controller->show(Ui::MakeConfirmBox({.text = Label(u"Локальные ключи синхронизации и её кэш будут удалены. Настройки приложения и серверные данные сохранятся. Если это главное устройство, для восстановления управления понадобится новый профиль."_q,u"Local sync keys and its cache will be deleted. App settings and server data are retained. If this is the main device, restoring management requires a new profile."_q),
				.confirmed = [=] { SyncServer::Forget(&controller->session(),done); },.confirmText = Label(u"Забыть"_q,u"Forget"_q)}));
		});
		builder.addDividerText(rpl::single(Label(u"Настройки для синхронизации выберите в «Перенос настроек». Сеть, ресурсы и каждый API-ключ выключены по умолчанию. Уведомления сервера не содержат настроек; обмен зашифрован."_q,u"Select settings to sync in Settings transfer. Network, resources and every API key are off by default. Server notifications contain no settings; sync is encrypted."_q)));
		box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
	}));
}

} // namespace Nx::Settings
