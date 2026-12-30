#include "unigram/settings/settings_row.h"

#include "ui/boxes/single_choice_box.h"
#include "ui/widgets/checkbox.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/painter.h"
#include "ui/ui_utility.h"

#include "styles/style_settings.h"

namespace Unigram::Settings {
namespace {

style::DetailedSettingsButtonStyle RowStyle(
		const style::SettingsButton *buttonStyle) {
	auto result = st::unigramGeneralSettingsButtonStyle;
	if (buttonStyle) {
		result.button = *buttonStyle;
	}
	return result;
}

} // namespace

SettingsRow::SettingsRow(
	QWidget *parent,
	rpl::producer<QString> title,
	rpl::producer<QString> description,
	rpl::producer<QString> label,
	rpl::producer<bool> toggled,
	bool toggleLocked,
	const style::SettingsButton *buttonStyle)
: Ui::RippleButton(parent, buttonStyle
	? buttonStyle->ripple
	: st::unigramGeneralSettingsButtonStyle.button.ripple)
, _style(RowStyle(buttonStyle))
, _title(0)
, _description(0)
, _label(0) {
	std::move(title) | rpl::on_next([=](const QString &text) {
		_title.setText(_style.button.style, text, kDefaultTextOptions);
		accessibilityNameChanged();
		refreshLayout();
	}, lifetime());
	if (description) {
		std::move(description) | rpl::on_next([=](const QString &text) {
			_description.setText(
				_style.description.style,
				text,
				kDefaultTextOptions);
			refreshLayout();
		}, lifetime());
	}
	if (label) {
		std::move(label) | rpl::on_next([=](const QString &text) {
			_label.setText(
				_style.button.rightLabel.style,
				text,
				kDefaultTextOptions);
			accessibilityNameChanged();
			refreshLayout();
		}, lifetime());
	}
	if (toggled) {
		_toggle = std::make_unique<Ui::ToggleView>(
			_style.button.toggle,
			false,
			[this] { rtlupdate(toggleRect()); });
		if (!toggleLocked) {
			addClickHandler([=] {
				_toggle->setChecked(!_toggle->checked(), anim::type::normal);
			});
		}
		std::move(toggled) | rpl::on_next([=](bool checked) {
			_toggle->setChecked(checked, anim::type::normal);
		}, lifetime());
		_toggle->checkedChanges() | rpl::on_next([=] {
			accessibilityStateChanged({ .checked = true });
		}, lifetime());
		_toggle->finishAnimating();
	}
	widthValue() | rpl::on_next([=](int width) {
		if (width > 0) {
			refreshLayout();
		}
	}, lifetime());
}

SettingsRow::~SettingsRow() = default;

QString SettingsRow::accessibilityName() {
	return _label.isEmpty()
		? _title.toString()
		: _title.toString() + u": "_q + _label.toString();
}

Ui::AccessibilityState SettingsRow::accessibilityState() const {
	return _toggle
		? Ui::AccessibilityState{
			.checkable = true,
			.checked = _toggle->checked(),
		}
		: Ui::AccessibilityState();
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
QAccessible::Role SettingsRow::accessibilityRole() {
	return _toggle ? QAccessible::Role::Switch : QAccessible::Role::Button;
}
#endif

rpl::producer<bool> SettingsRow::toggledChanges() const {
	return _toggle
		? _toggle->checkedChanges()
		: rpl::producer<bool>();
}

void SettingsRow::setChecked(bool checked) {
	if (_toggle) {
		_toggle->setChecked(checked, anim::type::normal);
	}
}

void SettingsRow::onStateChanged(State was, StateChangeSource source) {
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
	if (nowDisabled != wasDisabled) {
		setPointerCursor(!nowDisabled);
	}
	update();
}

void SettingsRow::paintEvent(QPaintEvent *event) {
	auto p = QPainter(this);
	const auto over = (isOver() || isDown()) && !isDisabled();
	p.fillRect(event->rect(), over
		? _style.button.textBgOver
		: _style.button.textBg);
	paintRipple(p, 0, 0);
	p.setPen(over ? _style.button.textFgOver : _style.button.textFg);
	_title.drawLeft(
		p,
		_style.button.padding.left(),
		_titleTop,
		_titleWidth,
		width());
	if (_labelWidth > 0) {
		p.setPen(_style.button.rightLabel.textFg);
		if (_labelBelow) {
			_label.drawLeft(
				p,
				_style.button.padding.left(),
				_labelTop,
				_labelWidth,
				width());
		} else {
			_label.drawRight(
				p,
				_style.button.padding.right(),
				_labelTop,
				_labelWidth,
				width());
		}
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

int SettingsRow::resizeGetHeight(int newWidth) {
	const auto padding = _style.button.padding;
	const auto available = std::max(
		1,
		newWidth - padding.left() - padding.right());
	_labelBelow = !_toggle && !_label.isEmpty()
		&& _title.maxWidth() + _style.button.toggleSkip + _label.maxWidth()
			> available;
	_labelWidth = _toggle ? 0 : _labelBelow
		? available
		: std::min(_label.maxWidth(), available);
	const auto controlWidth = _toggle
		? _toggle->getSize().width()
		: _labelBelow ? 0 : _labelWidth;
	_titleWidth = std::max(1, available - (controlWidth > 0
		? controlWidth + _style.button.toggleSkip
		: 0));
	_titleHeight = _title.countHeight(_titleWidth);
	_labelHeight = _labelWidth > 0 ? _label.countHeight(_labelWidth) : 0;
	_headerHeight = std::max(_titleHeight, _toggle
		? _toggle->getSize().height()
		: _labelBelow ? 0 : _labelHeight);
	_titleTop = padding.top() + (_headerHeight - _titleHeight) / 2;
	_labelTop = _labelBelow
		? padding.top() + _headerHeight + st::unigramSettingsValueTopSkip
		: padding.top() + (_headerHeight - _labelHeight) / 2;
	_descriptionWidth = available;
	_descriptionHeight = _description.countHeight(_descriptionWidth);
	const auto valueHeight = _labelBelow
		? st::unigramSettingsValueTopSkip + _labelHeight
		: 0;
	_descriptionTop = padding.top() + _headerHeight + valueHeight
		+ (_descriptionHeight > 0 ? _style.descriptionTopSkip : 0);
	const auto contentHeight = _headerHeight + valueHeight
		+ (_descriptionHeight > 0
			? _style.descriptionTopSkip + _descriptionHeight
			: 0);
	return std::max(
		padding.top() + _style.button.height + padding.bottom(),
		padding.top() + contentHeight + padding.bottom());
}

void SettingsRow::refreshLayout() {
	Ui::PostponeCall(crl::guard(this, [=] {
		const auto current = widthNoMargins();
		if (current > 0) {
			resizeToWidth(current);
		}
		update();
	}));
}

QRect SettingsRow::toggleRect() const {
	const auto size = _toggle->getSize();
	return {
		width() - _style.button.padding.right() - size.width(),
		_style.button.padding.top() + (_headerHeight - size.height()) / 2,
		size.width(),
		size.height(),
	};
}

SettingsRow *AddSettingsRow(
		::Settings::Builder::SectionBuilder &builder,
		SettingsRowArgs &&args) {
	const auto factory = [&](not_null<Ui::VerticalLayout*> container) {
		auto result = object_ptr<SettingsRow>(
			container,
			rpl::duplicate(args.title),
			nullptr,
			std::move(args.label),
			std::move(args.toggled),
			args.toggleLocked,
			args.st ? args.st : &st::settingsButtonNoIcon);
		if (args.onClick) {
			result->addClickHandler(std::move(args.onClick));
		}
		return result;
	};
	return static_cast<SettingsRow*>(builder.addControl({
		.factory = factory,
		.id = std::move(args.id),
		.title = rpl::duplicate(args.title),
		.shown = std::move(args.shown),
		.keywords = std::move(args.keywords),
	}));
}

void SettingsChoiceBox(
		not_null<Ui::GenericBox*> box,
		SingleChoiceBoxArgs &&args) {
	SingleChoiceBox(box, std::move(args));
	for (const auto child : box->verticalLayout()->children()) {
		if (const auto radio = dynamic_cast<Ui::Radiobutton*>(child)) {
			radio->setAllowTextLines(0);
		}
	}
}

} // namespace Unigram::Settings
