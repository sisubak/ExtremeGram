#pragma once

#include <QtCore/QJsonObject>
#include <functional>

class QWidget;

namespace Plugins::CornerPet {

// Return false to keep the previous settings and revert the edited control.
using Save = std::function<bool(QJsonObject)>;

// Scale is Telegram's interface percentage. Qt already handles the screen DPR.
// The plugin generation identifies the owner when moving between windows.
void Attach(
	QWidget *parent,
	QJsonObject settings,
	Save save,
	int scalePercent = 100,
	int generation = 0);
void ShowSettings(QWidget *parent);
void React(const QString &text, bool outgoing = false);
void Close();

} // namespace Plugins::CornerPet
