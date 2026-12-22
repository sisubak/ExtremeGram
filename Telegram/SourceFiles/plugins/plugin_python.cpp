/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_python.h"
#include "lang/lang_keys.h"

#include "plugins/plugin_manager.h"
#include "plugins/components/type_flow.h"
#include "plugins/plugin_pyshims.h"

#include "base/weak_ptr.h"
#include "core/application.h"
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
#include <QtCore/QCryptographicHash>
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
#include <Python.h>
#endif

namespace Plugins {

PluginPythonResult PythonDispatch(
	const QString &event,
	const PluginPythonEvent &data);

namespace {

QString CopyString(const char *value) {
	return value ? QString::fromUtf8(value) : QString();
}

QString gLastError;

QString SanitizeId(const QString &id) {
	static const auto pattern = QRegularExpression(u"[^A-Za-z0-9._-]"_q);
	auto result = id;
	result.replace(pattern, u"_"_q);
	return result.isEmpty() ? u"plugin"_q : result;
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
	const auto entries = QDir(directory).entryInfoList(
		QStringList{ u"*.plugin"_q },
		QDir::Files | QDir::Readable,
		QDir::Name);
	for (const auto &entry : entries) {
		auto info = PythonPluginInfo();
		info.path = entry.absoluteFilePath();
		info.id = entry.completeBaseName();
		auto file = QFile(info.path);
		if (file.open(QIODevice::ReadOnly)) {
			const auto source = QString::fromUtf8(file.readAll());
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

struct PythonPlugin {
	QString id;
	QString path;
	QString name;
	QString version;
	QString author;
	QString description;
	QJsonObject flow;
	QString android;
	QJsonObject settings;
	PyObject *module = nullptr;
	PyObject *instance = nullptr;
	bool enabled = true;
	bool loaded = false;
	QString error;
};

struct PythonRuntime {
	QString directory;
	std::map<QString, std::unique_ptr<PythonPlugin>> plugins;
	QJsonObject approvedHashes;
	QSet<Main::Session*> sessions;
	rpl::lifetime lifetime;
	int generation = 0;
	bool started = false;
	bool inSend = false;
};

std::unique_ptr<PythonRuntime> gRuntime;
PythonPlugin *gCurrentPlugin = nullptr;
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

QString FromPyObject(PyObject *object) {
	if (!object || object == Py_None) {
		return QString();
	}
	const auto text = PyObject_Str(object);
	if (!text) {
		PyErr_Clear();
		return QString();
	}
	auto size = Py_ssize_t(0);
	const auto utf8 = PyUnicode_AsUTF8AndSize(text, &size);
	auto result = utf8 ? QString::fromUtf8(utf8, int(size)) : QString();
	Py_DECREF(text);
	return result;
}

PyObject *ToPyString(const QString &value) {
	const auto utf8 = value.toUtf8();
	return PyUnicode_FromStringAndSize(utf8.constData(), utf8.size());
}

PyObject *ToPyPath(const QString &path) {
	const auto encoded = QFile::encodeName(path);
	return PyUnicode_DecodeFSDefaultAndSize(encoded.constData(), encoded.size());
}

QString TakePythonError() {
	if (!PyErr_Occurred()) {
		return QString();
	}
	auto type = (PyObject*)nullptr;
	auto value = (PyObject*)nullptr;
	auto traceback = (PyObject*)nullptr;
	PyErr_Fetch(&type, &value, &traceback);
	PyErr_NormalizeException(&type, &value, &traceback);
	auto result = FromPyObject(type);
	const auto text = FromPyObject(value);
	if (!text.isEmpty()) {
		result += u": "_q + text;
	}
	if (traceback) {
		const auto module = PyImport_ImportModule("traceback");
		if (module) {
			const auto lines = PyObject_CallMethod(
				module,
				"format_exception",
				"OOO",
				type ? type : Py_None,
				value ? value : Py_None,
				traceback);
			if (lines && PyList_Check(lines)) {
				const auto count = PyList_Size(lines);
				for (auto i = Py_ssize_t(0); i != count; ++i) {
					result += FromPyObject(PyList_GetItem(lines, i));
				}
			}
			Py_XDECREF(lines);
			Py_DECREF(module);
		}
		PyErr_Clear();
	}
	Py_XDECREF(type);
	Py_XDECREF(value);
	Py_XDECREF(traceback);
	return result.trimmed();
}

void LogError(const QString &context) {
	const auto error = TakePythonError();
	if (!error.isEmpty()) {
		LOG(("%1: %2").arg(context, error));
	}
}

PythonPlugin *ResolvePlugin(const char *pluginId) {
	if (!gRuntime) {
		return nullptr;
	}
	if (pluginId && *pluginId) {
		const auto i = gRuntime->plugins.find(QString::fromUtf8(pluginId));
		if (i != gRuntime->plugins.end()) {
			return i->second.get();
		}
	}
	return gCurrentPlugin;
}

QString SettingsPath(const PythonPlugin &plugin) {
	return gRuntime->directory
		+ u"/settings/"_q
		+ SanitizeId(plugin.id)
		+ u".json"_q;
}

void SaveSettings(PythonPlugin &plugin) {
	WriteJsonObject(SettingsPath(plugin), plugin.settings);
}

QJsonValue JsonFromString(const QString &text) {
	const auto document = QJsonDocument::fromJson("[" + text.toUtf8() + "]");
	if (!document.isArray()) {
		return {};
	}
	const auto array = document.array();
	return array.isEmpty() ? QJsonValue() : array.at(0);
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

void AddSysPath(const QString &path) {
	const auto sys = PyImport_ImportModule("sys");
	if (!sys) {
		PyErr_Clear();
		return;
	}
	const auto list = PyObject_GetAttrString(sys, "path");
	if (list) {
		const auto value = ToPyPath(path);
		PyList_Insert(list, 0, value);
		Py_DECREF(value);
		Py_DECREF(list);
	} else {
		PyErr_Clear();
	}
	Py_DECREF(sys);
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
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	gCurrentPlugin = ResolvePlugin(pluginId);
	Py_RETURN_NONE;
}

PyObject *HostPluginId(PyObject *, PyObject *) {
	const auto id = gCurrentPlugin ? gCurrentPlugin->id : QString();
	return ToPyString(id);
}

PyObject *HostPluginDirectory(PyObject *, PyObject *) {
	const auto directory = gRuntime ? gRuntime->directory : QString();
	return ToPyString(directory);
}

PyObject *HostGetSetting(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *key = nullptr;
	const char *fallback = nullptr;
	if (!PyArg_ParseTuple(args, "zzz", &pluginId, &key, &fallback)) {
		return nullptr;
	}
	const auto plugin = ResolvePlugin(pluginId);
	auto value = plugin
		? plugin->settings.value(QString::fromUtf8(key ? key : ""))
		: QJsonValue();
	if (value.isUndefined()) {
		value = JsonFromString(CopyString(fallback));
	}
	return ToPyString(JsonToString(value));
}

PyObject *HostSetSetting(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *key = nullptr;
	const char *value = nullptr;
	if (!PyArg_ParseTuple(args, "zzz", &pluginId, &key, &value)) {
		return nullptr;
	}
	if (const auto plugin = ResolvePlugin(pluginId)) {
		plugin->settings.insert(
			QString::fromUtf8(key ? key : ""),
			JsonFromString(CopyString(value)));
		SaveSettings(*plugin);
	}
	Py_RETURN_NONE;
}

PyObject *HostGetAllSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	const auto plugin = ResolvePlugin(pluginId);
	const auto object = plugin ? plugin->settings : QJsonObject();
	const auto json = QJsonDocument(object).toJson(QJsonDocument::Compact);
	return PyUnicode_FromStringAndSize(json.constData(), json.size());
}

PyObject *HostSetAllSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	const char *settings = nullptr;
	if (!PyArg_ParseTuple(args, "zz", &pluginId, &settings)) {
		return nullptr;
	}
	if (const auto plugin = ResolvePlugin(pluginId)) {
		const auto document = QJsonDocument::fromJson(CopyString(settings).toUtf8());
		plugin->settings = document.isObject() ? document.object() : QJsonObject();
		SaveSettings(*plugin);
	}
	Py_RETURN_NONE;
}

PyObject *HostClearSettings(PyObject *, PyObject *args) {
	const char *pluginId = nullptr;
	if (!PyArg_ParseTuple(args, "z", &pluginId)) {
		return nullptr;
	}
	if (const auto plugin = ResolvePlugin(pluginId)) {
		plugin->settings = {};
		SaveSettings(*plugin);
	}
	Py_RETURN_NONE;
}

Window::SessionController *ActiveController() {
	const auto window = Core::App().activeWindow();
	return window ? window->sessionController() : nullptr;
}

bool SendWithHooks(QString text, qint64 peerId, bool toPeer) {
	auto finalPeerId = peerId;
	const auto hooking = gRuntime && gRuntime->started && !gRuntime->inSend;
	auto data = PluginPythonEvent();
	if (hooking) {
		gRuntime->inSend = true;
		data.peerId = QString::number(peerId);
		data.text = text;
		data.outgoing = true;
		const auto result = PythonDispatch(u"send_message_hook"_q, data);
		if (result.cancelled) {
			gRuntime->inSend = false;
			return false;
		}
		if (!result.text.isEmpty()) {
			text = result.text;
		}
		const auto hookedPeerId = result.peerId.toLongLong();
		if (hookedPeerId) {
			finalPeerId = hookedPeerId;
			toPeer = true;
		}
	}
	const auto sent = toPeer
		? SendTextTo(finalPeerId, text)
		: SendText(text);
	if (hooking) {
		gRuntime->inSend = false;
		if (sent) {
			data.peerId = QString::number(finalPeerId);
			data.text = text;
			data.phase = u"post"_q;
			PythonDispatch(u"send_message_hook"_q, data);
		}
	}
	return sent;
}

PyObject *HostSendText(PyObject *, PyObject *args) {
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "z", &text)) {
		return nullptr;
	}
	const auto sent = SendWithHooks(CopyString(text), 0, false);
	return PyBool_FromLong(sent ? 1 : 0);
}

PyObject *HostSendTextTo(PyObject *, PyObject *args) {
	long long peerId = 0;
	const char *text = nullptr;
	if (!PyArg_ParseTuple(args, "Lz", &peerId, &text)) {
		return nullptr;
	}
	const auto sent = SendWithHooks(CopyString(text), qint64(peerId), true);
	return PyBool_FromLong(sent ? 1 : 0);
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

PyObject *HostShimSource(PyObject *, PyObject *args) {
	const char *name = nullptr;
	if (!PyArg_ParseTuple(args, "z", &name)) {
		return nullptr;
	}
	const auto source = PythonShims::Module(CopyString(name));
	if (source.isEmpty()) {
		Py_RETURN_NONE;
	}
	return PyUnicode_FromStringAndSize(source.constData(), source.size());
}

PyObject *HostShimNames(PyObject *, PyObject *) {
	const auto names = PythonShims::Names();
	const auto count = Py_ssize_t(names.size());
	const auto result = PyList_New(count);
	if (!result) {
		return nullptr;
	}
	for (auto i = Py_ssize_t(0); i != count; ++i) {
		const auto value = ToPyString(names[i]);
		if (!value) {
			Py_DECREF(result);
			return nullptr;
		}
		PyList_SetItem(result, i, value);
	}
	return result;
}

PyMethodDef kHostMethods[] = {
	{ "log", &HostLog, METH_VARARGS, nullptr },
	{ "bind_plugin", &HostBindPlugin, METH_VARARGS, nullptr },
	{ "plugin_id", &HostPluginId, METH_NOARGS, nullptr },
	{ "plugin_directory", &HostPluginDirectory, METH_NOARGS, nullptr },
	{ "get_setting", &HostGetSetting, METH_VARARGS, nullptr },
	{ "set_setting", &HostSetSetting, METH_VARARGS, nullptr },
	{ "get_all_settings", &HostGetAllSettings, METH_VARARGS, nullptr },
	{ "set_all_settings", &HostSetAllSettings, METH_VARARGS, nullptr },
	{ "clear_settings", &HostClearSettings, METH_VARARGS, nullptr },
	{ "send_text", &HostSendText, METH_VARARGS, nullptr },
	{ "send_text_to", &HostSendTextTo, METH_VARARGS, nullptr },
	{ "active_chat_peer_id", &HostActiveChatPeerId, METH_NOARGS, nullptr },
	{ "toast", &HostToast, METH_VARARGS, nullptr },
	{ "contains_telegram_link", &HostContainsTelegramLink, METH_VARARGS, nullptr },
	{ "strip_telegram_links", &HostStripTelegramLinks, METH_VARARGS, nullptr },
	{ "shim_source", &HostShimSource, METH_VARARGS, nullptr },
	{ "shim_names", &HostShimNames, METH_NOARGS, nullptr },
	{ nullptr, nullptr, 0, nullptr },
};

const char kBootstrap[] = R"PY(
import sys
import importlib.abc
import importlib.machinery
import _eg_host

sys.dont_write_bytecode = True

_GENERIC_ROOTS = (
    "java", "javax", "android", "androidx", "com", "org",
    "de", "dalvik", "kotlin", "chaquopy")


class _Unsupported:
    def __init__(self, name):
        self._name = name

    def __getattr__(self, item):
        return _Unsupported(self._name + "." + item)

    def __call__(self, *args, **kwargs):
        raise NotImplementedError(
            "%s is not available on desktop" % self._name)


def _generic_attribute(module_name):
    def __getattr__(name):
        return _Unsupported(module_name + "." + name)
    return __getattr__


def _has_shim(name):
    if _eg_host.shim_source(name) is not None:
        return True
    prefix = name + "."
    return any(entry.startswith(prefix) for entry in _eg_host.shim_names())


def _is_generic(name):
    return name.split(".")[0] in _GENERIC_ROOTS


class _ExtremeGramLoader(importlib.abc.Loader):
    def __init__(self, name):
        self.name = name

    def create_module(self, spec):
        return None

    def exec_module(self, module):
        source = _eg_host.shim_source(self.name)
        if source is None:
            module.__getattr__ = _generic_attribute(self.name)
            return
        module.__file__ = "<extremegram:%s>" % self.name
        exec(compile(source, module.__file__, "exec"), module.__dict__)


class _ExtremeGramFinder(importlib.abc.MetaPathFinder):
    def find_spec(self, fullname, path=None, target=None):
        if not _has_shim(fullname) and not _is_generic(fullname):
            return None
        spec = importlib.machinery.ModuleSpec(
            fullname, _ExtremeGramLoader(fullname), is_package=True)
        spec.submodule_search_locations = []
        return spec


if not any(isinstance(entry, _ExtremeGramFinder) for entry in sys.meta_path):
    sys.meta_path.insert(0, _ExtremeGramFinder())
)PY";

bool RegisterHostModule() {
	static auto definition = PyModuleDef{
		PyModuleDef_HEAD_INIT,
		"_eg_host",
		nullptr,
		-1,
		kHostMethods,
		nullptr,
		nullptr,
		nullptr,
		nullptr,
	};
	const auto module = PyModule_Create(&definition);
	if (!module) {
		return false;
	}
	const auto modules = PyImport_GetModuleDict();
	for (const auto name : { "_eg_host", "py", "eg_host" }) {
		PyDict_SetItemString(modules, name, module);
	}
	Py_DECREF(module);
	return true;
}

bool RunBootstrap() {
	const auto main = PyImport_AddModule("__main__");
	if (!main) {
		return false;
	}
	const auto globals = PyModule_GetDict(main);
	const auto result = PyRun_String(
		kBootstrap,
		Py_file_input,
		globals,
		globals);
	if (!result) {
		return false;
	}
	Py_DECREF(result);
	return true;
}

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
		gInterpreterReady = RegisterHostModule() && RunBootstrap();
		if (!gInterpreterReady) gLastError = TakePythonError();
		gMainThreadState = PyEval_SaveThread();
	}
	if (!gInterpreterReady) {
		LOG(("Python initialization failed: %1").arg(gLastError));
	}
	return gInterpreterReady;
}

void LoadState() {
	const auto object = ReadJsonObject(
		gRuntime->directory + u"/python_state.json"_q);
	gRuntime->approvedHashes = object.value(u"approved"_q).toObject();
}

void SaveState() {
	auto object = QJsonObject();
	object.insert(u"version"_q, 2);
	object.insert(u"approved"_q, gRuntime->approvedHashes);
	WriteJsonObject(gRuntime->directory + u"/python_state.json"_q, object);
}

void ReadMetadata(PythonPlugin &plugin) {
	const auto parser = PyImport_ImportModule("extera_utils.metadata_parser");
	if (!parser) {
		plugin.error = TakePythonError();
		return;
	}
	const auto path = ToPyPath(plugin.path);
	const auto metadata = path
		? PyObject_CallMethod(parser, "get_metadata", "O", path)
		: nullptr;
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
		plugin.android = read("android");
		if (!plugin.android.isEmpty()) {
			plugin.error = u"Требуется Android · %1"_q.arg(plugin.android);
		}
	}
	Py_DECREF(metadata);
}

bool LoadPluginModule(PythonPlugin &plugin, bool approve = false) {
	if (plugin.loaded) {
		return true;
	}
	if (!plugin.android.isEmpty()) return false;
	plugin.error.clear();
	auto file = QFile(plugin.path);
	if (!file.open(QIODevice::ReadOnly)) {
		plugin.error = file.errorString();
		return false;
	}
	const auto source = file.readAll();
	if (source.isEmpty() || file.error() != QFileDevice::NoError) {
		plugin.error = u"Plugin file is empty or unreadable"_q;
		return false;
	}
	const auto digest = QString::fromLatin1(
		QCryptographicHash::hash(source, QCryptographicHash::Sha256).toHex());
	if (!approve && gRuntime->approvedHashes.value(plugin.id).toString() != digest) {
		plugin.error = tr::lng_extremegram_plugin_changed(tr::now);
		return false;
	}
	plugin.settings = ReadJsonObject(SettingsPath(plugin));
	if (!plugin.flow.isEmpty()) {
		Flow::by_utf8xbot_82402(plugin.flow, plugin.settings);
		plugin.loaded = true;
		gRuntime->approvedHashes.insert(plugin.id, digest);
		return true;
	}
	const auto directory = QFileInfo(plugin.path).absolutePath();
	AddSysPath(directory);

	const auto moduleName = plugin.id.toUtf8();
	const auto module = PyModule_New(moduleName.constData());
	if (!module) {
		plugin.error = TakePythonError();
		return false;
	}
	const auto dict = PyModule_GetDict(module);
	const auto pathObject = ToPyPath(plugin.path);
	if (pathObject) {
		PyDict_SetItemString(dict, "__file__", pathObject);
		Py_DECREF(pathObject);
	}
	PyDict_SetItemString(
		PyImport_GetModuleDict(),
		moduleName.constData(),
		module);

	gCurrentPlugin = &plugin;

	auto failed = false;
	PyObject *code = nullptr;
	if (!failed) {
		code = Py_CompileString(
			source.constData(),
			plugin.path.toUtf8().constData(),
			Py_file_input);
		if (!code) {
			failed = true;
			plugin.error = TakePythonError();
		}
	}
	if (!failed) {
		const auto result = PyEval_EvalCode(code, dict, dict);
		Py_DECREF(code);
		if (!result) {
			failed = true;
			plugin.error = TakePythonError();
		} else {
			Py_DECREF(result);
		}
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
			failed = true;
			plugin.error = u"Could not find a BasePlugin subclass"_q;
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
		SetAttribute(instance, "id", plugin.id);
		SetAttribute(instance, "name", plugin.name.isEmpty() ? plugin.id : plugin.name);
		SetAttribute(instance, "version", plugin.version);
		SetAttribute(instance, "author", plugin.author);
		SetAttribute(instance, "description", plugin.description);
		const auto load = PyObject_GetAttrString(instance, "on_plugin_load");
		if (load && PyCallable_Check(load)) {
			const auto result = PyObject_CallObject(load, nullptr);
			if (!result) {
				failed = true;
				plugin.error = TakePythonError();
			} else {
				Py_DECREF(result);
			}
		}
		Py_XDECREF(load);
	}
	if (failed) {
		Py_XDECREF(instance);
		PyDict_DelItemString(PyImport_GetModuleDict(), moduleName.constData());
		PyErr_Clear();
		Py_DECREF(module);
		return false;
	}
	plugin.instance = instance;
	plugin.module = module;
	plugin.loaded = true;
	gRuntime->approvedHashes.insert(plugin.id, digest);
	return true;
}

void UnloadPluginModule(PythonPlugin &plugin) {
	if (!plugin.flow.isEmpty()) {
		if (plugin.loaded) Flow::by_utf8xbot_82402({}, {});
		plugin.loaded = false;
		return;
	}
	if (gCurrentPlugin == &plugin) {
		gCurrentPlugin = nullptr;
	}
	const auto runtime = PyImport_ImportModule("_eg_runtime");
	if (runtime) {
		const auto id = ToPyString(plugin.id);
		const auto result = id
			? PyObject_CallMethod(runtime, "unregister_hooks", "O", id)
			: nullptr;
		Py_XDECREF(result);
		Py_XDECREF(id);
		Py_DECREF(runtime);
	}
	PyErr_Clear();
	if (plugin.instance) {
		const auto unload = PyObject_GetAttrString(
			plugin.instance,
			"_invoke_plugin_unload");
		if (unload && PyCallable_Check(unload)) {
			const auto result = PyObject_CallObject(unload, nullptr);
			if (!result) {
				LogError(u"Plugin unload failed"_q);
			} else {
				Py_DECREF(result);
			}
		}
		Py_XDECREF(unload);
		Py_DECREF(plugin.instance);
		plugin.instance = nullptr;
	}
	if (plugin.module) {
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
	const auto entries = QDir(gRuntime->directory).entryInfoList(
		QStringList{ u"*.plugin"_q },
		QDir::Files | QDir::Readable,
		QDir::Name);
	for (const auto &entry : entries) {
		auto plugin = std::make_unique<PythonPlugin>();
		plugin->path = entry.absoluteFilePath();
		plugin->id = entry.completeBaseName();
		ReadMetadata(*plugin);
		if (gRuntime->plugins.find(plugin->id) != gRuntime->plugins.end()) {
			continue;
		}
		plugin->enabled = plugin->error.isEmpty() && gRuntime->approvedHashes.contains(plugin->id)
			&& LoadPluginModule(*plugin);
		const auto id = plugin->id;
		gRuntime->plugins[id] = std::move(plugin);
	}
}

int AccountIndex(Main::Session *session) {
	if (!session) {
		return 0;
	}
	for (const auto &entry : Core::App().domain().accounts()) {
		if (entry.account.get() == &session->account()) {
			return entry.index;
		}
	}
	return 0;
}

void DispatchItem(Main::Session *session, not_null<HistoryItem*> item) {
	if (!gRuntime || !gRuntime->started || item->isService()) {
		return;
	}
	auto data = PluginPythonEvent();
	data.peerId = QString::number(qint64(item->history()->peer->id.value));
	data.messageId = QString::number(qint64(item->id.bare));
	data.text = item->originalText().text;
	data.outgoing = item->out();
	data.account = AccountIndex(session);
	if (!data.outgoing) {
		const auto from = item->displayFrom();
		data.senderName = from ? from->name() : QString();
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
	if (gRuntime->inSend) {
		return;
	}
	PythonDispatch(u"message_outgoing"_q, data);
	PythonDispatch(u"send_message_hook"_q, data);
}

void AttachSession(Main::Session *session) {
	if (!session || !gRuntime || gRuntime->sessions.contains(session)) {
		return;
	}
	gRuntime->sessions.insert(session);
	const auto generation = gRuntime->generation;
	session->lifetime().add([=] {
		if (gRuntime && gRuntime->generation == generation) {
			gRuntime->sessions.remove(session);
		}
	});
	session->data().newItemAdded()
		| rpl::on_next([=](not_null<HistoryItem*> item) {
			if (item->out()) {
				DispatchItem(session, item);
				return;
			}
			const auto fullId = item->fullId();
			crl::on_main([=] {
				if (!gRuntime
					|| gRuntime->generation != generation
					|| !gRuntime->sessions.contains(session)) {
					return;
				}
				if (const auto item = session->data().message(fullId)) {
					DispatchItem(session, not_null<HistoryItem*>(item));
				}
			});
		}, session->lifetime());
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

void AttachSessions() {
	Core::App().domain().activeSessionChanges()
		| rpl::on_next([](Main::Session *session) {
			AttachSession(session);
		}, gRuntime->lifetime);
	Core::App().domain().accountsChanges()
		| rpl::on_next([] {
			AttachKnownSessions();
		}, gRuntime->lifetime);
	AttachKnownSessions();
}

#endif // TDESKTOP_USE_PYTHON_PLUGINS

} // namespace

PythonPluginInfo by_utf8xbot_82407(const QString &path) {
	auto result = PythonPluginInfo();
	result.path = path;
	result.enabled = false;
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (InitializeInterpreter()) {
		const auto lock = GilLock();
		auto plugin = PythonPlugin();
		plugin.path = path;
		plugin.id = QFileInfo(path).completeBaseName();
		ReadMetadata(plugin);
		result.id = plugin.id;
		result.name = plugin.name;
		result.version = plugin.version;
		result.author = plugin.author;
		result.description = plugin.description;
		result.flow = plugin.flow;
		result.android = plugin.android;
		result.error = plugin.error;
		return result;
	}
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
	LoadState();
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
	{
		const auto lock = GilLock();
		gRuntime->lifetime.destroy();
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

bool PythonLoadPlugin(
		const QString &id,
		const QString &path,
		const QString &directory,
		QString *error) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime && !PythonStart(directory)) {
		if (error) {
			*error = u"Python runtime is not available"_q;
		}
		return false;
	}
	const auto lock = GilLock();
	auto &plugin = gRuntime->plugins[id];
	if (!plugin) {
		plugin = std::make_unique<PythonPlugin>();
		plugin->id = id;
		plugin->path = path;
		ReadMetadata(*plugin);
	} else if (!path.isEmpty()) {
		plugin->path = path;
	}
	plugin->enabled = true;
	const auto result = LoadPluginModule(*plugin);
	plugin->enabled = result;
	if (!result && error) {
		*error = plugin->error;
	}
	return result;
#else
	Q_UNUSED(id);
	Q_UNUSED(path);
	Q_UNUSED(directory);
	if (error) {
		*error = u"Python plugins are not available in this build"_q;
	}
	return false;
#endif
}

void PythonUnloadPlugin(const QString &id) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime) {
		return;
	}
	const auto lock = GilLock();
	const auto i = gRuntime->plugins.find(id);
	if (i != gRuntime->plugins.end()) {
		UnloadPluginModule(*i->second);
	}
#else
	Q_UNUSED(id);
#endif
}

bool PythonPluginLoaded(const QString &id) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime) {
		return false;
	}
	const auto i = gRuntime->plugins.find(id);
	return (i != gRuntime->plugins.end()) && i->second->loaded;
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
	const auto lock = GilLock();
	i->second->enabled = enabled;
	if (enabled) {
		if (!LoadPluginModule(*i->second, true)) {
			i->second->enabled = false;
			return false;
		}
	} else {
		UnloadPluginModule(*i->second);
		gRuntime->approvedHashes.remove(id);
	}
	SaveState();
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
			info.android = plugin->android;
			info.path = plugin->path;
			info.enabled = plugin->enabled;
			info.loaded = plugin->loaded;
			info.error = plugin->error;
			result.push_back(std::move(info));
		}
		return result;
	}
#endif
	return ScanPluginFiles(Directory());
}

PluginPythonResult PythonDispatch(
		const QString &event,
		const PluginPythonEvent &data) {
	auto result = PluginPythonResult();
	result.text = data.text;
	result.peerId = data.peerId;
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started) {
		return result;
	}
	const auto lock = GilLock();
	const auto runtime = PyImport_ImportModule("_eg_runtime");
	if (!runtime) {
		gLastError = TakePythonError();
		return result;
	}
	auto payload = QJsonObject();
	payload.insert(u"peer_id"_q, data.peerId);
	payload.insert(u"message_id"_q, data.messageId);
	payload.insert(u"text"_q, data.text);
	payload.insert(u"sender_name"_q, data.senderName);
	payload.insert(u"outgoing"_q, data.outgoing);
	payload.insert(u"account"_q, data.account);
	if (!data.phase.isEmpty()) {
		payload.insert(u"phase"_q, data.phase);
	}
	const auto json = QJsonDocument(payload).toJson(QJsonDocument::Compact);
	const auto eventUtf8 = event.toUtf8();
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
		result.cancelled = object.value(u"cancelled"_q).toBool();
		result.handled = object.value(u"handled"_q).toInt() > 0;
		result.peerId = object.value(u"peer_id"_q).toString(data.peerId);
	}
#else
	Q_UNUSED(event);
#endif
	return result;
}

void PythonNotifyItem(not_null<HistoryItem*> item) {
#if TDESKTOP_USE_PYTHON_PLUGINS
	DispatchItem(&item->history()->owner().session(), item);
#else
	Q_UNUSED(item);
#endif
}

std::vector<DesktopMenuItem> by_utf8xbot_86244(HistoryItem *item) {
	auto result = std::vector<DesktopMenuItem>();
#if TDESKTOP_USE_PYTHON_PLUGINS
	if (!gRuntime || !gRuntime->started || gRuntime->plugins.empty()) return result;
	const auto lock = GilLock();
	const auto message = (item != nullptr);
	const auto call = [=](PyObject *instance, QByteArray token, QByteArray context) {
		const auto value = PyObject_CallMethod(instance, "by_utf8xbot_86243",
			"iss", int(message), token.constData(), context.constData());
		if (!value) {
			LogError(u"Plugin menu"_q);
			return QJsonArray();
		}
		const auto text = FromPyObject(value);
		Py_DECREF(value);
		return QJsonDocument::fromJson(text.toUtf8()).array();
	};
	for (const auto &[id, plugin] : gRuntime->plugins) {
		if (!plugin->loaded || !plugin->instance) continue;
		const auto entries = call(plugin->instance, {}, {});
		for (const auto &entry : entries) {
			const auto row = entry.toArray();
			if (row.size() != 3 || row.at(0).toString().isEmpty()) continue;
			const auto token = row.at(0).toString().toUtf8();
			const auto owner = id;
			const auto fullId = item ? item->fullId() : FullMsgId();
			const auto weak = base::make_weak(item ? &item->history()->session() : nullptr);
			result.push_back({
				.label = owner.left(24) + u" · "_q + row.at(1).toString().left(64),
				.priority = row.at(2).toInt(),
				.invoke = [=] {
					if (!gRuntime || !gRuntime->started) return;
					const auto lock = GilLock();
					const auto it = gRuntime->plugins.find(owner);
					if (it == gRuntime->plugins.end() || !it->second->loaded
						|| !it->second->instance) return;
					auto context = QJsonObject();
					if (message) {
						const auto session = weak.get();
						if (!session) return;
						const auto current = session->data().message(fullId);
						if (!current) return;
						context.insert(u"account"_q, AccountIndex(session));
						context.insert(u"peer_id"_q, QString::number(qint64(current->history()->peer->id.value)));
						context.insert(u"message_id"_q, QString::number(qint64(current->id.bare)));
						context.insert(u"text"_q, current->originalText().text);
					}
					call(it->second->instance, token, QJsonDocument(context).toJson(QJsonDocument::Compact));
				},
			});
		}
	}
	std::stable_sort(result.begin(), result.end(), [](const auto &a, const auto &b) {
		return a.priority > b.priority;
	});
#else
	Q_UNUSED(item);
#endif
	return result;
}

QString PythonLastError() {
	return gLastError;
}

} // namespace Plugins
