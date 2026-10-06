#include "nx/settings/chat_settings_section.h"
#include "nx/history/message_history.h"
#include "nx/contracts/nx_nagram_chats.h"

#include "lang/lang_keys.h"
#include "nx/settings/chat_settings.h"
#include "nx/transcription/local_transcriber.h"
#include "nx/transcription/model_manager.h"
#include "nx/transcription/models_box.h"
#include "nx/settings/chat_formatting.h"
#include "core/file_utilities.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/boxes/single_choice_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/text/text.h"
#include "ui/ui_utility.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <QtCore/QJsonArray>

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Nx::Settings {
namespace {

using Builder = ::Settings::Builder::SectionBuilder;

class ChatSettingsButton final : public Ui::RippleButton {
public:
	ChatSettingsButton(
		QWidget *parent,
		rpl::producer<QString> title,
		rpl::producer<QString> description,
		rpl::producer<QString> label,
		rpl::producer<bool> toggled)
	: Ui::RippleButton(parent, st::nxGeneralSettingsButtonStyle.button.ripple)
	, _style(st::nxGeneralSettingsButtonStyle)
	, _title(0)
	, _description(0)
	, _label(0) {
		std::move(title) | rpl::on_next([=](const QString &text) {
			_title.setText(_style.button.style, text, kDefaultTextOptions);
			accessibilityNameChanged();
			refreshLayout();
		}, lifetime());
		std::move(description) | rpl::on_next([=](const QString &text) {
			_description.setText(_style.description.style, text, kDefaultTextOptions);
			refreshLayout();
		}, lifetime());
		if (label) {
			std::move(label) | rpl::on_next([=](const QString &text) {
				_label.setText(_style.button.rightLabel.style, text, kDefaultTextOptions);
				refreshLayout();
			}, lifetime());
		}
		if (toggled) {
			_toggle = std::make_unique<Ui::ToggleView>(
				_style.button.toggle,
				false,
				[this] { rtlupdate(toggleRect()); });
			addClickHandler([=] {
				_toggle->setChecked(!_toggle->checked(), anim::type::normal);
			});
			std::move(toggled) | rpl::on_next([=](bool checked) {
				_toggle->setChecked(checked, anim::type::normal);
			}, lifetime());
			_toggle->checkedChanges() | rpl::on_next([=] {
				accessibilityStateChanged({ .checked = true });
			}, lifetime());
			_toggle->finishAnimating();
		}
		widthValue() | rpl::on_next([=](int width) {
			if (width > 0) refreshLayout();
		}, lifetime());
	}

	QString accessibilityName() override {
		return _title.toString();
	}

	Ui::AccessibilityState accessibilityState() const override {
		return _toggle
			? Ui::AccessibilityState{ .checkable = true, .checked = _toggle->checked() }
			: Ui::AccessibilityState();
	}

#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
	QAccessible::Role accessibilityRole() override {
		return _toggle ? QAccessible::Role::Switch : QAccessible::Role::Button;
	}
#endif

	rpl::producer<bool> toggledChanges() const {
		return _toggle ? _toggle->checkedChanges() : nullptr;
	}
	void setChecked(bool checked) {
		if (_toggle) _toggle->setChecked(checked, anim::type::normal);
	}

protected:
	void onStateChanged(State was, StateChangeSource source) override {
		const auto wasDisabled = !!(was & StateFlag::Disabled);
		const auto nowDisabled = isDisabled();
		if (!nowDisabled || !isDown()) {
			RippleButton::onStateChanged(was, source);
		}
		if (_toggle) {
			_toggle->setStyle(isOver()
				? _style.button.toggleOver
				: _style.button.toggle);
		}
		if (nowDisabled != wasDisabled) setPointerCursor(!nowDisabled);
		update();
	}

	void paintEvent(QPaintEvent *event) override {
		auto p = Painter(this);
		const auto over = (isOver() || isDown()) && !isDisabled();
		p.fillRect(event->rect(), over
			? _style.button.textBgOver
			: _style.button.textBg);
		paintRipple(p, 0, 0);
		p.setPen(over ? _style.button.textFgOver : _style.button.textFg);
		_title.drawLeft(
			p,
			_style.button.padding.left(),
			_style.button.padding.top(),
			_titleWidth,
			width());
		if (_labelWidth > 0) {
			p.setPen(_style.button.rightLabel.textFg);
			_label.drawRight(
				p,
				_style.button.padding.right(),
				_style.button.padding.top(),
				_labelWidth,
				width());
		}
		if (_descriptionHeight > 0) {
			p.setPen(_style.description.textFg);
			_description.drawLeft(
				p,
				_style.button.padding.left(),
				_descriptionTop,
				_descriptionWidth,
				width());
		}
		if (_toggle) {
			const auto rect = toggleRect();
			_toggle->paint(p, rect.left(), rect.top(), width());
		}
	}

	int resizeGetHeight(int newWidth) override {
		const auto padding = _style.button.padding;
		const auto available = std::max(1, newWidth - padding.left() - padding.right());
		_labelWidth = _toggle ? 0 : std::min(_label.maxWidth(), available);
		const auto controlWidth = _toggle
			? _toggle->getSize().width()
			: _labelWidth;
		_titleWidth = std::max(1, available - (controlWidth > 0
			? controlWidth + _style.button.toggleSkip
			: 0));
		_titleHeight = _title.countHeight(_titleWidth);
		_descriptionWidth = _titleWidth;
		_descriptionHeight = _description.countHeight(_descriptionWidth);
		_descriptionTop = padding.top() + _titleHeight
			+ (_descriptionHeight > 0 ? _style.descriptionTopSkip : 0);
		const auto contentHeight = _titleHeight
			+ (_descriptionHeight > 0
				? _style.descriptionTopSkip + _descriptionHeight
				: 0);
		return std::max(
			padding.top() + _style.button.height + padding.bottom(),
			padding.top() + contentHeight + padding.bottom());
	}

private:
	void refreshLayout() {
		Ui::PostponeCall(crl::guard(this, [=] {
			const auto current = widthNoMargins();
			if (current > 0) resizeToWidth(current);
			update();
		}));
	}

	QRect toggleRect() const {
		const auto size = _toggle->getSize();
		return {
			width() - _style.button.toggleSkip - size.width(),
			(height() - size.height()) / 2,
			size.width(),
			size.height(),
		};
	}

	const style::DetailedSettingsButtonStyle &_style;
	Ui::Text::String _title;
	Ui::Text::String _description;
	Ui::Text::String _label;
	std::unique_ptr<Ui::ToggleView> _toggle;
	int _titleWidth = 0;
	int _titleHeight = 0;
	int _descriptionWidth = 0;
	int _descriptionTop = 0;
	int _descriptionHeight = 0;
	int _labelWidth = 0;
};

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
	if (key == u"ResetMessageHistory"_q) return {};
	if (key == u"LocalTranscriptionModel"_q) return QString::fromLatin1(Transcription::SelectedModel().name);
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
	if (row[u"key"_q] == u"LocalTranscriptionDevice"_q
		&& !Transcription::GpuBuilt()) {
		result += u"\n"_q + Transcription::Text("LocalTranscriptionGpuNotBuilt");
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
		SingleChoiceBox(box, {
			.title = rpl::single(Chats::Localized({ { u"ru"_q, u"Выберите пункт для перемещения"_q }, { u"en"_q, u"Choose an item to move"_q } })),
			.options = titles,
			.initialSelection = -1,
			.callback = crl::guard(controller, [=](int from) {
				box->closeBox();
				controller->show(Box([=](not_null<Ui::GenericBox*> target) {
					SingleChoiceBox(target, {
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
	if (key == u"ResetMessageHistory"_q) { Nx::History::Reset(controller); return; }
	if (key == u"LocalTranscriptionModel"_q) { Transcription::ShowModels(controller); return; }
	if (key == u"TextStyleOrder"_q) { EditFormattingOrder(controller); return; }
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		const auto row = Chats::Metadata(key);
		const auto title = Chats::Localized(row[u"title"_q].toObject());
		if (row[u"type"_q] == u"choice"_q) {
			auto options = std::vector<QString>();
			const auto choices = row[u"choices"_q].toObject();
			for (auto i = 0; i < choices[u"en"_q].toArray().size(); ++i) {
				if (key == u"LocalTranscriptionDevice"_q
					&& i == 2 && !Transcription::GpuBuilt()) {
					continue;
				}
				options.push_back(Chats::Localized(QJsonObject{
					{ u"en"_q, choices[u"en"_q].toArray()[i] },
					{ u"ru"_q, choices[u"ru"_q].toArray()[i] },
				}));
			}
			const auto selected = ChoiceIndex(row, Chats::Int(key));
			const auto initial = selected < options.size() ? selected : -1;
			SingleChoiceBox(box, {
				.title = rpl::single(title),
				.options = std::move(options),
				.initialSelection = initial,
				.callback = [=](int index) {
					if (!Chats::Set(key, row[u"values"_q].toArray()[index])) box->closeBox();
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
	const auto check = [=] { return Chats::Get(parent) == row[u"visibleWhen"_q]; };
	return rpl::single(check()) | rpl::then(Chats::Changes() | rpl::map(check));
}

void Content(Builder &builder) {
	for (const auto &value : Chats::Catalog()[u"groups"_q].toArray()) {
		const auto group = value.toObject();
		auto rows = QJsonArray();
		for (const auto &entry : group[u"settings"_q].toArray()) {
			if (entry.toObject()[u"platforms"_q].toArray().contains(u"desktop"_q)) {
				rows.push_back(entry);
			}
		}
		if (rows.isEmpty()) continue;
		builder.addSkip(st::settingsPrivacySkip);
		builder.addSubsectionTitle({
			.id = u"nx/chats/"_q + group[u"id"_q].toString(),
			.title = rpl::single(Chats::Localized(group[u"title"_q].toObject())),
		});
		for (const auto &entry : rows) {
			const auto row = entry.toObject();
			const auto key = row[u"key"_q].toString();
			const auto title = Chats::Localized(row[u"title"_q].toObject());
			const auto available = Chats::Available(key);
			const auto boolean = row[u"type"_q] == u"boolean"_q;
			const auto description = Description(row);
			const auto controller = builder.controller();
			builder.addControl({
				.factory = [=](not_null<Ui::VerticalLayout*> container) {
					auto detail = rpl::single(description);
					auto label = !available
						? rpl::single(Chats::Localized(QJsonObject{
							{ u"ru"_q, row.contains(u"deferredTask"_q) ? u"Запланировано"_q : u"Пока не перенесено"_q },
							{ u"en"_q, row.contains(u"deferredTask"_q) ? u"Planned"_q : u"Not ported yet"_q },
						})) | rpl::type_erased
						: !boolean
						? rpl::single(Label(key)) | rpl::then(
							Chats::Changes() | rpl::map([=] { return Label(key); }))
						: rpl::producer<QString>();
					auto toggled = (available && boolean)
						? rpl::single(Chats::Bool(key)) | rpl::then(
							Chats::Changes() | rpl::map([=] { return Chats::Bool(key); }))
						: rpl::producer<bool>();
					auto result = object_ptr<ChatSettingsButton>(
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
							if (!Chats::Set(key, checked)) {
								raw->setChecked(Chats::Bool(key));
							}
						}, raw->lifetime());
					} else {
						raw->addClickHandler([=] { Edit(controller, key); });
					}
					return result;
				},
				.id = u"nx/chats/"_q + key,
				.title = rpl::single(title),
				.shown = Visible(row),
			});
		}
	}
	builder.addDividerText(rpl::single(Chats::Localized(QJsonObject{
		{ u"ru"_q, u"Для полного применения изменений перезапустите приложение."_q },
		{ u"en"_q, u"Restart the app to apply all changes."_q },
	})));
}

ChatSection::ChatSection(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, [](
			not_null<Ui::VerticalLayout*> container,
			not_null<Window::SessionController*> controller,
			Fn<void(::Settings::Type)> showOther,
			rpl::producer<>) {
		auto builder = Builder(::Settings::Builder::WidgetContext{
			.container = container,
			.controller = controller,
			.showOther = std::move(showOther),
		});
		Content(builder);
	});
	Ui::ResizeFitChild(this, content);
}

rpl::producer<QString> ChatSection::title() {
	return rpl::single(Chats::Title());
}

} // namespace

void AddChatSectionButton(Builder &builder) {
	builder.addSectionButton({
		.title = rpl::single(Chats::Title()),
		.targetSection = ChatSection::Id(),
		.icon = { &st::menuIconChats },
		.keywords = { u"chats"_q, u"чаты"_q, u"nagram"_q },
	});
}

} // namespace Nx::Settings
