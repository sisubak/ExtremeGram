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

constexpr auto kMaxMessageLength = 4096;

const QRegularExpression &ChannelLinkPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![\p{L}\p{N}_.\-/])(?:https?://)?(?:www\.)?(?:t\.me|telegram\.me|telegram\.dog)/([\p{L}\p{N}_+/?=&%.#.\-]+))"_q,
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QRegularExpression &TgLinkPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![\p{L}\p{N}_.\-/])tg://([^\s<>"']*[^\s<>"'()\[\]{}.,;:!?]))"_q,
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

QString AdWords() {
	return uR"(реклама|спонсор[\p{L}]*|промо(?![\p{L}\p{N}])|подпис[\p{L}]*|подпиш[\p{L}]*|перейти|переход(?:ите|и|а|у|ом|е|ы|ов|ам|ами|ах)?(?![\p{L}])|вступай(?:те)?(?![\p{L}])|читай(?:те)?(?![\p{L}])|смотри(?:те)?(?![\p{L}])|ссылк[\p{L}]*|links?(?![\p{L}])|below(?![\p{L}])|subscribe[\p{L}]*|join[\p{L}]*|advertisement|sponsored|promo[\p{L}]*|channel[\p{L}]*)"_q;
}

QString AdConnectors() {
	return uR"(наш(?:а|и|е|его|ей|их|им|ими|ему|ем)?(?![\p{L}])|канал(?:а|у|ом|е|ы|ов|ам|ами|ах)?(?![\p{L}])|телеграм(?:а|у|ом|е|ы|ов|ам|ами|ах)?(?![\p{L}])|чат(?:а|у|ом|е|ы|ов|ам|ами|ах)?(?![\p{L}])|на(?![\p{L}])|в(?![\p{L}])|и(?![\p{L}])|всех(?![\p{L}])|the(?![\p{L}])|our(?![\p{L}])|my(?![\p{L}])|тут(?![\p{L}])|здесь(?![\p{L}])|here(?![\p{L}]))"_q;
}

QString AdUnit() {
	return AdWords() + u"|"_q + AdConnectors();
}

const QRegularExpression &AdWordPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![\p{L}\p{N}])(?:%1)(?![\p{L}\p{N}]))"_q.arg(AdWords()),
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QRegularExpression &AdUnitRunPattern() {
	static const auto result = QRegularExpression(
		uR"((?<![\p{L}\p{N}])(?:%1)(?:[\s\p{P}\p{S}]+(?:%1))*(?![\p{L}\p{N}]))"_q.arg(AdUnit()),
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QRegularExpression &AdLinePattern() {
	static const auto result = QRegularExpression(
		uR"(^[\p{P}\p{S}\p{M}\p{Cf}\s]*(?:%1(?:[\s\p{P}\p{S}]+%1)*)[\p{P}\p{S}\p{M}\p{Cf}\s]*$)"_q.arg(AdUnit()),
		QRegularExpression::CaseInsensitiveOption
			| QRegularExpression::UseUnicodePropertiesOption);
	return result;
}

const QSet<QString> &ReservedPaths() {
	static const auto result = QSet<QString>{
		u"addstickers"_q,
		u"addemoji"_q,
		u"addtheme"_q,
		u"addlist"_q,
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
		u"confirmphone"_q,
		u"c"_q,
	};
	return result;
}

const QSet<QString> &TgServiceActions() {
	static const auto result = QSet<QString>{
		u"setlanguage"_q,
		u"proxy"_q,
		u"socks"_q,
		u"share"_q,
		u"msg_url"_q,
		u"privatepost"_q,
		u"contact"_q,
		u"boost"_q,
		u"invoice"_q,
		u"wallet"_q,
		u"login"_q,
		u"iv"_q,
	};
	return result;
}

QString FirstSegment(QString path) {
	path = path.section(u'?', 0, 0).section(u'#', 0, 0);
	auto segment = path.section(u'/', 0, 0).toLower();
	if (segment == u"s"_q || segment == u"m"_q) {
		segment = path.section(u'/', 1, 1).toLower();
	}
	while (!segment.isEmpty() && !segment.back().isLetterOrNumber()) {
		segment.chop(1);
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

bool IsAdTgLink(const QRegularExpressionMatch &match) {
	auto action = match.captured(1);
	action = action.section(u'?', 0, 0).section(u'#', 0, 0);
	action = action.section(u'/', 0, 0).toLower();
	return !action.isEmpty() && !TgServiceActions().contains(action);
}

bool IsDecoration(QChar ch) {
	if (ch.isSpace()) {
		return true;
	}
	switch (ch.category()) {
	case QChar::Punctuation_Dash:
	case QChar::Punctuation_Open:
	case QChar::Punctuation_Close:
	case QChar::Punctuation_InitialQuote:
	case QChar::Punctuation_FinalQuote:
	case QChar::Punctuation_Other:
	case QChar::Punctuation_Connector:
	case QChar::Symbol_Math:
	case QChar::Symbol_Currency:
	case QChar::Symbol_Modifier:
	case QChar::Symbol_Other:
	case QChar::Mark_NonSpacing:
	case QChar::Mark_SpacingCombining:
	case QChar::Mark_Enclosing:
	case QChar::Other_Format:
		return true;
	default:
		return false;
	}
}

QString TrimDecorations(QString text) {
	auto begin = 0;
	auto end = int(text.size());
	while (begin < end && IsDecoration(text.at(begin))) {
		++begin;
	}
	while (end > begin && IsDecoration(text.at(end - 1))) {
		--end;
	}
	return text.mid(begin, end - begin);
}

bool HasLetterOrNumber(const QString &text) {
	for (const auto ch : text) {
		if (ch.isLetterOrNumber()) {
			return true;
		}
	}
	return false;
}

QString CleanRemainder(QString text) {
	static const auto spaces = QRegularExpression(uR"([ \t]{2,})"_q);
	static const auto edges = QRegularExpression(
		uR"(^[\p{P}\p{S}\s]+|[\p{P}\p{S}\s]+$)"_q,
		QRegularExpression::UseUnicodePropertiesOption);
	text.replace(spaces, u" "_q);
	text.remove(edges);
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
	auto tgIterator = TgLinkPattern().globalMatch(line);
	while (tgIterator.hasNext()) {
		const auto match = tgIterator.next();
		if (IsAdTgLink(match)) {
			matches.push_back(match);
		}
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

QString StripAdPhrases(QString text) {
	while (true) {
		auto removed = false;
		auto iterator = AdUnitRunPattern().globalMatch(text);
		while (iterator.hasNext()) {
			const auto match = iterator.next();
			if (!AdWordPattern().match(match.captured()).hasMatch()) {
				continue;
			}
			text.remove(match.capturedStart(), match.capturedLength());
			removed = true;
			break;
		}
		if (!removed) {
			return text;
		}
	}
}

QString NormalizeLineEndings(QString text) {
	text.replace(u"\r\n"_q, u"\n"_q);
	text.replace(u'\r', u'\n');
	text.replace(u'\u2028', u'\n');
	text.replace(u'\u2029', u'\n');
	return text;
}

QString StripLine(const QString &line) {
	if (line.size() > kMaxMessageLength) {
		return line;
	}
	auto result = line;
	auto removed = false;
	result = RemoveLinks(result, &removed);
	if (!removed) {
		return result;
	}
	result = CleanRemainder(result);
	if (!HasLetterOrNumber(result)) {
		return QString();
	}
	const auto trimmed = TrimDecorations(result);
	if (trimmed.isEmpty() || AdLinePattern().match(trimmed).hasMatch()) {
		return QString();
	}
	result = CleanRemainder(StripAdPhrases(result));
	return HasLetterOrNumber(result) ? result : QString();
}

QString TrimBlankLines(QStringList lines) {
	while (!lines.isEmpty() && lines.front().trimmed().isEmpty()) {
		lines.pop_front();
	}
	while (!lines.isEmpty() && lines.back().trimmed().isEmpty()) {
		lines.pop_back();
	}
	return lines.join(u'\n');
}

QString StripLines(const QString &text) {
	auto lines = NormalizeLineEndings(text).split(u'\n');
	auto kept = QStringList();
	for (auto line : lines) {
		auto result = StripLine(line);
		if (result.isEmpty() && !line.isEmpty()) {
			continue;
		}
		kept.push_back(result);
	}
	auto result = kept.join(u'\n');
	return (text.size() > kMaxMessageLength)
		? TrimBlankLines(result.split(u'\n'))
		: CleanMessage(result);
}

} // namespace

bool ContainsTelegramLink(const QString &text) {
	const auto part = text.left(kMaxMessageLength);
	auto iterator = ChannelLinkPattern().globalMatch(part);
	while (iterator.hasNext()) {
		if (IsChannelLink(iterator.next())) {
			return true;
		}
	}
	auto tgIterator = TgLinkPattern().globalMatch(part);
	while (tgIterator.hasNext()) {
		if (IsAdTgLink(tgIterator.next())) {
			return true;
		}
	}
	return false;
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
	if (stripped.trimmed().isEmpty() || stripped == text) {
		return FilterResult::Blocked;
	}
	text = stripped;
	return FilterResult::Stripped;
}

} // namespace Plugins::AntiAd
