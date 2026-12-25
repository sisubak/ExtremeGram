/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "custom/components/frost.h"

namespace Custom::Frost {

struct PreviewStyle {
	QColor base;
	QColor ink;
	QColor accent;
	int mode = 0;
	int radius = 0;
	int spacing = 0;
	bool dense = false;
};

inline void PaintRedesignPreview(
		QPainter &p,
		QRect bounds,
		const PreviewStyle &style,
		const QString &title,
		const QString &incoming,
		const QString &outgoing) {
	if (bounds.isEmpty()) return;
	// Draw at the same logical size as the settings row, including the text.
	constexpr auto kHeight = 160;
	const auto scale = double(bounds.height()) / kHeight;
	const auto width = int(bounds.width() / scale);
	if (width < 62) return;
	const auto ultra = (style.mode == 2);
	const auto classic = (style.mode == 0);
	const auto rtl = (p.layoutDirection() == Qt::RightToLeft);
	const auto visual = [&](int x, int y, int w, int h) {
		return QRect(rtl ? (width - x - w) : x, y, w, h);
	};
	const auto &base = style.base;
	const auto &ink = style.ink;
	const auto &accent = style.accent;
	const auto subtle = Tint(base, ink, 10);
	const auto radius = classic ? 6 : (style.radius * 2 / 3);
	const auto left = (width >= 315) ? (width / 3) : 0;
	p.save();
	p.translate(bounds.topLeft());
	p.scale(scale, scale);
	p.setRenderHint(QPainter::Antialiasing);
	auto frame = QPainterPath();
	frame.addRoundedRect(0, 0, width, kHeight, radius, radius);
	p.setClipPath(frame, Qt::IntersectClip);
	p.fillRect(0, 0, width, kHeight, base);
	p.setPen(Qt::NoPen);
	if (left) {
		const auto list = visual(0, 0, left, kHeight);
		if (!classic) {
			p.save();
			p.translate(list.topLeft());
			p.fillRect(0, 0, left, kHeight, by_utf8xbot_83601(left, base, accent, ultra));
			p.restore();
		}
		const auto count = (style.dense && !classic) ? 5 : 4;
		const auto step = kHeight / count;
		const auto contrast = QColor(qGray(accent.rgb()) < 138 ? Qt::white : Qt::black);
		for (auto i = 0; i != count; ++i) {
			const auto active = (i == 1);
			const auto y = i * step;
			const auto row = visual(0, y, left, step);
			if (active) {
				PaintPanel(p, classic ? row : row.adjusted(3, 1, -3, -1),
					classic ? 0 : radius, accent);
			} else if (ultra && i + 1 != count) {
				PaintDivider(p, row, ink, step, rtl);
			}
			const auto cy = y + step / 2;
			const auto photo = step / 2 + 2;
			p.setBrush(active ? contrast : Tint(base, accent, 45 + 8 * i));
			p.drawEllipse(visual((step - photo) / 2, cy - photo / 2, photo, photo));
			p.fillRect(visual(step, cy - 6, (left - step) * (5 + i % 3) / 10, 4),
				active ? contrast : Tint(base, ink, 78));
			p.fillRect(visual(step, cy + 3, left - step - 10 - 3 * (i % 2), 3),
				active ? Tint(accent, contrast, 66) : Tint(base, ink, 32));
		}
		p.fillRect(visual(left - 1, 0, 1, kHeight), subtle);
	}
	const auto chatWidth = width - left;
	const auto bar = visual(left, 0, chatWidth, 34);
	const auto composer = visual(left, kHeight - 32, chatWidth, 32);
	p.fillRect(visual(left, 34, chatWidth, kHeight - 66), Tint(base, accent, 12));
	PaintDivider(p, bar, ink, 0, rtl);
	PaintDivider(p, composer, ink, 0, rtl, true);
	auto font = p.font();
	font.setPixelSize(13);
	font.setBold(true);
	p.setFont(font);
	p.setPen(ink);
	p.drawText(visual(left + 10, 0, chatWidth - 20, bar.height()),
		Qt::AlignVCenter | Qt::AlignLeading,
		p.fontMetrics().elidedText(title, Qt::ElideRight, chatWidth - 20));
	font.setBold(false);
	p.setFont(font);
	const auto message = [&](const QString &text, int y, bool out) {
		const auto size = std::min(chatWidth - 20, p.fontMetrics().horizontalAdvance(text) + 22);
		const auto x = out ? (width - 10 - size) : (left + 10);
		const auto rect = visual(x, y, size, 31);
		const auto color = out ? Tint(base, accent, 24) : base;
		if (classic) {
			PaintPanel(p, rect, radius, color);
		} else {
			by_utf8xbot_83602(p, rect, color, accent, radius, out, ultra);
		}
		p.drawText(rect, Qt::AlignCenter,
			p.fontMetrics().elidedText(text, Qt::ElideRight, size - 12));
	};
	const auto gap = classic ? 0 : style.spacing;
	message(incoming, 48 - gap / 2, false);
	message(outgoing, 82 + (gap + 1) / 2, true);
	PaintPanel(p, composer.adjusted(9, 6, -9, -5), radius, subtle);
	p.restore();
}

} // namespace Custom::Frost
