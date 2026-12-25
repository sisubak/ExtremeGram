#pragma once

#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <array>

namespace Plugins::EditMode {

// Numeric values also identify buttons in the desktop settings file.
enum class Action { Search = 0, Call = 1, Recent = 2, Admins = 3, Info = 4 };

inline constexpr auto kDefaultOrder = std::array{
	Action::Search, Action::Call, Action::Recent, Action::Admins, Action::Info,
};

struct Layout {
	std::array<Action, kDefaultOrder.size()> order = kDefaultOrder;
	std::array<bool, kDefaultOrder.size()> hidden = {};

	[[nodiscard]] bool allows(Action action) const {
		return !hidden[int(action)];
	}

	bool operator==(const Layout &) const = default;
};

[[nodiscard]] inline Layout Read(const QJsonObject &settings) {
	const auto list = settings.value(QStringLiteral("desktop_chat_buttons")).toArray();
	if (list.size() != int(kDefaultOrder.size())) return {};
	auto result = Layout();
	auto seen = std::array<bool, kDefaultOrder.size()>();
	for (auto i = 0; i < list.size(); ++i) {
		const auto item = list.at(i).toObject();
		const auto id = item.value(QStringLiteral("action")).toInt(-1);
		const auto hidden = item.value(QStringLiteral("hidden"));
		if (id < 0 || id >= int(seen.size()) || seen[id] || !hidden.isBool()) {
			return {};
		}
		seen[id] = true;
		result.order[i] = Action(id);
		result.hidden[id] = hidden.toBool();
	}
	return result;
}

[[nodiscard]] inline QJsonObject Write(QJsonObject settings, const Layout &layout) {
	const auto key = QStringLiteral("desktop_chat_buttons");
	if (layout == Layout()) {
		settings.remove(key);
	} else {
		auto list = QJsonArray();
		for (const auto action : layout.order) {
			list.push_back(QJsonObject{
				{ QStringLiteral("action"), int(action) },
				{ QStringLiteral("hidden"), !layout.allows(action) },
			});
		}
		settings.insert(key, list);
	}
	return settings;
}

} // namespace Plugins::EditMode
