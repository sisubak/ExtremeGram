#pragma once

#include <QtGui/QImage>
#include <QtGui/QPainter>
#include <QtGui/QPainterPath>
#include <array>
#include <algorithm>
#include <cmath>

namespace Custom::Frost {

inline void by_utf8xbot_81201(QImage &image, int radius) {
	if (image.isNull() || radius < 1) return;
	image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
	auto scratch = QImage(image.size(), image.format());
	if (scratch.isNull()) return;
	radius = std::min(radius, std::max(image.width(), image.height()));
	const auto count = 2 * radius + 1;
	for (auto pass = 0; pass != 6; ++pass) {
		const auto vertical = pass % 2;
		const auto lines = vertical ? image.width() : image.height();
		const auto length = vertical ? image.height() : image.width();
		const auto source = reinterpret_cast<const QRgb*>(image.constBits());
		const auto target = reinterpret_cast<QRgb*>(scratch.bits());
		const auto readStride = int(image.bytesPerLine() / sizeof(QRgb));
		const auto writeStride = int(scratch.bytesPerLine() / sizeof(QRgb));
		for (auto line = 0; line < lines; ++line) {
			auto red = 0, green = 0, blue = 0, alpha = 0;
			const auto add = [&](int pos, int sign) {
				pos = std::clamp(pos, 0, length - 1);
				const auto pixel = source[vertical
					? pos * readStride + line : line * readStride + pos];
				red += sign * qRed(pixel);
				green += sign * qGreen(pixel);
				blue += sign * qBlue(pixel);
				alpha += sign * qAlpha(pixel);
			};
			for (auto pos = -radius; pos <= radius; ++pos) add(pos, 1);
			for (auto pos = 0; pos < length; ++pos) {
				target[vertical ? pos * writeStride + line : line * writeStride + pos] =
					qRgba((red + radius) / count, (green + radius) / count,
						(blue + radius) / count, (alpha + radius) / count);
				add(pos - radius, -1);
				add(pos + radius + 1, 1);
			}
		}
		image.swap(scratch);
	}
}

inline double by_utf8xbot_81202(double distance, double t) {
	if (t <= 0.) return 0.;
	if (t >= 1.) return distance;
	return distance * (1. - std::exp(-7.6 * t)
		* (std::cos(7.8 * t) + 7.6 / 7.8 * std::sin(7.8 * t)));
}

inline void by_utf8xbot_83615(QPainter &p, QRect rect, QColor tint) {
	p.save();
	p.setOpacity(1.);
	p.setCompositionMode(QPainter::CompositionMode_Source);
	p.fillRect(rect, tint);
	p.restore();
}

inline void by_utf8xbot_86242(QPainter &p, QRect rect, int radius, int outline,
		const QBrush &brush, bool inBubble) {
	if (rect.isEmpty() || !brush.gradient()) return;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	auto shape = QPainterPath();
	shape.addRoundedRect(QRectF(rect), radius, radius);
	p.setClipPath(shape, Qt::IntersectClip);
	p.translate(rect.topLeft());
	if (inBubble) {
		p.save();
		p.setOpacity(p.opacity() * .16);
		p.fillRect(0, 0, rect.width(), rect.height(), brush);
		p.restore();
	}
	p.scale(1., double(rect.height()) / rect.width());
	p.rotate(90.);
	p.fillRect(0, -outline, rect.width(), outline, brush);
	p.restore();
}

[[nodiscard]] inline QColor Tint(QColor base, QColor accent, int percent) {
	const auto blend = [&](int a, int b) {
		return (a * (100 - percent) + b * percent + 50) / 100;
	};
	return QColor(
		blend(base.red(), accent.red()),
		blend(base.green(), accent.green()),
		blend(base.blue(), accent.blue()),
		base.alpha());
}

inline QBrush by_utf8xbot_83601(int width, QColor base, QColor accent, bool ultra) {
	if (ultra) return QBrush(base);
	const auto dark = base.lightness() < 130;
	auto gradient = QLinearGradient(0., 0., std::max(width, 1), 0.);
	gradient.setColorAt(0., Tint(base, accent, dark ? 6 : 4));
	gradient.setColorAt(1., base);
	return QBrush(gradient);
}

inline void PaintPanel(
		QPainter &p,
		QRect bounds,
		int radius,
		QColor fill,
		QColor stroke = {}) {
	if (bounds.isEmpty()) return;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setBrush(fill);
	p.setPen(stroke.isValid() ? QPen(stroke, 1.) : QPen(Qt::NoPen));
	const auto edge = stroke.isValid() ? .5 : 0.;
	const auto area = QRectF(bounds).adjusted(edge, edge, -edge, -edge);
	const auto r = std::min({ double(radius), area.width() / 2, area.height() / 2 });
	p.drawRoundedRect(area, r, r);
	p.restore();
}

inline void PaintDivider(
		QPainter &p,
		QRect bounds,
		QColor ink,
		int inset,
		bool rtl,
		bool top = false) {
	if (bounds.isEmpty() || bounds.width() <= inset) return;
	ink.setAlpha(31);
	p.fillRect(
		bounds.x() + (rtl ? 0 : inset),
		top ? bounds.top() : bounds.bottom(),
		bounds.width() - inset,
		1,
		ink);
}

inline QPainterPath by_utf8xbot_83602(QPainter &p, QRect bounds, QColor base,
		QColor accent, int rounding, bool outgoing, bool ultra, bool selected = false,
		std::array<bool, 4> joined = {}) {
	auto path = QPainterPath();
	if (bounds.width() < 2 || bounds.height() < 2) return path;
	const auto shape = QRectF(bounds).adjusted(.5, .5, -.5, -.5);
	const auto radius = std::min({ double(rounding), shape.width() * .4, shape.height() * .31 });
	const auto corner = [&](int index) { return joined[index] ? radius * .32 : radius; };
	const auto l = shape.left(), r = shape.right(), t = shape.top(), b = shape.bottom();
	path.moveTo(l + corner(0), t);
	path.lineTo(r - corner(1), t);
	path.quadTo(r, t, r, t + corner(1));
	path.lineTo(r, b - corner(2));
	path.quadTo(r, b, r - corner(2), b);
	path.lineTo(l + corner(3), b);
	path.quadTo(l, b, l, b - corner(3));
	path.lineTo(l, t + corner(0));
	path.quadTo(l, t, l + corner(0), t);
	path.closeSubpath();
	const auto ink = base.lightness() < 130 ? 255 : 0;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.fillPath(path, base);
	if (!selected) {
		auto tint = outgoing ? accent : QColor(ink, ink, ink);
		tint.setAlpha(outgoing ? (ultra ? 16 : 32) : (ultra ? 8 : 10));
		auto fill = QLinearGradient(shape.topLeft(), shape.bottomRight());
		fill.setColorAt(0., tint);
		tint.setAlpha(tint.alpha() / 4);
		fill.setColorAt(1., tint);
		p.fillPath(path, QBrush(fill));
	}
	p.setPen(QPen(QColor(ink, ink, ink, ultra ? 30 : 12), 1.));
	p.setBrush(Qt::NoBrush);
	p.drawPath(path);
	p.restore();
	return path;
}

inline void by_utf8xbot_81203(QPainter &p, QRectF area, QColor fill,
		double radius, bool raised, bool ultra) {
	if (area.isEmpty()) return;
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	const auto light = fill.lightness() > 145;
	const auto ink = light ? 0 : 255;
	auto gradient = QLinearGradient(area.topLeft(), area.bottomRight());
	gradient.setColorAt(0., raised ? fill.lighter(115) : fill);
	gradient.setColorAt(1., fill);
	p.setBrush(gradient);
	p.setPen(QPen(QColor(ink, ink, ink, ultra ? 65 : raised ? 58 : 31), 1.));
	p.drawRoundedRect(area.adjusted(.5, .5, -.5, -.5), radius, radius);
	p.restore();
}

}
