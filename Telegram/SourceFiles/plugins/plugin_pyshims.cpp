/*
This file is part of ExtremeGram Desktop,
the unofficial app based on Telegram Desktop.

For license and copyright information please follow this link:
https://github.com/telegramdesktop/tdesktop/blob/master/LEGAL
*/
#include "plugins/plugin_pyshims.h"

namespace Plugins::PythonShims {

const char kRuntimeModule[] = R"PY(
import json

try:
    import _eg_host
except ImportError:
    _eg_host = None

CANCEL = object()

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
_ORDER = [0]
_plugin_id = ""
_plugin_dir = ""


def host():
    if _eg_host is None:
        raise RuntimeError("ExtremeGram host is not available")
    return _eg_host


def bind_plugin(plugin_id, directory=""):
    global _plugin_id, _plugin_dir
    _plugin_id = plugin_id or ""
    if directory:
        _plugin_dir = directory
    if _eg_host is not None and hasattr(_eg_host, "bind_plugin"):
        _eg_host.bind_plugin(_plugin_id)
    return _plugin_id


def plugin_id():
    return _plugin_id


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


def _next_order():
    _ORDER[0] += 1
    return _ORDER[0]


def register_hook(event, callback, priority=0, mode=MODE_BEFORE, plugin=None):
    if not callable(callback):
        raise TypeError("hook callback must be callable")
    owner = plugin or _plugin_id
    HOOKS.setdefault(event, []).append({
        "event": event,
        "plugin": owner,
        "callback": callback,
        "priority": int(priority),
        "mode": mode,
        "order": _next_order(),
    })
    HOOKS[event].sort(key=lambda item: (-item["priority"], item["order"]))
    return callback


def unregister_hooks(plugin_id, event=None):
    events = [event] if event else list(HOOKS.keys())
    for name in events:
        entries = HOOKS.get(name, [])
        kept = [item for item in entries if item["plugin"] != plugin_id]
        if kept:
            HOOKS[name] = kept
        else:
            HOOKS.pop(name, None)


def hooks(event):
    return list(HOOKS.get(event, ()))


def get_setting(plugin_id, key, default=None):
    raw = host().get_setting(plugin_id or _plugin_id, key, json.dumps(default))
    try:
        return json.loads(raw)
    except (TypeError, ValueError):
        return default


def set_setting(plugin_id, key, value):
    return host().set_setting(plugin_id or _plugin_id, key, json.dumps(value))


def get_all_settings(plugin_id):
    try:
        return json.loads(host().get_all_settings(plugin_id or _plugin_id) or "{}")
    except (TypeError, ValueError):
        return {}


def set_all_settings(plugin_id, settings):
    return host().set_all_settings(
        plugin_id or _plugin_id,
        json.dumps(dict(settings or {})))


def clear_settings(plugin_id):
    return host().clear_settings(plugin_id or _plugin_id)


def send_text_to(peer, text):
    return host().send_text_to(int(peer), str(text))


def send_text_active(text):
    return host().send_text(str(text))


def active_chat_peer_id():
    return host().active_chat_peer_id()


def toast(text):
    return host().toast(str(text))


class Message:
    __slots__ = (
        "peer_id", "message_id", "text", "sender_name",
        "outgoing", "account", "deleted")

    def __init__(self, data):
        self.peer_id = int(data.get("peer_id") or 0)
        self.message_id = int(data.get("message_id") or 0)
        self.text = data.get("text") or ""
        self.sender_name = data.get("sender_name") or ""
        self.outgoing = bool(data.get("outgoing"))
        self.account = int(data.get("account") or 0)
        self.deleted = False

    def to_dict(self):
        return {
            "text": self.text,
            "deleted": self.deleted,
            "peer_id": str(self.peer_id),
        }


def _bind_entry(entry):
    global _plugin_id
    owner = entry.get("plugin") or ""
    if owner and owner != _plugin_id:
        _plugin_id = owner
        if _eg_host is not None and hasattr(_eg_host, "bind_plugin"):
            _eg_host.bind_plugin(owner)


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
    import traceback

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
            if isinstance(result, str):
                message.text = result
        except Exception:
            log("hook %s of %s failed: %s" % (
                event, entry["plugin"], traceback.format_exc()))
    result = message.to_dict()
    result["cancelled"] = cancelled
    result["handled"] = handled
    return json.dumps(result)


def dispatch(event, data_json):
    previous = plugin_id()
    try:
        return _dispatch(event, data_json)
    finally:
        if plugin_id() != previous:
            bind_plugin(previous)


def _dispatch(event, data_json):
    import traceback

    data = json.loads(data_json) if data_json else {}
    if event in (
            EVENT_INCOMING, EVENT_OUTGOING,
            EVENT_SEND_MESSAGE, EVENT_CHAT_OPENED):
        return _dispatch_message(event, data)
    entries = hooks(event)
    for entry in entries:
        _bind_entry(entry)
        try:
            entry["callback"](data)
        except Exception:
            log("hook %s of %s failed: %s" % (
                event, entry["plugin"], traceback.format_exc()))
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
        self.name = self.name or module_name
        self.enabled = True
        self.initialized = True
        self._path = path
        self._directory = directory
        _eg_runtime.bind_plugin(plugin_id, directory)
        return self

    @classmethod
    def _findPluginClass(cls, module):
        for _, obj in inspect.getmembers(module):
            if inspect.isclass(obj) and issubclass(obj, cls) and obj is not cls:
                return obj
        return None

    def on_plugin_load(self):
        pass

    def _invoke_plugin_unload(self):
        try:
            self.on_plugin_unload()
        finally:
            while self._cleanups:
                cleanup = self._cleanups.pop()
                try:
                    cleanup()
                except Exception:
                    import traceback
                    _eg_runtime.log(traceback.format_exc())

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

        params = SendMessageParams(
            peer=message.peer_id,
            message=message.text,
            account=message.account)
        result = self.on_send_message_hook(message.account, params)
        if not result:
            return None
        strategy = getattr(result, "strategy", HookStrategy.DEFAULT)
        if strategy == HookStrategy.CANCEL:
            return CANCEL
        if strategy in (HookStrategy.MODIFY, HookStrategy.MODIFY_FINAL):
            updated = getattr(result, "params", None)
            if updated is not None:
                peer = getattr(updated, "peer", None)
                if peer is not None:
                    message.peer_id = int(peer)
                text = getattr(updated, "message", None)
                if text is not None:
                    message.text = text
                return message.text
        return None

    def _hook_callback(self, name):
        if name == EVENT_SEND_MESSAGE:
            return self._run_send_message_hook
        callback = getattr(self, name + "_hook", None)
        if callable(callback):
            return callback
        raise AttributeError("Plugin method %s_hook is not defined" % name)

    def add_hook(self, name, match_substring=False, priority=0):
        callback = self._hook_callback(name)
        _eg_runtime.register_hook(name, callback, priority, MODE_REPLACE, self.id)
        self._hooks.append((name, callback))
        return callback

    def add_on_send_message_hook(self, priority=0):
        return self.add_hook(EVENT_SEND_MESSAGE, False, priority)

    def remove_hook(self, name):
        _eg_runtime.unregister_hooks(self.id, name)
        self._hooks = [item for item in self._hooks if item[0] != name]

    def get_setting(self, key, default=None):
        import plugin_settings
        return plugin_settings.get_setting(self.id, key, default)

    def set_setting(self, key, value, reload_settings=False):
        import plugin_settings
        return plugin_settings.set_setting(self.id, key, value)

    def export_settings(self):
        import plugin_settings
        return plugin_settings.get_all_settings(self.id)

    def import_settings(self, settings, reload_settings=True):
        import plugin_settings
        return plugin_settings.set_all_settings(self.id, settings)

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

    def add_menu_item(self, menu_item_data):
        item = menu_item_data
        if (item.menu_type not in (MenuItemType.MAIN_MENU, MenuItemType.DRAWER_MENU,
                                   MenuItemType.MESSAGE_CONTEXT_MENU)
                or not callable(item.on_click) or item.condition is not None):
            return None
        text = " ".join(str(item.text or "").split())[:64]
        if not text:
            return None
        entries = self.__dict__.setdefault("_desktop_items", {})
        token = str(_eg_runtime._next_order())
        key = str(item.item_id or token)
        if len(entries) >= 16 and key not in entries:
            return None
        entries[key] = (token, item.menu_type, text, int(item.priority or 0), item.on_click)
        return key

    def remove_menu_item(self, item_id):
        return self.__dict__.get("_desktop_items", {}).pop(str(item_id), None) is not None

    def by_utf8xbot_86243(self, message_menu, token, payload):
        import json
        items = list(self.__dict__.get("_desktop_items", {}).values())
        result = []
        for serial, kind, text, priority, callback in items:
            if (kind == MenuItemType.MESSAGE_CONTEXT_MENU) != bool(message_menu):
                continue
            if token == serial:
                context = json.loads(payload)
                previous = _eg_runtime.plugin_id()
                try:
                    _eg_runtime.bind_plugin(self.id)
                    try:
                        inspect.signature(callback).bind(context)
                    except TypeError:
                        callback()
                    else:
                        callback(context)
                finally:
                    _eg_runtime.bind_plugin(previous)
                return "[]"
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

_hook_account = None


class _Unsupported:
    def __init__(self, name):
        self._name = name

    def __call__(self, *args, **kwargs):
        raise NotImplementedError(
            "%s is not available on desktop" % self._name)

    def __getattr__(self, item):
        raise NotImplementedError(
            "%s.%s is not available on desktop" % (self._name, item))


def get_selected_account():
    return 0


def get_hook_account():
    return _hook_account


class _AccountScope:
    def __init__(self, account):
        self.account = account

    def __enter__(self):
        global _hook_account
        self._previous = _hook_account
        _hook_account = self.account
        return self

    def __exit__(self, *args):
        global _hook_account
        _hook_account = self._previous


def account_scope(account):
    return _AccountScope(account)


def run_on_queue(fn, queue_name=PLUGINS_QUEUE, delay=0):
    return fn()


def run_on_ui_thread(fn):
    return fn()


class SendMessageParams:
    def __init__(self, peer=0, message=None, caption=None, account=0, **kwargs):
        self.peer = peer
        self.message = message
        self.caption = caption
        self.account = account
        self.entities = None
        self.replyToMsg = None
        for key, value in kwargs.items():
            setattr(self, key, value)


def send_text(peer, text, *, account=None, parse_mode=None, **kwargs):
    from extera_utils.text_formatting import parse_text
    if parse_mode:
        text = parse_text(text, parse_mode)["message"]
    return _eg_runtime.send_text_to(peer, text)


def send_message(params, parse_mode=None, *, account=None):
    params = params or {}
    peer = params.get("peer")
    text = params.get("message") or params.get("caption") or ""
    if peer is None:
        return _eg_runtime.send_text_active(text)
    return send_text(peer, text, account=account, parse_mode=parse_mode)


def send_to_active_chat(text, *, parse_mode=None):
    from extera_utils.text_formatting import parse_text
    if parse_mode:
        text = parse_text(text, parse_mode)["message"]
    return _eg_runtime.send_text_active(text)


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
    return _Unsupported("get_messages_controller")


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
    return _Unsupported("get_messages_storage")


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
    return _Unsupported("get_user_config")


def get_last_fragment():
    return _Unsupported("get_last_fragment")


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
        return send_to_active_chat(text, parse_mode=parse_mode)

    def get_account_instance(self):
        return get_account_instance(self.account)

    def get_messages_controller(self):
        return get_messages_controller(self.account)

    def get_send_messages_helper(self):
        return get_send_messages_helper(self.account)

    def get_user_config(self):
        return get_user_config(self.account)


def get_client(account=None):
    if account is None:
        account = _hook_account
    if account is None:
        account = 0
    return AccountClient(account)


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
class ArrayList(list):
    pass


class HashMap(dict):
    pass


class Arrays:
    @staticmethod
    def asList(items):
        return list(items)
)PY";

const char kAndroidUtilsModule[] = R"PY(
import _eg_runtime


def log(message):
    _eg_runtime.log(message)


def run_on_ui_thread(fn):
    return fn()


def run_on_queue(fn, delay=0):
    return fn()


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
    lines = source.splitlines(keepends=True)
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
    source = data.decode("utf-8").replace("\r\n", "\n").replace("\r", "\n")
    for statement in _metadata_statements(source):
        try:
            tree = ast.parse(statement, filename=file_path)
        except (SyntaxError, ValueError, MemoryError, RecursionError):
            continue
        for node in ast.iter_child_nodes(tree):
            if not isinstance(node, ast.Assign):
                continue
            for target in node.targets:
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
        values = {}
        for node in module.body:
            if isinstance(node, ast.ImportFrom):
                imports.add(node.module or "")
            elif isinstance(node, ast.Import):
                imports.update(alias.name for alias in node.names)
            elif isinstance(node, ast.ClassDef):
                classes.add(node.name)
            elif isinstance(node, ast.Assign) and len(node.targets) == 1:
                key = getattr(node.targets[0], "id", "")
                if key in ("SPEED_DURATIONS_MS", "TYPE_STYLE_LABELS_RU", "SPEED_LABELS_RU"):
                    try:
                        values[key] = ast.literal_eval(node.value)
                    except (ValueError, TypeError, RecursionError):
                        pass
        mobile = sorted(name for name in imports if name.split(".")[0] in
                        ("android", "androidx") or name.startswith("org.telegram."))
        durations = values.get("SPEED_DURATIONS_MS")
        styles = values.get("TYPE_STYLE_LABELS_RU")
        if (metadata.get("id") == "type_flow_exteraflow"
                and {"TypeFlowPlugin", "SmoothTextWatcher"} <= classes
                and isinstance(durations, (list, tuple)) and len(durations) == 7
                and all(type(value) is int and 40 <= value <= 350 for value in durations)
                and isinstance(styles, (list, tuple)) and len(styles) == 12
                and all(isinstance(value, str) and len(value) < 96 for value in styles)):
            metadata["flow"] = json.dumps(dict(durations=durations, styles=styles))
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


def parse_markdown(markdown):
    from extera_utils.text_formatting import parse_text
    return ParsedMessage(text=parse_text(markdown, "markdown")["message"])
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
import _eg_runtime


class AlertDialogBuilder:
    ALERT_TYPE_MESSAGE = 0

    def __init__(self, context=None, progress_style=None):
        self.context = context
        self.title = None
        self.message = None

    def set_title(self, title):
        self.title = title
        return self

    def set_message(self, message):
        self.message = message
        return self

    def show(self):
        _eg_runtime.log(
            "AlertDialogBuilder is not available on desktop: %s"
            % (self.message or self.title or ""))
        return None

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
