/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_pyshims.h"

namespace Plugins::PythonShims {

const char kRuntimeModule[] = R"PY(
from contextlib import contextmanager
from contextvars import ContextVar
from functools import partial
import json
import sys

try:
    import _eg_host
except ImportError:
    _eg_host = None

CANCEL = object()
MODIFY_FINAL = object()

EVENT_INCOMING = "message_incoming"
EVENT_OUTGOING = "message_outgoing"
EVENT_CHAT_OPENED = "chat_opened"
EVENT_SEND_MESSAGE = "send_message_hook"

MODE_BEFORE = "before"
MODE_REPLACE = "replace"
MODE_AFTER = "after"

PHASE_PRE = "pre"
PHASE_POST = "post"
PHASE_ALL = "all"

HOOKS = {}
_TASKS = {}
_ALERTS = {}
_ORDER = [0]
_plugin_id = ContextVar("plugin_id", default="")
_instance = ContextVar("plugin_instance", default=None)
_account = ContextVar("hook_account", default=None)
_peer = ContextVar("hook_peer", default=0)
_topic_root = ContextVar("hook_topic_root", default=0)
_participants = ContextVar("hook_participants", default=None)
_dialog_button = ContextVar("dialog_button", default=False)
_plugin_dir = ""


def host():
    if _eg_host is None:
        raise RuntimeError("ExtremeGram host is not available")
    return _eg_host


def execute_plugin(module, source):
    import builtins
    namespace = vars(module)
    owner = module.__name__
    namespace["__eg_plugin_id__"] = owner
    instance = namespace["__eg_instance__"] = object()
    if owner == plugin_id():
        _instance.set(instance)
    if b"__name__" in source:
        # Android metadata assigns the title to __name__. Keep that visible
        # to plugin code, but give classes the registered module ID before
        # decorators (e.g. dataclass) try to look them up in sys.modules.
        def build_class(body, name, *bases, **kwargs):
            cls = builtins.__build_class__(body, name, *bases, **kwargs)
            if (isinstance(cls, type) and cls.__module__ != owner
                    and cls.__module__ == namespace.get("__name__")):
                cls.__module__ = owner
            return cls

        namespace["__builtins__"] = dict(vars(builtins), __build_class__=build_class)
    text = source.decode("utf-8-sig")
    exec(compile(text, module.__file__, "exec", dont_inherit=True), namespace)


def bind_plugin(plugin_id, directory=""):
    global _plugin_dir
    owner = plugin_id or ""
    if _eg_host is not None and hasattr(_eg_host, "bind_plugin"):
        _eg_host.bind_plugin(owner)
    _plugin_id.set(owner)
    _instance.set(getattr(sys.modules.get(owner), "__eg_instance__", None))
    if directory:
        _plugin_dir = directory
    return owner


def plugin_id():
    return _plugin_id.get()


def selected_account():
    return int(_eg_host.selected_account()) if hasattr(_eg_host, "selected_account") else 0


def hook_account():
    return _account.get()


def current_account():
    account = hook_account()
    return selected_account() if account is None else account


@contextmanager
def account_scope(account, peer=None, topic_root=None, participants=None):
    peer = int(peer or 0) if peer is not None else _peer.get()
    topic_root = int(topic_root or 0) if topic_root is not None else _topic_root.get()
    account_token = _account.set(int(account) if account is not None else None)
    peer_token = _peer.set(peer)
    topic_token = _topic_root.set(topic_root)
    people_token = _participants.set(participants)
    try:
        yield
    finally:
        _participants.reset(people_token)
        _topic_root.reset(topic_token)
        _peer.reset(peer_token)
        _account.reset(account_token)


def callback_context():
    peer = _peer.get()
    if not peer and hasattr(_eg_host, "active_chat_peer_id"):
        peer = active_chat_peer_id()
    return current_account(), peer, _topic_root.get()


def plugin_directory():
    if _plugin_dir:
        return _plugin_dir
    if _eg_host is not None and hasattr(_eg_host, "plugin_directory"):
        return _eg_host.plugin_directory()
    return ""


def log(message):
    if _eg_host is not None and hasattr(_eg_host, "log"):
        _eg_host.log(str(message))
    else:
        print("[plugin] %s" % message, flush=True)


def log_exception(context, error):
    # Exception messages, source lines and local paths can contain chat data.
    trace = error.__traceback__
    while trace and trace.tb_next:
        trace = trace.tb_next
    line = " at line %d" % trace.tb_lineno if trace else ""
    log("%s failed: %s%s" % (context, type(error).__name__, line))


def _next_order():
    _ORDER[0] += 1
    return _ORDER[0]


def register_hook(event, callback, priority=0, mode=MODE_BEFORE, plugin=None):
    if not callable(callback):
        raise TypeError("hook callback must be callable")
    owner = plugin or _plugin_id.get()
    HOOKS.setdefault(event, []).append({
        "event": event,
        "plugin": owner,
        "callback": callback,
        "priority": int(priority),
        "mode": mode,
        "order": _next_order(),
    })
    HOOKS[event].sort(key=lambda item: (-item["priority"], item["order"]))
    _hooks_changed()
    return callback


def schedule(fn, delay=0):
    if not callable(fn):
        raise TypeError("Expected a callable")
    if not hasattr(_eg_host, "schedule"):
        return fn()
    # Workers may have no context or a copy from an earlier instance. Check
    # both the captured owner and the function's module before scheduling.
    target = fn
    while isinstance(target, partial):
        target = target.func
    namespace = (getattr(target, "__globals__", None)
                 or getattr(target.__call__, "__globals__", {}))
    defined_by = namespace.get("__eg_plugin_id__")
    owner = plugin_id() or defined_by
    module = sys.modules.get(owner)
    instance = getattr(module, "__eg_instance__", None)
    if (not owner or (_instance.get() is not None and _instance.get() is not instance)
            or (defined_by and (owner != defined_by or getattr(module, "__dict__", None) is not namespace))):
        raise RuntimeError("No plugin is active")
    delay = max(0, min(86400000, int(delay or 0)))
    pending = _TASKS.setdefault(owner, {})
    if len(pending) >= 256:
        raise RuntimeError("Too many pending callbacks")
    token = _next_order()
    pending[token] = (fn, (*callback_context(), _participants.get()), instance, delay)
    try:
        host().schedule(owner, token, delay)
    except Exception:
        pending.pop(token, None)
        raise


def alert_pending(owner):
    # A plugin may post the dialog to the UI thread. Timers left over from
    # an earlier confirmation are unrelated to the new dialog.
    return owner in _ALERTS or any(delay == 0 for _, _, _, delay in _TASKS.get(owner, {}).values())


def run_scheduled(owner, token):
    task = _TASKS.get(owner, {}).pop(token, None)
    if task is None:
        return
    callback, context, instance, _ = task
    if instance is not getattr(sys.modules.get(owner), "__eg_instance__", None):
        return
    previous = plugin_id()
    try:
        bind_plugin(owner)
        with account_scope(*context):
            callback()
    finally:
        bind_plugin(previous)


def show_alert(dialog, options):
    owner = plugin_id()
    if not owner or owner in _ALERTS:
        return False
    token = _next_order()
    context = (*callback_context(), _participants.get())
    if not host().show_alert(owner, token, json.dumps(options, ensure_ascii=False)):
        return False
    dialog._dismissed = False
    _ALERTS[owner] = (token, dialog, context)
    return True


def dismiss_alert(dialog):
    owner = plugin_id()
    pending = _ALERTS.get(owner)
    if pending and pending[1] is dialog:
        dialog._dismissed = True
        host().dismiss_alert(owner, pending[0])


def discard_alert(owner):
    _ALERTS.pop(owner, None)


def finish_alert(owner, token, choice):
    pending = _ALERTS.get(owner)
    if not pending or pending[0] != token:
        return
    _, dialog, context = _ALERTS.pop(owner)
    previous = plugin_id()
    try:
        bind_plugin(owner)
        with account_scope(*context):
            dialog._finish(choice)
    finally:
        bind_plugin(previous)


def unregister_hooks(plugin_id, event=None, callback=None):
    if event is None:
        _TASKS.pop(plugin_id, None)
        discard_alert(plugin_id)
    events = [event] if event else list(HOOKS.keys())
    for name in events:
        entries = HOOKS.get(name, [])
        kept = [item for item in entries if item["plugin"] != plugin_id
                or (callback is not None and item["callback"] != callback)]
        if kept:
            HOOKS[name] = kept
        else:
            HOOKS.pop(name, None)
    _hooks_changed()


def _hooks_changed():
    # UI-only plugins need no per-message work on the Qt thread. Update
    # these subscriptions on changes, including cleanup after failed loads.
    if hasattr(_eg_host, "hooks_changed"):
        _eg_host.hooks_changed(
            has_hooks(EVENT_INCOMING),
            has_hooks(EVENT_OUTGOING, PHASE_POST) or has_hooks(EVENT_SEND_MESSAGE, PHASE_POST),
            has_hooks(EVENT_OUTGOING, PHASE_PRE) or has_hooks(EVENT_SEND_MESSAGE, PHASE_PRE),
            has_hooks(EVENT_CHAT_OPENED))


def hooks(event):
    return list(HOOKS.get(event, ()))


def has_hooks(event, phase=""):
    entries = HOOKS.get(event)
    if not entries:
        return False
    if phase == PHASE_PRE:
        return any(entry["mode"] != MODE_AFTER for entry in entries)
    if phase == PHASE_POST:
        return any(entry["mode"] == MODE_AFTER for entry in entries)
    return True


def get_setting(plugin_id, key, default=None):
    raw = host().get_setting(plugin_id or _plugin_id.get(), key, json.dumps(default, allow_nan=False))
    try:
        return json.loads(raw)
    except (TypeError, ValueError):
        return default


def set_setting(plugin_id, key, value):
    return host().set_setting(plugin_id or _plugin_id.get(), key, json.dumps(value, allow_nan=False))


def get_all_settings(plugin_id):
    try:
        return json.loads(host().get_all_settings(plugin_id or _plugin_id.get()) or "{}")
    except (TypeError, ValueError):
        return {}


def set_all_settings(plugin_id, settings):
    return host().set_all_settings(
        plugin_id or _plugin_id.get(),
        json.dumps(dict(settings or {}), allow_nan=False))


def clear_settings(plugin_id):
    return host().clear_settings(plugin_id or _plugin_id.get())


def _can_send(account):
    if not hasattr(_eg_host, "selected_account"):
        return True
    selected = selected_account()
    return (selected >= 0 and hook_account() in (None, selected)
            and (account is None or int(account) == selected))


)PY" R"PY(
def dialog_id(peer):
    # Telegram Desktop stores the chat kind above the low 48 bits. Android
    # uses negative IDs for both kinds of group, so keep the original peer
    # in the event scope to resolve a reply without guessing its type.
    return -(peer & ((1 << 48) - 1)) if peer >> 48 in (1, 2) else peer


def message_entities(entities):
    result = []
    for item in entities:
        if len(result) >= 100:
            break
        if not isinstance(item, dict):
            from markdown_utils import RawEntity
            if not isinstance(item, RawEntity):
                continue
            item = item.to_tlrpc_object()
        kind, start, size = item.get("type"), item.get("offset"), item.get("length")
        if (kind not in ("bold", "italic", "strike", "underline", "spoiler", "code", "mention")
                or type(start) is not int or type(size) is not int
                or not 0 <= start < 2**31 or not 0 < size < 2**31):
            continue
        entity = {"type": kind, "offset": start, "length": size}
        if kind == "mention":
            uid = str(item.get("user_id", ""))
            if not uid.isdecimal() or len(uid) > 15 or not 0 < int(uid) < (1 << 48):
                continue
            entity["user_id"] = uid
        result.append(entity)
    return sorted(result, key=lambda entity: entity["offset"])


def send_text_to(peer, text, account=None, entities=None, reply=None):
    if not _can_send(account):
        return False
    peer = int(peer)
    if peer < 0:
        if peer != dialog_id(_peer.get()):
            return False
        peer = _peer.get()
    if not peer:
        return False
    topic_root = _topic_root.get() if peer == _peer.get() else 0
    if reply is not None:
        reply_id = getattr(getattr(reply, "messageOwner", None), "id", 0)
        if (peer != _peer.get() or not reply_id or not hasattr(_eg_host, "send_formatted")
                or reply_id != int((_participants.get() or {}).get("reply_id", 0))):
            return False
        return bool(host().send_formatted(peer, topic_root, str(text),
                                         json.dumps(message_entities(entities or ())), reply_id))
    if entities and hasattr(_eg_host, "send_formatted"):
        return bool(host().send_formatted(peer, topic_root, str(text), json.dumps(message_entities(entities))))
    if (topic_root and int(peer) == int(_peer.get())
            and hasattr(_eg_host, "send_text_to_topic")):
        return bool(host().send_text_to_topic(peer, topic_root, str(text)))
    return bool(host().send_text_to(peer, str(text)))


def send_text_active(text, account=None):
    if not _can_send(account):
        return False
    peer = _peer.get()
    topic_root = _topic_root.get()
    if peer and hasattr(_eg_host, "active_chat_peer_id") and int(peer) != active_chat_peer_id():
        return False
    if (topic_root and hasattr(_eg_host, "active_chat_topic_root_id")
            and topic_root != int(host().active_chat_topic_root_id())):
        return False
    if (peer and topic_root and hasattr(_eg_host, "send_text_to_topic")):
        return bool(host().send_text_to_topic(peer, topic_root, str(text)))
    return host().send_text(str(text))


def active_chat_peer_id():
    return host().active_chat_peer_id()


def toast(text):
    return host().toast(str(text))


class ArrayList(list):
    def add(self, item):
        self.append(item)
        return True

    def get(self, index):
        return self[index]

    def size(self):
        return len(self)


class Message:
    __slots__ = (
        "peer_id", "message_id", "text", "sender_name",
        "outgoing", "account", "deleted", "entities", "formatted_text")

    def __init__(self, data):
        self.peer_id = int(data.get("peer_id") or 0)
        self.message_id = int(data.get("message_id") or 0)
        self.text = data.get("text") or ""
        self.sender_name = data.get("sender_name") or ""
        self.outgoing = bool(data.get("outgoing"))
        self.account = int(data.get("account") or 0)
        self.deleted = False
        self.entities = []
        self.formatted_text = None

    def to_dict(self):
        return {
            "text": self.text,
            "entities": self.entities if self.text == self.formatted_text else [],
            "deleted": self.deleted,
            "peer_id": str(self.peer_id),
        }


def _bind_entry(entry):
    owner = entry.get("plugin") or ""
    if owner and owner != plugin_id():
        bind_plugin(owner)


def _selected(entries, phase):
    if phase == PHASE_PRE:
        return [entry for entry in entries if entry["mode"] != MODE_AFTER]
    if phase == PHASE_POST:
        return [entry for entry in entries if entry["mode"] == MODE_AFTER]
    return (
        [entry for entry in entries if entry["mode"] != MODE_AFTER]
        + [entry for entry in entries if entry["mode"] == MODE_AFTER]
    )


def _dispatch_message(event, data):
    message = Message(data)
    phase = data.get("phase") or PHASE_ALL
    cancelled = False
    handled = 0
    for entry in _selected(hooks(event), phase):
        handled += 1
        _bind_entry(entry)
        try:
            if entry["mode"] == MODE_AFTER:
                entry["callback"](message)
                continue
            result = entry["callback"](message)
            if result is CANCEL or result is False:
                cancelled = True
                break
            if result is MODIFY_FINAL:
                break
            if isinstance(result, str):
                message.text = result
        except Exception as error:
            log_exception("hook %s of %s" % (event, entry["plugin"]), error)
    result = message.to_dict()
    result["cancelled"] = cancelled
    result["handled"] = handled
    return json.dumps(result)


def dispatch(event, data_json):
    previous = plugin_id()
    try:
        data = json.loads(data_json) if data_json else {}
        with account_scope(
                data.get("account", hook_account()),
                data.get("peer_id"),
                data.get("topic_root_id"), data.get("participants")):
            return _dispatch(event, data)
    finally:
        if plugin_id() != previous:
            bind_plugin(previous)


def _dispatch(event, data):
    if event in (
            EVENT_INCOMING, EVENT_OUTGOING,
            EVENT_SEND_MESSAGE, EVENT_CHAT_OPENED):
        return _dispatch_message(event, data)
    entries = hooks(event)
    for entry in entries:
        _bind_entry(entry)
        try:
            entry["callback"](data)
        except Exception as error:
            log_exception("hook %s of %s" % (event, entry["plugin"]), error)
    return json.dumps({"handled": len(entries)})
)PY";

const char kSdkVersionModule[] = R"PY(
__version__ = "1.4.6.5"
version = (1, 4, 6, 5)
version_str = __version__
__beta__ = False
beta = __beta__


class SafeModeImporter:
    I = True
    E = False
    IS_OLD_VERSION = False

    @classmethod
    def c(cls):
        return None

    @staticmethod
    def find_spec(fullname, path=None, target=None):
        return None


Z = SafeModeImporter()
X = type("X", (), {"BUILD_VERSION": 0})
)PY";

// Keep each raw literal below MSVC's 16 KiB limit. Adjacent literals
// concatenate without changing the embedded Python source or line numbers.
const char kBasePluginModule[] = R"PY(
import inspect

import _eg_runtime
from _eg_runtime import CANCEL
from _eg_runtime import EVENT_SEND_MESSAGE
from _eg_runtime import HOOKS
from _eg_runtime import MODE_AFTER
from _eg_runtime import MODE_BEFORE
from _eg_runtime import MODE_REPLACE


class HookPriority:
    LOWEST = -100
    LOW = -50
    NORMAL = 0
    HIGH = 50
    HIGHEST = 100


class HookStrategy:
    CANCEL = "CANCEL"
    MODIFY = "MODIFY"
    DEFAULT = "DEFAULT"
    MODIFY_FINAL = "MODIFY_FINAL"


class HookResult:
    def __init__(
            self,
            strategy=HookStrategy.DEFAULT,
            request=None,
            response=None,
            update=None,
            updates=None,
            error=None,
            params=None):
        self.strategy = strategy
        self.request = request
        self.response = response
        self.update = update
        self.updates = updates
        self.error = error
        self.params = params


class PluginError(Exception):
    def __init__(self, message, plugin_id=None):
        super().__init__(message)
        self.plugin_id = plugin_id


class AppEvent:
    START = "app_start"
    STOP = "app_stop"
    PAUSE = "app_pause"
    RESUME = "app_resume"


class MenuItemType:
    MESSAGE_CONTEXT_MENU = "message_context_menu"
    DRAWER_MENU = "drawer_menu"
    MAIN_MENU = "main_menu"
    CHAT_ACTION_MENU = "chat_action_menu"
    PROFILE_ACTION_MENU = "profile_action_menu"


class MenuItemData:
    def __init__(
            self,
            menu_type,
            text,
            on_click,
            item_id=None,
            icon=None,
            subtext=None,
            condition=None,
            priority=0,
            on_long_click=None):
        self.menu_type = menu_type
        self.text = text
        self.on_click = on_click
        self.item_id = item_id
        self.icon = icon
        self.subtext = subtext
        self.condition = condition
        self.priority = priority
        self.on_long_click = on_long_click


class BaseHook:
    def __init__(self, plugin=None, before=None, after=None):
        self.plugin = plugin
        self.before = before
        self.after = after

    def before_hooked_method(self, param):
        if self.before:
            self.before(param)

    def after_hooked_method(self, param):
        if self.after:
            self.after(param)


MethodHook = BaseHook


class BasePlugin:
    def __init__(self):
        self.id = ""
        self.name = ""
        self.description = ""
        self.author = ""
        self.version = ""
        self.icon = None
        self.min_version = ""
        self.requirements = []
        self.enabled = False
        self.initialized = False
        self.error_message = None
        self._hooks = []
        self._cleanups = []
        self._directory = ""
        self._path = ""

    def _eg_setup(self, plugin_id, path, directory, module_name):
        self.id = plugin_id
        self.name = getattr(self, "name", "") or module_name
        self.__dict__.setdefault("_hooks", [])
        self.__dict__.setdefault("_cleanups", [])
        self.enabled = True
        self.initialized = True
        self._path = path
        self._directory = directory
        _eg_runtime.bind_plugin(plugin_id, directory)
        return self

    @classmethod
    def _findPluginClass(cls, module):
        import sys
        owner = _eg_runtime.plugin_id()
        local = bool(owner) and sys.modules.get(owner) is module
        # The SDK also uses __name__ as the plugin's display title. Depending
        # on declaration order, the class can carry either the title or ID.
        names = (module.__name__, owner) if local else (module.__name__,)
        candidate = None
        for obj in vars(module).values():
            if (inspect.isclass(obj) and obj is not cls and obj.__module__ in names
                    and issubclass(obj, cls) and not inspect.isabstract(obj)
                    and (candidate is None or issubclass(obj, candidate))):
                candidate = obj
        if candidate is not None:
            return candidate
        # A file containing only decorated functions needs a host instance
        # for lifecycle and cleanup. An unrelated Python file is not a plugin.
        if local and any(entry["plugin"] == owner
                         and getattr(entry["callback"], "__globals__", None) is vars(module)
                         for entries in HOOKS.values() for entry in entries):
            return cls
        return None

    def on_plugin_load(self):
        pass

    def _app_event(self, event):
        try:
            self.on_app_event(event)
        except Exception as error:
            _eg_runtime.log_exception("App event %s of %s" % (event, self.id), error)

    def _invoke_plugin_load(self, paused):
        self.on_plugin_load()
        self._desktop_started = True
        self._app_event(AppEvent.START)
        if paused:
            self._app_event(AppEvent.PAUSE)

    def _invoke_plugin_unload(self):
        try:
            if self.__dict__.pop("_desktop_started", False):
                self._app_event(AppEvent.STOP)
            self.on_plugin_unload()
        finally:
            self.enabled = self.initialized = False
            self.__dict__.pop("_desktop_items", None)
            self.__dict__.pop("_desktop_pages", None)
            while self._cleanups:
                cleanup = self._cleanups.pop()
                try:
                    cleanup()
                except Exception as error:
                    _eg_runtime.log_exception("Cleanup of %s" % self.id, error)

    def on_plugin_unload(self):
        pass

    def create_settings(self):
        return []

    def on_app_event(self, event_type):
        pass

    def on_send_message_hook(self, account, params):
        return HookResult()

    def _run_send_message_hook(self, message):
        from client_utils import SendMessageParams

        if self.id == "paranoia" and message.text.startswith("."):
            # 1.2.0 keeps only one pending message. Never replace the text or
            # recipient while its dialog is being scheduled or displayed.
            if getattr(self, "_pending_send", None) and _eg_runtime.alert_pending(self.id):
                return CANCEL
            # Qt executes a confirmed send synchronously. Only this nested
            # send can bypass the prompt, not the next 100 ms of typing.
            if not _eg_runtime._dialog_button.get():
                self._is_resending = False
        params = SendMessageParams(
            peer=_eg_runtime.dialog_id(message.peer_id),
            message=message.text,
            account=message.account)
        if _eg_runtime._participants.get():
            from org.telegram.tgnet import participants
            people = participants(message.account)
            params.from_id = people.getClientUserId()
            params.replyToMsg = people.reply()
        result = self.on_send_message_hook(message.account, params)
        if not result:
            return None
        strategy = getattr(result, "strategy", HookStrategy.DEFAULT)
        if strategy == HookStrategy.CANCEL:
            return CANCEL
        if strategy in (HookStrategy.MODIFY, HookStrategy.MODIFY_FINAL):
            updated = getattr(result, "params", None) or params
            if updated is not None:
                # The composer owns the destination. Every subsequent hook
                # must see the same peer and account that the host will use.
                text = getattr(updated, "message", None)
                if text is not None:
                    message.text = str(text)
                    entities = getattr(updated, "entities", None)
                    if entities:
                        message.entities = _eg_runtime.message_entities(entities)
                        message.formatted_text = message.text
                if strategy == HookStrategy.MODIFY_FINAL:
                    return _eg_runtime.MODIFY_FINAL
                return message.text
        return None

    def _hook_callback(self, name):
        if name == EVENT_SEND_MESSAGE:
            return self._run_send_message_hook
        callback = getattr(self, name + "_hook", None)
        if callable(callback):
            return callback
        raise AttributeError("Plugin method %s_hook is not defined" % name)

    def _run_update_hook(self, message):
        from org.telegram.tgnet import make_update
        if not _eg_runtime._can_send(message.account):
            return
        if self.id == "roleplay_plugin" and self.get_setting("owner_only", True):
            # RP 1.4 otherwise processes other users' .rpname even in private mode.
            return
        update = make_update(message, self._update_types)
        if update is not None:
            self.on_update_hook(type(update).__name__, message.account, update)

    def _sync_update_hook(self):
        # In private mode RPCommands only needs the outgoing composer hook.
        enabled = bool(self.__dict__.get("_update_types")) and (
            self.id != "roleplay_plugin" or not self.get_setting("owner_only", True))
        if enabled == self.__dict__.get("_updates_active", False):
            return
        if enabled:
            _eg_runtime.register_hook(_eg_runtime.EVENT_INCOMING,
                self._run_update_hook, self._update_priority, MODE_AFTER, self.id)
        else:
            _eg_runtime.unregister_hooks(self.id, _eg_runtime.EVENT_INCOMING, self._run_update_hook)
        self._updates_active = enabled

    def add_hook(self, name, match_substring=False, priority=0):
        if callable(getattr(self, "on_update_hook", None)):
            supported = ("TL_updateNewMessage", "TL_updateNewChannelMessage",
                         "TL_updateShortMessage", "TL_updateShortChatMessage")
            matches = [key for key in supported if key == name or (match_substring and name in key)]
            if matches:
                types = self.__dict__.setdefault("_update_types", {})
                if not types:
                    self._update_priority = priority
                types[name] = matches
                self._sync_update_hook()
                return self._run_update_hook
        callback = self._hook_callback(name)
        _eg_runtime.register_hook(name, callback, priority, MODE_REPLACE, self.id)
        self._hooks.append((name, callback))
        return callback

    def add_on_send_message_hook(self, priority=0):
        return self.add_hook(EVENT_SEND_MESSAGE, False, priority)

    def remove_hook(self, name):
        if name == "on_send_message_hook":
            name = EVENT_SEND_MESSAGE
        types = self.__dict__.get("_update_types", {})
        if types.pop(name, None) is not None:
            self._sync_update_hook()
            return
        _eg_runtime.unregister_hooks(self.id, name)
        self._hooks = [item for item in self._hooks if item[0] != name]

    def get_setting(self, key, default=None):
        import plugin_settings
        return plugin_settings.get_setting(self.id, key, default)

    def set_setting(self, key, value, reload_settings=False):
        import plugin_settings
        result = plugin_settings.set_setting(self.id, key, value)
        if self.id == "roleplay_plugin" and key == "owner_only":
            self._sync_update_hook()
        if reload_settings:
            self.reload_settings()
        return result

    def reload_settings(self):
        if self.__dict__.get("_desktop_pages") and hasattr(_eg_runtime.host(), "reload_settings"):
            _eg_runtime.host().reload_settings(self.id)

    def export_settings(self):
        import plugin_settings
        return plugin_settings.get_all_settings(self.id)

    def import_settings(self, settings, reload_settings=True):
        import plugin_settings
        result = plugin_settings.set_all_settings(self.id, settings)
        if self.id == "roleplay_plugin":
            self._sync_update_hook()
        if reload_settings:
            self.reload_settings()
        return result

    def register_cleanup(self, cleanup):
        self._cleanups.append(cleanup)
        return cleanup

    def log(self, message):
        _eg_runtime.log("[%s] %s" % (self.id or type(self).__name__, message))

    @property
    def logger(self):
        return self.log

    def client(self, account=None):
        import client_utils
        return client_utils.get_client(account)
)PY" R"PY(
    def add_menu_item(self, menu_item_data):
        item = menu_item_data
        if (item.menu_type not in (MenuItemType.MAIN_MENU, MenuItemType.DRAWER_MENU,
                                   MenuItemType.MESSAGE_CONTEXT_MENU, MenuItemType.CHAT_ACTION_MENU,
                                   MenuItemType.PROFILE_ACTION_MENU)
                or not callable(item.on_click)
                or (item.condition is not None and type(item.condition) is not bool
                    and not callable(item.condition))):
            return None
        text = " ".join(str(item.text or "").split())[:64]
        if not text:
            return None
        entries = self.__dict__.setdefault("_desktop_items", {})
        token = str(_eg_runtime._next_order())
        key = str(item.item_id or token)
        if len(entries) >= 16 and key not in entries:
            return None
        entries[key] = (token, item.menu_type, text, int(item.priority or 0),
                        item.on_click, item.condition)
        return key

    def remove_menu_item(self, item_id):
        return self.__dict__.get("_desktop_items", {}).pop(str(item_id), None) is not None

    @staticmethod
    def _invoke_desktop_callback(callback, value):
        try:
            inspect.signature(callback).bind(value)
        except TypeError:
            return callback()
        except ValueError:
            pass
        return callback(value)

    def _desktop_settings(self, request):
        import itertools
        import json
        data = json.loads(request)
        action = data.get("action", "open")
        pages = self.__dict__.setdefault("_desktop_pages", {})
        if action == "close":
            pages.pop(data.get("page"), None)
            return "{}"
        if action == "open":
            factory = self.create_settings
            rows = factory()
        elif action == "refresh":
            page = data.get("page")
            if page not in pages:
                raise ValueError("This settings page has expired")
            factory, _ = pages[page]
            rows = self._invoke_desktop_callback(factory, None)
        else:
            _, handlers = pages.get(data.get("page"), (None, {}))
            token = data.get("token")
            row, original = handlers.get(token, (None, None))
            if row is None:
                raise ValueError("This settings page has expired")
            if action == "change":
                value = data.get("value")
                if row.type == "switch":
                    valid = type(value) is bool
                elif row.type == "selector":
                    valid = type(value) is int and 0 <= value < min(len(row.items), 128)
                else:
                    limit = max(1, min(int(getattr(row, "max_length", 4096)), 4096))
                    valid = row.type in ("input", "edit_text") and isinstance(value, str) and len(value) <= limit
                if not valid:
                    raise ValueError("Invalid setting value")
                current = self.get_setting(row.key, row.default)
                if type(original) is not type(current) or original != current:
                    self.reload_settings()
                    return json.dumps(dict(conflict=True))
                self.set_setting(row.key, value)
                handlers[token] = (row, value)
                callback = getattr(row, "on_change", None)
                if callable(callback):
                    try:
                        self._invoke_desktop_callback(callback, value)
                    except Exception as error:
                        # Persistence already succeeded. Never ask the user
                        # to repeat the write or invoke the handler twice.
                        _eg_runtime.log_exception("on_change of %s" % self.id, error)
                        self.reload_settings()
                        return json.dumps(dict(callbackFailed=True))
                    stored = self.get_setting(row.key, row.default)
                    if type(stored) is not type(value) or stored != value:
                        self.reload_settings()
                return "{}"
            if action != "click":
                raise ValueError("Unknown settings action")
            factory = getattr(row, "create_sub_fragment", None)
            if row.type not in ("text", "custom"):
                raise ValueError("This setting is not clickable")
            if callable(factory):
                rows = self._invoke_desktop_callback(factory, None)
            elif callable(getattr(row, "on_click", None)):
                self._invoke_desktop_callback(row.on_click, None)
                return "{}"
            else:
                raise ValueError("This setting is not clickable")
        if action != "refresh":
            page = str(_eg_runtime._next_order())
        handlers = {}
        result = []
        for row in itertools.islice(rows or (), 128):
            kind = getattr(row, "type", None)
            if kind not in ("header", "divider", "switch", "selector", "input", "edit_text", "text", "custom"):
                continue
            text = getattr(row, "text", None) or getattr(row, "hint", None) or getattr(row, "key", "")
            item = dict(type=kind, text=str(text or "")[:256],
                        subtext=str(getattr(row, "subtext", "") or "")[:1024])
            if (self.id == "roleplay_plugin" and kind == "switch" and row.key == "owner_only"):
                item.update(text="Только мои RP-команды",
                            subtext="Выключите, чтобы разрешить другим участникам вызывать команды и менять своё RP-имя.")
            value = None
            if kind in ("switch", "selector", "input", "edit_text"):
                if not isinstance(row.key, str) or not row.key:
                    continue
                value = self.get_setting(row.key, row.default)
                if kind == "switch":
                    item["value"] = value if type(value) is bool else bool(row.default)
                elif kind == "selector":
                    items = [str(v)[:128] for v in itertools.islice(row.items, 128)]
                    if not items:
                        continue
                    index = value if type(value) is int else int(row.default)
                    item.update(items=items, value=max(0, min(index, len(items) - 1)))
                else:
                    limit = max(1, min(int(getattr(row, "max_length", 4096)), 4096))
                    item.update(value=str(value or "")[:limit], limit=limit,
                                multiline=bool(getattr(row, "multiline", False)))
            elif kind in ("text", "custom"):
                item["clickable"] = any(callable(getattr(row, k, None))
                                        for k in ("on_click", "create_sub_fragment"))
                if kind == "text":
                    if getattr(row, "red", False):
                        item["style"] = "red"
                    elif getattr(row, "accent", False):
                        item["style"] = "accent"
                if kind == "custom" and not item["text"]:
                    item["text"] = "Android · Custom"
            if kind not in ("header", "divider"):
                item["token"] = str(_eg_runtime._next_order())
                handlers[item["token"]] = (row, value)
            result.append(item)
        if page not in pages and len(pages) >= 16:
            pages.pop(next(iter(pages)))
        pages[page] = (factory, handlers)
        return json.dumps(dict(page=page, rows=result), ensure_ascii=False)

    def by_utf8xbot_86243(self, menu, token, payload):
        import json
        items = list(self.__dict__.get("_desktop_items", {}).values())
        result = []
        target = {MenuItemType.MESSAGE_CONTEXT_MENU: 1, MenuItemType.CHAT_ACTION_MENU: 2,
                  MenuItemType.PROFILE_ACTION_MENU: 3}
        for serial, kind, text, priority, callback, condition in items:
            if target.get(kind, 0) != menu or (token and token != serial) or condition is False:
                continue
            if token or callable(condition):
                context = json.loads(payload or "{}")
                if menu == 1 and "message_id" in context and "text" in context:
                    from types import SimpleNamespace
                    context["message"] = SimpleNamespace(messageText=context["text"],
                        messageOwner=SimpleNamespace(message=context["text"],
                            id=int(context.get("message_id") or 0), out=bool(context.get("outgoing"))))
                previous = _eg_runtime.plugin_id()
                try:
                    _eg_runtime.bind_plugin(self.id)
                    with _eg_runtime.account_scope(
                            context.get("account"),
                            context.get("peer_id"),
                            context.get("topic_root_id")):
                        if callable(condition):
                            try:
                                if not self._invoke_desktop_callback(condition, dict(context)):
                                    continue
                            except Exception:
                                _eg_runtime.log("Menu condition failed for %s" % self.id)
                                continue
                        if token:
                            self._invoke_desktop_callback(callback, context)
                            return "[]"
                finally:
                    _eg_runtime.bind_plugin(previous)
            result.append([serial, text, priority])
        return json.dumps(result)

    def hook_method(self, *args, **kwargs):
        self.log("Xposed method hooks are not available on desktop")
        return None

    def hook_all_methods(self, *args, **kwargs):
        self.log("Xposed method hooks are not available on desktop")
        return None

    def hook_all_constructors(self, *args, **kwargs):
        self.log("Xposed constructor hooks are not available on desktop")
        return None

    def unhook_method(self, unhook):
        return None

    def hook_call_site(self, *args, **kwargs):
        return None

    def hook_field_read(self, *args, **kwargs):
        return None

    def hook_field_write(self, *args, **kwargs):
        return None

    def hook_string_constant(self, *args, **kwargs):
        return None

    def hook_return_value(self, *args, **kwargs):
        return None

    def unhook_partial(self, handle):
        return None

    def add_file_hook(self, file_info):
        return None

    def remove_file_hook(self, ext, secret):
        return None

    def add_intent_hook(self, info, type):
        return None

    def remove_intent_hook(self, handler_id):
        return None


def _find_plugin(module):
    return BasePlugin._findPluginClass(module)


def _event_name(event_or_function, function):
    if isinstance(event_or_function, str):
        return event_or_function
    return (
        getattr(function, "__eg_event__", None)
        or getattr(event_or_function, "__eg_event__", None)
        or _eg_runtime.EVENT_INCOMING
    )


def replace(event_or_function=None, priority=HookPriority.NORMAL):
    def decorator(function):
        _eg_runtime.register_hook(
            _event_name(event_or_function, function),
            function,
            priority,
            MODE_REPLACE)
        return function
    if callable(event_or_function) and not isinstance(event_or_function, str):
        return decorator(event_or_function)
    return decorator


def after(event_or_function=None, priority=HookPriority.NORMAL):
    def decorator(function):
        _eg_runtime.register_hook(
            _event_name(event_or_function, function),
            function,
            priority,
            MODE_AFTER)
        return function
    if callable(event_or_function) and not isinstance(event_or_function, str):
        return decorator(event_or_function)
    return decorator


def instead(event_or_function=None, priority=HookPriority.NORMAL):
    def decorator(function):
        _eg_runtime.register_hook(
            _event_name(event_or_function, function),
            function,
            priority,
            MODE_REPLACE)
        return function
    if callable(event_or_function) and not isinstance(event_or_function, str):
        return decorator(event_or_function)
    return decorator


def register_hook(plugin=None, name="message_incoming", priority=HookPriority.NORMAL):
    if isinstance(plugin, str):
        name, plugin = plugin, None
    if callable(plugin):
        function = plugin
        _eg_runtime.register_hook(name, function, priority, MODE_BEFORE)
        return function

    def decorator(function):
        plugin_id = getattr(plugin, "id", None) or _eg_runtime.plugin_id()
        _eg_runtime.register_hook(name, function, priority, MODE_BEFORE, plugin_id)
        return function
    return decorator
)PY";

const char kHookUtilsModule[] = R"PY(
import _eg_runtime


def _unavailable(name):
    _eg_runtime.log("hook_utils.%s: java reflection is not available on desktop" % name)


def find_class(class_name):
    _unavailable("find_class(%s)" % class_name)
    return None


def java_class(clazz):
    return None


def get_method(clazz, method_name, *param_types):
    _unavailable("get_method(%s)" % method_name)
    return None


def get_constructor(clazz, *param_types):
    return None


def get_field(clazz, field_name):
    _unavailable("get_field(%s)" % field_name)
    return None


def get_private_field(obj, field_name):
    return None


def set_private_field(obj, field_name, new_value):
    return False


def get_static_private_field(clazz, field_name):
    return None


def set_static_private_field(clazz, field_name, new_value):
    return False
)PY";

const char kClientUtilsModule[] = R"PY(
import _eg_runtime

STAGE_QUEUE = "stageQueue"
GLOBAL_QUEUE = "globalQueue"
CACHE_CLEAR_QUEUE = "cacheClearQueue"
SEARCH_QUEUE = "searchQueue"
PHONE_BOOK_QUEUE = "phoneBookQueue"
THEME_QUEUE = "themeQueue"
EXTERNAL_NETWORK_QUEUE = "externalNetworkQueue"
PLUGINS_QUEUE = "pluginsQueue"

get_selected_account = _eg_runtime.selected_account
get_hook_account = _eg_runtime.hook_account
account_scope = _eg_runtime.account_scope


class _Unsupported:
    def __init__(self, name):
        self._name = name

    def __call__(self, *args, **kwargs):
        raise NotImplementedError(
            "%s is not available on desktop" % self._name)

    def __getattr__(self, item):
        raise NotImplementedError(
            "%s.%s is not available on desktop" % (self._name, item))


def run_on_queue(fn, queue_name=PLUGINS_QUEUE, delay=0):
    if isinstance(queue_name, (float, int)) and not delay:
        delay = queue_name
    return _eg_runtime.schedule(fn, delay)


def run_on_ui_thread(fn, delay=0):
    return _eg_runtime.schedule(fn, delay)


class SendMessageParams:
    def __init__(self, peer=None, message=None, caption=None, account=None, **kwargs):
        self.peer = peer
        self.message = message
        self.caption = caption
        self.account = _eg_runtime.current_account() if account is None else account
        self.entities = _eg_runtime.ArrayList()
        self.replyToMsg = None
        for key, value in kwargs.items():
            setattr(self, key, value)


def send_text(peer, text, *, account=None, parse_mode=None, **kwargs):
    from extera_utils.text_formatting import parse_text
    if parse_mode:
        text = parse_text(text, parse_mode)["message"]
    return _eg_runtime.send_text_to(peer, text, account, kwargs.get("entities"), kwargs.get("replyToMsg"))


def send_message(params, parse_mode=None, *, account=None):
    if isinstance(params, SendMessageParams):
        params = vars(params)
    params = params or {}
    peer = params.get("peer")
    text = params.get("message") or params.get("caption") or ""
    if account is None:
        account = params.get("account")
    if peer is None:
        return send_to_active_chat(text, account=account, parse_mode=parse_mode)
    return send_text(peer, text, account=account, parse_mode=parse_mode,
                     entities=params.get("entities"), replyToMsg=params.get("replyToMsg"))


def send_to_active_chat(text, *, account=None, parse_mode=None):
    from extera_utils.text_formatting import parse_text
    if parse_mode:
        text = parse_text(text, parse_mode)["message"]
    return _eg_runtime.send_text_active(text, account)


def _unsupported_media(name):
    def function(*args, **kwargs):
        raise NotImplementedError("%s is not available on desktop" % name)
    function.__name__ = name
    return function


send_photo = _unsupported_media("send_photo")
send_document = _unsupported_media("send_document")
send_video = _unsupported_media("send_video")
send_audio = _unsupported_media("send_audio")
edit_message = _unsupported_media("edit_message")
send_request = _unsupported_media("send_request")


def get_account_instance(account=None):
    return _Unsupported("get_account_instance")


def get_messages_controller(account=None):
    from org.telegram.tgnet import participants
    return participants(account)


def get_contacts_controller(account=None):
    return _Unsupported("get_contacts_controller")


def get_media_data_controller(account=None):
    return _Unsupported("get_media_data_controller")


def get_connections_manager(account=None):
    return _Unsupported("get_connections_manager")


def get_location_controller(account=None):
    return _Unsupported("get_location_controller")


def get_notifications_controller(account=None):
    return _Unsupported("get_notifications_controller")


def get_messages_storage(account=None):
    from org.telegram.tgnet import participants
    return participants(account)


def get_send_messages_helper(account=None):
    return _Unsupported("get_send_messages_helper")


def get_file_loader(account=None):
    return _Unsupported("get_file_loader")


def get_secret_chat_helper(account=None):
    return _Unsupported("get_secret_chat_helper")


def get_download_controller(account=None):
    return _Unsupported("get_download_controller")


def get_notifications_settings(account=None):
    return _Unsupported("get_notifications_settings")


def get_notification_center(account=None):
    return _Unsupported("get_notification_center")


def get_media_controller():
    return _Unsupported("get_media_controller")


def get_user_config(account=None):
    from org.telegram.tgnet import participants
    return participants(account)


class _DesktopFragment(_Unsupported):
    def getParentActivity(self):
        # AlertDialogBuilder accepts an opaque context. Android views stay unavailable.
        return _Unsupported("get_last_fragment().getParentActivity()")


def get_last_fragment():
    return _DesktopFragment("get_last_fragment")


class AccountClient:
    __slots__ = ("account",)

    def __init__(self, account):
        self.account = int(account)

    def __repr__(self):
        return "AccountClient(account=%d)" % self.account

    def __eq__(self, other):
        return isinstance(other, AccountClient) and other.account == self.account

    def __hash__(self):
        return hash((AccountClient, self.account))

    def send_text(self, peer, text, *, parse_mode=None, **kwargs):
        return send_text(
            peer, text, account=self.account, parse_mode=parse_mode, **kwargs)

    def send_message(self, params, parse_mode=None):
        return send_message(params, parse_mode, account=self.account)

    def send_to_active_chat(self, text, *, parse_mode=None):
        return send_to_active_chat(text, account=self.account, parse_mode=parse_mode)

    def get_account_instance(self):
        return get_account_instance(self.account)

    def get_messages_controller(self):
        return get_messages_controller(self.account)

    def get_send_messages_helper(self):
        return get_send_messages_helper(self.account)

    def get_user_config(self):
        return get_user_config(self.account)


def get_client(account=None):
    return AccountClient(_eg_runtime.current_account() if account is None else account)


class NotificationCenterDelegate:
    def didReceivedNotification(self, id, account, args):
        pass
)PY";

const char kPluginSettingsModule[] = R"PY(
import _eg_runtime


def init(plugins_dir_path, all_shared_prefs=None):
    return []


def get_setting(plugin_id, key, default=None):
    return _eg_runtime.get_setting(plugin_id, key, default)


def set_setting(plugin_id, key, value):
    return _eg_runtime.set_setting(plugin_id, key, value)


def get_all_settings(plugin_id):
    return _eg_runtime.get_all_settings(plugin_id)


def set_all_settings(plugin_id, settings):
    return _eg_runtime.set_all_settings(plugin_id, settings)


def clear_settings(plugin_id):
    return _eg_runtime.clear_settings(plugin_id)
)PY";

const char kJavaModule[] = R"PY(
class _Unsupported:
    def __init__(self, name):
        self._name = name

    def __getattr__(self, item):
        raise NotImplementedError(
            "%s.%s is not available on desktop" % (self._name, item))

    def __call__(self, *args, **kwargs):
        raise NotImplementedError("%s is not available on desktop" % self._name)


class Object:
    pass


def jclass(name):
    raise NotImplementedError("%s is not available on desktop" % name)


def dynamic_proxy(base):
    return object


def static_proxy(*args, **kwargs):
    return object


def jarray(item_type):
    return list


def __getattr__(name):
    if name.startswith("j"):
        return int
    return _Unsupported("java." + name)
)PY";

const char kJavaLangModule[] = R"PY(
from java import Object


class Class:
    @staticmethod
    def forName(name):
        raise NotImplementedError("%s is not available on desktop" % name)


class String(Object):
    pass


class Runnable(Object):
    pass


class Integer(Object):
    TYPE = int


class Float(Object):
    TYPE = float


class Boolean(Object):
    TYPE = bool


def __getattr__(name):
    if name.startswith("__"):
        raise AttributeError(name)
    raise NotImplementedError("java.lang.%s is not available on desktop" % name)
)PY";

const char kJavaIoModule[] = R"PY(
import os


class File:
    def __init__(self, path="", child=None):
        self.path = os.path.join(path, child) if child else str(path)

    def exists(self):
        return os.path.exists(self.path)

    def isDirectory(self):
        return os.path.isdir(self.path)

    def isFile(self):
        return os.path.isfile(self.path)

    def getName(self):
        return os.path.basename(self.path)

    def getAbsolutePath(self):
        return os.path.abspath(self.path)

    def length(self):
        try:
            return os.path.getsize(self.path)
        except OSError:
            return 0

    def mkdirs(self):
        try:
            os.makedirs(self.path, exist_ok=True)
            return True
        except OSError:
            return False

    def __str__(self):
        return self.path
)PY";

const char kJavaUtilModule[] = R"PY(
from _eg_runtime import ArrayList


class HashMap(dict):
    pass


class Arrays:
    @staticmethod
    def asList(items):
        return list(items)
)PY";

const char kTelegramMessengerModule[] = R"PY(
import _eg_runtime


class AndroidUtilities:
    @staticmethod
    def addToClipboard(text):
        if not _eg_runtime._dialog_button.get() or not _eg_runtime._can_send(None):
            raise RuntimeError("Copy requires a dialog button in the active account")
        return _eg_runtime.host().copy_text(str(text))
)PY";

const char kTelegramTgnetModule[] = R"PY(
from types import SimpleNamespace
import _eg_runtime as runtime


class TLRPC:
    class TL_peerUser(SimpleNamespace): pass
    class TL_peerChat(SimpleNamespace): pass
    class TL_peerChannel(SimpleNamespace): pass
    class Message(SimpleNamespace): pass
    class TL_updateNewMessage(SimpleNamespace): pass
    class TL_updateNewChannelMessage(SimpleNamespace): pass
    class TL_updateShortMessage(SimpleNamespace): pass
    class TL_updateShortChatMessage(SimpleNamespace): pass


def _peer(value):
    kind, number = divmod(int(value), 1 << 48)
    if kind == 0 and number:
        return TLRPC.TL_peerUser(user_id=number)
    if kind == 1:
        return TLRPC.TL_peerChat(chat_id=number)
    if kind == 2:
        return TLRPC.TL_peerChannel(channel_id=number)
    return None


class participants:
    # A snapshot of the participants in this event. No history lookup or
    # background fetch, even when the script defers work to the UI thread.
    def __init__(self, account=None):
        current = runtime.current_account()
        self.data = (runtime._participants.get() or {}) if account in (None, current) else {}
        self.peer = runtime._peer.get()

    def getClientUserId(self):
        return int(self.data.get("self", {}).get("id", 0))

    def getCurrentUser(self):
        return self.getUser(self.getClientUserId())

    def getUser(self, user_id):
        user_id = int(user_id)
        if 0 < user_id < (1 << 48):
            for key in ("self", "sender", "reply"):
                person = self.data.get(key, {})
                if int(person.get("id", 0)) == user_id:
                    return SimpleNamespace(id=user_id, first_name=person.get("first_name", ""),
                                           username=person.get("username", ""))
        return None

    def getMessage(self, dialog_id, message_id):
        number = int(self.data.get("reply_id", 0))
        if (number and number == int(message_id) and self.data.get("reply")
                and int(dialog_id) in (self.peer, runtime.dialog_id(self.peer))):
            return TLRPC.Message(id=number, peer_id=_peer(self.peer),
                                  from_id=_peer(self.data["reply"]["id"]))
        return None

    def reply(self):
        message = self.getMessage(self.peer, self.data.get("reply_id", 0))
        return SimpleNamespace(messageOwner=message) if message else None


def make_update(message, registrations):
    people = participants(message.account)
    sender = int(people.data.get("sender", {}).get("id", 0))
    peer = _peer(people.peer)
    if (not peer or message.outgoing or not message.text or not sender
            or sender == people.getClientUserId() or not isinstance(_peer(sender), TLRPC.TL_peerUser)):
        return None
    fields = dict(id=message.message_id, message=message.text, out=False,
                  reply_to_msg_id=int(people.data.get("reply_id", 0)))
    # A single new item can match several subscriptions. Prefer the full
    # update and synthesize a short update only for short-only subscribers.
    names = {name for batch in registrations.values() for name in batch}
    channel = isinstance(peer, TLRPC.TL_peerChannel)
    full = TLRPC.TL_updateNewChannelMessage if channel else TLRPC.TL_updateNewMessage
    if full.__name__ in names:
        return full(message=TLRPC.Message(peer_id=peer, from_id=_peer(sender), **fields))
    if isinstance(peer, TLRPC.TL_peerUser) and "TL_updateShortMessage" in names:
        return TLRPC.TL_updateShortMessage(user_id=peer.user_id, **fields)
    if isinstance(peer, TLRPC.TL_peerChat) and "TL_updateShortChatMessage" in names:
        return TLRPC.TL_updateShortChatMessage(chat_id=peer.chat_id, from_id=sender, **fields)
)PY";

const char kAndroidUtilsModule[] = R"PY(
import _eg_runtime


def log(message):
    _eg_runtime.log(message)


def run_on_ui_thread(fn, delay=0):
    return _eg_runtime.schedule(fn, delay)


def run_on_queue(fn, delay=0):
    return _eg_runtime.schedule(fn, delay)


class OnClickListener:
    def __init__(self, callback):
        self.callback = callback

    def onClick(self, view):
        return self.callback(view)

    __call__ = onClick


class _Resources:
    def __getattr__(self, item):
        return 0


class R:
    string = _Resources()
    raw = _Resources()
    drawable = _Resources()
)PY";

const char kExteraUtilsModule[] = R"PY(

)PY";

const char kExteraUtilsLifecycleModule[] = R"PY(
import contextlib

_scopes = {}


class _Scope:
    def __init__(self):
        self.cleanups = []
        self.active = True

    def register_cleanup(self, fn):
        self.cleanups.append(fn)
        return fn

    def stop(self):
        self.active = False
        while self.cleanups:
            fn = self.cleanups.pop()
            try:
                fn()
            except Exception:
                pass


def begin(plugin_id=None):
    scope = _Scope()
    if plugin_id:
        _scopes[plugin_id] = scope
    return scope


def stop(scope=None):
    if isinstance(scope, str):
        scope = _scopes.pop(scope, None)
    if scope is not None:
        scope.stop()


def stop_all():
    for scope in list(_scopes.values()):
        scope.stop()
    _scopes.clear()


def capture_scope(cls_or_id=None):
    if isinstance(cls_or_id, str):
        return _scopes.get(cls_or_id)
    return None


def bind_task(fn, once=False, scope=None):
    return fn


def bind_request(fn):
    return fn


@contextlib.contextmanager
def plugin_context(plugin_id):
    yield


@contextlib.contextmanager
def cleanup_context(scope):
    yield
)PY";

const char kExteraUtilsTextFormattingModule[] = R"PY(
import html as _html
import re

_TAG = re.compile(r"<[^>]+>")
_MARKDOWN = re.compile(r"(\*\*|__|~~|\*|_|`|\|\|)")


def _strip_html(text):
    return _html.unescape(_TAG.sub("", text))


def _strip_markdown(text):
    return _MARKDOWN.sub("", text)


def parse_text(text, mode, caption=False):
    value = text or ""
    mode = (mode or "").lower()
    if mode == "html":
        value = _strip_html(value)
    elif mode == "markdown":
        value = _strip_markdown(value)
    return {"message": value, "entities": None}
)PY";

const char kExteraUtilsGetCallerModule[] = R"PY(
import _eg_runtime

ELYX_PLUGIN_NAMESPACE = "ElyxPlugins"


def get_plugin_id(fn=None):
    return None, _eg_runtime.plugin_id()


def _get_callable_location(fn):
    return None


def _plugin_id_from_location(location):
    return None
)PY";

const char kExteraUtilsMetadataParserModule[] = R"PY(
import ast
import io
import tokenize

MAX_SOURCE_BYTES = 64 * 1024 * 1024
MAX_STATEMENT_CHARS = 64 * 1024

ALLOWED_KEYS = {
    "__id__", "__name__",
    "__description__", "__author__",
    "__version__", "__icon__",
    "__min_version__", "__requirements__",
    "__app_version__", "__sdk_version__",
    "__category__"
}


def _metadata_statements(source):
    lines = io.StringIO(source).readlines()
    indent = 0
    start = None
    line_start = True
    for token in tokenize.generate_tokens(io.StringIO(source).readline):
        if token.type == tokenize.INDENT:
            indent += 1
            continue
        if token.type == tokenize.DEDENT:
            indent -= 1
            continue
        if token.type in (tokenize.NEWLINE, tokenize.ENDMARKER):
            if start is not None:
                (start_row, start_col), (end_row, end_col) = start, token.end
                if end_row == start_row:
                    text = lines[start_row - 1][start_col:end_col]
                else:
                    text = (
                        lines[start_row - 1][start_col:]
                        + "".join(lines[start_row:end_row - 1])
                        + lines[end_row - 1][:end_col])
                if len(text) <= MAX_STATEMENT_CHARS:
                    yield text
                start = None
            line_start = True
            continue
        elif token.type in (tokenize.NL, tokenize.COMMENT):
            continue
        elif (line_start
                and indent == 0
                and token.type == tokenize.NAME
                and token.string in ALLOWED_KEYS):
            start = token.start
        line_start = False


def get_metadata(file_path, data=None):
    metadata = {}
    if data is None:
        with open(file_path, "rb") as source_file:
            data = source_file.read(MAX_SOURCE_BYTES + 1)
    if len(data) > MAX_SOURCE_BYTES:
        raise ValueError("Plugin file is too large")
    if b"\x00" in data:
        raise ValueError("Plugin source contains a NUL byte")
    source = data.decode("utf-8-sig").replace("\r\n", "\n").replace("\r", "\n")
    for statement in _metadata_statements(source):
        try:
            tree = ast.parse(statement, filename=file_path)
        except (SyntaxError, ValueError, MemoryError, RecursionError):
            continue
        for node in ast.iter_child_nodes(tree):
            if isinstance(node, ast.AnnAssign):
                targets = (node.target,)
            elif isinstance(node, ast.Assign):
                targets = node.targets
            else:
                continue
            for target in targets:
                if not isinstance(target, ast.Name) or target.id not in ALLOWED_KEYS:
                    continue
                key = target.id[2:-2]
                if isinstance(node.value, ast.Constant):
                    metadata[key] = node.value.value
                elif isinstance(node.value, ast.List):
                    items = [
                        element.value for element in node.value.elts
                        if isinstance(element, ast.Constant)]
                    metadata[key] = ",".join(map(str, items))
    if len(source) <= 4 * 1024 * 1024:
        import json
        module = ast.parse(source, filename=file_path)
        imports = set()
        classes = set()
        methods = {}
        values = {}
        has_deck = False
        desktop_symbols = {
            "org.telegram.tgnet": ("TLRPC", {
                "Message", "TL_peerUser", "TL_peerChat", "TL_peerChannel",
                "TL_updateNewMessage", "TL_updateNewChannelMessage",
                "TL_updateShortMessage", "TL_updateShortChatMessage"}),
            "org.telegram.messenger": ("AndroidUtilities", {"addToClipboard"}),
        }
        referenced = None
        required_tables = {"DEFAULT_GAME_DATA", "CARDS_DATA", "BOOSTERS"}
        for node in module.body:
            if isinstance(node, ast.ImportFrom):
                if node.module in desktop_symbols and len(node.names) == 1:
                    symbol, supported = desktop_symbols[node.module]
                    alias = node.names[0]
                    if referenced is None:
                        referenced = {}
                        for ref in ast.walk(module):
                            if isinstance(ref, ast.Attribute) and isinstance(ref.value, ast.Name):
                                referenced.setdefault(ref.value.id, set()).add(ref.attr)
                    if alias.name == symbol and referenced.get(alias.asname or symbol, set()) <= supported:
                        continue
                imports.add(node.module or "")
            elif isinstance(node, ast.Import):
                imports.update(alias.name for alias in node.names)
            elif isinstance(node, ast.ClassDef):
                classes.add(node.name)
                if any(isinstance(base, ast.Name) and base.id == "BasePlugin" for base in node.bases):
                    methods[node.name] = {fn.name for fn in node.body if isinstance(fn, ast.FunctionDef)}
            elif isinstance(node, ast.Assign) and len(node.targets) == 1:
                key = getattr(node.targets[0], "id", "")
                if (key == "CARD_READING_HTML" and isinstance(node.value, ast.Constant)
                        and isinstance(node.value.value, str) and "const DECK" in node.value.value):
                    has_deck = True
                if isinstance(node.value, ast.Dict):
                    required_tables.discard(key)
                if key in ("SPEED_DURATIONS_MS", "TYPE_STYLE_LABELS_RU", "SPEED_LABELS_RU"):
                    try:
                        values[key] = ast.literal_eval(node.value)
                    except (ValueError, TypeError, RecursionError):
                        pass
        # Only bind unconditional imports of the two Java bridges. Optional
        # imports and unrelated functions named find_class must stay portable.
        bridges = {"java": "jclass", "hook_utils": "find_class"}
        lookups = set()
        for node in module.body:
            if isinstance(node, ast.ImportFrom) and not node.level and node.module in bridges:
                for alias in node.names:
                    if alias.name == bridges[node.module]:
                        lookups.add((None, alias.asname or alias.name))
            elif isinstance(node, ast.Import):
                for alias in node.names:
                    if alias.name in bridges:
                        lookups.add((alias.asname or alias.name, bridges[alias.name]))
        if lookups:
            # Hook installers often catch lookup failures and silently disable
            # the entire hook. Otherwise a guarded lookup may be a fallback.
            installs_hooks = any(isinstance(n, ast.Call) and isinstance(n.func, ast.Attribute)
                                 and n.func.attr in ("hook_method", "hook_all_methods")
                                 for n in ast.walk(module))
            pending = [module]
            while pending:
                node = pending.pop()
                if isinstance(node, (ast.If, ast.IfExp, ast.BoolOp)) or (
                        isinstance(node, ast.Try) and not installs_hooks):
                    continue
                pending.extend(ast.iter_child_nodes(node))
                if not (isinstance(node, ast.Call) and len(node.args) == 1
                        and isinstance(node.args[0], ast.Constant)):
                    continue
                func = node.func
                if isinstance(func, ast.Name):
                    key = (None, func.id)
                elif isinstance(func, ast.Attribute) and isinstance(func.value, ast.Name):
                    key = (func.value.id, func.attr)
                else:
                    continue
                name = node.args[0].value
                if (key in lookups and isinstance(name, str) and len(name) <= 256
                        and name.startswith(("android.", "androidx.", "org.telegram."))
                        and all(part.isidentifier() for part in name.replace("$", "_").split("."))):
                    imports.add(name)
        mobile = sorted(name for name in imports if name.split(".")[0] in
                        ("android", "androidx") or name.startswith("org.telegram."))
        durations = values.get("SPEED_DURATIONS_MS")
        styles = values.get("TYPE_STYLE_LABELS_RU")
        if (metadata.get("id") == "type_flow_exteraflow"
                and "TypeFlowPlugin" in methods and "SmoothTextWatcher" in classes
                and isinstance(durations, (list, tuple)) and len(durations) == 7
                and all(type(value) is int and 40 <= value <= 350 for value in durations)
                and isinstance(styles, (list, tuple)) and len(styles) == 12
                and all(isinstance(value, str) and len(value) < 96 for value in styles)):
            metadata["flow"] = json.dumps(dict(durations=durations, styles=styles))
        elif (metadata.get("id") == "no_auto_play" and metadata.get("version") == "2.0"
                and {"CleanupPlayerHook", "AutoNextHook"} <= classes
                and {"on_plugin_load", "create_settings", "should_stop_track_autoplay", "should_stop_voice_autoplay"}
                <= methods.get("NoAutoPlay", set())):
            metadata["adapter"] = "no_auto_play"
        elif (metadata.get("id") == "download_eta" and metadata.get("version") == "1.0.0"
                and "DownloadStats" in classes
                and {"on_plugin_load", "create_settings", "_before_progress_download",
                     "_build_label", "_after_create_loading_layout"} <= methods.get("DownloadEtaPlugin", set())):
            metadata["adapter"] = "download_eta"
        elif (metadata.get("id") == "shareui_dkta_fixed" and metadata.get("version") == "1.9"
                and "CancelLoadingHook" in classes
                and {"on_plugin_load", "on_plugin_unload", "create_settings", "_sync_wake_lock", "_has_active_downloads"}
                <= methods.get("ShareuiDktaFixed", set())):
            metadata["adapter"] = "shareui_dkta_fixed"
        elif (metadata.get("id") == "dancing_frog" and metadata.get("version") == "2.4"
                and "_FrogInstance" in classes
                and {"on_plugin_load", "create_settings", "_create_frog_view", "_start_walking", "_walk_frame"}
                <= methods.get("DancingFrogPlugin", set())):
            metadata["adapter"] = "dancing_frog"
        elif (metadata.get("id") == "wpm_test" and metadata.get("version") == "Alpha"
                and "PyTextWatcher" in classes
                and {"create_settings", "_show_wpm_dialog", "_open_wpm_test", "_get_duration", "_get_word_list"}
                <= methods.get("WpmTestPlugin", set())):
            metadata["adapter"] = "wpm_test"
        elif (metadata.get("id") == "local_contact_override" and metadata.get("version") == "7.0.0"
                and "_CacheHook" in classes
                and {"on_plugin_load", "create_settings", "_show_editor", "_save_override", "_reset_override"}
                <= methods.get("LocalContactOverridePlugin", set())):
            metadata["adapter"] = "local_contact_override"
        elif (metadata.get("id") == "edit_mode" and metadata.get("version") == "6.9"
                and "LayoutProxy" in classes
                and {"on_plugin_load", "on_plugin_unload", "create_settings", "_build_inspector_controls",
                     "_hide_selected_element_instant", "_quick_save_position", "_restore_all_views"}
                <= methods.get("EditModePlugin", set())):
            metadata["adapter"] = "edit_mode"
        elif (metadata.get("id") == "plugins_command_scanner" and metadata.get("version") == "1.0.1"
                and "CustomTextWatcher" in classes
                and {"on_plugin_load", "refresh_commands_cache", "show_interactive_menu", "attach_watcher"}
                <= methods.get("PluginCommandsScanner", set())):
            metadata["adapter"] = "command_scanner"
        elif (metadata.get("id") == "card_reading" and metadata.get("version") == "1.0"
                and has_deck and "android.webkit" in imports
                and {"on_plugin_load", "on_send_message_hook", "_on_menu_click", "_show_dialog"}
                <= methods.get("CardReadingPlugin", set())):
            metadata["adapter"] = "card_reading"
        elif (metadata.get("id") == "chess_game" and "Game" in classes
                and {"on_plugin_load", "on_send_message_hook", "_open_game", "_load_game", "_stats"}
                <= methods.get("ChessPlugin", set())):
            metadata["adapter"] = "chess"
        elif (metadata.get("id") == "altushka_clicker_pg" and metadata.get("version") == "2.0"
                and "TC" in classes and not required_tables
                and {"on_plugin_load", "handle_click", "_buy_upgrade", "_buy_card", "_update_fever",
                     "_open_lucky_box", "_passive_loop", "_do_prestige", "_refresh_daily_quests"}
                <= methods.get("AltushkaClickerPlugin", set())):
            metadata["adapter"] = "clicker"
        elif (metadata.get("id") == "kubicki" and "ActivityResultHook" in classes
                and {"on_plugin_load", "on_plugin_unload"} <= methods.get("Hybrid3DCubesPlugin", set())):
            metadata["adapter"] = "cubes"
        elif (metadata.get("id") == "boykisser_meow" and "_BoykisserInstance" in classes
                and {"on_plugin_load", "create_settings", "on_send_message_hook"}
                <= methods.get("BoykisserMeowPlugin", set())):
            metadata["adapter"] = "pet"
        elif mobile:
            metadata["android"] = ", ".join(mobile[:3])
    if "min_version" in metadata:
        metadata.setdefault("app_version", ">=" + str(metadata.pop("min_version")))
    return metadata
)PY";

const char kExteraUtilsClassesModule[] = R"PY(
class Base:
    pass


class PyObj:
    pass


def java_subclass(*args, **kwargs):
    def decorator(cls):
        return cls

    if args and isinstance(args[0], type):
        return args[0]
    return decorator


def joverride(*args, **kwargs):
    def decorator(fn):
        return fn

    if args and callable(args[0]) and not isinstance(args[0], str):
        return args[0]
    return decorator


def jmvelmethod(*args, **kwargs):
    return joverride(*args, **kwargs)


def release_plugin(plugin_id=None):
    return None
)PY";

const char kLogUtilsModule[] = R"PY(
import _eg_runtime


class Logger:
    def __init__(self, name):
        self.name = name

    def __getattr__(self, item):
        def log(*args, **kwargs):
            _eg_runtime.log(" ".join(str(arg) for arg in args))
        return log


def _plugin_logger(plugin_id):
    return Logger("plugin." + plugin_id)


def _reset_plugin_logger(plugin_id):
    pass
)PY";

const char kFileUtilsModule[] = R"PY(
def get_files_dir():
    import os
    import _eg_runtime
    return os.path.join(_eg_runtime.plugin_directory(), "files")


def ensure_dir_exists(path):
    import os
    os.makedirs(path, exist_ok=True)
    return path


class FilesController:
    class FileInfo:
        def __init__(self, ext="", **kwargs):
            self.ext = ext
            self.__dict__.update(kwargs)

    @staticmethod
    def register(file_info):
        return None

    @staticmethod
    def unregister(ext, secret):
        return None

    @staticmethod
    def _stop():
        return None
)PY";

const char kIntentsModule[] = R"PY(
class IntentsManager:
    class HandlerInfo:
        def __init__(self, **kwargs):
            self.__dict__.update(kwargs)

    class HandlerHandle:
        def __init__(self, handler_id=""):
            self.handler_id = handler_id

        def unhandle(self):
            return None

    @staticmethod
    def new_global_before_handler(info):
        return IntentsManager.HandlerHandle()

    @staticmethod
    def new_global_after_handler(info):
        return IntentsManager.HandlerHandle()

    @staticmethod
    def unhandle(handler_id):
        return None

    @staticmethod
    def _stop():
        return None
)PY";

const char kMarkdownUtilsModule[] = R"PY(
from dataclasses import dataclass, field


class TLEntityType:
    BOLD = "bold"
    ITALIC = "italic"
    UNDERLINE = "underline"
    STRIKE = "strike"
    SPOILER = "spoiler"
    CODE = "code"
    PRE = "pre"
    BLOCKQUOTE = "blockquote"
    TEXT_URL = "text_url"


@dataclass
class RawEntity:
    type: str = ""
    offset: int = 0
    length: int = 0
    user_id: str = ""

    def to_tlrpc_object(self):
        item = {"type": self.type, "offset": self.offset, "length": self.length}
        if self.user_id:
            item["user_id"] = str(self.user_id)
        return item


@dataclass
class ParsedMessage:
    text: str = ""
    entities: list = field(default_factory=list)


def count_chars_until(string, stop_chars, start_index=0):
    for index in range(start_index, len(string)):
        if string[index] in stop_chars:
            return index - start_index
    return len(string) - start_index


def to_utf16_len(s):
    return len(s.encode("utf-16-le")) // 2


# A flat subset of Telegram markdown. Keep unmatched punctuation and
# underscores in usernames literal. Restrict link targets to user mentions.
import re

_MARKS = {"**": "bold", "*": "bold", "_": "italic", "__": "underline",
          "~~": "strike", "||": "spoiler", "`": "code"}
_TOKEN = re.compile(
    r"\[([^\]\n]{1,256})\]\(tg://user\?id=([1-9][0-9]{0,14})\)"
    r"|(?<![\w@])(\*\*|\*|__|_|~~|\|\||`)([^\n\[]{1,4096}?)\3(?!\w)")


def parse_markdown(markdown):
    source = str(markdown or "")
    entities, parts = [], []
    start = offset = 0
    for match in _TOKEN.finditer(source):
        if len(entities) >= 100:
            break
        label, user_id, mark, value = match.groups()
        prefix = source[start:match.start()]
        value = label or value
        offset += to_utf16_len(prefix)
        length = to_utf16_len(value)
        kind = "mention" if label else _MARKS[mark]
        entities.append(RawEntity(kind, offset, length, user_id or ""))
        parts.extend((prefix, value))
        start = match.end()
        offset += length
    parts.append(source[start:])
    return ParsedMessage("".join(parts), entities)
)PY";

const char kUiModule[] = R"PY(

)PY";

const char kUiSettingsModule[] = R"PY(
from dataclasses import dataclass, field

TYPE_SWITCH = "switch"
TYPE_INPUT = "input"
TYPE_SELECTOR = "selector"
TYPE_HEADER = "header"
TYPE_DIVIDER = "divider"
TYPE_TEXT = "text"
TYPE_EDIT_TEXT = "edit_text"
TYPE_CUSTOM = "custom"


@dataclass
class Switch:
    key: str
    text: str
    default: bool
    subtext: str = None
    icon: str = None
    on_change: object = field(default=None, compare=False, repr=False)
    type: str = field(default=TYPE_SWITCH, init=False)
    on_long_click: object = field(default=None, compare=False, repr=False)
    link_alias: str = None


@dataclass
class Selector:
    key: str
    text: str
    default: int
    items: list
    icon: str = None
    on_change: object = field(default=None, compare=False, repr=False)
    type: str = field(default=TYPE_SELECTOR, init=False)
    on_long_click: object = field(default=None, compare=False, repr=False)
    link_alias: str = None


@dataclass
class Input:
    key: str
    text: str
    default: str = ""
    subtext: str = None
    icon: str = None
    on_change: object = field(default=None, compare=False, repr=False)
    type: str = field(default=TYPE_INPUT, init=False)
    on_long_click: object = field(default=None, compare=False, repr=False)
    link_alias: str = None


@dataclass
class Text:
    text: str
    subtext: str = None
    icon: str = None
    accent: bool = False
    red: bool = False
    on_click: object = field(default=None, compare=False, repr=False)
    create_sub_fragment: object = field(default=None, compare=False, repr=False)
    type: str = field(default=TYPE_TEXT, init=False)
    on_long_click: object = field(default=None, compare=False, repr=False)
    link_alias: str = None


@dataclass
class Header:
    text: str
    type: str = field(default=TYPE_HEADER, init=False)


@dataclass
class Divider:
    text: str = None
    type: str = field(default=TYPE_DIVIDER, init=False)


@dataclass
class EditText:
    key: str
    hint: str
    default: str = ""
    multiline: bool = False
    max_length: int = 256
    mask: str = None
    on_change: object = field(default=None, compare=False, repr=False)
    type: str = field(default=TYPE_EDIT_TEXT, init=False)


@dataclass
class Custom:
    item: object = field(default=None, compare=False, repr=False)
    view: object = field(default=None, compare=False, repr=False)
    factory: object = field(default=None, compare=False, repr=False)
    factory_args: object = field(default=None, compare=False, repr=False)
    on_click: object = field(default=None, compare=False, repr=False)
    on_long_click: object = field(default=None, compare=False, repr=False)
    create_sub_fragment: object = field(default=None, compare=False, repr=False)
    link_alias: str = None
    type: str = field(default=TYPE_CUSTOM, init=False)


class SimpleSettingFactory:
    def __init__(self, *args, **kwargs):
        self.args = args
        self.kwargs = kwargs
)PY";

const char kUiAlertModule[] = R"PY(
import inspect
import itertools
import _eg_runtime


def _call(listener, *variants):
    if listener is None:
        return
    try:
        signature = inspect.signature(listener)
    except (TypeError, ValueError):
        return listener(*variants[0])
    for args in variants:
        try:
            signature.bind(*args)
        except TypeError:
            continue
        return listener(*args)
    return listener()


class AlertDialogBuilder:
    ALERT_TYPE_MESSAGE = 0
    BUTTON_POSITIVE = -1
    BUTTON_NEGATIVE = -2
    BUTTON_NEUTRAL = -3

    def __init__(self, context=None, progress_style=None):
        self.context = context
        self.title = self.message = ""
        self._options = {"cancelable": True}
        self._buttons = {}
        self._items = None
        self._on_dismiss = self._on_cancel = None

    def set_title(self, title):
        self.title = str(title or "")[:256]
        return self

    def set_message(self, message):
        self.message = str(message or "")[:8192]
        return self

    def _button(self, name, code, text, callback):
        self._options[name] = str(text or "")[:64]
        self._buttons[code] = callback
        return self

    def set_positive_button(self, text, listener=None):
        return self._button("positive", self.BUTTON_POSITIVE, text, listener)

    def set_negative_button(self, text, listener=None):
        return self._button("negative", self.BUTTON_NEGATIVE, text, listener)

    def set_neutral_button(self, text, listener=None):
        return self._button("neutral", self.BUTTON_NEUTRAL, text, listener)

    def set_items(self, items, listener=None):
        self._options["items"] = [str(item)[:256] for item in itertools.islice(items, 128)]
        self._items = listener
        return self

    def set_cancelable(self, cancelable):
        self._options["cancelable"] = bool(cancelable)
        return self

    def set_on_dismiss_listener(self, listener):
        self._on_dismiss = listener
        return self

    def set_on_cancel_listener(self, listener):
        self._on_cancel = listener
        return self

    def create(self):
        return self

    def show(self):
        options = dict(self._options, title=self.title, message=self.message)
        return self if _eg_runtime.show_alert(self, options) else None

    def dismiss(self):
        _eg_runtime.dismiss_alert(self)

    def _finish(self, choice):
        try:
            if choice == -4 and not self._dismissed:
                _call(self._on_cancel, (self,))
            elif choice in self._buttons:
                button = _eg_runtime._dialog_button.set(True)
                try:
                    _call(self._buttons[choice], (self, choice), (self,))
                finally:
                    _eg_runtime._dialog_button.reset(button)
            elif 0 <= choice < len(self._options.get("items", ())):
                _call(self._items, (self, choice), (choice,))
        finally:
            _call(self._on_dismiss, (self,))

    def __getattr__(self, name):
        if name.startswith("_"):
            raise AttributeError(name)

        def call(*args, **kwargs):
            return self
        return call
)PY";

const char kUiBulletinModule[] = R"PY(
def _toast(message):
    from _eg_runtime import toast
    return toast(message)


class BulletinHelper:
    DURATION_SHORT = 1500
    DURATION_LONG = 2750
    DURATION_PROLONG = 5000

    @classmethod
    def show_info(cls, message, fragment=None):
        return _toast(message)

    @classmethod
    def show_error(cls, message, fragment=None):
        return _toast(message)

    @classmethod
    def show_success(cls, message, fragment=None):
        return _toast(message)

    @classmethod
    def show_warning(cls, message, fragment=None):
        return _toast(message)
)PY";

const char kXposedModule[] = R"PY(
class XposedBridge:
    @staticmethod
    def hookMethod(member, callback):
        return None

    @staticmethod
    def hookAllMethods(clazz, name, callback):
        return []

    @staticmethod
    def hookAllConstructors(clazz, callback):
        return []


class XC_MethodHook:
    class MethodHookParam:
        pass

    class Unhook:
        def unhook(self):
            return None
)PY";

const char kComExteragramModule[] = R"PY(
class _Unsupported:
    def __init__(self, name):
        self._name = name

    def __getattr__(self, item):
        raise NotImplementedError(
            "%s.%s is not available on desktop" % (self._name, item))


def __getattr__(name):
    if name.startswith("__"):
        raise AttributeError(name)
    return _Unsupported("com.exteragram." + name)
)PY";

const char kComExteragramPluginsModule[] = R"PY(
class _Singleton:
    @staticmethod
    def getInstance():
        return _Singleton()

    @staticmethod
    def addEventHook(plugin_id, name, match_substring, priority):
        import _eg_runtime
        _eg_runtime.log(
            "addEventHook(%s, %s) is handled by BasePlugin.add_hook"
            % (plugin_id, name))

    @staticmethod
    def removeEventHook(plugin_id, name):
        import _eg_runtime
        _eg_runtime.unregister_hooks(plugin_id, name)

    @staticmethod
    def loadPluginSettings(plugin_id):
        return None

    @staticmethod
    def addXposedHook(plugin_id, unhook):
        return None

    @staticmethod
    def addXposedHooks(plugin_id, unhooks):
        return None

    @staticmethod
    def removeXposedHook(plugin_id, unhook):
        return None

    @staticmethod
    def addPartialHook(plugin_id, handle):
        return None

    @staticmethod
    def removePartialHook(plugin_id, handle):
        return None

    @staticmethod
    def addMenuItem(plugin_id, properties):
        return None

    @staticmethod
    def removeMenuItem(plugin_id, item_id):
        return None


class PluginsController(_Singleton):
    pass


class PluginsConstants:
    SEND_MESSAGE_HOOK = "send_message_hook"

    class Strategy:
        CANCEL = 0
        MODIFY = 1
        DEFAULT = 2
        MODIFY_FINAL = 3
)PY";


struct ModuleEntry {
	const char *name;
	const char *source;
};

const ModuleEntry kModules[] = {
	{ "_eg_runtime", kRuntimeModule },
	{ "_sdk_version", kSdkVersionModule },
	{ "base_plugin", kBasePluginModule },
	{ "hook_utils", kHookUtilsModule },
	{ "client_utils", kClientUtilsModule },
	{ "plugin_settings", kPluginSettingsModule },
	{ "java", kJavaModule },
	{ "java.lang", kJavaLangModule },
	{ "java.io", kJavaIoModule },
	{ "java.util", kJavaUtilModule },
	{ "org.telegram.tgnet", kTelegramTgnetModule },
	{ "org.telegram.messenger", kTelegramMessengerModule },
	{ "android_utils", kAndroidUtilsModule },
	{ "extera_utils", kExteraUtilsModule },
	{ "extera_utils.lifecycle", kExteraUtilsLifecycleModule },
	{ "extera_utils.text_formatting", kExteraUtilsTextFormattingModule },
	{ "extera_utils.get_caller", kExteraUtilsGetCallerModule },
	{ "extera_utils.metadata_parser", kExteraUtilsMetadataParserModule },
	{ "extera_utils.classes", kExteraUtilsClassesModule },
	{ "log_utils", kLogUtilsModule },
	{ "file_utils", kFileUtilsModule },
	{ "intents", kIntentsModule },
	{ "markdown_utils", kMarkdownUtilsModule },
	{ "ui", kUiModule },
	{ "ui.settings", kUiSettingsModule },
	{ "ui.alert", kUiAlertModule },
	{ "ui.bulletin", kUiBulletinModule },
	{ "de.robv.android.xposed", kXposedModule },
	{ "com.exteragram", kComExteragramModule },
	{ "com.exteragram.plugins", kComExteragramPluginsModule },
};

QByteArray Module(const QString &name) {
	for (const auto &entry : kModules) {
		if (name == QLatin1String(entry.name)) {
			return QByteArray(entry.source);
		}
	}
	return {};
}

QStringList Names() {
	auto result = QStringList();
	for (const auto &entry : kModules) {
		result.push_back(QString::fromLatin1(entry.name));
	}
	return result;
}

} // namespace Plugins::PythonShims
