#pragma once

#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QStringView>

#include <memory>

namespace Autistic {

struct ModeCommand {
	QString name;
	QString args;
};

[[nodiscard]] inline ModeCommand ParseModeCommand(QStringView text) {
	text = text.trimmed();
	if (!text.startsWith(u'!')) {
		return {};
	}
	// Keep accepting the old !command@username spelling in pasted text.
	auto end = 1;
	while (end < text.size() && !text[end].isSpace() && text[end] != u'@') {
		++end;
	}
	if (end == 1) {
		return {};
	}
	return {
		text.mid(1, end - 1).toString().toLower(),
		text.mid(end).toString().simplified(),
	};
}

[[nodiscard]] inline bool IsCommandUsername(QStringView value) {
	if (!value.startsWith(u'@') || value.size() < 2 || value.size() > 33) {
		return false;
	}
	for (const auto ch : value.mid(1)) {
		if (!(ch >= u'a' && ch <= u'z') && !(ch >= u'A' && ch <= u'Z')
			&& !(ch >= u'0' && ch <= u'9') && ch != u'_') {
			return false;
		}
	}
	return true;
}

[[nodiscard]] inline QString CompleteCommandMention(
		QStringView text,
		QStringView username,
		quint64 id,
		bool preferId = false) {
	const auto command = ParseModeCommand(text);
	const auto mute = (command.name == QStringLiteral("mute"));
	if ((!mute && command.name != QStringLiteral("ignore")
			&& command.name != QStringLiteral("unignore"))
		|| !command.args.startsWith(u'@')) {
		return {};
	}
	// A lookup may match a display name in any script. The chosen user
	// supplies the actual Telegram username or numeric ID.
	for (const auto ch : QStringView(command.args).mid(1)) {
		if (!ch.isLetterOrNumber() && ch != u'_') {
			return {};
		}
	}
	// A display name or bare number after !mute can be interpreted as a
	// reason or duration for the author of a different, replied-to message.
	if (mute && username.isEmpty()) return QStringLiteral("!mute @");
	const auto target = !mute && (username.isEmpty() || preferId)
		? QString::number(id)
		: (u'@' + username.toString());
	return u'!' + command.name + u' ' + target + u' ';
}

enum class CommandReply {
	None,
	Matched,
	Mismatched,
};

struct IgnoreTarget {
	enum class Kind {
		Invalid,
		List,
		Reply,
		Username,
		UserId,
	};

	Kind kind = Kind::Invalid;
	quint64 userId = 0;
};

[[nodiscard]] inline IgnoreTarget ParseIgnoreTarget(
		QStringView args,
		bool unignore,
		CommandReply reply,
		quint64 maxUserId) {
	using Kind = IgnoreTarget::Kind;
	if (args.isEmpty()) {
		return { (reply == CommandReply::Matched)
			? Kind::Reply
			: (!unignore && reply == CommandReply::None)
			? Kind::List
			: Kind::Invalid };
	} else if (IsCommandUsername(args)) {
		return { Kind::Username };
	}
	for (const auto ch : args) {
		if (ch < u'0' || ch > u'9') {
			return {};
		}
	}
	const auto id = args.toULongLong();
	return (id && id <= maxUserId)
		? IgnoreTarget{ Kind::UserId, id }
		: IgnoreTarget{};
}

[[nodiscard]] inline bool UpdateIgnoredIds(
		QStringList &ids,
		const QString &id,
		bool ignored) {
	if (!ignored) {
		return ids.removeAll(id) != 0;
	} else if (ids.contains(id)) {
		return false;
	}
	ids.push_back(id);
	return true;
}

class IgnoreCommandOrder {
public:
	[[nodiscard]] auto start() {
		auto batch = _pending.lock();
		if (!batch) {
			batch = std::make_shared<Batch>();
			_pending = batch;
		}
		return [batch, order = ++batch->next](quint64 id) {
			auto &latest = batch->latest[id];
			if (latest >= order) {
				return false;
			}
			latest = order;
			return true;
		};
	}

private:
	struct Batch {
		quint64 next = 0;
		QHash<quint64, quint64> latest;
	};
	std::weak_ptr<Batch> _pending;
};

class IgnoredIndex {
public:
	[[nodiscard]] bool contains(const QByteArray &saved, quint64 id) {
		if (_saved != saved) {
			_saved = saved;
			_ids.clear();
			for (const auto &part : saved.split(',')) {
				auto ok = false;
				const auto value = part.toULongLong(&ok);
				if (ok && value) {
					_ids.insert(value);
				}
			}
		}
		return _ids.contains(id);
	}

private:
	QByteArray _saved;
	QSet<quint64> _ids;
};

}
