#pragma once

// Included in the same scope as type_flow_settings.h. Keep the format usable
// by the standalone Qt tests, without depending on the settings widgets.
namespace FlowPresets {

inline constexpr auto kCount = 5;
inline constexpr auto kNameLimit = 28;
inline constexpr auto kTextLimit = 80;

inline QStringList Icons() {
	return {
		QStringLiteral("★"), QStringLiteral("✦"), QStringLiteral("✨"), QStringLiteral("❄️"),
		QStringLiteral("🔥"), QStringLiteral("💜"), QStringLiteral("⚡"), QStringLiteral("🌙"),
		QStringLiteral("🌸"), QStringLiteral("💎"), QStringLiteral("🎮"), QStringLiteral("🎵"),
		QStringLiteral("🖤"), QStringLiteral("🌈"), QStringLiteral("🚀"), QStringLiteral("🍀"),
	};
}

inline QString Limited(QString text, int limit) {
	text.truncate(limit);
	if (!text.isEmpty() && text.at(text.size() - 1).isHighSurrogate()) text.chop(1);
	return text;
}

inline QString DefaultName(int index) {
	return QStringLiteral("Мой стиль #%1").arg(index + 1);
}

inline QString CursorColor(QString value) {
	value = value.trimmed();
	if (value.size() == 3 || value.size() == 6 || value.size() == 8) {
		const auto prefixed = QChar(u'#') + value;
		if (QColor(prefixed).isValid()) return prefixed;
	}
	return value;
}

inline QJsonObject CustomSelection(const QString &key, const QString &text) {
	if (text.trimmed().isEmpty()) return {};
	if (key == QStringLiteral("particle_custom_symbols")) {
		return { { QStringLiteral("particle_type"), 8 } };
	} else if (key == QStringLiteral("cursor_custom_hex")) {
		return { { QStringLiteral("cursor_color"), 10 } };
	} else if (key == QStringLiteral("hint_custom_text")) {
		return {
			{ QStringLiteral("hint_preset"), 0 },
			{ QStringLiteral("hint_enabled"), true },
		};
	}
	return {};
}

// Only the plugin's style options belong in a snapshot. In particular, never
// capture the preset library itself, or apply unrelated plugin settings.
inline QJsonObject Snapshot(const QJsonObject &source) {
	auto data = QJsonObject();
	const auto toggle = [&](const char *key, bool fallback) {
		const auto name = QString::fromLatin1(key);
		data.insert(name, source.value(name).toBool(fallback));
	};
	const auto option = [&](const char *key, int fallback, int high, int low = 0) {
		const auto name = QString::fromLatin1(key);
		data.insert(name, std::clamp(source.value(name).toInt(fallback), low, high));
	};
	const auto text = [&](const char *key, QString fallback) {
		const auto name = QString::fromLatin1(key);
		data.insert(name, Limited(source.value(name).toString(fallback), kTextLimit));
	};
	toggle("type_enabled", true);
	option("type_style", 1, 11);
	option("type_speed", 3, 6);
	toggle("particles_enabled", false);
	option("particle_type", 2, 8);
	text("particle_custom_symbols", QStringLiteral("✦ ★ ❄ ♥"));
	option("particle_trigger", 1, 2);
	option("particle_move", 0, 3);
	option("particle_count", 1, 5, 1);
	option("particle_color", 0, 2);
	toggle("delete_enabled", true);
	option("delete_style", 0, 5);
	toggle("cursor_enabled", true);
	option("cursor_style", 0, 9);
	option("cursor_color", 0, 10);
	const auto color = QStringLiteral("cursor_custom_hex");
	const auto hex = CursorColor(source.value(color).toString(QStringLiteral("#00E5FF")));
	data.insert(color, (hex.isEmpty() || (hex.size() <= kTextLimit && QColor(hex).isValid()))
		? hex : QStringLiteral("#00E5FF"));
	toggle("cursor_trail", true);
	toggle("cursor_blink", true);
	toggle("hint_enabled", false);
	option("hint_preset", 1, 7);
	text("hint_custom_text", QStringLiteral("Напиши что-нибудь ✨"));
	return data;
}

inline QJsonObject Entry(int index, QString name, QString icon, const QJsonObject &settings) {
	name = Limited(name.simplified(), kNameLimit);
	return {
		{ QStringLiteral("name"), name.isEmpty() ? DefaultName(index) : name },
		{ QStringLiteral("icon"), Icons().contains(icon) ? icon : QStringLiteral("★") },
		{ QStringLiteral("data"), Snapshot(settings) },
	};
}

inline QJsonArray Read(const QJsonObject &settings) {
	const auto bytes = settings.value(QStringLiteral("user_presets_v1_json")).toString().toUtf8();
	const auto raw = QJsonDocument::fromJson(bytes).array();
	auto result = QJsonArray();
	for (auto i = 0; i != kCount; ++i) {
		const auto entry = (i < raw.size()) ? raw.at(i).toObject() : QJsonObject();
		const auto data = entry.value(QStringLiteral("data"));
		if (data.isObject()) {
			result.append(Entry(i, entry.value(QStringLiteral("name")).toString(),
				entry.value(QStringLiteral("icon")).toString(), data.toObject()));
		} else {
			result.append(QJsonValue::Null);
		}
	}
	return result;
}

inline void Write(QJsonObject &settings, const QJsonArray &presets) {
	settings.insert(QStringLiteral("user_presets_v1_json"),
		QString::fromUtf8(QJsonDocument(presets).toJson(QJsonDocument::Compact)));
}

} // namespace FlowPresets
