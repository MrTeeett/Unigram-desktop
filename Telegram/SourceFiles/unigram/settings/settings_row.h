#pragma once

#include "settings/settings_builder.h"
#include "ui/widgets/buttons.h"

#include "styles/style_settings.h"

struct SingleChoiceBoxArgs;

namespace Ui {
class GenericBox;
} // namespace Ui

namespace Unigram::Settings {

class SettingsRow final : public Ui::RippleButton {
public:

	SettingsRow(
		QWidget *parent,
		rpl::producer<QString> title,
		rpl::producer<QString> description = nullptr,
		rpl::producer<QString> label = nullptr,
		rpl::producer<bool> toggled = nullptr,
		bool toggleLocked = false,
		const style::SettingsButton *buttonStyle = nullptr);
	~SettingsRow();

	QString accessibilityName() override;
	Ui::AccessibilityState accessibilityState() const override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
	QAccessible::Role accessibilityRole() override;
#endif
	[[nodiscard]] rpl::producer<bool> toggledChanges() const;
	void setChecked(bool checked);

protected:
	void onStateChanged(State was, StateChangeSource source) override;
	void paintEvent(QPaintEvent *event) override;
	int resizeGetHeight(int newWidth) override;

private:
	void refreshLayout();
	[[nodiscard]] QRect toggleRect() const;

	const style::DetailedSettingsButtonStyle _style;
	Ui::Text::String _title;
	Ui::Text::String _description;
	Ui::Text::String _label;
	std::unique_ptr<Ui::ToggleView> _toggle;
	int _titleWidth = 0;
	int _titleHeight = 0;
	int _titleTop = 0;
	int _descriptionWidth = 0;
	int _descriptionTop = 0;
	int _descriptionHeight = 0;
	int _labelWidth = 0;
	int _labelHeight = 0;
	int _labelTop = 0;
	int _headerHeight = 0;
	bool _labelBelow = false;

};

struct SettingsRowArgs {
	QString id;
	rpl::producer<QString> title;
	const style::SettingsButton *st = nullptr;
	rpl::producer<QString> label;
	rpl::producer<bool> toggled;
	bool toggleLocked = false;
	Fn<void()> onClick;
	QStringList keywords;
	rpl::producer<bool> shown;
};

SettingsRow *AddSettingsRow(
	::Settings::Builder::SectionBuilder &builder,
	SettingsRowArgs &&args);

void SettingsChoiceBox(
	not_null<Ui::GenericBox*> box,
	SingleChoiceBoxArgs &&args);

} // namespace Unigram::Settings
