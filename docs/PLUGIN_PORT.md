# Porting exteraGram plugins to ExtremeGram Desktop

[Install a plugin](plugins.md#install-and-run-a-python-plugin) and try the
[runnable word counter](plugins.md#try-a-local-word-counter).
The word counter shows how one Python method can serve both a command and a
message menu action, read a saved preference and open a Qt dialog.

The desktop host embeds CPython and implements a subset of the exteraGram
SDK. Python supplies menu actions, settings descriptors, text and callbacks.
The client creates the Qt controls. The API gives plugins no direct access
to Qt widgets or Telegram's Android objects. A plugin that draws its own
Android interface needs a desktop implementation of that interface.

## Package and load a plugin

Use one UTF-8 `.py` or `.plugin` file. Put literal assignments for `__id__`,
`__name__`, `__version__`, `__author__` and `__description__` at module level.
The manager reads these before executing the plugin. Pick a stable, unique
ID such as `example.word_count`. The loader falls back to the filename stem
if the ID is absent. IDs can contain 1–128 ASCII letters, digits, hyphens,
underscores or dots, with no leading or trailing dot. Avoid names already
used by Python modules, native libraries or other plugins.

Define one `base_plugin.BasePlugin` subclass that can be constructed without
arguments. Keep registration in `on_plugin_load()`. The client registers the
module under its ID, executes its top-level code, creates the instance, sets
its metadata and calls the load handler. After a successful load,
`on_app_event(event)` receives `AppEvent.START`. Deactivation or locking
triggers `PAUSE` and returning to the active, unlocked app triggers `RESUME`.
Treat these as notifications. They do not suspend Python execution.

For a small plugin you can also define only module-level handlers with
`@register_hook`, `@replace`, `@instead` or `@after` from `base_plugin`.
The loader tracks these handlers and removes them on disable. For example,
this file changes the local display of incoming messages.

```python
from base_plugin import register_hook

__id__ = "example.uppercase"
__name__ = "Uppercase"


@register_hook("message_incoming")
def uppercase(message):
    return message.text.upper()
```

On disable or reload, the host calls `on_app_event(AppEvent.STOP)`, then
`on_plugin_unload()`. Functions passed to `self.register_cleanup(fn)`
run in reverse order. The host drops the instance's hooks, pending callbacks,
menus and settings pages. Release resources your code created, including
any worker threads. Keep callbacks short because they can block the UI.

The client uses one interpreter for all plugins. It disables automatic
`site` imports and leaves the plugin directory off `sys.path`. Keep your own
code in the approved file and use the available standard library and host
modules. The loader does not install `__requirements__` or enforce Android
app and SDK version declarations. **Embedded Python has no sandbox.** Only
enable files you trust with the client's data and permissions.

## Bind Python actions to Qt

### Menus

Import `MenuItemData` and `MenuItemType` from `base_plugin`. Register an
action with `self.add_menu_item(MenuItemData(kind, text, on_click))`. The
callback can take a context dictionary or no arguments. Each dictionary
contains an integer `account`. Menu IDs for peers and messages arrive as
decimal strings. Pass the peer ID through to `client_utils.send_text` or
convert it to an integer before comparing it to a message event's ID.

| `MenuItemType` | Where the action appears | Additional context keys |
| --- | --- | --- |
| `MAIN_MENU` or `DRAWER_MENU` | Main menu | None |
| `CHAT_ACTION_MENU` | Chat header menu | `peer_id` |
| `PROFILE_ACTION_MENU` | Peer profile menu | `peer_id` |
| `MESSAGE_CONTEXT_MENU` | Context menu for a regular message | `peer_id`, `message_id`, `text`, `outgoing` |

Copy restrictions and message expiry can hide message actions. The host
checks the originating session and looks up the message again on click.
Actions expire when the plugin unloads.

Higher `priority` values appear first among plugin actions. Provide a stable
`item_id` to replace an action. Keep the returned ID for
`self.remove_menu_item(item_id)`. A plugin can have 16 actions and labels
are limited to 64 characters. Set `condition` to a boolean or a function
such as `lambda context: bool(context.get("text"))`. The client evaluates
it when opening the menu and again on click. A false result or an exception
hides the action or cancels the click. Leave it unset to always show the item.
String conditions, unsupported types, missing callbacks and blank labels
cause registration to return `None`. Android menu icons, subtitles and long
presses have no desktop binding.

### Settings

Return a list of `ui.settings` descriptors from `create_settings()`. Users
open the page from the enabled plugin's **Настройки** button. The client
writes a changed value before calling `on_change(value)`.

| Descriptor | Qt behavior |
| --- | --- |
| `Header(text)`, `Divider(text)` | Group related controls and show explanatory text. |
| `Switch(key, text, default)` | Store a boolean. |
| `Selector(key, text, default, items)` | Store a zero-based integer index. |
| `Input(key, text, default)` | Edit a string in a single-line field. |
| `EditText(key, hint, default, multiline=True, max_length=256)` | Edit a string with optional multiple lines and a length limit. |
| `Text(text, on_click=fn)` | Show an action. A plain `Text(text)` displays information. |
| `Text(text, create_sub_fragment=fn)` | Open another page using the list returned by `fn`. |
| `Custom(...)` | Provide a fallback row with optional click or subpage handling. Android views and factories are ignored. |

Click and subpage callbacks can take no arguments or accept `None` as their view. Call
`self.get_setting(key, default)` and `self.set_setting(key, value)` for
individual values. Call `self.reload_settings()` or pass
`reload_settings=True` to `set_setting` to rebuild open pages after the
current callback. Keep page creation free of side effects.
`self.export_settings()` and `self.import_settings(mapping)` read and
replace the entire settings object.

Settings must be JSON-compatible. The file limit is 1 MiB per plugin.
A page can display 128 rows, a selector can list 128 options and a text
field accepts up to 4,096 characters. With no settings rows, the manager
offers a JSON editor while the plugin is disabled. That editor handles
files up to 64 KiB.

### Dialogs and toasts

Use `ui.alert.AlertDialogBuilder()` with `set_title`, `set_message` and any
of `set_positive_button`, `set_negative_button` and `set_neutral_button`.
Call `show()` and handle the result asynchronously. Buttons take a label
and an optional listener. A listener accepting `(dialog, which)` gets `-1`,
`-2` or `-3` respectively. `set_items(labels, listener)` supports up to 128
choices and passes a zero-based index to `listener(dialog, index)`.

`set_cancelable` controls cancellation. Use `set_on_cancel_listener` for a
user cancellation, `set_on_dismiss_listener` for normal closure and
`dismiss()` to close the dialog from code. Only one alert per plugin can
be open. `show()` returns `None` when the host cannot display it. A lock,
session change or unload can discard the dialog without invoking listeners.
For a brief toast, use `ui.bulletin.BulletinHelper.show_info(text)`,
`show_success`, `show_warning` or `show_error`.

## Handle chat events

Register hooks in `on_plugin_load()`. Higher `priority` values run first,
with registration order breaking ties. `self.remove_hook(name)` removes
that plugin's callbacks for the event. Named hooks use exact event names.

| Registration | Instance method | What the host does |
| --- | --- | --- |
| `self.add_hook("chat_opened")` | `chat_opened_hook(self, message)` | Reports the opened peer and account in the active session. |
| `self.add_hook("message_incoming")` | `message_incoming_hook(self, message)` | Observes a new incoming item. Returning changed, nonempty text replaces its local display. |
| `self.add_on_send_message_hook()` | `on_send_message_hook(self, account, params)` | Runs before a supported text send. Return a `HookResult`. |
| `self.add_hook("message_outgoing")` | `message_outgoing_hook(self, message)` | Runs after the send hook, before sending. Return a replacement string or `False` to cancel. |

Plugins can also subscribe to `TL_updateNewMessage`, `TL_updateNewChannelMessage`,
`TL_updateShortMessage` and `TL_updateShortChatMessage`. The host delivers a
single matching incoming update for the active account. The TLRPC objects
contain a snapshot of the message and the people available to that event.
User lookups cover the account owner, the sender and a cached reply author
in the same chat. The host does not fetch missing messages or participants.

A message object exposes integer `peer_id`, `message_id` and `account`,
strings `text` and `sender_name`, and a boolean `outgoing`. Some fields can
be empty or zero. A chat-open event has no message and a pending send has
no message ID. Incoming replacements affect this client only. Cancelling
an incoming callback chain or setting `message.deleted` cannot remove the
message from Telegram.

### Rewrite or consume a command

The send hook receives `params.message`, `params.peer` and `params.account`.
In this hook a user ID is positive and a group or channel ID is negative.
Use that negative ID only in the originating event or its callbacks. The
host preserves the original chat type and topic. `params.replyToMsg` is
available for a cached reply in the same conversation.
Import `HookResult` and `HookStrategy` from `base_plugin`.

- Return `HookResult()` to leave the send unchanged.
- For a local command, return `HookResult(strategy=HookStrategy.CANCEL)`.
- To rewrite text, assign `params.message` and return
  `HookResult(strategy=HookStrategy.MODIFY, params=params)`. Use
  `MODIFY_FINAL` to stop the remaining handlers for that event. The
  separate `message_outgoing` event can still run.

The host retains the original account and conversation. Replacing the text
with whitespace cancels the send. Rewriting text clears the previous
formatting tags and link preview. Replacements pass through the anti-ad
filter. Set `params.entities` alongside the new text to supply formatting.

These hooks cover ordinary unscheduled text sent in chats and replies,
plus text sent through the plugin host. Built-in commands can
consume input first. Scheduled sends, edits, media and other send paths
can bypass the hook. Avoid using local commands for secrets. A nested send
inside a send hook skips recursive interception.

For observation after an outgoing item appears, use a module-level function
with `@after("message_outgoing")` from `base_plugin`. Its return value cannot
change the send. A local item appearing does not guarantee server delivery.

### Send text and defer work

`client_utils.send_text(peer, text)` targets a peer already loaded in the
active account. `send_to_active_chat(text)` uses the current conversation.
`send_message(params)` accepts a dictionary or `SendMessageParams` and
uses `message` or a fallback `caption`. Omitting `peer` targets the active
chat as plain text. With an explicit peer, `send_message` and `send_text`
accept `entities` and the event's cached `replyToMsg`. A parse mode can
strip markup. These helpers cannot send attachments.

`markdown_utils.parse_markdown` produces text and up to 100 flat entities
with UTF-16 offsets. The host supports bold, italic, underline, strike,
spoiler, inline code and mentions such as `[Alex](tg://user?id=42)`.
Overlapping or invalid spans are skipped. Mentions of users absent from
the local session remain plain text. A later text rewrite can drop tags.

Events can arrive from different accounts. Compare `get_hook_account()`
with `get_selected_account()` from `client_utils` and check the boolean send
result. The host rejects sends for a mismatched account. Sending to the
active chat can also fail if the captured peer has changed. An accepted
send still goes through the client's normal delivery process.

`client_utils.run_on_ui_thread(fn, delay=0)` and `run_on_queue(fn, delay=0)`
schedule a one-shot Qt timer with the callback's account and peer context.
Both execute on the UI thread. Delays use milliseconds, capped at one day,
with up to 256 pending callbacks per plugin. Keep expensive work out of
these callbacks.

## Desktop adapters

The metadata reader looks for a known ID **and** matching classes, methods
or preset tables. The filename alone cannot select an adapter. A different
release can change that structure. Check the plugin details before enabling
it. These integrations require a build with Python support for discovery.

| Plugin and ID | How to use it | Execution |
| --- | --- | --- |
| Download ETA 1.0.0 (`download_eta`) | Open **Настройки загрузки** to choose whether to show speed and remaining time under a document name. | Qt shows the percentage and fits extra details into the available width. This applies to document downloads only. |
| Don't Kill the Download 1.9 (`shareui_dkta_fixed`) | In **Настройки загрузки**, optionally ask the system to keep the app running while the download queue is active. The option starts off. | Desktop already continues manual saves after leaving a chat. The request depends on OS support, allows the screen to turn off and leaves cancellation available. |
| Dancing Frog 2.4 (`dancing_frog`) | Open **Настроить лягушек** and choose up to five frogs, their size, opacity, speed and movement. | Qt draws the frogs locally without GIF downloads or sound. Clicks pass through to the chat. The overlay can run alongside Boykisser Corner. |
| Local Contact Override 7.0.0 (`local_contact_override`) | Choose **Локальное имя** in the chat or profile menu. Save a name or choose **Сбросить** to restore the original. | Qt displays the name in the chat list and header for this account on this computer. Screenshot mode hides it. The profile, username and search stay unchanged. |
| Edit Mode 6.9 (`edit_mode`) | Choose **Настроить панель чата**. Use the arrows to reorder buttons and uncheck items to hide them. **Сбросить** followed by **Сохранить** restores the defaults. | The desktop editor controls search, calls, recent actions, administrators and the side panel in regular chat headers. It respects each chat's available actions. Android layout rules and free positioning are unavailable. |
| WPM Test Alpha (`wpm_test`) | Choose **Открыть тест** and set a duration and word list. Type the first letter to start the timer. | Qt measures words per minute and accuracy locally. Android themes and timing between individual keystrokes are unavailable. |
| RPCommands 1.4 (`roleplay_plugin`) | In Saved Messages, try `.rpadd hug {user} hugs {target}` followed by `.hug @example` or a reply with `.hug`. Use `.rplist` and `.rpdel hug` to inspect or remove the trigger. | Runs approved Python. Confirmations go to the same chat. **Только мои RP-команды** defaults to on. Turning it off lets incoming triggers generate replies from your account. |
| Murin Language 2.0 (`murintranslator`) | Try `.m` with text, `.madd` or `.mchat`. Choose **На муринский** on a message, then **Скопировать**. | Runs approved Python. The Android clipboard helper can only copy from an active dialog button callback. |
| Paranoia 1.2.0 (`paranoia`) | Confirm or cancel an unhandled dot command in a Qt dialog. | Runs approved Python. Confirmation keeps the original chat, topic and cached reply. Changing accounts cancels delivery. |
| Plugins Command Scanner 1.0.1 (`plugins_command_scanner`) | Type `.` or a prefix such as `.rp` at the start of a message and select a completion. | Qt indexes quoted commands from enabled Python plugins and saved RPCommands triggers. It cannot discover every dynamically constructed command. |
| Card Reading 1.0 (`card_reading`) | Choose **Гадать** in the manager or chat menu, or type `.гадать`. | The desktop bridge reads the 27 cards and weights as data, tracks history and shows text in Qt without executing the source or downloading pictures. |
| No Auto Play 2.0 (`no_auto_play`) | Configure music and voice playback separately in the plugin settings. Allow consecutive voice messages by enabling the third option. | The desktop player controls automatic advance. Manual playback is unchanged. Voice messages are separate if their chats differ or their message IDs differ by more than one. |
| Type Flow (`type_flow_exteraflow`) | Configure typing, deletion, particles, cursor effects and the chat placeholder in **Настройки**. Use **Мои пресеты** to store up to five named styles. Confirm changes with **Сохранить**. Try typing in a chat, a reply or a send-files caption. | Qt reads the style labels and durations from the plugin. The Android module stays unloaded. |
| 3D Cubes (`kubicki`) | Choose **Бросить кубики** in the manager or **3D-кубики** in the chat menu. Add and drag cubes, choose a texture or toggle motion. | Qt handles the scene and texture picker without executing the source. |
| Boykisser Corner (`boykisser_meow`) | Enable the pet overlay and open **Настроить питомца** to change images, movement and reactions to words. | Qt renders the pets without executing the source. The desktop adapter has no sound. |
| Chess (`chess_game`) | Choose **Открыть шахматы** in the manager, **Шахматы** in the chat menu or enter `.chess`. Use `.chess help` for local help. | This adapter **executes the approved Python plugin** for commands, rules and search. Qt displays the board. |
| Altushka Clicker 2.0 (`altushka_clicker_pg`) | Choose **Открыть кликер** in the manager or **Альтушка Кликер** in the chat menu. Use **Профиль → Настройки игры** to choose a photo, restore the default emoji or reset progress. | Qt runs the interface and timers. The adapter **executes game methods from the approved Python source** for taps, purchases, quests and rewards. |

Clicker saves progress in the plugin settings every ten seconds during play,
on purchases and when the game closes. The picture is stored separately as a
small PNG in the same settings. Resetting progress keeps this picture. The
adapter targets the 2.0 game definitions and skips the Android interface.
Only approve Python files you trust.

## Android dependencies and other limits

For sources up to 4,194,304 decoded characters, the preview checks top-level
imports of `android`, `androidx` and `org.telegram.*` and some literal Java
class lookups. Supported uses of `TLRPC` and `AndroidUtilities` have desktop
implementations. Other dependencies can trigger **Требуется Android**
when no adapter matches. Larger files, conditional
imports and dependencies loaded later can escape this check. A successful
preview only means the initial inspection passed.

- Replace Android views, fragments and custom dialogs with the Qt controls
  above. Some Java package names import as placeholders. They provide no
  Android runtime, real Java reflection, Xposed hooks or bytecode patching.
- File and intent interception, Telegram's Android controllers and raw
  MTProto requests are unavailable. Media sending and `edit_message` raise
  `NotImplementedError`. The loader cannot run `.elyx` archives.
- A plugin that relies on Android internals for its core behavior needs a
  dedicated port. Changing its extension or ID cannot supply those APIs.

## Build and check the host

[Telegram/CMakeLists.txt](../Telegram/CMakeLists.txt) enables
`TDESKTOP_PLUGINS_PYTHON` by default for native builds when CMake finds
`Python3 Development.Embed`. Cross-builds default to off. Setting
`-DTDESKTOP_PLUGINS_PYTHON=ON` requires the embedding development files and
links `Python3::Python`. Provide a compatible runtime and standard library
when packaging the client. Native libraries still work in builds without
Python support.

The [C++ host](../Telegram/SourceFiles/plugins/plugin_python.cpp) loads
plugins and connects client events to the [Python compatibility modules](../Telegram/SourceFiles/plugins/plugin_pyshims.cpp).
Run these checks from the repository root with no installed plugins or
account required. They use synthetic metadata and an in-memory host.

```sh
python3 -I -S Telegram/Tests/plugin_metadata_test.py
python3 -I -S Telegram/Tests/plugin_runtime_test.py
python3 -I -S Telegram/Tests/plugin_clicker_test.py
python3 -I -S Telegram/Tests/plugin_card_reading_test.py
```

For optional integration checks on Linux, supply original local files.
The Android plugin tests verify the supported file digests and use a fake
host in a separate networkless `bwrap` process for each plugin.

```sh
python3 -I -B -S Telegram/Tests/plugin_android_test.py rpcmd.plugin murintranslator.plugin paranoia.plugin
python3 -I -B -S Telegram/Tests/plugin_card_reading_test.py card_reading.plugin
```

The clicker tests also accept an optional path to the original 2.0
`.plugin` file on Linux. The extra tests check its SHA-256 and use
`bwrap` to run the game without network access or the user's home directory.
