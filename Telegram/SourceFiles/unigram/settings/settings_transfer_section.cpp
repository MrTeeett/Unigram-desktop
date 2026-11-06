#include "unigram/settings/settings_transfer_section.h"

#include "core/application.h"
#include "core/file_utilities.h"
#include "crl/crl_async.h"
#include "crl/crl_on_main.h"
#include "unigram/secrets/secret_store.h"
#include "unigram/settings/bot_sync_section.h"
#include "unigram/settings/cloud_sync_settings.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/local_premium.h"
#include "unigram/settings/local_folders.h"
#include "unigram/settings/server_sync_section.h"
#include "unigram/settings/settings_row.h"
#include "unigram/settings/settings_transfer.h"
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

#include <QtCore/QFile>
#include <QtCore/QSaveFile>
#include <sstream>

#include "styles/style_layers.h"
#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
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

void ChooseSyncBackend(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		SettingsChoiceBox(box, {
			.title = rpl::single(Label(u"Способ синхронизации"_q, u"Sync method"_q)),
			.options = {
				Label(u"Бот Telegram (по умолчанию)"_q, u"Telegram bot (default)"_q),
				Label(u"Свой сервер"_q, u"Own server"_q),
			},
			.initialSelection = (CloudSync::CurrentBackend(&controller->session())
				== CloudSync::Backend::Server) ? 1 : 0,
			.callback = crl::guard(controller, [=](int value) {
				CloudSync::SelectBackend(
					&controller->session(),
					value == 0 ? CloudSync::Backend::Bot : CloudSync::Backend::Server,
					crl::guard(controller, [=](bool success) {
						if (!success) {
							controller->show(Ui::MakeInformBox(Label(
								u"Не удалось сохранить способ синхронизации"_q,
								u"Could not save sync method"_q)));
						}
					}));
			}),
		});
	}));
}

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
	if (id == "ghost") return Label(u"Режим призрака"_q, u"Ghost mode"_q);
	if (id == "premium") return Label(u"Премиум"_q, u"Premium"_q);
	if (id == "network") return Label(u"Сеть"_q, u"Network"_q);
	if (id == "resources") return Label(u"Локальные ресурсы"_q, u"Local resources"_q);
	return Label(u"API-ключи"_q, u"API keys"_q);
}

void Error(not_null<Window::SessionController*> controller) {
	controller->show(Ui::MakeInformBox(Label(
		u"Операция не завершена. Проверьте пароль, аккаунт, файл и доступ к защищённому хранилищу. "
		"После ошибки применения повторите запуск Unigram для восстановления."_q,
		u"The operation did not complete. Check the password, account, file and secure storage. "
		"Restart Unigram after an apply error to complete recovery."_q)));
}

rpl::producer<bool> FieldSelected(std::string id) {
	const auto read = [=] {
		const auto selection = Transfer::Selection();
		return selection && Transfer::Selected(*Find(id), *selection);
	};
	return rpl::single(read()) | rpl::then(
		Transfer::SelectionChanges() | rpl::map(read));
}

void ToggleField(
		not_null<Window::SessionController*> controller,
		std::string id) {
	const auto selection = Transfer::Selection();
	if (!selection || !Transfer::SetSelected(
			id,
			!Transfer::Selected(*Find(id), *selection))) {
		Error(controller);
	}
}

bool QuickReply(const Field &field) {
	return field.source == "premium" && Premium::Replies::Slot(field.key) > 0;
}

std::vector<std::string> QuickReplyFields() {
	auto result = std::vector<std::string>();
	for (const auto &field : Fields()) {
		if (QuickReply(field)) result.emplace_back(field.id);
	}
	return result;
}

bool QuickRepliesSelected(const Selection &selection) {
	for (const auto &id : QuickReplyFields()) {
		if (Transfer::Selected(*Find(id), selection)) return true;
	}
	return false;
}

std::vector<std::string> FolderFields() {
	auto result = std::vector<std::string>();
	for (const auto &field : Fields()) {
		if (field.source == "premium" && LocalFolders::Contract::Owns(field.key)) result.emplace_back(field.id);
	}
	return result;
}

bool FoldersSelected(const Selection &selection) {
	for (const auto &id : FolderFields()) {
		if (Transfer::Selected(*Find(id), selection)) return true;
	}
	return false;
}

rpl::producer<QString> CategorySelection(std::string id) {
	const auto read = [=] {
		const auto selection = Transfer::Selection();
		if (!selection) return Label(u"Недоступно"_q, u"Unavailable"_q);
		auto selected = 0;
		auto total = 0;
		for (const auto &field : Fields()) {
			if (field.category != id || !Transfer::Transferable(field)) continue;
			if (QuickReply(field) || (field.source == "premium" && LocalFolders::Contract::Owns(field.key))) continue;
			++total;
			if (Transfer::Selected(field, *selection)) ++selected;
		}
		if (id == "premium") {
			total += 2;
			if (QuickRepliesSelected(*selection)) ++selected;
			if (FoldersSelected(*selection)) ++selected;
		}
		return QString::number(selected) + Label(u" из "_q, u" of "_q)
			+ QString::number(total);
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
		builder.addDividerText(rpl::single(Label(
			u"Выберите, какие настройки синхронизировать между устройствами."_q,
			u"Choose which settings to sync between devices."_q)));
		if (id == "premium") {
			const auto read = [] {
				const auto selection = Transfer::Selection();
				return selection && QuickRepliesSelected(*selection);
			};
			AddSettingsRow(builder, {
				.id = u"unigram/transfer/quick-replies"_q,
				.title = rpl::single(Label(u"Быстрые ответы"_q, u"Quick replies"_q)),
				.toggled = rpl::single(read()) | rpl::then(Transfer::SelectionChanges() | rpl::map(read)),
				.toggleLocked = true,
				.onClick = [=] { if (!Transfer::SetSelected(QuickReplyFields(), !read())) Error(controller); },
			});
			builder.addDividerText(rpl::single(Label(
				u"Синхронизирует названия и тексты всех быстрых ответов."_q,
				u"Syncs the titles and text of all quick replies."_q)));
			const auto folders = [] {
				const auto selection = Transfer::Selection();
				return selection && FoldersSelected(*selection);
			};
			AddSettingsRow(builder, {
				.id = u"unigram/transfer/local-folders"_q,
				.title = rpl::single(Label(u"Папки, закрепления и теги чатов"_q, u"Folders, pins and chat tags"_q)),
				.toggled = rpl::single(folders()) | rpl::then(Transfer::SelectionChanges() | rpl::map(folders)),
				.toggleLocked = true,
				.onClick = [=] { if (!Transfer::SetSelected(FolderFields(), !folders())) Error(controller); },
			});
		}
		for (const auto &field : Fields()) {
			if (field.category != id || !Transfer::Transferable(field)) continue;
			if (QuickReply(field) || (field.source == "premium" && LocalFolders::Contract::Owns(field.key))) continue;
			const auto wire = std::string(field.id);
			AddSettingsRow(builder, {
				.id = u"unigram/transfer/"_q + Text(wire),
				.title = rpl::single(Transfer::SelectionTitle(field)),
				.toggled = FieldSelected(wire),
				.toggleLocked = true,
				.onClick = [=] { ToggleField(controller, wire); },
			});
		}
		if (id == "apiKeys") builder.addDividerText(rpl::single(Label(
			u"Включите каждый нужный ключ отдельно. Остальные ключи останутся выключены."_q,
			u"Select each required key individually. Other keys stay off."_q)));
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
				unigram_settings_file_wipe(utf8.data(), utf8.size());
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
			checkbox->setAllowTextLines(0);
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
				u"Настройки применены. Некоторые изменения интерфейса могут потребовать перезапуска Unigram."_q,
				u"Settings applied. Some interface changes may require restarting Unigram."_q)));
		}));
		box->addButton(rpl::single(Label(u"Отмена"_q, u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}

void Import(not_null<Window::SessionController*> controller) {
	if (Busy(controller)) return;
	FileDialog::GetOpenPath(Core::App().getFileDialogParent(), Title(), u"Unigram settings (*.nxsettings);;All files (*)"_q,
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
						SettingsChoiceBox(box, {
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
						if (file.open(QIODevice::ReadOnly) && file.size() <= UNIGRAM_SETTINGS_FILE_MAX_BYTES) bytes = file.read(UNIGRAM_SETTINGS_FILE_MAX_BYTES + 1);
					}
					auto document = std::optional<File::Document>();
					if (!bytes.isEmpty() && bytes.size() <= UNIGRAM_SETTINGS_FILE_MAX_BYTES) {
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
	FileDialog::GetWritePath(Core::App().getFileDialogParent(), Title(), u"Unigram settings (*.nxsettings)"_q, u"Unigram-settings.nxsettings"_q,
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
			builder.addSkip(st::settingsPrivacySkip);
			builder.addSubsectionTitle({
				.id = u"unigram/transfer/connection"_q,
				.title = rpl::single(Label(u"Подключение"_q, u"Connection"_q)),
			});
			AddSettingsRow(builder, { .id = u"unigram/transfer/method"_q,
				.title = rpl::single(Label(u"Способ синхронизации"_q, u"Sync method"_q)),
				.label = rpl::single(CloudSync::BackendTitle(&controller->session())) | rpl::then(
					CloudSync::BackendChanges() | rpl::map([=] { return CloudSync::BackendTitle(&controller->session()); })),
				.onClick = [=] { ChooseSyncBackend(controller); },
			});
			const auto setupTitle = [=] {
				return CloudSync::CurrentBackend(&controller->session()) == CloudSync::Backend::Server
					? Label(u"Настройки сервера"_q, u"Server settings"_q) : Label(u"Настройки бота"_q, u"Bot settings"_q);
			};
			AddSettingsRow(builder, { .id = u"unigram/transfer/setup"_q,
				.title = rpl::single(setupTitle()) | rpl::then(CloudSync::BackendChanges() | rpl::map(setupTitle)),
				.onClick = [=] {
					if (CloudSync::CurrentBackend(&controller->session()) == CloudSync::Backend::Server) ShowServerSync(controller);
					else ShowBotSync(controller);
				},
			});
			builder.addSkip();
			builder.addDivider();
			builder.addSkip(st::settingsPrivacySkip);
			builder.addSubsectionTitle({
				.id = u"unigram/transfer/files"_q,
				.title = rpl::single(Label(u"Файлы настроек"_q, u"Settings files"_q)),
			});
			AddSettingsRow(builder, { .id = u"unigram/transfer/export"_q,
				.title = rpl::single(Label(u"Экспорт в зашифрованный файл"_q, u"Export encrypted file"_q)),
				.onClick = [=] { Export(controller); },
			});
			AddSettingsRow(builder, { .id = u"unigram/transfer/import"_q,
				.title = rpl::single(Label(u"Импорт из файла"_q, u"Import file"_q)),
				.onClick = [=] { Import(controller); },
			});
			builder.addSkip();
			builder.addDivider();
			builder.addSkip(st::settingsPrivacySkip);
			builder.addSubsectionTitle({
				.id = u"unigram/transfer/selection"_q,
				.title = rpl::single(Label(u"Выбор настроек"_q, u"Choose settings"_q)),
			});
			for (const auto category : { "appearance", "chats", "messages", "translation", "history", "ghost", "premium", "network", "resources", "apiKeys" }) {
				const auto id = std::string(category);
				AddSettingsRow(builder, { .id = u"unigram/transfer/"_q + Text(id),
					.title = rpl::single(Category(id)), .label = CategorySelection(id),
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

void ShowSettingsTransfer(not_null<Window::SessionController*> controller) {
	controller->showSettings(TransferSection::Id());
}

} // namespace Unigram::Settings
