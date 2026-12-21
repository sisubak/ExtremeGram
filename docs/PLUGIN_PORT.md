# Porting the exteraGram plugin system to ExtremeGram Desktop

This document describes how exteraGram plugins are structured, the host API
they expect, which subset can be supported on desktop, and how the desktop
host in `Telegram/SourceFiles/plugins/` implements it
(`plugin_python.h/.cpp`, `plugin_pyshims.h/.cpp`).

Reference sources: the exteraGram Python SDK downloaded to
`/tmp/opencode/extera-plugins` (`src/base_plugin.py`, `src/hook_utils.py`,
`src/client_utils.py`, `src/plugin_settings.py`, `src/_sdk_version.py`,
`src/elyxcore/`, `src/extera_utils/`, `examples/`, `README.md`). The Android
host (Kotlin `PluginsController`, `PluginsConstants`, the Xposed bridge) and
some SDK modules are not part of that download; where this document describes
their behaviour it is inferred from how the SDK sources use them and is marked
as such. The SDK is GPLv3+ with exteraGram's additional terms; the desktop
shims are written from scratch against the documented API, so no SDK code is
copied into ExtremeGram.

## 1. How an exteraGram plugin is structured

A plugin is one Python file with the `.plugin` extension. Metadata lives in
module-level dunders that the loader parses statically
(`extera_utils/metadata_parser.py`) without executing the file:

| Key | Meaning |
| --- | --- |
| `__id__` | Unique plugin id, used for settings and hooks |
| `__name__` | Display name |
| `__description__` | Description shown in the plugin list |
| `__author__` | Author |
| `__version__` | Version string |
| `__icon__` | Icon reference |
| `__min_version__` / `__app_version__` | Required app version (`>=13.2.1`) |
| `__sdk_version__` | Required SDK version (`>=1.4.6.4`) |
| `__requirements__` | Python packages to install |
| `__category__` | Category for the plugin list |

The body imports SDK modules by top-level name:

```python
from base_plugin import BasePlugin, HookResult, HookStrategy
from hook_utils import get_method, get_field
from client_utils import send_text, get_client
import plugin_settings
```

and defines one subclass of `BasePlugin`. The engine finds it with
`BasePlugin._findPluginClass(module)`, which scans the module members for a
class whose MRO contains `BasePlugin` and is not `BasePlugin` itself.

Lifecycle, as implemented by `BasePlugin` and the engine:

| Method | When |
| --- | --- |
| `on_plugin_load()` | After the instance is created, metadata assigned and the plugin enabled |
| `create_settings()` | Returns setting descriptors for the settings screen |
| `on_app_event(event)` | `AppEvent.START/STOP/PAUSE/RESUME` |
| `on_plugin_unload()` | Before the plugin is disabled or reloaded |

`BasePlugin` helpers:

| Helper | Semantics |
| --- | --- |
| `self.add_hook(name, match_substring=False, priority=0)` | Subscribes a named event hook; the engine calls `self.<name>_hook(...)` when the event fires |
| `self.add_on_send_message_hook(priority=0)` | Shortcut for the send-message hook (`PluginsConstants.SEND_MESSAGE_HOOK`; the desktop shim names it `"send_message_hook"`) |
| `self.remove_hook(name)` | Removes a named hook |
| `self.get_setting(key, default)` / `self.set_setting(key, value, reload_settings=False)` | Per-plugin settings |
| `self.export_settings()` / `self.import_settings(settings)` | Whole settings dict |
| `self.log(message)` / `self.logger` | Host logger |
| `self.client(account=None)` | `client_utils.AccountClient` for one account |
| `self.add_menu_item(MenuItemData)` / `remove_menu_item(id)` | Context/drawer menu entries |
| `self.hook_method(...)`, `hook_all_methods(...)`, `hook_all_constructors(...)` | Xposed hooks on Java methods |
| `self.hook_call_site/field_read/field_write/string_constant/return_value(...)` | Partial hooks on bytecode instructions |
| `self.add_file_hook(info)` / `add_intent_hook(info, type)` | File sending and intent interception |
| `self.register_cleanup(fn)` | Runs `fn` when the plugin unloads |

Plugins are enabled per id by the host, and hooks are scoped to the plugin
lifecycle (`extera_utils/lifecycle.py`): disabling a plugin unhooks everything
it registered and calls `on_plugin_unload()`. Settings are per id as well; the
SDK migrates `plugin_setting_<id>_<key>` SharedPreferences entries into
`plugin_settings.json`.

## 2. Host API expected by the SDK

### 2.1 `base_plugin`

Imports from the host: `_sdk_version`, `extera_utils.lifecycle`,
`file_utils.FilesController`, `intents.IntentsManager`, `plugin_settings`,
`android_utils.log`, `log_utils`, `de.robv.android.xposed`
(`XposedBridge`, `XC_MethodHook`), the Chaquopy `java` bridge, and
exteraGram's own Java classes `com.exteragram.messenger.plugins.PluginsController`,
`...plugins.hooks.HookFilter`, `...plugins.xposed.PyMethodHook` /
`PyMethodReplacement`.

Core Java entry points:

- `PluginsController.getInstance().addEventHook(pluginId, name, matchSubstring, priority)`
- `PluginsController.getInstance().removeEventHook(pluginId, name)`
- `PluginsController.getInstance().addXposedHook(pluginId, unhook)` /
  `addXposedHooks(pluginId, list)` / `removeXposedHook(pluginId, unhook)`
- `PluginsController.getInstance().addPartialHook(pluginId, handle)` /
  `removePartialHook(pluginId, handle)`
- `PluginsController.getInstance().addMenuItem(pluginId, properties)` /
  `removeMenuItem(pluginId, itemId)`
- `PluginsController.getInstance().loadPluginSettings(pluginId)`
- `XposedBridge.hookMethod(member, callback)` / `hookAllMethods` /
  `hookAllConstructors`

Named event hooks are strings from `PluginsConstants`. A plugin implements
`<hook>_hook` methods and the engine calls them with the event data. A
`HookResult(strategy, ...)` lets the hook cancel the event (`CANCEL`), replace
the value (`MODIFY`), replace it and stop further hooks (`MODIFY_FINAL`) or
continue (`DEFAULT`); `HookResult.params` carries a modified send-message
parameter object. The exact ordering and strategy handling live in the Kotlin
host, which is not part of the local reference; the desktop dispatch mirrors
the observable behaviour (higher priority first, `after` hooks last). The
send-message hook is `PluginsConstants.SEND_MESSAGE_HOOK`.

### 2.2 `hook_utils`

Helpers over Java reflection: `find_class(name)`, `java_class(clazz)`,
`get_method(clazz, name, *paramTypes)`, `get_constructor(clazz, *paramTypes)`,
`get_field(clazz, name)`, `get_private_field(obj, name)`,
`set_private_field(obj, name, value)`, `get_static_private_field(clazz, name)`,
`set_static_private_field(clazz, name, value)`. Each returns the accessible
Java reflection object (`Method`, `Field`, ...) or `None`.

`HookPriority`, `replace`, `after` and `instead` are **not** part of the
current SDK sources; they come from earlier SDK releases and older plugins
still use them. The desktop host provides them as a compatibility layer in
addition to the modern named-hook API.

### 2.3 `client_utils`

Imports from the host: `_sdk_version`, `java.io.File`, `java.lang.Object`,
`java.util` (`ArrayList`, `HashMap`, `Arrays`), Android
`Bitmap`/`MediaMetadataRetriever`/`MimeTypeMap`, the `org.telegram.messenger`
classes (`AccountInstance`, `AndroidUtilities`, `DispatchQueue`,
`ImageLoader`, `MediaController`, `MessageObject`, `NotificationCenter`,
`SendMessagesHelper`, `UserConfig`, `Utilities`), `org.telegram.tgnet`
(`RequestDelegate`, `TLObject`, `TLRPC`), `org.telegram.ui.LaunchActivity`,
`PluginsController`, `android_utils` (`log`, `run_on_ui_thread`, `R`),
`extera_utils.text_formatting.parse_text`, `extera_utils.get_caller.get_plugin_id`
and `extera_utils.lifecycle`.

Public surface:

| Function | Semantics |
| --- | --- |
| `send_text(peer, text, *, account=None, parse_mode=None, **kwargs)` | Sends text to `peer` |
| `send_message(params: dict, parse_mode=None, *, account=None)` | Low-level send (`peer`, `message`, `replyToMsg`, ...) |
| `send_photo/send_document/send_video/send_audio(peer, path, caption="", ...)` | Sends media |
| `edit_message(message_obj, text=None, file_path=None, with_spoiler=False, ...)` | Edits a message |
| `send_request(request, fn, *, account=None)` | Sends an MTProto request; `fn(response, error)` |
| `get_selected_account()` | Account selected in the UI |
| `get_hook_account()` / `account_scope(account)` | Account of the event being handled |
| `get_account_instance(account=None)` and the `get_*_controller` family | Access to Telegram internals |
| `get_client(account=None)` | `AccountClient` bundling the above |
| `run_on_queue(fn, queue_name=PLUGINS_QUEUE, delay=0)` | Posts `fn` to a `DispatchQueue` |

Queue names: `stageQueue`, `globalQueue`, `cacheClearQueue`, `searchQueue`,
`phoneBookQueue`, `themeQueue`, `externalNetworkQueue`, `pluginsQueue`.

### 2.4 `plugin_settings`

Backed by `plugin_settings.json` in the plugins directory on Android:
`init(plugins_dir_path, all_shared_prefs)`, `get_setting(plugin_id, key,
default)`, `set_setting`, `get_all_settings`, `set_all_settings`,
`clear_settings`. Values are deep-copied arbitrary Python objects; the module
caches them in memory and writes the JSON file atomically on change.

### 2.5 `_sdk_version`

`__version__`, `version` tuple, `version_str`, `__beta__`/`beta`, `X`
(build info holder) and `Z`, the safe-mode importer whose `c()` guard raises
when the SDK is not initialized or safe mode is on.

### 2.6 `elyxcore` and `ui`

`elyxcore` is the engine for `.elyx` archives (`metainfo.yaml`, `refmap.yaml`,
bundled wheels, assets, `MVEL` conditions). It is a separate format from
`.plugin` files and depends on a large Java side. The desktop shim serves
`ui.settings` (setting descriptors such as `Switch`, `Selector`, `Input`,
`Text`, `Header`, `Divider`, `EditText`, `Custom`), `ui.alert` and
`ui.bulletin` (mapped to toasts); the real SDK's `ui` modules are bound to
Android views, which do not exist on desktop.

## 3. What is feasible on desktop

On Android the SDK runs on ART through Chaquopy and hooks Java methods with
Xposed. ExtremeGram Desktop is C++/Qt6, so there is no Java object graph and
no Xposed.

| exteraGram feature | Desktop status |
| --- | --- |
| `.plugin` discovery and static metadata parsing | Supported |
| `base_plugin.BasePlugin` lifecycle, `_findPluginClass` | Supported (shim) |
| Named event hooks with priority | Supported for incoming/outgoing message events |
| `HookPriority`, `replace`/`after`/`instead`, `register_hook` | Supported as a compatibility layer on the same events |
| `send_message_hook` / `on_send_message_hook` | Supported for messages sent through the plugin host |
| `plugin_settings` | Supported, persisted per plugin in `tdata/plugins/settings/<id>.json` |
| `client_utils.send_text` / `send_message` | Supported through the host API |
| `client_utils` account/controller getters | Stubbed: clear "unsupported on desktop" errors |
| Media sending (`send_photo`, ...), `edit_message` | Not supported |
| `send_request` (MTProto) | Not supported |
| `hook_utils` reflection helpers | Stubbed: return `None` and log |
| `hook_method` / partial hooks (Xposed) | Not supported |
| Menu items, file hooks, intents | Not supported |
| `ui.settings` descriptors | Importable data classes; no settings UI yet |
| `ui.alert` / `ui.bulletin` | Stubbed (`bulletin` maps to toasts) |
| `.elyx` plugins | Not supported |

A plugin written against the cross-platform part of the API (read a message,
rewrite or send text, keep settings) runs unchanged; a plugin that hooks
Telegram's Java internals does not.

## 4. Desktop host design

### 4.1 Building

`Telegram/CMakeLists.txt` looks for the embeddable interpreter:

```cmake
find_package(Python3 COMPONENTS Development.Embed)
```

and defines `TDESKTOP_PLUGINS_PYTHON`, an option that defaults to `ON` only
when `Python3_Development.Embed_FOUND`. When the option is on, the target is
compiled with `TDESKTOP_USE_PYTHON_PLUGINS` and linked with `Python3::Python`.
All Python host code is inside `#if TDESKTOP_USE_PYTHON_PLUGINS`, so builds
without the Python development headers are unaffected and still provide the
native `.so`/`.dll` plugin backend.

The embeddable library and its standard library have to be present at runtime
(the interpreter is not bundled into the binary).

### 4.2 Runtime

- One CPython interpreter per process, started lazily by `PythonStart()` and
  never finalized (so `PythonReload()` can restart the plugin set safely).
  The GIL is released after initialization; every entry point acquires it
  with `PyGILState_Ensure()`.
- `_eg_host` is a built-in module created by the host and also registered as
  `py` and `eg_host` in `sys.modules`. A bootstrapped `MetaPathFinder`/
  `Loader` serves the shim modules (`base_plugin`, `hook_utils`,
  `client_utils`, `plugin_settings`, `_sdk_version`, `extera_utils.*`,
  `java.*`, `ui.*`, ...) from C++ string constants in
  `plugin_pyshims.cpp`. Nothing is written to disk.
- Each `*.plugin` file is executed as a module named after its `__id__`
  (registered in `sys.modules` first, so `dataclasses` and pickling work), with
  the plugin directory on `sys.path` for sibling imports.
- Plugins are discovered in `tdata/plugins`, and enabled state is stored in
  `tdata/plugins/python_state.json`. Settings use the same per-plugin JSON
  layout as native plugins: `tdata/plugins/settings/<id>.json`.
- Incoming messages are dispatched from a subscription to
  `Data::Session::newItemAdded()` of every account session, attached through
  `Main::Domain::activeSessionChanges()` / `accountsChanges()`. Outgoing
  messages are dispatched around sends made through the host and, after they
  are added, from the same subscription for the `after` phase.

### 4.3 The `_eg_host` namespace

| Python function | C++ host function |
| --- | --- |
| `_eg_host.log(message)` | `LOG` through the client log |
| `_eg_host.bind_plugin(id)` | Selects the plugin whose settings are current |
| `_eg_host.plugin_id()` / `plugin_directory()` | Plugin identity |
| `_eg_host.get_setting(plugin_id, key, default_json)` | Per-plugin settings get |
| `_eg_host.set_setting(plugin_id, key, value_json)` | Per-plugin settings set and save |
| `_eg_host.get_all_settings(plugin_id)` / `set_all_settings` / `clear_settings` | Whole settings object |
| `_eg_host.send_text(text)` | `EGHostApi::send_text` (active chat) |
| `_eg_host.send_text_to(peer_id, text)` | `send_text_to` |
| `_eg_host.active_chat_peer_id()` | `active_chat_peer_id` |
| `_eg_host.toast(text)` | `show_toast` |
| `_eg_host.contains_telegram_link(text)` / `strip_telegram_links(text)` | Anti-ad helpers |
| `_eg_host.shim_source(name)` / `shim_names()` | Shim module registry for the importer |

Settings values cross the boundary as JSON text, so arbitrary JSON-compatible
Python values (bool, int, float, str, list, dict, None) round-trip.

`client_utils.send_text(peer, text)` maps to `_eg_host.send_text_to(peer,
text)`; `client_utils.send_message` without a peer uses `_eg_host.send_text`.
Media helpers raise `NotImplementedError`.

### 4.4 Hook dispatch

The shims keep a registry (`_eg_runtime.HOOKS`) keyed by event name. Each entry
holds the plugin id, the callback, the priority (higher runs first; the legacy
`HookPriority` values are `HIGHEST = 100`, `HIGH = 50`, `NORMAL = 0`,
`LOW = -50`, `LOWEST = -100`) and the mode:

- `before` / `replace`: the callback may return the new message text, or
  `_eg_runtime.CANCEL` / `False` to cancel.
- `after`: observes the final value and cannot change it.

Events:

- `message_incoming` - fired when a new incoming item is added. The `Message`
  object exposes `peer_id`, `message_id`, `text`, `sender_name`, `account`,
  plus mutable `text` and `deleted` (a flag; the desktop host does not remove
  the item).
- `message_outgoing` - fired for outgoing messages (`phase="pre"` before the
  send, `phase="post"` after the item exists). Mutable `text`, cancellable in
  the pre phase.
- `send_message_hook` - the exteraGram send-message hook
  (`on_send_message_hook(account, params)` returning
  `HookResult(strategy=..., params=...)`).
- `chat_opened` - defined by the shims; not wired to a desktop signal yet.

C++ serializes the event as JSON, calls `_eg_runtime.dispatch(event, json)`
and reads back `text`, `cancelled`, `handled` and `peer_id`. Plugin exceptions
are logged with the plugin id and never break dispatch. A plugin that sends a
message from a hook does not re-enter the hooks recursively (reentrancy guard).

### 4.5 Public API

`plugin_python.h` is the interface for the plugin manager UI and the rest of
the client:

```cpp
bool PythonAvailable();
QStringList PythonShimModules();
bool PythonStart(const QString &directory);
void PythonFinish();
void PythonReload(const QString &directory);
bool PythonLoadPlugin(const QString &id, const QString &path,
    const QString &directory, QString *error);
void PythonUnloadPlugin(const QString &id);
bool PythonPluginLoaded(const QString &id);
bool PythonSetEnabled(const QString &id, bool enabled);
std::vector<PythonPluginInfo> PythonList();
PluginPythonResult PythonDispatch(const QString &event,
    const PluginPythonEvent &data);
void PythonNotifyItem(not_null<HistoryItem*> item);
QString PythonLastError();
```

Native `.so`/`.dll` plugins keep their own backend and state; both kinds are
listed by the UI, which merges `Plugins::List()` and `PythonList()` and routes
toggles to `Plugins::SetEnabled` or `PythonSetEnabled`.

## 5. Limitations

- Hooks run synchronously on the thread that fired them, under the GIL.
- The `java` shim provides no real classes: `import java.lang` works, but
  attribute access raises `NotImplementedError` with the class name. Unknown
  packages under the usual Java roots (`java`, `android`, `com`, `org`, `de`,
  ...) are served as lazy placeholder modules whose attributes chain and raise
  only when called.
- No Xposed-style method hooks, no bytecode partial hooks, no menu items.
- No media sending, no raw MTProto requests.
- Incoming `replace` hooks are applied to the message text from the event loop
  (`crl::on_main`) after the item is added; the `deleted` flag is not applied,
  the host does not remove items.
- The settings UI does not render `ui.settings` descriptors yet.
- `.elyx` archives are not supported.

### Desktop import and Type Flow

Open the plugin manager and choose **Добавить .plugin** or drop a local file.
The preview reads metadata without running the module. Imports retain the
original file in the plugins folder. Updating an existing ID replaces its
file after confirmation. Enable the plugin in the list after reviewing it.
Removing the file leaves the saved settings in place.

Type Flow 1.7 uses an Android text watcher. ExtremeGram recognizes its ID,
classes, speed table and style list, then uses a Qt renderer in the chat
composer, replies and send-files caption field. The adapter reads the
style labels and durations from the plugin. It does not execute the Android
module. Desktop controls cover typing, deletion, particles, cursor trail,
colour and the ordinary chat placeholder. Android dialogs, roulette,
preset sharing and Java method hooks are unavailable. Other plugins with
required Android UI imports need their own desktop integration. The import
check inspects top-level imports in sources up to 4 MiB. It cannot predict
every runtime dependency.

Run the parser regression test with `python3 Telegram/Tests/plugin_metadata_test.py`.
An optional path argument checks the Type Flow 1.7 file. The standalone
Qt test uses the same sources as the client.

```sh
c++ -std=c++20 -fPIC -ITelegram/SourceFiles Telegram/Tests/frost_flow_test.cpp Telegram/SourceFiles/plugins/components/type_flow.cpp $(pkg-config --cflags --libs Qt6Widgets) -o /tmp/extremegram-flow-test
QT_QPA_PLATFORM=offscreen /tmp/extremegram-flow-test
```
