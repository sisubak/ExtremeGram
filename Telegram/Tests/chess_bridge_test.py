"""Run with python3 Telegram/Tests/chess_bridge_test.py /path/to/chess_game.plugin.

The optional external fixture runs only inside a disposable bwrap sandbox.
"""

from contextlib import contextmanager
import json
from pathlib import Path
import re
import subprocess
import sys
import threading
import types


def sandbox(fixture):
    root = Path(__file__).resolve().parents[1] / 'SourceFiles/plugins'
    plugin = Path(fixture).resolve(strict=True)
    if not plugin.is_file() or plugin.suffix != '.plugin':
        raise ValueError('Expected a .plugin fixture')
    subprocess.run([
        'bwrap', '--unshare-all', '--clearenv', '--die-with-parent',
        '--ro-bind', '/usr', '/usr', '--symlink', 'usr/lib', '/lib',
        '--symlink', 'usr/lib64', '/lib64', '--proc', '/proc', '--dev', '/dev',
        '--tmpfs', '/tmp', '--ro-bind', root / 'plugin_pyshims.cpp', '/shims.cpp',
        '--ro-bind', root / 'components/python_embed.cpp', '/python.cpp',
        '--ro-bind', root / 'components/chess_bridge.h', '/bridge.h',
        '--ro-bind', plugin, '/chess.plugin',
        '--ro-bind', Path(__file__).resolve(), '/test.py',
        '/usr/bin/python3', '-I', '-S', '/test.py',
    ], check=True, timeout=30)


def bootstrap(host):
    # Use the same import finder and shim registry as the embedded interpreter.
    source = Path('/shims.cpp').read_text().replace(')PY" R"PY(', '')
    shims = {
        name: source.split(symbol + '[] = R"PY(')[1].split(')PY"')[0]
        for name, symbol in re.findall(r'\{\s*"([\w.]+)",\s*(k\w+Module)\s*\}', source)
    }
    host.shim_source = shims.get
    host.shim_names = lambda: list(shims)
    code = Path('/python.cpp').read_text().split('kBootstrap[] = R"PY(')[1].split(')PY"')[0]
    exec(code, {})


def exercise():
    prefs, requests, scheduled, toasts = {}, [], [], []
    host = sys.modules['_eg_host'] = types.ModuleType('_eg_host')
    host.open_chess = lambda: requests.append(runtime.plugin_id())
    host.get_setting = lambda owner, key, default: prefs.get((owner, key), default)
    host.set_setting = lambda owner, key, value: prefs.update({(owner, key): value})
    host.schedule = lambda owner, token, delay: scheduled.append((owner, token))
    host.toast = toasts.append
    bootstrap(host)
    import _eg_runtime as runtime
    from base_plugin import BasePlugin
    from extera_utils.metadata_parser import get_metadata

    path = '/chess.plugin'
    source = Path(path).read_bytes()
    metadata = get_metadata(path, source)
    owner = metadata['id']
    assert owner == 'chess_game' and metadata['version'] == '1.1'
    assert metadata['adapter'] == 'chess' and 'android' not in metadata
    bridge = Path('/bridge.h').read_text().split('R"PY(')[1].split(')PY"')[0]

    @contextmanager
    def bound():
        previous = runtime.plugin_id()
        runtime.bind_plugin(owner)
        try:
            yield
        finally:
            runtime.bind_plugin(previous)

    def load():
        assert owner not in sys.modules
        with bound():
            module = sys.modules[owner] = types.ModuleType(owner)
            module.__file__ = path
            runtime.execute_plugin(module, source)
            cls = module.ChessPlugin
            original = cls.on_send_message_hook, cls.create_settings
            exec(bridge, vars(module))
            assert original == (cls.on_send_message_hook, cls.create_settings)
            assert BasePlugin._findPluginClass(module) is cls
            plugin = cls()._eg_setup(owner, path, '/', owner)
            for field in ('name', 'version', 'author', 'description'):
                setattr(plugin, field, metadata.get(field, ''))
            plugin.on_plugin_load()
        hook, = runtime.hooks('send_message_hook')
        assert hook['plugin'] == owner and hook['callback'].__self__ is plugin
        return plugin, module

    def unload():
        action('close')
        with bound():
            plugin._invoke_plugin_unload()
            runtime.unregister_hooks(owner)
            del sys.modules[owner]
        assert not plugin.enabled and not plugin.initialized
        assert not runtime.hooks('send_message_hook') and owner not in runtime._TASKS
        assert '_desktop_pages' not in vars(plugin)

    def action(name, **data):
        with bound():
            return json.loads(module.desktop_action(plugin, name, json.dumps(data)))

    def row(page, text):
        item, = [item for item in page['rows'] if item['text'] == text]
        return item

    def settings(action='open', page=None, text=None, **data):
        if page is not None:
            data['page'] = page['page']
        if text is not None:
            data['token'] = row(page, text)['token']
        with bound():
            return json.loads(plugin._desktop_settings(json.dumps(dict(action=action, **data))))

    def reject_change(page, text, value):
        try:
            settings('change', page, text, value=value)
        except ValueError:
            return
        raise AssertionError(f'Unexpectedly accepted {text} = {value}')

    def command(text, strategy='CANCEL', *, handled=1, phase='pre'):
        payload = dict(text=text, phase=phase, outgoing=True, peer_id='12345', account=2)
        result = json.loads(runtime.dispatch('send_message_hook', json.dumps(payload)))
        assert not runtime.plugin_id() and result['handled'] == handled, result
        assert result['peer_id'] == payload['peer_id']
        assert result['cancelled'] == (strategy == 'CANCEL'), result
        assert (result['text'] != text) == (strategy == 'MODIFY'), result
        return result['text']

    def move(start, end):
        action('tap', square=start)
        return action('tap', square=end)

    plugin, module = load()
    assert '.chess new' in command('.chesshelp', 'MODIFY')
    command('hello', 'DEFAULT')
    command('.chess', 'DEFAULT', handled=0, phase='post')
    assert not requests
    command('.chess help')
    assert requests == [owner] and '.chess' in action('open')['text']
    command('.chess 2p')
    assert action('open')['board'][52] == 1
    assert {44, 36} == set(action('tap', square=52)['targets'])
    command('.chess')
    assert action('open')['selected'] == 52
    assert action('tap', square=35)['board'][52] == 1
    assert move(52, 36)['flipped']
    assert move(11, 27)['turn'] == 1
    assert '+1' in move(36, 27)['captured'][0]
    plugin.set_setting('show_captured', False)
    command('.chess')
    assert action('open')['captured'] == ['', '']
    plugin.set_setting('show_captured', True)
    assert '+1' in action('open')['captured'][0]
    assert action('undo')['board'][36] == 1
    fen = action('fen')['text']
    action('close')
    command('.chess')
    assert action('open')['turn'] == 1 and action('fen')['text'] == fen
    command('.chess pgn')
    assert action('open')['text'] == '1. e4 d5 *'
    assert action('flip')['flipped']
    action('close')
    assert action('open')['flipped'] and action('fen')['text'] == fen
    assert len(action('settings')['fields']) == 13
    action('new', auto_flip=False, board=2, show_coords=False)
    assert not move(53, 45)['flipped']
    move(12, 28)
    move(54, 38)
    end = move(3, 39)
    assert 'Мат' in end['status'] and not end['enabled'] and not end['coords']
    assert action('pgn')['text'].endswith('Qh4# 0-1')
    assert not plugin._load_game() and plugin._load_last()['result'] == '0-1'
    assert action('undo')['enabled']

    # Underpromotion must use a real legal move supplied by Game.
    action('new')
    for start, target in [(48, 32), (15, 31), (32, 24), (31, 39),
                          (24, 16), (39, 47), (16, 9), (47, 54)]:
        move(start, target)
    assert move(9, 0)['promotion']
    assert action('promote', piece=2)['board'][0] == 2
    assert 'bxa8=N' in action('pgn')['text']
    action('close')
    saved = plugin._load_game()
    saved.update(level=15, base=60, clock=[None])
    plugin._put('saved_game', saved)
    restored = action('open')
    assert restored['board'][0] == 2 and restored['clocks'] == ['1:00', '1:00']
    action('close')
    plugin._put('saved_game', dict(moves=['e2e4', 'e2e4'], color=-1, level=3))
    assert action('open')['board'][52] == 1 and plugin._load_game() is None

    # Advance only the game clock. The test may run on a busy build worker.
    real_time = module.time
    now = 0
    module.time = types.SimpleNamespace(monotonic=lambda: now)
    action('new', clock=1, inc=5)
    move(52, 36)
    move(12, 28)
    assert move(62, 45)['clocks'][0] == '1:10'
    assert action('undo')['clocks'][0] == '1:00'
    now += 6
    action('close')
    assert action('open')['clocks'][0] == '0:54'
    now += 61
    assert 'Время вышло' in action('tick')['status']
    assert not action('undo')['canUndo']
    module.time = real_time

    # Force an in-flight search while changing positions. It must neither
    # block the GUI nor commit a stale move after undo or close.
    real = module.choose_move
    ready, release = threading.Event(), threading.Event()

    def slow(*args, **kwargs):
        assert threading.current_thread() != threading.main_thread()
        ready.set()
        release.wait(5)
        return real(*args, **kwargs)

    module.choose_move = slow
    action('new', mode=0, level=0, clock=0)
    assert not move(52, 36)['enabled'] and ready.wait(3)
    assert action('undo')['board'][52] == 1
    release.set()
    plugin._desktop_search.thread.join(3)
    action('tick')
    assert action('pgn')['text'] == '*'
    command('.chess black')
    assert action('open')['flipped']
    plugin._desktop_search.thread.join(3)
    assert action('tick')['turn'] == -1
    command('.chess stats')
    assert action('open')['title'] == 'Статистика'
    assert 'сдались' in action('resign')['status']
    assert plugin._stats()['0']['l'] == 1
    root = settings()
    assert settings('click', root, 'Сбросить статистику') == {}
    assert action('open')['kind'] == 'reset'
    action('reset')
    assert not plugin._stats()
    assert scheduled and not toasts
    runtime.run_scheduled(*scheduled.pop())
    assert toasts.pop() == 'Статистика сброшена' and not runtime.plugin_id()
    action('new', mode=1, color=0)
    assert action('hint')['interval'] > 0
    action('close')
    plugin._desktop_search.thread.join(6)
    assert not action('tick')

    # The settings UI addresses rows by page and token. Keep two children open
    # and verify that each writes the preferences used by the chess board.
    settings('change', root, 'Плагин включён', value=False)
    command('.chess', 'DEFAULT')
    command('.chesshelp', 'DEFAULT')
    settings('change', root, 'Плагин включён', value=True)
    game = settings('click', root, 'Игра')
    view = settings('click', root, 'Вид')
    assert len({root['page'], game['page'], view['page']}) == 3
    mode = next(f for f in action('settings')['fields'] if f['key'] == 'mode')
    assert row(game, 'Режим')['items'] == mode['items'] == ['Против бота', 'Вдвоём за компьютером']
    assert row(game, 'Ваш цвет')['value'] == 0
    assert row(view, 'Показывать координаты')['value'] is False
    reject_change(game, 'Ваш цвет', len(row(game, 'Ваш цвет')['items']))
    reject_change(view, 'Показывать координаты', 1)
    settings('change', game, 'Ваш цвет', value=1)
    settings('close', game)
    reject_change(game, 'Ваш цвет', 0)
    settings('change', view, 'Показывать координаты', value=True)
    settings('close', view)
    fields = {item['key']: item['value'] for item in action('settings')['fields']}
    assert fields['color'] == 1 and fields['show_coords'] is True
    settings('close', root)
    assert not plugin._desktop_pages

    # Leave a page open and a timer queued, then repeat the host's unload
    # sequence. A late callback must not fire for the replacement instance.
    stale = settings('click', settings(), 'Игра')
    command('.chess level 1')
    assert scheduled
    unload()
    requests.clear()
    command('.chess', 'DEFAULT', handled=0)
    command('.chesshelp', 'DEFAULT', handled=0)
    plugin, module = load()
    for callback in scheduled:
        runtime.run_scheduled(*callback)
    assert not toasts and not requests
    reject_change(stale, 'Ваш цвет', 0)
    root = settings()
    assert row(settings('click', root, 'Игра'), 'Ваш цвет')['value'] == 1
    assert row(settings('click', root, 'Вид'), 'Показывать координаты')['value'] is True
    assert '.chess new' in command('.chesshelp', 'MODIFY')
    command('.chess')
    assert requests == [owner] and action('open')['coords']
    unload()
    print('Chess bridge OK')


if __name__ == '__main__':
    if Path(__file__) == Path('/test.py'):
        exercise()
    elif len(sys.argv) == 2:
        sandbox(sys.argv[1])
    else:
        print('Skipping chess integration test. Supply a chess_game.plugin 1.1 fixture.')
