#include "nx/settings/settings_transfer_section.h"
#include "nx/settings/server_sync_section.h"
#include "nx/settings/bot_sync_section.h"

#include "core/application.h"
#include "core/file_utilities.h"
#include "nx/secrets/secret_store.h"
#include "nx/settings/general_settings.h"
#include "nx/settings/settings_transfer.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/confirm_box.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <sstream>

namespace Nx::Settings {
namespace {

namespace Transfer = SettingsTransfer;
namespace File = Sync::File;
using namespace Sync::Contracts;
using Builder = ::Settings::Builder::SectionBuilder;
bool Processing = false;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Text(std::string_view value) { return QString::fromUtf8(value.data(), int(value.size())); }
QString Title() { return Label(u"Перенос настроек"_q, u"Settings transfer"_q); }

bool Busy(not_null<Window::SessionController*> controller) {
	if (!Processing) return false;
	controller->show(Ui::MakeInformBox(Label(u"Дождитесь обработки текущего файла"_q, u"Wait for the current file to finish"_q)));
	return true;
}

QString Category(std::string_view id) {
	if (id == "appearance") return Label(u"Интерфейс"_q, u"Appearance"_q);
	if (id == "chats") return Label(u"Список чатов"_q, u"Chat list"_q);
	if (id == "messages") return Label(u"Сообщения"_q, u"Messages"_q);
	if (id == "translation") return Label(u"Переводчик и AI"_q, u"Translator and AI"_q);
	if (id == "history") return Label(u"Настройки истории"_q, u"History preferences"_q);
	if (id == "network") return Label(u"Сеть"_q, u"Network"_q);
	if (id == "resources") return Label(u"Локальные ресурсы"_q, u"Local resources"_q);
	return Label(u"API-ключи"_q, u"API keys"_q);
}

QString DirectionLabel(Direction direction) {
	switch (direction) {
	case Direction::Off: return Label(u"Выключено"_q, u"Off"_q);
	case Direction::Send: return Label(u"Только отправка"_q, u"Send only"_q);
	case Direction::Receive: return Label(u"Только получение"_q, u"Receive only"_q);
	case Direction::Both: return Label(u"Отправка и получение"_q, u"Send and receive"_q);
	default: return Label(u"По умолчанию"_q, u"Default"_q);
	}
}

void Error(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeInformBox(Label(
		u"Операция не завершена. Проверьте пароль, аккаунт, файл и доступ к защищённому хранилищу. "
		"После ошибки применения повторите запуск NX для восстановления."_q,
		u"The operation did not complete. Check the password, account, file and secure storage. "
		"Restart NX after an apply error to complete recovery."_q)));
}

void ChooseDirection(not_null<Window::SessionController*> controller, std::string id, bool category) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		auto options = std::vector<QString>();
		for (auto i = 0; i != (category ? 4 : 5); ++i) options.push_back(DirectionLabel(Direction(i)));
		const auto selection = Transfer::Selection();
		if (!selection) { box->closeBox(); Error(controller); return; }
		const auto &values = category ? selection->categories : selection->fields;
		const auto selected = values.find(id);
		SingleChoiceBox(box, {
			.title = rpl::single(category ? Category(id) : Transfer::FieldTitle(*Find(id))),
			.options = options,
			.initialSelection = selected == values.end() ? (category ? (id == "network" || id == "resources" || id == "apiKeys" ? 0 : 3) : 4) : int(selected->second),
			.callback = crl::guard(controller, [=](int value) {
				if (!Transfer::Select(id, category, Direction(value))) Error(controller);
			}),
		});
	}));
}

rpl::producer<QString> Mode(std::string id, bool category) {
	const auto read = [=] {
		const auto selection = Transfer::Selection();
		if (!selection) return Label(u"Недоступно"_q, u"Unavailable"_q);
		const auto &values = category ? selection->categories : selection->fields;
		const auto i = values.find(id);
		return DirectionLabel(i != values.end() ? i->second : !category ? Direction::Inherit
			: id == "network" || id == "resources" || id == "apiKeys" ? Direction::Off : Direction::Both);
	};
	return rpl::single(read()) | rpl::then(Transfer::SelectionChanges() | rpl::map(read));
}

void ShowCategory(not_null<Window::SessionController*> controller, std::string id) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Category(id));
		box->setWidth(st::boxWideWidth);
		auto builder = Builder(::Settings::Builder::WidgetContext{
			.container = box->verticalLayout(), .controller = controller,
			.showOther = [](auto) {},
		});
		builder.addButton({
			.id = u"nx/transfer/category"_q,
			.title = rpl::single(Label(u"Режим категории"_q, u"Category mode"_q)),
			.label = Mode(id, true),
			.onClick = [=] { ChooseDirection(controller, id, true); },
		});
		for (const auto &field : Fields()) {
			if (field.category != id || !Transfer::Transferable(field)) continue;
			const auto wire = std::string(field.id);
			builder.addButton({
				.id = u"nx/transfer/"_q + Text(wire),
				.title = rpl::single(Transfer::FieldTitle(field)),
				.label = Mode(wire, false),
				.onClick = [=] { ChooseDirection(controller, wire, false); },
			});
		}
		if (id == "apiKeys") builder.addDividerText(rpl::single(Label(
			u"Выберите каждый нужный ключ отдельно. Включение категории не включает ключи автоматически."_q,
			u"Select each required key individually. Enabling the category does not select keys automatically."_q)));
		box->addButton(rpl::single(Label(u"Закрыть"_q, u"Close"_q)), [=] { box->closeBox(); });
	}));
}

Ui::PasswordInput *PasswordField(not_null<Ui::GenericBox*> box, const QString &hint) {
	const auto row = box->addRow(object_ptr<Ui::RpWidget>(box));
	row->resize(row->width(), st::defaultInputField.heightMin);
	const auto field = Ui::CreateChild<Ui::PasswordInput>(row, st::defaultInputField, rpl::single(hint));
	row->sizeValue() | rpl::on_next([=](QSize size) { field->resize(size.width(), field->height()); }, row->lifetime());
	return field;
}

void Password(not_null<Window::SessionController*> controller, bool exporting,
		Fn<void(std::shared_ptr<Secrets::Value>)> done) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Title());
		box->addRow(object_ptr<Ui::FlatLabel>(box, Label(
			u"Используйте отдельный пароль файла. Сохраните его: восстановить забытый пароль нельзя."_q,
			u"Use a separate file password. Keep it safe: a forgotten password cannot be recovered."_q), st::boxLabel));
		const auto field = PasswordField(box, Label(u"Пароль файла"_q, u"File password"_q));
		const auto confirmation = exporting ? PasswordField(box, Label(u"Повторите пароль"_q, u"Confirm password"_q)) : nullptr;
		box->setFocusCallback([=] { field->setFocusFast(); });
		box->addButton(rpl::single(Label(u"Продолжить"_q, u"Continue"_q)), [=] {
			const auto text = field->getLastText();
			auto utf8 = text.toUtf8();
			if (utf8.isEmpty() || utf8.size() > 1024 || QString::fromUtf8(utf8) != text
				|| (confirmation && confirmation->getLastText() != text)) {
				nx_settings_file_wipe(utf8.data(), utf8.size());
				field->showError();
				return;
			}
			field->setText(QString());
			if (confirmation) confirmation->setText(QString());
			box->closeBox();
			done(std::make_shared<Secrets::Value>(std::move(utf8)));
		});
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

void ShowPreview(not_null<Window::SessionController*> controller, const File::Document &document, bool replace, Fn<void()> preparing = nullptr, Fn<void()> applied = nullptr, Fn<void()> closed = nullptr) {
	auto categories = std::set<std::string>();
	if (replace) {
		const auto selection = Transfer::Selection();
		if (!selection) { Error(controller); return; }
		for (const auto &field : Fields()) {
			if (File::GroupFor(field) == File::Group::Preferences
				&& File::DecisionFor(field, Platform::Desktop, Operation::Import, *selection) == Decision::Allow) categories.emplace(field.category);
		}
	}
	auto preview = Transfer::Preview(&controller->session(), document, categories);
	if (!preview) { if (closed) closed(); Error(controller); return; }
	controller->show(Box([=, preview = std::move(*preview)](not_null<Ui::GenericBox*> box) {
		box->setTitle(Label(u"Предпросмотр изменений"_q, u"Preview changes"_q));
		box->boxClosing() | rpl::on_next([=] { if (closed) closed(); }, box->lifetime());
		box->setWidth(st::boxWideWidth);
		const auto approved = std::make_shared<std::set<std::string>>();
		for (const auto &change : preview.changes()) {
			const auto field = Find(change.id);
			const auto staged = change.group == File::Group::Network || change.group == File::Group::Resources;
			const auto title = Transfer::FieldTitle(*field);
			if (staged) {
				box->addRow(object_ptr<Ui::FlatLabel>(box, title + Label(
					u": нужно отдельное применение сети или сопоставление папки"_q,
					u": requires separate network approval or folder mapping"_q), st::boxLabel));
				continue;
			}
			const auto selected = change.group == File::Group::Preferences;
			if (selected) approved->emplace(change.id);
			const auto checkbox = box->addRow(object_ptr<Ui::Checkbox>(box, title, selected));
			box->addRow(object_ptr<Ui::FlatLabel>(box, field->secret
				? Label(u"Заменить выбранный ключ"_q, u"Replace selected key"_q)
				: Transfer::Display(*field, change.before).left(160) + u" → "_q + Transfer::Display(*field, change.after).left(160), st::boxLabel));
			checkbox->checkedChanges() | rpl::on_next([=](bool value) {
				if (value) approved->emplace(change.id);
				else approved->erase(change.id);
			}, box->lifetime());
		}
		for (const auto &[id, reason] : preview.skipped()) {
			box->addRow(object_ptr<Ui::FlatLabel>(box, Transfer::FieldTitle(*Find(id)) + u": "_q
				+ (reason == Decision::UnsupportedPlatform ? Label(u"нет на этой платформе"_q, u"unavailable on this platform"_q)
				: Label(u"импорт отключён в настройках переноса"_q, u"import disabled in transfer preferences"_q)), st::boxLabel));
		}
		if (preview.changes().empty()) box->addRow(object_ptr<Ui::FlatLabel>(box, Label(u"Изменений для применения нет"_q, u"No changes to apply"_q), st::boxLabel));
		box->addRow(object_ptr<Ui::FlatLabel>(box, Label(
			u"Общие настройки изменятся для всех аккаунтов на этом устройстве. API-ключи заменяются только по отдельному выбору выше."_q,
			u"Common settings affect all accounts on this device. API keys are replaced only when individually selected above."_q), st::boxLabel));
		box->addButton(rpl::single(Label(u"Применить"_q, u"Apply"_q)), crl::guard(controller, [=] {
			if (approved->empty()) return;
			auto result = File::ApplyResult::Invalid;
			try {
				if (preparing) preparing();
				result = Transfer::Apply(&controller->session(), preview, *approved);
			} catch (...) { Error(controller); return; }
			if (result != File::ApplyResult::Applied && result != File::ApplyResult::NoChanges) { Error(controller); return; }
			if (applied) applied();
			box->closeBox();
			controller->show(Ui::MakeInformBox(Label(
				u"Настройки применены. Некоторые изменения интерфейса могут потребовать перезапуска NX."_q,
				u"Settings applied. Some interface changes may require restarting NX."_q)));
		}));
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

void Import(not_null<Window::SessionController*> controller) {
	if (Busy(controller)) return;
	FileDialog::GetOpenPath(Core::App().getFileDialogParent(), Title(), u"NX settings (*.nxsettings);;All files (*)"_q,
		crl::guard(controller, [=](FileDialog::OpenResult &&result) {
			if (result.paths.isEmpty() && result.remoteContent.isEmpty()) return;
			const auto path = result.paths.isEmpty() ? QString() : result.paths.front();
			const auto content = std::move(result.remoteContent);
			Password(controller, false, crl::guard(controller, [=](std::shared_ptr<Secrets::Value> password) {
				if (Busy(controller)) return;
				Processing = true;
				const auto done = crl::guard(controller, [=](std::optional<File::Document> document) {
					if (!document) { Error(controller); return; }
					const auto value = std::make_shared<File::Document>(std::move(*document));
					controller->show(Box([=](not_null<Ui::GenericBox*> box) {
						const auto options = std::vector<QString>{ Label(u"Объединить выбранные поля"_q, u"Merge selected fields"_q),
							Label(u"Заменить выбранные категории"_q, u"Replace selected categories"_q) };
						SingleChoiceBox(box, {
							.title = rpl::single(Label(u"Режим импорта"_q, u"Import mode"_q)), .options = options,
							.initialSelection = -1,
							.callback = crl::guard(controller, [=](int mode) { ShowPreview(controller, *value, mode == 1); }),
						});
					}));
				});
				crl::async([=] {
					auto bytes = content;
					if (!path.isEmpty()) {
						auto file = QFile(path);
						if (file.open(QIODevice::ReadOnly) && file.size() <= NX_SETTINGS_FILE_MAX_BYTES) bytes = file.read(NX_SETTINGS_FILE_MAX_BYTES + 1);
					}
					auto document = std::optional<File::Document>();
					if (!bytes.isEmpty() && bytes.size() <= NX_SETTINGS_FILE_MAX_BYTES) {
						auto stream = std::istringstream(bytes.toStdString(), std::ios::binary);
						document = File::ImportEncrypted(stream, password->bytes().toStdString());
					}
					crl::on_main([done, document = std::move(document)]() mutable { Processing = false; done(std::move(document)); });
				});
			}));
		}));
}

void Export(not_null<Window::SessionController*> controller) {
	if (Busy(controller)) return;
	FileDialog::GetWritePath(Core::App().getFileDialogParent(), Title(), u"NX settings (*.nxsettings)"_q, u"NX-settings.nxsettings"_q,
		crl::guard(controller, [=](QString &&path) {
			if (path.isEmpty()) return;
			Password(controller, true, crl::guard(controller, [=](std::shared_ptr<Secrets::Value> password) {
				if (Busy(controller)) return;
				auto document = Transfer::Snapshot(&controller->session());
				if (!document) { Error(controller); return; }
				Processing = true;
				const auto done = crl::guard(controller, [=](bool success) {
					if (!success) Error(controller);
					else controller->show(Ui::MakeInformBox(Label(u"Зашифрованный файл сохранён"_q, u"Encrypted file saved"_q)));
				});
				crl::async([path, password, document = std::move(*document), done] {
					const auto bytes = File::ExportEncrypted(document, password->bytes().toStdString());
					auto file = QSaveFile(path);
					file.setDirectWriteFallback(false);
					const auto success = bytes && file.open(QIODevice::WriteOnly)
						&& file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
						&& file.write(reinterpret_cast<const char*>(bytes->data()), bytes->size()) == qsizetype(bytes->size()) && file.commit();
					crl::on_main([=] { Processing = false; done(success); });
				});
			}));
		}));
}

class TransferSection final : public ::Settings::Section<TransferSection> {
public:

	TransferSection(QWidget *parent, not_null<Window::SessionController*> controller)
	: Section(parent, controller) {
		const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
		build(content, [](not_null<Ui::VerticalLayout*> container,
				not_null<Window::SessionController*> controller, Fn<void(::Settings::Type)> showOther, rpl::producer<>) {
			auto builder = Builder(::Settings::Builder::WidgetContext{
				.container = container, .controller = controller, .showOther = std::move(showOther),
			});
			builder.addButton({ .id = u"nx/transfer/server"_q,
				.title = rpl::single(Label(u"Сервер синхронизации"_q, u"Sync server"_q)),
				.onClick = [=] { ShowServerSync(controller); },
			});
			builder.addButton({ .id = u"nx/transfer/bot"_q,
				.title = rpl::single(Label(u"Синхронизация через бота"_q, u"Sync through a bot"_q)),
				.onClick = [=] { ShowBotSync(controller); },
			});
			builder.addButton({ .id = u"nx/transfer/export"_q,
				.title = rpl::single(Label(u"Экспорт в зашифрованный файл"_q, u"Export encrypted file"_q)),
				.onClick = [=] { Export(controller); },
			});
			builder.addButton({ .id = u"nx/transfer/import"_q,
				.title = rpl::single(Label(u"Импорт из файла"_q, u"Import file"_q)),
				.onClick = [=] { Import(controller); },
			});
			builder.addSubsectionTitle(rpl::single(Label(u"Категории и поля"_q, u"Categories and fields"_q)));
			for (const auto category : { "appearance", "chats", "messages", "translation", "history", "network", "resources", "apiKeys" }) {
				const auto id = std::string(category);
				builder.addButton({ .id = u"nx/transfer/"_q + Text(id),
					.title = rpl::single(Category(id)), .label = Mode(id, true),
					.onClick = [=] { ShowCategory(controller, id); },
				});
			}
			builder.addDividerText(rpl::single(Label(
				u"Сеть, ресурсы и каждый API-ключ выключены по умолчанию. Файл защищён отдельным паролем. Локальные настройки и данные входа не переносятся."_q,
				u"Network, resources and every API key are off by default. The file uses a separate password. Local settings and login data are excluded."_q)));
		});
		Ui::ResizeFitChild(this, content);
	}

	rpl::producer<QString> title() override { return rpl::single(Title()); }

};

} // namespace

void ShowSettingsImportPreview(not_null<Window::SessionController*> controller, const Sync::File::Document &document, Fn<void()> preparing, Fn<void()> applied, Fn<void()> closed) {
	ShowPreview(controller, document, false, std::move(preparing), std::move(applied), std::move(closed));
}

void AddSettingsTransferSectionButton(::Settings::Builder::SectionBuilder &builder) {
	builder.addSectionButton({ .title = rpl::single(Title()), .targetSection = TransferSection::Id(),
		.icon = { &st::menuIconSettings }, .keywords = { u"export"_q, u"import"_q, u"экспорт"_q, u"импорт"_q },
	});
}

} // namespace Nx::Settings
