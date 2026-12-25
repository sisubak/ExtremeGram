#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::Cubes {

using Save = std::function<bool(QJsonObject)>;

void Show(
	QWidget *parent,
	bool reducedMotion = false,
	const QJsonObject &settings = {},
	Save save = {});
void Close();

} // namespace Plugins::Cubes
