/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_manager.h"

#include "api/api_common.h"
#include "apiwrap.h"
#include "core/application.h"
#include "core/file_utilities.h"
#include "data/data_peer_id.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_item.h"
#include "lang/lang_keys.h"
#include "main/main_session.h"
#include "plugins/plugin_anti_ad.h"
#include "plugins/plugin_api.h"
#include "settings.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLibrary>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>
#include <QtCore/QStringList>

#include <algorithm>
#include <cstring>
#include <memory>

namespace Plugins {
namespace {

struct LoadedPlugin {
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
QSet<QString> gDisabled;
bool gStarted = false;

QString SettingsDirectory() {
	return Directory() + u"/settings"_q;
}

QString StateFilePath() {
	return Directory() + u"/state.json"_q;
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

QJsonObject ReadJsonObject(const QString &path) {
	auto file = QFile(path);
	if (!file.open(QIODevice::ReadOnly)) {
		return {};
	}
	const auto document = QJsonDocument::fromJson(file.readAll());
	return document.isObject() ? document.object() : QJsonObject();
}

void WriteJsonObject(const QString &path, const QJsonObject &object) {
	QDir().mkpath(QFileInfo(path).absolutePath());
	auto file = QFile(path);
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
}

void SavePluginSettings(LoadedPlugin &plugin) {
	WriteJsonObject(plugin.settingsPath, plugin.settings);
}

void LoadState() {
	gDisabled.clear();
	const auto object = ReadJsonObject(StateFilePath());
	for (const auto &value : object.value(u"disabled"_q).toArray()) {
		const auto id = value.toString();
		if (!id.isEmpty()) {
			gDisabled.insert(id);
		}
	}
}

void SaveState() {
	auto disabled = QJsonArray();
	for (const auto &id : gDisabled) {
		disabled.append(id);
	}
	auto object = QJsonObject();
	object.insert(u"version"_q, 1);
	object.insert(u"disabled"_q, disabled);
	WriteJsonObject(StateFilePath(), object);
}

Window::SessionController *ActiveController() {
	const auto window = Core::App().activeWindow();
	return window ? window->sessionController() : nullptr;
}

void FireEvent(
		uint32_t type,
		qint64 peerId,
		qint64 messageId,
		const QString &text,
		const QString &senderName) {
	if (gLoaded.empty()) {
		return;
	}
	const auto textUtf8 = text.toUtf8();
	const auto senderUtf8 = senderName.toUtf8();
	const auto event = EGPluginEvent{
		.type = type,
		.peer_id = peerId,
		.message_id = messageId,
		.text = textUtf8.constData(),
		.sender_name = senderUtf8.constData(),
	};
	for (const auto &plugin : gLoaded) {
		if (plugin->event) {
			plugin->event(&event);
		}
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

void HostLog(void *user, int32_t level, const char *message) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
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
	const auto plugin = static_cast<LoadedPlugin*>(user);
	return plugin ? plugin->idUtf8.constData() : "";
}

const char *HostPluginDirectory(void *user) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	return plugin ? plugin->directoryUtf8.constData() : "";
}

QString HostKey(const char *key) {
	return key ? QString::fromUtf8(key) : QString();
}

int32_t HostSettingsGetBool(void *user, const char *key, int32_t fallback) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	if (!plugin) {
		return fallback ? 1 : 0;
	}
	return plugin->settings.value(HostKey(key), fallback != 0).toBool() ? 1 : 0;
}

void HostSettingsSetBool(void *user, const char *key, int32_t value) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	if (!plugin) {
		return;
	}
	plugin->settings.insert(HostKey(key), value != 0);
	SavePluginSettings(*plugin);
}

int32_t HostSettingsGetInt(void *user, const char *key, int32_t fallback) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	if (!plugin) {
		return fallback;
	}
	return plugin->settings.value(HostKey(key), fallback).toInt();
}

void HostSettingsSetInt(void *user, const char *key, int32_t value) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	if (!plugin) {
		return;
	}
	plugin->settings.insert(HostKey(key), value);
	SavePluginSettings(*plugin);
}

int32_t HostSettingsGetString(
		void *user,
		const char *key,
		const char *fallback,
		char *buffer,
		int32_t bufferSize) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	const auto value = plugin
		? plugin->settings.value(HostKey(key)).toString(CopyString(fallback))
		: CopyString(fallback);
	return CopyToBuffer(value, buffer, bufferSize);
}

void HostSettingsSetString(void *user, const char *key, const char *value) {
	const auto plugin = static_cast<LoadedPlugin*>(user);
	if (!plugin) {
		return;
	}
	plugin->settings.insert(HostKey(key), CopyString(value));
	SavePluginSettings(*plugin);
}

int32_t HostSendText(void *user, const char *text) {
	return SendText(CopyString(text)) ? 1 : 0;
}

int32_t HostSendTextTo(void *user, int64_t peerId, const char *text) {
	return SendTextTo(peerId, CopyString(text)) ? 1 : 0;
}

int64_t HostActiveChatPeerId(void *user) {
	const auto controller = ActiveController();
	if (!controller) {
		return 0;
	}
	const auto thread = controller->activeChatCurrent().thread();
	return thread ? qint64(thread->peer()->id.value) : 0;
}

void HostShowToast(void *user, const char *text) {
	if (const auto controller = ActiveController()) {
		controller->showToast(CopyString(text));
	}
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

bool ProbePlugin(const QString &path, PluginInfo &info) {
	auto library = QLibrary(path);
	if (!library.load()) {
		info.error = library.errorString();
		return false;
	}
	const auto infoFunction = ResolveFunction<EGPluginInfoFunction>(
		library,
		"eg_plugin_info");
	const auto metadata = infoFunction ? infoFunction() : nullptr;
	if (!metadata) {
		info.error = u"eg_plugin_info is missing"_q;
		library.unload();
		return false;
	}
	if (metadata->api_version != EG_PLUGIN_API_VERSION) {
		info.error = u"Unsupported plugin API version: %1"_q.arg(
			metadata->api_version);
		library.unload();
		return false;
	}
	info.id = CopyString(metadata->id);
	info.name = CopyString(metadata->name);
	info.version = CopyString(metadata->version);
	info.author = CopyString(metadata->author);
	info.description = CopyString(metadata->description);
	library.unload();
	if (info.id.isEmpty()) {
		info.error = u"Plugin id is empty"_q;
		return false;
	}
	return true;
}

LoadedPlugin *LoadedById(const QString &id) {
	for (const auto &plugin : gLoaded) {
		if (plugin->id == id) {
			return plugin.get();
		}
	}
	return nullptr;
}

void UnloadPlugin(const QString &id) {
	const auto index = [&]() -> int {
		for (auto i = 0; i != int(gLoaded.size()); ++i) {
			if (gLoaded[i]->id == id) {
				return i;
			}
		}
		return -1;
	}();
	if (index < 0) {
		return;
	}
	const auto &plugin = gLoaded[index];
	if (plugin->initialized && plugin->finish) {
		plugin->finish();
	}
	plugin->library.unload();
	gLoaded.erase(gLoaded.begin() + index);
}

bool LoadPlugin(PluginInfo &info) {
	if (LoadedById(info.id)) {
		info.loaded = true;
		info.error.clear();
		return true;
	}
	auto loaded = std::make_unique<LoadedPlugin>();
	loaded->id = info.id;
	loaded->idUtf8 = info.id.toUtf8();
	loaded->directoryUtf8 = Directory().toUtf8();
	loaded->settingsPath = SettingsPath(info.id);
	loaded->settings = ReadJsonObject(loaded->settingsPath);
	loaded->library.setFileName(info.path);
	if (!loaded->library.load()) {
		info.loaded = false;
		info.error = loaded->library.errorString();
		return false;
	}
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
	info.loaded = true;
	info.error.clear();
	gLoaded.push_back(std::move(loaded));
	return true;
}

void Scan() {
	gPlugins.clear();
	auto seen = QSet<QString>();
	const auto directory = QDir(Directory());
	const auto entries = directory.entryInfoList(
		QDir::Files | QDir::Readable,
		QDir::Name);
	auto suffixes = QStringList{ u"so"_q, u"dll"_q, u"dylib"_q };
	for (const auto &entry : entries) {
		if (!suffixes.contains(entry.suffix().toLower())) {
			continue;
		}
		auto info = PluginInfo();
		info.path = entry.absoluteFilePath();
		if (!ProbePlugin(info.path, info)) {
			if (info.id.isEmpty()) {
				info.id = entry.completeBaseName();
			}
			info.enabled = !gDisabled.contains(info.id);
			if (!seen.contains(info.id)) {
				seen.insert(info.id);
				gPlugins.push_back(std::move(info));
			}
			continue;
		}
		if (seen.contains(info.id)) {
			continue;
		}
		seen.insert(info.id);
		info.enabled = !gDisabled.contains(info.id);
		gPlugins.push_back(std::move(info));
	}
	if (gPlugins.empty()) {
		return;
	}
	for (auto &info : gPlugins) {
		if (info.enabled) {
			LoadPlugin(info);
		}
	}
}

bool SendFiltered(
		not_null<Window::SessionController*> controller,
		not_null<History*> history,
		const QString &text,
		bool notify) {
	if (text.trimmed().isEmpty()) {
		return false;
	}
	auto filtered = text;
	const auto result = AntiAd::FilterOutgoing(filtered);
	if (result == AntiAd::FilterResult::Blocked
		|| filtered.trimmed().isEmpty()) {
		controller->showToast(tr::lng_extremegram_anti_ad_blocked(tr::now));
		return false;
	}
	auto message = Api::MessageToSend(Api::SendAction(history));
	message.textWithTags = TextWithTags{ filtered, {} };
	message.action.clearDraft = false;
	controller->session().api().sendMessage(std::move(message));
	if (notify) {
		FireEvent(
			EGPluginEventMessageSent,
			qint64(history->peer->id.value),
			0,
			filtered,
			QString());
	}
	return true;
}

} // namespace

QString Directory() {
	return cWorkingDir() + u"tdata/plugins"_q;
}

void Start() {
	if (gStarted) {
		return;
	}
	gStarted = true;
	QDir().mkpath(Directory());
	QDir().mkpath(SettingsDirectory());
	LoadState();
	Scan();
	LOG(("Plugins: loaded %1 of %2").arg(
		int(gLoaded.size())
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

bool SetEnabled(const QString &id, bool enabled) {
	for (auto &info : gPlugins) {
		if (info.id != id) {
			continue;
		}
		if (info.enabled == enabled) {
			return true;
		}
		info.enabled = enabled;
		if (enabled) {
			gDisabled.remove(id);
		} else {
			gDisabled.insert(id);
		}
		SaveState();
		if (enabled) {
			LoadPlugin(info);
		} else {
			UnloadPlugin(id);
		}
		return true;
	}
	return false;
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
	return SendFiltered(controller, thread->owningHistory(), text, true);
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
	const auto history = session.data().historyLoaded(peer);
	if (!history) {
		return false;
	}
	return SendFiltered(controller, history, text, true);
}

void NotifyIncoming(not_null<HistoryItem*> item) {
	if (gLoaded.empty() || item->out()) {
		return;
	}
	const auto from = item->displayFrom();
	FireEvent(
		EGPluginEventIncomingMessage,
		qint64(item->history()->peer->id.value),
		qint64(item->id.bare),
		item->originalText().text,
		from ? from->name() : QString());
}

bool ContainsTelegramAd(const QString &text) {
	return AntiAd::ContainsTelegramLink(text);
}

QString StripTelegramAd(const QString &text) {
	return AntiAd::StripTelegramLinks(text);
}

void ShowManager(not_null<Window::SessionController*> controller) {
	controller->uiShow()->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(tr::lng_extremegram_plugins());
		const auto layout = box->verticalLayout();
		const auto padding = QMargins(
			st::boxPadding.left(),
			0,
			st::boxPadding.right(),
			8);

		layout->add(
			object_ptr<Ui::FlatLabel>(
				layout,
				tr::lng_extremegram_plugins_about(tr::now),
				st::boxLabel),
			padding);

		if (gPlugins.empty()) {
			layout->add(
				object_ptr<Ui::FlatLabel>(
					layout,
					tr::lng_extremegram_plugins_empty(
						tr::now,
						lt_path,
						Directory()),
					st::boxLabel),
				padding);
		}
		for (const auto &info : gPlugins) {
			const auto id = info.id;
			const auto name = info.name.isEmpty() ? info.id : info.name;
			const auto text = info.version.isEmpty()
				? name
				: u"%1  %2"_q.arg(name, info.version);
			const auto row = layout->add(
				object_ptr<Ui::Checkbox>(
					layout,
					text,
					info.enabled,
					st::defaultBoxCheckbox),
				QMargins(
					st::boxPadding.left() + st::boxOptionListPadding.left(),
					0,
					st::boxPadding.right(),
					0));
			row->checkedValue(
			) | rpl::on_next([=](bool value) {
				SetEnabled(id, value);
			}, row->lifetime());
			if (!info.error.isEmpty()) {
				layout->add(
					object_ptr<Ui::FlatLabel>(
						layout,
						info.error,
						st::boxDividerLabel),
					QMargins(
						st::boxPadding.left() + st::boxOptionListPadding.left(),
						0,
						st::boxPadding.right(),
						8));
			} else if (!info.description.isEmpty()) {
				layout->add(
					object_ptr<Ui::FlatLabel>(
						layout,
						info.description,
						st::boxDividerLabel),
					QMargins(
						st::boxPadding.left() + st::boxOptionListPadding.left(),
						0,
						st::boxPadding.right(),
						8));
			}
		}

		const auto reload = layout->add(
			object_ptr<Ui::SettingsButton>(
				layout,
				tr::lng_extremegram_plugins_reload(),
				st::settingsButtonNoIcon),
			QMargins(
				st::boxPadding.left(),
				12,
				st::boxPadding.right(),
				4));
		reload->setClickedCallback([=] {
			Reload();
			controller->showToast(tr::lng_extremegram_plugins_reloaded(tr::now));
			box->closeBox();
		});

		const auto folder = layout->add(
			object_ptr<Ui::SettingsButton>(
				layout,
				tr::lng_extremegram_plugins_folder(),
				st::settingsButtonNoIcon),
			QMargins(
				st::boxPadding.left(),
				0,
				st::boxPadding.right(),
				4));
		folder->setClickedCallback([=] {
			File::Launch(Directory());
		});

		box->addButton(tr::lng_close(), [=] {
			box->closeBox();
		});
	}));
}

} // namespace Plugins
