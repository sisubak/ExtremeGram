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

bool by_utf8xbot_83614(const QWidget *widget) {
	return widget
		&& DesignTokensForCurrentMode().cardProfile
		&& widget->window()->property(kBackdropAtom).toUInt() != 0;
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
	if (surface == Surface::Toolbar) {
		p.fillRect(rect, base);
		const auto inset = style::ConvertScale(tokens.cardProfile ? 6 : 4);
		const auto gap = style::ConvertScale(2);
		const auto card = rect.adjusted(inset, gap, -inset, -gap);
		auto tint = tokens.cardProfile ? tokens.accent : QColor(ink, ink, ink);
		tint.setAlpha(tokens.cardProfile ? (dark ? 36 : 22) : (dark ? 16 : 12));
		Frost::by_utf8xbot_81203(p, card, tint,
			style::ConvertScale(std::min(tokens.radiusId, tokens.cardProfile ? 15 : 8)),
			false, tokens.minimalProfile);
		return;
	}
	if (tokens.minimalProfile) {
		const auto tone = canvas ? ink : neutral;
		p.fillRect(rect, QColor(tone, tone, tone + (canvas ? 0 : 2)));
		if (surface == Surface::Header || surface == Surface::Composer) {
			p.fillRect(rect.x(), surface == Surface::Header
				? rect.bottom() - 2 : rect.top(), rect.width(), 3, QColor(ink, ink, ink));
		}
		return;
	}

	if (by_utf8xbot_83614(dynamic_cast<QWidget*>(p.device()))) {
		const auto alpha = canvas ? 98
			: surface == Surface::Panel ? (dark ? 159 : 185)
			: (dark ? 194 : 208);
		base.setAlpha(alpha);
		Frost::by_utf8xbot_83615(p, rect, base);
	} else {
		p.fillRect(rect, base);
	}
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
	fill.setAlpha(active ? (dark ? 54 : 39) : dark ? 72 : 143);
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
