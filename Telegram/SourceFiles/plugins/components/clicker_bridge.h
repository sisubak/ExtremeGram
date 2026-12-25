#pragma once

namespace Plugins::Clicker {

// Only for approved Python plugins. Selecting the game definitions avoids
// importing Android UI classes. It is not a sandbox for untrusted code.
inline constexpr auto Bridge = R"PY(
import ast
import copy
import json
import math
import random
import threading
import time
from base_plugin import BasePlugin


_UPGRADES = {
    'click': ('Сила клика', '_click_upg_cost'),
    'crit_chance': ('Шанс крита', '_crit_ch_cost'),
    'crit_power': ('Сила крита', '_crit_pw_cost'),
    'cost_reduction': ('Скидка', '_cost_red_cost'),
    'multi_tap': ('Мульти-тап', '_multi_tap_cost'),
    'auto_click': ('Автокликер', '_auto_click_cost'),
    'passive_boost': ('Пассивный доход', '_pass_boost_cost'),
    'combo_power': ('Сила комбо', '_combo_pow_cost'),
    'crit_multi': ('Мульти-крит', '_crit_multi_cost'),
    'fever_boost': ('Сила Fever', '_fever_boost_cost'),
    'tap_power': ('Сила тапа', '_tap_power_cost'),
    'offline_boost': ('Доход офлайн', '_offline_boost_cost'),
    'lucky_power': ('Награда Lucky Box', '_lucky_power_cost'),
    'auto_power': ('Сила автокликера', '_auto_power_cost'),
}


class _GameCode(ast.NodeTransformer):
    # Qt refreshes its widgets from the snapshot after each action and
    # handles expiration on the GUI thread. Never start Android timers.
    def visit_Expr(self, node):
        call = node.value
        if not isinstance(call, ast.Call):
            return node
        root = call.func
        while isinstance(root, (ast.Attribute, ast.Call)):
            root = root.value if isinstance(root, ast.Attribute) else root.func
        if isinstance(root, ast.Name) and root.id in {
                'run_on_ui_thread', '_confetti', 'threading',
                'BulletinHelper', 'AlertDialogBuilder'}:
            return ast.copy_location(ast.Pass(), node)
        return node


def desktop_load(source, path):
    tree = ast.parse(source, filename=path)
    constants = set('''ALTUSHKA_EMOJIS OFFLINE_EARNING_RATE OFFLINE_EARNING_CAP_HOURS
        COMBO_RESET_SECONDS COMBO_MAX COMBO_CLICKS_PER_LEVEL FEVER_CLICKS_NEEDED
        FEVER_WINDOW FEVER_DURATION FEVER_MULT BOOSTERS ACHIEVEMENTS CARDS_DATA
        QUEST_POOL LUCKY_BOX_COST LUCKY_BOX_REWARDS DAILY_BONUS DEFAULT_GAME_DATA'''.split())
    methods = set('''__init__ _all_cards _card get_card_level get_card_cost get_card_income
        get_passive _pbonus _cpow _auto_cps _crit_ch _crit_pw _cost_red _pass_boost
        _combo_pow _fever_power _fever_mult _upg_cost _offline_boost _lucky_power
        _prestige_cost _update_combo _update_fever _buy_booster _check_achievements
        _check_daily_login _refresh_daily_quests _update_quest_progress _open_lucky_box
        handle_click _buy_upgrade _buy_card _offline'''.split())
    methods.update(cost for _, cost in _UPGRADES.values())
    helpers = {'fmt', 'today_int'}
    body = []
    game = None
    for node in tree.body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1:
            key = node.targets[0]
            if isinstance(key, ast.Name) and key.id in constants:
                globals()[key.id] = ast.literal_eval(node.value)
                constants.remove(key.id)
        elif isinstance(node, ast.FunctionDef) and node.name in helpers:
            body.append(node)
            helpers.remove(node.name)
        elif isinstance(node, ast.ClassDef) and node.name == 'AltushkaClickerPlugin':
            game = node
    if game is None or constants or helpers:
        raise ValueError('Несовместимая версия Altushka Clicker')
    game.body = [n for n in game.body if isinstance(n, ast.FunctionDef) and n.name in methods]
    if {n.name for n in game.body} != methods:
        raise ValueError('Не найдены игровые методы Altushka Clicker')
    game.bases = [ast.Name(id='BasePlugin', ctx=ast.Load())]
    game.decorator_list = game.keywords = []
    body.append(_GameCode().visit(game))
    tree = ast.fix_missing_locations(ast.Module(body=body, type_ignores=[]))
    exec(compile(tree, path, 'exec'), globals())
    cls = AltushkaClickerPlugin
    cls.on_plugin_load = _load
    cls.on_plugin_unload = _unload
    cls._apply_booster = _boost
    cls._change_emoji = _change_emoji
    cls._refresh_score_text = cls._refresh_prestige_btn = lambda self: None


def _boost(p, key):
    item = BOOSTERS[key]
    p._booster_mult = item['mult']
    p._booster_end_time = time.time() + item['duration']


def _change_emoji(p):
    p.data['current_image_index'] = (p.data['current_image_index'] + 1) % len(ALTUSHKA_EMOJIS)


def _load(p):
    # Keep the plugin's JSON-in-a-string format and never replace a broken
    # save with a fresh game. Nested defaults must not survive a prestige.
    saved = json.loads(p.get_setting('game_data', '{}'))
    p.data = {**copy.deepcopy(DEFAULT_GAME_DATA), **saved}
    for key, default in DEFAULT_GAME_DATA.items():
        if not isinstance(p.data[key], type(default)):
            raise ValueError('Некорректное сохранение Altushka Clicker: ' + key)
    for quest in p.data['daily_quests']:
        p._sq[quest['metric']] = p.data['quest_progress'].get(quest['id'], 0)
    p._last_tick = None
    p._auto_fraction = 0.0


def _save(p, now):
    p.data['last_seen_timestamp'] = int(now)
    p.set_setting('game_data', json.dumps(p.data, ensure_ascii=False, allow_nan=False))
    p._last_save = now


def _reset(p, now):
    p.data = copy.deepcopy(DEFAULT_GAME_DATA)
    p.data['last_login_day'] = today_int()
    p._sq = dict.fromkeys(p._sq, 0)
    p._combo, p._combo_clicks, p._last_click_time = 1, 0, 0.0
    p._booster_mult, p._booster_end_time = 1, 0.0
    p._fever_active, p._fever_end_time, p._fever_times = False, 0.0, []
    p._last_tick, p._auto_fraction = now, 0.0
    p._refresh_daily_quests()


def _unload(p):
    if getattr(p, '_last_tick', None) is not None:
        now = time.time()
        _advance(p, now)
        _save(p, now)


def _income(p):
    return int(p.get_passive() * (1 + p._pbonus()) * p._pass_boost())


def _advance(p, now):
    # Accumulate whole seconds in constant time, including any time spent
    # with the game window closed. A boost applies only until its deadline.
    seconds = max(0, int(now - p._last_tick))
    if seconds:
        passive = _income(p) * seconds
        p.data['total_passive_earned'] += passive
        p._sq['s_passive'] += passive
        p._update_quest_progress('s_passive', p._sq['s_passive'])
        boosted = min(seconds, max(0, int(p._booster_end_time - p._last_tick)))
        earned = passive
        for ticks, mult in ((boosted, p._booster_mult), (seconds - boosted, 1)):
            p._auto_fraction += ticks * p._auto_cps()
            clicks = int(p._auto_fraction)
            p._auto_fraction -= clicks
            p.data['total_clicks'] += clicks
            earned += int(p._cpow() * clicks * (1 + p._pbonus()) * mult)
        p.data['score'] += earned
        p.data['total_score_earned'] += earned
        p._last_tick += seconds
    if now >= p._booster_end_time:
        p._booster_mult = 1
    if now >= p._fever_end_time:
        p._fever_active = False
    if now - p._last_click_time > COMBO_RESET_SECONDS:
        p._combo = 1
    p._fever_times = [t for t in p._fever_times if now - t <= FEVER_WINDOW]


def _prestige(p):
    if p.data['score'] < p._prestige_cost():
        return 'Недостаточно очков'
    # Confirmation has already happened in Qt. Keep lifetime milestones and
    # today's quest progress, so resets cannot grant the daily bonus twice.
    keep = '''total_score_earned total_clicks total_passive_earned max_combo
        unlocked_achievements fever_count lucky_box_count login_streak
        max_login_streak last_login_day boosters_bought total_cards_bought
        s_crits s_lucky daily_quests quest_progress'''.split()
    fresh = copy.deepcopy(DEFAULT_GAME_DATA)
    fresh.update({key: p.data[key] for key in keep})
    fresh['prestige_level'] = p.data['prestige_level'] + 1
    p.data = fresh
    p._auto_fraction = 0.0
    return f'Престиж повышен! Бонус +{p._pbonus():.0%}'

)PY" R"PY(
def _shop(p):
    def item(key, name, detail, cost):
        return dict(id=key, name=name, detail=detail, cost=fmt(cost), enabled=p.data['score'] >= cost)

    upgrades = [item(key, name, 'Ур. ' + str(p.data[key + '_level']), getattr(p, cost)())
                for key, (name, cost) in _UPGRADES.items()]
    cards = []
    for key, card in p._all_cards().items():
        level = p.get_card_level(key)
        income = p.get_card_income(key) if level else card['base_income']
        detail = f'Ур. {level} · +{fmt(income)}/с'
        cards.append(item(key, card['emoji'] + ' ' + card['name'], detail, p.get_card_cost(key)))
    boosters = [item(key, b['name'], b['desc'], b['cost']) for key, b in BOOSTERS.items()]
    return dict(upgrades=upgrades, cards=cards, boosters=boosters)


def _profile(p):
    d = p.data
    quests = []
    for q in d['daily_quests']:
        goal = q['target']
        progress = min(goal, d['quest_progress'].get(q['id'], 0))
        status = '✓' if q['done'] else f'{fmt(progress)}/{fmt(goal)}'
        quests.append(f"{q['desc']} · {status} · +{fmt(goal * 5)}")
    unlocked = set(d['unlocked_achievements'])
    achievements = []
    for a in ACHIEVEMENTS:
        status = '✓ ' if a['id'] in unlocked else ''
        achievements.append(f"{status}{a['name']} · {a['desc']} · +{fmt(a['reward'])}")
    stats = [f"Всего заработано · {fmt(d['total_score_earned'])}",
             f"Кликов · {fmt(d['total_clicks'])}",
             f"Рекорд клика · {fmt(d['max_single_click'])}",
             f"Лучшее комбо · ×{d['max_combo']}",
             f"Автокликер · {p._auto_cps():.1f}/с",
             f"Крит · {p._crit_ch():.0%} / ×{p._crit_pw():.1f}",
             f"Доход офлайн · {fmt(d['total_offline_earned'])}",
             f"Серия входов · {d['login_streak']}",
             f'Достижения · {len(unlocked)}/{len(ACHIEVEMENTS)}']
    return dict(quests=quests, achievements=achievements, stats=stats)


def _summary(p, now):
    d = p.data
    power = p._cpow() * (1 + p._pbonus()) * p._booster_mult
    combo = p._combo * p._combo_pow() if p._combo > 1 else 1
    if p._fever_active:
        left = max(0, p._fever_end_time - now)
        fever = f'Fever ×{p._fever_power()} · {math.ceil(left)} с'
        progress = left / FEVER_DURATION
    else:
        count = min(len(p._fever_times), FEVER_CLICKS_NEEDED)
        fever = f'Fever · {count}/{FEVER_CLICKS_NEEDED}'
        progress = count / FEVER_CLICKS_NEEDED
    booster = ''
    if p._booster_mult > 1:
        booster = f'Бустер ×{p._booster_mult} · {math.ceil(p._booster_end_time - now)} с'
    return dict(score=fmt(d['score']), emoji=ALTUSHKA_EMOJIS[d['current_image_index'] % len(ALTUSHKA_EMOJIS)],
                perClick=fmt(power * combo * p._fever_mult()), perSecond=fmt(_income(p) + power * p._auto_cps()),
                combo=f'Комбо ×{p._combo}', fever=fever, feverProgress=min(1.0, progress), booster=booster,
                prestige=f"Престиж {d['prestige_level']} · +{p._pbonus():.0%}",
                prestigeCost=fmt(p._prestige_cost()), canPrestige=d['score'] >= p._prestige_cost(),
                luckyCost=fmt(LUCKY_BOX_COST), canLucky=d['score'] >= LUCKY_BOX_COST)


def desktop_action(p, action, payload_json_string):
    now = time.time()
    notice = gain = ''
    if p._last_tick is None:
        if action == 'close':
            return '{}'
        before = p.data['score']
        p._offline()
        if p.data['score'] > before:
            notice = 'Офлайн +' + fmt(p.data['score'] - before)
        p._last_tick = now
        p._last_save = 0
    _advance(p, now)
    if action == 'close':
        _save(p, now)
        return '{}'
    if today_int() != p.data['last_login_day']:
        p._sq = dict.fromkeys(p._sq, 0)
        before = p.data['score']
        p._check_daily_login()
        bonus = 'Бонус дня +' + fmt(p.data['score'] - before)
        notice = ' · '.join(filter(None, (notice, bonus)))
    if not p.data['daily_quests']:
        p._refresh_daily_quests()

    before = p.data['score']
    unlocked = len(p.data['unlocked_achievements'])
    completed = sum(q['done'] for q in p.data['daily_quests'])
    payload = json.loads(payload_json_string)
    key = payload.get('id')
    if action == 'click':
        p.handle_click(None)
        gain = '+' + fmt(p.data['score'] - before)
    elif action == 'image':
        image = payload['image']
        if not isinstance(image, str) or len(image) > 384 * 1024 or not image.isascii():
            raise ValueError('Некорректное изображение')
        p.set_setting('desktop_click_image', image)
        notice = 'Фото обновлено' if image else 'Фото сброшено'
    elif action == 'reset':
        _reset(p, now)
        notice = 'Прогресс сброшен'
    elif action == 'prestige':
        notice = _prestige(p)
    elif action == 'lucky':
        if before < LUCKY_BOX_COST:
            notice = 'Недостаточно очков'
        else:
            p._open_lucky_box()
            p._update_quest_progress('s_lucky', p._sq['s_lucky'])
            won = p.data['score'] - before + LUCKY_BOX_COST
            notice = 'Lucky Box · +' + fmt(won) if won else f'Бустер ×{p._booster_mult}'
    elif action in ('upgrade', 'card', 'boost'):
        if action == 'upgrade' and key in _UPGRADES:
            p._buy_upgrade(key)
        elif action == 'card' and key in p._all_cards():
            p._buy_card(key)
        elif action == 'boost' and key in BOOSTERS:
            p._buy_booster(key)
        else:
            raise ValueError('Неизвестный товар')
        if before == p.data['score']:
            notice = 'Недостаточно очков'
    elif action not in ('open', 'tick'):
        raise ValueError('Неизвестное действие')

    p._sq['s_maxscore'] = max(p._sq['s_maxscore'], p.data['score'])
    p._update_quest_progress('s_maxscore', p._sq['s_maxscore'])
    if action != 'click':
        p._check_achievements()
    if action not in ('click', 'tick') or now - p._last_save >= 10:
        _save(p, now)
    if not notice and len(p.data['unlocked_achievements']) > unlocked:
        latest = p.data['unlocked_achievements'][-1]
        notice = next(a['name'] for a in ACHIEVEMENTS if a['id'] == latest)
    if not notice and sum(q['done'] for q in p.data['daily_quests']) > completed:
        notice = 'Задание выполнено!'
    result = _summary(p, time.time())
    result.update(notice=notice, gain=gain)
    if action in ('open', 'image', 'reset'):
        result['image'] = p.get_setting('desktop_click_image', '')
    if action != 'click':
        result.update(_shop(p))
        result.update(_profile(p))
    return json.dumps(result, ensure_ascii=False, allow_nan=False)
)PY";

} // namespace Plugins::Clicker
