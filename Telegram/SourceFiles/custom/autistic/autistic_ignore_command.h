#pragma once

#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QStringList>
#include <QtCore/QStringView>

#include <memory>

namespace Autistic {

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
	} else if (args.startsWith(u'@') && !args.contains(u' ')) {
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
