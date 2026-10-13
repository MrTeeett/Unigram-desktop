#include "nx/settings/nx_settings.h"

#include "boxes/stickers_box.h"
#include "lang/lang_keys.h"
#include "nx/settings/chat_settings_section.h"
#include "nx/settings/cloud_sync_box.h"
#include "nx/settings/general_settings.h"
#include "nx/settings/general_settings_section.h"
#include "nx/settings/security_settings_section.h"
#include "nx/settings/settings_row.h"
#include "nx/settings/translation_settings_box.h"
#include "nx/connection_ledger.h"
#include "nx/privacy_policy.h"
#include "settings/settings_builder.h"
#include "settings/settings_common_session.h"
#include "ui/widgets/menu/menu_add_action_callback.h"
#include "ui/wrap/vertical_layout.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <array>

#include "styles/style_menu_icons.h"
#include "styles/style_settings.h"

namespace Nx::Settings {
namespace {

using ::Settings::Builder::SectionBuilder;

struct TelemetryRow {
	OptionalTelemetry category;
	QString id;
	QString title;
	QStringList keywords;
};

[[nodiscard]] QString DefaultPolicyStatus() {
	return Contracts::kTelemetryDefaultAllowed ? u"Allow"_q : u"Deny"_q;
}

[[nodiscard]] QString TelemetryStatus(OptionalTelemetry category) {
	return IsOptionalTelemetryAllowed(category) ? u"Allowed"_q : u"Blocked"_q;
}

[[nodiscard]] QString LedgerReason(
		const ConnectionLedger::Summary &summary) {
	if (!summary.hasEntries) {
		return u"None"_q;
	}
	const auto value = Contracts::ToWireName(summary.lastReason);
	return QString::fromLatin1(value.data(), int(value.size()));
}

void BuildPrivacyContent(SectionBuilder &builder) {
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({
		.id = u"nx/privacy/optional-telemetry"_q,
		.title = rpl::single(u"Optional telemetry"_q),
		.keywords = { u"privacy"_q, u"telemetry"_q, u"analytics"_q },
	});

	AddSettingsRow(builder, {
		.id = u"nx/privacy/default-policy"_q,
		.title = rpl::single(u"Default policy"_q),
		.st = &st::settingsOptionDisabled,
		.label = rpl::single(DefaultPolicyStatus()),
		.keywords = { u"default"_q, u"deny"_q, u"privacy"_q },
	});

	const auto rows = std::array{
		TelemetryRow{
			.category = OptionalTelemetry::kPremiumAppLog,
			.id = u"nx/privacy/premium-app-log"_q,
			.title = u"Premium promotion app log"_q,
			.keywords = { u"premium"_q, u"promotion"_q, u"app log"_q },
		},
		TelemetryRow{
			.category = OptionalTelemetry::kReadMetrics,
			.id = u"nx/privacy/read-metrics"_q,
			.title = u"Message read metrics"_q,
			.keywords = { u"message"_q, u"read"_q, u"metrics"_q },
		},
		TelemetryRow{
			.category = OptionalTelemetry::kCallDebugUpload,
			.id = u"nx/privacy/call-debug-upload"_q,
			.title = u"Call debug upload"_q,
			.keywords = { u"call"_q, u"debug"_q, u"upload"_q },
		},
	};
	for (const auto &row : rows) {
		AddSettingsRow(builder, {
			.id = row.id,
			.title = rpl::single(row.title),
			.st = &st::settingsOptionDisabled,
			.label = rpl::single(TelemetryStatus(row.category)),
			.keywords = row.keywords,
		});
	}

	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"NX currently denies these optional uploads by default. "
		u"The rows above report the enforced policy; they are status "
		u"indicators, not switches."_q));

	const auto ledger = ConnectionLedger::CurrentSummary();
	builder.addSkip(st::settingsPrivacySkip);
	builder.addSubsectionTitle({
		.id = u"nx/privacy/connection-ledger"_q,
		.title = rpl::single(u"Local network decisions"_q),
		.keywords = { u"privacy"_q, u"network"_q, u"ledger"_q },
	});
	AddSettingsRow(builder, {
		.id = u"nx/privacy/connection-ledger/count"_q,
		.title = rpl::single(u"Redacted entries"_q),
		.st = &st::settingsOptionDisabled,
		.label = rpl::single(QString::number(int(ledger.entryCount))),
		.keywords = { u"network"_q, u"history"_q, u"count"_q },
	});
	AddSettingsRow(builder, {
		.id = u"nx/privacy/connection-ledger/reason"_q,
		.title = rpl::single(u"Last decision reason"_q),
		.st = &st::settingsOptionDisabled,
		.label = rpl::single(LedgerReason(ledger)),
		.keywords = { u"network"_q, u"decision"_q, u"reason"_q },
	});
	builder.addSkip();
	builder.addDividerText(rpl::single(
		u"This bounded in-memory ledger records policy decisions for actual "
		u"attempts only. It never stores message text, raw URLs, headers, "
		u"tokens, credentials or account identifiers."_q));
}

class Root final : public ::Settings::Section<Root> {
public:
	Root(
		QWidget *parent,
		not_null<Window::SessionController*> controller);

	[[nodiscard]] rpl::producer<QString> title() override;
	void fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) override;

private:
	void setupContent();

};

const ::Settings::SectionBuildMethod kRootSection = [](
		not_null<Ui::VerticalLayout*> container,
		not_null<Window::SessionController*> controller,
		Fn<void(::Settings::Type)> showOther,
		rpl::producer<>) {
	auto builder = SectionBuilder(::Settings::Builder::WidgetContext{
		.container = container,
		.controller = controller,
		.showOther = std::move(showOther),
	});
	AddGeneralSectionButton(builder);
	AddTranslationSectionButton(builder);
	AddChatSectionButton(builder);
	AddSecuritySectionButton(builder);
	AddCloudSettingsSectionButton(builder, controller);
	if (General::Bool(u"ShowStickersRowToplevel"_q)) {
		builder.addButton({
			.id = u"nx/stickers"_q,
			.title = tr::lng_stickers_you_have(),
			.icon = { &st::menuIconStickers },
			.onClick = [=] {
				controller->show(Box<StickersBox>(
					controller->uiShow(),
					StickersBox::Section::Installed));
			},
		});
	}
	BuildPrivacyContent(builder);
};

Root::Root(
	QWidget *parent,
	not_null<Window::SessionController*> controller)
: Section(parent, controller) {
	setupContent();
}

rpl::producer<QString> Root::title() {
	return rpl::single(u"NX settings"_q);
}

void Root::fillTopBarMenu(const Ui::Menu::MenuCallback &addAction) {
	addAction(
		General::Localized({
			{ u"ru"_q, u"Облачные настройки"_q },
			{ u"en"_q, u"Cloud settings"_q },
		}),
		[=] { ShowCloudSettings(controller()); },
		&st::nxCloudMenuIcon);
}

void Root::setupContent() {
	const auto content = Ui::CreateChild<Ui::VerticalLayout>(this);
	build(content, kRootSection);
	Ui::ResizeFitChild(this, content);
}

} // namespace

void AddMainSectionButton(::Settings::Builder::SectionBuilder &builder) {
	builder.addSectionButton({
		.title = rpl::single(u"NX settings"_q),
		.targetSection = RootId(),
		.icon = { &st::menuIconSettings },
		.keywords = { u"nx"_q, u"privacy"_q, u"telemetry"_q },
	});
}

::Settings::Type RootId() {
	return Root::Id();
}

} // namespace Nx::Settings
