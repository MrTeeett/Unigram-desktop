#pragma once

#include "unigram/settings/ghost_mode.h"
#include "ui/widgets/tooltip.h"

namespace Ui { class VerticalLayout; }
namespace Window { class SessionController; }
class QPainter;

namespace Unigram::Ghost {

void AddQuickToggle(
	not_null<Ui::VerticalLayout*> menu,
	not_null<Window::SessionController*> controller);

class TitleBadge final : public Ui::AbstractTooltipShower {
public:
	TitleBadge(
		not_null<Ui::RpWidget*> parent,
		not_null<Main::Session*> session);
	~TitleBadge();

	void beginPaint();
	void finishPaint();
	[[nodiscard]] int reserveWidth(int availableWidth) const;
	void paint(QPainter &p, not_null<PeerData*> peer, QPoint position);

	QString tooltipText() const override;
	QPoint tooltipPos() const override;
	bool tooltipWindowActive() const override;

private:
	void hideTooltip();
	bool handleEvent(not_null<QEvent*> event);

	const not_null<Ui::RpWidget*> _parent;
	Config _config;
	std::string _peerKey;
	QRect _bounds;
	bool _hovering = false;
	rpl::lifetime _lifetime;

};

} // namespace Unigram::Ghost
