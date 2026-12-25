"""Run with python3 -I -B plugin_card_reading_test.py [path/to/card_reading.plugin].

Only ExtremeGram's bridge and shims run. The optional deck is parsed as data.
"""

import json
from pathlib import Path
import runpy
import sys
from types import ModuleType
import unittest
from unittest.mock import patch


RUNTIME = runpy.run_path(str(Path(__file__).with_name('plugin_runtime_test.py')))
install = RUNTIME['install']
HEADER = RUNTIME['SHIMS'].parent / 'components/card_reading_bridge.h'
BRIDGE = HEADER.read_bytes().split(b'R"PY(', 1)[1].split(b')PY";', 1)[0]
OWNER = 'card_reading'
FIXTURE = None


def sample():
    deck = [dict(id='owl_rope' if i == 0 else str(i), name=f'Card {i}', text=f'Text {i}')
            for i in range(27)]
    page = '<script>const DECK = ' + json.dumps(deck) + ';</script>'
    return f'''
raise AssertionError('Do not run any plugin code')
from android.webkit import WebView
__id__ = 'card_reading'
__version__ = '1.0'
COMMAND_TRIGGER = '.гадать'
DEFAULT_OWL_WEIGHT_INDEX = 1
OWL_WEIGHT_OPTIONS = [1, 4]
CARD_READING_HTML = {page!r}
class CardReadingPlugin(BasePlugin):
    def on_plugin_load(self): pass
    def create_settings(self): pass
    def on_send_message_hook(self): pass
    def _on_menu_click(self): pass
    def _show_dialog(self): pass
'''.encode()


class ReadingTest(unittest.TestCase):
    def setUp(self):
        self.host = RUNTIME['FakeHost']()
        modules = patch.dict(sys.modules, _eg_host=self.host)
        modules.start()
        self.addCleanup(modules.stop)
        self.runtime = install('_eg_runtime', 'Runtime')
        self.api = install('base_plugin', 'BasePlugin')
        install('client_utils', 'ClientUtils')
        install('plugin_settings', 'PluginSettings')
        install('ui', 'Ui').alert = install('ui.alert', 'UiAlert')
        self.read = install('extera_utils.metadata_parser', 'ExteraUtilsMetadataParser').get_metadata
        self.module = sys.modules[OWNER] = ModuleType(OWNER)
        self.module.__file__ = 'card_reading.plugin'
        self.runtime.bind_plugin(OWNER)
        self.runtime.execute_plugin(self.module, BRIDGE)

    def load(self, source):
        path = self.module.__file__
        self.module.desktop_load(source, path)
        cls = self.api.BasePlugin._findPluginClass(self.module)
        self.plugin = cls()._eg_setup(OWNER, path, '', OWNER)
        self.plugin._invoke_plugin_load(False)
        self.runtime.bind_plugin('')

    def send(self, text):
        payload = json.dumps(dict(account=0, peer_id='123', text=text))
        return json.loads(self.runtime.dispatch('send_message_hook', payload))['cancelled']

    def choose(self, item):
        owner, token, _ = self.host.alerts.pop()
        self.runtime.finish_alert(owner, token, item)
        return self.host.alerts[-1][2] if self.host.alerts else None

    def test_recognizes_matching_version_and_structure(self):
        self.assertLess(len(BRIDGE), 16380)
        path = self.module.__file__
        self.assertEqual(self.read(path, sample())['adapter'], OWNER)
        for marker in (b'1.0', b'CardReadingPlugin', b'_show_dialog', b'CARD_READING_HTML'):
            with self.subTest(marker=marker):
                self.assertIn('android', self.read(path, sample().replace(marker, b'other')))

    def test_rejects_corrupt_or_computed_deck(self):
        for marker, new in [(b'const DECK', b'other'), (b'owl_rope', b'none'),
                            (b'"id": "1"', b'"id": "2"'), (b'[1, 4]', b'[1]'),
                            (b'"name": "Card 1"', b'"name": null'),
                            (b'CARD_READING_HTML = ', b'CARD_READING_HTML = compute() + ')]:
            with self.subTest(marker=marker), self.assertRaises(ValueError):
                self.module.desktop_load(sample().replace(marker, new), self.module.__file__)

    def test_local_command_and_dialog_lifetime(self):
        self.load(sample())
        self.assertFalse(self.send('.гадать позже'))
        self.assertFalse(self.send('обычный текст'))
        self.assertTrue(self.send('  .ГадАТЬ  '))
        self.assertTrue(self.send('.гадать'))
        self.assertEqual(len(self.host.alerts), 1)
        self.assertEqual(self.host.alerts[0][2]['items'], list(map(str, range(1, 28))))
        self.assertFalse(self.host.settings)
        self.assertEqual(self.choose(26)['title'], 'Card 0')
        self.assertIn('items', self.choose(-1))
        previous = self.host.settings.copy()
        self.runtime.unregister_hooks(OWNER)
        self.assertIsNone(self.choose(0))
        self.assertEqual(self.host.settings, previous)
        self.assertFalse(self.host.sent)

    def test_menu_and_library_use_same_history(self):
        self.load(sample())
        menu = self.plugin.by_utf8xbot_86243
        (token, label, _), = json.loads(menu(2, '', '{}'))
        self.assertEqual(label, 'Гадать')
        menu(2, token, '{"account":0,"peer_id":"123"}')
        self.assertEqual(self.choose(-1)['message'], 'Text 0')
        self.assertIsNone(self.choose(-2))
        self.runtime.bind_plugin(OWNER)
        self.assertEqual(self.module.desktop_action(self.plugin, 'open', '{}'), '{}')
        self.assertNotEqual(self.choose(-1)['message'], 'Text 0')
        self.assertFalse(self.host.sent)

    def test_exclusion_window_weights_and_forced_draw(self):
        self.load(sample())
        self.assertTrue(self.send('.гадать'))
        self.assertEqual(self.choose(-1)['title'], 'Card 0')
        for i in range(1, 6):
            self.choose(-1)
            with patch.object(self.module.random, 'choices', return_value=[str(i)]) as pick:
                self.assertEqual(self.choose(i)['title'], f'Card {i}')
                pool, weights = pick.call_args.args
                self.assertEqual(len(pool), 27 - min(i, 3))
                self.assertIn(str(i), pool)
                if i <= 3:
                    self.assertNotIn('owl_rope', pool)
                else:
                    self.assertEqual(weights[pool.index('owl_rope')], 4)
        self.choose(-1)
        self.assertEqual(self.choose(-1)['title'], 'Card 0')
        self.assertFalse(self.host.sent)

    def test_failed_dialog_still_cancels_custom_command(self):
        self.load(sample().replace('.гадать'.encode(), b'.draw'))
        self.host.allow_dialogs = False
        self.assertTrue(self.send('.draw'))
        self.assertFalse(self.send('.гадать'))
        with patch.object(self.host, 'show_alert', side_effect=RuntimeError):
            self.assertTrue(self.send('.draw'))
        self.assertFalse(self.host.alerts or self.host.sent or self.host.settings)

    def test_local_fixture(self):
        if not FIXTURE:
            self.skipTest('Supply a card_reading.plugin fixture explicitly')
        source = FIXTURE.read_bytes()
        self.assertEqual(self.read(str(FIXTURE), source)['adapter'], OWNER)
        self.load(source)
        self.assertTrue(self.send('.гадать'))
        self.assertEqual(self.choose(0)['title'], self.module._cards['owl_rope'][0])
        self.assertFalse(self.host.sent)


if __name__ == '__main__':
    if len(sys.argv) == 2 and sys.argv[1].endswith('.plugin'):
        FIXTURE = Path(sys.argv.pop())
    unittest.main()
