/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include <QtCore/QString>

namespace Plugins::AntiAd {

enum class FilterResult {
	Allowed,
	Stripped,
	Blocked,
};

[[nodiscard]] bool ContainsTelegramLink(const QString &text);
[[nodiscard]] QString StripTelegramLinks(const QString &text);
[[nodiscard]] FilterResult FilterOutgoing(QString &text);

} // namespace Plugins::AntiAd
