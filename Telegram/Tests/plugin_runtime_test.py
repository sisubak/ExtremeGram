"""Run the embedded desktop Python API with synthetic callbacks and an in-memory host."""

import json
import re
import sys
import unittest
from pathlib import Path
from types import ModuleType
from unittest.mock import patch


SHIMS = Path(__file__).resolve().parents[1] / "SourceFiles/plugins/plugin_pyshims.cpp"
CPP_SOURCE = SHIMS.read_text(encoding="utf-8")
SOURCE = CPP_SOURCE.replace(')PY" R"PY(', '')


class EmbeddedSourceTest(unittest.TestCase):
    def test_msvc_literal_size(self):
        parts = re.findall(r'R"PY\((.*?)\)PY"', CPP_SOURCE, re.DOTALL)
        self.assertTrue(parts)
        for part in parts:
            self.assertLess(len(part.encode("utf-8")), 16380, part[:80])


def install(name, symbol):
    start = f'const char k{symbol}Module[] = R"PY('
    code = SOURCE.split(start, 1)[1].split(')PY";', 1)[0]
    module = sys.modules[name] = ModuleType(name)
    exec(compile(code, f"{SHIMS}:{name}", "exec"), vars(module))
    return module


class FakeHost(ModuleType):
    def __init__(self):
        super().__init__("_eg_host")
        self.owner = ""
        self.account = 0
        self.peer = 42
        self.topic = 0
        self.logs = []
        self.log = self.logs.append
        self.sent = []
        self.copied = []
        self.copy_text = self.copied.append
        self.pending = []
        self.alerts = []
        self.dismissed = []
        self.allow_dialogs = True
        self.settings = {}
        self.reloads = []
        self.reload_settings = self.reloads.append

    def bind_plugin(self, owner):
        self.owner = owner

    def schedule(self, owner, token, delay):
        self.pending.append((owner, token, delay))

    def show_alert(self, owner, token, options):
        if not self.allow_dialogs or self.owner != owner:
            return False
        self.alerts.append((owner, token, json.loads(options)))
        return True

    def dismiss_alert(self, owner, token):
        self.dismissed.append((owner, token))

    def selected_account(self):
        return self.account

    def active_chat_peer_id(self):
        return self.peer

    def active_chat_topic_root_id(self):
        return self.topic

    def send_text_to(self, peer, text):
        self.sent.append((self.owner, peer, text))
        return True

    def send_text_to_topic(self, peer, topic, text):
        self.sent.append((self.owner, peer, topic, text))
        return True

    def send_text(self, text):
        self.sent.append((self.owner, None, text))
        return False

    def get_setting(self, owner, key, default):
        return self.settings.get((owner, key), default)

    def set_setting(self, owner, key, value):
        self.settings[owner, key] = value

    def set_all_settings(self, owner, settings):
        for key, value in json.loads(settings).items():
            self.set_setting(owner, key, json.dumps(value))


class PluginRuntimeTest(unittest.TestCase):
    def setUp(self):
        self.host = FakeHost()
        modules = patch.dict(sys.modules, _eg_host=self.host)
        modules.start()
        self.addCleanup(modules.stop)
        self.runtime = install("_eg_runtime", "Runtime")
        self.api = install("base_plugin", "BasePlugin")
        self.client = install("client_utils", "ClientUtils")
        self.tgnet = install("org.telegram.tgnet", "TelegramTgnet")
        self.messenger = install("org.telegram.messenger", "TelegramMessenger")
        self.android = install("android_utils", "AndroidUtils")
        extera = install("extera_utils", "ExteraUtils")
        extera.text_formatting = install(
            "extera_utils.text_formatting", "ExteraUtilsTextFormatting")
        install("plugin_settings", "PluginSettings")
        self.ui = install("ui", "Ui")
        self.ui.settings = install("ui.settings", "UiSettings")
        self.ui.alert = install("ui.alert", "UiAlert")
        self.plugin = self.api.BasePlugin()._eg_setup("demo", "", "", "demo")

    def context(self):
        return self.runtime.plugin_id(), self.host.owner

    def dispatch(self, event, **payload):
        return json.loads(self.runtime.dispatch(event, json.dumps(payload)))

    def unload(self):
        # The host unregisters hooks and pending tasks even if plugin cleanup fails.
        self.runtime.bind_plugin(self.plugin.id)
        try:
            self.plugin._invoke_plugin_unload()
        finally:
            self.runtime.unregister_hooks(self.plugin.id)

    def load_example(self, name, owner):
        path = SHIMS.parents[3] / "plugins/examples" / name
        self.runtime.bind_plugin(owner)
        module = sys.modules[owner] = ModuleType(owner)
        module.__file__ = str(path)
        self.runtime.execute_plugin(module, path.read_bytes())
        self.assertEqual(module.__id__, owner)
        cls = self.api.BasePlugin._findPluginClass(module)
        self.assertIsNotNone(cls)
        self.plugin = cls()._eg_setup(owner, str(path), str(path.parent), module.__name__)
        self.plugin._invoke_plugin_load(False)
        self.runtime.bind_plugin("")

    def test_base_plugin_exports_method_hook(self):
        from base_plugin import MethodHook
        self.assertIs(MethodHook, self.api.BaseHook)

    def test_word_count_example_menu_settings_and_local_command(self):
        owner = "example.word_count"
        self.load_example("word_count/word_count.py", owner)
        chat = dict(account=0, peer_id="123")
        self.assertEqual(self.menu(1, text="", **chat), [])
        text = "Привет, мир!"
        (token, label, _), = self.menu(1, text=text, **chat)
        self.assertEqual(label, "Count words")
        self.menu(1, token, text=text, **chat)
        plugin, alert, options = self.host.alerts.pop()
        self.assertEqual((plugin, options["message"]), (owner, "Words: 2"))
        self.runtime.finish_alert(plugin, alert, -1)
        page = self.settings()
        switch, = page["rows"]
        self.settings("change", page["page"], switch["token"], value=True)
        self.settings("close", page["page"])
        event = "send_message_hook"
        self.assertFalse(self.dispatch(event, text=".counter", **chat)["cancelled"])
        self.assertTrue(self.dispatch(event, text=".count hello world", **chat)["cancelled"])
        plugin, alert, options = self.host.alerts.pop()
        self.assertEqual(options["message"], "Words: 2\nCharacters: 11")
        self.assertEqual(self.context(), ("", ""))
        self.unload()
        self.runtime.finish_alert(plugin, alert, -1)
        self.assertFalse(self.dispatch(event, text=".count", **chat)["cancelled"])
        self.assertEqual(self.host.alerts, [])
        self.assertEqual(self.host.sent, [])

    def test_hello_example_replies_only_to_matching_incoming_messages(self):
        owner = "com.extremegram.hello"
        self.load_example("hello_plugin/hello.plugin", owner)
        chat = dict(account=0, peer_id="123")
        self.dispatch("message_outgoing", text="/hello", **chat)
        self.dispatch("message_incoming", text="hi", **chat)
        self.assertEqual(self.host.sent, [])
        self.dispatch("message_incoming", text=" /hello ", **chat)
        self.unload()
        self.dispatch("message_incoming", text="/hello", **chat)
        self.assertEqual(self.host.sent, [(owner, 123, "Hello from ExtremeGram Desktop")])

    def test_class_discovery_with_metadata_after_class_and_local_base(self):
        module = sys.modules["demo"] = ModuleType("demo")
        exec("""
from base_plugin import BasePlugin
class Common(BasePlugin): pass
class RealPlugin(Common): pass
__name__ = 'Demo with a late title'
""", vars(module))
        self.assertIs(self.api.BasePlugin._findPluginClass(module), module.RealPlugin)
        other = sys.modules["other"] = ModuleType("other")
        other.RealPlugin = module.RealPlugin
        self.assertIsNone(self.api.BasePlugin._findPluginClass(other))

    def test_title_keeps_dataclasses_and_annotations_bound_to_their_module(self):
        module = sys.modules["demo"] = ModuleType("demo")
        module.__file__ = "/tmp/тест.plugin"
        source = """from __future__ import annotations
from base_plugin import BasePlugin
from dataclasses import dataclass
from typing import ClassVar
__name__ = "My title"
@dataclass
class Options:
    default: ClassVar[str] = "text"
    number: int = 2
class Demo(BasePlugin):
    def label(self):
        return __name__
"""
        self.runtime.execute_plugin(module, source.encode("utf-8-sig"))
        self.assertEqual(module.Options.__module__, "demo")
        self.assertEqual(module.Options(5).number, 5)
        self.assertIs(self.api.BasePlugin._findPluginClass(module), module.Demo)
        self.assertEqual(module.Demo().label(), "My title")
        self.assertNotIn("My title", sys.modules)
        self.assertEqual(self.api.BasePlugin.__module__, "base_plugin")

    def test_module_level_hooks_work_without_a_plugin_class(self):
        module = sys.modules["demo"] = ModuleType("demo")
        exec("""
from base_plugin import register_hook
__name__ = 'Uppercase'
@register_hook("message_incoming")
def uppercase(message):
    return message.text.upper()
""", vars(module))
        base = self.api.BasePlugin
        self.assertIs(base._findPluginClass(module), base)
        self.assertEqual(self.dispatch("message_incoming", text="hello")["text"], "HELLO")
        self.assertIsNone(base._findPluginClass(ModuleType("unused")))
        self.unload()
        self.assertIsNone(base._findPluginClass(module))
        self.assertEqual(self.dispatch("message_incoming", text="hello")["text"], "hello")

    def test_alert_accepts_fragment_activity_without_android_views(self):
        fragment = self.client.get_last_fragment()
        context = fragment.getParentActivity()
        self.assertIsNotNone(context)
        seen = []
        dialog = (self.ui.alert.AlertDialogBuilder(context).set_title("Reset?")
                  .set_positive_button("Reset", lambda: seen.append("reset")))
        self.assertIs(dialog.show(), dialog)
        owner, token, _ = self.host.alerts[-1]
        self.runtime.finish_alert(owner, token, -1)
        self.assertEqual(seen, ["reset"])
        with self.assertRaises(NotImplementedError):
            context.getResources()
        with self.assertRaises(NotImplementedError):
            fragment.getFragmentView()

    def test_alert_choices_restore_owner_and_context_once(self):
        seen = []
        dialog = (self.ui.alert.AlertDialogBuilder().set_title("🚀 Тест").set_message("yes")
                  .set_positive_button("OK", lambda view, which: seen.append(
                      (view, which, self.context(), self.client.get_hook_account())))
                  .set_on_dismiss_listener(lambda: seen.append("dismiss")).create())
        with self.runtime.account_scope(7, 123):
            self.assertIs(dialog.show(), dialog)
        self.assertIsNone(dialog.show())
        owner, token, options = self.host.alerts[0]
        self.assertEqual(options, {"title": "🚀 Тест", "message": "yes", "positive": "OK",
                                   "cancelable": True})
        self.runtime.bind_plugin("another")
        self.runtime.finish_alert(owner, token + 1, -1)
        self.runtime.finish_alert("another", token, -1)
        self.assertEqual(seen, [])
        self.runtime.finish_alert(owner, token, -1)
        self.runtime.finish_alert(owner, token, -1)
        self.assertEqual(seen, [(dialog, -1, ("demo", "demo"), 7), "dismiss"])
        self.assertEqual(self.context(), ("another", "another"))
        self.assertIsNone(self.client.get_hook_account())

    def test_alert_item_cancel_dismiss_and_failed_display(self):
        seen = []
        dialog = (self.ui.alert.AlertDialogBuilder().set_items(range(200), seen.append)
                  .set_on_cancel_listener(lambda view: seen.append("cancel"))
                  .set_on_dismiss_listener(lambda view: seen.append("dismiss")))
        self.host.allow_dialogs = False
        self.assertIsNone(dialog.show())
        self.host.allow_dialogs = True
        for index in (1, -4, None, -4):
            self.assertIs(dialog.show(), dialog)
            owner, token, options = self.host.alerts[-1]
            self.assertEqual(len(options["items"]), 128)
            if index is None:
                dialog.dismiss()
                self.assertEqual(self.host.dismissed, [(owner, token)])
                index = -4
            self.runtime.finish_alert(owner, token, index)
        self.assertEqual(seen, [1, "dismiss", "cancel", "dismiss", "dismiss", "cancel", "dismiss"])

    def test_telegram_clipboard_requires_dialog_button_and_same_account(self):
        copy = self.messenger.AndroidUtilities.addToClipboard

        def blocked():
            with self.assertRaises(RuntimeError):
                copy("blocked")

        blocked()
        dialog = (self.ui.alert.AlertDialogBuilder()
                  .set_positive_button("Copy", lambda: copy("one"))
                  .set_negative_button("Other", lambda: copy("two"))
                  .set_neutral_button("More", lambda: copy("three"))
                  .set_items(["Item"], blocked)
                  .set_on_cancel_listener(blocked)
                  .set_on_dismiss_listener(blocked))
        for choice in (-1, -2, -3, 0, -4):
            self.assertIs(dialog.show(), dialog)
            self.runtime.finish_alert(*self.host.alerts[-1][:2], choice)
            blocked()
        self.assertIs(dialog.show(), dialog)
        self.host.account = 1
        with self.assertRaises(RuntimeError):
            self.runtime.finish_alert(*self.host.alerts[-1][:2], -1)
        blocked()
        self.assertEqual(self.host.copied, ["one", "two", "three"])

    def test_alert_discard_unload_and_reopen_reject_stale_tokens(self):
        seen = []
        dialog = self.ui.alert.AlertDialogBuilder().set_negative_button("No", seen.append)
        dialog.show()
        owner, first, _ = self.host.alerts[-1]
        self.runtime.discard_alert(owner)
        dialog.show()
        _, second, _ = self.host.alerts[-1]
        self.runtime.finish_alert(owner, first, -2)
        self.unload()
        self.runtime.finish_alert(owner, second, -2)
        self.assertEqual(seen, [])
        self.assertFalse(self.runtime._ALERTS)

    def test_alert_failing_listener_can_open_another_without_retry(self):
        seen = []

        def fail(view, choice):
            seen.append(choice)
            self.ui.alert.AlertDialogBuilder().set_positive_button("OK", lambda: seen.append(1)).show()
            raise TypeError("inside the listener")

        self.ui.alert.AlertDialogBuilder().set_neutral_button("Later", fail).show()
        owner, first, _ = self.host.alerts[-1]
        with self.assertRaisesRegex(TypeError, "inside the listener"):
            self.runtime.finish_alert(owner, first, -3)
        _, second, _ = self.host.alerts[-1]
        self.runtime.finish_alert(owner, second, -1)
        self.assertEqual(seen, [-3, 1])

    def test_lifecycle_events_are_ordered_and_cleanup_survives_errors(self):
        events = []

        def app(event):
            events.append(event)
            if event == self.api.AppEvent.PAUSE:
                raise RuntimeError("pause failed")

        self.plugin.on_plugin_load = lambda: events.append("load")
        self.plugin.on_app_event = app
        self.plugin.on_plugin_unload = lambda: events.append("unload")
        self.plugin.register_cleanup(lambda: events.append("cleanup"))
        self.plugin._invoke_plugin_load(True)
        self.plugin._app_event(self.api.AppEvent.RESUME)
        self.unload()
        self.assertEqual(events, ["load", "app_start", "app_pause", "app_resume",
                                  "app_stop", "unload", "cleanup"])
        self.assertIn("RuntimeError", self.host.logs[0])
        self.assertNotIn("pause failed", self.host.logs[0])
        events.clear()
        self.plugin._eg_setup("demo", "", "", "demo")
        self.plugin.on_plugin_load = lambda: 1 / 0
        with self.assertRaises(ZeroDivisionError):
            self.plugin._invoke_plugin_load(False)
        self.unload()
        self.assertEqual(events, ["unload"])

    def test_profile_actions_and_chat_opened_are_scoped(self):
        events = []
        self.plugin.chat_opened_hook = lambda event: events.append(
            (event.account, event.peer_id, self.client.get_hook_account()))
        self.plugin.add_hook("chat_opened")
        self.plugin.add_menu_item(self.api.MenuItemData(
            self.api.MenuItemType.PROFILE_ACTION_MENU, "Details",
            lambda ctx: events.append((ctx["account"], ctx["peer_id"], self.client.get_hook_account()))))
        for menu in (0, 1, 2):
            self.assertEqual(self.menu(menu), [])
        token = self.menu(3)[0][0]
        self.dispatch("chat_opened", account=3, peer_id="35")
        self.menu(3, token, account=3, peer_id="35")
        self.unload()
        self.menu(3, token, account=3, peer_id="35")
        self.assertEqual(self.dispatch("chat_opened")["handled"], 0)
        self.assertEqual(events, [(3, 35, 3), (3, "35", 3)])
        self.assertIsNone(self.client.get_hook_account())

    def test_host_can_skip_unused_events_and_phases(self):
        event = "message_outgoing"
        checks = self.runtime.has_hooks
        self.assertFalse(checks(event))
        self.runtime.register_hook(event, lambda message: None)
        self.assertTrue(checks(event, "pre"))
        self.assertFalse(checks(event, "post"))
        self.assertFalse(checks("message_incoming"))
        self.runtime.register_hook(event, lambda message: None, mode="after", plugin="other")
        self.assertTrue(checks(event, "post"))
        self.runtime.unregister_hooks("demo")
        self.assertTrue(checks(event))
        self.assertFalse(checks(event, "pre"))
        self.runtime.unregister_hooks("other")
        self.assertFalse(checks(event, "post"))

    def test_hook_phases_priority_errors_and_nested_context(self):
        calls = []

        @self.api.after("message_incoming", priority=100)
        def after(message):
            calls.append(("after", message.text, self.context()))
            return False

        @self.api.register_hook("message_incoming")
        def first(message):
            self.dispatch("nested", number=7)
            calls.append(("first", message.text, self.context()))
            return message.text + "!"

        self.runtime.bind_plugin("other")

        @self.api.register_hook("nested")
        def nested(data):
            calls.append(("nested", data["number"], self.context()))

        @self.api.replace("message_incoming")
        def second(message):
            calls.append(("second", message.text, self.context()))

        @self.api.register_hook(name="message_incoming", priority=10)
        def failure(message):
            calls.append(("error", message.message_id, self.context()))
            raise RuntimeError("broken hook")

        self.runtime.bind_plugin("caller")
        result = self.dispatch("message_incoming", phase="pre", message_id="5", text="hi")
        demo, other = ("demo", "demo"), ("other", "other")
        self.assertEqual(calls, [("error", 5, other), ("nested", 7, other),
                                 ("first", "hi", demo), ("second", "hi!", other)])
        self.assertEqual(result["handled"], 3)
        self.assertEqual(result["text"], "hi!")
        self.assertEqual(len(self.host.logs), 1)
        self.assertIn("other", self.host.logs[0])
        self.assertIn("RuntimeError", self.host.logs[0])
        self.assertNotIn("broken hook", self.host.logs[0])
        self.assertEqual(self.context(), ("caller", "caller"))
        calls.clear()
        result = self.dispatch("message_incoming", phase="post", text="sent")
        self.assertEqual(calls, [("after", "sent", demo)])
        self.assertFalse(result["cancelled"])
        self.assertEqual(self.context(), ("caller", "caller"))

    def test_private_message_and_source_are_absent_from_diagnostics(self):
        @self.api.register_hook("message_incoming")
        def failed(message):
            raise ValueError("do not log this line " + message.text)

        @self.api.register_hook("other")
        def other(data):
            raise ValueError(data["text"])

        for event in ("message_incoming", "other"):
            self.dispatch(event, text="private payload")
            report = self.host.logs[-1]
            self.assertIn("demo", report)
            self.assertIn(event, report)
            self.assertRegex(report, r"ValueError.+[0-9]")
            self.assertNotIn("private payload", report)
            self.assertNotIn("do not log this line", report)
            self.assertNotIn(__file__, report)

    def test_send_hooks_modify_final_and_cancel(self):
        calls = []
        strategy = self.api.HookStrategy

        def modify(account, params):
            calls.append((account, params.account, params.peer, params.message, self.context()))
            params.message += "!"
            return self.api.HookResult(strategy.MODIFY)

        def finish(account, params):
            updated = self.client.SendMessageParams(peer=params.peer, message=params.message.upper())
            return self.api.HookResult(strategy.MODIFY_FINAL, params=updated)

        other = self.api.BasePlugin()._eg_setup("other", "", "", "other")
        other.on_send_message_hook = finish
        other.add_on_send_message_hook()
        self.plugin.on_send_message_hook = modify
        self.plugin.add_on_send_message_hook(priority=20)
        event = "send_message_hook"
        self.runtime.register_hook(event, lambda msg: False, priority=-1)
        result = self.dispatch(event, account=3, peer_id="9007199254740993", text="hi")
        self.assertEqual(calls, [(3, 3, 9007199254740993, "hi", ("demo", "demo"))])
        self.assertEqual(result["text"], "HI!")
        self.assertEqual(result["peer_id"], "9007199254740993")
        self.assertEqual(result["handled"], 2)
        self.assertFalse(result["cancelled"])
        self.assertEqual(self.context(), ("other", "other"))
        self.plugin.on_send_message_hook = lambda *_: self.api.HookResult(strategy.CANCEL)
        result = self.dispatch(event, text="stop")
        self.assertEqual(result["handled"], 1)
        self.assertTrue(result["cancelled"])
        self.assertEqual(result["text"], "stop")
        self.assertEqual(self.context(), ("other", "other"))
        self.assertEqual(self.host.logs, [])

    def test_send_hook_cannot_change_the_destination_for_other_handlers(self):
        seen = []

        def change(account, params):
            params.peer = 51
            params.account = 1
            params.message += "!"
            return self.api.HookResult(self.api.HookStrategy.MODIFY)

        self.plugin.on_send_message_hook = change
        self.plugin.add_on_send_message_hook(priority=10)
        event = "send_message_hook"
        self.runtime.register_hook(event, lambda msg: seen.append((msg.peer_id, msg.account, msg.text)))
        result = self.dispatch(event, account=2, peer_id="42", text="ok")
        self.assertEqual(seen, [(42, 2, "ok!")])
        self.assertEqual(result["peer_id"], "42")

    def test_send_message_routes_params_caption_and_active_chat(self):
        params = self.client.SendMessageParams(peer="42", message="**Привет**")
        self.assertTrue(self.client.send_message(params, parse_mode="markdown"))
        self.assertTrue(self.client.send_message({"peer": 17, "caption": "<b>A &amp; B</b>"}, "html"))
        self.assertFalse(self.client.send_message({"message": "active"}))
        self.assertFalse(self.client.send_message(self.client.SendMessageParams(message="here")))
        self.assertFalse(self.client.send_message(self.client.SendMessageParams(peer=0, message="no")))
        self.assertFalse(self.client.send_message({"peer": "0", "message": "no"}))
        self.assertEqual(self.host.sent, [("demo", 42, "Привет"), ("demo", 17, "A & B"),
                                         ("demo", None, "active"), ("demo", None, "here")])

    def telegram_event(self, peer, **overrides):
        data = dict(account=0, peer_id=str(peer), message_id="123", text=".test", participants={
            "self": {"id": "1", "first_name": "Me"},
            "sender": {"id": "2", "username": "sender"},
            "reply": {"id": "3", "first_name": "Target"},
            "reply_id": 42,
        })
        return dict(data, **overrides)

    def test_telegram_updates_deduplicate_and_remove_subscriptions(self):
        calls, independent = [], []
        self.plugin.on_update_hook = lambda *args: calls.append(args)
        self.plugin.add_hook("TL_update", match_substring=True)
        self.plugin.add_hook("TL_updateShortMessage")
        self.plugin.add_hook("TL_updateShortChatMessage")
        self.plugin.add_hook("TL_updateNewMessage")
        self.assertFalse(self.runtime.has_hooks("message_incoming", "pre"))
        self.runtime.register_hook("message_incoming", independent.append, plugin="demo")
        self.runtime.bind_plugin("previous")

        def receive(peer):
            self.dispatch("message_incoming", **self.telegram_event(peer))

        chat, channel = (1 << 48) + 7, (2 << 48) + 7
        receive(chat)
        receive(channel)
        self.plugin.remove_hook("TL_update")
        receive(2)
        self.plugin.remove_hook("TL_updateNewMessage")
        receive(2)
        receive(chat)
        receive(channel)
        self.plugin.remove_hook("TL_updateShortMessage")
        self.plugin.remove_hook("TL_updateShortChatMessage")
        receive(chat)
        self.assertEqual(len(independent), 7)
        self.assertFalse(self.runtime.has_hooks("message_incoming", "post"))
        self.assertEqual([name for name, account, update in calls], [
            "TL_updateNewMessage", "TL_updateNewChannelMessage", "TL_updateNewMessage",
            "TL_updateShortMessage", "TL_updateShortChatMessage"])
        for name, account, update in calls:
            self.assertEqual(account, 0)
            self.assertIsInstance(update, getattr(self.tgnet.TLRPC, name))
            message = update if "Short" in name else update.message
            self.assertEqual((message.id, message.message, message.out, message.reply_to_msg_id),
                             (123, ".test", False, 42))
        group, channel, user, short_user, short_group = (row[2] for row in calls)
        self.assertEqual(group.message.peer_id.chat_id, 7)
        self.assertEqual(group.message.from_id.user_id, 2)
        self.assertEqual(channel.message.peer_id.channel_id, 7)
        self.assertEqual(user.message.peer_id.user_id, 2)
        self.assertEqual(short_user.user_id, 2)
        self.assertEqual((short_group.chat_id, short_group.from_id), (7, 2))
        self.assertEqual(self.context(), ("previous", "previous"))
        self.assertEqual(self.host.logs, [])

    def test_roleplay_updates_require_opt_in_and_an_active_account(self):
        calls = []
        self.plugin._eg_setup("roleplay_plugin", "", "", "roleplay_plugin")
        self.plugin.on_update_hook = lambda *args: calls.append(args)
        self.plugin.add_hook("TL_updateNewMessage")
        self.assertFalse(self.runtime.has_hooks("message_incoming"))
        data = self.telegram_event(2)
        self.dispatch("message_incoming", **data)
        self.assertEqual(calls, [])
        self.plugin.set_setting("owner_only", False)
        self.assertTrue(self.runtime.has_hooks("message_incoming"))
        for change in (dict(account=1), dict(outgoing=True), dict(text=""), dict(participants={}),
                       dict(participants={"self": {"id": 1}, "sender": {"id": 1}}),
                       dict(participants={"sender": {"id": (2 << 48) + 9}})):
            with self.subTest(change=change):
                self.dispatch("message_incoming", **dict(data, **change))
                self.assertEqual(calls, [])
        self.dispatch("message_incoming", **data)
        self.assertEqual(len(calls), 1)
        self.plugin.set_setting("owner_only", True)
        self.assertFalse(self.runtime.has_hooks("message_incoming"))
        self.plugin.import_settings({"owner_only": False})
        self.assertTrue(self.runtime.has_hooks("message_incoming"))
        self.plugin.remove_hook("TL_updateNewMessage")
        self.assertFalse(self.runtime.has_hooks("message_incoming"))
        self.assertEqual(self.host.logs, [])

    def test_telegram_send_hook_exposes_only_event_participants_and_reply(self):
        client = self.client
        calls = []

        def send(account, params):
            calls.append((account, params, client.get_user_config(), client.get_messages_controller(0),
                          client.get_messages_storage(), client.get_messages_storage(1)))

        self.plugin.on_send_message_hook = send
        self.plugin.add_on_send_message_hook()
        peer = (1 << 48) + 7
        data = self.telegram_event(peer)
        self.dispatch("send_message_hook", **data)
        self.plugin.remove_hook("on_send_message_hook")
        self.dispatch("send_message_hook", **data)
        (account, params, config, controller, storage, other), = calls
        self.assertEqual((account, params.peer, params.from_id), (0, -7, 1))
        self.assertTrue(params.entities.add("entry"))
        self.assertEqual((params.entities.size(), params.entities.get(0)), (1, "entry"))
        self.assertEqual(config.getClientUserId(), 1)
        self.assertEqual(config.getCurrentUser().first_name, "Me")
        self.assertEqual(controller.getUser(2).username, "sender")
        self.assertEqual(controller.getUser(3).first_name, "Target")
        self.assertIsNone(controller.getUser(4))
        self.assertIsNone(other.getUser(2))
        self.assertIsNone(other.getMessage(-7, 42))
        reply = params.replyToMsg.messageOwner
        self.assertIsInstance(reply, self.tgnet.TLRPC.Message)
        self.assertEqual((reply.id, reply.peer_id.chat_id, reply.from_id.user_id), (42, 7, 3))
        self.assertEqual(storage.getMessage(-7, 42), reply)
        self.assertEqual(storage.getMessage(peer, 42), reply)
        self.assertIsNone(storage.getMessage(-8, 42))
        self.assertIsNone(storage.getMessage(-7, 43))
        self.assertIsNone(client.get_user_config().getCurrentUser())
        self.assertEqual(self.host.logs, [])

    def test_telegram_deferred_replies_keep_event_peer_topic_and_participants(self):
        client = self.client
        calls = []

        def later():
            calls.append((client.get_messages_controller().getUser(2).username,
                          client.get_messages_storage().getMessage(-7, 42).from_id.user_id,
                          client.send_text(-7, "reply"), client.send_text(-8, "unknown group"),
                          client.send_text(9, "private"), client.send_text(-7, "wrong", account=1)))

        def send(account, params):
            client.run_on_ui_thread(later)
            self.ui.alert.AlertDialogBuilder().set_positive_button("Send", later).show()

        self.plugin.on_send_message_hook = send
        self.plugin.add_on_send_message_hook()
        self.runtime.bind_plugin("previous")
        channel = (2 << 48) + 7
        self.dispatch("send_message_hook", **self.telegram_event(channel, topic_root_id="81"))
        self.assertIsNone(client.get_messages_controller().getUser(2))
        self.host.peer, self.host.topic = 77, 99
        self.runtime.run_scheduled(*self.host.pending.pop()[:2])
        self.runtime.finish_alert(*self.host.alerts.pop()[:2], -1)
        self.assertEqual(calls, [("sender", 3, True, False, True, False)] * 2)
        self.assertEqual(self.host.sent, [("demo", channel, 81, "reply"), ("demo", 9, "private")] * 2)
        self.assertIsNone(client.get_messages_controller().getUser(2))
        self.assertFalse(client.send_text(-7, "expired"))
        self.assertEqual(self.context(), ("previous", "previous"))
        self.assertEqual(self.host.logs, [])

    def test_account_scopes_follow_nested_hooks_and_fail_closed(self):
        self.host.account = 3
        client = self.client
        self.assertIsNone(client.get_hook_account())
        self.assertEqual(client.get_selected_account(), 3)
        self.assertEqual(self.plugin.client().account, 3)
        self.assertEqual(client.SendMessageParams().account, 3)
        with client.account_scope(0):
            self.assertEqual(client.get_client().account, 0)
            self.assertFalse(client.send_text(42, "wrong"))
            self.assertFalse(client.send_text(42, "wrong", account=3))
            with client.account_scope(3):
                self.assertTrue(client.send_text(42, "right"))
            self.assertEqual(client.get_hook_account(), 0)
        self.assertIsNone(client.get_hook_account())
        self.assertFalse(client.send_message(dict(account=0, peer=42, message="wrong")))
        self.assertFalse(client.get_client(0).send_to_active_chat("wrong"))
        self.assertFalse(client.send_message(client.SendMessageParams(42, "wrong", account=0)))
        self.host.account = -1
        self.assertFalse(client.send_text(42, "locked"))
        self.assertEqual(self.host.sent, [("demo", 42, "right")])

    def test_callbacks_preserve_account_and_peer_after_switch(self):
        client = self.client
        seen = []

        def later():
            seen.append((client.get_hook_account(), client.get_selected_account()))
            client.send_to_active_chat("active")
            client.send_text(42, "explicit")

        @self.api.register_hook("message_incoming")
        def incoming(message):
            self.dispatch("nested", account=4)
            client.run_on_ui_thread(later, 100)

        @self.api.register_hook("nested")
        def nested(data):
            seen.append((client.get_hook_account(), client.get_selected_account()))

        self.host.account = 2
        self.dispatch("message_incoming", account=2, peer_id="42")
        self.plugin.add_menu_item(self.api.MenuItemData(
            self.api.MenuItemType.CHAT_ACTION_MENU, "Later", lambda: client.run_on_queue(later)))
        self.menu(2, self.menu(2)[0][0], account=2, peer_id="42")
        client.run_on_ui_thread(later)
        first, second, third = self.host.pending
        self.host.account = 0
        self.runtime.run_scheduled(*first[:2])
        self.assertEqual(self.host.sent, [])
        self.host.account, self.host.peer = 2, 9
        self.runtime.run_scheduled(*second[:2])
        self.assertEqual(self.host.sent, [("demo", 42, "explicit")])
        self.host.peer = 42
        self.runtime.run_scheduled(*third[:2])
        self.assertEqual(self.host.sent[1:], [("demo", None, "active"), ("demo", 42, "explicit")])
        self.assertEqual(seen, [(4, 2), (2, 0), (2, 2), (2, 2)])
        self.assertIsNone(client.get_hook_account())

    def test_callbacks_preserve_forum_topic_for_active_sends(self):
        client = self.client
        seen = []

        def later():
            seen.append(self.runtime.callback_context())
            client.send_to_active_chat("active")
            client.send_text(42, "explicit")

        @self.api.register_hook("message_incoming")
        def incoming(message):
            client.run_on_ui_thread(later, 100)

        self.host.peer = 42
        self.host.topic = 7
        self.dispatch(
            "message_incoming",
            account=0,
            peer_id="42",
            topic_root_id="7")
        self.assertEqual(self.host.pending[0][2], 100)
        self.runtime.run_scheduled(*self.host.pending[0][:2])
        self.assertEqual(
            self.host.sent,
            [("demo", 42, 7, "active"), ("demo", 42, 7, "explicit")])

        self.host.sent.clear()
        self.host.topic = 8
        self.dispatch(
            "message_incoming",
            account=0,
            peer_id="42",
            topic_root_id="7")
        self.runtime.run_scheduled(*self.host.pending[1][:2])
        self.assertEqual(self.host.sent, [("demo", 42, 7, "explicit")])
        self.assertEqual(seen, [(0, 42, 7), (0, 42, 7)])
        self.assertEqual(self.host.logs, [])

    def test_deferred_callbacks_are_scoped_and_one_shot(self):
        calls = []

        def failure():
            calls.append(self.context())
            raise RuntimeError("timer failed")

        self.android.run_on_ui_thread(lambda: calls.append(self.context()), -10)
        self.client.run_on_queue(failure, 125)
        self.client.run_on_ui_thread(lambda: calls.append(self.context()), 10**9)
        first, second, third = self.host.pending
        self.assertEqual([(owner, delay) for owner, token, delay in self.host.pending],
                         [("demo", 0), ("demo", 125), ("demo", 86400000)])
        self.runtime.bind_plugin("other")
        self.runtime.run_scheduled("other", first[1])
        self.assertEqual(calls, [])
        self.runtime.run_scheduled(*first[:2])
        self.runtime.run_scheduled(*first[:2])
        self.assertEqual(calls, [("demo", "demo")])
        self.assertEqual(self.context(), ("other", "other"))
        with self.assertRaisesRegex(RuntimeError, "timer failed"):
            self.runtime.run_scheduled(*second[:2])
        self.runtime.run_scheduled(*second[:2])
        self.assertEqual(self.context(), ("other", "other"))
        self.runtime.run_scheduled(*third[:2])
        self.assertEqual(calls, [("demo", "demo")] * 3)

    def test_unload_runs_cleanups_and_drops_only_owners_hooks_and_tasks(self):
        calls = []

        def unload():
            calls.append("unload")
            raise RuntimeError("unload error")

        def cleanup():
            calls.append("second")
            raise RuntimeError("cleanup error")

        self.plugin.register_cleanup(lambda: calls.append("first"))
        self.plugin.register_cleanup(cleanup)
        self.plugin.on_plugin_unload = unload
        self.plugin.add_on_send_message_hook()
        self.plugin.ping_hook = lambda data: calls.append("old hook")
        self.plugin.add_hook("ping")
        self.runtime.register_hook("ping", lambda data: calls.append("other hook"), plugin="other")
        self.android.run_on_queue(lambda: calls.append("kept"), 5)
        self.plugin.remove_hook("send_message_hook")
        self.assertEqual(self.dispatch("send_message_hook")["handled"], 0)
        self.assertEqual(self.dispatch("ping")["handled"], 2)
        self.runtime.run_scheduled(*self.host.pending[0][:2])
        self.assertEqual(calls, ["old hook", "other hook", "kept"])
        calls.clear()
        self.runtime.schedule(lambda: calls.append("expired"))
        self.runtime.bind_plugin("other")
        self.runtime.schedule(lambda: calls.append("other timer"))
        with self.assertRaisesRegex(RuntimeError, "unload error"):
            self.unload()
        self.assertFalse(self.plugin.enabled or self.plugin.initialized)
        self.assertIn("RuntimeError", self.host.logs[0])
        self.assertNotIn("cleanup error", self.host.logs[0])
        self.assertEqual(calls, ["unload", "second", "first"])
        calls.clear()
        self.api.BasePlugin()._eg_setup("demo", "", "", "demo")
        self.runtime.schedule(lambda: calls.append("new timer"))
        for owner, token, delay in self.host.pending:
            self.runtime.run_scheduled(owner, token)
        self.assertEqual(self.dispatch("ping")["handled"], 1)
        self.assertEqual(calls, ["other timer", "new timer", "other hook"])

    def test_worker_callbacks_use_stable_module_id_and_reject_unloaded_code(self):
        from contextvars import Context, copy_context
        from functools import partial

        module = sys.modules["demo"] = ModuleType("demo")
        module.__file__ = "demo.py"
        self.runtime.execute_plugin(module, b"""
import _eg_runtime
__name__ = 'A title, not the ID'
seen = []
class Worker:
    def done(self, value=1):
        seen.append((_eg_runtime.plugin_id(), value))
    __call__ = done
""")
        worker = module.Worker()
        for callback in (worker.done, partial(worker.done, 2), worker):
            Context().run(self.runtime.schedule, callback, 5)
            owner, token, delay = self.host.pending[-1]
            self.assertEqual((owner, delay), ("demo", 5))
            self.runtime.run_scheduled(owner, token)
        self.assertEqual(module.seen, [("demo", 1), ("demo", 2), ("demo", 1)])
        saved = copy_context()
        self.runtime.unregister_hooks("demo")
        replacement = sys.modules["demo"] = ModuleType("demo")
        replacement.__file__ = module.__file__
        self.runtime.execute_plugin(replacement, b"def done(): pass")
        with self.assertRaises(RuntimeError):
            Context().run(self.runtime.schedule, worker.done)
        with self.assertRaises(RuntimeError):
            saved.run(self.runtime.schedule, worker.done)
        with self.assertRaises(RuntimeError):
            saved.run(self.runtime.schedule, lambda: None)
        with self.assertRaises(RuntimeError):
            self.runtime.schedule(worker.done)
        self.assertEqual(len(self.host.pending), 3)
        self.runtime.schedule(replacement.done)
        self.assertEqual(len(self.host.pending), 4)

    def test_failed_scheduling_frees_the_pending_slot(self):
        with self.assertRaises(TypeError):
            self.runtime.schedule(None)
        with patch.object(self.host, "schedule", side_effect=RuntimeError("timer refused")):
            with self.assertRaisesRegex(RuntimeError, "timer refused"):
                self.runtime.schedule(lambda: None)
        for _ in range(256):
            self.runtime.schedule(lambda: None)
        with self.assertRaises(RuntimeError):
            self.runtime.schedule(lambda: None)
        self.runtime.run_scheduled(*self.host.pending[0][:2])
        self.runtime.schedule(lambda: None)
        self.assertEqual(len(self.host.pending), 257)

    def menu(self, menu, token="", **context):
        return json.loads(self.plugin.by_utf8xbot_86243(menu, token, json.dumps(context)))

    def test_chat_and_message_menus_isolate_context_and_expire_tokens(self):
        calls = []
        item, kind = self.api.MenuItemData, self.api.MenuItemType

        def clicked(data):
            calls.append((self.context(), data))

        self.plugin.add_menu_item(item(kind.CHAT_ACTION_MENU, " Open\n chat ", clicked, "chat"))
        self.plugin.add_menu_item(item(kind.MESSAGE_CONTEXT_MENU, "Copy", clicked, "copy", priority=7))
        self.assertEqual(self.menu(0), [])
        (chat, label, _), = self.menu(2)
        self.assertEqual(label, "Open chat")
        (message, label, priority), = self.menu(1)
        self.assertEqual((label, priority), ("Copy", 7))
        self.runtime.bind_plugin("previous")
        self.menu(1, chat)
        self.menu(2, message)
        self.assertEqual(calls, [])
        peer = dict(account=1, peer_id="123")
        payload = dict(peer, text="Привет", message_id="456", outgoing=True)
        self.menu(2, chat, **peer)
        self.menu(1, message, **payload)
        wrapper = calls[1][1].pop("message")
        self.assertEqual(wrapper.messageText, "Привет")
        self.assertEqual(vars(wrapper.messageOwner), dict(message="Привет", id=456, out=True))
        self.assertEqual(calls, [(("demo", "demo"), peer), (("demo", "demo"), payload)])
        self.assertEqual(self.context(), ("previous", "previous"))
        calls.clear()
        self.plugin.add_menu_item(item(kind.CHAT_ACTION_MENU, "New", lambda: calls.append("new"), "chat"))
        self.assertTrue(self.plugin.remove_menu_item("copy"))
        self.menu(2, chat)
        self.menu(1, message)
        self.assertEqual(calls, [])
        current = self.menu(2)[0][0]
        self.menu(2, current)
        self.unload()
        self.menu(2, current)
        self.assertEqual(calls, ["new"])

    def test_menu_validation_and_limit_allow_replacing_an_existing_item(self):
        item, kind = self.api.MenuItemData, self.api.MenuItemType
        chat = kind.CHAT_ACTION_MENU
        for invalid in (item(chat, "  ", self.fail), item(chat, "Missing", None),
                        item(chat, "Hidden", self.fail, condition="unsupported"),
                        item("unsupported", "Unknown", self.fail)):
            self.assertIsNone(self.plugin.add_menu_item(invalid))
        for index in range(16):
            key = str(index)
            self.assertEqual(self.plugin.add_menu_item(item(chat, key, self.fail, key)), key)
        self.assertIsNone(self.plugin.add_menu_item(item(chat, "Overflow", self.fail, "extra")))
        self.assertEqual(self.plugin.add_menu_item(item(chat, "X" * 100, self.fail, "0")), "0")
        self.assertEqual(len(self.menu(2)), 16)
        self.assertIn("X" * 64, [label for token, label, priority in self.menu(2)])

    def test_menu_conditions_are_scoped_and_rechecked_on_click(self):
        kind = self.api.MenuItemType.MESSAGE_CONTEXT_MENU
        seen, clicked = [], []

        def available(context):
            seen.append((self.context(), self.runtime.current_account(), context["text"]))
            return context["text"].startswith("!")

        def broken():
            raise TypeError("condition failed")

        for name, condition in (("Broken", broken), ("Run", available), ("Global", True),
                                ("Hidden", False), ("Other", lambda: True)):
            self.assertIsNotNone(self.plugin.add_menu_item(self.api.MenuItemData(
                kind, name, clicked.append, condition=condition)))
        self.runtime.bind_plugin("previous")
        payload = dict(account=8, peer_id="7", text="!test")
        rows = self.menu(1, **payload)
        self.assertEqual([row[1] for row in rows], ["Run", "Global", "Other"])
        self.assertEqual(len(self.host.logs), 1)
        token = rows[0][0]
        self.menu(1, token, **dict(payload, text="edited"))
        self.assertEqual(clicked, [])
        self.menu(1, token, **payload)
        self.assertEqual(clicked, [payload])
        self.assertEqual(seen, [(("demo", "demo"), 8, text)
                                for text in ("!test", "edited", "!test")])
        self.assertEqual(self.context(), ("previous", "previous"))
        self.assertIsNone(self.runtime.hook_account())
        self.assertEqual(len(self.host.logs), 1)

    def test_menu_callback_type_error_is_not_retried(self):
        calls = []

        def broken(context=None):
            calls.append(context)
            raise TypeError("callback failed")

        self.plugin.add_menu_item(self.api.MenuItemData(self.api.MenuItemType.MAIN_MENU, "Test", broken))
        self.runtime.bind_plugin("previous")
        with self.assertRaisesRegex(TypeError, "callback failed"):
            self.menu(0, self.menu(0)[0][0], account=1)
        self.assertEqual(calls, [{"account": 1}])
        self.assertEqual(self.context(), ("previous", "previous"))

    def settings(self, action="open", page=None, token=None, **payload):
        request = dict(payload, action=action, page=page, token=token)
        return json.loads(self.plugin._desktop_settings(json.dumps(request)))

    def test_settings_text_red_takes_precedence_over_accent(self):
        ui = self.ui.settings
        seen = []
        self.plugin.create_settings = lambda: [
            ui.Text("Plain"),
            ui.Text("Add", accent=True, on_click=lambda: seen.append("add")),
            ui.Text("Warning", red=True),
            ui.Text("Remove", accent=True, red=True, on_click=lambda: seen.append("remove")),
        ]
        page = self.settings()
        rows = page["rows"]
        self.assertEqual([row.get("style") for row in rows], [None, "accent", "red", "red"])
        self.assertFalse(rows[2]["clickable"])
        for row in (rows[1], rows[3]):
            self.settings("click", page["page"], row["token"])
        self.assertEqual(seen, ["add", "remove"])

    def test_settings_values_callbacks_and_validation(self):
        ui = self.ui.settings
        changes = []

        def changed(value):
            changes.append((value, self.plugin.get_setting("enabled")))

        self.plugin.set_setting("name", "saved")
        self.plugin.create_settings = lambda: [
            ui.Header("Options"), ui.Divider(),
            ui.Switch("enabled", "Enabled", False, on_change=changed),
            ui.Selector("level", "Level", 0, ["Low", "High"]),
            ui.Input("name", "Name", default="default"),
            ui.EditText("memo", "Memo", multiline=True, max_length=3),
            ui.Text("Read only"),
            ui.Selector("empty", "Skip", 0, []), ui.Switch("", "Skip", True), object(),
        ]
        result = self.settings()
        page = result["page"]
        header, divider, switch, selector, name, memo, label = result["rows"]
        self.assertEqual((header["type"], divider["type"]), ("header", "divider"))
        self.assertNotIn("token", header)
        self.assertNotIn("token", divider)
        self.assertFalse(switch["value"])
        self.assertEqual(selector["items"], ["Low", "High"])
        self.assertEqual(name["value"], "saved")
        self.assertEqual((memo["text"], memo["limit"], memo["multiline"]), ("Memo", 3, True))
        self.assertFalse(label["clickable"])
        for row, invalid in ((switch, 1), (selector, True), (selector, -1), (selector, 2),
                             (name, 3), (name, "a" * 4097), (memo, "long"), (label, "x")):
            with self.subTest(kind=row["type"], value=str(invalid)[:8]), self.assertRaises(ValueError):
                self.settings("change", page, row["token"], value=invalid)
        for row in (switch, selector, name, memo, label):
            with self.subTest(kind=row["type"]), self.assertRaises(ValueError):
                self.settings("click", page, row["token"])
        self.assertEqual(changes, [])
        self.assertEqual(list(self.host.settings), [("demo", "name")])
        expected = [True, 1, "Привет", "a\nb"]
        for row, value in zip((switch, selector, name, memo), expected):
            self.settings("change", page, row["token"], value=value)
        self.assertEqual(changes, [(True, True)])
        reopened = self.settings()["rows"]
        self.assertEqual([row["value"] for row in reopened[2:6]], expected)

    def test_settings_change_separates_callback_failure_from_storage_failure(self):
        def changed(value):
            raise ValueError("private text")

        self.plugin.create_settings = lambda: [self.ui.settings.Input("name", "Name", on_change=changed)]
        opened = self.settings()
        args = ("change", opened["page"], opened["rows"][0]["token"])
        with patch.object(self.host, "set_setting", side_effect=OSError("no space")):
            with self.assertRaises(OSError):
                self.settings(*args, value="failed")
        self.assertFalse(self.host.logs)
        result = self.settings(*args, value="saved")
        self.assertTrue(result["callbackFailed"])
        self.assertEqual(self.plugin.get_setting("name"), "saved")
        self.assertNotIn("private text", str(self.host.logs))
        self.assertIn("ValueError", str(self.host.logs))

    def test_invalid_json_numbers_do_not_replace_settings(self):
        self.plugin.set_setting("threshold", 4)
        for value in (float("nan"), float("inf"), float("-inf")):
            with self.assertRaises(ValueError):
                self.plugin.set_setting("threshold", value)
            with self.assertRaises(ValueError):
                self.runtime.set_all_settings("demo", {"nested": [value]})
            with self.assertRaises(ValueError):
                self.plugin.get_setting("missing", value)
        self.assertEqual(self.plugin.get_setting("threshold"), 4)

    def test_settings_prevent_stale_edits(self):
        self.plugin.create_settings = lambda: [self.ui.settings.Input("name", "Name")]
        first, second = self.settings(), self.settings()
        for text in ("one", "two"):
            self.settings("change", first["page"], first["rows"][0]["token"], value=text)
        result = self.settings("change", second["page"], second["rows"][0]["token"], value="old")
        self.assertTrue(result["conflict"])
        self.assertEqual(self.plugin.get_setting("name"), "two")
        self.assertEqual(self.settings("refresh", second["page"])["rows"][0]["value"], "two")

    def test_nested_settings_pages_scope_tokens_and_expire_on_close_and_unload(self):
        ui = self.ui.settings
        calls = []

        def nested():
            return [ui.Custom(on_click=lambda arg: calls.append(arg)), ui.Input("name", "Name")]

        self.plugin.create_settings = lambda: [
            ui.Text("More", create_sub_fragment=nested),
            ui.Text("Action", on_click=lambda: calls.append("root")),
        ]
        root = self.settings()
        factory, action = root["rows"]
        self.assertTrue(factory["clickable"])
        sub = self.settings("click", root["page"], factory["token"])
        custom, name = sub["rows"]
        self.assertNotEqual(root["page"], sub["page"])
        self.assertTrue(custom["clickable"])
        with self.assertRaises(ValueError):
            self.settings("click", root["page"], custom["token"])
        self.settings("click", sub["page"], custom["token"])
        self.settings("close", sub["page"])
        with self.assertRaises(ValueError):
            self.settings("change", sub["page"], name["token"], value="expired")
        self.settings("click", root["page"], action["token"])
        self.unload()
        with self.assertRaises(ValueError):
            self.settings("click", root["page"], action["token"])
        self.assertEqual(calls, [None, "root"])
        self.assertEqual(self.host.settings, {})

    def test_settings_reload_for_conditional_rows_and_subpages(self):
        ui = self.ui.settings
        self.plugin.set_setting("more", False, reload_settings=True)
        self.assertEqual(self.host.reloads, [])

        def group():
            return [ui.Text("Description" if self.plugin.get_setting("more") else "Hidden")]

        def page():
            controls = [ui.Text("Open", create_sub_fragment=group),
                        ui.Switch("more", "More", False,
                                  on_change=lambda value: self.plugin.set_setting(
                                      "extra", value, reload_settings=True))]
            return controls + ([ui.Input("detail", "Details")] if self.plugin.get_setting("more") else [])

        self.plugin.create_settings = page
        root = self.settings()
        first, switch = root["rows"]
        sub = self.settings("click", root["page"], first["token"])
        self.assertEqual(sub["rows"][0]["text"], "Hidden")
        self.settings("change", root["page"], switch["token"], value=True)
        self.assertEqual(self.host.reloads, ["demo"])
        refreshed = self.settings("refresh", root["page"])
        self.assertEqual(refreshed["page"], root["page"])
        self.assertEqual(refreshed["rows"][2]["text"], "Details")
        self.assertEqual(self.settings("refresh", sub["page"])["rows"][0]["text"], "Description")
        with self.assertRaises(ValueError):
            self.settings("change", root["page"], switch["token"], value=False)
        self.settings("close", sub["page"])
        with self.assertRaises(ValueError):
            self.settings("refresh", sub["page"])
        self.settings("close", root["page"])
        self.plugin.reload_settings()
        self.assertEqual(self.host.reloads, ["demo"])

    def test_settings_page_and_row_limits(self):
        ui = self.ui.settings
        self.plugin.create_settings = lambda: [
            ui.Selector("choice", "Choice", 999, list(range(200))),
            *[ui.Header("Label")] * 200,
        ]
        root = self.settings()
        self.assertEqual(len(root["rows"]), 128)
        selector = root["rows"][0]
        self.assertEqual(len(selector["items"]), 128)
        self.assertEqual(selector["value"], 127)
        with self.assertRaises(ValueError):
            self.settings("change", root["page"], selector["token"], value=128)
        for _ in range(16):
            self.settings()
        with self.assertRaises(ValueError):
            self.settings("change", root["page"], selector["token"], value=1)
        self.assertEqual(self.host.settings, {})


if __name__ == "__main__":
    unittest.main()
