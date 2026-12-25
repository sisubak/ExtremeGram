#pragma once

#include <QtCore/QString>
#include <functional>

class QWidget;

namespace Plugins::LocalName {

using Save = std::function<bool(QString)>;

[[nodiscard]] QString Clean(QString value);
void Show(QWidget *parent, QString originalName, QString alias, Save save);
void Close();

} // namespace Plugins::LocalName
