#pragma once

#include <QtCore/QEasingCurve>
#include <QtCore/qmath.h>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <algorithm>
#include <cmath>

namespace Unigram::Transcription {

struct LoadingSegments {
	double from;
	double to;
};

inline LoadingSegments LoadingOutlineSegments(qint64 elapsed) {
	static const auto easing = [] {
		auto curve = QEasingCurve(QEasingCurve::BezierSpline);
		curve.addCubicBezierSegment(QPointF(.4, 0.), QPointF(.2, 1.), QPointF(1., 1.));
		return curve;
	}();
	const auto phase = ((std::max(qint64(0), elapsed) * 3) / 4) % 5400;
	auto result = LoadingSegments{1520. * phase / 5400. - 20., 1520. * phase / 5400.};
	for (auto i = 0; i != 4; ++i) {
		result.to += 250. * easing.valueForProgress(std::clamp((phase - i * 1350.) / 667., 0., 1.));
		result.from += 250. * easing.valueForProgress(std::clamp((phase - 667. - i * 1350.) / 667., 0., 1.));
	}
	return result;
}

inline double LoadingWaveformShift(qint64 elapsed) {
	return std::fmod(std::pow(std::max(qint64(0), elapsed) / 270., .75), 1.6) - .6;
}

inline void DrawLoadingOutline(QPainter &p, QRectF bounds, double radius,
		QColor color, double thickness, qint64 elapsed, double shown,
		bool loading, bool motionDisabled) {
	if (bounds.isEmpty() || shown <= 0. || thickness <= 0.) return;
	p.save();
	auto pen = QPen(color);
	pen.setWidthF(thickness);
	pen.setCapStyle(Qt::RoundCap);
	p.setPen(pen);
	p.setBrush(Qt::NoBrush);
	if (motionDisabled) {
		p.drawRoundedRect(bounds, radius, radius);
		p.restore();
		return;
	}
	radius = std::min({radius, bounds.width() / 2., bounds.height() / 2.});
	const auto segments = LoadingOutlineSegments(elapsed);
	const auto length = std::max(40. * shown, segments.to - segments.from);
	const auto begin = segments.from + length * (1. - shown) * (loading ? 0. : 1.);
	const auto from = std::fmod(std::fmod(begin, 360.) + 360., 360.);
	const auto to = std::fmod(std::fmod(begin + length * shown, 360.) + 360., 360.);
	auto path = QPainterPath();
	const auto range = [&](double start, double end, const auto &draw) {
		if (end <= start) return;
		const auto part = [&](double first, double last) {
			const auto a = std::clamp((first - start) / (end - start), 0., 1.);
			const auto b = std::clamp((last - start) / (end - start), 0., 1.);
			if (b > a) draw(a, b);
		};
		if (from > to) { part(from, 360.); part(0., to); }
		else part(from, to);
	};
	const auto line = [&](QPointF first, QPointF last, double start, double end) {
		range(start, end, [&](double a, double b) {
			path.moveTo(first + (last - first) * a);
			path.lineTo(first + (last - first) * b);
		});
	};
	const auto corner = [&](QRectF rect, int side, double start, double end) {
		range(start, end, [&](double a, double b) {
			const auto angle = 180. - side * 90. - a * 90.;
			path.arcMoveTo(rect, angle);
			path.arcTo(rect, angle, -90. * (b - a));
		});
	};
	const auto w = bounds.width(), h = bounds.height();
	const auto left = bounds.left(), right = bounds.right();
	const auto top = bounds.top(), bottom = bounds.bottom();
	const auto center = bounds.center().x();
	const auto a = qRadiansToDegrees(std::atan((w / 2. - radius) / (h / 2.)));
	const auto b = qRadiansToDegrees(std::atan2(w / 2., h / 2. - radius));
	const auto diameter = 2. * radius;
	line({center, top}, {right - radius, top}, 0., a);
	corner({right - diameter, top, diameter, diameter}, 1, a, b);
	line({right, top + radius}, {right, bottom - radius}, b, 180. - b);
	corner({right - diameter, bottom - diameter, diameter, diameter}, 2, 180. - b, 180. - a);
	line({right - radius, bottom}, {left + radius, bottom}, 180. - a, 180. + a);
	corner({left, bottom - diameter, diameter, diameter}, 3, 180. + a, 180. + b);
	line({left, bottom - radius}, {left, top + radius}, 180. + b, 360. - b);
	corner({left, top, diameter, diameter}, 4, 360. - b, 360. - a);
	line({left + radius, top}, {center, top}, 360. - a, 360.);
	p.drawPath(path);
	p.restore();
}

} // namespace Unigram::Transcription
