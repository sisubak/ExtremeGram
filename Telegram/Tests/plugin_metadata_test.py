"""Run with python3 Telegram/Tests/plugin_metadata_test.py [plugin-folder | type_flow_exteraflow.plugin].

Only the project's embedded shims execute. All plugin fixtures are parsed as data.
"""

import argparse
import json
import sys
import tempfile
import tokenize
import unittest
from pathlib import Path
from types import ModuleType
from unittest.mock import patch


SHIMS = Path(__file__).resolve().parents[1] / "SourceFiles/plugins/plugin_pyshims.cpp"
SOURCE = SHIMS.read_text(encoding="utf-8").replace(')PY" R"PY(', '')


def shim(name, symbol):
    start = f'const char k{symbol}Module[] = R"PY('
    source = SOURCE.split(start, 1)[1].split(')PY";', 1)[0]
    module = ModuleType(name)
    exec(compile(source, f"{SHIMS}:{name}", "exec"), vars(module))
    return module


PARSER = shim("extera_utils.metadata_parser", "ExteraUtilsMetadataParser")
read = PARSER.get_metadata
FLOW = "type_flow_exteraflow"
CLICKER = "altushka_clicker_pg"
QT_RELEASES = {
    "no_auto_play": "2.0", "plugins_command_scanner": "1.0.1",
    "download_eta": "1.0.0", "dancing_frog": "2.4", "wpm_test": "Alpha",
    "shareui_dkta_fixed": "1.9",
    "local_contact_override": "7.0.0",
    "edit_mode": "6.9",
}
DURATIONS = [45, 65, 85, 110, 150, 200, 270]
STYLES = list("abcdefghijkl")
PROFILES = {
    FLOW: ("flow", "TypeFlowPlugin", "SmoothTextWatcher", ()),
    CLICKER: ("clicker", "AltushkaClickerPlugin", "TC", (
        "on_plugin_load", "handle_click", "_buy_upgrade", "_buy_card", "_update_fever",
        "_open_lucky_box", "_passive_loop", "_do_prestige", "_refresh_daily_quests")),
    "no_auto_play": ("no_auto_play", "NoAutoPlay", "AutoNextHook", (
        "on_plugin_load", "create_settings", "should_stop_track_autoplay", "should_stop_voice_autoplay")),
    "download_eta": ("download_eta", "DownloadEtaPlugin", "DownloadStats", (
        "on_plugin_load", "create_settings", "_before_progress_download", "_build_label",
        "_after_create_loading_layout")),
    "shareui_dkta_fixed": ("shareui_dkta_fixed", "ShareuiDktaFixed", "CancelLoadingHook", (
        "on_plugin_load", "on_plugin_unload", "create_settings", "_sync_wake_lock", "_has_active_downloads")),
    "dancing_frog": ("dancing_frog", "DancingFrogPlugin", "_FrogInstance", (
        "on_plugin_load", "create_settings", "_create_frog_view", "_start_walking", "_walk_frame")),
    "wpm_test": ("wpm_test", "WpmTestPlugin", "PyTextWatcher", (
        "create_settings", "_show_wpm_dialog", "_open_wpm_test", "_get_duration", "_get_word_list")),
    "local_contact_override": ("local_contact_override", "LocalContactOverridePlugin", "_CacheHook", (
        "on_plugin_load", "create_settings", "_show_editor", "_save_override", "_reset_override")),
    "edit_mode": ("edit_mode", "EditModePlugin", "LayoutProxy", (
        "on_plugin_load", "on_plugin_unload", "create_settings", "_build_inspector_controls",
        "_hide_selected_element_instant", "_quick_save_position", "_restore_all_views")),
    "plugins_command_scanner": ("command_scanner", "PluginCommandsScanner", "CustomTextWatcher", (
        "on_plugin_load", "refresh_commands_cache", "show_interactive_menu", "attach_watcher")),
    "chess_game": ("chess", "ChessPlugin", "Game", (
        "on_plugin_load", "on_send_message_hook", "_open_game", "_load_game", "_stats")),
    "kubicki": ("cubes", "Hybrid3DCubesPlugin", "ActivityResultHook", (
        "on_plugin_load", "on_plugin_unload")),
    "boykisser_meow": ("pet", "BoykisserMeowPlugin", "_BoykisserInstance", (
        "on_plugin_load", "create_settings", "on_send_message_hook")),
}


def sample(owner):
    _, plugin, helper, methods = PROFILES[owner]
    source = (
        'raise AssertionError("Plugin executed during metadata preview")\n'
        'from android.animation import Animator\n'
        f'__id__ = {owner!r}\n'
        f'class {helper}: pass\n'
        f'class {plugin}(BasePlugin):\n    pass\n'
    )
    for method in methods:
        source += f"    def {method}(self): pass\n"
    if owner == FLOW:
        source += f"SPEED_DURATIONS_MS = {tuple(DURATIONS)!r}\nTYPE_STYLE_LABELS_RU = {STYLES!r}\n"
    elif owner in QT_RELEASES:
        source += f'__version__ = {QT_RELEASES[owner]!r}\n'
        if owner == "no_auto_play":
            source += 'class CleanupPlayerHook: pass\n'
    elif owner == CLICKER:
        source += '__version__ = "2.0"\nDEFAULT_GAME_DATA = {}\nCARDS_DATA = {}\nBOOSTERS = {}\n'
    return source


class PluginMetadataTest(unittest.TestCase):
    fixture = None

    def assertProfile(self, owner, metadata):
        self.assertEqual(metadata["id"], owner)
        self.assertNotIn("android", metadata)
        if owner == FLOW:
            self.assertNotIn("adapter", metadata)
            profile = json.loads(metadata["flow"])
            self.assertEqual(profile["durations"], DURATIONS)
            self.assertEqual(len(profile["styles"]), 12)
        else:
            self.assertNotIn("flow", metadata)
            self.assertEqual(metadata["adapter"], PROFILES[owner][0])

    def test_profiles(self):
        for owner in PROFILES:
            with self.subTest(synthetic=owner):
                self.assertProfile(owner, read("unrelated.plugin", sample(owner).encode()))
        if self.fixture is not None:
            if self.fixture.is_dir():
                fixtures = {owner: self.fixture / f"{owner}.plugin" for owner in PROFILES}
            else:
                fixtures = {FLOW: self.fixture}
            for owner, path in fixtures.items():
                with self.subTest(file=path):
                    self.assertProfile(owner, read(path))

    def test_similar_plugins_are_not_adapters(self):
        for owner, (_, plugin, helper, methods) in PROFILES.items():
            source = sample(owner)
            cases = {
                "other id": source.replace(repr(owner), '"other"'),
                "other class": source.replace(f"class {plugin}(", "class OtherPlugin("),
                "wrong base": source.replace("(BasePlugin)", "(OtherBase)"),
                "missing helper": source.replace(f"class {helper}:", "class OtherHelper:"),
                "id only": f'__id__ = {owner!r}\nfrom android.animation import Animator\n',
            }
            for method in methods:
                cases[method] = source.replace(f"def {method}(", "def other(")
            if owner in QT_RELEASES:
                cases["wrong version"] = source.replace(repr(QT_RELEASES[owner]), '"999"')
            for case, text in cases.items():
                with self.subTest(owner=owner, mismatch=case):
                    metadata = read(f"{owner}.py", text.encode())
                    self.assertNotIn("adapter", metadata)
                    self.assertNotIn("flow", metadata)
                    self.assertEqual(metadata["android"], "android.animation")

    def test_plain_python_lookalikes(self):
        for owner, (_, plugin, helper, _) in PROFILES.items():
            with self.subTest(owner=owner):
                source = sample(owner).replace("from android.animation import Animator", "")
                source = source.replace(f"class {helper}:", "class OtherHelper:")
                source += f'# class {helper}: pass\n'
                source += f'documentation = "class {helper}: pass"\n'
                source += f'__name__ = {plugin!r}\n'
                self.assertEqual(read(f"{owner}.py", source.encode()), {
                    "id": owner, "name": plugin,
                    **({"version": "2.0"} if owner == CLICKER else {}),
                    **({"version": QT_RELEASES[owner]} if owner in QT_RELEASES else {}),
                })

    def test_clicker_requires_matching_release_and_game_tables(self):
        for token in ('"2.0"', 'DEFAULT_GAME_DATA', 'CARDS_DATA', 'BOOSTERS'):
            with self.subTest(token=token):
                data = sample(CLICKER).replace(token, '"2.1"' if token == '"2.0"' else 'other')
                metadata = read("clicker.plugin", data.encode())
                self.assertNotIn("adapter", metadata)
                self.assertEqual(metadata["android"], "android.animation")

    def test_flow_skips_invalid_presets(self):
        for durations, styles in [
            (DURATIONS[:-1], STYLES),
            ([39] + DURATIONS[1:], STYLES),
            (DURATIONS[:-1] + [351], STYLES),
            (DURATIONS, STYLES[:-1]),
            (DURATIONS, STYLES[:-1] + ["x" * 96]),
            (DURATIONS, STYLES[:-1] + [None]),
        ]:
            with self.subTest(durations=durations, styles=styles):
                text = sample(FLOW).replace(repr(tuple(DURATIONS)), repr(durations))
                text = text.replace(repr(STYLES), repr(styles))
                self.assertNotIn("flow", read("other.py", text.encode()))

    def test_python_source_and_preview_do_not_execute(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "example.py"
            marker = path.with_suffix(".executed")
            source = (
                f'__author__ = open({str(marker)!r}, "w").close()\n'
                'raise RuntimeError("no execution")\n'
                'from android_utils import run_on_ui_thread\n'
                '__id__ = "demo"\n'
                '__name__ = "Пример"\n'
                '__requirements__ = ["one", "two"]\n'
                '__min_version__ = "1.0"\n'
                '__adapter__ = "chess"\n__flow__ = "{}"\n'
                'class Other:\n    __id__ = "nested"\n'
            )
            expected = dict(id="demo", name="Пример", requirements="one,two", app_version=">=1.0")
            preview = source.replace("\n", "\r\n").encode("utf-8-sig")
            path.write_bytes(preview)
            self.assertEqual(read(path), expected)
            path.write_bytes(b'__id__ = "other"\r__version__ = "1"')
            self.assertEqual(read(path, preview), expected)
            self.assertEqual(read(path), {"id": "other", "version": "1"})
            self.assertFalse(marker.exists())

    def test_desktop_telegram_imports_and_aliases(self):
        source = (
            '__id__ = "demo"\nraise AssertionError("metadata only")\n'
            'from org.telegram.tgnet import TLRPC as Rpc\n'
            'from org.telegram.messenger import AndroidUtilities\n'
            'def update():\n'
            '    AndroidUtilities.addToClipboard("test")\n'
            '    return (Rpc.Message, Rpc.TL_peerUser, Rpc.TL_peerChat, Rpc.TL_peerChannel,\n'
            '            Rpc.TL_updateNewMessage, Rpc.TL_updateNewChannelMessage,\n'
            '            Rpc.TL_updateShortMessage, Rpc.TL_updateShortChatMessage)\n'
        )
        self.assertEqual(read("demo.plugin", source.encode()), {"id": "demo"})
        mixed = source + 'from android.view import View\n'
        self.assertEqual(read("demo.plugin", mixed.encode())["android"], "android.view")

    def test_unsupported_telegram_imports_still_require_android(self):
        for module, expression in (
                ("tgnet", "*"), ("tgnet", "TLRPC, ConnectionsManager"),
                ("tgnet", "TLRPC as Rpc\ndef update(): return Rpc.TL_updateDeleteMessages"),
                ("messenger", "MessagesController"),
                ("messenger", "AndroidUtilities as Util\nclass Demo:\n    def run(self): Util.dp(1)"),
                ("ui", "ActionBar")):
            name = "org.telegram." + module
            with self.subTest(expression=expression):
                source = f'__id__ = "demo"\nfrom {name} import {expression}\n'
                self.assertEqual(read("demo.plugin", source.encode())["android"], name)

    def test_unicode_and_annotated_metadata(self):
        data = (
            '__description__ = "Первая\u2028вторая"\n'
            '__id__: str = "typed"\n'
            '__name__: str = "Название"\n'
            '__category__: list[str] = ["fun", "chats"]\n'
            '__author__: str\n'
            '__version__: str = compute_version()\n'
        )
        self.assertEqual(read("example.py", data.encode()), {
            "description": "Первая\u2028вторая", "id": "typed",
            "name": "Название", "category": "fun,chats",
        })

    def test_android_class_lookups(self):
        for binding, call, name in (
                ("from java import jclass", "jclass", "android.view.View$OnClickListener"),
                ("from hook_utils import find_class as lookup", "lookup", "org.telegram.ui.LaunchActivity"),
                ("import java as j", "j.jclass", "androidx.core.view.ViewCompat"),
                ("import hook_utils", "hook_utils.find_class", "org.telegram.messenger.FileLoader")):
            with self.subTest(binding=binding):
                source = f'{binding}\nclass Demo(BasePlugin):\n    def on_plugin_load(self): {call}({name!r})\n'
                self.assertEqual(read("demo.plugin", source.encode()), {"android": name})

        source = (
            'from hook_utils import find_class\n'
            'class Demo(BasePlugin):\n'
            '    def on_plugin_load(self):\n'
            '        try: target = find_class("org.telegram.ui.ChatActivity")\n'
            '        except Exception: return\n'
            '        self.hook_all_methods(target, "onResume", self)\n'
        )
        self.assertEqual(read("demo.plugin", source.encode()), {"android": "org.telegram.ui.ChatActivity"})

    def test_optional_and_portable_lookups(self):
        for source in (
                'try:\n    from java import jclass\n    View = jclass("android.view.View")\nexcept ImportError: pass',
                'from java import jclass\ntry: View = jclass("android.view.View")\nexcept Exception: View = None',
                'from hook_utils import find_class\nif is_android: find_class("org.telegram.ui.ChatActivity")',
                'from java import jclass\njclass("java.lang.String")\njclass(variable)\njclass("android_utils.Test")',
                'from other import find_class\nfind_class("android.view.View")',
                'from java import jclass\nlabel = \'jclass("android.view.View")\'',
                'from java import jclass\nfrom org.telegram.tgnet import TLRPC\nmsg = TLRPC.Message()'):
            with self.subTest(source=source):
                self.assertEqual(read("demo.plugin", source.encode()), {})
        for owner in PROFILES:
            with self.subTest(adapter=owner):
                source = sample(owner) + '\nfrom java import jclass\nView = jclass("android.view.View")\n'
                self.assertProfile(owner, read("demo.plugin", source.encode()))

    def test_parse_errors_and_limits(self):
        for data, error in [
            (b'__id__ = "demo"\x00', ValueError),
            (b'__id__ = "\xff"', UnicodeDecodeError),
            (b'__id__ = "demo"\nnot valid syntax', SyntaxError),
            (b'__id__ = [', tokenize.TokenError),
        ]:
            with self.subTest(data=data), self.assertRaises(error):
                read("malformed.py", data)
        with patch.object(PARSER, "MAX_SOURCE_BYTES", 64):
            with self.assertRaisesRegex(ValueError, "too large"):
                read("oversized.plugin", b" " * 65)
        long_value = "x" * PARSER.MAX_STATEMENT_CHARS
        text = f'__description__ = "{long_value}"\n__id__ = "demo"\n'
        self.assertEqual(read("example.py", text.encode()), {"id": "demo"})

    @patch.dict(sys.modules)
    def test_runtime_hooks_and_menus(self):
        runtime = sys.modules["_eg_runtime"] = shim("_eg_runtime", "Runtime")
        api = shim("base_plugin", "BasePlugin")
        plugin = api.BasePlugin()
        plugin.id = "demo"
        events = []
        runtime.bind_plugin("previous")
        for owner in ("demo", "second"):
            runtime.register_hook(
                "message_incoming", lambda message: events.append(runtime.plugin_id()), plugin=owner)
        runtime.dispatch("message_incoming", "{}")
        self.assertEqual(events, ["demo", "second"])
        self.assertEqual(runtime.plugin_id(), "previous")
        runtime.unregister_hooks("demo")
        runtime.dispatch("message_incoming", "{}")
        self.assertEqual(events, ["demo", "second", "second"])
        self.assertEqual(runtime.plugin_id(), "previous")
        runtime.unregister_hooks("second")
        self.assertFalse(runtime.hooks("message_incoming"))
        events.clear()
        kind = api.MenuItemType
        item = api.MenuItemData(kind.MESSAGE_CONTEXT_MENU, "Demo", events.append, "demo", priority=3)
        self.assertEqual(plugin.add_menu_item(item), "demo")
        menu = plugin.by_utf8xbot_86243
        listing = json.loads(menu(1, "", ""))
        self.assertEqual(len(listing), 1)
        self.assertEqual(listing[0][1:], ["Demo", 3])
        self.assertEqual(menu(0, "", ""), "[]")
        token = listing[0][0]
        menu(1, token, '{"text":"test"}')
        menu(1, token, '{"message_id":"12"}')
        self.assertEqual(events, [{"text": "test"}, {"message_id": "12"}])
        self.assertEqual(runtime.plugin_id(), "previous")
        self.assertTrue(plugin.remove_menu_item("demo"))
        menu(1, token, "{}")
        self.assertEqual(len(events), 2)
        self.assertTrue(plugin.add_menu_item(api.MenuItemData(
            kind.DRAWER_MENU, "Start", lambda: events.append(runtime.plugin_id()))))
        drawer = json.loads(menu(0, "", ""))
        menu(0, drawer[0][0], "{}")
        self.assertEqual(events[-1], "demo")
        self.assertEqual(runtime.plugin_id(), "previous")
        self.assertIsNone(plugin.add_menu_item(api.MenuItemData(
            kind.MAIN_MENU, "Hidden", events.append, condition="unsupported")))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fixture", type=Path, nargs="?", help="Plugin directory or Type Flow file")
    PluginMetadataTest.fixture = parser.parse_args().fixture
    unittest.main(argv=sys.argv[:1], verbosity=2)
