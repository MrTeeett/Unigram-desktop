#include "unigram/settings/general_settings_section.h"

#include "lang/lang_keys.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/unigram_settings.h"
#include "unigram/settings/settings_row.h"
#include "core/file_utilities.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/ui_utility.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <QtCore/QJsonArray>

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Unigram::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;

class GeneralSection final : public ::Settings::Section<GeneralSection> {
public:
	GeneralSection(
		QWidget *parent,
		not_null<Window::SessionController*> controller);
	[[nodiscard]] rpl::producer<QString> title() override;

};

QString Label(const QString &key) {
	const auto row = General::Metadata(key);
	const auto value = General::Get(key);
	if (row[u"type"_q] != u"choice"_q) {
		return value.toString();
	}
	if (key == u"DefaultHlsVideoQuality"_q && value.toInt() < 0) {
		return General::NativeVideoQualityLabel();
	}
	const auto choices = row[u"choices"_q].toObject();
	return General::Localized(QJsonObject{
		{ u"en"_q, choices[u"en"_q].toArray()[value.toInt()] },
		{ u"ru"_q, choices[u"ru"_q].toArray()[value.toInt()] },
	});
}

QString Description(const QJsonObject &row) {
	return General::Localized(row[u"description"_q].toObject());
}

QString DownloadPathLabel(not_null<Main::Session*> session) {
	auto path = General::Get(u"customSavePath"_q).toString();
	if (path.isEmpty()) path = File::DefaultDownloadPath(session);
	if (General::Bool(u"SaveToChatSubfolder"_q)) {
		path = QDir(path).filePath(u"<chat_name>"_q);
	}
	return QDir::toNativeSeparators(path);
}

void Edit(
		not_null<Window::SessionController*> controller,
		const QString &key) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto row = General::Metadata(key);
		const auto title = General::Localized(row[u"title"_q].toObject());
		if (row[u"type"_q] == u"choice"_q) {
			auto options = std::vector<QString>();
			const auto choices = row[u"choices"_q].toObject();
			for (auto i = 0; i < choices[u"en"_q].toArray().size(); ++i) {
				options.push_back(General::Localized(QJsonObject{
					{ u"en"_q, choices[u"en"_q].toArray()[i] },
					{ u"ru"_q, choices[u"ru"_q].toArray()[i] },
				}));
			}
			SettingsChoiceBox(box, {
				.title = rpl::single(title),
				.options = std::move(options),
				.initialSelection = General::Int(key),
				.callback = [=](int index) {
					if (!General::Set(key, index)) box->closeBox();
				},
			});
		} else {
			box->setTitle(title);
			const auto input = box->addRow(object_ptr<Ui::InputField>(
				box,
				st::defaultInputField,
				Ui::InputField::Mode::SingleLine,
				rpl::single(title),
				General::Get(key).toString()));
			box->setFocusCallback([=] { input->setFocusFast(); });
			box->addButton(tr::lng_settings_save(), [=] {
				if (General::Set(key, input->getLastText())) {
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
	const auto check = [=] { return General::Get(parent) == row[u"visibleWhen"_q]; };
	return rpl::single(check()) | rpl::then(General::Changes() | rpl::map(check));
}

void Content(Builder &builder) {
	auto firstGroup = true;
	for (const auto &value : General::Catalog()[u"groups"_q].toArray()) {
		const auto group = value.toObject();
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
			.id = u"unigram/general/"_q + group[u"id"_q].toString(),
			.title = rpl::single(General::Localized(group[u"title"_q].toObject())),
		});
		for (const auto &entry : rows) {
			const auto row = entry.toObject();
			const auto key = row[u"key"_q].toString();
			const auto title = General::Localized(row[u"title"_q].toObject());
			const auto available = General::Available(key);
			const auto boolean = row[u"type"_q] == u"boolean"_q;
			const auto description = Description(row);
			const auto controller = builder.controller();
			const auto session = builder.session();
			builder.addControl({
				.factory = [=](not_null<Ui::VerticalLayout*> container) {
					auto detail = (key == u"customSavePath"_q)
						? rpl::single(DownloadPathLabel(session)) | rpl::then(
							General::Changes() | rpl::map([=] {
								return DownloadPathLabel(session);
							}))
						: rpl::single(description) | rpl::type_erased;
					auto label = (key == u"customSavePath"_q)
						? rpl::producer<QString>()
						: !available
						? rpl::single(General::Localized(QJsonObject{
							{ u"ru"_q, u"Пока не перенесено"_q },
							{ u"en"_q, u"Not ported yet"_q },
						})) | rpl::type_erased
						: !boolean
						? rpl::single(Label(key)) | rpl::then(
							General::Changes() | rpl::map([=] { return Label(key); }))
						: rpl::producer<QString>();
					auto toggled = (available && boolean)
						? rpl::single(General::Bool(key)) | rpl::then(
							General::Changes() | rpl::map([=] { return General::Bool(key); }))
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
					} else if (boolean) {
						raw->toggledChanges() | rpl::on_next([=](bool checked) {
							if (!General::Set(key, checked)) {
								raw->setChecked(General::Bool(key));
							}
						}, raw->lifetime());
					} else {
						raw->addClickHandler([=] { Edit(controller, key); });
					}
					return result;
				},
				.id = u"unigram/general/"_q + key,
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
	builder.addDividerText(rpl::single(General::Localized(QJsonObject{
		{ u"ru"_q, u"Для полного применения изменений перезапустите приложение. ID / DC показывает DC фотографии профиля."_q },
		{ u"en"_q, u"Restart the app to apply all changes. ID / DC shows the profile photo DC."_q },
	})));
}

const auto kSection = ::Settings::Builder::BuildHelper({
	.id = GeneralSection::Id(),
	.parentId = RootId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::menuIconSettings,
	.localizedTitle = [] { return General::Title(); },
}, Content);

GeneralSection::GeneralSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kSection.build);
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> GeneralSection::title() {
	return rpl::single(General::Title());
}

} // namespace

void AddGeneralSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(General::Title()),
		.targetSection = GeneralSection::Id(),
		.icon = { &st::menuIconSettings },
		.keywords = { u"general"_q, u"основные"_q, u"nagram"_q },
	});
}

} // namespace Unigram::Settings
