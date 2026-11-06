#include "unigram/proxy/xray_settings.h"

#include "unigram/proxy/xray.h"
#include "unigram/proxy/xray_config.h"
#include "unigram/proxy/xray_node_fields.h"
#include "unigram/proxy/xray_qr.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/chat_qr.h"
#include "boxes/connection_box.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "lang/lang_keys.h"
#include "settings/settings_common.h"
#include "ui/layers/show.h"
#include "ui/widgets/checkbox.h"
#include "crl/crl_on_main.h"
#include "crl/crl_async.h"
#include "settings/settings_builder.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/slide_wrap.h"
#include "window/window_session_controller.h"

#include <QtCore/QDateTime>
#include <QtCore/QLocale>
#include <QtCore/QJsonDocument>
#include <QtCore/QUrl>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include "styles/style_layers.h"
#include "styles/style_boxes.h"
#include "styles/style_connection_box.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString StatusText() {
	const auto value = Xray::Status();
	if (value == u"auto_on"_q) return Label(u"Xray включён автоматически"_q, u"Xray started automatically"_q);
	if (value == u"starting"_q) return Label(u"Запуск Xray…"_q, u"Starting Xray…"_q);
	if (value == u"start_failed"_q) return Label(u"Не удалось запустить Xray. Проверьте узел и повторите включение."_q, u"Xray could not start. Check the node and try enabling it again."_q);
	if (value == u"updating"_q) return Label(u"Загрузка и проверка узлов…"_q, u"Downloading and validating nodes…"_q);
	if (value == u"updated"_q) return Label(u"Узлы обновлены"_q, u"Nodes updated"_q);
	if (value == u"update_failed"_q) return Label(u"Не удалось обновить подписку. Прежние узлы сохранены. Проверьте ссылку и соединение."_q, u"Subscription update failed. Previous nodes were kept. Check the URL and connection."_q);
	if (value == u"no_nodes"_q) return Label(u"Добавьте подписку и выберите узел"_q, u"Add a subscription and select a node"_q);
	if (value == u"invalid_url"_q) return Label(u"Нужна HTTPS-ссылка без логина, пароля и фрагмента"_q, u"Use an HTTPS URL without user credentials or a fragment"_q);
	if (value == u"storage_failed"_q) return Label(u"Не удалось сохранить настройки Xray"_q, u"Could not save Xray settings"_q);
	if (value == u"edited"_q) return Label(u"Локальные настройки узла сохранены"_q, u"Local node settings saved"_q);
	if (value == u"edit_failed"_q) return Label(u"Нужен один корректный узел в JSON outbounds"_q, u"Enter one valid node in JSON outbounds"_q);
	if (value == u"checking"_q) return Label(u"Проверка HTTPS через узлы…"_q, u"Testing HTTPS through nodes…"_q);
	if (value == u"checked"_q) return Label(u"Проверка узлов завершена"_q, u"Node checks completed"_q);
	if (value == u"check_partial"_q) return Label(u"Проверена часть узлов; достигнут лимит времени"_q, u"Some nodes checked; time limit reached"_q);
	if (value == u"check_failed"_q) return Label(u"Не удалось завершить проверку узлов"_q, u"Could not complete node checks"_q);
	if (value == u"busy"_q) return Label(u"Дождитесь операции; можно сохранить до 8 источников"_q, u"Wait for the operation; up to 8 sources can be saved"_q);
	if (value == u"cancelled"_q) return Label(u"Обновление отменено"_q, u"Update cancelled"_q);
	return Xray::Active() ? Label(u"Xray включён"_q, u"Xray is on"_q) : Label(u"Xray выключен"_q, u"Xray is off"_q);
}

void Input(std::shared_ptr<Ui::Show> show, int mode, const QString &key = {}, const QString &initialText = {}) {
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		const auto interval = mode == 1;
		const auto delay = mode == 2;
		const auto edit = mode == 3;
		const auto sourceUrl = mode == 4;
		const auto numeric = interval || delay;
		box->setTitle(interval ? Label(u"Интервал обновления"_q, u"Update interval"_q)
			: delay ? Label(u"Задержка автовключения"_q, u"Auto-start delay"_q)
			: edit ? Label(u"Локальные настройки узла"_q, u"Local node settings"_q)
			: sourceUrl ? Label(u"Изменить ссылку подписки"_q, u"Change subscription URL"_q)
			: Label(u"Добавить источник"_q, u"Add source"_q));
		box->setWidth(st::boxWideWidth);
		auto savedUrl = QString();
		if (sourceUrl) for (const auto &entry : Xray::Sources()) {
			const auto source = entry.toObject();
			if (source.value(u"id"_q).toString() == key) savedUrl = source.value(u"url"_q).toString();
		}
		const auto row = box->addRow(object_ptr<Ui::RpWidget>(box));
		const auto field = Ui::CreateChild<Ui::InputField>(row, st::defaultInputField,
			numeric ? Ui::InputField::Mode::SingleLine : Ui::InputField::Mode::MultiLine,
			rpl::single(interval ? Label(u"Часы: 1–168"_q, u"Hours: 1–168"_q)
				: delay ? Label(u"Секунды: 1–300"_q, u"Seconds: 1–300"_q)
				: edit ? u"JSON outbounds"_q
				: Label(u"HTTPS-подписка или ссылки на узлы"_q, u"HTTPS subscription or node links"_q)),
			interval ? QString::number(Xray::IntervalHours()) : delay ? QString::number(Xray::AutoDelaySeconds())
				: edit ? Xray::EditText(key) : sourceUrl ? savedUrl : initialText);
		field->setMaxLength(numeric ? 3 : Xray::kMaxSubscriptionBytes);
		if (!numeric) field->setMinHeight(st::defaultInputField.heightMin * 4);
		row->resize(row->width(), field->height());
		row->sizeValue() | rpl::on_next([=](QSize size) {
			field->resize(size.width(), field->height());
		}, row->lifetime());
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->boxClosing() | rpl::on_next([=] { field->setText(QString()); }, box->lifetime());
		const auto saving = std::make_shared<bool>(false);
		if (!numeric) {
			box->boxClosing() | rpl::on_next([=] { if (*saving) Xray::CancelUpdate(); }, box->lifetime());
			Xray::Changes() | rpl::on_next([=] {
				if (!*saving || Xray::Busy()) return;
				*saving = false;
				if (Xray::Status() == (edit ? u"edited"_q : u"updated"_q)) box->closeBox(); else field->showError();
			}, box->lifetime());
		}
		box->addButton(rpl::single(Label(u"Сохранить"_q, u"Save"_q)), [=] {
			if (*saving) return;
			const auto text = field->getLastText();
			if (numeric) {
				auto ok = false;
				const auto hours = text.toInt(&ok);
				if (!ok || hours < 1 || hours > (delay ? 300 : 168)) { field->showError(); return; }
				if (delay) Xray::SetAutoDelaySeconds(hours); else Xray::SetIntervalHours(hours);
			} else {
				if (text.trimmed().isEmpty() || Xray::Busy()) { field->showError(); return; }
				if (edit) Xray::Edit(key, text);
				else if (sourceUrl) Xray::UpdateSourceUrl(key, text);
				else Xray::Add(text);
				if (Xray::Busy()) *saving = true; else field->showError();
				return;
			}
			box->closeBox();
		});
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

void NodeEditor(std::shared_ptr<Ui::Show> show, const QString &key) {
	using namespace Xray::Editor;
	const auto nodes = QJsonDocument::fromJson(Xray::EditText(key).toUtf8()).object().value(u"outbounds"_q).toArray();
	if (nodes.isEmpty()) return;
	const auto outbound = nodes.first().toObject();
	if (outbound.isEmpty()) return;
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Редактировать прокси"_q, u"Edit proxy"_q));
		box->setWidth(st::boxWideWidth);
		const auto content = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		struct Row {
			Field spec;
			Ui::InputField *input = nullptr;
			Ui::Checkbox *check = nullptr;
			Ui::SlideWrap<Ui::VerticalLayout> *wrap = nullptr;
		};
		const auto rows = box->lifetime().make_state<std::vector<Row>>();
		const auto value = [](const Row &row) {
			return row.check ? (row.check->checked() ? u"true"_q : u"false"_q) : row.input->getLastText();
		};
		const auto current = [=](const QString &path) {
			for (const auto &row : *rows) if (row.spec.path == path) return value(row);
			return QString();
		};
		const auto visible = [=](const Field &field) {
			return (field.network.isEmpty() || field.network == Network(current(u"streamSettings/network"_q)))
				&& (field.security.isEmpty() || field.security == current(u"streamSettings/security"_q).trimmed().toLower());
		};
		const auto refresh = [=] { for (const auto &row : *rows) row.wrap->toggle(visible(row.spec), anim::type::instant); };
		const auto fields = Fields(outbound);
		for (const auto &section : { u"main"_q, u"account"_q, u"transport"_q, u"security"_q, u"other"_q }) {
			content->add(object_ptr<Ui::FlatLabel>(content,
				section == u"main"_q ? Label(u"Основные"_q, u"General"_q)
				: section == u"account"_q ? outbound.value(u"protocol"_q).toString().toUpper()
				: section == u"transport"_q ? Label(u"Соединение"_q, u"Connection"_q)
				: section == u"security"_q ? Label(u"Безопасность"_q, u"Security"_q)
				: Label(u"Дополнительные настройки"_q, u"Additional settings"_q), st::boxDividerLabel), st::proxyAboutPadding);
			for (const auto &field : fields) {
				if (field.section != section) continue;
				const auto wrap = content->add(object_ptr<Ui::SlideWrap<Ui::VerticalLayout>>(content, object_ptr<Ui::VerticalLayout>(content)));
				const auto group = wrap->entity();
				auto row = Row{ field, nullptr, nullptr, wrap };
				if (field.type == Type::Boolean) {
					row.check = group->add(object_ptr<Ui::Checkbox>(group, Label(field.ru, field.en), Text(outbound, field) == u"true"_q), st::proxyUsePadding);
				} else {
					group->add(object_ptr<Ui::FlatLabel>(group, Label(field.ru, field.en), st::boxLabel), st::proxyAboutPadding);
					row.input = group->add(object_ptr<Ui::InputField>(group, st::defaultInputField,
						Ui::InputField::Mode::SingleLine, rpl::single(Label(field.ru, field.en)), Text(outbound, field)), st::proxyUsePadding);
					row.input->setMaxLength(std::max(int(Text(outbound, field).size()), field.path == u"tag"_q ? 120 : 8192));
					if (!field.choices.isEmpty()) {
						const auto input = row.input;
						const auto choose = ::Settings::AddButtonWithIcon(group, rpl::single(Label(u"Выбрать…"_q, u"Choose…"_q)), st::settingsButton);
						choose->setClickedCallback(crl::guard(box, [=] {
							show->showBox(Box([=](not_null<Ui::GenericBox*> choice) {
								auto options = std::vector<QString>();
								for (const auto &entry : field.choices) options.push_back(entry.isEmpty() ? Label(u"По умолчанию"_q, u"Default"_q) : entry);
									SingleChoiceBox(choice, { .title = rpl::single(Label(field.ru, field.en)), .options = options,
									.initialSelection = int(field.choices.indexOf(input->getLastText())),
									.callback = crl::guard(box, [=](int index) { input->setText(field.choices[index]); choice->closeBox(); refresh(); }),
								});
							}));
						}));
					}
					row.input->changes() | rpl::on_next(refresh, box->lifetime());
				}
				rows->push_back(row);
			}
		}
		refresh();
		const auto error = content->add(object_ptr<Ui::FlatLabel>(content, QString(), st::boxLabel), st::proxyAboutPadding);
		const auto saving = box->lifetime().make_state<bool>(false);
		const auto connect = box->lifetime().make_state<bool>(false);
		box->boxClosing() | rpl::on_next([=] { if (*saving) Xray::CancelUpdate(); }, box->lifetime());
		Xray::Changes() | rpl::on_next([=] {
			if (!*saving || Xray::Busy()) return;
			*saving = false;
			if (Xray::Status() != u"edited"_q) { error->setText(StatusText()); return; }
			if (*connect && !Xray::EditText(key).isEmpty()
				&& !(Xray::Selected() == key && (Xray::Active() || Xray::Status() == u"starting"_q))) {
				Xray::Select(key);
				if (Xray::Selected() == key && !Xray::Active() && Xray::Status() != u"starting"_q) Xray::SetEnabled(true);
			}
			box->closeBox();
		}, box->lifetime());
		const auto save = [=](bool start) {
			if (*saving) return;
			if (Xray::Busy()) { error->setText(Label(u"Дождитесь текущей операции"_q, u"Wait for the current operation"_q)); return; }
			auto edited = outbound;
			for (const auto &row : *rows) {
				if (!visible(row.spec)) continue;
				const auto text = value(row);
				auto ok = true;
				const auto number = text.toInt(&ok);
				if ((row.spec.required && text.trimmed().isEmpty())
					|| (row.spec.type == Type::Port && (!ok || number < 1 || number > 65535))
					|| (row.spec.type == Type::Number && !text.isEmpty() && !ok)) {
					row.input->showError(); row.input->setFocusFast(); return;
				}
				edited = Apply(edited, row.spec, text);
			}
			*connect = start;
			Xray::Edit(key, QString::fromUtf8(QJsonDocument(QJsonObject{ { u"outbounds"_q, QJsonArray{ edited } } }).toJson(QJsonDocument::Compact)));
			*saving = Xray::Busy();
			if (!*saving) error->setText(StatusText());
		};
		box->addButton(rpl::single(Label(u"Сохранить и подключить"_q, u"Save and connect"_q)), [=] { save(true); });
		box->addButton(rpl::single(Label(u"Сохранить"_q, u"Save"_q)), [=] { save(false); });
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

bool QrProcessing = false;

void SelectQrPayload(std::shared_ptr<Ui::Show> show, QStringList values) {
	if (values.size() == 1) { Input(show, 0, {}, values.front()); return; }
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Выберите QR-код"_q, u"Choose a QR code"_q));
		const auto content = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		for (auto i = 0; i < values.size(); ++i) {
			const auto button = ::Settings::AddButtonWithIcon(content,
				rpl::single(u"QR "_q + QString::number(i + 1)), st::settingsButton);
			button->setClickedCallback([=] { box->closeBox(); Input(show, 0, {}, values[i]); });
		}
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void DecodeQr(std::shared_ptr<Ui::Show> show, QString path, QByteArray bytes, QImage image = {}) {
	if (QrProcessing) {
		show->showBox(Ui::MakeInformBox(Label(u"Дождитесь распознавания изображения."_q, u"Wait for the image to be read."_q)));
		return;
	}
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		QrProcessing = true;
		box->setTitle(Label(u"Добавить по QR-коду"_q, u"Add from QR code"_q));
		box->addRow(object_ptr<Ui::FlatLabel>(box, Label(u"Распознавание изображения…"_q, u"Reading image…"_q), st::boxLabel));
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		const auto done = crl::guard(box, [=](bool valid, QStringList values) {
			box->closeBox();
			if (!valid || values.isEmpty()) {
				show->showBox(Ui::MakeInformBox(valid
					? Label(u"QR-код не найден. Выберите другое изображение."_q, u"No QR code found. Choose another image."_q)
					: Label(u"Не удалось прочитать изображение. Используйте PNG, JPEG, WebP или BMP до 16 МБ и 16 мегапикселей."_q,
						u"Could not read the image. Use PNG, JPEG, WebP or BMP up to 16 MB and 16 megapixels."_q)));
			} else SelectQrPayload(show, std::move(values));
		});
		crl::async([=] {
			const auto decoded = image.isNull() ? Xray::Qr::ReadImage(path, bytes) : image;
			const auto valid = !decoded.isNull() && Xray::Qr::ImageSize(decoded.size());
			auto values = valid ? Chats::ReadQrCodes(decoded) : QStringList();
			crl::on_main([=, values = std::move(values)]() mutable {
				QrProcessing = false;
				done(valid, std::move(values));
			});
		});
	}));
}

void CheckNodesImpl(std::shared_ptr<Ui::Show> show, const QString &key = {}) {
	if (!Xray::Active()) { Xray::CheckNodes(key); return; }
	show->showBox(Ui::MakeConfirmBox({
		.text = Label(u"На время проверки соединение через Xray приостановится, затем возобновится. Проверить узлы?"_q,
			u"The Xray connection will pause during the check, then resume. Test nodes?"_q),
		.confirmed = [=](Fn<void()> close) {
			close();
			Xray::CheckNodes(key);
		},
		.confirmText = Label(u"Проверить"_q, u"Test"_q),
	}));
}

void SourceActions(std::shared_ptr<Ui::Show> show, const QString &id) {
	for (const auto &item : Xray::Sources()) {
		const auto source = item.toObject();
		if (source.value(u"id"_q).toString() != id) continue;
		show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
			const auto url = source.value(u"url"_q).toString();
			box->setTitle(url.isEmpty() ? Label(u"Импортированные прокси"_q, u"Imported proxies"_q) : QUrl(url).host());
			const auto nodes = source.value(u"nodes"_q).toArray().size();
			auto info = Label(u"Узлов: "_q, u"Nodes: "_q) + QString::number(nodes)
				+ u" / "_q + QString::number(source.value(u"received"_q).toInt(nodes));
			const auto checked = qint64(source.value(u"checked"_q).toDouble());
			if (checked) info += u"\n"_q + Label(u"Обновлено: "_q, u"Updated: "_q)
				+ QLocale().toString(QDateTime::fromMSecsSinceEpoch(checked), QLocale::ShortFormat);
			box->addRow(object_ptr<Ui::FlatLabel>(box, info, st::boxLabel));
			if (!url.isEmpty()) box->addButton(rpl::single(Label(u"Изменить ссылку"_q, u"Edit URL"_q)), [=] {
				box->closeBox(); Input(show, 4, id);
			});
			box->addButton(tr::lng_proxy_menu_delete(), [=] {
				box->closeBox();
				show->showBox(Ui::MakeConfirmBox({
					.text = Label(u"Удалить подписку, её узлы и локальные правки с устройства?"_q,
						u"Delete this subscription, its nodes and local edits from this device?"_q),
					.confirmed = [=] { Xray::Remove(id); },
					.confirmText = tr::lng_proxy_menu_delete(tr::now),
				}));
			});
			box->addButton(tr::lng_close(), [=] { box->closeBox(); });
		}));
		return;
	}
}

void FillSubscriptions(not_null<Ui::VerticalLayout*> content, std::shared_ptr<Ui::Show> show) {
	const auto button = [&](QString text, Fn<void()> callback) {
		const auto result = ::Settings::AddButtonWithIcon(content, rpl::single(std::move(text)), st::settingsButton);
		result->setClickedCallback(std::move(callback));
	};
	const auto check = [&](QString text, bool value, Fn<void(bool)> callback) {
		const auto result = content->add(object_ptr<Ui::Checkbox>(content, text, value), st::proxyUsePadding);
		result->checkedChanges() | rpl::on_next(std::move(callback), result->lifetime());
	};
	const auto info = [&](QString text) {
		content->add(object_ptr<Ui::FlatLabel>(content, std::move(text), st::boxDividerLabel), st::proxyAboutPadding);
	};
	for (const auto &item : Xray::Sources()) {
		const auto source = item.toObject();
		const auto id = source.value(u"id"_q).toString();
		const auto host = QUrl(source.value(u"url"_q).toString()).host();
		button((host.isEmpty() ? Label(u"Импортированные прокси"_q, u"Imported proxies"_q) : host)
			+ u" · "_q + QString::number(source.value(u"nodes"_q).toArray().size()), [=] { SourceActions(show, id); });
	}
	button(Label(u"Добавить подписку или конфигурацию"_q, u"Add subscription or configuration"_q), [=] { Input(show, 0); });
	button(Label(u"Добавить по QR-коду"_q, u"Add from QR code"_q), [=] { ShowXrayQrImport(show); });
	button(Label(u"Обновить подписки"_q, u"Update subscriptions"_q), [] { Xray::Refresh(); });
	button(Label(u"Проверить прокси"_q, u"Test proxies"_q), [=] { CheckNodesImpl(show); });
	if (Xray::Busy()) button(Label(u"Отменить операцию"_q, u"Cancel operation"_q), [] { Xray::CancelUpdate(); });
	info(StatusText());
	check(Label(u"Обновлять автоматически"_q, u"Update automatically"_q), Xray::AutoUpdate(), [](bool value) { Xray::SetAutoUpdate(value); });
	if (Xray::AutoUpdate()) button(Label(u"Интервал обновления: "_q, u"Update interval: "_q)
		+ QString::number(Xray::IntervalHours()) + Label(u" ч"_q, u" h"_q), [=] { Input(show, 1); });
	info(Label(u"Подписки обновляются, пока работает приложение. Локальные правки узлов сохраняются."_q,
		u"Subscriptions update while the app is running. Local node edits are kept."_q));
	check(Label(u"Автовключение Xray"_q, u"Auto-start Xray"_q), Xray::Automatic(), [](bool value) { Xray::SetAutomatic(value); });
	button(Label(u"При отсутствии соединения: "_q, u"When connection is unavailable: "_q)
		+ QString::number(Xray::AutoDelaySeconds()) + Label(u" с"_q, u" s"_q), [=] { Input(show, 2); });
	info(Label(u"Если Telegram не подключается, выбранный прокси Xray включается после заданной задержки. Ручное отключение или смена прокси не меняют эту настройку."_q,
		u"If Telegram cannot connect, the selected Xray proxy starts after the configured delay. Turning off or changing the proxy does not change this setting."_q));
	if (Xray::WebviewsSupported()) {
		check(Label(u"Mini Apps и встроенный браузер"_q, u"Mini Apps and in-app browser"_q), Xray::Webviews(), [](bool value) { Xray::SetWebviews(value); });
		info(Label(u"Использовать активный Xray для WebView приложения. После изменения переоткройте Mini App или браузер."_q,
			u"Use the active Xray proxy for app WebViews. Reopen the Mini App or browser after changing this setting."_q));
	}
}

} // namespace

QString XrayLabel(const QString &ru, const QString &en) { return Label(ru, en); }

void ShowXrayInput(std::shared_ptr<Ui::Show> show, int mode, const QString &key) {
	if (mode == 3) NodeEditor(std::move(show), key); else Input(std::move(show), mode == 5 ? 3 : mode, key);
}

void ShowXrayQrImport(std::shared_ptr<Ui::Show> show) {
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Добавить по QR-коду"_q, u"Add from QR code"_q));
		const auto content = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		const auto file = ::Settings::AddButtonWithIcon(content,
			rpl::single(Label(u"Выбрать изображение"_q, u"Choose image"_q)), st::settingsButton);
		file->setClickedCallback([=] {
			FileDialog::GetOpenPath(Core::App().getFileDialogParent(), Label(u"QR-код прокси"_q, u"Proxy QR code"_q),
				u"Images (*.png *.jpg *.jpeg *.webp *.bmp)"_q, crl::guard(box, [=](FileDialog::OpenResult &&result) {
					if (result.paths.isEmpty() && result.remoteContent.isEmpty()) return;
					box->closeBox();
					DecodeQr(show, result.paths.isEmpty() ? QString() : result.paths.front(), std::move(result.remoteContent));
				}));
		});
		const auto clipboard = ::Settings::AddButtonWithIcon(content,
			rpl::single(Label(u"Изображение из буфера обмена"_q, u"Image from clipboard"_q)), st::settingsButton);
		clipboard->setClickedCallback([=] {
			const auto image = QGuiApplication::clipboard()->image();
			if (image.isNull()) {
				show->showBox(Ui::MakeInformBox(Label(u"В буфере обмена нет изображения."_q, u"The clipboard has no image."_q)));
				return;
			}
			box->closeBox(); DecodeQr(show, {}, {}, image);
		});
		box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
	}));
}

void CheckXrayNodes(std::shared_ptr<Ui::Show> show, const QString &key) { CheckNodesImpl(std::move(show), key); }

void ShowXraySubscriptions(std::shared_ptr<Ui::Show> show) {
	show->showBox(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Настройки Xray"_q, u"Xray settings"_q));
		box->setWidth(st::boxWideWidth);
		const auto content = box->addRow(object_ptr<Ui::VerticalLayout>(box), style::margins());
		FillSubscriptions(content, show);
		const auto pending = std::make_shared<bool>(false);
		Xray::Changes() | rpl::on_next([=] {
			if (*pending) return;
			*pending = true;
			crl::on_main(box, [=] {
				const auto top = box->scrollTop();
				*pending = false;
				content->clear(); FillSubscriptions(content, show);
				box->scrollToY(top);
			});
		}, box->lifetime());
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

void AddXraySectionButton(Builder &builder, not_null<Window::SessionController*> controller) {
	if (!Xray::Supported()) return;
	builder.addButton({ .id = u"unigram/xray"_q, .title = tr::lng_proxy_settings(),
		.icon = { &st::menuIconSettings },
		.onClick = [=] { ProxiesBoxController::Show(controller); },
	});
}

} // namespace Unigram::Settings
