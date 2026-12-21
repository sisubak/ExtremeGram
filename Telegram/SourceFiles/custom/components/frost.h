#pragma once

#include <QtGui/QImage>
#include <QtGui/QPainter>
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

inline QBrush by_utf8xbot_83601(int width, QColor base, QColor accent, bool ultra) {
	const auto dark = base.lightness() < 130;
	if (ultra) return QBrush(dark ? QColor(46, 46, 48) : QColor(246, 246, 248));
	const auto mix = [&](QColor shade, int weight) {
		const auto blend = [&](int a, int b) { return (a * (100 - weight) + b * weight) / 100; };
		return QColor(blend(base.red(), shade.red()), blend(base.green(), shade.green()),
			blend(base.blue(), shade.blue()));
	};
	auto gradient = QLinearGradient(0., 0., std::max(width, 1), 0.);
	gradient.setColorAt(0., mix(accent, dark ? 12 : 7));
	gradient.setColorAt(.55, mix(QColor(132, 178, 181), dark ? 17 : 10));
	gradient.setColorAt(1., mix(QColor(206, 154, 127), dark ? 12 : 7));
	return QBrush(gradient);
}

inline void by_utf8xbot_83602(QPainter &p, QRect bounds, QColor base,
		QColor accent, int rounding, bool outgoing, bool ultra, bool selected = false) {
	if (bounds.isEmpty()) return;
	const auto dark = base.lightness() < 130;
	const auto radius = std::min({ double(rounding), bounds.width() * .5, bounds.height() * .5 });
	const auto shape = QRectF(bounds).adjusted(.5, .5, -.5, -.5);
	const auto ink = dark ? 255 : 0;
	auto tint = outgoing ? accent : QColor(ink, ink, ink);
	tint.setAlpha(selected ? 0 : outgoing ? (ultra ? 36 : 74) : (ultra ? 17 : 32));
	auto fill = QLinearGradient(shape.topLeft(), shape.bottomRight());
	fill.setColorAt(0., tint);
	tint.setAlpha(tint.alpha() / 4);
	fill.setColorAt(1., tint);
	p.save();
	p.setRenderHint(QPainter::Antialiasing);
	p.setPen(Qt::NoPen);
	p.setBrush(base);
	p.drawRoundedRect(shape, radius, radius);
	p.setBrush(fill);
	p.setPen(QPen(QColor(ink, ink, ink, ultra ? 65 : 42), 1.));
	p.drawRoundedRect(shape, radius, radius);
	if (ultra && bounds.height() > 18 && bounds.width() > 12) {
		const auto x = outgoing ? shape.right() - 3. : shape.left() + 3.;
		p.setPen(QPen(QColor(ink, ink, ink, outgoing ? 152 : 72), 2., Qt::SolidLine, Qt::RoundCap));
		p.drawLine(QPointF(x, shape.center().y() - 4.), QPointF(x, shape.center().y() + 4.));
	}
	p.restore();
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
