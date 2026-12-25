/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"
#include <rpl/producer.h>

#include <QtCore/QString>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>

#include <vector>

class History;
class HistoryItem;

namespace Data {
class Thread;
} // namespace Data

namespace Plugins {

struct PluginPythonEvent {
	QString peerId;
	QString topicRootId;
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
	QString adapter;
	QString android;
	QString path;
	QString digest;
	bool enabled = false;
	bool loaded = false;
	QString error;
};

PythonPluginInfo InspectPythonPlugin(const QString &path, const QByteArray &source);
bool PythonAvailable();
QStringList PythonShimModules();
bool PythonStart(const QString &directory);
void PythonFinish();
void PythonReload(const QString &directory);
[[nodiscard]] bool ForgetMissingPythonPlugin(const QString &id);
bool PythonSetEnabled(const QString &id, bool enabled);
std::vector<PythonPluginInfo> PythonList();
PluginPythonResult PythonDispatch(
	const QString &event,
	const PluginPythonEvent &data);
[[nodiscard]] bool PythonBeforeSend(
		not_null<History*> history,
		QString &text,
		QString topicRootId = {});
void PythonChatOpened(not_null<Data::Thread*> thread);

enum class ThreadMenu { Chat, Profile };
struct DesktopMenuItem {
	QString label;
	int priority = 0;
	Fn<void()> invoke;
};

std::vector<DesktopMenuItem> by_utf8xbot_86244(
	HistoryItem *item = nullptr,
	Data::Thread *chat = nullptr,
	ThreadMenu location = ThreadMenu::Chat);
void ShowPythonAdapter(const QString &id);
[[nodiscard]] QJsonObject PythonSettings(const QString &id, const QJsonObject &request);
[[nodiscard]] rpl::producer<bool> PythonSettingsChanges(const QString &id);
QString PythonLastError();

} // namespace Plugins
