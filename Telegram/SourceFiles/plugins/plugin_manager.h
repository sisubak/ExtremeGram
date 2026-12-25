/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#pragma once

#include "base/basic_types.h"

#include <QtCore/QString>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonObject>
#include <QtCore/QtGlobal>

#include <vector>

class History;
class HistoryItem;
struct FullMsgId;
struct TextWithTags;

namespace Window {
class SessionController;
} // namespace Window

namespace Plugins {

struct PluginInfo {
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
	bool python = false;
	QString error;
};

void Start();
void Finish();
void Reload();
const std::vector<PluginInfo> &List();
bool SetEnabled(const PluginInfo &plugin, bool enabled);
QString Directory();
[[nodiscard]] bool IsPluginDocument(const QString &name, qint64 size);

enum class ComposerResult { Unchanged, Rewritten, Consumed, Blocked };
[[nodiscard]] ComposerResult PrepareComposerMessage(
	not_null<History*> history,
	TextWithTags &message,
	FullMsgId replyId,
	qint64 topicRootId);

bool SendText(const QString &text);
bool SendTextTo(qint64 peerId, const QString &text);
bool SendTextToTopic(
	qint64 peerId,
	qint64 topicRootId,
	const QString &text,
	const QJsonArray &entities = {},
	qint64 replyId = 0);
void NotifyIncoming(not_null<HistoryItem*> item);
bool ContainsTelegramAd(const QString &text);
QString StripTelegramAd(const QString &text);
void ShowToast(const QString &text);
qint64 ActiveChatPeerId();
qint64 ActiveChatTopicRootId();

void ShowManager(not_null<Window::SessionController*> controller, QString path = {});

} // namespace Plugins
