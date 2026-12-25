#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QSet>
#include <QtCore/QStringList>

namespace Plugins::CommandHints {
namespace Details {

inline constexpr auto kMaxCommands = 128;
inline constexpr auto kMaxName = 48;

[[nodiscard]] inline bool IsCommand(const QString &command) {
	if (command.size() < 2 || command.size() > kMaxName + 1
			|| !command.startsWith(QChar(u'.'))) {
		return false;
	}
	for (auto i = 1; i != command.size(); ++i) {
		const auto ch = command.at(i);
		if (!ch.isLetterOrNumber() && ch != QChar(u'_')) return false;
	}
	return true;
}

[[nodiscard]] inline bool IsExtension(const QString &command) {
	static const auto extensions = [] {
		const auto list = QStringLiteral(
			".7z .aac .apk .avi .bak .bin .bmp .css .csv .dat .db .dex .dll "
			".exe .flac .gif .gz .html .ico .ini .jar .jpeg .jpg .js .json "
			".log .m4a .md .mkv .mov .mp3 .mp4 .ogg .opus .part .pdf .plugin "
			".png .py .pyc .rar .so .sqlite .svg .tgs .tmp .ttf .txt .wav "
			".webm .webp .xml .yaml .yml .zip").split(QChar(u' '));
		return QSet<QString>(list.cbegin(), list.cend());
	}();
	return extensions.contains(command);
}

[[nodiscard]] inline QStringList Sorted(const QSet<QString> &commands) {
	auto result = QStringList(commands.values());
	result.sort();
	return result;
}

// A trailing space is part of the argument separator in msg.startswith(".m ").
[[nodiscard]] inline bool IsStartsWithArgument(const char *begin, const char *end) {
	const auto skipSpace = [&] {
		while (end != begin && (end[-1] == ' ' || end[-1] == '\t'
				|| end[-1] == '\r' || end[-1] == '\n')) {
			--end;
		}
	};
	skipSpace();
	if (end == begin || *--end != '(') return false;
	skipSpace();
	return QByteArray::fromRawData(begin, int(end - begin)).endsWith(".startswith");
}

} // namespace Details

// Match complete quoted command names in the approved Python source. Skip
// comments and whole string bodies so examples in help or embedded HTML
// never become hints. No Python execution or filesystem access is needed.
[[nodiscard]] inline QStringList FromSource(const QByteArray &source) {
	if (source.size() > 4 * 1024 * 1024) return {};
	auto commands = QSet<QString>();
	auto cursor = source.constData();
	const auto end = cursor + source.size();
	while (cursor != end && commands.size() < Details::kMaxCommands) {
		const auto quote = *cursor++;
		if (quote == '#') {
			while (cursor != end && *cursor != '\n' && *cursor != '\r') ++cursor;
			continue;
		}
		if (quote != '\'' && quote != '"') continue;
		const auto triple = end - cursor >= 2 && cursor[0] == quote && cursor[1] == quote;
		if (triple) cursor += 2;
		const auto start = cursor;
		while (cursor != end) {
			const auto ch = *cursor++;
			if (ch == '\\') {
				if (cursor != end) ++cursor;
			} else if (ch == quote) {
				if (triple) {
					if (end - cursor < 2 || cursor[0] != quote || cursor[1] != quote) continue;
					cursor += 2;
				} else if (*start == '.' && cursor - start <= 3 * Details::kMaxName + 3) {
					auto command = QString::fromUtf8(start, int(cursor - start - 1)).toLower();
					if (command.endsWith(QChar(u' '))
							&& Details::IsStartsWithArgument(source.constData(), start - 1)) {
						command.chop(1);
					}
					if (Details::IsCommand(command) && !Details::IsExtension(command)) {
						commands.insert(command);
					}
				}
				break;
			} else if (!triple && (ch == '\n' || ch == '\r')) {
				break;
			}
		}
	}
	return Details::Sorted(commands);
}

[[nodiscard]] inline QStringList RolePlay(const QJsonObject &settings) {
	// RP stores a JSON string mapping bare trigger names to private templates.
	const auto json = settings.value(QStringLiteral("rp_commands")).toString();
	if (json.isEmpty() || json.size() > 1024 * 1024) return {};
	const auto entries = QJsonDocument::fromJson(json.toUtf8()).object();
	auto commands = QSet<QString>();
	for (auto i = entries.constBegin(); i != entries.constEnd(); ++i) {
		if (!i.value().isString()) continue;
		const auto command = QChar(u'.') + i.key().toLower();
		if (Details::IsCommand(command)) commands.insert(command);
		if (commands.size() == Details::kMaxCommands) break;
	}
	return Details::Sorted(commands);
}

} // namespace Plugins::CommandHints
