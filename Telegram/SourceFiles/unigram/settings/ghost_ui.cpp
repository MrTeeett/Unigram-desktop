#include "unigram/settings/ghost_ui.h"

#include "base/event_filter.h"
#include "main/main_session.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/ghost_settings_section.h"
#include "unigram/settings/settings_transfer.h"
#include "settings/settings_common.h"
#include "ui/widgets/buttons.h"
#include "ui/painter.h"
#include "ui/vertical_list.h"
#include "window/window_session_controller.h"

#include <QtGui/QCursor>
#include <QtGui/QHelpEvent>
#include <QtGui/QMouseEvent>

#include "styles/style_chat.h"
#include "styles/style_settings.h"
#include "styles/style_window.h"
#include "styles/style_window_main_menu.h"

namespace Unigram::Ghost {
namespace {

constexpr auto kTooltipDelay = 1000;

QString Label(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Title() {
	return Label(u"Режим призрака"_q, u"Ghost mode"_q);
}

rpl::producer<Config> ConfigValue(not_null<Main::Session*> session) {
	const auto account = SettingsTransfer::Account(session);
	return rpl::single(Get(session)) | rpl::then(Changes()
		| rpl::filter([=](const Account &changed) {
			return account.matches(changed);
		})
		| rpl::map([=] { return Get(session); }));
}

} // namespace

void AddQuickToggle(
		not_null<Ui::VerticalLayout*> menu,
		not_null<Window::SessionController*> controller) {
	const auto session = &controller->session();
	const auto button = ::Settings::AddButtonWithIcon(
		menu,
		ConfigValue(session) | rpl::map([](const Config &config) {
			return config.mask && !config.active()
				? Label(u"Призрак · частично"_q, u"Ghost · partial"_q)
				: Title();
		}),
		st::mainMenuButton,
		{ &st::unigramGhostMenuIcon });
	button->toggleOn(ConfigValue(session) | rpl::map([](
			const Config &config) {
		return config.active();
	}), true);
	button->setClickedCallback([=] {
		const auto config = Get(session);
		if (!Set(session, config.toggle(!config.active()))) {
			controller->showToast(Label(
				u"Не удалось сохранить режим призрака"_q,
				u"Could not save ghost mode"_q));
		}
	});
	button->setContextMenuPolicy(Qt::CustomContextMenu);
	QObject::connect(button, &QWidget::customContextMenuRequested, button, [=] {
		Settings::ShowGhostSettings(controller);
	});
	Ui::InstallTooltip(button, [=] {
		return Title() + u": "_q + Status(Get(session)) + u"\n"_q + Label(
			u"Правая кнопка мыши — настройки призрака"_q,
			u"Right click to open ghost settings"_q);
	});
}

TitleBadge::TitleBadge(
		not_null<Ui::RpWidget*> parent,
		not_null<Main::Session*> session)
: _parent(parent)
, _config(Get(session)) {
	const auto account = SettingsTransfer::Account(session);
	Changes() | rpl::filter([=](const Account &changed) {
		return account.matches(changed);
	}) | rpl::on_next([=] {
		_config = Get(session);
		hideTooltip();
		_parent->update();
	}, _lifetime);
	_parent->setMouseTracking(true);
	base::install_event_filter(_parent, [this](not_null<QEvent*> event) {
		return handleEvent(event)
			? base::EventFilterResult::Cancel
			: base::EventFilterResult::Continue;
	}, _lifetime);
}

TitleBadge::~TitleBadge() = default;

void TitleBadge::beginPaint() {
	_bounds = {};
}

void TitleBadge::finishPaint() {
	if (_bounds.isEmpty()) {
		_peerKey.clear();
		hideTooltip();
	}
}

int TitleBadge::reserveWidth(int availableWidth) const {
	const auto width = st::unigramGhostBadgeSize + st::unigramGhostBadgeSkip;
	return _config.mask && availableWidth >= width + st::unigramGhostBadgeSize
		? width
		: 0;
}

void TitleBadge::paint(
		QPainter &p,
		not_null<PeerData*> peer,
		QPoint position) {
	_peerKey = PeerKey(peer);
	const auto readException = _config.excludes(_peerKey, false)
		&& (_config.hides(Contract::kRead) || _config.hides(Contract::kStories));
	const auto typingException = _config.excludes(_peerKey, true)
		&& (_config.hides(Contract::kTyping)
			|| _config.hides(Contract::kAutoOffline));
	const auto full = _config.active() && !readException && !typingException;
	auto color = (full ? st::historyStatusFgActive : st::historyStatusFg)->c;
	if (!full) {
		color.setAlphaF(color.alphaF() * 0.65);
	}
	auto rect = QRect(
		position + QPoint(
			st::unigramGhostBadgeSkip,
			(st::msgNameStyle.font->height - st::unigramGhostBadgeSize) / 2),
		QSize(st::unigramGhostBadgeSize, st::unigramGhostBadgeSize));
	if (style::RightToLeft()) {
		rect.moveLeft(_parent->width() - rect.x() - rect.width());
	}
	p.save();
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	st::unigramGhostMenuIcon.fill(p, rect, color);
	p.restore();
	_bounds = p.transform().mapRect(rect);
}

QString TitleBadge::tooltipText() const {
	if (_bounds.isEmpty() || !_config.mask) {
		return {};
	}
	auto text = Title() + u": "_q + Status(_config);
	if (_config.excludes(_peerKey, false)) {
		text += u"\n"_q + Label(
			u"В этом чате разрешены прочтение и просмотры историй"_q,
			u"Read receipts and story views are allowed in this chat"_q);
	}
	if (_config.excludes(_peerKey, true)) {
		text += u"\n"_q + Label(
			u"В этом чате разрешены индикаторы ввода"_q,
			u"Typing indicators are allowed in this chat"_q);
	}
	if (_config.readsAfterSend(_peerKey)) {
		text += u"\n"_q + Label(
			u"После отправки сообщения чат отмечается прочитанным"_q,
			u"Sending a message marks this chat read"_q);
	}
	return text;
}

QPoint TitleBadge::tooltipPos() const {
	return QCursor::pos();
}

bool TitleBadge::tooltipWindowActive() const {
	return _parent->window() && _parent->window()->isActiveWindow();
}

void TitleBadge::hideTooltip() {
	if (_hovering) {
		_hovering = false;
		Ui::Tooltip::Hide();
	}
}

bool TitleBadge::handleEvent(not_null<QEvent*> event) {
	if (event->type() == QEvent::MouseMove) {
		const auto pos = static_cast<QMouseEvent*>(event.get())->pos();
		if (_bounds.contains(pos)) {
			if (!_hovering) {
				_hovering = true;
				Ui::Tooltip::Show(kTooltipDelay, this);
			}
		} else {
			hideTooltip();
		}
	} else if (event->type() == QEvent::ToolTip
		&& _bounds.contains(static_cast<QHelpEvent*>(event.get())->pos())) {
		_hovering = true;
		Ui::Tooltip::Show(0, this);
		return true;
	} else if (event->type() == QEvent::Leave
		|| event->type() == QEvent::Hide
		|| event->type() == QEvent::MouseButtonPress) {
		hideTooltip();
	}
	return false;
}

} // namespace Unigram::Ghost
