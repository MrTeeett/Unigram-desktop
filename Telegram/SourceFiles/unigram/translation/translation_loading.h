#pragma once

#include "ui/text/text.h"

#include <QtGui/QPainterPath>

namespace HistoryView {
class Element;
} // namespace HistoryView

namespace Ui {
struct ChatPaintContext;
} // namespace Ui

namespace Unigram::Translation {

class LoadingHighlight final {
public:
	LoadingHighlight(not_null<const HistoryView::Element*> view, int length);

	[[nodiscard]] Ui::Text::HighlightInfoRequest *request();
	void paint(QPainter &p, const Ui::ChatPaintContext &context);

private:
	const not_null<const HistoryView::Element*> _view;
	const bool _pending;
	QPainterPath _path;
	Ui::Text::HighlightInfoRequest _request;

};

} // namespace Unigram::Translation
