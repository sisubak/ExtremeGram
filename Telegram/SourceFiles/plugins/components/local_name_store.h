#pragma once

#include <QtCore/QJsonObject>
#include <optional>

namespace Plugins::LocalName {

// Keep the full account (including the test DC) and typed peer IDs out of
// JSON numbers. Chat and user IDs can have the same bare integer value.
inline QString Key(quint64 account, quint64 peer) {
	return QString::number(account) + QLatin1Char('/') + QString::number(peer);
}

inline QJsonObject Names(const QJsonObject &settings) {
	return settings.value(QStringLiteral("desktop_names")).toObject();
}

inline std::optional<QJsonObject> WithAlias(
		QJsonObject settings,
		const QString &key,
		const QString &alias) {
	const auto field = QStringLiteral("desktop_names");
	if (settings.contains(field) && !settings.value(field).isObject()) {
		return std::nullopt;
	}
	auto names = Names(settings);
	if (alias.isEmpty()) {
		names.remove(key);
	} else {
		names.insert(key, alias);
	}
	if (names.isEmpty()) {
		settings.remove(field);
	} else {
		settings.insert(field, names);
	}
	return settings;
}

} // namespace Plugins::LocalName
