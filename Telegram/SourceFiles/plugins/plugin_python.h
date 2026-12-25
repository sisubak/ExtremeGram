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
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QStringList>

#include <utility>
#include <vector>

class History;
class HistoryItem;
class PeerData;
struct FullMsgId;

namespace Data {
class Thread;
} // namespace Data

namespace Plugins {

namespace EditMode {
struct Layout;
} // namespace EditMode

struct PluginPythonEvent {
	QString peerId;
	QString topicRootId;
	QString messageId;
	QString text;
	QString senderName;
	bool outgoing = false;
	int account = 0;
	QString phase;
	QJsonObject participants;
};

struct PluginPythonResult {
	QString text;
	QString peerId;
	QJsonArray entities;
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
[[nodiscard]] const std::vector<std::pair<QString, QString>> &PythonCommandHints();
[[nodiscard]] QString LocalPeerName(not_null<PeerData*> peer);
[[nodiscard]] uint32 LocalNameVersion();
[[nodiscard]] rpl::producer<> LocalNameChanges();
[[nodiscard]] EditMode::Layout ChatButtonLayout();
[[nodiscard]] rpl::producer<> ChatButtonLayoutChanges();
[[nodiscard]] QJsonObject PythonDownloadEtaSettings();
[[nodiscard]] QJsonObject PythonDownloadSettings(const QString &adapter);
[[nodiscard]] bool SavePythonDownloadSettings(const QString &adapter, const QJsonObject &settings);
[[nodiscard]] QJsonObject PythonAutoPlaySettings();
[[nodiscard]] bool SavePythonAutoPlaySettings(const QJsonObject &settings);
[[nodiscard]] bool PythonStopAutoPlay(bool voice, bool separated);
PluginPythonResult PythonDispatch(
	const QString &event,
	const PluginPythonEvent &data);
[[nodiscard]] bool PythonBeforeSend(
		not_null<History*> history,
		QString &text,
		QJsonArray &entities,
		FullMsgId replyId,
		QString topicRootId);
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
