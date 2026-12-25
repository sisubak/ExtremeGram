#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::Clicker {

using Invoke = std::function<QJsonObject(QString, QJsonObject)>;

void Show(QWidget *parent, Invoke invoke);
void Close();

} // namespace Plugins::Clicker
