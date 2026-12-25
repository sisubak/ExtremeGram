#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::WpmTest {

void Show(QWidget *parent, QJsonObject settings, std::function<bool(QJsonObject)> save);
void Close();

} // namespace Plugins::WpmTest
