import json
import sys
import tempfile
import types
from pathlib import Path

source = (Path(__file__).resolve().parents[1] / "SourceFiles/plugins/plugin_pyshims.cpp").read_text()
parser = source.split('const char kExteraUtilsMetadataParserModule[] = R"PY(')[1].split(')PY"')[0]
scope = {}
exec(parser, scope)
read = scope["get_metadata"]
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory) / "example.plugin"
    path.write_text('from android.animation import Animator\nraise RuntimeError("no execution")\n')
    assert read(path)["android"] == "android.animation"
    path.write_text('from android_utils import run_on_ui_thread\n__id__ = "demo"\n')
    assert read(path) == {"id": "demo"}
    preview = path.read_bytes().replace(b"\n", b"\r\n")
    path.write_text('__id__ = "other"\n')
    assert read(path, preview) == {"id": "demo"}
    assert read(path) == {"id": "other"}
    path.write_text('from android.animation import Animator\n__id__ = "type_flow_exteraflow"\n')
    assert "flow" not in read(path)
    path.write_text(path.read_text() + """
class TypeFlowPlugin(BasePlugin): pass
class SmoothTextWatcher: pass
SPEED_DURATIONS_MS = (45, 65, 85, 110, 150, 200, 270)
TYPE_STYLE_LABELS_RU = ["a","b","c","d","e","f","g","h","i","j","k","l"]
raise RuntimeError("no execution")
""")
    assert len(json.loads(read(path)["flow"])["styles"]) == 12
runtime = types.ModuleType("_eg_runtime")
sys.modules["_eg_runtime"] = runtime
exec(source.split('const char kRuntimeModule[] = R"PY(')[1].split(')PY"')[0], vars(runtime))
api = types.ModuleType("base_plugin")
exec(source.split('const char kBasePluginModule[] = R"PY(')[1].split(')PY"')[0], vars(api))
plugin = api.BasePlugin()
plugin.id = "demo"
events = []
runtime.bind_plugin("previous")
runtime.register_hook("message_incoming", lambda message: events.append(runtime.plugin_id()), plugin="demo")
runtime.register_hook("message_incoming", lambda message: events.append(runtime.plugin_id()), plugin="second")
runtime.dispatch("message_incoming", "{}")
assert events == ["demo", "second"] and runtime.plugin_id() == "previous"
runtime.unregister_hooks("demo")
runtime.dispatch("message_incoming", "{}")
assert events == ["demo", "second", "second"] and runtime.plugin_id() == "previous"
runtime.unregister_hooks("second")
assert not runtime.hooks("message_incoming")
events.clear()
item = api.MenuItemData(api.MenuItemType.MESSAGE_CONTEXT_MENU, "Demo", events.append, "demo", priority=3)
assert plugin.add_menu_item(item) == "demo"
listing = json.loads(plugin.by_utf8xbot_86243(1, "", ""))
assert len(listing) == 1 and listing[0][1:] == ["Demo", 3]
assert plugin.by_utf8xbot_86243(0, "", "") == "[]"
token = listing[0][0]
plugin.by_utf8xbot_86243(1, token, '{"text":"test"}')
assert events == [{"text": "test"}] and runtime.plugin_id() == "previous"
assert plugin.remove_menu_item("demo")
plugin.by_utf8xbot_86243(1, token, "{}")
assert len(events) == 1
assert plugin.add_menu_item(api.MenuItemData(api.MenuItemType.DRAWER_MENU, "Start", lambda: events.append(runtime.plugin_id())))
drawer = json.loads(plugin.by_utf8xbot_86243(0, "", ""))
plugin.by_utf8xbot_86243(0, drawer[0][0], "{}")
assert events[-1] == "demo" and runtime.plugin_id() == "previous"
assert plugin.add_menu_item(api.MenuItemData(api.MenuItemType.MAIN_MENU, "Hidden", events.append, condition="unsupported")) is None

if len(sys.argv) > 1:
    metadata = read(sys.argv[1])
    assert metadata["id"] == "type_flow_exteraflow"
    profile = json.loads(metadata["flow"])
    assert len(profile["styles"]) == 12
    assert profile["durations"] == [45, 65, 85, 110, 150, 200, 270]
