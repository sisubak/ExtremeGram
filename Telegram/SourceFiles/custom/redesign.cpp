/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "custom/redesign.h"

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
		return QColor(139, 92, 246);
	case 2:
		return QColor(255, 94, 87);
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
