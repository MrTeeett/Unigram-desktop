#include "unigram/translation/translation_loading.h"

#include "history/view/history_view_element.h"
#include "unigram/translation/message_translation.h"
#include "ui/chat/chat_style.h"
#include "ui/effects/animations.h"
#include "ui/effects/path_shift_gradient.h"
#include "ui/painter.h"

namespace Unigram::Translation {

LoadingHighlight::LoadingHighlight(
		not_null<const HistoryView::Element*> view,
		int length)
: _view(view)
, _pending(IsMessageTranslationPending(view->data()))
, _request{
	.range = { 0, uint16(std::min(length, 0xFFFF)) },
	.outPath = &_path,
} {
}

Ui::Text::HighlightInfoRequest *LoadingHighlight::request() {
	return _pending ? &_request : nullptr;
}

void LoadingHighlight::paint(
		QPainter &p,
		const Ui::ChatPaintContext &context) {
	if (_path.isEmpty()) {
		return;
	}
	auto background = context.messageStyle()->textPalette.linkFg->c;
	auto foreground = background;
	background.setAlphaF(0.05);
	foreground.setAlphaF(0.15);
	if (context.paused || anim::Disabled()) {
		p.fillPath(_path, background);
		return;
	}
	const auto bg = style::owned_color(background);
	const auto fg = style::owned_color(foreground);
	const auto gradient = _view->delegate()->elementPathShiftGradient();
	gradient->overrideColors(bg.color(), fg.color());
	gradient->paint([&](const Ui::PathShiftGradient::Background &fill) {
		v::match(fill, [&](const style::color &color) {
			p.fillPath(_path, color->b);
		}, [&](not_null<QLinearGradient*> value) {
			p.fillPath(_path, *value);
		});
		return true;
	});
	gradient->clearOverridenColors();
}

} // namespace Unigram::Translation
