/*
This file is part of Telegram Desktop,
the official desktop application for the Telegram messaging service.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include "rpl/rpl.h"

#include <QtGui/QColor>

class QPainter;
class QRect;
class QWidget;

namespace Window {
class SessionController;
} // namespace Window

namespace Custom {

enum class Surface { Canvas, Panel, Header, Composer, Toolbar };

inline constexpr auto kBackdropAtom = "extremegramBackdropAtom";
[[nodiscard]] bool by_utf8xbot_83614(const QWidget *widget);

void by_utf8xbot_81204(QPainter &p, QRect rect, QColor base, Surface surface);
void by_utf8xbot_81205(QPainter &p, QRect rect, QColor base, bool active = false);

void ApplyRedesignDesign(not_null<Window::SessionController*> controller);

[[nodiscard]] rpl::producer<> TokensChanged();

struct DesignTokens {
	int radiusId = 10;
	int spacing = 0;
	float64 cardAlpha = 0.94;
	int accentWashAlpha = 0;
	float64 botCardAccentMix = 0.;
	QColor accent = QColor();
	bool chatListCards = false;
	bool denseChatList = false;
	bool cardProfile = false;
	bool minimalProfile = false;
};

[[nodiscard]] DesignTokens DesignTokensForCurrentMode();

} // namespace Custom
