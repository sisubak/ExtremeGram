#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::Chess {

// Calls into the approved module always run on the GUI thread.
using Invoke = std::function<QJsonObject(QString, QJsonObject)>;

void Show(QWidget *parent, Invoke invoke);
void Close();

} // namespace Plugins::Chess
