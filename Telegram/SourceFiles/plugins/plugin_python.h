/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>

#include <vector>

class HistoryItem;

namespace Plugins {

struct PluginPythonEvent {
	QString peerId;
	QString messageId;
	QString text;
	QString senderName;
	bool outgoing = false;
	int account = 0;
	QString phase;
};

struct PluginPythonResult {
	QString text;
	QString peerId;
	bool cancelled = false;
	bool handled = false;
};

struct PythonPluginInfo {
	QString id;
	QString name;
	QString version;
	QString author;
	QString description;
	QJsonObject flow;
	QString android;
	QString path;
	bool enabled = true;
	bool loaded = false;
	QString error;
};

PythonPluginInfo by_utf8xbot_82407(const QString &path);
bool PythonAvailable();
QStringList PythonShimModules();
bool PythonStart(const QString &directory);
void PythonFinish();
void PythonReload(const QString &directory);
bool PythonLoadPlugin(
	const QString &id,
	const QString &path,
	const QString &directory,
	QString *error);
void PythonUnloadPlugin(const QString &id);
bool PythonPluginLoaded(const QString &id);
bool PythonSetEnabled(const QString &id, bool enabled);
std::vector<PythonPluginInfo> PythonList();
PluginPythonResult PythonDispatch(
	const QString &event,
	const PluginPythonEvent &data);
void PythonNotifyItem(not_null<HistoryItem*> item);
struct DesktopMenuItem {
	QString label;
	int priority = 0;
	Fn<void()> invoke;
};

std::vector<DesktopMenuItem> by_utf8xbot_86244(HistoryItem *item = nullptr);
QString PythonLastError();

} // namespace Plugins
