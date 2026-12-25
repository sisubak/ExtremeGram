/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_manager.h"
#include "plugins/components/plugin_files.h"
#include "plugins/components/type_flow.h"
#include "mainwindow.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "data/data_chat_participant_status.h"
#include "data/data_thread.h"
#include "data/data_user.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "plugins/plugin_anti_ad.h"
#include "plugins/plugin_api.h"
#include "plugins/plugin_python.h"
#include "settings.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/fields/input_field.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLibrary>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtCore/QThread>

#include <algorithm>
#include <cstring>
#include <memory>

namespace Plugins {
namespace {

struct LoadedPlugin {
	QTemporaryDir stage{ Directory() + u"/.loaded-XXXXXX"_q };
	QLibrary library;
	QString id;
	QString settingsPath;
	QJsonObject settings;
	QByteArray idUtf8;
	QByteArray directoryUtf8;
	EGHostApi api = {};
	EGPluginInitFunction init = nullptr;
	EGPluginFinishFunction finish = nullptr;
	EGPluginEventFunction event = nullptr;
	bool initialized = false;
};

std::vector<PluginInfo> gPlugins;
std::vector<std::unique_ptr<LoadedPlugin>> gLoaded;
bool gStarted = false;

QString SettingsDirectory() {
	return Directory() + u"/settings"_q;
}

QString StateFilePath() {
	return cWorkingDir() + u"tdata/native_plugins.json"_q;
}

QString SanitizeId(const QString &id) {
	static const auto pattern = QRegularExpression(u"[^A-Za-z0-9._-]"_q);
	auto result = id;
	result.replace(pattern, u"_"_q);
	return result.isEmpty() ? u"plugin"_q : result;
}

QString SettingsPath(const QString &id) {
	return SettingsDirectory() + u"/"_q + SanitizeId(id) + u".json"_q;
}

QString CopyString(const char *value) {
	return value ? QString::fromUtf8(value) : QString();
}

bool OnMainThread() {
	const auto application = QCoreApplication::instance();
	return application && QThread::currentThread() == application->thread();
}

void SavePluginSetting(LoadedPlugin &plugin, QString key, QJsonValue value) {
	if (plugin.settings.value(key) == value) return;
	auto settings = plugin.settings;
	settings.insert(key, value);
	if (Files::SaveSettingsIfUnchanged(plugin.settingsPath, plugin.settings, settings)) {
		plugin.settings = std::move(settings);
	} else {
		LOG(("Plugins: could not save settings for %1").arg(plugin.id));
	}
}

Window::SessionController *ActiveController() {
	if (!OnMainThread() || Core::App().passcodeLocked() || Core::App().screenIsLocked()) {
		return nullptr;
	}
	const auto window = Core::App().activeWindow();
	return window ? window->sessionController() : nullptr;
}

void FireEvent(
		uint32_t type,
		qint64 peerId,
		qint64 messageId,
		const QString &text,
		const QString &senderName) {
	static auto firing = false;
	if (firing || gLoaded.empty()) {
		return;
	}
	firing = true;
	const auto resetFiring = gsl::finally([&] { firing = false; });
	const auto textUtf8 = text.toUtf8();
	const auto senderUtf8 = senderName.toUtf8();
	const auto event = EGPluginEvent{
		.type = type,
		.peer_id = peerId,
		.message_id = messageId,
		.text = textUtf8.constData(),
		.sender_name = senderUtf8.constData(),
	};
	auto handlers = std::vector<EGPluginEventFunction>();
	handlers.reserve(gLoaded.size());
	for (const auto &plugin : gLoaded) {
		if (plugin->event) {
			handlers.push_back(plugin->event);
		}
	}
	for (const auto handler : handlers) {
		handler(&event);
	}
}

int32_t CopyToBuffer(
		const QString &value,
		char *buffer,
		int32_t bufferSize) {
	const auto utf8 = value.toUtf8();
	const auto needed = int32_t(utf8.size() + 1);
	if (buffer && bufferSize > 0) {
		const auto count = std::min(int32_t(utf8.size()), bufferSize - 1);
		if (count > 0) {
			std::memcpy(buffer, utf8.constData(), size_t(count));
		}
		buffer[count] = 0;
	}
	return needed;
}

LoadedPlugin *HostPlugin(void *user) {
	if (!OnMainThread()) {
		LOG(("Plugin host call from a non-main thread"));
		return nullptr;
	}
	return static_cast<LoadedPlugin*>(user);
}

void HostLog(void *user, int32_t level, const char *message) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return;
	}
	const auto text = CopyString(message);
	LOG(("Plugin %1 [%2]: %3").arg(
		plugin->id,
		QString::number(level),
		text));
}

const char *HostPluginId(void *user) {
	const auto plugin = HostPlugin(user);
	return plugin ? plugin->idUtf8.constData() : "";
}

const char *HostPluginDirectory(void *user) {
	const auto plugin = HostPlugin(user);
	return plugin ? plugin->directoryUtf8.constData() : "";
}

QString HostKey(const char *key) {
	return key ? QString::fromUtf8(key) : QString();
}

int32_t HostSettingsGetBool(void *user, const char *key, int32_t fallback) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return fallback ? 1 : 0;
	}
	return plugin->settings.value(HostKey(key)).toBool(fallback != 0) ? 1 : 0;
}

void HostSettingsSetBool(void *user, const char *key, int32_t value) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return;
	}
	SavePluginSetting(*plugin, HostKey(key), value != 0);
}

int32_t HostSettingsGetInt(void *user, const char *key, int32_t fallback) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return fallback;
	}
	return plugin->settings.value(HostKey(key)).toInt(fallback);
}

void HostSettingsSetInt(void *user, const char *key, int32_t value) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return;
	}
	SavePluginSetting(*plugin, HostKey(key), value);
}

int32_t HostSettingsGetString(
		void *user,
		const char *key,
		const char *fallback,
		char *buffer,
		int32_t bufferSize) {
	const auto plugin = HostPlugin(user);
	const auto value = plugin
		? plugin->settings.value(HostKey(key)).toString(CopyString(fallback))
		: CopyString(fallback);
	return CopyToBuffer(value, buffer, bufferSize);
}

void HostSettingsSetString(void *user, const char *key, const char *value) {
	const auto plugin = HostPlugin(user);
	if (!plugin) {
		return;
	}
	SavePluginSetting(*plugin, HostKey(key), CopyString(value));
}

int32_t HostSendText(void *user, const char *text) {
	return SendText(CopyString(text)) ? 1 : 0;
}

int32_t HostSendTextTo(void *user, int64_t peerId, const char *text) {
	return SendTextTo(peerId, CopyString(text)) ? 1 : 0;
}

int64_t HostActiveChatPeerId(void *user) {
	return ActiveChatPeerId();
}

void HostShowToast(void *user, const char *text) {
	ShowToast(CopyString(text));
}

int32_t HostContainsTelegramLink(void *user, const char *text) {
	return AntiAd::ContainsTelegramLink(CopyString(text)) ? 1 : 0;
}

int32_t HostStripTelegramLinks(
		void *user,
		const char *text,
		char *buffer,
		int32_t bufferSize) {
	return CopyToBuffer(
		AntiAd::StripTelegramLinks(CopyString(text)),
		buffer,
		bufferSize);
}

EGHostApi MakeHostApi(LoadedPlugin *plugin) {
	auto result = EGHostApi{};
	result.struct_size = sizeof(EGHostApi);
	result.user = plugin;
	result.log = &HostLog;
	result.plugin_id = &HostPluginId;
	result.plugin_directory = &HostPluginDirectory;
	result.settings_get_bool = &HostSettingsGetBool;
	result.settings_set_bool = &HostSettingsSetBool;
	result.settings_get_int = &HostSettingsGetInt;
	result.settings_set_int = &HostSettingsSetInt;
	result.settings_get_string = &HostSettingsGetString;
	result.settings_set_string = &HostSettingsSetString;
	result.send_text = &HostSendText;
	result.send_text_to = &HostSendTextTo;
	result.active_chat_peer_id = &HostActiveChatPeerId;
	result.show_toast = &HostShowToast;
	result.contains_telegram_link = &HostContainsTelegramLink;
	result.strip_telegram_links = &HostStripTelegramLinks;
	return result;
}

template <typename Function>
Function ResolveFunction(QLibrary &library, const char *name) {
	return reinterpret_cast<Function>(library.resolve(name));
}

bool ReadLibraryInfo(QLibrary &library, PluginInfo &info) {
	const auto infoFunction = ResolveFunction<EGPluginInfoFunction>(
		library,
		"eg_plugin_info");
	const auto metadata = infoFunction ? infoFunction() : nullptr;
	if (!metadata) {
		info.error = u"eg_plugin_info is missing"_q;
		return false;
	}
	if (metadata->api_version != EG_PLUGIN_API_VERSION) {
		info.error = u"Unsupported plugin API version: %1"_q.arg(
			metadata->api_version);
		return false;
	}
	const auto id = CopyString(metadata->id);
	if (id.isEmpty()) {
		info.error = u"Plugin id is empty"_q;
		return false;
	}
	for (const auto &other : gPlugins) {
		if (other.path != info.path && other.id == id) {
			info.error = tr::lng_extremegram_plugin_duplicate(tr::now);
			return false;
		}
	}
	info.id = id;
	info.name = CopyString(metadata->name);
	info.version = CopyString(metadata->version);
	info.author = CopyString(metadata->author);
	info.description = CopyString(metadata->description);
	return true;
}

void UnloadLibrary(const QString &id) {
	const auto i = std::find_if(gLoaded.begin(), gLoaded.end(), [&](const auto &plugin) {
		return plugin->id == id;
	});
	if (i == gLoaded.end()) {
		return;
	}
	auto plugin = std::move(*i);
	gLoaded.erase(i);
	if (plugin->initialized && plugin->finish) {
		plugin->finish();
	}
	plugin->library.unload();
}

bool LoadLibraryPlugin(PluginInfo &info, const QString &digest) {
	auto loaded = std::make_unique<LoadedPlugin>();
	const auto path = Files::StageLibrary(info.path, digest, loaded->stage);
	if (path.isEmpty()) {
		info.error = tr::lng_extremegram_plugin_changed(tr::now);
		return false;
	}
	loaded->library.setFileName(path);
	if (!loaded->library.load()) {
		info.error = loaded->library.errorString();
		return false;
	}
	if (!ReadLibraryInfo(loaded->library, info)) {
		loaded->library.unload();
		return false;
	}
	loaded->id = info.id;
	loaded->idUtf8 = info.id.toUtf8();
	loaded->directoryUtf8 = Directory().toUtf8();
	loaded->settingsPath = SettingsPath(info.id);
	const auto settings = Files::ReadSettingsChecked(loaded->settingsPath);
	if (!settings) {
		info.error = u"Не удалось прочитать настройки. Проверьте формат JSON и размер файла (до 1 МиБ)."_q;
		loaded->library.unload();
		return false;
	}
	loaded->settings = *settings;
	loaded->init = ResolveFunction<EGPluginInitFunction>(
		loaded->library,
		"eg_plugin_init");
	if (!loaded->init) {
		info.loaded = false;
		info.error = u"eg_plugin_init is missing"_q;
		loaded->library.unload();
		return false;
	}
	loaded->finish = ResolveFunction<EGPluginFinishFunction>(
		loaded->library,
		"eg_plugin_finish");
	loaded->event = ResolveFunction<EGPluginEventFunction>(
		loaded->library,
		"eg_plugin_event");
	loaded->api = MakeHostApi(loaded.get());
	if (loaded->init(&loaded->api) != 0) {
		info.loaded = false;
		info.error = u"eg_plugin_init returned an error"_q;
		loaded->library.unload();
		return false;
	}
	loaded->initialized = true;
	info.digest = digest;
	info.loaded = true;
	info.error.clear();
	gLoaded.push_back(std::move(loaded));
	return true;
}

void Scan() {
	gPlugins.clear();
	if (PythonAvailable()) {
		for (auto &python : PythonList()) {
			auto info = PluginInfo();
			info.id = python.id;
			info.name = python.name;
			info.version = python.version;
			info.author = python.author;
			info.description = python.description;
			info.flow = python.flow;
			info.adapter = python.adapter;
			info.android = python.android;
			info.path = python.path;
			info.digest = python.digest;
			info.enabled = python.enabled;
			info.loaded = python.loaded;
			info.python = true;
			info.error = python.error;
			gPlugins.push_back(std::move(info));
		}
	}
	const auto approved = Files::ReadApprovals(StateFilePath());
	const auto entries = QDir(Directory()).entryInfoList(
		QDir::Files | QDir::Readable | QDir::NoSymLinks,
		QDir::Name);
	for (const auto &entry : entries) {
		if (!QLibrary::isLibrary(entry.fileName())) {
			continue;
		}
		auto info = PluginInfo();
		info.path = entry.absoluteFilePath();
		info.name = entry.fileName();
		const auto digest = approved.value(info.name).toString();
		if (!digest.isEmpty()) {
			info.enabled = LoadLibraryPlugin(info, digest);
		}
		gPlugins.push_back(std::move(info));
	}
}

QString EntityTag(Main::Session &session, const QJsonObject &entity) {
	const auto type = entity.value(u"type"_q).toString();
	if (type == u"bold"_q) return Ui::InputField::kTagBold;
	if (type == u"italic"_q) return Ui::InputField::kTagItalic;
	if (type == u"code"_q) return Ui::InputField::kTagCode;
	if (type == u"underline"_q) return Ui::InputField::kTagUnderline;
	if (type == u"strike"_q) return Ui::InputField::kTagStrikeOut;
	if (type == u"spoiler"_q) return Ui::InputField::kTagSpoiler;
	if (type != u"mention"_q) return {};

	// Resolve mention metadata locally. Scripts only supply a bare user ID.
	const auto id = entity.value(u"user_id"_q).toString().toULongLong();
	if (!id || id > PeerId::kChatTypeMask) return {};
	const auto user = session.data().userLoaded(UserId(id));
	if (!user) return {};
	return u"mention://"_q + TextUtilities::MentionNameDataFromFields({
		.selfId = session.userId().bare,
		.userId = peerToUser(user->id).bare,
		.accessHash = user->accessHash(),
	});
}

void ApplyEntities(
		Main::Session &session,
		TextWithTags &message,
		const QJsonArray &entities) {
	message.tags.clear();
	const auto &text = message.text;
	const auto splitsPair = [&](int at) {
		return (at < text.size()) && text.at(at).isLowSurrogate();
	};
	auto end = 0;
	for (const auto &value : entities) {
		const auto entity = value.toObject();
		const auto start = entity.value(u"offset"_q).toInt(-1);
		const auto length = entity.value(u"length"_q).toInt();
		if (start < end || length <= 0 || start > text.size()
			|| length > text.size() - start || splitsPair(start)
			|| splitsPair(start + length)) {
			continue;
		}
		const auto tag = EntityTag(session, entity);
		if (tag.isEmpty()) continue;
		message.tags.push_back({ start, length, tag });
		end = start + length;
	}
}

bool SendFiltered(
		not_null<Window::SessionController*> controller,
		not_null<Data::Thread*> thread,
		const QString &text,
		bool notify,
		QJsonArray entities = {},
		FullMsgId replyId = {},
		MsgId discussionRoot = {}) {
	if (text.trimmed().isEmpty()) {
		return false;
	}
	auto filtered = text;
	if (!PythonBeforeSend(
			thread->owningHistory(),
			filtered,
			entities,
			replyId,
			QString::number(qint64((discussionRoot ? discussionRoot : thread->topicRootId()).bare)))
		|| filtered.trimmed().isEmpty()) {
		return false;
	}
	if (!Data::CanSendTexts(thread)) {
		return false;
	}
	const auto result = AntiAd::FilterOutgoing(filtered);
	if (result == AntiAd::FilterResult::Blocked
		|| filtered.trimmed().isEmpty()) {
		controller->showToast(tr::lng_extremegram_anti_ad_blocked(tr::now));
		return false;
	}
	auto message = Api::MessageToSend(Api::SendAction(thread));
	message.textWithTags = TextWithTags{ filtered, {} };
	if (result == AntiAd::FilterResult::Allowed && !entities.isEmpty()) {
		ApplyEntities(controller->session(), message.textWithTags, entities);
	}
	if (discussionRoot) {
		message.action.replyTo.topicRootId = discussionRoot;
		message.action.replyTo.messageId = FullMsgId(thread->owningHistory()->peer->id, discussionRoot);
	}
	if (replyId) {
		message.action.replyTo.messageId = replyId;
	}
	message.action.clearDraft = false;
	message.action.pluginSend = true;
	const auto peerId = qint64(thread->owningHistory()->peer->id.value);
	const auto localId = controller->session().data().nextLocalMessageId();
	controller->session().api().sendMessage(
		std::move(message),
		localId,
		notify
			? Fn<void(bool)>([=](bool sent) {
				if (sent) {
					FireEvent(
						EGPluginEventMessageSent,
						peerId,
						qint64(localId.bare),
						filtered,
						QString());
				}
			})
			: Fn<void(bool)>());
	return true;
}

} // namespace

QString Directory() {
	return cWorkingDir() + u"tdata/plugins"_q;
}

bool IsPluginDocument(const QString &name, qint64 size) {
	return size > 0 && size <= Files::kMaxSourceBytes && Files::IsSourceFile(name);
}

void Start() {
	if (gStarted) {
		return;
	}
	gStarted = true;
	QDir().mkpath(Directory());
	QDir().mkpath(SettingsDirectory());
	if (PythonAvailable() && !Files::SourceEntries(Directory()).isEmpty()) {
		PythonStart(Directory());
	}
	Scan();
	LOG(("Plugins: loaded %1 of %2").arg(
		int(std::count_if(gPlugins.begin(), gPlugins.end(), [](const auto &info) {
			return info.loaded;
		}))
	).arg(int(gPlugins.size())));
}

void Finish() {
	for (auto i = int(gLoaded.size()); i > 0; --i) {
		const auto &plugin = gLoaded[i - 1];
		if (plugin->initialized && plugin->finish) {
			plugin->finish();
		}
		plugin->library.unload();
	}
	gLoaded.clear();
	PythonFinish();
	gPlugins.clear();
	gStarted = false;
}

void Reload() {
	Finish();
	Start();
}

const std::vector<PluginInfo> &List() {
	return gPlugins;
}

bool SetEnabled(const PluginInfo &plugin, bool enabled) {
	for (auto &info : gPlugins) {
		if (info.path != plugin.path || info.python != plugin.python) {
			continue;
		}
		if (info.enabled == enabled && !info.python) {
			return true;
		}
		if (info.python) {
			if (info.id != plugin.id || info.digest != plugin.digest) {
				return false;
			}
			if (!PythonSetEnabled(info.id, enabled)) {
				for (const auto &current : PythonList()) {
					if (current.id == info.id) info.error = current.error;
				}
				return false;
			}
		} else {
			const auto fileName = QFileInfo(info.path).fileName();
			if (enabled && !LoadLibraryPlugin(info, plugin.digest)) {
				return false;
			}
			if (!Files::SetApproval(StateFilePath(), fileName, enabled ? plugin.digest : QString())) {
				if (enabled) {
					UnloadLibrary(info.id);
					info.loaded = false;
				}
				info.error = tr::lng_extremegram_plugin_failed(tr::now);
				return false;
			}
			if (!enabled) {
				UnloadLibrary(info.id);
			}
		}
		info.enabled = enabled;
		info.loaded = enabled;
		info.error.clear();
		return true;
	}
	return false;
}

ComposerResult PrepareComposerMessage(
		not_null<History*> history,
		TextWithTags &message,
		FullMsgId replyId,
		qint64 topicRootId) {
	auto &text = message.text;
	const auto original = text;
	auto entities = QJsonArray();
	if (!PythonBeforeSend(history, text, entities, replyId, QString::number(topicRootId))) {
		return ComposerResult::Consumed;
	} else if (text == original && entities.isEmpty()) {
		return ComposerResult::Unchanged;
	}
	const auto result = AntiAd::FilterOutgoing(text);
	if (result == AntiAd::FilterResult::Blocked || text.trimmed().isEmpty()) {
		return ComposerResult::Blocked;
	}
	if (result == AntiAd::FilterResult::Allowed) {
		ApplyEntities(history->session(), message, entities);
	} else {
		message.tags.clear();
	}
	return ComposerResult::Rewritten;
}

bool SendText(const QString &text) {
	const auto controller = ActiveController();
	if (!controller) {
		return false;
	}
	const auto thread = controller->activeChatCurrent().thread();
	if (!thread) {
		return false;
	}
	return SendFiltered(controller, thread, text, true);
}

bool SendTextTo(qint64 peerId, const QString &text) {
	const auto controller = ActiveController();
	if (!controller) {
		return false;
	}
	auto &session = controller->session();
	const auto peer = session.data().peerLoaded(
		PeerId(PeerIdHelper{ uint64(peerId) }));
	if (!peer) {
		return false;
	}
	const auto history = session.data().history(peer);
	return SendFiltered(controller, history, text, true);
}

bool SendTextToTopic(
		qint64 peerId,
		qint64 topicRootId,
		const QString &text,
		const QJsonArray &entities,
		qint64 replyId) {
	const auto controller = ActiveController();
	if (!controller) {
		return false;
	}
	auto &session = controller->session();
	const auto peer = session.data().peerLoaded(
		PeerId(PeerIdHelper{ uint64(peerId) }));
	if (!peer) {
		return false;
	}
	const auto history = session.data().history(peer);
	auto reply = FullMsgId();
	if (replyId) {
		reply = FullMsgId(peer->id, MsgId(replyId));
		const auto item = session.data().message(reply);
		if (!item || !item->isRegular()) return false;
		const auto root = peer->isForum() ? item->topicRootId() : item->replyToTop();
		if (topicRootId && root != MsgId(topicRootId) && item->id != MsgId(topicRootId)) {
			return false;
		}
	}
	if (!topicRootId) {
		return SendFiltered(controller, history, text, true, entities, reply);
	}
	if (!peer->isForum()) {
		// A comments section is a reply chain in a regular discussion group.
		// Never fall back to a standalone message if its root isn't available.
		const auto root = session.data().message(FullMsgId(peer->id, MsgId(topicRootId)));
		if (!root || !root->isRegular()) return false;
		return SendFiltered(controller, history, text, true, entities, reply, root->id);
	}
	const auto thread = history->threadFor(MsgId(topicRootId), PeerId(0));
	return thread ? SendFiltered(controller, thread, text, true, entities, reply) : false;
}

void NotifyIncoming(not_null<HistoryItem*> item) {
	if (gLoaded.empty() || item->out() || item->isService()) {
		return;
	}
	if (item->groupId()) {
		const auto group = item->history()->owner().groups().find(item);
		if (group && group->items.size() > 1 && group->items.front() != item) {
			return;
		}
	}
	const auto from = item->displayFrom();
	const auto text = item->originalText().text.isEmpty()
		? item->notificationText().text
		: item->originalText().text;
	FireEvent(
		EGPluginEventIncomingMessage,
		qint64(item->history()->peer->id.value),
		qint64(item->id.bare),
		text,
		from ? from->name() : QString());
}

bool ContainsTelegramAd(const QString &text) {
	return AntiAd::ContainsTelegramLink(text);
}

QString StripTelegramAd(const QString &text) {
	return AntiAd::StripTelegramLinks(text);
}

void ShowToast(const QString &text) {
	if (const auto controller = ActiveController()) {
		controller->showToast(text);
	}
}

qint64 ActiveChatPeerId() {
	const auto controller = ActiveController();
	if (!controller) {
		return 0;
	}
	const auto thread = controller->activeChatCurrent().thread();
	return thread ? qint64(thread->peer()->id.value) : 0;
}

qint64 ActiveChatTopicRootId() {
	const auto controller = ActiveController();
	if (!controller) {
		return 0;
	}
	const auto thread = controller->activeChatCurrent().thread();
	return thread ? qint64(thread->topicRootId().bare) : 0;
}

}

#include "plugins/components/library.h"

namespace Plugins {

void ShowManager(not_null<Window::SessionController*> controller, QString path) {
	controller->uiShow()->show(Box(by_utf8xbot_83611, std::move(path)));
}

} // namespace Plugins
