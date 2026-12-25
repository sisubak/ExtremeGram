# ExtremeGram plugins

Open **Settings → Plugins** (**Настройки → Плагины**) to install a Python
plugin, enable a native library or change a plugin's settings. The manager
uses `tdata/plugins` under the client's working directory. **Папка плагинов**
opens that directory for the running client.

**Only enable code you trust.** Python plugins and native libraries run in
the client process without a sandbox. They can access your files, account
data and messages. Before enabling executable code, check the filename and
compare the SHA-256 digest in the confirmation dialog with a trusted copy
from the author. The digest identifies the file. It cannot establish whether
the author or the code is trustworthy.

## Install and run a Python plugin

1. Choose **Добавить файл .plugin или .py** or drag one local file onto the
   manager. For a `.py` or `.plugin` attachment you can save from a chat,
   choose **Добавить плагин** in the document menu.
2. Check the name, ID, version and compatibility information. The preview
   reads metadata without running the module. Choose **Добавить** to copy
   the source into `tdata/plugins/<id>.plugin`. **Обновить** replaces the
   installed file at its existing path and disables the previous version.
3. The manager refreshes and opens the plugin details. Turn on
   **Включить плагин** and confirm if prompted. Ordinary Python plugins run
   `on_plugin_load()` at this point. Use the command, menu or other action
   provided by the plugin. Reopen its details to adjust its settings or
   launch a [desktop adapter](PLUGIN_PORT.md#desktop-adapters).
4. To stop the plugin, turn it off. **Удалить плагин** removes the installed
   Python file and keeps its settings. Enable an updated file again after
   reviewing the changes.

To install manually, copy a single `.plugin` or `.py` source file into
**Папка плагинов** and choose **Перезагрузить плагины**. If two files
share an ID, the `.plugin` file takes priority over the `.py` file. The client
loads a `BasePlugin` subclass or module-level event handlers registered by
[decorators](PLUGIN_PORT.md#package-and-load-a-plugin). Run the file inside
ExtremeGram to use the plugin API.

If the import button is missing, check that the client was built with
`TDESKTOP_PLUGINS_PYTHON`. For a failed load, open the plugin under
**С ошибкой** and read its error. A **Требуется Android** message means
this file needs a desktop port. See the [porting guide](PLUGIN_PORT.md)
for the available Qt controls, events and supported adapters, including
Type Flow, 3D Cubes, Boykisser Corner and Chess.

After enabling Download ETA or Don't Kill the Download, open **Настройки
загрузки** in the plugin details. Download ETA shows progress under file
names. Don't Kill the Download can ask the system to keep the app running
during active downloads. This option starts off.

For Dancing Frog, choose **Настроить лягушек**. For WPM Test, choose
**Открыть тест**. Local Contact Override adds **Локальное имя** to the
chat and profile menus. The name appears only in the chat list and header
for the current account on this computer. Choose **Сбросить** to restore
the original.

In Edit Mode, choose **Настроить панель чата** to reorder or hide five
optional buttons in the chat header. Choose **Сохранить** to apply your
changes. Disabling the plugin restores the standard layout.

## Try a local word counter

Import [word_count.py](../plugins/examples/word_count/word_count.py) and
enable **Word count**. The example adds a message menu action and handles
a local command. Both paths show the same Qt dialog.

In Saved Messages, right-click a text message and choose
**example.word_count · Count words**. Then choose **Настройки** in the
plugin details and enable **Also count characters**. Type `.count hello world`
and press Send normally.
With the plugin running, the dialog shows **2 words** and **11 characters**
and the command stays local. Scheduled messages skip this hook.

The [Hello example](../plugins/examples/hello_plugin/hello.plugin) demonstrates
how to reply to incoming `/hello` messages using `client_utils.send_text`.

## Files and approvals

- Python approvals live in `tdata/plugins/python_state.json`. The client
  reloads approved files whose contents match the stored digest. A changed
  file needs a new approval. Settings live in `tdata/plugins/settings/<id>.json`.
- The manager initially lists a native library by filename because reading
  its metadata would execute code. Approvals live in `tdata/native_plugins.json`.
  The client loads a verified copy from a private temporary directory.
  Package the library so it can run there and use `plugin_directory` to find
  the plugin folder.
- Use regular files. The client skips symbolic links. Python sources must
  contain UTF-8 text, be nonempty, contain no NUL bytes and fit within 64 MiB.

## Native plugins

Use the shared library extension for your platform.

| Platform | Library extension |
| --- | --- |
| Linux | `.so` |
| Windows | `.dll` |
| macOS | `.dylib` or `.so` |

The C ABI defines four entry points.

```c
#include "plugin_api.h"

EG_PLUGIN_EXPORT const EGPluginInfo *eg_plugin_info(void);
EG_PLUGIN_EXPORT int32_t eg_plugin_init(const EGHostApi *api);
EG_PLUGIN_EXPORT void eg_plugin_finish(void);
EG_PLUGIN_EXPORT void eg_plugin_event(const EGPluginEvent *event);
```

`EG_PLUGIN_EXPORT` expands to the correct visibility attribute on the platform,
so the exports stay visible even when the plugin is built with hidden symbol
visibility.

`eg_plugin_info` and `eg_plugin_init` are required. `eg_plugin_finish` and
`eg_plugin_event` are optional. `eg_plugin_init` must return `0` on success and
any other value on failure.

Use [plugin_api.h](../Telegram/SourceFiles/plugins/plugin_api.h) unchanged
to keep binary compatibility with the client.

### Minimal native plugin

```c
#include "plugin_api.h"

static const EGPluginInfo kInfo = {
	.api_version = EG_PLUGIN_API_VERSION,
	.id = "com.example.hello",
	.name = "Hello",
	.version = "1.0.0",
	.author = "Example",
	.description = "Shows a toast on load",
};

EG_PLUGIN_EXPORT const EGPluginInfo *eg_plugin_info(void) {
	return &kInfo;
}

static const EGHostApi *gHost = 0;

EG_PLUGIN_EXPORT int32_t eg_plugin_init(const EGHostApi *api) {
	gHost = api;
	gHost->show_toast(gHost->user, "Hello plugin loaded");
	return 0;
}

EG_PLUGIN_EXPORT void eg_plugin_finish(void) {
	gHost = 0;
}
```

Build it as a shared library and place the result into `tdata/plugins`.

### Host services

The client passes an `EGHostApi` table to `eg_plugin_init`.

| Field | Purpose |
| --- | --- |
| `log` | Writes a message to the client log |
| `plugin_id` | Returns the plugin id |
| `plugin_directory` | Returns the absolute plugin folder path |
| `settings_get_bool` / `settings_set_bool` | Boolean settings persisted per plugin |
| `settings_get_int` / `settings_set_int` | Integer settings persisted per plugin |
| `settings_get_string` / `settings_set_string` | String settings persisted per plugin |
| `send_text` | Sends text to the active chat |
| `send_text_to` | Sends text to an explicit peer |
| `active_chat_peer_id` | Returns the current chat peer id or `0` |
| `show_toast` | Shows a toast in the active window |
| `contains_telegram_link` | Tests text for Telegram channel links |
| `strip_telegram_links` | Removes Telegram channel links from text |

String getters write into a caller-provided buffer and return the required
buffer size in bytes, including the terminating zero. Call the getter with a
null buffer to query the size.

`send_text` and `send_text_to` always pass through the ExtremeGram anti-ad
filter. The filter is controlled by the "Анти реклама" and "Сообщение без
рекламы" settings.

### Events

The native event API defines three event types.

- `EGPluginEventIncomingMessage` when a new incoming message arrives.
- `EGPluginEventMessageSent` after a plugin message is accepted for sending.
- `EGPluginEventActiveChatChanged` reserved for future use.

Each event carries `peer_id`, `message_id`, `text` and `sender_name`. Pointers
are valid only during the callback. Copy anything that must outlive the call.

### Settings storage

Each plugin gets a JSON file at `tdata/plugins/settings/<plugin-id>.json`. The
client writes it synchronously on every setter call. Treat the file as owned by
the client and do not edit it while the client is running.

### Anti-ad

The anti-ad filter recognizes these Telegram links.

- `t.me/<channel>` and `t.me/<channel>/<post>` links
- `telegram.me` and `telegram.dog` links
- `t.me/+invite` and `t.me/joinchat/<hash>` invite links
- `tg://resolve?domain=<channel>` and `tg://join?invite=<hash>` links

Service links such as `t.me/addstickers`, `t.me/share`, `t.me/proxy` and
`t.me/setlanguage` are not treated as advertising.

With "Анти реклама" enabled and "Сообщение без рекламы" disabled, a plugin
message that contains such a link is blocked. With "Сообщение без рекламы"
enabled, the link and pure advertising lines are removed and the remaining
text is sent. If nothing remains, the message is blocked.

### Build the echo example

A complete example lives in `plugins/examples/echo_plugin`.

```sh
cmake -S plugins/examples/echo_plugin -B build/echo_plugin
cmake --build build/echo_plugin
```

Copy `libecho_plugin.so` (or the platform equivalent) into `tdata/plugins`,
refresh the list and enable it in the plugin manager.
