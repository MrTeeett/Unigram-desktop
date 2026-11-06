#include "unigram/settings/translation_settings_box.h"
#include "unigram/settings/unigram_settings.h"
#include "lang/lang_keys.h"
#include "unigram/settings/settings_row.h"
#include "unigram/translation/translation_settings.h"
#include "unigram/settings/translation_model_box.h"
#include "unigram/translation/donor_protocol.h"
#include "ui/boxes/choose_language_box.h"
#include "ui/widgets/continuous_sliders.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/wrap/slide_wrap.h"
#include "styles/style_widgets.h"
#include "core/application.h"
#include "spellcheck/spellcheck_types.h"
#include "core/core_settings.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/vertical_list.h"
#include "styles/style_menu_icons.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/widgets/fields/password_input.h"
#include "ui/widgets/checkbox.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include <QtCore/QJsonArray>
namespace Unigram::Settings {
namespace {
using namespace Translation;
using Builder = ::Settings::Builder::SectionBuilder;
template <typename Callback> auto Value(Callback callback) {
	return rpl::single(callback()) | rpl::then(Changes() | rpl::map(callback));
}
void Header(Builder &builder, const QString &key, bool first = false) {
	if (!first) {
		builder.addSkip();
		builder.addDivider();
	}
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({ .id = u"unigram/translation/"_q + key, .title = rpl::single(String(key)) });
}
void EditOption(not_null<Window::SessionController*> controller, const QString &key, const QString &label) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(String(label));
		const auto metadata = Donor::Catalog()[u"settings"_q].toObject()[key].toObject();
		const auto secret = metadata[u"secret"_q].toBool();
		const auto type = metadata[u"type"_q].toString();
		const auto value = Option(key);
		Fn<QString()> read;
		if (secret) {
			const auto row = box->addRow(object_ptr<Ui::RpWidget>(box));
			row->resize(row->width(), st::defaultInputField.heightMin);
			const auto field = Ui::CreateChild<Ui::PasswordInput>(row, st::defaultInputField,
				rpl::single(String(label)), value.toString());
			row->sizeValue() | rpl::on_next([=](QSize size) {
				field->resize(size.width(), field->height());
			}, row->lifetime());
			read = [=] { return field->getLastText(); };
			box->setFocusCallback([=] { field->setFocusFast(); });
		} else {
			const auto field = box->addRow(object_ptr<Ui::InputField>(box, st::defaultInputField,
				key.endsWith(u"Prompt"_q) ? Ui::InputField::Mode::MultiLine : Ui::InputField::Mode::SingleLine,
				rpl::single(String(label)), type == u"float"_q ? QString::number(value.toDouble()) : value.toString()));
			read = [=] { return field->getLastText(); };
			box->setFocusCallback([=] { field->setFocusFast(); });
		}
		box->addButton(rpl::single(String(u"Save"_q)), [=] {
			auto value = QJsonValue(read());
			if (type == u"float"_q) {
				auto valid = false;
				const auto number = read().toDouble(&valid);
				if (!valid || number < 0.0 || number > 2.0) return;
				value = number;
			}
			if (!SetOption(key, value)) { box->showToast(String(u"UnknownError"_q)); return; }
			box->closeBox();
		});
		box->addButton(rpl::single(String(u"Cancel"_q)), [=] { box->closeBox(); });
	}));
}
void Input(Builder &builder, const QString &key, const QString &label = QString(), Fn<bool()> visible = nullptr) {
	const auto controller = builder.controller();
	const auto title = label.isEmpty() ? key : label;
	AddSettingsRow(builder, {
		.id = u"unigram/translation/"_q + key,
		.title = rpl::single(String(title)),
		.st = &st::settingsButtonNoIcon,
		.label = Value([=] {
			if (!controller) return QString();
			const auto value = Option(key);
			return Donor::Catalog()[u"settings"_q].toObject()[key].toObject()[u"secret"_q].toBool()
				? (value.toString().isEmpty() ? QString() : u"••••••••"_q)
				: value.isDouble() ? QString::number(value.toDouble()) : value.toString();
		}),
		.onClick = [=] { EditOption(controller, key, title); },
		.shown = visible
			? Value(visible)
			: rpl::single(true) | rpl::type_erased,
	});
}
void Toggle(Builder &builder, const QString &key, Fn<bool()> visible = nullptr) {
	const auto toggle = builder.addCheckbox({
		.id = u"unigram/translation/"_q + key,
		.title = rpl::single(String(key == u"showTranslate"_q ? u"ShowTranslateButton"_q : key)),
		.checked = Option(key).toBool(),
		.shown = visible
			? Value(visible)
			: rpl::single(true) | rpl::type_erased,
	});
	if (toggle) {
		toggle->setAllowTextLines(0);
		toggle->checkedChanges() | rpl::on_next([=](bool checked) {
			if (checked != Option(key).toBool()) SetOption(key, checked);
		}, toggle->lifetime());
	}
}
void Choice(Builder &builder, const QString &key, const QString &label,
		std::vector<QString> labels, std::vector<int> ids, Fn<bool()> visible = nullptr) {
	const auto controller = builder.controller();
	AddSettingsRow(builder, {
		.id = u"unigram/translation/"_q + key,
		.title = rpl::single(String(label)),
		.st = &st::settingsButtonNoIcon,
		.label = Value([=] {
			const auto id = Option(key).toInt();
			const auto i = ranges::find(ids, id);
			return i == ids.end() ? QString() : labels[i - ids.begin()];
		}),
		.onClick = [=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				const auto i = ranges::find(ids, Option(key).toInt());
				SettingsChoiceBox(box, { .title = rpl::single(String(label)), .options = labels,
					.initialSelection = i == ids.end() ? 0 : int(i - ids.begin()),
					.callback = [=](int index) { if (index >= 0 && index < ids.size()) SetOption(key, ids[index]); } });
			}));
		},
		.shown = visible
			? Value(visible)
			: rpl::single(true) | rpl::type_erased,
	});
}
void Languages(Builder &builder, const QString &key, const QString &label, bool multiple) {
	const auto controller = builder.controller();
	const auto selected = [=] {
		if (key == u"RestrictedLanguages"_q) return Core::App().settings().skipTranslationLanguages();
		auto result = std::vector<LanguageId>();
		for (const auto &code : Option(key).toString().split(',', Qt::SkipEmptyParts)) result.push_back(LanguageId::FromName(code.trimmed()));
		return result;
	};
	AddSettingsRow(builder, { .id = u"unigram/translation/"_q + key, .title = rpl::single(String(label)),
		.st = &st::settingsButtonNoIcon,
		.label = Value([=] {
			auto names = QStringList();
			for (const auto id : selected()) names.push_back(Ui::LanguageName(id));
			return names.empty() && key == u"TransToLang"_q
				? String(u"TranslationTargetApp"_q) : names.join(u", "_q);
		}),
		.onClick = [=] {
			controller->show(Box([=](not_null<Ui::GenericBox*> box) {
				Ui::ChooseLanguageBox(box, rpl::single(String(label)), [=](std::vector<LanguageId> ids) {
					auto codes = QStringList();
					for (const auto id : ids) codes.push_back(id.twoLetterCode());
					if (key == u"RestrictedLanguages"_q) Core::App().settings().setSkipTranslationLanguages(ids);
					if (key == u"TransToLang"_q && !ids.empty()) Core::App().settings().setTranslateTo(ids.front());
					SetOption(key, codes.join(','));
				}, selected(), multiple, nullptr);
				if (key == u"TransToLang"_q) {
					box->addLeftButton(rpl::single(String(u"TranslationTargetApp"_q)), [=] {
						Core::App().settings().setTranslateTo(LanguageId());
						SetOption(key, QString());
						box->closeBox();
					});
				}
			}));
		},
	});
}
void Temperature(Builder &builder) {
	builder.addControl({
		.factory = [](not_null<Ui::VerticalLayout*> container) {
			auto result = object_ptr<Ui::VerticalLayout>(container);
			const auto inner = result.data();
			const auto label = inner->add(object_ptr<Ui::FlatLabel>(inner,
				String(u"LlmTemperature"_q) + u"  %1"_q.arg(Option(u"LlmTemperature"_q).toDouble(0.7), 0, 'f', 1),
				st::defaultFlatLabel), st::settingsScalePadding);
			const auto slider = inner->add(object_ptr<Ui::MediaSlider>(inner, st::defaultContinuousSlider), st::settingsScalePadding);
			slider->resize(slider->width(), st::defaultContinuousSlider.seekSize.height());
			slider->setValue(Option(u"LlmTemperature"_q).toDouble(0.7) / 2.);
			slider->setChangeProgressCallback([=](float64 value) {
				label->setText(String(u"LlmTemperature"_q) + u"  %1"_q.arg(std::round(value * 20.) / 10., 0, 'f', 1));
			});
			slider->setChangeFinishedCallback([](float64 value) { SetOption(u"LlmTemperature"_q, std::round(value * 20.) / 10.); });
			return result;
		},
		.id = u"unigram/translation/LlmTemperature"_q,
		.title = rpl::single(String(u"LlmTemperature"_q)),
		.shown = Value([] { return SupportsTemperature(AiModel()); }),
	});
}
void ProviderChoice(Builder &builder, bool article) {
	auto labels = std::vector<QString>();
	auto ids = std::vector<int>();
	for (const auto &value : Donor::Catalog()[u"providers"_q].toArray()) {
		const auto row = value.toObject();
		const auto id = row[u"id"_q].toInt();
		if (article && id == int(Provider::kAI)) continue;
		ids.push_back(id);
		labels.push_back(ProviderName(Provider(id)));
	}
	Choice(builder, article ? u"ArticleTranslationProvider"_q : u"translationProvider"_q,
		article ? u"ArticleTranslationProvider"_q : u"TranslationProvider"_q, labels, ids,
		[=] { return !article || Option(u"EnableSeparateArticleTranslator"_q).toBool(); });
}
const ::Settings::SectionBuildMethod &TranslationSection();

class Translator final : public ::Settings::Section<Translator> {
public:
	Translator(QWidget *parent, not_null<Window::SessionController*> controller)
	: Section(parent, controller), _initialProvider(SelectedProvider()) {
		const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
		build(content, TranslationSection());
		Ui::ResizeFitChild(this, content);
	}
	~Translator() override {
		if (SelectedProvider() == Provider::kAI && AiKey().isEmpty()) {
			SetSelectedProvider(_initialProvider == Provider::kAI ? Provider::kGoogle : _initialProvider);
		}
	}

	rpl::producer<QString> title() override {
		return rpl::single(String(u"TranslatorSettings"_q));
	}

private:
	Provider _initialProvider;

};

const auto kSection = ::Settings::Builder::BuildHelper({
	.id = Translator::Id(),
	.parentId = RootId(),
	.title = &tr::lng_menu_settings,
	.icon = &st::menuIconTranslate,
	.localizedTitle = [] { return String(u"TranslatorSettings"_q); },
}, AddTranslationContent);

const ::Settings::SectionBuildMethod &TranslationSection() {
	return kSection.build;
}
} // namespace

void AddTranslationSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(String(u"TranslatorSettings"_q)),
		.targetSection = Translator::Id(),
		.icon = { &st::menuIconTranslate },
		.keywords = { u"translation"_q, u"translator"_q, u"перевод"_q },
	});
}

void AddTranslationContent(Builder &builder) {
	Header(builder, u"TranslatorOptions"_q, true);
	Toggle(builder, u"showTranslate"_q);
	Toggle(builder, u"TelegramUIAutoTranslate"_q);
	Toggle(builder, u"TranslatorKeepMarkdown"_q);
	Header(builder, u"Translate"_q);
	ProviderChoice(builder, false);
	Choice(builder, u"TranslatorMode"_q, u"TranslatorMode"_q,
		{ String(u"TranslatorWithOriginalTextOff"_q), String(u"TranslatorWithOriginalTextManualOnly"_q), String(u"TranslatorWithOriginalTextOn"_q) }, { 0, 1, 2 });
	Languages(builder, u"TransToLang"_q, u"TranslateTo"_q, false);
	Languages(builder, u"RestrictedLanguages"_q, u"DoNotTranslate"_q, true);
	Languages(builder, u"PreferredTranslateTargetLang"_q, u"PreferredTranslateTargetLangName"_q, true);
	Input(builder, u"GoogleCloudTransKey"_q, {}, [] { return SelectedProvider() == Provider::kGoogle && !Option(u"GoogleTranslateExp"_q).toBool(); });
	Input(builder, u"DeepLTranslateKey"_q, {}, [] { return SelectedProvider() == Provider::kDeepL; });
	Header(builder, u"AITranslatorSettings"_q);
	Choice(builder, u"LlmProviderPreset"_q, u"LlmProviderPreset"_q,
		{ String(u"LlmProviderCustom"_q), u"OpenAI"_q, u"Google AI Studio"_q, u"Groq"_q, u"DeepSeek"_q,
			u"xAI"_q, u"Cerebras"_q, u"Ollama"_q, u"OpenRouter"_q, u"Vercel AI Gateway"_q }, { 0,1,2,3,4,5,6,7,8,9 });
	const auto controller = builder.controller();
	AddSettingsRow(builder, { .id = u"unigram/translation/model"_q, .title = rpl::single(String(u"LlmModelName"_q)),
		.st = &st::settingsButtonNoIcon, .label = Value([] { return AiModel(); }),
		.onClick = [=] { ShowTranslationModels(controller); } });
	for (const auto &value : Donor::Catalog()[u"presets"_q].toArray()) {
		const auto preset = value.toObject();
		const auto id = preset[u"id"_q].toInt();
		Input(builder, preset[u"key"_q].toString(), u"LlmApiKey"_q, [=] { return Option(u"LlmProviderPreset"_q).toInt() == id; });
	}
	Input(builder, u"LlmApiUrl"_q, {}, [] { return Option(u"LlmProviderPreset"_q).toInt() == 0; });
	Input(builder, u"LlmSystemPrompt"_q);
	Input(builder, u"LlmUserPrompt"_q);
	Toggle(builder, u"LlmUseContext"_q);
	Toggle(builder, u"LlmUseContextInAutoTranslate"_q, [] { return Option(u"LlmUseContext"_q).toBool(); });
	Choice(builder, u"LlmContextSize"_q, u"LlmContextSize"_q, { u"1"_q,u"3"_q,u"5"_q,u"7"_q,u"10"_q }, { 0,1,2,3,4 }, [] { return Option(u"LlmUseContext"_q).toBool(); });
	Temperature(builder);
	Header(builder, u"InstantViewTranslation"_q);
	Toggle(builder, u"EnableSeparateArticleTranslator"_q);
	ProviderChoice(builder, true);
	Header(builder, u"Experimental"_q);
	Toggle(builder, u"GoogleTranslateExp"_q);
	Toggle(builder, u"KeepTranslatorPreferences"_q);
	builder.addDividerText(rpl::single(String(u"KeepTranslatorPreferencesNotice"_q)));
}
} // namespace Unigram::Settings
