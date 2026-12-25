/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/components/python_embed.h"

#include "plugins/components/plugin_files.h"
#include "plugins/plugin_pyshims.h"

#include <atomic>

namespace Plugins::PythonEmbed {
namespace {

std::atomic<HookInterest> CurrentHooks = HookInterest();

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


# The desktop registry is fixed for the life of this interpreter. Avoid
# copying shim source and building a new list for every standard import.
_SHIMS = frozenset(_eg_host.shim_names())
_PACKAGES = frozenset(name.rpartition(".")[0] for name in _SHIMS if "." in name)


def _has_shim(name):
    return name in _SHIMS or name in _PACKAGES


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

} // namespace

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
	auto result = utf8 ? QString::fromUtf8(utf8, qsizetype(size)) : QString();
	if (!utf8) PyErr_Clear();
	Py_DECREF(text);
	return result;
}

PyObject *ToPyString(const QString &value) {
	const auto utf8 = value.toUtf8();
	return PyUnicode_FromStringAndSize(utf8.constData(), utf8.size());
}

QString TakePythonError(bool showModule) {
	if (!PyErr_Occurred()) {
		return QString();
	}
#if PY_VERSION_HEX >= 0x030C0000
	const auto value = PyErr_GetRaisedException();
	auto traceback = value ? PyException_GetTraceback(value) : nullptr;
	const auto type = value ? PyObject_Type(value) : nullptr;
#else
	auto type = (PyObject*)nullptr;
	auto value = (PyObject*)nullptr;
	auto traceback = (PyObject*)nullptr;
	PyErr_Fetch(&type, &value, &traceback);
	PyErr_NormalizeException(&type, &value, &traceback);
#endif
	// Avoid formatting the exception. Its message, traceback and source can
	// contain message contents, local paths or values from plugin settings.
	auto result = (type && PyExceptionClass_Check(type))
		? QString::fromUtf8(PyExceptionClass_Name(type)).section(u'.', -1).left(96)
		: QStringLiteral("Python error");
	if (showModule && type && value && PyErr_GivenExceptionMatches(type, PyExc_ImportError)) {
		const auto name = PyObject_GetAttrString(value, "name");
		const auto module = FromPyObject(name);
		Py_XDECREF(name);
		if (Files::ValidId(module)) result += QStringLiteral(" · ") + module;
	}
	while (traceback && PyTraceBack_Check(traceback)) {
		const auto next = PyObject_GetAttrString(traceback, "tb_next");
		if (!next || next == Py_None) {
			Py_XDECREF(next);
			break;
		}
		Py_DECREF(traceback);
		traceback = next;
	}
	const auto line = (type && value && PyErr_GivenExceptionMatches(type, PyExc_SyntaxError))
		? PyObject_GetAttrString(value, "lineno")
		: traceback ? PyObject_GetAttrString(traceback, "tb_lineno") : nullptr;
	if (line && PyLong_Check(line)) {
		const auto number = PyLong_AsLong(line);
		if (number > 0) result += QStringLiteral(" · строка %1").arg(number);
	}
	Py_XDECREF(line);
	Py_XDECREF(type);
	Py_XDECREF(value);
	Py_XDECREF(traceback);
	PyErr_Clear();
	return result;
}

HookInterest CurrentHookInterest() {
	return CurrentHooks.load(std::memory_order_relaxed);
}

PyObject *HostHooksChanged(PyObject *, PyObject *args) {
	int incoming = 0, outgoing = 0, beforeSend = 0, chatOpened = 0;
	if (!PyArg_ParseTuple(args, "pppp", &incoming, &outgoing, &beforeSend, &chatOpened)) {
		return nullptr;
	}
	CurrentHooks.store(HookInterest{
		.incoming = bool(incoming),
		.outgoing = bool(outgoing),
		.beforeSend = bool(beforeSend),
		.chatOpened = bool(chatOpened),
	}, std::memory_order_relaxed);
	Py_RETURN_NONE;
}

PyObject *HostShimSource(PyObject *, PyObject *args) {
	const char *name = nullptr;
	if (!PyArg_ParseTuple(args, "s", &name)) {
		return nullptr;
	}
	const auto source = PythonShims::Module(QString::fromUtf8(name));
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

bool RegisterHostModule(PyMethodDef *methods) {
	static auto definition = PyModuleDef{
		PyModuleDef_HEAD_INIT,
		"_eg_host",
		nullptr,
		-1,
		methods,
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
		if (PyDict_SetItemString(modules, name, module) < 0) {
			Py_DECREF(module);
			return false;
		}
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

bool ExecutePlugin(PyObject *module, const QByteArray &source) {
	const auto runtime = PyImport_ImportModule("_eg_runtime");
	const auto bytes = runtime ? PyBytes_FromStringAndSize(source.constData(), source.size()) : nullptr;
	const auto executed = bytes
		? PyObject_CallMethod(runtime, "execute_plugin", "OO", module, bytes)
		: nullptr;
	Py_XDECREF(bytes);
	Py_XDECREF(runtime);
	if (!executed) {
		return false;
	}
	Py_DECREF(executed);
	return true;
}

} // namespace Plugins::PythonEmbed
