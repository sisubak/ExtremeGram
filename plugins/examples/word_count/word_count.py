from base_plugin import (
    BasePlugin, HookResult, HookStrategy, MenuItemData, MenuItemType,
)
from ui.alert import AlertDialogBuilder
from ui.settings import Switch

__id__ = "example.word_count"
__name__ = "Word count"
__description__ = "Count words from a message menu or a local .count command."
__version__ = "1.0"


class WordCount(BasePlugin):
    def on_plugin_load(self):
        self.add_menu_item(MenuItemData(
            MenuItemType.MESSAGE_CONTEXT_MENU, "Count words",
            lambda context: self.count(context["text"]),
            condition=lambda context: bool(context.get("text")),
        ))
        self.add_on_send_message_hook()

    def create_settings(self):
        return [Switch("chars", "Also count characters", False)]

    def count(self, text):
        result = f"Words: {len(text.split())}"
        if self.get_setting("chars", False):
            result += f"\nCharacters: {len(text)}"
        (AlertDialogBuilder().set_title("Word count").set_message(result)
         .set_positive_button("OK").show())

    def on_send_message_hook(self, account, params):
        command, _, text = params.message.partition(" ")
        if command != ".count":
            return HookResult()
        self.count(text)
        return HookResult(strategy=HookStrategy.CANCEL)
