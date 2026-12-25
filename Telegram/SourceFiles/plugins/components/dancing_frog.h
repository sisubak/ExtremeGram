#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::DancingFrog {

using Save = std::function<bool(QJsonObject)>;
void Attach(QWidget *parent, QJsonObject settings, Save save, int scalePercent, int generation);
void ShowSettings(QWidget *parent);
void Close();

} // namespace Plugins::DancingFrog
