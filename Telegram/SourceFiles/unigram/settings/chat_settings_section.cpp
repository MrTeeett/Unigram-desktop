#include "unigram/settings/chat_settings_section.h"
#include "unigram/settings/unigram_settings.h"
#include "unigram/history/message_history.h"
#include "unigram/contracts/unigram_nagram_chats.h"

#include "lang/lang_keys.h"
#include "unigram/settings/chat_settings.h"
#include "unigram/settings/bot_sync.h"
#include "unigram/settings/cloud_sync_settings.h"
#include "unigram/settings/server_sync.h"
#include "unigram/settings/server_sync_section.h"
#include "unigram/settings/settings_row.h"
#include "unigram/transcription/local_transcriber.h"
#include "unigram/transcription/model_manager.h"
#include "unigram/transcription/models_box.h"
#include "unigram/settings/chat_formatting.h"
#include "core/file_utilities.h"
#include "settings/settings_builder.h"
#include "settings/sections/settings_dictation.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/ui_utility.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <QtCore/QJsonArray>
#include <QtCore/QThread>
#include <algorithm>

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;

class ChatSection final : public ::Settings::Section<ChatSection> {
public:
	ChatSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	[[nodiscard]] rpl::producer<QString> title() override;

};

int ChoiceIndex(const QJsonObject &row, int value) {
	const auto values = row[u"values"_q].toArray();
	for (auto i = 0; i != values.size(); ++i) {
		if (values[i].toInt() == value) return i;
	}
	return 0;
}

QString Label(const QString &key) {
	if (key == u"MessageHistoryLimitMB"_q) {
		return Chats::Get(key).toString()
			+ Chats::Localized({ { u"ru"_q, u" МБ"_q }, { u"en"_q, u" MB"_q } });
	}
	if (key == u"ResetMessageHistory"_q) return {};
	if (key == u"LocalTranscriptionModel"_q) {
		return Transcription::TinyAsrEnabled()
			? u"Telegram TinyASR"_q
			: Transcription::ModelName(Transcription::SelectedModel());
	}
	const auto row = Chats::Metadata(key);
	if (key == u"TextStyleOrder"_q) return Chats::Localized({ { u"ru"_q, u"Изменить порядок"_q }, { u"en"_q, u"Reorder"_q } });
	const auto value = Chats::Get(key);
	if (row[u"type"_q] != u"choice"_q) {
		return value.toString();
	}
	const auto choices = row[u"choices"_q].toObject();
	return Chats::Localized(QJsonObject{
		{ u"en"_q, choices[u"en"_q].toArray()[ChoiceIndex(row, value.toInt())] },
		{ u"ru"_q, choices[u"ru"_q].toArray()[ChoiceIndex(row, value.toInt())] },
	});
}

QString Description(const QJsonObject &row) {
	auto result = Chats::Localized(row[u"description"_q].toObject());
	if (row[u"key"_q] == u"LocalTranscriptionThreads"_q) {
		result.remove(u" Действует и на CPU-часть работы в режиме GPU."_q);
		result.remove(u" Also applies to CPU work in GPU mode."_q);
	}
	return result;
}

void EditFormattingOrder(not_null<Window::SessionController*> controller) {
	const auto order = Chats::FormattingOrder();
	auto titles = std::vector<QString>();
	for (auto i = 0; i != order.size(); ++i) {
		titles.push_back(QString::number(i + 1) + u". "_q + Chats::FormattingTitle(order[i]));
	}
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		SettingsChoiceBox(box, {
			.title = rpl::single(Chats::Localized({ { u"ru"_q, u"Выберите пункт для перемещения"_q }, { u"en"_q, u"Choose an item to move"_q } })),
			.options = titles,
			.initialSelection = -1,
			.callback = crl::guard(controller, [=](int from) {
				box->closeBox();
				controller->show(Box([=](not_null<Ui::GenericBox*> target) {
					SettingsChoiceBox(target, {
						.title = rpl::single(Chats::Localized({ { u"ru"_q, u"Новое место в меню"_q }, { u"en"_q, u"New position in menu"_q } })),
						.options = titles,
						.initialSelection = from,
						.callback = [=](int to) {
							auto changed = order;
							changed.move(from, to);
							if (Chats::Set(u"TextStyleOrder"_q, changed.join(','))) target->closeBox();
						},
					});
				}));
			}),
		});
	}));
}

void Edit(
		not_null<Window::SessionController*> controller,
		const QString &key) {
	if (key == u"ResetMessageHistory"_q) { Unigram::History::Reset(controller); return; }
	if (key == u"LocalTranscriptionModel"_q) {
		if (Transcription::TinyAsrEnabled()) {
			controller->show(Box(::Settings::DictationBox, controller->uiShow()));
		} else {
			Transcription::ShowModels(controller);
		}
		return;
	}
	if (key == u"LocalTranscriptionThreads"_q) {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			const auto maximum = std::clamp(QThread::idealThreadCount(), 1, 16);
			const auto selected = box->lifetime().make_state<int>(std::clamp(Chats::Int(key), 0, maximum));
			const auto title = Chats::Localized(Chats::Metadata(key)[u"title"_q].toObject());
			box->setTitle(title);
			auto control = ::Settings::MakeSliderWithLabel(box, st::settingsScale,
				st::settingsScaleLabel, st::normalFont->spacew * 2, 0, true);
			const auto label = control.label;
			const auto update = [=](int value) {
				*selected = value;
				label->setText(value ? QString::number(value)
					: Chats::Localized({ { u"ru"_q, u"Авто"_q }, { u"en"_q, u"Auto"_q } }));
			};
			control.slider->setAccessibleName(title);
			control.slider->setPseudoDiscrete(maximum + 1, [](int value) { return value; }, *selected, update);
			update(*selected);
			box->addRow(std::move(control.widget), st::settingsBigScalePadding);
			box->addButton(tr::lng_settings_save(), [=] { if (Chats::Set(key, *selected)) box->closeBox(); });
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}));
		return;
	}
	if (key == u"TextStyleOrder"_q) { EditFormattingOrder(controller); return; }
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto row = Chats::Metadata(key);
		const auto title = Chats::Localized(row[u"title"_q].toObject());
		if (row[u"type"_q] == u"choice"_q) {
			auto options = std::vector<QString>();
			const auto choices = row[u"choices"_q].toObject();
			for (auto i = 0; i < choices[u"en"_q].toArray().size(); ++i) {
				options.push_back(Chats::Localized(QJsonObject{
					{ u"en"_q, choices[u"en"_q].toArray()[i] },
					{ u"ru"_q, choices[u"ru"_q].toArray()[i] },
				}));
			}
			const auto selected = ChoiceIndex(row, Chats::Int(key));
			const auto initial = selected < options.size() ? selected : -1;
			SettingsChoiceBox(box, {
				.title = rpl::single(title),
				.options = std::move(options),
				.initialSelection = initial,
				.callback = [=](int index) {
					if (Chats::Set(key, row[u"values"_q].toArray()[index])) box->closeBox();
				},
			});
		} else {
			box->setTitle(title);
			const auto input = box->addRow(object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				Ui::InputField::Mode::SingleLine,
				rpl::single(title),
				Chats::Get(key).toString()));
			box->setFocusCallback([=] { input->setFocusFast(); });
			box->addButton(tr::lng_settings_save(), [=] {
				if (key == u"MessageHistoryLimitMB"_q) {
					Unigram::History::SetStorageLimit(
						&controller->session(),
						input->getLastText(),
						crl::guard(box, [=](bool success) {
							if (success) box->closeBox();
							else input->showError();
						}));
					return;
				}
				if (Chats::Set(key, input->getLastText())) {
					box->closeBox();
				} else {
					input->showError();
				}
			});
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}
	}));
}

rpl::producer<bool> Visible(const QJsonObject &row) {
	const auto parent = row[u"parent"_q].toString();
	if (parent.isEmpty()) return rpl::single(true);
	const auto check = [=] {
		return Chats::Get(parent) == row[u"visibleWhen"_q]
			|| (row[u"key"_q] == u"LocalTranscriptionModel"_q
				&& Transcription::TinyAsrEnabled());
	};
	return rpl::single(check()) | rpl::then(Chats::Changes() | rpl::map(check));
}

void AddCatalogGroups(Builder &builder, bool premium) {
	auto firstGroup = true;
	for (const auto &value : Chats::Catalog()[u"groups"_q].toArray()) {
		const auto group = value.toObject();
		const auto id = group[u"id"_q].toString();
		const auto premiumGroup = id == u"premium"_q || id == u"transcribe"_q;
		if (premiumGroup != premium) continue;
		auto rows = QJsonArray();
		for (const auto &entry : group[u"settings"_q].toArray()) {
			if (entry.toObject()[u"platforms"_q].toArray().contains(u"desktop"_q)) {
				rows.push_back(entry);
			}
		}
		if (rows.isEmpty()) continue;
		if (!firstGroup) {
			builder.addSkip();
			builder.addDivider();
		}
		firstGroup = false;
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"unigram/chats/"_q + group[u"id"_q].toString(),
			.title = rpl::single(Chats::Localized(group[u"title"_q].toObject())),
		});
		for (const auto &entry : rows) {
			const auto row = entry.toObject();
			const auto key = row[u"key"_q].toString();
			if (key == u"LocalTranscriptionDevice"_q) continue;
			const auto title = Chats::Localized(row[u"title"_q].toObject());
			const auto available = Chats::Available(key);
			const auto boolean = row[u"type"_q] == u"boolean"_q;
			const auto description = Description(row);
			const auto controller = builder.controller();
			builder.addControl({
				.factory = [=](not_null<Ui::VerticalLayout*> container) {
					const auto history = key == u"SyncDeletedMessages"_q;
					const auto updates = [] { return rpl::merge(ServerSync::StateChanges(), CloudSync::BackendChanges(), Chats::Changes(), BotSync::StatusChanges()); };
					const auto historyAllowed = [=] { return CloudSync::CurrentBackend(&controller->session()) == CloudSync::Backend::Server
						&& !BotSync::Enabled(&controller->session()) && !BotSync::ReceiveEnabled(&controller->session()) && Chats::Bool(u"EnableSaveDeletedMessages"_q); };
					const auto historyDetail = [=] {
						return CloudSync::CurrentBackend(&controller->session()) != CloudSync::Backend::Server || BotSync::Enabled(&controller->session()) || BotSync::ReceiveEnabled(&controller->session())
							? Chats::Localized({{u"ru"_q,u"Доступно только через сервер"_q},{u"en"_q,u"Available with server sync only"_q}})
							: !historyAllowed() ? Chats::Localized({{u"ru"_q,u"Включите сохранение удалённых сообщений"_q},{u"en"_q,u"Enable saving deleted messages"_q}}) : description;
					};
					auto detail = history ? rpl::single(historyDetail()) | rpl::then(updates() | rpl::map(historyDetail)) : rpl::single(description) | rpl::type_erased;
					auto label = !available
						? rpl::single(Chats::Localized(QJsonObject{
							{ u"ru"_q, row.contains(u"deferredTask"_q) ? u"Запланировано"_q : u"Пока не перенесено"_q },
							{ u"en"_q, row.contains(u"deferredTask"_q) ? u"Planned"_q : u"Not ported yet"_q },
						})) | rpl::type_erased
						: !boolean
						? rpl::single(Label(key)) | rpl::then(
							Chats::Changes() | rpl::map([=] { return Label(key); }))
						: rpl::producer<QString>();
					auto toggled = history
						? rpl::single(ServerSync::HistoryEnabled(&controller->session())) | rpl::then(updates() | rpl::map([=] { return ServerSync::HistoryEnabled(&controller->session()); }))
						: (available && boolean)
						? rpl::single(Chats::Bool(key)) | rpl::then(
							Chats::Changes() | rpl::map([=] { return Chats::Bool(key); }))
						: rpl::producer<bool>();
					auto result = object_ptr<SettingsRow>(
						container,
						rpl::single(title),
						std::move(detail),
						std::move(label),
						std::move(toggled));
					const auto raw = result.data();
					if (!available) {
						raw->setDisabled(true);
					} else if (history) {
						raw->setDisabled(!historyAllowed());
						updates() | rpl::on_next([=] { raw->setDisabled(!historyAllowed()); }, raw->lifetime());
						raw->toggledChanges() | rpl::on_next([=](bool checked) {
							if (!historyAllowed() || checked == ServerSync::HistoryEnabled(&controller->session())) return;
							ServerSync::SetHistoryEnabled(&controller->session(), checked, crl::guard(raw, [=](ServerSync::Result result) {
								raw->setChecked(ServerSync::HistoryEnabled(&controller->session()));
								if (result.message == u"not_connected"_q) ShowServerSync(controller);
								else if (result.message != u"history_enabled"_q && result.message != u"history_paused"_q) controller->showToast(Chats::Localized({{u"ru"_q,u"Не удалось изменить синхронизацию архива"_q},{u"en"_q,u"Could not change archive synchronization"_q}}));
							}));
						}, raw->lifetime());
					} else if (boolean) {
						raw->toggledChanges() | rpl::on_next([=](bool checked) {
							if (!Chats::Set(key, checked)) {
								raw->setChecked(Chats::Bool(key));
							}
						}, raw->lifetime());
					} else {
						raw->addClickHandler([=] { Edit(controller, key); });
					}
					return result;
				},
				.id = u"unigram/chats/"_q + key,
				.title = rpl::single(title),
				.shown = Visible(row),
				.keywords = {
					key,
					row[u"title"_q].toObject()[u"ru"_q].toString(),
					row[u"title"_q].toObject()[u"en"_q].toString(),
					description,
				},
			});
		}
	}
	builder.addDividerText(rpl::single(Chats::Localized(QJsonObject{
		{ u"ru"_q, u"Для полного применения изменений перезапустите приложение."_q },
		{ u"en"_q, u"Restart the app to apply all changes."_q },
	})));
}

const auto kSection = ::Settings::Builder::BuildHelper({
	.id = ChatSection::Id(),
	.parentId = RootId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::menuIconChats,
	.localizedTitle = [] { return Chats::Title(); },
}, [](Builder &builder) { AddCatalogGroups(builder, false); });

ChatSection::ChatSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kSection.build);
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> ChatSection::title() {
	return rpl::single(Chats::Title());
}

} // namespace

void AddPremiumChatSettings(Builder &builder) {
	AddCatalogGroups(builder, true);
}

void AddChatSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(Chats::Title()),
		.targetSection = ChatSection::Id(),
		.icon = { &st::menuIconChats },
		.keywords = { u"chats"_q, u"чаты"_q, u"nagram"_q },
	});
}

} // namespace Unigram::Settings
