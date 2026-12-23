# ExtremeGram plugins

ExtremeGram loads plugins from the `tdata/plugins` directory inside the
working directory of the client. Two backends are supported:

- native shared libraries written against the C ABI described below;
- exteraGram-style `.plugin` files, which are Python source files that import
  `base_plugin`, `hook_utils`, `client_utils` and `plugin_settings`.

The Python backend embeds the system CPython when the build finds its
development headers (`TDESKTOP_PLUGINS_PYTHON`). See
[PLUGIN_PORT.md](PLUGIN_PORT.md) for the ported SDK surface and its limits.

## Enabling a plugin

Open the plugin manager and refresh the list after copying a file. New
plugins start disabled. Before enabling executable code, check the filename
and compare the SHA-256 digest in the confirmation dialog with a trusted
copy from the author. A different digest requires a new confirmation.
Approving a plugin grants it the same access to your files and messages
as the client. Plugins run in the client process without a sandbox.

The client lists native libraries by filename until you approve them.
Reading their metadata would require executing code. Existing native
libraries need one confirmation after upgrading from the old list of
disabled plugins. The client stores approvals in `tdata/native_plugins.json`
and loads a verified copy from a private temporary directory. Package each
library so that it can run from that directory. Use `plugin_directory` to
locate the plugin folder.

Python approvals in `tdata/plugins/python_state.json` remain valid for
unchanged files. The embedded interpreter no longer adds the plugin folder
to `sys.path`. Keep custom Python code in the approved `.plugin` file.
Files must be regular files. Symbolic links are skipped, and Python
sources must be nonempty, contain no NUL bytes and fit within 64 MiB.

## Native plugins

ExtremeGram loads native plugins from the `tdata/plugins` directory inside the
working directory of the client.

Supported file extensions:

- Linux: `.so`
- Windows: `.dll`
- macOS: `.dylib` and `.so`

A plugin is a shared library that exports four symbols:

```c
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

The public ABI lives in `Telegram/SourceFiles/plugins/plugin_api.h`. Use it
unchanged so that the plugin keeps binary compatibility with the client.

## Minimal plugin

```c
#include "plugin_api.h"

static const EGPluginInfo kInfo = {
	.api_version = EG_PLUGIN_API_VERSION,
	.id = "com.example.hello",
	.name = "Hello",
	.version = "1.0.0",
	.author = "Example",
	.description = "Sends a hello message",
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

## Host services

All services are fields of `EGHostApi`:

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

## Events

`eg_plugin_event` receives:

- `EGPluginEventIncomingMessage` when a new incoming message arrives.
- `EGPluginEventMessageSent` after a plugin message is accepted for sending.
- `EGPluginEventActiveChatChanged` reserved for future use.

Each event carries `peer_id`, `message_id`, `text` and `sender_name`. Pointers
are valid only during the callback. Copy anything that must outlive the call.

## Settings storage

Each plugin gets a JSON file at `tdata/plugins/settings/<plugin-id>.json`. The
client writes it synchronously on every setter call. Treat the file as owned by
the client and do not edit it while the client is running.

## Anti-ad

The anti-ad filter detects:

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

## Example

A complete example lives in `plugins/examples/echo_plugin`.

```sh
cmake -S plugins/examples/echo_plugin -B build/echo_plugin
cmake --build build/echo_plugin
```

Copy `libecho_plugin.so` (or the platform equivalent) into `tdata/plugins`,
refresh the list and enable it in the plugin manager.

## exteraGram plugins

A `.plugin` file declares its metadata in module dunders (`__id__`,
`__name__`, `__description__`, `__author__`, `__version__`) and defines one
`BasePlugin` subclass. Hooks receive a message object with `peer_id`,
`message_id`, `text`, `sender_name` and `outgoing` fields; a hook may return a
replacement string, `False` or `_eg_runtime.CANCEL` to drop the message.

```python
from base_plugin import BasePlugin
from client_utils import send_text

__id__ = "com.example.hello"
__name__ = "Hello"

class HelloPlugin(BasePlugin):
    def on_plugin_load(self):
        self.add_hook("message_incoming")

    def message_incoming_hook(self, message):
        if message.text.strip() == "/hello":
            send_text(message.peer_id, "Hello from ExtremeGram Desktop")
```

The supported events are `message_incoming`, `message_outgoing`,
`send_message_hook` and `chat_opened`. Settings are stored per plugin in
`tdata/plugins/settings/<plugin-id>.json`; the enabled state lives in
`tdata/plugins/python_state.json`. A complete example is in
`plugins/examples/hello_plugin`.

## Python plugins

When the client is built with Python development headers available
(`TDESKTOP_PLUGINS_PYTHON`), `*.plugin` files from the exteraGram ecosystem are
loaded too, through an embedded CPython interpreter. They are listed in the
same plugin manager next to native plugins. See `PLUGIN_PORT.md` for the
supported API subset.
