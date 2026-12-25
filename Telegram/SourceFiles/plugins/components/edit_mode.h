#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::EditMode {

void Show(QWidget *parent, QJsonObject settings, std::function<bool(QJsonObject)> save);
void Close();

} // namespace Plugins::EditMode
