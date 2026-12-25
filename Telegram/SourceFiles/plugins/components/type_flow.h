#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <functional>

class QTextEdit;

namespace Plugins::Flow {

enum class StyleMix { All, Particles, Cursor };

[[nodiscard]] QJsonObject RandomStyles(const QJsonObject &current, StyleMix mix);
void by_utf8xbot_82401(QTextEdit *editor, std::function<bool()> reduced,
	std::function<void()> changed = {});
void by_utf8xbot_82402(QJsonObject profile, QJsonObject settings);
QString by_utf8xbot_82403();
[[nodiscard]] QStringList HintPresets();

}
