#include "plugins/components/python_embed.h"

#include "plugins/plugin_pyshims.h"
#include "tests/test_named_checks.hpp"

namespace {

using namespace Plugins::PythonEmbed;

PyMethodDef Methods[] = {
	{ "hooks_changed", &HostHooksChanged, METH_VARARGS, nullptr },
	{ "shim_source", &HostShimSource, METH_VARARGS, nullptr },
	{ "shim_names", &HostShimNames, METH_NOARGS, nullptr },
	{ nullptr, nullptr, 0, nullptr },
};

QString CheckMessageFormatting() {
	const auto code = R"PY(
from org.telegram.tgnet import TLRPC
from org.telegram.messenger import AndroidUtilities
from java.util import ArrayList
from java import jint
from markdown_utils import parse_markdown
from _eg_runtime import message_entities

assert TLRPC.TL_peerUser(user_id=jint(42)).user_id == 42
assert callable(AndroidUtilities.addToClipboard)
parsed = parse_markdown("🎲 [Ира](tg://user?id=42) *тест* `код` @a_b_c")
assert parsed.text == "🎲 Ира тест код @a_b_c"
entities = ArrayList()
for item in parsed.entities:
    entities.add(item.to_tlrpc_object())
assert message_entities(parsed.entities) == message_entities(entities) == [
    dict(type="mention", offset=3, length=3, user_id="42"),
    dict(type="bold", offset=7, length=4),
    dict(type="code", offset=12, length=3)]
assert not message_entities([dict(type="text_url", offset=0, length=5),
                             dict(type="mention", offset=0, length=5, user_id="-1")])
assert parse_markdown("a_b_c *x").text == "a_b_c *x"
)PY";
	return (PyRun_SimpleString(code) == 0)
		? QString()
		: QStringLiteral("Android imports or message formatting failed");
}

QString CheckModules() {
	for (const auto &name : Plugins::PythonShims::Names()) {
		const auto module = PyImport_ImportModule(name.toUtf8().constData());
		if (!module) {
			return name + QStringLiteral(" ") + TakePythonError();
		}
		Py_DECREF(module);
	}
	return {};
}

QString CheckPlugin() {
	const auto source = QByteArray(R"PY(from __future__ import annotations
from dataclasses import dataclass
import json
from base_plugin import BasePlugin, MenuItemData, MenuItemType
from ui.settings import Header
from extera_utils.metadata_parser import get_metadata
import _eg_runtime as runtime

__name__ = "Название"

@dataclass
class Row:
    label: str = "Demo"

class Demo(BasePlugin):
    def on_plugin_load(self):
        self.add_menu_item(MenuItemData(MenuItemType.MESSAGE_CONTEXT_MENU,
            Row().label, lambda message: setattr(self, "latest", message["text"]),
            condition=lambda message: message["outgoing"]))

    def create_settings(self):
        return [Header(self.latest)]

import sys
module = sys.modules["eg_demo"]
assert __file__ == "/пример/демо.py"
runtime.bind_plugin("eg_demo")
assert get_metadata(__file__, b'__id__ = "eg_demo"')["id"] == "eg_demo"
assert BasePlugin._findPluginClass(module) is Demo
plugin = Demo()._eg_setup("eg_demo", __file__, "", "eg_demo")
plugin._invoke_plugin_load(False)
ctx = json.dumps(dict(text="Привет", outgoing=True, account=2, peer_id="999"))
items = json.loads(plugin.by_utf8xbot_86243(1, "", ctx))
assert items[0][1] == "Demo"
plugin.by_utf8xbot_86243(1, items[0][0], ctx)
page = json.loads(plugin._desktop_settings('{}'))
assert page["rows"][0]["text"] == "Привет"
plugin._invoke_plugin_unload()
runtime.unregister_hooks("eg_demo")
runtime.bind_plugin("")
assert not json.loads(plugin.by_utf8xbot_86243(1, "", ctx))
)PY");
	const auto module = PyImport_AddModule("eg_demo");
	const auto path = ToPyString(QStringLiteral("/пример/демо.py"));
	const auto ok = module && path
		&& PyObject_SetAttrString(module, "__file__", path) == 0
		&& ExecutePlugin(module, source);
	Py_XDECREF(path);
	return ok ? QString() : QStringLiteral("Load failed ") + TakePythonError();
}

QString CheckHookInterest() {
	const auto check = [](const char *code, bool incoming, bool outgoing, bool pre, bool opened) {
		if (PyRun_SimpleString(code) != 0) return false;
		const auto actual = CurrentHookInterest();
		return actual.incoming == incoming && actual.outgoing == outgoing
			&& actual.beforeSend == pre && actual.chatOpened == opened;
	};
	if (!check("import _eg_runtime as rt", false, false, false, false)
		|| !check("rt.register_hook('send_message_hook', str, plugin='a')", false, false, true, false)
		|| !check("rt.register_hook('message_outgoing', str, mode='after', plugin='b')", false, true, true, false)
		|| !check("rt.register_hook('message_incoming', str, mode='after', plugin='b')", true, true, true, false)
		|| !check("rt.register_hook('chat_opened', str, plugin='a')", true, true, true, true)
		|| !check("rt.unregister_hooks('b', 'message_outgoing')", true, false, true, true)
		|| !check("rt.unregister_hooks('a')", true, false, false, false)
		|| !check("rt.unregister_hooks('b')", false, false, false, false)) {
		return QStringLiteral("Incorrect host event subscriptions");
	}
	return {};
}

QString CheckExceptions() {
	const auto module = PyImport_AddModule("eg_errors");
	const auto path = ToPyString(QStringLiteral("/private/fixture.py"));
	const auto ok = module && path && PyObject_SetAttrString(module, "__file__", path) == 0;
	Py_XDECREF(path);
	if (!ok) return QStringLiteral("Setup failed ") + TakePythonError();
	const auto check = [&](const char *source, const QString &expected, bool details) {
		return !ExecutePlugin(module, source) && TakePythonError(details) == expected
			&& !PyErr_Occurred();
	};
	if (!check("def fail():\n    raise ValueError('secret')\nfail()",
			QStringLiteral("ValueError · строка 2"), false)
		|| !check("invalid = ", QStringLiteral("SyntaxError · строка 1"), true)
		|| !check("import eg_missing_test_module",
			QStringLiteral("ModuleNotFoundError · eg_missing_test_module · строка 1"), true)
		|| !check("import eg_missing_test_module",
			QStringLiteral("ModuleNotFoundError · строка 1"), false)) {
		return QStringLiteral("The exception report leaked data or missed the call site");
	}
	return {};
}

} // namespace

int main() {
	auto config = PyConfig();
	PyConfig_InitIsolatedConfig(&config);
	config.install_signal_handlers = 0;
	config.write_bytecode = 0;
	config.site_import = 0;
	const auto status = Py_InitializeFromConfig(&config);
	PyConfig_Clear(&config);
	if (PyStatus_Exception(status)) {
		std::fprintf(stderr, "CPython initialization failed\n");
		return 1;
	}
	if (!RegisterHostModule(Methods) || !RunBootstrap()) {
		std::fprintf(stderr, "Bootstrap failed %s\n", TakePythonError().toUtf8().constData());
		return 1;
	}
	const auto result = Test::NamedChecks::Run({
		{ "Android imports and UTF-16 message formatting", CheckMessageFormatting },
		{ "embedded API imports", CheckModules },
		{ "embedded plugin, menu, settings and unload", CheckPlugin },
		{ "host event subscriptions", CheckHookInterest },
		{ "private diagnostics", CheckExceptions },
	});
	return Py_FinalizeEx() < 0 ? 1 : result;
}
