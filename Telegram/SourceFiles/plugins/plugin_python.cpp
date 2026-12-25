/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_python.h"
#include "lang/lang_keys.h"

#include "plugins/plugin_manager.h"
#include "plugins/components/edit_mode_layout.h"
#include "plugins/components/message_events.h"
#include "plugins/components/plugin_files.h"
#include "plugins/components/type_flow.h"
#include "plugins/plugin_pyshims.h"

#include "base/weak_ptr.h"
#include "core/application.h"
#include "core/enhanced_settings.h"
#include "data/data_peer.h"
#include "data/data_session.h"
#include "data/data_thread.h"
#include "history/history.h"
#include "history/history_item.h"
#include "logs.h"
#include "main/main_account.h"
#include "main/main_domain.h"
#include "main/main_session.h"
#include "window/window_controller.h"
#include "window/window_session_controller.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonValue>
#include <QtCore/QRegularExpression>
#include <QtCore/QSet>

#include <rpl/rpl.h>

#include <algorithm>
#include <map>
#include <memory>

#if TDESKTOP_USE_PYTHON_PLUGINS
#include "base/power_save_blocker.h"
#include "data/data_download_manager.h"
#include "data/data_user.h"
#include "custom/slowmode_queue.h"
#include "custom/smooth_animations.h"
#include "ui/style/style_core_scale.h"
#include "mainwindow.h"
#include "plugins/components/chess.h"
#include "plugins/components/chess_bridge.h"
#include "plugins/components/card_reading_bridge.h"
#include "plugins/components/clicker.h"
#include "plugins/components/clicker_bridge.h"
#include "plugins/components/command_hints.h"
#include "plugins/components/corner_pet.h"
#include "plugins/components/cubes.h"
#include "plugins/components/dancing_frog.h"
#include "plugins/components/edit_mode.h"
#include "plugins/components/local_name.h"
#include "plugins/components/local_name_store.h"
#include "plugins/components/plugin_alert.h"
#include "plugins/components/python_embed.h"
#include "plugins/components/wpm_test.h"
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtCore/QThread>
#include <QtGui/QClipboard>
#include <QtGui/QWindow>
#include <QtWidgets/QApplication>
#endif

namespace Plugins {

PluginPythonResult PythonDispatch(
	const QString &event,
	const PluginPythonEvent &data);

namespace {

QString gLastError;
uint32 gLocalNameVersion = 0;
rpl::event_stream<> gLocalNameChanges;
rpl::variable<EditMode::Layout> gChatButtonLayout;

QString MetadataValue(const QString &source, const QString &key) {
	const auto pattern = QRegularExpression(
		u"^__%1__\\s*=\\s*[\\\"']([^\\\"']*)[\\\"']"_q.arg(key),
		QRegularExpression::MultilineOption);
	const auto match = pattern.match(source);
	return match.hasMatch() ? match.captured(1) : QString();
}

std::vector<PythonPluginInfo> ScanPluginFiles(const QString &directory) {
	auto result = std::vector<PythonPluginInfo>();
	auto seen = QSet<QString>();
	const auto entries = Files::SourceEntries(directory);
	for (const auto &entry : entries) {
		auto info = PythonPluginInfo();
		info.path = entry.absoluteFilePath();
		info.id = entry.completeBaseName();
		info.error = gLastError;
		const auto source = QString::fromUtf8(Files::ReadSource(info.path));
		if (!source.isEmpty()) {
			const auto id = MetadataValue(source, u"id"_q);
			if (!id.isEmpty()) {
				info.id = id;
			}
			info.name = MetadataValue(source, u"name"_q);
			info.version = MetadataValue(source, u"version"_q);
			info.author = MetadataValue(source, u"author"_q);
			info.description = MetadataValue(source, u"description"_q);
		}
		if (seen.contains(info.id)) {
			continue;
		}
		seen.insert(info.id);
		result.push_back(std::move(info));
	}
	return result;
}

#if TDESKTOP_USE_PYTHON_PLUGINS

using namespace PythonEmbed;

QString CopyString(const char *value) {
	return value ? QString::fromUtf8(value) : QString();
}

struct PythonPlugin {
	QString id;
	QString path;
	QString name;
	QString version;
	QString author;
	QString description;
	QJsonObject flow;
	QString adapter;
	QString android;
	QJsonObject settings;
	QStringList commands;
	int generation = 0;
	QPointer<QWidget> alert;
	long long alertToken = 0;
	rpl::event_stream<bool> settingsChanges;
	bool refreshQueued = false;
	PyObject *module = nullptr;
	PyObject *instance = nullptr;
	QString digest;
	bool loaded = false;
	QString error;
};

struct PythonRuntime {
	QString directory;
	std::map<QString, std::unique_ptr<PythonPlugin>> plugins;
	QSet<Main::Session*> sessions;
	std::vector<std::pair<QString, QString>> commandHints;
	bool commandsStale = true;
	PythonPlugin *pet = nullptr;
	PythonPlugin *frog = nullptr;
	QJsonObject localNames;
	QJsonObject downloadEta;
	std::unique_ptr<base::PowerSaveBlocker> downloadBlocker;
	rpl::lifetime downloadLifetime;
	rpl::lifetime lifetime;
	int generation = 0;
	int active = 0;
	bool started = false;
	bool inSend = false;
	bool paused = false;
};

std::unique_ptr<PythonRuntime> gRuntime;
PythonPlugin *gCurrentPlugin = nullptr;
PythonPlugin *gDialogButtonOwner = nullptr;
PyThreadState *gMainThreadState = nullptr;
bool gInterpreterReady = false;
int gNextGeneration = 0;

class GilLock {
public:
	GilLock() : _state(PyGILState_Ensure()) {
	}
	~GilLock() {
		PyGILState_Release(_state);
	}
	GilLock(const GilLock &) = delete;
	GilLock &operator=(const GilLock &) = delete;

private:
	PyGILState_STATE _state;
};

void LogError(const QString &context, const QString &owner) {
	const auto error = TakePythonError(false);
	if (!error.isEmpty()) {
		LOG(("%1 [%2]: %3").arg(context, owner, error));
	}
}

PythonPlugin *ResolvePlugin(const char *pluginId) {
	if (!gRuntime) {
		return nullptr;
	}
	if (pluginId && *pluginId) {
		const auto i = gRuntime->plugins.find(QString::fromUtf8(pluginId));
		return (i != gRuntime->plugins.end()) ? i->second.get() : nullptr;
	}
	return gCurrentPlugin;
}

QString SettingsPath(const PythonPlugin &plugin) {
	return gRuntime->directory
		+ u"/settings/"_q
		+ plugin.id
		+ u".json"_q;
}

bool UpdateSettings(PythonPlugin &plugin, QJsonObject settings) {
	if (plugin.settings == settings) {
		return true;
	}
	if (!Files::SaveSettingsIfUnchanged(SettingsPath(plugin), plugin.settings, settings)) {
		return false;
	}
	if (plugin.id == u"roleplay_plugin"_q
			&& settings.value(u"rp_commands"_q) != plugin.settings.value(u"rp_commands"_q)) {
		gRuntime->commandsStale = true;
	}
	plugin.settings = std::move(settings);
	return true;
}

PyObject *StoreSettings(PythonPlugin &plugin, QJsonObject settings) {
	if (!UpdateSettings(plugin, std::move(settings))) {
		PyErr_SetString(PyExc_OSError, "Settings changed on disk or cannot be saved (limit 1 MiB)");
		return nullptr;
	}
	Py_RETURN_NONE;
}

bool HostOnMainThread() {
	const auto app = QCoreApplication::instance();
	if (app && QThread::currentThread() == app->thread()) return true;
	PyErr_SetString(PyExc_RuntimeError, "Use run_on_ui_thread for this operation");
	return false;
}

PythonPlugin *SettingsOwner(const char *id) {
	if (!HostOnMainThread()) return nullptr;
	const auto plugin = ResolvePlugin(id);
	if (plugin && plugin == gCurrentPlugin) return plugin;
	PyErr_SetString(PyExc_RuntimeError, "Settings require the current plugin context");
	return nullptr;
}

QString JsonToString(const QJsonValue &value) {
	auto array = QJsonArray();
	array.append(value);
	auto json = QJsonDocument(array).toJson(QJsonDocument::Compact).trimmed();
	return QString::fromUtf8(json.mid(1, json.size() - 2));
}

void SetAttribute(PyObject *object, const char *name, const QString &value) {
	const auto converted = ToPyString(value);
	if (!converted) {
		PyErr_Clear();
		return;
	}
	PyObject_SetAttrString(object, name, converted);
	Py_DECREF(converted);
}

PyObject *HostLog(PyObject *, PyObject *args) {
	const char *message = nullptr;
	if (!PyArg_ParseTuple(args, "z", &message)) {
		return nullptr;
	}
	LOG(("Python plugin: %1").arg(CopyString(message)));
	Py_RETURN_NONE;
}

PyObject *HostBindPlugin(PyObject *, PyObject *args) {
	if (!HostOnMainThread()) return nullptr;
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	gCurrentPlugin = (pluginId && *pluginId) ? ResolvePlugin(pluginId) : nullptr;
	Py_RETURN_NONE;
}

PyObject *HostPluginId(PyObject *, PyObject *) {
	if (!HostOnMainThread()) return nullptr;
	const auto id = gCurrentPlugin ? gCurrentPlugin->id : QString();
	return ToPyString(id);
}

PyObject *HostPluginDirectory(PyObject *, PyObject *) {
	if (!HostOnMainThread()) return nullptr;
	const auto directory = gRuntime ? gRuntime->directory : QString();
	return ToPyString(directory);
}

PyObject *HostGetSetting(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *key = nullptr;
	const char *fallback = nullptr;
	if (!PyArg_ParseTuple(args, "zss", &pluginId, &key, &fallback)) {
		return nullptr;
	}
	const auto plugin = SettingsOwner(pluginId);
	if (!plugin) return nullptr;
	const auto value = plugin->settings.value(CopyString(key));
	return ToPyString(value.isUndefined() ? CopyString(fallback) : JsonToString(value));
}

PyObject *HostSetSetting(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *key = nullptr;
	const char *value = nullptr;
	if (!PyArg_ParseTuple(args, "zss", &pluginId, &key, &value)) {
		return nullptr;
	}
	const auto plugin = SettingsOwner(pluginId);
	if (!plugin) return nullptr;
	const auto parsed = Files::ParseSetting(QByteArray(value));
	if (!parsed) {
		PyErr_SetString(PyExc_ValueError, "Expected one JSON value");
		return nullptr;
	}
	auto settings = plugin->settings;
	settings.insert(CopyString(key), *parsed);
	return StoreSettings(*plugin, std::move(settings));
}

PyObject *HostGetAllSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	const auto plugin = SettingsOwner(pluginId);
	if (!plugin) return nullptr;
	const auto json = QJsonDocument(plugin->settings).toJson(QJsonDocument::Compact);
	return PyUnicode_FromStringAndSize(json.constData(), json.size());
}

PyObject *HostSetAllSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *settings = nullptr;
	if (!PyArg_ParseTuple(args, "zs", &pluginId, &settings)) {
		return nullptr;
	}
	const auto plugin = SettingsOwner(pluginId);
	if (!plugin) return nullptr;
	const auto document = QJsonDocument::fromJson(QByteArray(settings));
	if (!document.isObject()) {
		PyErr_SetString(PyExc_ValueError, "Expected a JSON object");
		return nullptr;
	}
	return StoreSettings(*plugin, document.object());
}

PyObject *HostClearSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	const auto plugin = SettingsOwner(pluginId);
	return plugin ? StoreSettings(*plugin, {}) : nullptr;
}

int AccountIndex(Main::Session *session);

Window::SessionController *ActiveController() {
	if (!qApp || QThread::currentThread() != qApp->thread()
		|| Core::App().passcodeLocked() || Core::App().screenIsLocked()) {
		return nullptr;
	}
	const auto window = Core::App().activeWindow();
	return window ? window->sessionController() : nullptr;
}

PyObject *HostSelectedAccount(PyObject *, PyObject *) {
	const auto controller = ActiveController();
	return PyLong_FromLong(controller ? AccountIndex(&controller->session()) : -1);
}

PyObject *HostSendText(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "z", &text)) {
		return nullptr;
	}
	const auto sent = SendText(CopyString(text));
	return PyBool_FromLong(sent ? 1 : 0);
}

PyObject *HostSendTextTo(PyObject *, PyObject *args) {
	long long peerId = 0;
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "Lz", &peerId, &text)) {
		return nullptr;
	}
	const auto sent = SendTextTo(qint64(peerId), CopyString(text));
	return PyBool_FromLong(sent ? 1 : 0);
}

PyObject *HostSendTextToTopic(PyObject *, PyObject *args) {
	long long peerId = 0;
	long long topicRootId = 0;
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "LLz", &peerId, &topicRootId, &text)) {
		return nullptr;
	}
	const auto sent = SendTextToTopic(
		qint64(peerId),
		qint64(topicRootId),
		CopyString(text));
	return PyBool_FromLong(sent ? 1 : 0);
}

PyObject *HostSendFormatted(PyObject *, PyObject *args) {
	if (!HostOnMainThread()) return nullptr;
	long long peer = 0, topic = 0, reply = 0;
	const char *text = nullptr;
	const char *json = nullptr;
	if (!PyArg_ParseTuple(args, "LLss|L", &peer, &topic, &text, &json, &reply)) {
		return nullptr;
	}
	if (!gCurrentPlugin || !ActiveController()) Py_RETURN_FALSE;
	const auto document = QJsonDocument::fromJson(QByteArray(json));
	if (!document.isArray() || document.array().size() > 100) Py_RETURN_FALSE;
	return PyBool_FromLong(SendTextToTopic(peer, topic, CopyString(text), document.array(), reply));
}

PyObject *HostCopyText(PyObject *, PyObject *args) {
	if (!HostOnMainThread()) return nullptr;
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "s", &text)) return nullptr;
	if (!gCurrentPlugin || gCurrentPlugin != gDialogButtonOwner || !ActiveController()) {
		Py_RETURN_FALSE;
	}
	const auto value = CopyString(text);
	if (value.isEmpty() || value.size() > 65536) Py_RETURN_FALSE;
	QApplication::clipboard()->setText(value);
	Py_RETURN_TRUE;
}

PyObject *HostActiveChatPeerId(PyObject *, PyObject *) {
	const auto controller = ActiveController();
	if (!controller) {
		return PyLong_FromLongLong(0);
	}
	const auto thread = controller->activeChatCurrent().thread();
	return PyLong_FromLongLong(
		thread ? qint64(thread->peer()->id.value) : 0);
}

PyObject *HostActiveChatTopicRootId(PyObject *, PyObject *) {
	return PyLong_FromLongLong(ActiveChatTopicRootId());
}

PyObject *HostToast(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "z", &text)) {
		return nullptr;
	}
	if (const auto controller = ActiveController()) {
		controller->showToast(CopyString(text));
	}
	Py_RETURN_NONE;
}

PyObject *HostContainsTelegramLink(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "z", &text)) {
		return nullptr;
	}
	return PyBool_FromLong(ContainsTelegramAd(CopyString(text)) ? 1 : 0);
}

PyObject *HostStripTelegramLinks(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "z", &text)) {
		return nullptr;
	}
	return ToPyString(StripTelegramAd(CopyString(text)));
}

void ShowAdapter(const QString &id, int generation);

PyObject *HostOpenChess(PyObject *, PyObject *) {
	if (!HostOnMainThread()) return nullptr;
	if (!gCurrentPlugin || gCurrentPlugin->adapter != u"chess"_q) {
		PyErr_SetString(PyExc_RuntimeError, "No active chess plugin");
		return nullptr;
	}
	const auto id = gCurrentPlugin->id;
	const auto generation = gCurrentPlugin->generation;
	QTimer::singleShot(0, QCoreApplication::instance(), [=] {
		ShowAdapter(id, generation);
	});
	Py_RETURN_NONE;
}

PyObject *HostSchedule(PyObject *, PyObject *args) {
	const char *owner = nullptr;
	long long token = 0;
	int delay = 0;
	if (!PyArg_ParseTuple(args, "sLi", &owner, &token, &delay)) {
		return nullptr;
	}
	const auto id = CopyString(owner);
	// No PyObject is captured by the timer. Unloading drops the callable and
	// a new instance gets a different token even if it has the same id.
	QTimer::singleShot(std::clamp(delay, 0, 86400000), QCoreApplication::instance(), [=] {
		if (!gRuntime || !gRuntime->started) return;
		const auto lock = GilLock();
		const auto plugin = ResolvePlugin(id.toUtf8().constData());
		if (!plugin || !plugin->loaded || !plugin->instance) return;
		const auto runtime = PyImport_ImportModule("_eg_runtime");
		const auto result = runtime ? PyObject_CallMethod(runtime,
			"run_scheduled", "sL", id.toUtf8().constData(), token) : nullptr;
		Py_XDECREF(runtime);
		if (!result) {
			LogError(u"Plugin callback"_q, id);
		} else {
			Py_DECREF(result);
		}
	});
	Py_RETURN_NONE;
}

PyObject *HostShowAlert(PyObject *, PyObject *args);
PyObject *HostDismissAlert(PyObject *, PyObject *args);
PyObject *HostReloadSettings(PyObject *, PyObject *args);

PyMethodDef kHostMethods[] = {
	{ "hooks_changed", &HostHooksChanged, METH_VARARGS, nullptr },
	{ "reload_settings", &HostReloadSettings, METH_VARARGS, nullptr },
	{ "show_alert", &HostShowAlert, METH_VARARGS, nullptr },
	{ "dismiss_alert", &HostDismissAlert, METH_VARARGS, nullptr },
	{ "open_chess", &HostOpenChess, METH_NOARGS, nullptr },
	{ "schedule", &HostSchedule, METH_VARARGS, nullptr },
	{ "log", &HostLog, METH_VARARGS, nullptr },
	{ "bind_plugin", &HostBindPlugin, METH_VARARGS, nullptr },
	{ "plugin_id", &HostPluginId, METH_NOARGS, nullptr },
	{ "plugin_directory", &HostPluginDirectory, METH_NOARGS, nullptr },
	{ "get_setting", &HostGetSetting, METH_VARARGS, nullptr },
	{ "set_setting", &HostSetSetting, METH_VARARGS, nullptr },
	{ "get_all_settings", &HostGetAllSettings, METH_VARARGS, nullptr },
	{ "set_all_settings", &HostSetAllSettings, METH_VARARGS, nullptr },
	{ "clear_settings", &HostClearSettings, METH_VARARGS, nullptr },
	{ "selected_account", &HostSelectedAccount, METH_NOARGS, nullptr },
	{ "copy_text", &HostCopyText, METH_VARARGS, nullptr },
	{ "send_formatted", &HostSendFormatted, METH_VARARGS, nullptr },
	{ "send_text", &HostSendText, METH_VARARGS, nullptr },
	{ "send_text_to", &HostSendTextTo, METH_VARARGS, nullptr },
	{ "send_text_to_topic", &HostSendTextToTopic, METH_VARARGS, nullptr },
	{ "active_chat_peer_id", &HostActiveChatPeerId, METH_NOARGS, nullptr },
	{ "active_chat_topic_root_id", &HostActiveChatTopicRootId, METH_NOARGS, nullptr },
	{ "toast", &HostToast, METH_VARARGS, nullptr },
	{ "contains_telegram_link", &HostContainsTelegramLink, METH_VARARGS, nullptr },
	{ "strip_telegram_links", &HostStripTelegramLinks, METH_VARARGS, nullptr },
	{ "shim_source", &HostShimSource, METH_VARARGS, nullptr },
	{ "shim_names", &HostShimNames, METH_NOARGS, nullptr },
	{ nullptr, nullptr, 0, nullptr },
};

bool InitializeInterpreter() {
	if (gInterpreterReady) {
		return true;
	}
	static auto failed = false;
	if (failed) return false;
	failed = true;
	auto config = PyConfig();
	PyConfig_InitIsolatedConfig(&config);
	config.install_signal_handlers = 0;
	config.write_bytecode = 0;
	config.site_import = 0;
	[[maybe_unused]] const auto directory = QCoreApplication::applicationDirPath();
	[[maybe_unused]] const auto version = QString::number(PY_MAJOR_VERSION) + u"."_q + QString::number(PY_MINOR_VERSION);
	auto paths = QStringList();
#ifdef Q_OS_LINUX
	const auto root = QDir::cleanPath(directory + u"/.."_q) + u"/"_q;
	for (const auto &lib : { u"lib64"_q, u"lib"_q }) {
		const auto base = root + lib + u"/python"_q + version;
		if (QFileInfo::exists(base + u"/encodings/__init__.py"_q)) {
			paths.push_back(base);
		}
		if (QFileInfo::exists(base + u"/lib-dynload"_q)) {
			paths.push_back(base + u"/lib-dynload"_q);
		}
	}
#elif defined(Q_OS_WIN)
	const auto zip = directory + u"/python"_q + QString::number(PY_MAJOR_VERSION)
		+ QString::number(PY_MINOR_VERSION) + u".zip"_q;
	if (QFileInfo::exists(zip)) {
		paths << zip << (directory + u"/DLLs"_q) << directory;
	}
#endif
	const auto initialize = [&]() -> PyStatus {
		auto status = PyConfig_SetString(&config, &config.program_name,
			QCoreApplication::applicationFilePath().toStdWString().c_str());
		if (PyStatus_Exception(status)) return status;
		for (const auto &path : paths) {
			status = PyWideStringList_Append(&config.module_search_paths,
				QDir::toNativeSeparators(path).toStdWString().c_str());
			if (PyStatus_Exception(status)) return status;
		}
		config.module_search_paths_set = !paths.isEmpty();
		return Py_InitializeFromConfig(&config);
	};
	const auto status = initialize();
	if (PyStatus_Exception(status)) {
		gLastError = QString::fromUtf8(status.err_msg ? status.err_msg : "Python initialization failed");
	}
	PyConfig_Clear(&config);
	if (!PyStatus_Exception(status)) {
		gInterpreterReady = RegisterHostModule(kHostMethods) && RunBootstrap();
		if (!gInterpreterReady) gLastError = TakePythonError();
		gMainThreadState = PyEval_SaveThread();
	}
	if (!gInterpreterReady) {
		LOG(("Python initialization failed: %1").arg(gLastError));
	}
	return gInterpreterReady;
}

QString ApprovalPath() {
	return (gRuntime ? gRuntime->directory : Directory()) + u"/python_state.json"_q;
}

void ReadMetadata(PythonPlugin &plugin, const QByteArray &source) {
	if (source.isEmpty()) {
		plugin.error = tr::lng_extremegram_plugin_read_failed(tr::now);
		return;
	}
	const auto parser = PyImport_ImportModule("extera_utils.metadata_parser");
	if (!parser) {
		plugin.error = TakePythonError();
		return;
	}
	const auto path = ToPyString(plugin.path);
	const auto bytes = PyBytes_FromStringAndSize(source.constData(), source.size());
	const auto metadata = (path && bytes)
		? PyObject_CallMethod(parser, "get_metadata", "OO", path, bytes)
		: nullptr;
	Py_XDECREF(bytes);
	Py_XDECREF(path);
	Py_DECREF(parser);
	if (!metadata) {
		plugin.error = TakePythonError();
		return;
	}
	if (PyDict_Check(metadata)) {
		const auto read = [&](const char *key) {
			const auto value = PyDict_GetItemString(metadata, key);
			return value ? FromPyObject(value) : QString();
		};
		const auto id = read("id");
		if (!id.isEmpty()) {
			plugin.id = id;
		}
		plugin.name = read("name");
		plugin.version = read("version");
		plugin.author = read("author");
		plugin.description = read("description");
		plugin.flow = QJsonDocument::fromJson(read("flow").toUtf8()).object();
		plugin.adapter = read("adapter");
		plugin.android = read("android");
		if (!Files::ValidId(plugin.id)) {
			plugin.error = u"Недопустимый ID плагина."_q;
		} else if (!plugin.android.isEmpty()) {
			plugin.error = u"Требуется Android · %1"_q.arg(plugin.android);
		} else {
			plugin.digest = Files::Digest(source);
		}
	}
	Py_DECREF(metadata);
}

bool CallPluginRuntime(const char *method, const QString &id) {
	const auto runtime = PyImport_ImportModule("_eg_runtime");
	const auto owner = runtime ? ToPyString(id) : nullptr;
	const auto result = owner
		? PyObject_CallMethod(runtime, method, "O", owner)
		: nullptr;
	Py_XDECREF(owner);
	Py_XDECREF(runtime);
	if (!result) {
		return false;
	}
	Py_DECREF(result);
	return true;
}

void RestorePlugin(PythonPlugin *previous) {
	if (!CallPluginRuntime("bind_plugin", previous ? previous->id : QString())) {
		PyErr_Clear();
	}
	gCurrentPlugin = previous;
}

PythonPlugin *LoadedPlugin(const QString &id, int generation = 0) {
	if (!gRuntime || !gRuntime->started) return nullptr;
	const auto it = gRuntime->plugins.find(id);
	if (it == gRuntime->plugins.end() || !it->second->loaded
		|| (generation && generation != it->second->generation)) {
		return nullptr;
	}
	return it->second.get();
}

QWidget *PluginWindow() {
	if (Core::App().passcodeLocked() || Core::App().screenIsLocked()) {
		return nullptr;
	}
	const auto window = Core::App().activeWindow();
	return (window && window->sessionController()) ? window->widget().get() : nullptr;
}

PyObject *HostReloadSettings(PyObject *, PyObject *args) {
	const char *owner = nullptr;
	if (!PyArg_ParseTuple(args, "s", &owner)) return nullptr;
	const auto id = CopyString(owner);
	if (!ActiveController() || !gCurrentPlugin || gCurrentPlugin->id != id
		|| gCurrentPlugin->refreshQueued) {
		Py_RETURN_NONE;
	}
	// Defer rebuilding until the control that issued the change is idle.
	const auto generation = gCurrentPlugin->generation;
	gCurrentPlugin->refreshQueued = true;
	QTimer::singleShot(0, qApp, [=] {
		if (const auto plugin = LoadedPlugin(id, generation)) {
			plugin->settingsChanges.fire(true);
			plugin->refreshQueued = false;
		}
	});
	Py_RETURN_NONE;
}

void CloseAlert(PythonPlugin &plugin) {
	plugin.alertToken = 0;
	if (plugin.alert) {
		plugin.alert->close();
		plugin.alert.clear();
	}
}

void DiscardAlerts() {
	if (!gRuntime || !gRuntime->active) return;
	const auto lock = GilLock();
	for (const auto &[id, plugin] : gRuntime->plugins) {
		if (!plugin->alertToken) continue;
		CloseAlert(*plugin);
		if (!CallPluginRuntime("discard_alert", id)) {
			LogError(u"Plugin dialog cleanup"_q, id);
		}
	}
}

PyObject *HostShowAlert(PyObject *, PyObject *args) {
	if (!HostOnMainThread()) return nullptr;
	const char *owner = nullptr;
	const char *json = nullptr;
	long long token = 0;
	if (!PyArg_ParseTuple(args, "sLs", &owner, &token, &json)) {
		return nullptr;
	}
	const auto active = ActiveController();
	const auto parent = active ? PluginWindow() : nullptr;
	const auto id = CopyString(owner);
	const auto plugin = gCurrentPlugin;
	if (!parent || !plugin || plugin->id != id || plugin->alertToken || token <= 0) {
		Py_RETURN_FALSE;
	}
	const auto options = QJsonDocument::fromJson(QByteArray(json));
	if (!options.isObject()) Py_RETURN_FALSE;
	const auto generation = plugin->generation;
	const auto session = base::make_weak(&active->session());
	plugin->alertToken = token;
	plugin->alert = Alert::Show(parent, id, options.object(), [=](int choice) {
		// Leave the close event before running a callback that may open a new dialog.
		QTimer::singleShot(0, qApp, [=] {
			const auto current = LoadedPlugin(id, generation);
			if (!current || current->alertToken != token) return;
			current->alertToken = 0;
			current->alert.clear();
			const auto lock = GilLock();
			const auto controller = ActiveController();
			if (!controller || &controller->session() != session.get()) {
				if (!CallPluginRuntime("discard_alert", id)) {
					LogError(u"Plugin dialog cleanup"_q, id);
				}
				return;
			}
			const auto previous = gDialogButtonOwner;
			gDialogButtonOwner = (choice >= -3 && choice <= -1) ? current : nullptr;
			const auto restore = gsl::finally([=] { gDialogButtonOwner = previous; });
			const auto runtime = PyImport_ImportModule("_eg_runtime");
			const auto result = runtime ? PyObject_CallMethod(runtime,
				"finish_alert", "sLi", id.toUtf8().constData(), token, choice) : nullptr;
			Py_XDECREF(runtime);
			if (!result) LogError(u"Plugin dialog"_q, id);
			Py_XDECREF(result);
		});
	});
	Py_RETURN_TRUE;
}

PyObject *HostDismissAlert(PyObject *, PyObject *args) {
	const char *owner = nullptr;
	long long token = 0;
	if (!PyArg_ParseTuple(args, "sL", &owner, &token)) return nullptr;
	if (ActiveController() && gCurrentPlugin && gCurrentPlugin->id == CopyString(owner)
		&& gCurrentPlugin->alertToken == token && gCurrentPlugin->alert) {
		gCurrentPlugin->alert->close();
	}
	Py_RETURN_NONE;
}

bool CanRenameLocally(not_null<PeerData*> peer) {
	return !EnhancedSettings::Get(EnhancedSettings::Option::ScreenshotMode)
		&& !peer->isSelf() && !peer->isNotificationsUser()
		&& !peer->isRepliesChat() && !peer->isVerifyCodes()
		&& !peer->isSavedHiddenAuthor() && !peer->monoforumBroadcast();
}

QString LocalNameKey(not_null<PeerData*> peer) {
	return LocalName::Key(peer->session().uniqueId(), SerializePeerId(peer->id));
}

void SetLocalNames(QJsonObject names) {
	if (names == gRuntime->localNames) return;
	gRuntime->localNames = std::move(names);
	++gLocalNameVersion;
	gLocalNameChanges.fire({});
}

void EditLocalName(not_null<PeerData*> peer, const QString &owner, int generation) {
	const auto parent = PluginWindow();
	if (!parent || !LoadedPlugin(owner, generation) || !CanRenameLocally(peer)) return;
	const auto weak = base::make_weak(&peer->session());
	const auto key = LocalNameKey(peer);
	const auto alias = LocalPeerName(peer);
	LocalName::Show(parent, peer->name(), alias, [=](QString name) {
		const auto active = ActiveController();
		const auto plugin = LoadedPlugin(owner, generation);
		if (!active || &active->session() != weak.get() || !plugin
				|| EnhancedSettings::Get(EnhancedSettings::Option::ScreenshotMode)) {
			return false;
		}
		auto updated = LocalName::WithAlias(plugin->settings, key, name);
		if (!updated || !UpdateSettings(*plugin, std::move(*updated))) return false;
		SetLocalNames(LocalName::Names(plugin->settings));
		return true;
	});
}

void ApplyDownloadSettings(const PythonPlugin &plugin) {
	if (plugin.adapter == u"download_eta"_q) {
		// The document painter only needs a shared snapshot, never a Python call.
		gRuntime->downloadEta = {
			{ u"enabled"_q, plugin.settings.value(u"enabled"_q).toBool(true) },
			{ u"show_speed"_q, plugin.settings.value(u"show_speed"_q).toBool(true) },
			{ u"show_eta"_q, plugin.settings.value(u"show_eta"_q).toBool(true) },
		};
	} else if (plugin.adapter == u"shareui_dkta_fixed"_q) {
		// Desktop already keeps user-initiated file downloads alive on chat
		// changes. Follow the global queue without interfering with cancellation.
		gRuntime->downloadLifetime.destroy();
		if (!plugin.settings.value(u"block_sleep_while_downloading"_q).toBool()) {
			gRuntime->downloadBlocker.reset();
			return;
		}
		const auto refresh = [] {
			base::UpdatePowerSaveBlocker(
				gRuntime->downloadBlocker,
				Core::App().downloadManager().loadingInProgress(),
				base::PowerSaveBlockType::PreventAppSuspension,
				[] { return u"File download in progress"_q; },
				[] {
					const auto window = Core::App().activeWindow();
					return window ? window->widget()->windowHandle() : nullptr;
				});
		};
		Core::App().downloadManager().loadingListChanges()
			| rpl::on_next(refresh, gRuntime->downloadLifetime);
		refresh();
	}
}

void RefreshPet() {
	if (!gRuntime || !gRuntime->started || (!gRuntime->pet && !gRuntime->frog)) return;
	const auto parent = PluginWindow();
	if (!parent) {
		CornerPet::Close();
		DancingFrog::Close();
		return;
	}
	const auto attach = [=](PythonPlugin *pet, auto callback) {
		if (!pet) return;
		const auto id = pet->id;
		const auto generation = pet->generation;
		callback(parent, pet->settings, [=](QJsonObject settings) {
			const auto current = LoadedPlugin(id, generation);
			if (!current) return false;
			if (UpdateSettings(*current, std::move(settings))) return true;
			ShowToast(u"Не удалось сохранить настройки питомца."_q);
			return false;
		}, style::Scale(), generation);
	};
	attach(gRuntime->frog, DancingFrog::Attach);
	attach(gRuntime->pet, CornerPet::Attach);
}

void QueuePetRefresh() {
	if (!gRuntime || (!gRuntime->pet && !gRuntime->frog)) return;
	const auto generation = gRuntime->generation;
	QTimer::singleShot(0, QCoreApplication::instance(), [=] {
		if (gRuntime && gRuntime->generation == generation) RefreshPet();
	});
}

QJsonObject InvokeDesktop(
		PythonPlugin &plugin,
		const QJsonObject &payload,
		const QString &action = {}) {
	const auto lock = GilLock();
	const auto previous = gCurrentPlugin;
	const auto restore = gsl::finally([=] { RestorePlugin(previous); });
	const auto data = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	PyObject *result = nullptr;
	if (CallPluginRuntime("bind_plugin", plugin.id)) {
		result = action.isEmpty()
			? PyObject_CallMethod(plugin.instance, "_desktop_settings", "s", data.constData())
			: PyObject_CallMethod(plugin.module, "desktop_action", "Oss",
				plugin.instance, action.toUtf8().constData(), data.constData());
	}
	if (!result) {
		gLastError = TakePythonError();
		return { { u"error"_q, gLastError.left(320) } };
	}
	const auto text = FromPyObject(result);
	Py_DECREF(result);
	return QJsonDocument::fromJson(text.toUtf8()).object();
}

void ShowAdapter(const QString &id, int generation) {
	const auto plugin = LoadedPlugin(id, generation);
	if (!plugin) return;
	const auto parent = PluginWindow();
	if (!parent) return;
	const auto save = [=](QJsonObject settings) {
		const auto current = LoadedPlugin(id, generation);
		return current && UpdateSettings(*current, std::move(settings));
	};
	if (plugin->adapter == u"cubes"_q) {
		Cubes::Show(parent, Custom::Animations::by_utf8xbot_58742(), plugin->settings, save);
	} else if (plugin->adapter == u"wpm_test"_q) {
		WpmTest::Show(parent, plugin->settings, save);
	} else if (plugin->adapter == u"edit_mode"_q) {
		EditMode::Show(parent, plugin->settings, [=](QJsonObject settings) {
			const auto layout = EditMode::Read(settings);
			if (!save(std::move(settings))) return false;
			gChatButtonLayout = layout;
			return true;
		});
	} else if (plugin->adapter == u"dancing_frog"_q) {
		RefreshPet();
		DancingFrog::ShowSettings(parent);
	} else if (plugin->adapter == u"pet"_q) {
		RefreshPet();
		CornerPet::ShowSettings(parent);
	} else if (plugin->instance && plugin->adapter == u"card_reading"_q) {
		const auto result = InvokeDesktop(*plugin, {}, u"open"_q);
		if (result.contains(u"error"_q)) {
			ShowToast(result.value(u"error"_q).toString());
		}
	} else if (plugin->instance && (plugin->adapter == u"chess"_q
			|| plugin->adapter == u"clicker"_q)) {
		const auto show = (plugin->adapter == u"chess"_q) ? Chess::Show : Clicker::Show;
		show(parent, [=](QString action, QJsonObject payload) {
			const auto current = LoadedPlugin(id, generation);
			if (!current || !current->instance) return QJsonObject();
			const auto result = InvokeDesktop(*current, payload, action);
			if (result.contains(u"error"_q) && action != u"close"_q) {
				ShowToast(result.value(u"error"_q).toString());
			}
			return result;
		});
	}
}

bool ExecuteBridge(
		PyObject *module,
		const QByteArray &source,
		const char *bridge) {
	// Initialize the same per-plugin runtime context as a regular plugin.
	// Its Android module cannot be imported on desktop. Pass the approved
	// bytes directly to the bridge so it can select the game definitions.
	if (!ExecutePlugin(module, QByteArray(bridge))) {
		return false;
	}
	const auto path = PyModule_GetFilenameObject(module);
	const auto bytes = path ? PyBytes_FromStringAndSize(source.constData(), source.size()) : nullptr;
	const auto loaded = bytes ? PyObject_CallMethod(module, "desktop_load", "OO", bytes, path) : nullptr;
	Py_XDECREF(bytes);
	Py_XDECREF(path);
	if (!loaded) return false;
	Py_DECREF(loaded);
	return true;
}

bool LoadPluginModule(PythonPlugin &plugin, const QByteArray &source) {
	if (plugin.loaded) {
		return true;
	}
	if (plugin.digest.isEmpty() || source.isEmpty()) {
		return false;
	}
	plugin.error.clear();
	const auto settings = Files::ReadSettingsChecked(SettingsPath(plugin));
	if (!settings) {
		plugin.error = u"Не удалось прочитать настройки. Проверьте формат JSON и размер файла (до 1 МиБ)."_q;
		return false;
	}
	plugin.settings = *settings;
	plugin.generation = ++gNextGeneration;
	plugin.refreshQueued = false;
	gRuntime->commandsStale = true;
	if (Files::UsesQtAdapter(plugin.flow, plugin.adapter)) {
		plugin.loaded = true;
		if (!plugin.flow.isEmpty()) {
			Flow::by_utf8xbot_82402(plugin.flow, plugin.settings);
		} else if (plugin.adapter == u"pet"_q || plugin.adapter == u"dancing_frog"_q) {
			if (plugin.adapter == u"pet"_q) gRuntime->pet = &plugin;
			else gRuntime->frog = &plugin;
			QueuePetRefresh();
		} else if (plugin.adapter == u"download_eta"_q || plugin.adapter == u"shareui_dkta_fixed"_q) {
			ApplyDownloadSettings(plugin);
		} else if (plugin.adapter == u"local_contact_override"_q) {
			SetLocalNames(LocalName::Names(plugin.settings));
		} else if (plugin.adapter == u"edit_mode"_q) {
			gChatButtonLayout = EditMode::Read(plugin.settings);
		}
		return true;
	}
	const auto moduleName = plugin.id.toUtf8();
	if (moduleName.contains('\0')
		|| PyDict_GetItemString(PyImport_GetModuleDict(), moduleName.constData())) {
		plugin.error = tr::lng_extremegram_plugin_duplicate(tr::now);
		return false;
	}
	const auto previous = gCurrentPlugin;
	const auto restore = gsl::finally([=] { RestorePlugin(previous); });
	if (!CallPluginRuntime("bind_plugin", plugin.id)) {
		plugin.error = TakePythonError();
		return false;
	}
	const auto module = PyModule_New(moduleName.constData());
	if (!module) {
		plugin.error = TakePythonError();
		return false;
	}
	const auto dict = PyModule_GetDict(module);
	const auto pathObject = ToPyString(plugin.path);
	const auto registered = pathObject
		&& PyDict_SetItemString(dict, "__file__", pathObject) == 0
		&& PyDict_SetItemString(
			PyImport_GetModuleDict(),
			moduleName.constData(),
			module) == 0;
	Py_XDECREF(pathObject);
	if (!registered) {
		plugin.error = TakePythonError();
		Py_DECREF(module);
		return false;
	}

	const auto bridgeSource = (plugin.adapter == u"clicker"_q) ? Clicker::Bridge
		: (plugin.adapter == u"card_reading"_q) ? CardReading::Bridge
		: nullptr;
	auto failed = !(bridgeSource
		? ExecuteBridge(module, source, bridgeSource)
		: ExecutePlugin(module, source));
	if (failed) {
		plugin.error = TakePythonError();
	}
	if (!failed && plugin.adapter == u"chess"_q) {
		const auto bridge = PyRun_String(Chess::Bridge, Py_file_input, dict, dict);
		if (!bridge) {
			failed = true;
			plugin.error = TakePythonError();
		}
		Py_XDECREF(bridge);
	}
	PyObject *instance = nullptr;
	if (!failed) {
		const auto base = PyImport_ImportModule("base_plugin");
		const auto baseClass = base
			? PyObject_GetAttrString(base, "BasePlugin")
			: nullptr;
		Py_XDECREF(base);
		const auto pluginClass = baseClass
			? PyObject_CallMethod(baseClass, "_findPluginClass", "O", module)
			: nullptr;
		Py_XDECREF(baseClass);
		if (!pluginClass || pluginClass == Py_None) {
			Py_XDECREF(pluginClass);
			PyErr_Clear();
			failed = true;
			plugin.error = u"Не найден класс BasePlugin или обработчик событий плагина."_q;
		} else {
			instance = PyObject_CallObject(pluginClass, nullptr);
			Py_DECREF(pluginClass);
			if (!instance) {
				failed = true;
				plugin.error = TakePythonError();
			}
		}
	}
	if (!failed) {
		const auto setup = PyObject_CallMethod(instance, "_eg_setup", "ssss",
			moduleName.constData(), plugin.path.toUtf8().constData(),
			gRuntime->directory.toUtf8().constData(), moduleName.constData());
		if (!setup) {
			failed = true;
			plugin.error = TakePythonError();
		}
		Py_XDECREF(setup);
	}
	if (!failed) {
		SetAttribute(instance, "name", plugin.name.isEmpty() ? plugin.id : plugin.name);
		SetAttribute(instance, "version", plugin.version);
		SetAttribute(instance, "author", plugin.author);
		SetAttribute(instance, "description", plugin.description);
		const auto load = PyErr_Occurred() ? nullptr
			: PyObject_CallMethod(instance, "_invoke_plugin_load", "O",
				gRuntime->paused ? Py_True : Py_False);
		if (!load) {
			failed = true;
			plugin.error = TakePythonError();
		}
		Py_XDECREF(load);
	}
	if (failed) {
		if (instance) {
			const auto cleanup = PyObject_CallMethod(instance, "_invoke_plugin_unload", nullptr);
			Py_XDECREF(cleanup);
			PyErr_Clear();
		}
		CloseAlert(plugin);
		CallPluginRuntime("unregister_hooks", plugin.id);
		Py_XDECREF(instance);
		PyDict_DelItemString(PyImport_GetModuleDict(), moduleName.constData());
		PyErr_Clear();
		Py_DECREF(module);
		return false;
	}
	plugin.instance = instance;
	plugin.module = module;
	// Only index the source that was approved and loaded. Never read files
	// or run Python from an autocomplete request on the UI thread.
	plugin.commands = CommandHints::FromSource(source);
	plugin.loaded = true;
	gRuntime->commandsStale = true;
	++gRuntime->active;
	return true;
}

void UnloadPluginModule(PythonPlugin &plugin) {
	if (!plugin.loaded) {
		return;
	}
	gRuntime->commandsStale = true;
	if (!plugin.module) {
		if (!plugin.flow.isEmpty()) {
			Flow::by_utf8xbot_82402({}, {});
		} else if (plugin.adapter == u"pet"_q) {
			CornerPet::Close();
			gRuntime->pet = nullptr;
		} else if (plugin.adapter == u"dancing_frog"_q) {
			DancingFrog::Close();
			gRuntime->frog = nullptr;
		} else if (plugin.adapter == u"wpm_test"_q) {
			WpmTest::Close();
		} else if (plugin.adapter == u"edit_mode"_q) {
			EditMode::Close();
			gChatButtonLayout = EditMode::Layout();
		} else if (plugin.adapter == u"local_contact_override"_q) {
			LocalName::Close();
			SetLocalNames({});
		} else if (plugin.adapter == u"download_eta"_q) {
			gRuntime->downloadEta = QJsonObject();
		} else if (plugin.adapter == u"shareui_dkta_fixed"_q) {
			gRuntime->downloadLifetime.destroy();
			gRuntime->downloadBlocker.reset();
		} else if (plugin.adapter == u"cubes"_q) {
			Cubes::Close();
		}
		plugin.loaded = false;
		return;
	}
	plugin.settingsChanges.fire(false);
	if (plugin.adapter == u"chess"_q) {
		Chess::Close();
	} else if (plugin.adapter == u"clicker"_q) {
		Clicker::Close();
	}
	const auto previous = (gCurrentPlugin == &plugin) ? nullptr : gCurrentPlugin;
	const auto restore = gsl::finally([=] { RestorePlugin(previous); });
	if (!CallPluginRuntime("bind_plugin", plugin.id)) {
		PyErr_Clear();
	}
	if (plugin.instance) {
		const auto unload = PyObject_GetAttrString(
			plugin.instance,
			"_invoke_plugin_unload");
		if (unload && PyCallable_Check(unload)) {
			const auto result = PyObject_CallObject(unload, nullptr);
			if (!result) {
				LogError(u"Plugin unload failed"_q, plugin.id);
			} else {
				Py_DECREF(result);
			}
		}
		Py_XDECREF(unload);
		Py_DECREF(plugin.instance);
		plugin.instance = nullptr;
	}
	CloseAlert(plugin);
	CallPluginRuntime("unregister_hooks", plugin.id);
	PyErr_Clear();
	if (plugin.module) {
		--gRuntime->active;
		const auto moduleName = plugin.id.toUtf8();
		PyDict_DelItemString(
			PyImport_GetModuleDict(),
			moduleName.constData());
		PyErr_Clear();
		Py_DECREF(plugin.module);
		plugin.module = nullptr;
	}
	plugin.loaded = false;
}

void Scan() {
	const auto approvedHashes = Files::ReadApprovals(ApprovalPath());
	const auto entries = Files::SourceEntries(gRuntime->directory);
	for (const auto &entry : entries) {
		auto plugin = std::make_unique<PythonPlugin>();
		plugin->path = entry.absoluteFilePath();
		plugin->id = entry.completeBaseName();
		const auto source = Files::ReadSource(plugin->path);
		ReadMetadata(*plugin, source);
		const auto id = plugin->id;
		const auto [i, inserted] = gRuntime->plugins.emplace(id, std::move(plugin));
		if (!inserted) {
			continue;
		}
		auto &current = *i->second;
		const auto approved = approvedHashes.value(id).toString();
		if (!approved.isEmpty() && current.error.isEmpty()) {
			if (Files::SourceApproved(approved, id, current.digest,
					Files::UsesQtAdapter(current.flow, current.adapter))) {
				LoadPluginModule(current, source);
			} else {
				current.error = tr::lng_extremegram_plugin_changed(tr::now);
			}
		}
	}
}

int AccountIndex(Main::Session *session) {
	if (!session) {
		return -1;
	}
	for (const auto &entry : Core::App().domain().accounts()) {
		if (entry.account.get() == &session->account()) {
			return entry.index;
		}
	}
	return -1;
}

QJsonObject Participant(not_null<UserData*> user) {
	return {
		{ u"id"_q, QString::number(qint64(user->id.value)) },
		{ u"first_name"_q, user->firstName },
		{ u"username"_q, user->username() },
	};
}

QJsonObject Participants(not_null<History*> history, FullMsgId replyId) {
	auto &session = history->session();
	auto result = QJsonObject{ { u"self"_q, Participant(session.user()) } };
	if (replyId && replyId.peer == history->peer->id) {
		const auto reply = session.data().message(replyId);
		if (const auto author = reply ? reply->from()->asUser() : nullptr) {
			result.insert(u"reply"_q, Participant(author));
			result.insert(u"reply_id"_q, QString::number(qint64(replyId.msg.bare)));
		}
	}
	return result;
}

void DispatchItem(
		Main::Session *session,
		not_null<HistoryItem*> item,
		MessageEvent event) {
	if (!gRuntime || !gRuntime->started || item->isService()) {
		return;
	}
	if (gRuntime->pet && !Core::App().passcodeLocked() && !Core::App().screenIsLocked()) {
		const auto controller = ActiveController();
		if (controller && &controller->session() == session) {
			CornerPet::React(item->originalText().text, event == MessageEvent::Outgoing);
		}
	}
	const auto wanted = CurrentHookInterest();
	if (!gRuntime->active || (event == MessageEvent::Outgoing
			? (!wanted.outgoing || gRuntime->inSend)
			: !wanted.incoming)) {
		return;
	}
	auto data = PluginPythonEvent();
	data.peerId = QString::number(qint64(item->history()->peer->id.value));
	// Outside forums HistoryItem::topicRootId() returns the synthetic General ID.
	data.topicRootId = QString::number(item->history()->peer->isForum()
		? qint64(item->topicRootId().bare) : 0);
	data.messageId = QString::number(qint64(item->id.bare));
	data.text = item->originalText().text;
	data.outgoing = (event == MessageEvent::Outgoing);
	data.account = AccountIndex(session);
	if (!data.outgoing) {
		const auto from = item->displayFrom();
		data.senderName = from ? from->name() : QString();
		const auto sender = item->from()->asUser();
		if (sender && !sender->isBot() && item->isRegular()
			&& !item->history()->peer->isBroadcast()) {
			data.participants = Participants(item->history(), item->replyToFullId());
			data.participants.insert(u"sender"_q, Participant(sender));
		}
		const auto result = PythonDispatch(u"message_incoming"_q, data);
		if (result.handled
			&& !result.text.isEmpty()
			&& result.text != data.text) {
			const auto replacement = result.text;
			const auto fullId = item->fullId();
			crl::on_main(session, [=] {
				const auto item = session->data().message(fullId);
				if (item) {
					item->setText(TextWithEntities{ .text = replacement });
				}
			});
		}
		return;
	}
	data.phase = u"post"_q;
	gRuntime->inSend = true;
	const auto reset = gsl::finally([] { gRuntime->inSend = false; });
	PythonDispatch(u"message_outgoing"_q, data);
	PythonDispatch(u"send_message_hook"_q, data);
}

void AttachSession(Main::Session *session) {
	if (!session || !gRuntime || gRuntime->sessions.contains(session)) {
		return;
	}
	gRuntime->sessions.insert(session);
	const auto generation = gRuntime->generation;
	const auto events = std::make_shared<MessageEvents<HistoryItem>>();
	session->data().itemRemoved() | rpl::on_next([=](not_null<const HistoryItem*> item) {
		events->removed(item.get());
	}, gRuntime->lifetime);
	session->data().newItemAdded()
		| rpl::on_next_done([=](not_null<HistoryItem*> item) {
			if (!gRuntime || (!gRuntime->active && !gRuntime->pet)
				|| gRuntime->generation != generation) {
				return;
			}
			const auto wanted = CurrentHookInterest();
			if (!gRuntime->pet && !wanted.incoming && !wanted.outgoing) return;
			const auto event = events->added(
				item.get(),
				Custom::IsSlowmodePlaceholder(session, item->fullId()));
			if (event == MessageEvent::Skip) return;
			if (event == MessageEvent::Outgoing) {
				DispatchItem(session, item, event);
				return;
			}
			if (!gRuntime->pet && !wanted.incoming) return;
			const auto fullId = item->fullId();
			crl::on_main(session, [=] {
				if (!gRuntime || gRuntime->generation != generation) {
					return;
				}
				if (const auto item = session->data().message(fullId)) {
					DispatchItem(session, not_null<HistoryItem*>(item), event);
				}
			});
		}, [=] {
			if (gRuntime && gRuntime->generation == generation) {
				gRuntime->sessions.remove(session);
			}
		}, gRuntime->lifetime);
}

void AttachKnownSessions() {
	if (!gRuntime) {
		return;
	}
	for (const auto &entry : Core::App().domain().accounts()) {
		if (entry.account->sessionExists()) {
			AttachSession(&entry.account->session());
		}
	}
}

void SetPaused(bool paused) {
	if (!gRuntime || gRuntime->paused == paused) return;
	gRuntime->paused = paused;
	if (!gRuntime->started || !gRuntime->active) return;
	const auto lock = GilLock();
	const auto previous = gCurrentPlugin;
	const auto restore = gsl::finally([=] { RestorePlugin(previous); });
	for (const auto &[id, plugin] : gRuntime->plugins) {
		if (!plugin->loaded || !plugin->instance) continue;
		const auto result = CallPluginRuntime("bind_plugin", id)
			? PyObject_CallMethod(plugin->instance, "_app_event", "s",
				paused ? "app_pause" : "app_resume")
			: nullptr;
		if (!result) LogError(u"Plugin app event"_q, id);
		Py_XDECREF(result);
	}
}

void AttachSessions() {
	rpl::combine(
		Core::App().appDeactivatedValue(),
		Core::App().passcodeLockValue(),
		Core::App().screenIsLockedValue()
	) | rpl::on_next([](bool deactivated, bool locked, bool screenLocked) {
		SetPaused(deactivated || locked || screenLocked);
	}, gRuntime->lifetime);
	const auto onLock = [](bool locked) {
		if (locked) {
			DiscardAlerts();
			Chess::Close();
			Clicker::Close();
			Cubes::Close();
			CornerPet::Close();
			DancingFrog::Close();
			EditMode::Close();
			WpmTest::Close();
			LocalName::Close();
		} else {
			QueuePetRefresh();
		}
	};
	Core::App().passcodeLockChanges() | rpl::on_next(onLock, gRuntime->lifetime);
	Core::App().screenIsLockedValue() | rpl::on_next(onLock, gRuntime->lifetime);
	EnhancedSettings::Changes(EnhancedSettings::Option::ScreenshotMode)
		| rpl::on_next([] { LocalName::Close(); }, gRuntime->lifetime);
	const auto focus = QObject::connect(qApp, &QGuiApplication::focusWindowChanged,
		qApp, [](QWindow*) { QueuePetRefresh(); });
	gRuntime->lifetime.add([=] { QObject::disconnect(focus); });
	Core::App().domain().activeSessionChanges()
		| rpl::on_next([](Main::Session *session) {
			DiscardAlerts();
			LocalName::Close();
			AttachSession(session);
			QueuePetRefresh();
		}, gRuntime->lifetime);
	Core::App().domain().accountsChanges()
		| rpl::on_next([] {
			AttachKnownSessions();
		}, gRuntime->lifetime);
	AttachKnownSessions();
}

#endif // TDESKTOP_USE_PYTHON_PLUGINS

} // namespace

PythonPluginInfo InspectPythonPlugin(const QString &path, const QByteArray &source) {
	auto result = PythonPluginInfo();
	result.path = path;
	result.enabled = false;
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (InitializeInterpreter()) {
		const auto lock = GilLock();
		auto plugin = PythonPlugin();
		plugin.path = path;
		plugin.id = QFileInfo(path).completeBaseName();
		ReadMetadata(plugin, source);
		result.id = plugin.id;
		result.name = plugin.name;
		result.version = plugin.version;
		result.author = plugin.author;
		result.description = plugin.description;
		result.flow = plugin.flow;
		result.adapter = plugin.adapter;
		result.android = plugin.android;
		result.digest = plugin.digest;
		result.error = plugin.error;
		return result;
	}
#else
	Q_UNUSED(source);
#endif
	result.error = gLastError.isEmpty()
		? u"Модуль Python недоступен"_q
		: u"Ошибка запуска Python. %1"_q.arg(gLastError);
	return result;
}

bool PythonAvailable() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	return true;
#else
	return false;
#endif
}

QStringList PythonShimModules() {
	return PythonShims::Names();
}

bool PythonStart(const QString &directory) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!InitializeInterpreter()) {
		return false;
	}
	const auto lock = GilLock();
	if (gRuntime && gRuntime->started) {
		return true;
	}
	if (!gRuntime) {
		gRuntime = std::make_unique<PythonRuntime>();
	}
	gRuntime->directory = directory;
	gRuntime->generation = ++gNextGeneration;
	QDir().mkpath(directory);
	QDir().mkpath(directory + u"/settings"_q);
	AttachSessions();
	Scan();
	gRuntime->started = true;
	LOG(("Python plugins: loaded %1 of %2").arg(
		int(std::count_if(
			gRuntime->plugins.begin(),
			gRuntime->plugins.end(),
			[](const auto &entry) { return entry.second->loaded; }))
	).arg(int(gRuntime->plugins.size())));
	return true;
#else
	Q_UNUSED(directory);
	return false;
#endif
}

void PythonFinish() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime) {
		return;
	}
	gRuntime->lifetime.destroy();
	Chess::Close();
	Clicker::Close();
	Cubes::Close();
	CornerPet::Close();
	DancingFrog::Close();
	EditMode::Close();
	WpmTest::Close();
	{
		const auto lock = GilLock();
		auto ids = std::vector<QString>();
		ids.reserve(gRuntime->plugins.size());
		for (const auto &entry : gRuntime->plugins) {
			ids.push_back(entry.first);
		}
		for (auto i = ids.size(); i > 0; --i) {
			UnloadPluginModule(*gRuntime->plugins[ids[i - 1]]);
		}
		gRuntime->plugins.clear();
		gCurrentPlugin = nullptr;
	}
	gRuntime.reset();
#endif
}

void PythonReload(const QString &directory) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	PythonFinish();
	PythonStart(directory);
#else
	Q_UNUSED(directory);
#endif
}

bool ForgetMissingPythonPlugin(const QString &id) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	// A previously approved file may have been removed outside the client.
	// Importing it again should leave it disabled, just like a new plugin.
	if (gRuntime && gRuntime->plugins.contains(id)) return false;
	return Files::SetApproval(ApprovalPath(), id, {});
#else
	Q_UNUSED(id);
	return false;
#endif
}

bool PythonSetEnabled(const QString &id, bool enabled) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime) {
		return false;
	}
	const auto i = gRuntime->plugins.find(id);
	if (i == gRuntime->plugins.end()) {
		return false;
	}
	auto &plugin = *i->second;
	if (enabled && plugin.loaded) {
		return true;
	}
	const auto lock = GilLock();
	auto approval = QString();
	if (enabled) {
		const auto source = Files::ReadSource(plugin.path);
		if (plugin.digest.isEmpty() || Files::Digest(source) != plugin.digest) {
			plugin.error = tr::lng_extremegram_plugin_changed(tr::now);
			return false;
		}
		if (!LoadPluginModule(plugin, source)) {
			return false;
		}
		approval = Files::SourceApproval(plugin.digest,
			Files::UsesQtAdapter(plugin.flow, plugin.adapter));
	}
	if (!Files::SetApproval(ApprovalPath(), id, approval)) {
		if (enabled) {
			UnloadPluginModule(plugin);
		}
		plugin.error = tr::lng_extremegram_plugin_failed(tr::now);
		return false;
	}
	if (!enabled) {
		UnloadPluginModule(plugin);
	}
	plugin.error.clear();
	return true;
#else
	Q_UNUSED(id);
	Q_UNUSED(enabled);
	return false;
#endif
}

std::vector<PythonPluginInfo> PythonList() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (gRuntime) {
		auto result = std::vector<PythonPluginInfo>();
		for (const auto &entry : gRuntime->plugins) {
			const auto &plugin = entry.second;
			auto info = PythonPluginInfo();
			info.id = plugin->id;
			info.name = plugin->name;
			info.version = plugin->version;
			info.author = plugin->author;
			info.description = plugin->description;
			info.flow = plugin->flow;
			info.adapter = plugin->adapter;
			info.android = plugin->android;
			info.path = plugin->path;
			info.digest = plugin->digest;
			info.enabled = plugin->loaded;
			info.loaded = plugin->loaded;
			info.error = plugin->error;
			result.push_back(std::move(info));
		}
		return result;
	}
#endif
	return ScanPluginFiles(Directory());
}

QString LocalPeerName(not_null<PeerData*> peer) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (gRuntime && !gRuntime->localNames.isEmpty() && CanRenameLocally(peer)) {
		return LocalName::Clean(gRuntime->localNames.value(LocalNameKey(peer)).toString());
	}
#else
	Q_UNUSED(peer);
#endif
	return {};
}

uint32 LocalNameVersion() {
	return gLocalNameVersion;
}

rpl::producer<> LocalNameChanges() {
	return rpl::merge(gLocalNameChanges.events(),
		EnhancedSettings::Changes(EnhancedSettings::Option::ScreenshotMode));
}

EditMode::Layout ChatButtonLayout() {
	return gChatButtonLayout.current();
}

rpl::producer<> ChatButtonLayoutChanges() {
	return gChatButtonLayout.changes() | rpl::to_empty;
}

QJsonObject PythonDownloadEtaSettings() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (gRuntime && gRuntime->started) return gRuntime->downloadEta;
#endif
	return {};
}

QJsonObject PythonDownloadSettings(const QString &adapter) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (adapter == u"download_eta"_q) return PythonDownloadEtaSettings();
	if (adapter == u"shareui_dkta_fixed"_q) {
		const auto plugin = LoadedPlugin(adapter);
		if (plugin && plugin->adapter == adapter) {
			const auto key = u"block_sleep_while_downloading"_q;
			return { { key, plugin->settings.value(key).toBool() } };
		}
	}
#else
	Q_UNUSED(adapter);
#endif
	return {};
}

bool SavePythonDownloadSettings(const QString &adapter, const QJsonObject &settings) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	const auto plugin = LoadedPlugin(adapter);
	if (!plugin || plugin->adapter != adapter) return false;
	const auto allowed = PythonDownloadSettings(adapter);
	if (allowed.isEmpty()) return false;
	auto updated = plugin->settings;
	for (const auto &key : allowed.keys()) {
		if (!settings.value(key).isBool()) return false;
		updated.insert(key, settings.value(key));
	}
	if (!UpdateSettings(*plugin, std::move(updated))) return false;
	ApplyDownloadSettings(*plugin);
	return true;
#else
	Q_UNUSED(adapter);
	Q_UNUSED(settings);
	return false;
#endif
}

QJsonObject PythonAutoPlaySettings() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	const auto plugin = LoadedPlugin(u"no_auto_play"_q);
	if (plugin && plugin->adapter == u"no_auto_play"_q) {
		return {
			{ u"stop_track_autoplay"_q, plugin->settings.value(u"stop_track_autoplay"_q).toBool(true) },
			{ u"stop_voice_autoplay"_q, plugin->settings.value(u"stop_voice_autoplay"_q).toBool(true) },
			{ u"stop_separated_voice_only"_q, plugin->settings.value(u"stop_separated_voice_only"_q).toBool(false) },
		};
	}
#endif
	return {};
}

bool SavePythonAutoPlaySettings(const QJsonObject &settings) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	const auto plugin = LoadedPlugin(u"no_auto_play"_q);
	if (!plugin || plugin->adapter != u"no_auto_play"_q) return false;
	auto updated = plugin->settings;
	for (const auto &key : { u"stop_track_autoplay"_q, u"stop_voice_autoplay"_q,
			u"stop_separated_voice_only"_q }) {
		if (!settings.value(key).isBool()) return false;
		updated.insert(key, settings.value(key));
	}
	return UpdateSettings(*plugin, std::move(updated));
#else
	Q_UNUSED(settings);
	return false;
#endif
}

bool PythonStopAutoPlay(bool voice, bool separated) {
	const auto settings = PythonAutoPlaySettings();
	return voice
		? settings.value(u"stop_voice_autoplay"_q).toBool()
			&& (separated || !settings.value(u"stop_separated_voice_only"_q).toBool())
		: settings.value(u"stop_track_autoplay"_q).toBool();
}

const std::vector<std::pair<QString, QString>> &PythonCommandHints() {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (gRuntime && gRuntime->started) {
		auto &result = gRuntime->commandHints;
		if (!gRuntime->commandsStale) return result;
		gRuntime->commandsStale = false;
		result.clear();
		const auto scanner = gRuntime->plugins.find(u"plugins_command_scanner"_q);
		if (scanner == gRuntime->plugins.end() || !scanner->second->loaded
				|| scanner->second->adapter != u"command_scanner"_q) {
			return result;
		}
		auto seen = QSet<QString>();
		for (const auto &[id, plugin] : gRuntime->plugins) {
			if (!plugin->loaded || !plugin->instance) continue;
			auto commands = plugin->commands;
			if (id == u"roleplay_plugin"_q) {
				commands += CommandHints::RolePlay(plugin->settings);
			}
			for (const auto &command : commands) {
				if (seen.contains(command)) continue;
				seen.insert(command);
				result.emplace_back(command, plugin->name.isEmpty() ? id : plugin->name);
			}
		}
		std::sort(result.begin(), result.end());
		return result;
	}
#endif
	static const auto empty = std::vector<std::pair<QString, QString>>();
	return empty;
}

PluginPythonResult PythonDispatch(
		const QString &event,
		const PluginPythonEvent &data) {
	auto result = PluginPythonResult();
	result.text = data.text;
	result.peerId = data.peerId;
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started || !gRuntime->active) {
		return result;
	}
	const auto lock = GilLock();
	const auto runtime = PyImport_ImportModule("_eg_runtime");
	if (!runtime) {
		gLastError = TakePythonError();
		return result;
	}
	// UI-only plugins and pre-send hooks do not need the text of every
	// incoming item or the JSON round trip on the other event phases.
	const auto eventUtf8 = event.toUtf8();
	const auto interested = PyObject_CallMethod(runtime, "has_hooks", "ss",
		eventUtf8.constData(), data.phase.toUtf8().constData());
	if (!interested || interested == Py_False) {
		if (!interested) gLastError = TakePythonError();
		Py_XDECREF(interested);
		Py_DECREF(runtime);
		return result;
	}
	Py_DECREF(interested);
	auto payload = QJsonObject();
	payload.insert(u"peer_id"_q, data.peerId);
	payload.insert(u"topic_root_id"_q, data.topicRootId);
	payload.insert(u"message_id"_q, data.messageId);
	payload.insert(u"text"_q, data.text);
	payload.insert(u"sender_name"_q, data.senderName);
	payload.insert(u"outgoing"_q, data.outgoing);
	payload.insert(u"account"_q, data.account);
	if (!data.participants.isEmpty()) {
		payload.insert(u"participants"_q, data.participants);
	}
	if (!data.phase.isEmpty()) {
		payload.insert(u"phase"_q, data.phase);
	}
	const auto json = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	const auto returned = PyObject_CallMethod(
		runtime,
		"dispatch",
		"ss",
		eventUtf8.constData(),
		json.constData());
	Py_DECREF(runtime);
	if (!returned) {
		gLastError = TakePythonError();
		return result;
	}
	const auto text = FromPyObject(returned);
	Py_DECREF(returned);
	const auto document = QJsonDocument::fromJson(text.toUtf8());
	if (document.isObject()) {
		const auto object = document.object();
		result.text = object.value(u"text"_q).toString(data.text);
		const auto entities = object.value(u"entities"_q).toArray();
		if (entities.size() <= 100) result.entities = entities;
		result.cancelled = object.value(u"cancelled"_q).toBool();
		result.handled = object.value(u"handled"_q).toInt() > 0;
		result.peerId = object.value(u"peer_id"_q).toString(data.peerId);
	}
#else
	Q_UNUSED(event);
#endif
	return result;
}

bool PythonBeforeSend(
		not_null<History*> history,
		QString &text,
		QJsonArray &entities,
		FullMsgId replyId,
		QString topicRootId) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started || !gRuntime->active || gRuntime->inSend
		|| text.isEmpty() || !CurrentHookInterest().beforeSend) {
		return true;
	}
	// A reply produced by a command must not trigger that command recursively.
	gRuntime->inSend = true;
	const auto reset = gsl::finally([] { gRuntime->inSend = false; });
	auto data = PluginPythonEvent();
	data.peerId = QString::number(qint64(history->peer->id.value));
	data.topicRootId = topicRootId;
	data.outgoing = true;
	data.account = AccountIndex(&history->session());
	data.phase = u"pre"_q;
	data.participants = Participants(history, replyId);
	for (const auto &event : { u"send_message_hook"_q, u"message_outgoing"_q }) {
		data.text = text;
		const auto result = PythonDispatch(event, data);
		if (result.cancelled || (result.text != text && result.text.trimmed().isEmpty())) {
			return false;
		}
		// Preserve tags through observers, discard stale offsets after rewrites.
		if (result.text != text || !result.entities.isEmpty()) {
			entities = result.entities;
		}
		text = result.text;
	}
#else
	Q_UNUSED(history);
	Q_UNUSED(text);
	Q_UNUSED(entities);
	Q_UNUSED(replyId);
	Q_UNUSED(topicRootId);
#endif
	return true;
}

void PythonChatOpened(not_null<Data::Thread*> thread) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started || !gRuntime->active
		|| !CurrentHookInterest().chatOpened) return;
	const auto history = thread->owningHistory();
	const auto controller = ActiveController();
	if (!controller || &controller->session() != &history->session()) return;
	auto data = PluginPythonEvent();
	data.peerId = QString::number(qint64(history->peer->id.value));
	data.topicRootId = QString::number(qint64(thread->topicRootId().bare));
	data.account = AccountIndex(&history->session());
	PythonDispatch(u"chat_opened"_q, data);
#else
	Q_UNUSED(thread);
#endif
}

void ShowPythonAdapter(const QString &id) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (const auto plugin = LoadedPlugin(id)) {
		ShowAdapter(id, plugin->generation);
	}
#else
	Q_UNUSED(id);
#endif
}

rpl::producer<bool> PythonSettingsChanges(const QString &id) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (const auto plugin = LoadedPlugin(id); plugin && plugin->instance) {
		return plugin->settingsChanges.events();
	}
#else
	Q_UNUSED(id);
#endif
	return rpl::single(false);
}

QJsonObject PythonSettings(const QString &id, const QJsonObject &request) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (const auto plugin = LoadedPlugin(id); plugin && plugin->instance) {
		return InvokeDesktop(*plugin, request);
	}
#else
	Q_UNUSED(id);
	Q_UNUSED(request);
#endif
	return { { u"error"_q, u"Плагин отключён или перезагружен."_q } };
}

std::vector<DesktopMenuItem> by_utf8xbot_86244(
		HistoryItem *item,
		Data::Thread *chat,
		ThreadMenu location) {
	auto result = std::vector<DesktopMenuItem>();
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started || (!gRuntime->active && !chat)) return result;
	const auto message = (item != nullptr);
	const auto menu = message ? 1 : !chat ? 0 : (location == ThreadMenu::Chat) ? 2 : 3;
	const auto chatPeer = chat ? qint64(chat->owningHistory()->peer->id.value) : 0;
	const auto controller = ActiveController();
	const auto session = item ? &item->history()->session()
		: chat ? &chat->owningHistory()->session()
		: controller ? &controller->session() : nullptr;
	if (!session || !controller || &controller->session() != session) return result;
	const auto weak = base::make_weak(session);
	const auto fullId = item ? item->fullId() : FullMsgId();
	const auto contextFor = [=](Main::Session *session, HistoryItem *current) {
		auto context = QJsonObject{ { u"account"_q, AccountIndex(session) } };
		if (menu == 2 || menu == 3) {
			context.insert(u"peer_id"_q, QString::number(chatPeer));
			context.insert(u"topic_root_id"_q,
				QString::number(qint64(chat ? chat->topicRootId().bare : 0)));
		} else if (current) {
			const auto peer = current->history()->peer;
			context.insert(u"peer_id"_q, QString::number(qint64(peer->id.value)));
			context.insert(u"topic_root_id"_q,
				QString::number(peer->isForum() ? qint64(current->topicRootId().bare) : 0));
			context.insert(u"message_id"_q, QString::number(qint64(current->id.bare)));
			context.insert(u"text"_q, current->originalText().text);
			context.insert(u"outgoing"_q, current->out());
		}
		return QJsonDocument(context).toJson(QJsonDocument::Compact);
	};
	const auto lock = GilLock();
	auto listing = QByteArray();
	const auto call = [=](const QString &owner, PyObject *instance, QByteArray token, QByteArray context) {
		const auto value = PyObject_CallMethod(instance, "by_utf8xbot_86243",
			"iss", menu, token.constData(), context.constData());
		if (!value) {
			LogError(u"Plugin menu"_q, owner);
			return QJsonArray();
		}
		const auto text = FromPyObject(value);
		Py_DECREF(value);
		return QJsonDocument::fromJson(text.toUtf8()).array();
	};
	for (const auto &[id, plugin] : gRuntime->plugins) {
		if (!plugin->loaded) continue;
		const auto generation = plugin->generation;
		const auto owner = id;
		if ((menu == 2 || menu == 3) && plugin->adapter == u"local_contact_override"_q
				&& chat->asHistory()
				&& CanRenameLocally(chat->owningHistory()->peer)) {
			const auto peerId = chat->owningHistory()->peer->id;
			result.push_back({
				.label = u"Локальное имя"_q,
				.invoke = [=] {
					const auto active = ActiveController();
					if (!active || &active->session() != weak.get()) return;
					if (const auto peer = active->session().data().peerLoaded(peerId)) {
						EditLocalName(peer, owner, generation);
					}
				},
			});
		}
		if (menu == 2 && (plugin->adapter == u"cubes"_q
				|| plugin->adapter == u"chess"_q || plugin->adapter == u"clicker"_q)) {
			result.push_back({
				.label = (plugin->adapter == u"cubes"_q) ? u"3D-кубики"_q
					: (plugin->adapter == u"clicker"_q) ? u"Альтушка Кликер"_q : u"Шахматы"_q,
				.invoke = [=] {
					const auto active = ActiveController();
					if (active && &active->session() == weak.get()) ShowAdapter(owner, generation);
				},
			});
		}
		if (!plugin->instance || !PyObject_HasAttrString(plugin->instance, "_desktop_items")) {
			continue;
		}
		if (listing.isEmpty()) listing = contextFor(session, item);
		const auto entries = call(owner, plugin->instance, {}, listing);
		for (const auto &entry : entries) {
			const auto row = entry.toArray();
			if (row.size() != 3 || row.at(0).toString().isEmpty()) continue;
			const auto token = row.at(0).toString().toUtf8();
			result.push_back({
				.label = owner.left(24) + u" · "_q + row.at(1).toString().left(64),
				.priority = row.at(2).toInt(),
				.invoke = [=] {
					if (!gRuntime || !gRuntime->started) return;
					const auto lock = GilLock();
					const auto currentPlugin = LoadedPlugin(owner, generation);
					if (!currentPlugin || !currentPlugin->instance) return;
					const auto active = ActiveController();
					if (!active || &active->session() != weak.get()) return;
					const auto session = weak.get();
					const auto current = message ? session->data().message(fullId) : nullptr;
					if (message && (!current || !current->isRegular())) return;
					call(owner, currentPlugin->instance, token, contextFor(session, current));
				},
			});
		}
	}
	std::stable_sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
		return a.priority > b.priority;
	});
#else
	Q_UNUSED(item);
	Q_UNUSED(chat);
	Q_UNUSED(location);
#endif
	return result;
}

QString PythonLastError() {
	return gLastError;
}

} // namespace Plugins
