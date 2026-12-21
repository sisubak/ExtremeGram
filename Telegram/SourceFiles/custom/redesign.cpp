/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/redesign.h"
#include "custom/components/frost.h"
#include <QtWidgets/QWidget>

#include "core/application.h"
#include "core/core_settings.h"
#include "core/enhanced_settings.h"
#include "custom/smooth_animations.h"
#include "mainwindow.h"
#include "storage/localstorage.h"
#include "styles/palette.h"
#include "ui/effects/animations.h"
#include "ui/painter.h"
#include "ui/rp_widget.h"
#include "window/themes/window_theme.h"
#include "window/themes/window_themes_embedded.h"
#include "window/window_session_controller.h"

#include <optional>
#include <tuple>

namespace Custom {
namespace {

using Window::Theme::EmbeddedType;

constexpr auto kBaseAccentsPref = "extremegram/redesign-base-accents";

[[nodiscard]] std::optional<QColor> ModeAccent(int mode) {
	if (mode != 0) {
		const auto custom = QColor(QString::fromUtf8(Core::App().settings().readPref<QByteArray>("extremegram/accent")));
		if (custom.isValid()) return custom;
	}
	switch (mode) {
	case 1:
		return QColor(71, 146, 196);
	case 2:
		return QColor(106, 115, 129);
	default:
		return std::nullopt;
	}
}

[[nodiscard]] rpl::event_stream<> &TokensStream() {
	static auto result = rpl::event_stream<>();
	return result;
}

} // namespace

static DesignTokens by_utf8xbot_74018() {
	const auto mode = EnhancedSettings::Get(
		EnhancedSettings::Option::RedesignMode);
	auto tokens = DesignTokens{};
	if (mode == 0) {
		return tokens;
	}
	switch (mode) {
	case 1:
		tokens.radiusId = 18;
		tokens.cardAlpha = 0.88;
		tokens.chatListCards = true;
		tokens.cardProfile = true;
		if (const auto accent = ModeAccent(mode)) {
			tokens.accent = *accent;
			tokens.accentWashAlpha = 26;
			tokens.botCardAccentMix = 0.18;
		}
		return tokens;
	case 2:
		tokens.radiusId = 9;
		tokens.chatListCards = true;
		tokens.cardAlpha = 0.98;
		tokens.denseChatList = true;
		tokens.minimalProfile = true;
		if (const auto accent = ModeAccent(mode)) {
			tokens.accent = *accent;
			tokens.accentWashAlpha = 30;
			tokens.botCardAccentMix = 0.30;
		}
		return tokens;
	default:
		return tokens;
	}
}

static std::optional<DesignTokens> cachedTokens;

DesignTokens DesignTokensForCurrentMode() {
	if (!cachedTokens) {
		auto tokens = by_utf8xbot_74018();
		auto &settings = Core::App().settings();
		if (tokens.chatListCards) {
			tokens.radiusId = std::clamp(settings.readPref<int>("extremegram/radius", tokens.radiusId), 0, 28);
			tokens.denseChatList = settings.readPref<bool>("extremegram/dense", tokens.denseChatList);
			tokens.spacing = std::clamp(settings.readPref<int>("extremegram/spacing", tokens.cardProfile ? 3 : 0), 0, 12);
		}
		cachedTokens = tokens;
	}
	return *cachedTokens;
}

void by_utf8xbot_81204(QPainter &p, QRect rect, QColor base, Surface surface) {
	const auto tokens = DesignTokensForCurrentMode();
	if (!tokens.chatListCards || rect.isEmpty()) {
		p.fillRect(rect, base);
		return;
	}
	const auto canvas = surface == Surface::Canvas;
	const auto dark = base.lightness() < 130;
	const auto ink = dark ? 250 : 21;
	const auto neutral = dark ? 46 : 246;
	if (tokens.minimalProfile) {
		const auto tone = canvas ? ink : neutral;
		p.fillRect(rect, QColor(tone, tone, tone + (canvas ? 0 : 2)));
		if (surface == Surface::Header || surface == Surface::Composer) {
			p.fillRect(rect.x(), surface == Surface::Header
				? rect.bottom() - 2 : rect.top(), rect.width(), 3, QColor(ink, ink, ink));
		}
		return;
	}

	const auto wallpaper = Window::Theme::Background();
	if (!wallpaper) { p.fillRect(rect, base); return; }
	const auto &source = wallpaper->prepared();
	const auto gradient = wallpaper->gradientForFill();
	const auto color = wallpaper->colorForFill();
	const auto key = std::make_tuple(source.cacheKey(), gradient.cacheKey(),
		color ? color->rgba() : 0U, tokens.accent.rgba());
	static auto previous = key;
	static auto texture = QImage();
	if (previous != key || texture.isNull()) {
		previous = key;
		texture = QImage(288, 180, QImage::Format_ARGB32_Premultiplied);
		texture.fill(color.value_or(tokens.accent));
		{
			auto brush = QPainter(&texture);
			if (!gradient.isNull()) brush.drawImage(texture.rect(), gradient);
			if (!source.isNull()) {
				brush.setOpacity(gradient.isNull() ? 1. : .32);
				brush.drawImage(texture.rect(), source);
			}
			auto glow = QLinearGradient(0., 0., 246., 180.);
			glow.setColorAt(0., QColor(30, 42, 69, 150));
			glow.setColorAt(.46, QColor(124, 191, 208, 105));
			glow.setColorAt(.82, QColor(230, 160, 122, 122));
			glow.setColorAt(1., QColor(88, 59, 85, 130));
			brush.setOpacity(1.);
			brush.fillRect(texture.rect(), glow);
		}
		Frost::by_utf8xbot_81201(texture, 9);
	}
	p.save();
	p.setClipRect(rect, Qt::IntersectClip);
	auto destination = QRectF(rect);
	if (const auto widget = dynamic_cast<QWidget*>(p.device())) {
		const auto top = widget->window();
		destination = p.worldTransform().inverted().mapRect(
			QRectF(-widget->mapTo(top, QPoint()), top->size()));
	}
	p.setRenderHint(QPainter::SmoothPixmapTransform);
	p.drawImage(destination, texture);
	base.setAlpha(canvas ? 108 : dark ? 182 : 199);
	p.fillRect(rect, base);
	p.restore();
	if (surface == Surface::Header) {
		const auto inset = style::ConvertScale(4);
		Frost::by_utf8xbot_81203(p, rect.adjusted(inset, inset, -inset, -inset),
			QColor(ink, ink, ink, 24), style::ConvertScale(tokens.radiusId), true, false);
	}
}

void by_utf8xbot_81205(QPainter &p, QRect rect, QColor base, bool active) {
	const auto tokens = DesignTokensForCurrentMode();
	if (!tokens.chatListCards) return;
	const auto dark = base.lightness() < 130;
	auto fill = active ? tokens.accent : dark ? QColor(8, 12, 19) : QColor(255, 255, 255);
	fill.setAlpha(active ? 94 : dark ? 80 : 143);
	Frost::by_utf8xbot_81203(p, rect, fill, tokens.cardProfile
		? std::min(rect.height() / 2, style::ConvertScale(22))
		: style::ConvertScale(tokens.radiusId), true, tokens.minimalProfile);
}

void ApplyRedesignDesign(not_null<Window::SessionController*> controller) {
	cachedTokens.reset();
	const auto accent = ModeAccent(EnhancedSettings::Get(
		EnhancedSettings::Option::RedesignMode));
	auto &settings = Core::App().settings();
	auto &colors = settings.themesAccentColors();
	const auto backup = settings.readPref<QByteArray>(kBaseAccentsPref);
	if (accent) {
		if (backup.isEmpty()) {
			auto snapshot = QByteArray("EG1");
			snapshot += colors.serialize();
			settings.writePref<QByteArray>(kBaseAccentsPref, snapshot);
		}
		for (const auto type : {
			EmbeddedType::DayBlue,
			EmbeddedType::Default,
			EmbeddedType::Night,
			EmbeddedType::NightGreen,
		}) {
			colors.set(type, *accent);
		}
	} else if (backup.startsWith("EG1") && colors.setFromSerialized(backup.mid(3))) {
		settings.clearPref(kBaseAccentsPref);
	}
	Local::writeSettings();
	if (Window::Theme::Background()->editingTheme()) {
		TokensStream().fire({});
		return;
	}
	const auto current = Window::Theme::CurrentEmbeddedType();
	if (!current) {
		TokensStream().fire({});
		return;
	}
	for (const auto &scheme : Window::Theme::EmbeddedThemes()) {
		if (scheme.type != *current) {
			continue;
		}
		const auto applySwitch = [path = scheme.path] {
			Window::Theme::ApplyDefaultWithPath(path);
			Window::Theme::KeepApplied();
		};
		applySwitch();
		controller->widget()->update();
		break;
	}
	TokensStream().fire({});
}

rpl::producer<> TokensChanged() {
	return TokensStream().events();
}

} // namespace Custom
