#include "unigram/settings/bot_sync_section.h"

#include "crl/crl_on_main.h"
#include "unigram/settings/bot_sync.h"
#include "unigram/settings/cloud_sync_settings.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer_section.h"
#include "settings/settings_builder.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;
using Launch = Fn<BotSync::OperationId(BotSync::Progress, BotSync::Callback)>;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title() { return Label(u"Синхронизация через бота"_q, u"Sync through a bot"_q); }

QString StatusText(const QString &status) {
	if (status == u"ready"_q) return Label(u"Готово к настройке"_q, u"Ready to set up"_q);
	if (status == u"reading"_q) return Label(u"Проверка копии в боте…"_q, u"Checking bot copy…"_q);
	if (status == u"cleaning"_q) return Label(u"Подготовка облачного хранилища…"_q, u"Preparing cloud storage…"_q);
	if (status == u"up_to_date"_q) return Label(u"Выбранные настройки не изменились"_q, u"Selected settings have not changed"_q);
	if (status == u"decrypting"_q) return Label(u"Проверка пароля и расшифровка…"_q, u"Checking password and decrypting…"_q);
	if (status == u"encrypting"_q) return Label(u"Шифрование выбранных настроек…"_q, u"Encrypting selected settings…"_q);
	if (status == u"configured"_q) return Label(u"Пароль проверен и сохранён только на этом устройстве"_q, u"Password checked and saved only on this device"_q);
	if (status == u"saved"_q) return Label(u"Зашифрованная копия сохранена в боте"_q, u"Encrypted copy saved in bot"_q);
	if (status == u"received"_q) return Label(u"Копия расшифрована. Проверьте изменения перед применением"_q, u"Copy decrypted. Review changes before applying"_q);
	if (status == u"deleted"_q) return Label(u"Копия Unigram удалена из бота"_q, u"Unigram copy deleted from bot"_q);
	if (status == u"forgotten"_q) return Label(u"Локальный пароль удалён, автообмен выключен"_q, u"Local password removed; automatic sync is off"_q);
	if (status == u"automatic_on"_q) return Label(u"Копия сохранена, автосохранение включено"_q, u"Copy saved; auto-save is on"_q);
	if (status == u"synced"_q) return Label(u"Изменения настроек получены автоматически"_q, u"Settings changes received automatically"_q);
	if (status == u"receive_on"_q) return Label(u"Автоматическое получение включено"_q, u"Automatic receiving is on"_q);
	if (status == u"receive_off"_q) return Label(u"Автоматическое получение выключено"_q, u"Automatic receiving is off"_q);
	if (status == u"review_required"_q) return Label(u"Настройки изменились на обоих устройствах. Нажмите «Восстановить» и проверьте изменения или отправьте свою копию вручную"_q, u"Settings changed on both devices. Tap Restore and review the changes, or send your copy manually"_q);
	if (status == u"automatic_off"_q) return Label(u"Автосохранение выключено"_q, u"Auto-save is off"_q);
	if (status == u"saved_auto_failed"_q) return Label(u"Копия сохранена, но включить автосохранение не удалось"_q, u"Copy saved, but auto-save could not be enabled"_q);
	if (status == u"password_required"_q) return Label(u"Сначала настройте отдельный пароль длиной от 8 символов"_q, u"First set up a separate password of at least 8 characters"_q);
	if (status == u"decrypt_failed"_q) return Label(u"Пароль не подходит, копия повреждена или принадлежит другому аккаунту. Настройки не изменены"_q, u"Wrong password, damaged copy or another account. Settings were not changed"_q);
	if (status == u"encrypt_failed"_q) return Label(u"Не удалось зашифровать копию. Отправка остановлена"_q, u"Could not encrypt the copy. Upload stopped"_q);
	if (status == u"too_large"_q) return Label(u"Копия превышает лимит 225 КБ. Уменьшите число выбранных полей"_q, u"Copy exceeds the 225 KB limit. Select fewer fields"_q);
	if (status == u"empty"_q) return Label(u"В боте пока нет копии Unigram"_q, u"There is no Unigram copy in the bot yet"_q);
	if (status == u"cloud_changed"_q) return Label(u"Другое устройство обновило копию. Повторите операцию"_q, u"Another device updated the copy. Try again"_q);
	if (status == u"paused"_q) return Label(u"Операция отменена"_q, u"Operation cancelled"_q);
	if (status == u"busy"_q) return Label(u"Дождитесь текущей операции синхронизации через бота"_q, u"Wait for the current bot sync operation"_q);
	if (status == u"timeout"_q) return Label(u"Истекло время ожидания Telegram. Проверьте подключение и повторите операцию"_q, u"Telegram timed out. Check your connection and try again"_q);
	if (status == u"flood_wait"_q) return Label(u"Telegram временно ограничил запросы. Повторите позже"_q, u"Telegram temporarily limited requests. Try later"_q);
	if (status == u"test_backend"_q) return Label(u"Этот бот доступен только в обычной сети Telegram"_q, u"This bot is available only on the production Telegram network"_q);
	if (status == u"bot_unavailable"_q) return Label(u"Не удалось подтвердить бота @NextAloneBot"_q, u"Could not verify @NextAloneBot"_q);
	if (status == u"secure_store_failed"_q) return Label(u"Недоступно защищённое хранилище устройства"_q, u"Device secure storage is unavailable"_q);
	if (status == u"invalid_data"_q) return Label(u"Бот вернул повреждённую или неполную копию. Повторите операцию"_q, u"The bot returned a damaged or incomplete copy. Try again"_q);
	return Label(u"Не удалось выполнить запрос к боту. Проверьте подключение и повторите операцию"_q, u"Bot request failed. Check your connection and try again"_q);
}

void Run(not_null<Window::SessionController*> controller, Launch start, Fn<void()> changed) {
	const auto launch = std::make_shared<Launch>(std::move(start));
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title());
		box->setWidth(st::boxWideWidth);
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box, StatusText(u"reading"_q), st::boxLabel));
		const auto id = std::make_shared<BotSync::OperationId>(0);
		const auto button = std::make_shared<rpl::variable<QString>>(Label(u"Отмена"_q, u"Cancel"_q));
		box->addButton(button->value(), [=] { BotSync::Cancel(*id); box->closeBox(); });
		box->boxClosing() | rpl::on_next([=] { BotSync::Cancel(*id); }, box->lifetime());
		crl::on_main(box, [=] {
			auto begin = std::move(*launch);
			*id = begin(crl::guard(box, [=](QString stage, int current, int total) {
				text->setText(total ? Label(u"Отправка зашифрованной копии: "_q, u"Sending encrypted copy: "_q)
					+ QString::number(current) + u"/"_q + QString::number(total) : StatusText(stage));
			}), crl::guard(box, [=](BotSync::Result result) {
				text->setText(StatusText(result.message));
				*button = Label(u"Закрыть"_q, u"Close"_q);
				if (changed) changed();
				if (result.document) {
					box->closeBox();
					ShowSettingsImportPreview(controller, *result.document, std::move(result.prepareApply), std::move(result.applied), std::move(result.reviewClosed));
				}
			}));
		});
	}));
}

Ui::PasswordInput *PasswordField(not_null<Ui::GenericBox*> box, const QString &hint) {
	const auto row = box->addRow(object_ptr<Ui::RpWidget>(box));
	row->resize(row->width(), st::defaultInputField.heightMin);
	const auto field = Ui::CreateChild<Ui::PasswordInput>(row, st::defaultInputField, rpl::single(hint));
	row->sizeValue() | rpl::on_next([=](QSize size) { field->resize(size.width(), field->height()); }, row->lifetime());
	return field;
}

void Password(not_null<Window::SessionController*> controller, Fn<void()> changed) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title());
		box->addRow(object_ptr<Ui::FlatLabel>(box, Label(
			u"Используйте один отдельный пароль длиной от 8 символов на всех устройствах. Если копия уже есть, пароль будет проверен. Забытый пароль восстановить нельзя."_q,
			u"Use the same separate password of at least 8 characters on all devices. An existing copy will be checked with it. A forgotten password cannot be recovered."_q), st::boxLabel));
		const auto field = PasswordField(box, Label(u"Пароль синхронизации"_q, u"Sync password"_q));
		const auto confirmation = PasswordField(box, Label(u"Повторите пароль"_q, u"Confirm password"_q));
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->boxClosing() | rpl::on_next([=] { field->setText(QString()); confirmation->setText(QString()); }, box->lifetime());
		box->addButton(rpl::single(Label(u"Сохранить пароль"_q, u"Save password"_q)), [=] {
			const auto value = field->getLastText();
			auto bytes = value.toUtf8();
			if (value.size() < 8 || bytes.size() > 1024 || QString::fromUtf8(bytes) != value
				|| confirmation->getLastText() != value) {
				unigram_settings_file_wipe(bytes.data(), bytes.size());
				field->showError(); return;
			}
			const auto password = std::make_shared<Secrets::Value>(std::move(bytes));
			box->closeBox();
			Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
				return BotSync::Configure(&controller->session(), password, std::move(progress), std::move(done));
			}, changed);
		});
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

void Interval(not_null<Window::SessionController*> controller, Fn<void()> changed) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Интервал проверки"_q, u"Check interval"_q));
		box->addRow(object_ptr<Ui::FlatLabel>(box, Label(
			u"От 15 минут до суток. По умолчанию — 30 минут. Проверки выполняются, пока Unigram запущен. После сна проверка может произойти позже."_q,
			u"From 15 minutes to one day. Default: 30 minutes. Checks run while Unigram is running. Checks may occur later after sleep."_q), st::boxLabel));
		const auto row = box->addRow(object_ptr<Ui::RpWidget>(box));
		row->resize(row->width(), st::defaultInputField.heightMin);
		const auto field = Ui::CreateChild<Ui::InputField>(row, st::defaultInputField,
			rpl::single(Label(u"Минуты: 15–1440"_q, u"Minutes: 15–1440"_q)),
			QString::number(BotSync::IntervalMinutes(&controller->session())));
		row->sizeValue() | rpl::on_next([=](QSize size) { field->resize(size.width(), field->height()); }, row->lifetime());
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(rpl::single(Label(u"Сохранить"_q, u"Save"_q)), [=] {
			auto ok = false;
			const auto minutes = field->getLastText().toInt(&ok);
			if (!ok || minutes < 15 || minutes > 1440) { field->showError(); return; }
			if (!BotSync::SetInterval(&controller->session(), minutes)) { field->showError(); return; }
			if (changed) changed();
			box->closeBox();
		});
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

} // namespace

QString BotCloudStatus(not_null<Window::SessionController*> controller) {
	return StatusText(BotSync::Status(&controller->session()));
}

void PerformBotCloudAction(
		not_null<Window::SessionController*> controller,
		BotCloudAction action,
		Fn<void()> changed) {
	if (action != BotCloudAction::Delete
		&& !BotSync::Configured(&controller->session())
		&& (action != BotCloudAction::Automatic
			|| !BotSync::Enabled(&controller->session()))) {
		Password(controller, crl::guard(controller, [=] {
			if (changed) changed();
			if (BotSync::Configured(&controller->session())) {
				PerformBotCloudAction(controller, action, changed);
			}
		}));
		return;
	}
	const auto start = [=] {
		Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
			switch (action) {
			case BotCloudAction::Send:
				return BotSync::Send(
					&controller->session(),
					std::move(progress),
					std::move(done));
			case BotCloudAction::Restore:
				return BotSync::Receive(
					&controller->session(),
					std::move(progress),
					std::move(done));
			case BotCloudAction::Delete:
				return BotSync::Delete(
					&controller->session(),
					std::move(progress),
					std::move(done));
			case BotCloudAction::Automatic:
				return BotSync::SetEnabled(
					&controller->session(),
					!BotSync::Enabled(&controller->session()),
					std::move(progress),
					std::move(done));
			}
			Unexpected("Invalid bot cloud action.");
		}, changed);
	};
	if (action == BotCloudAction::Automatic
		&& !BotSync::Enabled(&controller->session())) {
		CloudSync::SelectBackend(
			&controller->session(),
			CloudSync::Backend::Bot,
			crl::guard(controller, [=](bool success) {
				if (success) {
					start();
				} else {
					controller->show(Ui::MakeInformBox(Label(
						u"Не удалось сохранить способ синхронизации"_q,
						u"Could not save sync method"_q)));
				}
			}));
	} else if (action == BotCloudAction::Send || action == BotCloudAction::Delete) {
		controller->show(Ui::MakeConfirmBox({
			.text = action == BotCloudAction::Send
				? Label(
					u"Выбранные локальные настройки заменят облачную копию Unigram."_q,
					u"Your selected local settings will replace the Unigram cloud copy."_q)
				: Label(
					u"Удалить облачную копию Unigram? Настройки устройств сохранятся. Отключите автосинхронизацию на других устройствах, чтобы они не создали копию снова."_q,
					u"Delete the Unigram cloud copy? Device settings are retained. Turn off automatic sync on other devices to prevent recreating it."_q),
			.confirmed = start,
			.confirmText = action == BotCloudAction::Send
				? Label(u"Синхронизировать"_q, u"Sync"_q)
				: Label(u"Очистить"_q, u"Clear"_q),
		}));
	} else {
		start();
	}
}

void ShowBotSync(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title());
		box->setWidth(st::boxWideWidth);
		auto builder = Builder(::Settings::Builder::WidgetContext{
			.container = box->verticalLayout(), .controller = controller, .showOther = [](auto) {},
		});
		builder.addDividerText(rpl::single(Label(
			u"Зашифрованная копия выбранных настроек в @NextAloneBot, как в NagramX. Укажите одинаковый отдельный пароль на всех устройствах. Бот получает только шифротекст; пароль хранится в защищённом хранилище этого устройства."_q,
			u"An encrypted copy of selected settings in @NextAloneBot, as in NagramX. Use the same separate password on every device. The bot receives only ciphertext; the password stays in this device's secure storage."_q)));
		const auto text = box->addRow(object_ptr<Ui::FlatLabel>(box, StatusText(BotSync::Status(&controller->session())), st::boxLabel));
		const auto passwordStatus = std::make_shared<rpl::variable<QString>>();
		const auto autoStatus = std::make_shared<rpl::variable<QString>>();
		const auto receiveStatus = std::make_shared<rpl::variable<QString>>();
		const auto intervalStatus = std::make_shared<rpl::variable<QString>>();
		const auto lastCheck = box->addRow(object_ptr<Ui::FlatLabel>(box, QString(), st::boxLabel));
		const auto changed = crl::guard(box, [=] {
			*passwordStatus = BotSync::Configured(&controller->session())
				? Label(u"Сохранён на устройстве"_q, u"Saved on this device"_q) : Label(u"Не настроен"_q, u"Not configured"_q);
			*autoStatus = BotSync::Enabled(&controller->session()) ? Label(u"Включено"_q, u"On"_q) : Label(u"Выключено"_q, u"Off"_q);
			*receiveStatus = BotSync::ReceiveEnabled(&controller->session()) ? Label(u"Включено"_q, u"On"_q) : Label(u"Выключено"_q, u"Off"_q);
			*intervalStatus = QString::number(BotSync::IntervalMinutes(&controller->session())) + Label(u" мин"_q, u" min"_q);
			const auto checked = BotSync::LastCheck(&controller->session());
			lastCheck->setText(Label(u"Последняя проверка: "_q, u"Last check: "_q)
				+ (checked ? QLocale().toString(QDateTime::fromMSecsSinceEpoch(checked), QLocale::ShortFormat)
					: Label(u"ещё не выполнялась"_q, u"not checked yet"_q)));
			text->setText(StatusText(BotSync::Status(&controller->session())));
		});
		changed();
		BotSync::StatusChanges() | rpl::on_next(changed, box->lifetime());
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/bot/connection"_q,
			.title = rpl::single(Label(u"Подключение"_q, u"Connection"_q)),
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/password"_q,
			.title = rpl::single(Label(u"Настроить пароль синхронизации"_q, u"Set up sync password"_q)),
			.label = passwordStatus->value(), .onClick = [=] { Password(controller, changed); },
		});
		builder.addSkip();
		builder.addDivider();
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/bot/cloud-copy"_q,
			.title = rpl::single(Label(u"Облачная копия"_q, u"Cloud copy"_q)),
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/send"_q,
			.title = rpl::single(Label(u"Отправить настройки боту"_q, u"Send settings to bot"_q)),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = Label(u"Выбранные локальные настройки заменят копию Unigram в боте. Устройства с автополучением применят обычные настройки автоматически; остальные — через ручное восстановление."_q,
						u"Selected local settings will replace the Unigram copy in the bot. Devices with automatic receiving apply ordinary settings automatically; others use manual restore."_q),
					.confirmed = [=] { Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
						return BotSync::Send(&controller->session(), std::move(progress), std::move(done));
					}, changed); }, .confirmText = Label(u"Отправить"_q, u"Send"_q),
				}));
			},
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/receive"_q,
			.title = rpl::single(Label(u"Восстановить настройки из бота"_q, u"Restore settings from bot"_q)),
			.onClick = [=] { Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
				return BotSync::Receive(&controller->session(), std::move(progress), std::move(done));
			}, changed); },
		});
		builder.addSkip();
		builder.addDivider();
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/bot/automation"_q,
			.title = rpl::single(Label(u"Автоматическая синхронизация"_q, u"Automatic sync"_q)),
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/automatic"_q,
			.title = rpl::single(Label(u"Автосохранение изменений в боте"_q, u"Automatically save changes to bot"_q)),
			.label = autoStatus->value(),
			.onClick = [=] { Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
				return BotSync::SetEnabled(&controller->session(), !BotSync::Enabled(&controller->session()), std::move(progress), std::move(done));
			}, changed); },
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/auto-receive"_q,
			.title = rpl::single(Label(u"Автоматически получать изменения"_q, u"Automatically receive changes"_q)),
			.label = receiveStatus->value(),
			.onClick = [=] {
				const auto toggle = [=] { Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
					return BotSync::SetReceiveEnabled(&controller->session(), !BotSync::ReceiveEnabled(&controller->session()), std::move(progress), std::move(done));
				}, changed); };
				if (BotSync::ReceiveEnabled(&controller->session())) toggle();
				else controller->show(Ui::MakeConfirmBox({
					.text = Label(u"Выбранные обычные настройки будут применяться автоматически. API-ключи, сеть и ресурсы требуют ручного предпросмотра."_q,
						u"Selected ordinary settings will apply automatically. API keys, network and resources require a manual preview."_q),
					.confirmed = toggle, .confirmText = Label(u"Включить"_q, u"Enable"_q),
				}));
			},
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/interval"_q,
			.title = rpl::single(Label(u"Интервал проверки"_q, u"Check interval"_q)),
			.label = intervalStatus->value(), .onClick = [=] { Interval(controller, changed); },
		});
		builder.addDividerText(rpl::single(Label(
			u"Изменения отправляются после редактирования. Получение — при запуске Unigram и через выбранный интервал, пока приложение работает. Интервал настраивается отдельно на каждом устройстве. При конфликте потребуется ручное восстановление. Выбор настроек — в «Перенос настроек»; API-ключи, сеть и ресурсы принимаются только через ручной предпросмотр. Данные входа и локальные пароли не переносятся."_q,
			u"Changes are uploaded after editing. Receiving runs on starting Unigram and at the chosen interval while the app is running. Each device has its own interval. Conflicts require manual restore. Choose settings to sync in Settings transfer; API keys, network and resources are received only through a manual preview. Login data and local passcodes are excluded."_q)));
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/bot/data"_q,
			.title = rpl::single(Label(u"Управление данными"_q, u"Data management"_q)),
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/delete"_q,
			.title = rpl::single(Label(u"Удалить копию из бота"_q, u"Delete copy from bot"_q)),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = Label(u"Удалить зашифрованную копию Unigram из бота? Настройки устройств сохранятся. Отключите автосохранение на остальных устройствах, чтобы они не создали копию снова."_q,
						u"Delete the encrypted Unigram copy from the bot? Device settings are retained. Turn off auto-save on other devices to prevent recreating the copy."_q),
					.confirmed = [=] { Run(controller, [=](BotSync::Progress progress, BotSync::Callback done) {
						return BotSync::Delete(&controller->session(), std::move(progress), std::move(done));
					}, changed); }, .confirmText = Label(u"Удалить"_q, u"Delete"_q),
				}));
			},
		});
		AddSettingsRow(builder, { .id = u"unigram/bot/forget"_q,
			.title = rpl::single(Label(u"Забыть пароль на этом устройстве"_q, u"Forget password on this device"_q)),
			.onClick = [=] {
				controller->show(Ui::MakeConfirmBox({
					.text = Label(u"Удалить сохранённый пароль и выключить автоотправку и автополучение на этом устройстве? Копия в боте сохранится."_q,
						u"Remove the saved password and turn off automatic sending and receiving on this device? The bot copy is retained."_q),
					.confirmed = [=] { BotSync::Forget(&controller->session(), crl::guard(box, [=](BotSync::Result result) {
						changed(); text->setText(StatusText(result.message));
					})); }, .confirmText = Label(u"Забыть"_q, u"Forget"_q),
				}));
			},
		});
		box->addButton(rpl::single(Label(u"Закрыть"_q, u"Close"_q)), [=] { box->closeBox(); });
	}));
}

} // namespace Unigram::Settings
