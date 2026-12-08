/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_anti_ad.h"

#include "core/enhanced_settings.h"

#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QVector>

#include <algorithm>

namespace Plugins::AntiAd {
namespace {

const QRegularExpression &ChannelLinkPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![A-Za-z0-9_.\-])(?:https?://)?(?:www\.)?(?:t\.me|telegram\.me|telegram\.dog)/([A-Za-z0-9_+/?=&%.\-]+))"_q,
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QRegularExpression &ResolveLinkPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![A-Za-z0-9_.\-])tg://(?:resolve\?|join\?)[^\s<>"']+)"_q,
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QRegularExpression &ReservedPathPattern() {
	static const auto result = QRegularExpression(
		uR"(^[\p{P}\p{S}\s]*(?:реклама|спонсор\w*|промо\w*|подпис\w*|подпиш\w*|наш(?:а|и|его)?\s+(?:канал|телеграм\w*|чат)|телеграм[\s\-]*канал\w*|канал\w*|перейти|переход\w*|вступай\w*|вступайте|читай\w*|читайте|смотри\w*|смотрите|ссылка\s+на\s+канал|link\s+below|subscribe\w*|join\w*|advertisement|sponsored|promo\w*)[\p{P}\p{S}\s]*$)"_q,
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QSet<QString> &ReservedPaths() {
	static const auto result = QSet<QString>{
		u"addstickers"_q,
		u"addemoji"_q,
		u"addtheme"_q,
		u"setlanguage"_q,
		u"proxy"_q,
		u"socks"_q,
		u"share"_q,
		u"iv"_q,
		u"login"_q,
		u"contact"_q,
		u"boost"_q,
		u"giftcode"_q,
		u"invoice"_q,
		u"wallet"_q,
	};
	return result;
}

QString FirstSegment(QString path) {
	path = path.section(u'?', 0, 0).section(u'#', 0, 0);
	auto segment = path.section(u'/', 0, 0).toLower();
	if (segment == u"s"_q || segment == u"m"_q) {
		segment = path.section(u'/', 1, 1).toLower();
	}
	return segment;
}

bool IsChannelLink(const QRegularExpressionMatch &match) {
	const auto path = match.captured(1);
	if (path.isEmpty()) {
		return false;
	}
	const auto lowered = path.toLower();
	if (lowered.startsWith(u"joinchat"_q) || lowered.startsWith(u'+')) {
		return true;
	}
	const auto segment = FirstSegment(lowered);
	return !segment.isEmpty() && !ReservedPaths().contains(segment);
}

QString CleanRemainder(QString text) {
	static const auto spaces = QRegularExpression(uR"([ \t]{2,})"_q);
	static const auto trailing = QRegularExpression(
		uR"([\s\-—–|:•·,;]+$)"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	static const auto leading = QRegularExpression(
		uR"(^[\s\-—–|:•·,;]+)"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	text.replace(spaces, u" "_q);
	text.remove(trailing);
	text.remove(leading);
	return text.trimmed();
}

QString CleanMessage(QString text) {
	static const auto spaces = QRegularExpression(uR"([ \t]{2,})"_q);
	static const auto blankLines = QRegularExpression(uR"(\n{3,})"_q);
	text.replace(spaces, u" "_q);
	text.replace(blankLines, u"\n\n"_q);
	auto lines = text.split(u'\n');
	while (!lines.isEmpty() && lines.front().trimmed().isEmpty()) {
		lines.pop_front();
	}
	while (!lines.isEmpty() && lines.back().trimmed().isEmpty()) {
		lines.pop_back();
	}
	return lines.join(u'\n').trimmed();
}

QString RemoveLinks(const QString &line, bool *removed) {
	auto result = line;
	auto matches = QVector<QRegularExpressionMatch>();
	auto iterator = ChannelLinkPattern().globalMatch(line);
	while (iterator.hasNext()) {
		const auto match = iterator.next();
		if (IsChannelLink(match)) {
			matches.push_back(match);
		}
	}
	auto resolveIterator = ResolveLinkPattern().globalMatch(line);
	while (resolveIterator.hasNext()) {
		matches.push_back(resolveIterator.next());
	}
	std::sort(matches.begin(), matches.end(), [](const auto &a, const auto &b) {
		return a.capturedStart() > b.capturedStart();
	});
	for (const auto &match : matches) {
		result.remove(match.capturedStart(), match.capturedLength());
		*removed = true;
	}
	return result;
}

QString StripLines(const QString &text) {
	auto lines = text.split(u'\n');
	auto kept = QStringList();
	for (auto line : lines) {
		auto removed = false;
		line = RemoveLinks(line, &removed);
		if (removed) {
			line = CleanRemainder(line);
			if (line.isEmpty() || ReservedPathPattern().match(line).hasMatch()) {
				continue;
			}
		}
		kept.push_back(line);
	}
	return CleanMessage(kept.join(u'\n'));
}

} // namespace

bool ContainsTelegramLink(const QString &text) {
	auto iterator = ChannelLinkPattern().globalMatch(text);
	while (iterator.hasNext()) {
		if (IsChannelLink(iterator.next())) {
			return true;
		}
	}
	return ResolveLinkPattern().match(text).hasMatch();
}

QString StripTelegramLinks(const QString &text) {
	return StripLines(text);
}

FilterResult FilterOutgoing(QString &text) {
	if (!EnhancedSettings::Get(EnhancedSettings::Option::AntiAd)) {
		return FilterResult::Allowed;
	} else if (!ContainsTelegramLink(text)) {
		return FilterResult::Allowed;
	} else if (!EnhancedSettings::Get(
			EnhancedSettings::Option::AntiAdWithout)) {
		return FilterResult::Blocked;
	}
	const auto stripped = StripTelegramLinks(text);
	if (stripped.trimmed().isEmpty()) {
		return FilterResult::Blocked;
	}
	text = stripped;
	return FilterResult::Stripped;
}

} // namespace Plugins::AntiAd
