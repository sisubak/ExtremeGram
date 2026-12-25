#pragma once

namespace Plugins::Chess {

// Executed in chess_game's namespace. Game, notation, search, commands and
// settings stay in the plugin. Only the Android presentation is replaced.
inline constexpr auto Bridge = R"PY(
import _eg_host
from collections import deque as _DesktopQueue
from math import ceil as _desktop_seconds

# Both the manager and the new-game dialog read the plugin's game settings.
if 'MODE_NAMES' in globals() and len(MODE_NAMES) > 1:
    MODE_NAMES = [MODE_NAMES[0], 'Вдвоём за компьютером', *MODE_NAMES[2:]]


def _desktop_request(plugin, **request):
    if not hasattr(plugin, '_desktop_requests'):
        plugin._desktop_requests = _DesktopQueue()
    plugin._desktop_requests.append(request)
    _eg_host.open_chess()


def _desktop_open(plugin):
    # A game that hasn't made its first move has no saved_game yet. Raising
    # its window must keep the position, selected square and color override.
    _desktop_request(plugin, kind='board', fresh=getattr(plugin, '_desktop_new', False),
                     color=plugin._override)
    plugin._override = None


_desktop_original_new = ChessPlugin._new_game


def _desktop_new_game(plugin, color_idx):
    plugin._desktop_new = True
    try:
        _desktop_original_new(plugin, color_idx)
    finally:
        plugin._desktop_new = False


ChessPlugin._new_game = _desktop_new_game
ChessPlugin._open_game = _desktop_open
ChessPlugin._copy = lambda self, text, ok: _desktop_request(
    self, kind='copy', text=text, title=ok)
ChessPlugin._info = lambda self, title, message: _desktop_request(
    self, kind='info', title=title, text=message)
ChessPlugin._ui_reset = lambda self, *args: _desktop_request(self, kind='reset')


def _desktop_options(plugin, changes=None):
    result = []
    for field in plugin._page_game() + plugin._page_view():
        if not isinstance(field, (Switch, Selector)):
            continue
        key = field.key
        items = list(getattr(field, 'items', []))
        value = (plugin._int(key, field.default, 0, len(items) - 1) if items
                 else bool(plugin.get_setting(key, field.default)))
        if changes and key in changes and changes[key] != value:
            value = (max(0, min(len(items) - 1, int(changes[key]))) if items
                     else bool(changes[key]))
            plugin.set_setting(key, value)
        result.append(dict(key=key, label=field.text, items=items, value=value))
    return result


class _DesktopSearch:
    # A worker retains just the immutable position and a result slot. No
    # reference to the plugin instance, Qt objects or the host callback.
    def __init__(self, position, hint, level, left):
        self.position, self.hint, self.move = position, hint, None
        self.thread = threading.Thread(target=self._run, args=(level, left), daemon=True)
        self.thread.start()

    def _run(self, level, left):
        try:
            self.move = choose_move(self.position, level, time_left=left)
        except Exception:
            self.move = None


class _DesktopGame:
    def __init__(self, plugin, saved=None, color=None):
        self.game = Game()
        self.end = self.selected = self.hint = self.promotion = None
        self.flipped = self.recorded = self.want_hint = False
        self.options(plugin)
        self.mode, self.level = self.cfg['mode'], self.cfg['level']
        self.base = CLOCK_MINUTES[self.cfg['clock']] * 60
        self.inc = INC_SECS[self.cfg['inc']]
        side = self.cfg['color'] if color is None else color
        self.player = random.choice([1, -1]) if side == 2 else (1 if not side else -1)
        self.clock = [self.base, self.base]
        if saved and self.game.replay(saved['moves']) and self.game.status() not in OVER:
            self.mode = int(saved.get('mode') == 1)
            self.player = -1 if saved.get('color') == -1 else 1
            self.flipped = saved.get('manual_flip') is True
            self.level = self.saved_level(saved)
            base, inc = saved.get('base'), saved.get('inc')
            self.base = base if base in (m * 60 for m in CLOCK_MINUTES) else 0
            self.inc = inc if inc in INC_SECS else 0
            clock = saved.get('clock')
            limit = self.base + self.inc * len(self.game.moves)
            valid = (isinstance(clock, list) and len(clock) == 2 and
                     all(type(t) in (int, float) and 0 <= t <= limit for t in clock))
            self.clock = clock if valid else [self.base, self.base]
        else:
            self.game.reset()
            if saved:
                plugin._put('saved_game', None)
        self.last = time.monotonic()
        self.refresh()

    def options(self, plugin):
        previous = getattr(self, 'cfg', {})
        self.cfg = {f['key']: f['value'] for f in _desktop_options(plugin)}
        if previous and previous['show_captured'] != self.cfg['show_captured']:
            self.refresh_captures()

    def saved_level(self, saved):
        value = saved.get('level')
        return value if type(value) == int and value in range(len(LEVELS)) else self.level

    def refresh(self):
        self.legal = self.game.legal()
        self.selected = self.hint = self.promotion = None
        self.want_hint = False
        self.refresh_captures()

    def refresh_captures(self):
        self.captured = ['', '']
        if self.cfg['show_captured']:
            taken = captured_pieces(self.game)
            points = [sum(PTS[t] for t in pieces) for pieces in taken]
            for i in (0, 1):
                adv = points[i] - points[1 - i]
                self.captured[i] = ''.join(GLYPH[t] + TEXT_STYLE for t in taken[i])
                if adv > 0:
                    self.captured[i] += f' +{adv}'

    def moves(self):
        return [uci(m) for m in self.game.moves]

    def persist(self, plugin):
        saved = None
        if self.game.moves and not self.end:
            saved = dict(moves=self.moves(), mode=self.mode, color=self.player,
                         level=self.level, base=self.base, inc=self.inc, clock=self.clock,
                         manual_flip=self.flipped)
        plugin._put('saved_game', saved)

    def finish(self, plugin, reason, loser):
        self.end = (reason, loser)
        self.refresh()
        if not self.mode and not self.recorded:
            self.recorded = True
            stats = plugin._stats()
            tally = stats.setdefault(str(self.level), {'w': 0, 'd': 0, 'l': 0})
            tally[result_for(self.player, reason, loser)] += 1
            plugin._put('stats_json', stats)
        plugin._put('last_game', dict(moves=self.moves(), result=pgn_result(*self.end)))
        self.persist(plugin)

    def timed(self):
        return self.base and not self.end and len(self.game.moves) >= 2

    def consume(self, plugin):
        now = time.monotonic()
        if self.timed():
            i = int(self.game.state.turn < 0)
            self.clock[i] = max(0, self.clock[i] - (now - self.last))
            if not self.clock[i]:
                self.finish(plugin, 'timeout', self.game.state.turn)
        self.last = now

    def play(self, plugin, move):
        if self.timed():
            self.clock[int(self.game.state.turn < 0)] += self.inc
        self.game.play(move)
        status = self.game.status()
        if status in OVER:
            self.finish(plugin, status, self.game.state.turn)
        else:
            self.refresh()
            self.persist(plugin)

    def undo_move(self):
        if self.base and len(self.game.moves) > 2:
            # A retracted move no longer earns its increment. Keep the time
            # spent thinking, including time spent since the last move.
            mover = int(self.game.state.turn > 0)
            self.clock[mover] = max(0, self.clock[mover] - self.inc)
        self.game.undo()

    def bot_turn(self):
        return not self.end and not self.mode and self.game.state.turn != self.player

    def search(self, plugin):
        # At most one bounded search per instance, even across undo and new
        # game. Only the GUI thread consumes results, after revalidation.
        job = getattr(plugin, '_desktop_search', None)
        if job:
            if job.thread.is_alive():
                return False
            plugin._desktop_search = None
            if job.position is self.game.state and not self.end:
                if job.hint and self.want_hint:
                    self.want_hint = False
                    self.hint = job.move if job.move in self.legal else None
                    return True
                if not job.hint and self.bot_turn():
                    self.play(plugin, job.move if job.move in self.legal else self.legal[0])
                    return True
        if self.bot_turn() or self.want_hint:
            left = self.clock[int(self.game.state.turn < 0)] if self.timed() else None
            plugin._desktop_search = _DesktopSearch(
                self.game.state, self.want_hint, 2 if self.want_hint else self.level, left)
        return False

    def tap(self, plugin, sq):
        if self.bot_turn() or self.promotion or not 0 <= sq < 64:
            return
        moves = [m for m in self.legal if m[0] == self.selected and m[1] == sq]
        if not moves:
            own = self.game.state.board[sq] * self.game.state.turn > 0
            self.selected = sq if own and sq != self.selected else None
        elif not moves[0][2]:
            self.play(plugin, moves[0])
        elif self.cfg['auto_queen']:
            self.play(plugin, next(m for m in moves if m[2] == Q))
        else:
            self.promotion = moves

    def update(self, plugin, action, data):
        ended = self.end
        self.consume(plugin)
        job = getattr(plugin, '_desktop_search', None)
        if action != 'tick' or (job and not job.thread.is_alive()):
            # The original .chess level command edits the saved match too.
            saved = plugin._load_game()
            if saved:
                self.level = self.saved_level(saved)
            elif not self.game.moves:
                self.level = plugin._int('level', self.level, 0, len(LEVELS) - 1)
        if action == 'close':
            self.persist(plugin)
            plugin._desktop_game = None
            return {}
        if action == 'flip':
            self.flipped = not self.flipped
        elif action == 'undo' and self.game.moves and self.can_undo():
            self.undo_move()
            if not self.mode and self.game.moves and self.game.state.turn != self.player:
                self.undo_move()
            self.end = None
            self.refresh()
            self.persist(plugin)
        elif not self.end:
            if action == 'tap':
                self.tap(plugin, data['square'])
            elif action == 'promote' and self.promotion:
                move = next((m for m in self.promotion if m[2] == data['piece']), None)
                if move:
                    self.play(plugin, move)
            elif action == 'hint' and self.can_hint():
                self.want_hint = True
            elif action == 'resign' and self.game.moves:
                self.finish(plugin, 'resign', self.game.state.turn if self.mode else self.player)
        changed = self.search(plugin)
        busy = self.bot_turn() or self.want_hint
        frame = dict(interval=60 if busy else (250 if self.timed() else 0),
                     clocks=[fmt_clock(_desktop_seconds(t)) for t in self.clock] if self.base else [])
        if action == 'tick' and not changed and ended == self.end:
            return frame
        st, moves = self.game.state, self.game.moves
        check = in_check(st)
        status = 'Ход белых' if st.turn > 0 else 'Ход чёрных'
        if self.end:
            status = end_text(*self.end)
        elif self.bot_turn():
            status = 'Бот думает…'
        elif check:
            status += ' · Шах!'
        if self.promotion:
            tip = 'Выберите фигуру для превращения'
        elif self.want_hint:
            tip = 'Ищу подсказку…'
        elif self.hint:
            tip = 'Подсказка: ' + san(st, self.hint, self.legal)
        elif moves:
            tip = 'Последний ход: ' + sq_name(moves[-1][0]) + '–' + sq_name(moves[-1][1])
        else:
            tip = 'Выберите фигуру, затем клетку'
        flip = (st.turn < 0 and self.cfg['auto_flip']) if self.mode else self.player < 0
        frame.update(
            board=st.board, palette=BOARDS[self.cfg['board']], turn=st.turn,
            flipped=flip != self.flipped, coords=self.cfg['show_coords'],
            captured=self.captured, selected=self.selected,
            targets=[m[1] for m in self.legal if m[0] == self.selected and self.cfg['hints']],
            check=st.board.index(st.turn * K) if check else -1,
            last=moves[-1][:2] if moves and self.cfg['show_last'] else [],
            hint=self.hint[:2] if self.hint else [], promotion=bool(self.promotion),
            status=status, tip=tip, local=bool(self.mode), player=self.player,
            level=LEVELS[self.level][0], showHint=self.cfg['hint_btn'],
            canHint=self.can_hint(), canUndo=self.can_undo(),
            playing=bool(moves and not self.end), enabled=not self.end and not self.bot_turn())
        return frame

    def can_hint(self):
        return not (self.want_hint or self.promotion or self.bot_turn() or self.end)

    def can_undo(self):
        return bool(self.game.moves) and not (self.end and self.end[0] in ('timeout', 'resign'))


def _desktop_action(plugin, action, data):
    game = getattr(plugin, '_desktop_game', None)
    if action == 'open':
        pending = getattr(plugin, '_desktop_requests', None)
        request = pending.popleft() if pending else {}
        if request.get('kind', 'board') != 'board':
            return request
        if not game or request.get('fresh'):
            game = plugin._desktop_game = _DesktopGame(
                plugin, None if request.get('fresh') else plugin._load_game(), request.get('color'))
        else:
            game.options(plugin)
    elif action == 'settings':
        return dict(fields=_desktop_options(plugin))
    elif action == 'new':
        _desktop_options(plugin, data)
        game = plugin._desktop_game = _DesktopGame(plugin)
        game.persist(plugin)
    elif action == 'reset':
        plugin._put('stats_json', None)
        plugin._toast('Статистика сброшена')
        return {}
    elif action == 'copied':
        plugin._toast(data['title'])
        return {}
    elif action == 'help':
        return dict(title='Команды', text=plugin._help_text())
    elif action == 'stats':
        return dict(title='Статистика', text=stats_text(plugin._stats()))
    elif action == 'fen' and game:
        return dict(title='Позиция (FEN) скопирована', text=to_fen(game.game.state))
    elif action == 'pgn' and game:
        result = pgn_result(*game.end) if game.end else '*'
        return dict(title='Партия (PGN) скопирована', text=movetext(game.moves(), result))
    return game.update(plugin, action, data) if game else {}


def desktop_action(instance, action, payload_json_string):
    return json.dumps(_desktop_action(instance, action, json.loads(payload_json_string)))
)PY";

} // namespace Plugins::Chess
