"""Run with python3 Telegram/Tests/plugin_clicker_test.py [path/to/altushka_clicker_pg.plugin].

Synthetic tests need no plugin. The optional 2.0 fixture is loaded only by
the desktop bridge in a disposable Linux sandbox with no network or user files.
"""

import hashlib
import json
from pathlib import Path
import subprocess
import sys
from types import ModuleType, SimpleNamespace
import unittest
from unittest.mock import patch


OWNER = 'altushka_clicker_pg'
FIXTURE = Path('/' + OWNER + '.plugin')
DIGEST = '7a481f4fa7bad00472ffb120be6f3b811938b6ced01ea8453600e1a72200d33a'
SANDBOXED = Path(__file__) == Path('/test.py')
BRIDGE = (Path('/bridge.h') if SANDBOXED else
          Path(__file__).resolve().parents[1] / 'SourceFiles/plugins/components/clicker_bridge.h')


def sandbox(path):
    fixture = Path(path).resolve(strict=True)
    if not fixture.is_file() or fixture.suffix != '.plugin':
        raise ValueError('Expected a .plugin fixture')
    subprocess.run([
        'bwrap', '--unshare-all', '--clearenv', '--die-with-parent',
        '--ro-bind', '/usr', '/usr', '--symlink', 'usr/lib', '/lib',
        '--symlink', 'usr/lib64', '/lib64', '--proc', '/proc', '--dev', '/dev',
        '--ro-bind', BRIDGE, '/bridge.h', '--ro-bind', fixture, FIXTURE,
        '--ro-bind', Path(__file__).resolve(), '/test.py',
        '/usr/bin/python3', '-I', '-B', '-S', '/test.py',
    ], check=True, timeout=30)


class BridgeCase(unittest.TestCase):
    def setUp(self):
        self.settings = {}
        self.now = 20000 * 86400

        class BasePlugin:
            def _eg_setup(plugin, plugin_id, path, directory, module_name):
                plugin.id = plugin_id
                plugin.settings = self.settings.setdefault(plugin_id, {})

            def get_setting(plugin, key, default=None):
                return plugin.settings.get(key, default)

            def set_setting(plugin, key, value, reload_settings=False):
                plugin.settings[key] = value

        base = ModuleType('base_plugin')
        base.BasePlugin = BasePlugin
        self.module = ModuleType(OWNER)
        self.module.__file__ = str(FIXTURE)
        header = BRIDGE.read_text(encoding='utf-8').replace(')PY" R"PY(', '')
        bridge = header.split('Bridge = R"PY(', 1)[1].split(')PY";', 1)[0]
        modules = patch.dict(sys.modules, {OWNER: self.module, 'base_plugin': base})
        threads = patch('threading.Thread.start', side_effect=AssertionError('unexpected thread'))
        modules.start()
        self.addCleanup(modules.stop)
        threads.start()
        self.addCleanup(threads.stop)
        exec(compile(bridge, str(BRIDGE), 'exec'), vars(self.module))
        self.module.time = SimpleNamespace(time=lambda: self.now)
        self.module.random = self.module.random.Random(1)

    def action(self, name, **payload):
        return json.loads(self.module.desktop_action(self.plugin, name, json.dumps(payload)))


class SyntheticBridgeTest(BridgeCase):
    def test_reject_incomplete_game_without_running_top_level_code(self):
        source = b'''
raise AssertionError('top-level plugin code ran')
class AltushkaClickerPlugin:
    pass
'''
        with self.assertRaises(ValueError):
            self.module.desktop_load(source, 'example.plugin')
        self.assertFalse(hasattr(self.module, 'AltushkaClickerPlugin'))

    def test_close_settles_boosted_and_normal_income_once(self):
        class Game(self.module.BasePlugin):
            def get_passive(self): return 2
            def _pass_boost(self): return 1
            def _pbonus(self): return 0
            def _auto_cps(self): return 0.5
            def _cpow(self): return 4
            def _update_quest_progress(self, metric, value): pass

        self.module.DEFAULT_GAME_DATA = dict(score=0, total_score_earned=0,
            total_passive_earned=0, total_clicks=0, daily_quests=[])
        self.module.COMBO_RESET_SECONDS = 1
        self.module.FEVER_WINDOW = 3
        self.plugin = game = Game()
        game._eg_setup(OWNER, 'example.plugin', '/', OWNER)
        self.module._load(game)
        game._last_tick = game._last_click_time = self.now
        game._fever_end_time = 0
        game._fever_times = []
        game._sq = {'s_passive': 0}
        game._booster_end_time = self.now + 2
        game._booster_mult = 3
        self.now += 6
        self.action('close')
        self.module._unload(game)
        self.module._load(game)
        self.assertEqual(game.data['total_clicks'], 3)
        self.assertEqual(game.data['total_passive_earned'], 12)
        self.assertEqual(game.data['score'], 32)  # 12 passive + 4 × (3 + 1 + 1)


@unittest.skipUnless(SANDBOXED, 'Supply the Altushka Clicker 2.0 fixture explicitly')
class ClickerTest(BridgeCase):
    def setUp(self):
        super().setUp()
        source = FIXTURE.read_bytes()
        self.assertEqual(hashlib.sha256(source).hexdigest(), DIGEST)
        self.module.desktop_load(source, str(FIXTURE))
        self.load()

    def load(self):
        self.plugin = self.module.AltushkaClickerPlugin()
        self.plugin._eg_setup(OWNER, str(FIXTURE), '/', OWNER)
        self.plugin.on_plugin_load()

    def test_shop_and_saved_income(self):
        state = self.action('open')
        self.assertEqual(state['score'], '200')
        self.assertEqual(len(state['quests']), 3)
        for group, key in [('upgrades', 'click'), ('cards', 'tg_ch'), ('boosters', 'rush')]:
            row = next(item for item in state[group] if item['id'] == key)
            self.assertEqual(row['enabled'], group != 'boosters')
        self.assertEqual(self.action('click')['gain'], '+1')
        self.assertEqual(self.action('upgrade', id='click')['perClick'], '2')
        self.assertEqual(self.action('card', id='tg_ch')['perSecond'], '1')
        self.assertEqual(self.action('boost', id='rush')['score'], '71')
        self.now += 5
        self.assertEqual(self.action('tick')['score'], '76')
        self.action('close')
        self.assertEqual(json.loads(self.settings[OWNER]['game_data'])['score'], 76)
        self.plugin.on_plugin_unload()
        self.now += 120
        self.load()
        self.assertEqual(self.action('open')['score'], '106')  # 120 s at 25% offline
        self.assertEqual(self.action('open')['score'], '106')  # no duplicate bonuses
        self.assertEqual(self.action('click')['gain'], '+2')
        self.plugin.on_plugin_unload()
        self.assertEqual(json.loads(self.settings[OWNER]['game_data'])['score'], 108)

    def test_fever_boost_and_prestige(self):
        self.action('open')
        for _ in range(10):
            state = self.action('click')
        self.assertEqual(state['feverProgress'], 1)
        self.assertFalse(self.action('boost', id='rush')['canPrestige'])
        self.now += 11
        state = self.action('tick')
        self.assertEqual(state['feverProgress'], 0)
        self.assertEqual(state['perClick'], '3')
        self.now += 50
        self.assertEqual(self.action('tick')['perClick'], '1')
        self.plugin.data['score'] = 2_000_000
        self.action('lucky')
        self.assertEqual(self.plugin.data['lucky_box_count'], 1)
        self.action('card', id='tg_ch')
        self.assertTrue(self.action('tick')['canPrestige'])
        self.action('prestige')
        self.assertEqual(self.plugin.data['prestige_level'], 1)
        self.assertEqual(self.plugin.data['cards'], {})
        self.assertEqual(self.plugin.data['total_clicks'], 10)

    def test_custom_image_survives_reset_until_explicitly_cleared(self):
        png = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGNgEDQGAABZAEVOUb8WAAAAAElFTkSuQmCC'
        self.assertEqual(self.action('open')['image'], '')
        self.assertEqual(self.action('image', image=png)['image'], png)
        self.action('click')
        self.plugin.on_plugin_unload()
        self.load()
        self.assertEqual(self.action('open')['image'], png)
        reset = self.action('reset')
        self.assertEqual(reset['image'], png)
        self.assertEqual(self.plugin.data['total_clicks'], 0)
        self.assertEqual(self.plugin.data['score'], 0)
        self.assertEqual(self.action('image', image='')['image'], '')
        self.plugin.on_plugin_unload()
        self.load()
        self.assertEqual(self.action('open')['image'], '')

    def test_invalid_save_is_preserved(self):
        self.settings[OWNER]['game_data'] = '{"cards": 0}'
        with self.assertRaises(ValueError):
            self.load()
        self.assertEqual(self.settings[OWNER]['game_data'], '{"cards": 0}')


if __name__ == '__main__':
    if len(sys.argv) == 2 and sys.argv[1].endswith('.plugin'):
        sandbox(sys.argv[1])
    else:
        unittest.main()
