#pragma once

#include <QtCore/QJsonObject>
#include <QtCore/QString>
#include <functional>

class QTextEdit;

namespace Plugins::Flow {

void by_utf8xbot_82401(QTextEdit *editor, std::function<bool()> reduced,
	std::function<void()> changed = {});
void by_utf8xbot_82402(QJsonObject profile, QJsonObject settings);
QString by_utf8xbot_82403();

}
