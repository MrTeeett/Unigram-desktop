#include "unigram/settings/server_sync_section.h"

#include "crl/crl_on_main.h"
#include "crl/crl_async.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "unigram/proxy/xray_qr.h"
#include "unigram/settings/chat_qr.h"
#include "unigram/settings/cloud_sync_settings.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/settings/bot_sync.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_pairing.h"
#include "unigram/settings/server_sync_pairing_code.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer.h"
#include "qr/qr_generate.h"
#include "settings/settings_builder.h"
#include "settings/settings_common.h"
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
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QDateTime>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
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

void Input(not_null<Window::SessionController*> controller,const QString &title,Fn<void(QString)> done,const QString &description = {}) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(title);
		if (!description.isEmpty()) box->addRow(object_ptr<Ui::FlatLabel>(box,description,st::boxLabel));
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
	if (message == u"tls_pin_mismatch"_q) return Label(
		u"Ключ сервера отличается от сохранённого. Откройте подключение через VPS, чтобы проверить сервер по SSH и восстановить прежнюю группу, или используйте код с подключённого устройства."_q,
		u"The server key differs from the saved key. Connect through VPS to verify the server over SSH and restore the existing group, or use a code from an enrolled device."_q);
	if (message == u"account_revoked"_q) return Label(u"Владелец отключил этот аккаунт. Вернуться можно по новому приглашению."_q,u"The owner disconnected this account. A new invitation is required to return."_q);
	if (message == u"server_upgrade_required"_q) return Label(u"Обновите сервер для управления аккаунтами."_q,u"Update the server to manage accounts."_q);
	if (message == u"owner_migration_required"_q) return Label(u"Для этой установки нужно подтвердить владельца через SSH."_q,u"Confirm the owner of this installation over SSH."_q);
	if (message == u"accounts_revoked"_q) return Label(u"Доступ аккаунтов отозван. Вернуться можно по новому приглашению."_q,u"Account access revoked. Returning requires a new invitation."_q);
	if (message == u"access_forgotten"_q) return Label(u"Сохранённый SSH-доступ удалён с этого устройства."_q,u"Saved SSH access removed from this device."_q);
	if (message == u"secure_store_failed"_q) return Label(u"Не удалось сохранить доступ в защищённом хранилище."_q,u"Could not save access in secure storage."_q);
	if (message == u"history_enabled"_q) return Label(u"Синхронизация архива включена"_q,u"Message archive sync enabled"_q);
	if (message == u"history_paused"_q) return Label(u"Синхронизация архива выключена"_q,u"Message archive sync disabled"_q);
	if (message == u"history_server_only"_q) return Label(u"Архив доступен только через сервер"_q,u"Message archive sync requires the server"_q);
	if (message.startsWith(u"ping:"_q)) return Label(u"Сервер доступен: "_q,u"Server reachable: "_q)+message.mid(5)+u" ms"_q;
	if (message == u"connected"_q) return Label(
		u"Подключено. При первом включении автосинхронизация сохранит выбранные локальные настройки. Серверную копию можно сначала восстановить."_q,
		u"Connected. First-time automatic sync saves the selected local settings. You can restore the server copy beforehand."_q);
	if (message == u"up_to_date"_q) return Label(u"Изменений на сервере нет"_q,u"No changes on the server"_q);
	if (message == u"synced"_q || message == u"applied"_q) return Label(u"Настройки синхронизированы"_q,u"Settings synchronized"_q);
	if (message == u"enabled"_q) return Label(u"Автоматическая синхронизация включена"_q,u"Automatic sync enabled"_q);
	if (message == u"paused"_q) return Label(u"Синхронизация приостановлена"_q,u"Sync paused"_q);
	if (message == u"cloud_cleared"_q) return Label(
		u"Облачные настройки и архивы очищены. Подключения и локальные данные сохранены; автоматический обмен выключен."_q,
		u"Cloud settings and archives cleared. Connections and local data are retained; automatic exchange is disabled."_q);
	if (message == u"clear_owner_required"_q) return Label(
		u"Подтвердите это устройство через уже подключённое устройство своего аккаунта."_q,
		u"Approve this device from an enrolled device of your account."_q);
	if (message == u"disconnected"_q) return Label(u"Подключение забыто. Настройки приложения сохранены; можно подключиться заново."_q,u"Connection forgotten. App settings are retained; you can connect again."_q);
	if (message == u"invitation_expired"_q) return Label(u"Код больше не действует. Повторите добавление устройства, чтобы получить новый."_q,u"The code is no longer valid. Repeat Add a device to get a new one."_q);
	if (message == u"pairing_expired"_q) return Label(u"QR истёк. Откройте новый код и повторите сканирование."_q,u"The QR expired. Open a new code and scan again."_q);
	if (message == u"pairing_invalid"_q) return Label(u"Этот QR не подходит: проверьте срок действия и Telegram-аккаунт на обоих устройствах."_q,u"This QR is not valid. Check its expiry and the Telegram account on both devices."_q);
	if (message == u"pairing_sent"_q) return Label(u"Запрос подтверждён. Новое устройство подключится автоматически."_q,u"Request approved. The new device will connect automatically."_q);
	if (message == u"pairing_delivery_failed"_q) return Label(u"Не удалось передать запрос или ответ. Проверьте подключение Telegram на обоих устройствах и создайте новый QR или код."_q,u"Could not deliver the request or reply. Check Telegram connectivity on both devices and create a new QR or code."_q);
	if (message == u"review_required"_q) return Label(u"Проверьте изменения с сервера или явно отправьте локальные настройки."_q,u"Review server changes or explicitly publish local settings."_q);
	if (message == u"owner_required"_q) return Label(u"Подтвердите управление через другое доверенное устройство своего аккаунта."_q,u"Approve management from another trusted device of your account."_q);
	if (message == u"device_request_required"_q) return Label(u"Создайте запрос этого устройства и подтвердите его на подключённом устройстве своего аккаунта."_q,u"Create this device's request and approve it on an enrolled device of your account."_q);
	if (message == u"not_connected"_q) return Label(u"Сначала подключите сервер"_q,u"Connect a server first"_q);
	if (message == u"already_connected"_q) return Label(u"Это устройство уже подключено"_q,u"This device is already connected"_q);
	if (message == u"busy"_q) return Label(u"Дождитесь текущей операции"_q,u"Wait for the current operation"_q);
	if (message == u"unauthorized"_q || message == u"forbidden"_q || message == u"server_reset"_q || message == u"profile_deleted"_q || message == u"stale_epoch"_q) return Label(u"Доступ изменился. Синхронизация остановлена; проверьте профиль на подключённом устройстве своего аккаунта."_q,u"Access changed. Sync stopped; check the profile on an enrolled device of your account."_q);
	return Label(u"Операция не завершена. Проверьте адрес сервера и доступ к защищённому хранилищу."_q,u"The operation did not complete. Check the server address and secure storage access."_q);
}

void Complete(not_null<Window::SessionController*> controller,SyncServer::Result result);

void ConnectQr(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"QR этого устройства"_q,u"This device's QR"_q)); box->setWidth(st::boxWideWidth);
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Создаётся запрос…"_q,u"Creating request…"_q),st::boxLabel));
		const auto waiting = new SyncServer::Pairing::Waiting(&controller->session(),box);
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { waiting->stop(); box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { waiting->stop(); },box->lifetime());
		crl::on_main(box,[=] {
			waiting->start(crl::guard(box,[=](QString code) {
				text->setText(Label(u"На уже подключённом телефоне откройте «Сервер синхронизации» → «Сканировать QR нового устройства» и подтвердите подключение. На ПК можно считать QR из изображения или ввести его код. Используйте один Telegram-аккаунт и оставьте это окно открытым. QR действует 5 минут."_q,
					u"On an enrolled phone, open Sync server → Scan a new device's QR and approve the connection. On a PC, read the QR from an image or enter its code. Use the same Telegram account and keep this window open. This QR expires in 5 minutes."_q));
				box->addRow(object_ptr<PairingQr>(box,code));
				box->addButton(rpl::single(Label(u"Копировать код"_q,u"Copy code"_q)),[=] { QGuiApplication::clipboard()->setText(code); });
			}),crl::guard(box,[=](SyncServer::Result result) {
				box->closeBox(); Complete(controller,std::move(result));
			}));
		});
	}));
}

void AddRequest(not_null<Window::SessionController*> controller, QString code, SyncServer::Callback done) {
	try {
		const auto value = SyncServer::Pairing::Parse(&controller->session(),code);
		const auto device = (value[u"platform"_q] == u"android"_q) ? u"Android"_q : u"Desktop"_q;
		controller->show(Ui::MakeConfirmBox({
			.text = device+u" · "_q+value[u"device_id"_q].toString().left(8)+u"\n"_q
				+SyncServer::CachedServerInfo(&controller->session())[u"endpoint"_q].toString()+u"\n\n"_q+Label(
				u"Устройство получит доступ к выбранным настройкам этого Telegram-аккаунта. Зашифрованный ответ будет отправлен в «Избранное» и удалён автоматически."_q,
				u"The device will gain access to the selected settings for this Telegram account. An encrypted reply will be sent to Saved Messages and deleted automatically."_q),
			.confirmed = crl::guard(controller, [=](Fn<void()> close) {
				close();
				SyncServer::Pairing::Approve(&controller->session(), code, done);
			}),
			.confirmText = Label(u"Подключить"_q,u"Connect"_q),
		}));
	} catch (...) { done({u"pairing_invalid"_q}); }
}
void OfferQr(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Подключить своё устройство"_q,u"Connect your device"_q));
		box->setWidth(st::boxWideWidth);
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Подготовка QR…"_q,u"Preparing QR…"_q),st::boxLabel));
		const auto waiting = new SyncServer::Pairing::Waiting(&controller->session(),box);
		box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { waiting->stop(); },box->lifetime());
		crl::on_main(box,[=] {
			waiting->offer(crl::guard(box,[=](QString code) {
				text->setText(Label(
					u"1. На новом телефоне войдите в тот же Telegram-аккаунт.\n2. Откройте «Сервер синхронизации» → «Сканировать QR другого устройства».\n3. Вернитесь сюда и подтвердите телефон.\n\nБез камеры: скопируйте код и на новом устройстве выберите «Ввести код». Оставьте это окно открытым. QR и код действуют 5 минут."_q,
					u"1. Sign in to the same Telegram account on the new phone.\n2. Open Sync server → Scan another device's QR.\n3. Return here and approve the phone.\n\nWithout a camera: copy the code and choose Enter code on the new device. Keep this window open. QR and code expire in 5 minutes."_q));
				box->addRow(object_ptr<PairingQr>(box,code));
				box->addButton(rpl::single(Label(u"Копировать код"_q,u"Copy code"_q)),[=] { QGuiApplication::clipboard()->setText(code); });
			}),crl::guard(box,[=](SyncServer::Result result) {
				box->closeBox();
				if (result.message == u"pairing_request"_q) AddRequest(controller,std::move(result.code),crl::guard(controller,[=](SyncServer::Result approved) { Complete(controller,std::move(approved)); }));
				else Complete(controller,std::move(result));
			}));
		});
	}));
}

void ConnectCode(not_null<Window::SessionController*> controller, QString code) {
	const auto done = crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); });
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Подключение этого устройства"_q,u"Connect this device"_q));
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Отправка запроса…"_q,u"Sending request…"_q),st::boxLabel));
		const auto waiting = new SyncServer::Pairing::Waiting(&controller->session(),box);
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { waiting->stop(); },box->lifetime());
		crl::on_main(box,[=] {
			waiting->join(code,crl::guard(box,[=] {
				text->setText(Label(u"Подтвердите это устройство там, где открыли QR или скопировали код. После подтверждения подключение завершится автоматически. Оставьте Unigram открытым на обоих устройствах."_q,
					u"Approve this device where you opened the QR or copied the code. The connection will then finish automatically. Keep Unigram open on both devices."_q));
			}),crl::guard(box,[=](SyncServer::Result result) { box->closeBox(); done(std::move(result)); }));
		});
	}));
}

void HandleConnectionCode(not_null<Window::SessionController*> controller, QString code) {
	const auto info = SyncServer::CachedServerInfo(&controller->session());
	const auto connected = info[u"connected"_q].toBool() && !info[u"access_revoked"_q].toBool();
	const auto done = crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); });
	using Action = SyncServer::Pairing::Code::Action;
	switch (SyncServer::Pairing::Code::ActionFor(code, connected)) {
	case Action::JoinOffer: ConnectCode(controller, std::move(code)); break;
	case Action::ApproveRequest: AddRequest(controller, std::move(code), done); break;
	case Action::AcceptInvitation: SyncServer::Connect(&controller->session(), std::move(code), done); break;
	case Action::Invalid: done(SyncServer::Result{u"pairing_invalid"_q}); break;
	}
}

void ReadConnectionQr(not_null<Window::SessionController*> controller, QString path, QByteArray bytes, QImage image = {}) {
	static auto reading = false;
	if (reading) {
		controller->show(Ui::MakeInformBox(Label(u"Дождитесь распознавания изображения."_q,u"Wait for the image to be read."_q)));
		return;
	}
	const auto apply = crl::guard(controller,[=](bool valid, QStringList codes) {
		if (!valid || codes.size() != 1) {
			controller->show(Ui::MakeInformBox(Label(
				u"Выберите изображение с одним QR-кодом подключения: PNG, JPEG, WebP или BMP до 16 МБ и 16 мегапикселей."_q,
				u"Choose an image with one connection QR: PNG, JPEG, WebP or BMP up to 16 MB and 16 megapixels."_q)));
			return;
		}
		HandleConnectionCode(controller, codes.front().trimmed());
	});
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		reading = true;
		box->setTitle(Label(u"Подключение по QR"_q,u"Connect by QR"_q));
		box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Распознавание изображения…"_q,u"Reading image…"_q),st::boxLabel));
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { box->closeBox(); });
		const auto done = crl::guard(box,[=](bool valid, QStringList codes) {
			box->closeBox();
			apply(valid, std::move(codes));
		});
		crl::async([=] {
			const auto decoded = image.isNull() ? Xray::Qr::ReadImage(path, bytes) : image;
			const auto valid = !decoded.isNull() && Xray::Qr::ImageSize(decoded.size());
			auto codes = valid ? Chats::ReadQrCodes(decoded) : QStringList();
			crl::on_main([=, codes = std::move(codes)]() mutable {
				reading = false;
				done(valid, std::move(codes));
			});
		});
	}));
}

void OpenConnectionQr(not_null<Window::SessionController*> controller) {
	const auto read = crl::guard(controller,[=](QString path, QByteArray bytes, QImage image) {
		ReadConnectionQr(controller, std::move(path), std::move(bytes), std::move(image));
	});
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"QR из изображения"_q,u"QR from an image"_q));
		const auto content = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		const auto file = ::Settings::AddButtonWithIcon(content,rpl::single(Label(u"Выбрать изображение"_q,u"Choose image"_q)),st::settingsButton);
		file->setClickedCallback([=] {
			FileDialog::GetOpenPath(Core::App().getFileDialogParent(),Label(u"QR подключения"_q,u"Connection QR"_q),
				u"Images (*.png *.jpg *.jpeg *.webp *.bmp)"_q,crl::guard(box,[=](FileDialog::OpenResult &&result) {
					if (result.paths.isEmpty() && result.remoteContent.isEmpty()) return;
					box->closeBox();
					read(result.paths.isEmpty() ? QString() : result.paths.front(),std::move(result.remoteContent),QImage());
				}));
		});
		const auto clipboard = ::Settings::AddButtonWithIcon(content,rpl::single(Label(u"Изображение из буфера обмена"_q,u"Image from clipboard"_q)),st::settingsButton);
		clipboard->setClickedCallback([=] {
			const auto image = QGuiApplication::clipboard()->image();
			if (image.isNull()) {
				controller->show(Ui::MakeInformBox(Label(u"В буфере обмена нет изображения."_q,u"The clipboard has no image."_q)));
				return;
			}
			box->closeBox();
			read(QString(), QByteArray(), image);
		});
		box->addButton(rpl::single(Label(u"Отмена"_q,u"Cancel"_q)),[=] { box->closeBox(); });
	}));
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
	if (result.message == u"connected"_q) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(Label(u"Устройство подключено"_q,u"Device connected"_q));
			box->addRow(object_ptr<Ui::FlatLabel>(box,Label(
				u"Загрузить сохранённые на сервере настройки? Вы сможете проверить изменения перед применением. После этого можно включить автоматическую синхронизацию."_q,
				u"Load the settings saved on the server? You can review changes before applying them. You can then enable automatic sync."_q),st::boxLabel));
			box->addButton(rpl::single(Label(u"Проверить изменения"_q,u"Review changes"_q)),[=] {
				box->closeBox(); SyncServer::Synchronize(&controller->session(),true,false,crl::guard(controller,[=](SyncServer::Result received) { Complete(controller,std::move(received)); }));
			});
			box->addButton(rpl::single(Label(u"Позже"_q,u"Later"_q)),[=] { box->closeBox(); });
		})); return;
	}
	if (result.message == u"account_invitation"_q && !result.code.isEmpty()) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(Label(u"Приглашение другого аккаунта"_q,u"Invite another account"_q));
			box->setWidth(st::boxWideWidth);
			box->addRow(object_ptr<PairingQr>(box,result.code));
			box->addRow(object_ptr<Ui::FlatLabel>(box,Label(
				u"Приглашение для другого аккаунта. Один вход в течение 5 минут. Новый аккаунт получит отдельный зашифрованный профиль."_q,
				u"Invitation for another account. One use within 5 minutes. The new account gets a separate encrypted profile."_q),st::boxLabel));
			box->addButton(rpl::single(Label(u"Копировать код"_q,u"Copy code"_q)),[=] { QGuiApplication::clipboard()->setText(result.code); });
			box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
		})); return;
	}
	controller->show(Ui::MakeInformBox(Status(result.message)));
}

QString AccountTitle(const QJsonObject &account) {
	const auto label = account[u"label"_q].toString().left(64);
	return label.isEmpty() ? Label(u"Аккаунт "_q,u"Account "_q)+account[u"profile_id"_q].toString().left(8) : label;
}

void ShowServerAccounts(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Подключённые аккаунты"_q,u"Connected accounts"_q));
		box->setWidth(st::boxWideWidth);
		struct State {
			bool busy = false;
			QString next;
			std::set<QString> loaded;
			Fn<void(bool)> load;
		};
		const auto state = box->lifetime().make_state<State>();
		const auto status = box->addRow(object_ptr<Ui::FlatLabel>(box,Label(u"Загрузка…"_q,u"Loading…"_q),st::boxLabel));
		const auto list = box->addRow(object_ptr<Ui::VerticalLayout>(box));
		state->load = [=](bool more) {
			if (state->busy) return;
			state->busy = true;
			SyncServer::ServerAccounts(&controller->session(),more ? state->next : QString(),crl::guard(box,[=](SyncServer::Result result) {
				state->busy = false;
				if (result.message != u"server_accounts"_q) { status->setText(Status(result.message)); return; }
				const auto page = QJsonDocument::fromJson(result.code.toUtf8()).object();
				if (!more) { list->clear(); state->loaded.clear(); }
				state->next = page[u"next"_q].toString();
				for (const auto &value : page[u"accounts"_q].toArray()) {
					const auto account = value.toObject();
					const auto id = account[u"profile_id"_q].toString();
					if (!state->loaded.insert(id).second) continue;
					const auto owner = account[u"owner"_q].toBool();
					const auto devices = account[u"devices"_q].toArray();
					const auto row = list->add(object_ptr<SettingsRow>(list,
						rpl::single(AccountTitle(account)),
						rpl::single(Label(u"Устройств: "_q,u"Devices: "_q)+QString::number(devices.size())),
						rpl::single(owner ? Label(u"Владелец"_q,u"Owner"_q) : QString())));
					row->setClickedCallback([=] {
						controller->show(Box([=](not_null<Ui::GenericBox*> details) {
							details->setTitle(AccountTitle(account));
							for (const auto &deviceValue : devices) {
								const auto device = deviceValue.toObject();
								const auto seen = device[u"last_active"_q].toString().toLongLong();
								details->addRow(object_ptr<Ui::FlatLabel>(details,
									device[u"label"_q].toString().left(64)+u" · "_q+device[u"platform"_q].toString().left(16)
									+u"\nNX "_q+device[u"version"_q].toString().left(64)
									+(seen > 0 ? u"\n"_q+QDateTime::fromSecsSinceEpoch(seen).toLocalTime().toString(u"dd.MM.yyyy HH:mm"_q) : QString()),st::boxLabel));
							}
							if (!owner) details->addButton(rpl::single(Label(u"Отключить аккаунт"_q,u"Disconnect account"_q)),[=] {
								controller->show(Ui::MakeConfirmBox({
									.text = Label(u"Отключить все устройства этого аккаунта? Для возвращения потребуется новое приглашение. Его локальные данные сохранятся."_q,u"Disconnect every device of this account? Returning requires a new invitation. Its local data is retained."_q),
									.confirmed = [=] {
										details->closeBox();
										SyncServer::RevokeAccount(&controller->session(),id,crl::guard(box,[=](SyncServer::Result result) {
											if (result.message == u"accounts_revoked"_q) state->load(false);
											else status->setText(Status(result.message));
										}));
									},
									.confirmText = Label(u"Отключить"_q,u"Disconnect"_q),
								}));
							});
							details->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { details->closeBox(); });
						}));
					});
				}
				status->setText(Label(u"Аккаунтов: "_q,u"Accounts: "_q)+QString::number(state->loaded.size())
					+Label(u"\nДанные аккаунтов изолированы. Имена устройств указаны клиентами."_q,u"\nAccount data is isolated. Device names are reported by clients."_q));
				box->clearButtons();
				if (!state->next.isEmpty()) box->addButton(rpl::single(Label(u"Ещё"_q,u"More"_q)),[=] { state->load(true); });
				box->addButton(rpl::single(Label(u"Обновить"_q,u"Refresh"_q)),[=] { state->load(false); });
				box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
			}));
		};
		box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { if (state->busy) SyncServer::Cancel(); },box->lifetime());
		crl::on_main(box,[=] { state->load(false); });
	}));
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
		} else if (action == ServerCloudAction::Automatic
			&& (result.message == u"enabled"_q || result.message == u"paused"_q)) {
			return;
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
					u"Очистить настройки Unigram и архивы удалённых сообщений этого профиля на сервере? Подключения устройств, локальные настройки и сообщения сохранятся. Автосинхронизация и обмен архивом будут выключены."_q,
					u"Clear Unigram settings and deleted-message archives for this server profile? Device connections, local settings and messages are retained. Automatic settings and archive sync will be disabled."_q)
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
		struct State {
			rpl::variable<bool> legacy = false;
			rpl::variable<QString> ping = QString();
			QString error;
			bool pinging = false;
			bool changing = false;
			bool loading = false;
			Fn<void()> refresh;
		};
		const auto state = box->lifetime().make_state<State>();
		const auto cache = [=] { return SyncServer::CachedServerInfo(&controller->session()); };
		const auto owner = [=] {
			const auto info = cache();
			return !info[u"access_revoked"_q].toBool() && (info[u"access"_q].toObject()[u"owner"_q].toBool()
				|| info[u"access"_q].toObject()[u"administrator"_q].toBool());
		};
		const auto connected = [=] { const auto info = cache(); return info[u"connected"_q].toBool() && !info[u"access_revoked"_q].toBool(); };
		const auto connectionShown = [=](bool expected) {
			return rpl::single(connected() == expected) | rpl::then(SyncServer::StateChanges() | rpl::map([=] { return connected() == expected; }));
		};
		const auto ownerShown = [=] { return rpl::single(owner()) | rpl::then(SyncServer::StateChanges() | rpl::map(owner)); };
		const auto information = box->addRow(object_ptr<Ui::FlatLabel>(box,QString(),st::boxLabel));
		const auto showInfo = [=] {
			const auto info = cache();
			const auto text = [&] {
				if (!connected()) {
					return Label(
						u"Это устройство ещё не подключено. Покажите его QR подключённому телефону и подтвердите подключение там. Или считайте QR другого устройства из изображения. На обоих устройствах нужен один Telegram-аккаунт."_q,
						u"This device is not enrolled yet. Show its QR to an enrolled phone and approve it there, or read the other device's QR from an image. Both devices need the same Telegram account."_q)
						+(info[u"access_revoked"_q].toBool() ? u"\n"_q+Status(u"account_revoked"_q) : QString());
				}
				const auto access = info[u"access"_q].toObject();
				const auto updates = info[u"updates"_q].toObject();
				const auto role = info[u"access_revoked"_q].toBool()
					? Label(u"Аккаунт отключён владельцем"_q,u"Account disconnected by owner"_q)
					: !info[u"connected"_q].toBool() ? Label(u"Не подключено"_q,u"Not connected"_q)
					: access[u"owner"_q].toBool() ? Label(u"Владелец · весь аккаунт"_q,u"Owner · entire account"_q)
					: access[u"administrator"_q].toBool() ? Label(u"Администратор · весь аккаунт"_q,u"Administrator · entire account"_q)
					: access[u"migration_required"_q].toBool() ? Label(u"Нужно подтвердить владельца через SSH"_q,u"Owner confirmation over SSH required"_q)
					: access.isEmpty() ? Label(u"Права пока не проверены"_q,u"Permissions have not been checked"_q)
					: Label(u"Участник"_q,u"Member"_q);
				return info[u"endpoint"_q].toString()+u"\n"_q+role
					+Label(u"\nВерсия сервера: "_q,u"\nServer version: "_q)
					+(info[u"version"_q].toString().isEmpty() ? Label(u"неизвестна"_q,u"unknown"_q) : info[u"version"_q].toString())
					+Label(u"\nАвтообновления: "_q,u"\nAutomatic updates: "_q)
					+(!updates[u"known"_q].toBool() ? Label(u"неизвестно"_q,u"unknown"_q)
						: updates[u"enabled"_q].toBool() ? Label(u"включены"_q,u"enabled"_q) : Label(u"выключены"_q,u"disabled"_q))
					+(updates[u"status"_q].toString() == u"error"_q ? Label(u" · ошибка настройки"_q,u" · configuration error"_q) : QString());
			}();
			information->setText(text + (state->error.isEmpty()
				? QString()
				: u"\n"_q + state->error));
		};
		showInfo();
		SyncServer::StateChanges() | rpl::on_next([=] {
			if (!connected()) {
				state->ping = QString();
				state->legacy = false;
			}
			showInfo();
		}, box->lifetime());
		state->refresh = [=] {
			if (state->loading || !cache()[u"connected"_q].toBool()) return;
			state->loading = true;
			SyncServer::ServerInfo(&controller->session(),crl::guard(box,[=](SyncServer::Result result) {
				state->loading = false;
				state->legacy = result.message == u"server_upgrade_required"_q;
				state->error = result.message == u"server_info"_q
					? QString()
					: Status(result.message);
				showInfo();
			}));
		};
		auto builder = Builder(::Settings::Builder::WidgetContext{.container = box->verticalLayout(),.controller = controller,.showOther = [](auto) {}});
		const auto done = crl::guard(controller,[=](SyncServer::Result result) { Complete(controller,std::move(result)); });
		const auto changed = crl::guard(box, [=](SyncServer::Result result) {
			state->changing = false;
			state->error = (result.preview || result.message == u"enabled"_q
				|| result.message == u"paused"_q
				|| result.message == u"history_enabled"_q
				|| result.message == u"history_paused"_q
				|| result.message == u"disconnected"_q)
				? QString()
				: Status(result.message);
			showInfo();
			if (result.preview) Complete(controller, std::move(result));
		});
		const auto add = [&](const QString &id,const QString &title,Fn<void()> click) {
			AddSettingsRow(builder, {.id = id,.title = rpl::single(title),.onClick = std::move(click)});
		};
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/sync/connection"_q,
			.title = rpl::single(Label(u"Подключение"_q, u"Connection"_q)),
		});
		AddSettingsRow(builder,{.id = u"unigram/sync/qr"_q,.title = rpl::single(Label(u"Показать QR для нового устройства"_q,u"Show QR for a new device"_q)),
			.onClick = [=] { OfferQr(controller); },.shown = connectionShown(true)});
		AddSettingsRow(builder,{.id = u"unigram/sync/request-qr"_q,.title = rpl::single(Label(u"Показать QR этого устройства"_q,u"Show this device's QR"_q)),
			.onClick = [=] { ConnectQr(controller); },.shown = connectionShown(false)});
		add(u"unigram/sync/read-qr"_q,Label(u"Считать QR из изображения"_q,u"Read QR from an image"_q),[=] { OpenConnectionQr(controller); });
		add(u"unigram/sync/connect"_q,Label(u"Ввести код QR или приглашения"_q,u"Enter QR or invitation code"_q),[=] {
			Input(controller,Label(u"Код подключения"_q,u"Connection code"_q),[=](QString code) { HandleConnectionCode(controller,std::move(code)); },
				Label(u"Вставьте код из окна QR другого устройства. Подтвердите подключение там, где сервер уже настроен. На обоих устройствах нужен один Telegram-аккаунт. Здесь также можно принять приглашение другого аккаунта."_q,
					u"Paste the code from the other device's QR dialog. Approve the connection on the enrolled device. Both devices need the same Telegram account. You can also accept another account's invitation here."_q));
		});
		builder.addSkip();
		builder.addDivider();
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/sync/exchange"_q,
			.title = rpl::single(Label(u"Синхронизация"_q, u"Synchronization"_q)),
		});
		AddSettingsRow(builder, {
			.id = u"unigram/sync/ping"_q,
			.title = rpl::single(Label(u"Пинг"_q, u"Ping"_q)),
			.label = state->ping.value(),
			.onClick = [=] {
				if (state->pinging) return;
				state->pinging = true;
				state->ping = u"…"_q;
				SyncServer::Ping(&controller->session(), crl::guard(box, [=](SyncServer::Result result) {
					state->pinging = false;
					const auto success = result.message.startsWith(u"ping:"_q);
					state->ping = success
						? result.message.mid(5) + Label(u" мс"_q, u" ms"_q)
						: QString();
					state->error = success ? QString() : Status(result.message);
					showInfo();
				}));
			},
		});
		add(u"unigram/sync/review"_q,Label(u"Проверить изменения с сервера"_q,u"Review server changes"_q),[=] { SyncServer::Synchronize(&controller->session(),true,false,done); });
		add(u"unigram/sync/publish"_q,Label(u"Отправить локальные настройки"_q,u"Publish local settings"_q),[=] {
			controller->show(Ui::MakeConfirmBox({.text = Label(u"Локальные значения выбранных полей, включая значения по умолчанию, станут новыми изменениями на сервере."_q,u"Selected local values, including defaults, become new changes on the server."_q),
				.confirmed = [=] { SyncServer::Synchronize(&controller->session(),true,true,done); },.confirmText = Label(u"Отправить"_q,u"Publish"_q)}));
		});
		AddSettingsRow(builder, {
			.id = u"unigram/sync/automatic"_q,
			.title = rpl::single(Label(u"Автоматическая синхронизация"_q, u"Automatic sync"_q)),
			.toggled = rpl::single(SyncServer::Enabled(&controller->session())) | rpl::then(SyncServer::StateChanges() | rpl::map([=] { return SyncServer::Enabled(&controller->session()); })),
			.toggleLocked = true,
			.onClick = [=] {
				if (state->changing) return;
				state->changing = true;
				SyncServer::SetEnabled(&controller->session(), !SyncServer::Enabled(&controller->session()), changed);
			},
		});
		const auto available = [=] { return connected() && CloudSync::CurrentBackend(&controller->session()) == CloudSync::Backend::Server && !BotSync::Enabled(&controller->session()) && !BotSync::ReceiveEnabled(&controller->session()) && Chats::Bool(u"EnableSaveDeletedMessages"_q); };
		const auto history = AddSettingsRow(builder, {
			.id = u"unigram/sync/history"_q, .title = rpl::single(Label(u"Синхронизация архива"_q,u"Sync message archive"_q)),
			.toggled = rpl::single(SyncServer::HistoryEnabled(&controller->session())) | rpl::then(SyncServer::StateChanges() | rpl::map([=] { return SyncServer::HistoryEnabled(&controller->session()); })),
			.toggleLocked = true, .onClick = [=] {
				if (!available() || state->changing) return;
				state->changing = true;
				SyncServer::SetHistoryEnabled(&controller->session(), !SyncServer::HistoryEnabled(&controller->session()), changed);
			},
		});
		history->setDisabled(!available());
		rpl::merge(CloudSync::BackendChanges(), Chats::Changes(), BotSync::StatusChanges(), SyncServer::StateChanges()) | rpl::on_next([=] { history->setDisabled(!available()); },history->lifetime());
		builder.addDividerText(rpl::single(Label(u"Архив доступен только через сервер; включите сохранение удалённых сообщений. Загружается только открытый чат."_q,u"Archive sync requires the server and saving deleted messages. Only the open chat is downloaded."_q)));
		builder.addSkip();
		builder.addDivider();
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/sync/devices-and-access"_q,
			.title = rpl::single(Label(u"Сервер и доступ"_q, u"Server and access"_q)),
		});
		AddSettingsRow(builder,{.id = u"unigram/sync/accounts"_q,.title = rpl::single(Label(u"Подключённые аккаунты"_q,u"Connected accounts"_q)),
			.onClick = [=] { ShowServerAccounts(controller); },.shown = ownerShown()});
		AddSettingsRow(builder,{.id = u"unigram/sync/invite-account"_q,.title = rpl::single(Label(u"Пригласить другой аккаунт"_q,u"Invite another account"_q)),
			.onClick = [=] { SyncServer::InviteAccount(&controller->session(),done); },.shown = ownerShown()});
		AddSettingsRow(builder,{.id = u"unigram/sync/revoke-others"_q,.title = rpl::single(Label(u"Отключить все другие аккаунты"_q,u"Disconnect all other accounts"_q)),
			.onClick = [=] { controller->show(Ui::MakeConfirmBox({
				.text = Label(u"Отключить все устройства других аккаунтов? Они смогут вернуться по новым приглашениям. Ваш аккаунт сохранит доступ."_q,u"Disconnect all devices of other accounts? They can return with new invitations. Your account retains access."_q),
				.confirmed = [=] { SyncServer::RevokeAccount(&controller->session(),{},done); },.confirmText = Label(u"Отключить"_q,u"Disconnect"_q)})); },.shown = ownerShown()});
		AddSettingsRow(builder,{.id = u"unigram/sync/update"_q,.title = rpl::single(Label(u"Обновить сервер синхронизации"_q,u"Update sync server"_q)),
			.onClick = [=] { ShowServerSetup(controller,ServerSetupMode::Update); },
			.shown = rpl::combine(ownerShown(),state->legacy.value()) | rpl::map([](bool isOwner,bool legacy) { return isOwner || legacy; })});
		AddSettingsRow(builder,{.id = u"unigram/sync/manage"_q,.title = rpl::single(Label(u"Доступ и автообновления сервера"_q,u"Server access and automatic updates"_q)),
			.onClick = [=] { ShowServerSetup(controller,ServerSetupMode::Manage); },
			.shown = rpl::single(owner() || cache()[u"access"_q].toObject()[u"migration_required"_q].toBool())
				| rpl::then(SyncServer::StateChanges() | rpl::map([=] { return owner() || cache()[u"access"_q].toObject()[u"migration_required"_q].toBool(); }))});

		AddSettingsRow(builder,{.id = u"unigram/sync/info"_q,.title = rpl::single(Label(u"Обновить сведения о сервере"_q,u"Refresh server information"_q)),
			.onClick = [=] { state->refresh(); },.shown = connectionShown(true)});
		add(u"unigram/sync/setup"_q,Label(u"Настроить или восстановить сервер"_q,u"Set up or recover a server"_q),[=] { ShowServerSetup(controller); });
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/sync/local-data"_q,
			.title = rpl::single(Label(u"Данные этого устройства"_q, u"This device's data"_q)),
		});
		add(u"unigram/sync/forget"_q,Label(u"Забыть подключение на этом устройстве"_q,u"Forget this device's connection"_q),[=] {
			controller->show(Ui::MakeConfirmBox({.text = Label(u"Локальные ключи, SSH-доступ и кэш будут удалены с этого устройства. Настройки приложения и серверные данные сохранятся. Восстановите подключение через другое доверенное устройство своего аккаунта."_q,u"Local keys, SSH access and cache will be removed from this device. App settings and server data are retained. Restore the connection from another trusted device of your account."_q),
				.confirmed = [=](Fn<void()> close) {
					close();
					state->error.clear();
					SyncServer::Forget(&controller->session(), changed);
				},.confirmText = Label(u"Забыть"_q,u"Forget"_q)}));
		});
		builder.addDividerText(rpl::single(Label(u"Настройки для синхронизации выберите в «Перенос настроек». Сеть, ресурсы и каждый API-ключ выключены по умолчанию. Уведомления сервера не содержат настроек; обмен зашифрован."_q,u"Select settings to sync in Settings transfer. Network, resources and every API key are off by default. Server notifications contain no settings; sync is encrypted."_q)));
		box->addButton(rpl::single(Label(u"Закрыть"_q,u"Close"_q)),[=] { box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { if (state->loading) SyncServer::Cancel(); },box->lifetime());
		crl::on_main(box,[=] { state->refresh(); });
	}));
}

} // namespace Unigram::Settings
