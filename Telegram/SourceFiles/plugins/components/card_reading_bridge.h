#pragma once

namespace Plugins::CardReading {

// The Android plugin stores its deck as JSON inside a WebView page. Read only
// literal data from the approved file. Neither the page nor the module runs.
inline constexpr auto Bridge = R"PY(
import ast
import json
import random
import re
from base_plugin import BasePlugin, HookPriority, HookResult, HookStrategy, MenuItemData, MenuItemType
from ui.alert import AlertDialogBuilder


def desktop_load(source, path):
    global _cards, _command, _weight
    values = {}
    for node in ast.parse(source, filename=path).body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1:
            key = getattr(node.targets[0], 'id', '')
            if key in ('CARD_READING_HTML', 'COMMAND_TRIGGER',
                       'OWL_WEIGHT_OPTIONS', 'DEFAULT_OWL_WEIGHT_INDEX'):
                values[key] = ast.literal_eval(node.value)

    command = values.get('COMMAND_TRIGGER')
    if not isinstance(command, str) or not re.fullmatch(r'[.!/]\w{1,48}', command):
        raise ValueError('Некорректная команда гадания.')
    weights = values.get('OWL_WEIGHT_OPTIONS')
    index = values.get('DEFAULT_OWL_WEIGHT_INDEX')
    if (not isinstance(weights, (list, tuple)) or type(index) is not int
            or not 0 <= index < len(weights) or type(weights[index]) is not int
            or not 1 <= weights[index] <= 100):
        raise ValueError('Не удалось прочитать веса карт.')

    page = values.get('CARD_READING_HTML')
    marker = isinstance(page, str) and re.search(r'\bconst\s+DECK\s*=\s*(?=\[)', page)
    if not marker:
        raise ValueError('В плагине не найдена колода.')
    deck, _ = json.JSONDecoder().raw_decode(page, marker.end())
    if not isinstance(deck, list) or len(deck) != 27:
        raise ValueError('Ожидалась колода из 27 карт.')
    cards = {}
    for card in deck:
        if (not isinstance(card, dict) or any(
                not isinstance(card.get(key), str) or not card[key].strip()
                or len(card[key]) > limit or '\0' in card[key]
                for key, limit in (('id', 64), ('name', 128), ('text', 4096)))):
            raise ValueError('Некорректные данные карты.')
        cards[card['id']] = (card['name'], card['text'])
    if len(cards) != len(deck) or 'owl_rope' not in cards:
        raise ValueError('Повторяющиеся карты или отсутствует сова.')
    _cards, _command, _weight = cards, command.casefold(), weights[index]


class CardReadingPlugin(BasePlugin):
    def on_plugin_load(self):
        self.add_on_send_message_hook(HookPriority.HIGHEST + 1)
        self.add_menu_item(MenuItemData(MenuItemType.CHAT_ACTION_MENU, 'Гадать', self.open))

    def on_send_message_hook(self, account, params):
        if not isinstance(params.message, str) or params.message.strip().casefold() != _command:
            return HookResult()
        try:
            self.open()
        except Exception:
            # A failed dialog must never turn a local command into a chat message.
            self.log('Не удалось открыть окно гадания.')
        return HookResult(strategy=HookStrategy.CANCEL)

    def open(self):
        return (AlertDialogBuilder().set_title('Гадание на картах')
                .set_message('Выберите число от 1 до 27 или вытяните случайную карту.')
                .set_items(range(1, 28), lambda index: self._draw(index + 1))
                .set_positive_button('Наугад', lambda: self._draw())
                .set_negative_button('Закрыть').show())

    def _draw(self, number=None):
        state = self.get_setting('reading_history', {})
        recent = state.get('recent') if isinstance(state, dict) else None
        misses = state.get('misses') if isinstance(state, dict) else None
        if (not isinstance(recent, list) or len(recent) > 3
                or any(not isinstance(key, str) or key not in _cards for key in recent)
                or type(misses) is not int or not 0 <= misses <= 5):
            recent, misses = [], 5
        # The first draw and the sixth draw after an owl always yield an owl.
        chosen = 'owl_rope'
        if misses < 5:
            pool = [key for key in _cards if key not in recent]
            if number is not None:
                # Cut the deck at the user's number while preserving weights.
                offset = (number - 1) % len(pool)
                pool = pool[offset:] + pool[:offset]
            weights = [_weight if key == 'owl_rope' else 1 for key in pool]
            chosen = random.choices(pool, weights)[0]
        title, message = _cards[chosen]
        shown = (AlertDialogBuilder().set_title(title).set_message(message)
                 .set_positive_button('Ещё раз', self.open)
                 .set_negative_button('Закрыть').show())
        if shown:
            try:
                self.set_setting('reading_history', {
                    'recent': recent[-2:] + [chosen],
                    'misses': 0 if chosen == 'owl_rope' else misses + 1,
                })
            except OSError:
                self.log('Не удалось сохранить историю гаданий.')


def desktop_action(plugin, action, payload):
    if action == 'open' and plugin.open():
        return '{}'
    return json.dumps({'error': 'Не удалось открыть окно гадания.'})
)PY";

} // namespace Plugins::CardReading
