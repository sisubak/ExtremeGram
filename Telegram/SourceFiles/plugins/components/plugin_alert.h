#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::Alert {

// The parent owns the alert. Closing it reports -4 and schedules deletion.
QWidget *Show(
	QWidget *parent,
	const QString &pluginId,
	const QJsonObject &options,
	std::function<void(int)> done);

} // namespace Plugins::Alert
