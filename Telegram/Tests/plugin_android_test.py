"""Opt-in Android plugin tests using the desktop shims and a fake host.

On Linux, pass one or more original files to
python3 -I -B -S Telegram/Tests/plugin_android_test.py rpcmd.plugin murintranslator.plugin paranoia.plugin
Each verified fixture runs in its own disposable networkless bwrap.
"""

import hashlib
import json
from pathlib import Path
import subprocess
import sys
from types import ModuleType
import unittest


FIXTURE = Path('/fixture.plugin')
TEST = Path('/Telegram/Tests/plugin_android_test.py')
SANDBOXED = Path(__file__) == TEST
GROUP = (2 << 48) | 123456789


def sandbox(path):
    fixture = Path(path).resolve(strict=True)
    if not fixture.is_file() or fixture.suffix != '.plugin':
        raise ValueError('Expected a .plugin fixture')
    here = Path(__file__).resolve()
    shims = 'SourceFiles/plugins/plugin_pyshims.cpp'
    subprocess.run([
        'bwrap', '--unshare-all', '--clearenv', '--die-with-parent',
        '--ro-bind', '/usr', '/usr', '--symlink', 'usr/lib', '/lib',
        '--symlink', 'usr/lib64', '/lib64', '--proc', '/proc', '--dev', '/dev',
        '--ro-bind', here, TEST, '--ro-bind', fixture, FIXTURE,
        '--ro-bind', here.with_name('plugin_runtime_test.py'), TEST.with_name('plugin_runtime_test.py'),
        '--ro-bind', here.parents[1] / shims, TEST.parents[1] / shims,
        '/usr/bin/python3', '-I', '-B', '-S', TEST,
    ], check=True, timeout=30)


if SANDBOXED:
    sys.path.insert(0, str(TEST.parent))
    import plugin_runtime_test as harness


@unittest.skipUnless(SANDBOXED, 'Supply the original .plugin fixture explicitly')
class AndroidPluginTest(unittest.TestCase):
    def setUp(self):
        self.bridge = harness.PluginRuntimeTest()
        self.addCleanup(self.bridge.doCleanups)
        self.bridge.setUp()
        self.host = self.bridge.host
        self.install_modules()
        runtime = self.bridge.runtime
        runtime.bind_plugin(self.owner)
        module = sys.modules[self.owner] = ModuleType(self.owner)
        module.__file__ = str(FIXTURE)
        runtime.execute_plugin(module, source)
        self.assertEqual(module.__id__, self.owner)
        cls = self.bridge.api.BasePlugin._findPluginClass(module)
        self.plugin = self.bridge.plugin = cls()._eg_setup(self.owner, str(FIXTURE), '/', self.owner)
        self.addCleanup(self.bridge.unload)
        self.plugin._invoke_plugin_load(False)
        runtime.bind_plugin('')

    def change_setting(self, label, value):
        page = self.bridge.settings()
        row, = [row for row in page['rows'] if row['text'] == label]
        self.bridge.settings('change', page['page'], row['token'], value=value)
        return row['value']


class MurinTest(AndroidPluginTest):
    owner = 'murintranslator'
    digest = '9627bd97aabcd49d514b5960977789dfd2b3d8087c283258322c4791f7b2e79c'

    def install_modules(self):
        self.notices, self.copies = [], []
        self.host.toast = self.notices.append
        self.host.copy_text = self.copy_text
        self.bridge.ui.bulletin = harness.install('ui.bulletin', 'UiBulletin')
        harness.install('org.telegram.messenger', 'TelegramMessenger')
        harness.install('org.telegram.tgnet', 'TelegramTgnet')

    def copy_text(self, text):
        self.copies.append((self.host.owner, text))
        return True

    def send(self, text, cancelled=False, peer=GROUP):
        result = self.bridge.dispatch('send_message_hook', account=0, peer_id=str(peer), text=text,
                                      participants={'self': {'id': '42'}})
        self.assertEqual(result['cancelled'], cancelled)
        self.assertEqual(result['peer_id'], str(peer))
        self.assertFalse(self.host.sent)
        return result['text']

    def test_one_shot_and_custom_dictionary(self):
        self.send('.madd маяк=комета', cancelled=True)
        self.send('.madd malformed', cancelled=True)
        self.assertEqual(self.plugin.get_setting('custom_dict'), 'маяк=комета')
        self.assertEqual(self.send('маяк'), 'маяк')
        self.assertEqual(self.send('.m Маяк! @example'), 'Комета! @example')
        self.assertEqual(self.send('маяк'), 'маяк')

    def test_custom_meme_setting_and_commands(self):
        self.assertEqual(self.change_setting('Пак мемов', 3), 0)
        self.send('.mell', cancelled=True)
        self.send('.mmeme Комета над маяком', cancelled=True)
        self.assertEqual(self.send('.mell'), 'Комета над маяком')

    def test_toggle_and_chat_filter(self):
        self.send('.madd маяк=комета', cancelled=True)
        self.send('.murin', cancelled=True)
        self.assertTrue(self.plugin.get_setting('enabled'))
        self.assertEqual(self.send('маяк'), 'комета')
        self.plugin.set_setting('chat_filter_mode', 2)
        self.assertEqual(self.send('маяк'), 'маяк')
        self.send('.mchat', cancelled=True)
        self.assertEqual(self.plugin.get_setting('chat_filter_ids'), '-123456789')
        self.assertEqual(self.send('маяк'), 'комета')
        self.assertEqual(self.send('маяк', peer=77), 'маяк')
        self.send('.mchat', cancelled=True)
        self.assertEqual(self.plugin.get_setting('chat_filter_ids'), '')
        self.send('.murin', cancelled=True)
        self.assertFalse(self.plugin.get_setting('enabled'))

    def open_translation(self):
        self.send('.madd маяк=комета', cancelled=True)
        (token, label, _), = self.bridge.menu(1)
        self.assertEqual(label, 'На муринский')
        self.bridge.menu(1, token, account=0, peer_id=str(GROUP), message_id='7', text='Маяк')
        (owner, task, _), = self.host.pending
        self.bridge.runtime.run_scheduled(owner, task)
        (owner, dialog, options), = self.host.alerts
        self.assertEqual(owner, self.owner)
        self.assertEqual(options['message'], 'Комета')
        self.assertEqual(options['positive'], 'Скопировать')
        self.assertEqual(options['negative'], 'Закрыть')
        self.assertFalse(self.copies)
        return dialog

    def test_message_menu_copies_only_on_confirmation(self):
        dialog = self.open_translation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.copies, [(self.owner, 'Комета')])
        self.assertFalse(self.host.sent)

    def test_close_does_not_copy(self):
        dialog = self.open_translation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -2)
        self.assertFalse(self.copies)

    def test_changed_account_does_not_copy(self):
        dialog = self.open_translation()
        self.host.account = 1
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertFalse(self.copies)


class RPCommandsTest(AndroidPluginTest):
    owner = 'roleplay_plugin'
    digest = '2b292c65fc9ebf96c5c2dd9477ca498c24c64104fa94cb60cd27698cf7f6c828'
    template = '{user} приветствует {target}'

    def install_modules(self):
        java = harness.install('java', 'Java')
        java.util = harness.install('java.util', 'JavaUtil')
        harness.install('org.telegram.tgnet', 'TelegramTgnet')
        harness.install('markdown_utils', 'MarkdownUtils')
        self.host.send_formatted = self.send_formatted

    def send_formatted(self, peer, topic, text, entities):
        self.host.sent.append((self.host.owner, peer, topic, text, json.loads(entities)))
        return True

    def event(self, text, *, incoming=False, peer=GROUP, reply=False, cancelled=False):
        people = {'self': {'id': '42', 'first_name': 'Аня'}}
        if incoming:
            people['sender'] = {'id': '99', 'first_name': 'Макс'}
        if reply:
            people.update(reply={'id': '123', 'first_name': 'Кот'}, reply_id='17')
        event = 'message_incoming' if incoming else 'send_message_hook'
        result = self.bridge.dispatch(event, account=0, peer_id=str(peer), text=text,
                                      message_id='25', topic_root_id='19', participants=people)
        self.assertEqual(result['cancelled'], cancelled, self.host.logs)
        self.assertEqual(result['peer_id'], str(peer))
        return result

    def add(self):
        self.event('.rpadd привет ' + self.template, cancelled=True)
        self.assertEqual(json.loads(self.plugin.get_setting('rp_commands')), {'привет': self.template})
        (notice,) = self.host.sent
        self.host.sent.clear()
        return notice

    def test_edit_list_delete(self):
        notice = self.add()
        self.assertEqual(notice[:4], (self.owner, GROUP, 19, '✅ Триггер привет добавлен.'))
        self.assertEqual([e['type'] for e in notice[4]], ['bold', 'code', 'bold'])
        self.event('.rplist', cancelled=True)
        self.event('.rpdel привет', cancelled=True)
        self.assertEqual([item[3] for item in self.host.sent], [
            'Триггеры:\n• привет', '🗑️ Триггер привет удалён.'])
        self.assertEqual(self.event('.привет')['text'], '.привет')

    def test_reply_takes_precedence_and_preserves_user_links(self):
        self.add()
        self.plugin.set_setting('emoji_enabled', True)
        self.plugin.set_setting('emoji_list', '🦊')
        result = self.event('.привет аргумент', reply=True)
        self.assertEqual(result['text'], '🦊 Аня приветствует Кот')
        self.assertEqual(result['entities'], [
            {'type': 'mention', 'offset': 3, 'length': 3, 'user_id': '42'},
            {'type': 'mention', 'offset': 20, 'length': 3, 'user_id': '123'}])
        self.assertFalse(self.host.sent)

    def test_name_arguments_and_default_target(self):
        self.add()
        self.event('.rpname Лис', cancelled=True)
        self.assertEqual(self.event('.привет всех')['text'], 'Лис приветствует всех')
        self.event('.rpname remove', cancelled=True)
        self.assertEqual(self.event('.привет')['text'], 'Аня приветствует себя')

    def test_plain_commands_and_allowed_chats(self):
        self.add()
        self.assertEqual(self.event('привет')['text'], 'привет')
        self.change_setting('Триггеры без точки', True)
        self.change_setting('Включить ограничение по чатам', True)
        self.change_setting('ID разрешённых чатов', '789, -123456789')
        self.assertEqual(self.event('привет')['text'], 'Аня приветствует себя')
        self.assertEqual(self.event('привет', peer=77)['text'], 'привет')
        self.assertFalse(self.host.sent)

    def process_incoming(self, text):
        self.event(text, incoming=True, reply=True)
        (owner, task, _), = self.host.pending
        self.host.pending.clear()
        self.bridge.runtime.run_scheduled(owner, task)

    def test_incoming_access_and_reply_in_original_topic(self):
        self.add()
        self.event('.привет', incoming=True)
        self.event('.rpname Чужой', incoming=True)
        self.assertFalse(self.host.pending)
        self.assertEqual(json.loads(self.plugin.get_setting('rp_names')), {})
        self.assertFalse(self.host.sent)
        self.assertIs(self.change_setting('Только мои RP-команды', False), True)
        self.process_incoming('.rpdel привет')
        self.process_incoming('.rpadd другой тест')
        self.assertFalse(self.host.sent)
        self.assertEqual(json.loads(self.plugin.get_setting('rp_commands')), {'привет': self.template})
        self.process_incoming('.привет')
        (reply,) = self.host.sent
        self.assertEqual(reply[:4], (self.owner, GROUP, 19, 'Макс приветствует Кот'))
        self.assertEqual([e['user_id'] for e in reply[4]], ['99', '123'])

    def test_no_queued_reply_after_account_change(self):
        self.add()
        self.plugin.set_setting('owner_only', False)
        self.event('.привет', incoming=True)
        (owner, task, _), = self.host.pending
        self.host.account = 1
        self.bridge.runtime.run_scheduled(owner, task)
        self.assertFalse(self.host.sent)


class ParanoiaTest(AndroidPluginTest):
    owner = 'paranoia'
    digest = 'af21ce4d6f6be039040a2445afaeecdf6c8a7ba61a7264dbaf95949c70529f2e'
    command = '.неизвестная команда 🎲'

    def install_modules(self):
        # The runtime harness already installs all modules used by Paranoia.
        pass

    def send(self, text, peer=77, topic=0, cancelled=False, reply_id=0):
        self.host.peer, self.host.topic = peer, topic
        people = {'self': {'id': '42'}}
        if reply_id:
            people.update(reply={'id': '99', 'first_name': 'Ира'}, reply_id=str(reply_id))
        sent = self.host.sent.copy()
        result = self.bridge.dispatch('send_message_hook', account=0, peer_id=str(peer),
                                      topic_root_id=str(topic), text=text, participants=people)
        self.assertEqual(result['cancelled'], cancelled, self.host.logs)
        self.assertEqual(result['peer_id'], str(peer))
        self.assertEqual(result['text'], text)
        self.assertEqual(self.host.sent, sent)

    def show_pending_confirmation(self):
        # Do not run delayed tasks, in particular Paranoia's 100 ms reset.
        immediate = [task for task in self.host.pending if task[2] == 0]
        self.assertEqual(len(immediate), 1, self.host.pending)
        owner, task, delay = immediate[0]
        self.host.pending.remove((owner, task, delay))
        sent = self.host.sent.copy()
        self.bridge.runtime.run_scheduled(owner, task)
        (owner, dialog, options), = self.host.alerts
        self.host.alerts.clear()
        self.assertEqual(owner, self.owner)
        self.assertEqual(options['title'], 'Paranoia')
        self.assertEqual(options['positive'], 'Да')
        self.assertEqual(options['negative'], 'Отмена')
        self.assertEqual(self.host.sent, sent)
        return dialog

    def open_confirmation(self, peer=77, topic=0, reply_id=0):
        self.send(self.command, peer, topic, cancelled=True, reply_id=reply_id)
        return self.show_pending_confirmation()

    def test_plain_text_passes_through(self):
        for text in ('Обычное сообщение.', 'Пример .команды', '...', '.  '):
            self.send(text)
        self.assertFalse(self.host.pending)
        self.assertFalse(self.host.alerts)

    def test_confirm_unknown_command_once(self):
        dialog = self.open_confirmation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, 77, self.command)])

    def test_cancel_discards_command(self):
        dialog = self.open_confirmation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -2)
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertFalse(self.host.sent)
        next_dialog = self.open_confirmation()
        self.assertNotEqual(next_dialog, dialog)
        self.bridge.runtime.finish_alert(self.owner, next_dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, 77, self.command)])

    def test_second_command_before_dialog_does_not_replace_first(self):
        self.send(self.command, cancelled=True)
        self.send('.вторая', cancelled=True)
        dialog = self.show_pending_confirmation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, 77, self.command)])

    def test_close_without_choice_allows_new_command(self):
        dialog = self.open_confirmation()
        self.bridge.runtime.finish_alert(self.owner, dialog, -4)
        self.assertFalse(self.host.sent)
        self.send('.другая', GROUP, 19, cancelled=True)
        next_dialog = self.show_pending_confirmation()
        self.bridge.runtime.finish_alert(self.owner, next_dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, GROUP, 19, '.другая')])

    def test_second_command_during_dialog_does_not_replace_first(self):
        dialog = self.open_confirmation(GROUP, 19)
        self.send('.вторая', GROUP, 20, cancelled=True)
        self.assertFalse(self.host.alerts)
        self.assertFalse(self.host.pending)
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, GROUP, 19, self.command)])

    def test_new_confirmation_before_resend_timer_expires(self):
        dialog = self.open_confirmation(GROUP, 19)
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        first = (self.owner, GROUP, 19, self.command)
        self.assertEqual(self.host.sent, [first])
        self.send('.вторая', GROUP, 20, cancelled=True)
        next_dialog = self.show_pending_confirmation()
        self.assertNotEqual(next_dialog, dialog)
        self.bridge.runtime.finish_alert(self.owner, next_dialog, -1)
        self.assertEqual(self.host.sent, [first, (self.owner, GROUP, 20, '.вторая')])

    def test_close_while_previous_resend_timer_is_pending(self):
        first = self.open_confirmation()
        self.bridge.runtime.finish_alert(self.owner, first, -1)
        second = self.open_confirmation(GROUP, 19)
        self.bridge.runtime.finish_alert(self.owner, second, -4)
        self.send('.третья', GROUP, 20, cancelled=True)
        third = self.show_pending_confirmation()
        self.bridge.runtime.finish_alert(self.owner, third, -1)
        self.assertEqual(self.host.sent, [(self.owner, 77, self.command),
                                          (self.owner, GROUP, 20, '.третья')])

    def test_resend_preserves_explicit_reply_in_topic(self):
        def send_formatted(peer, topic, text, entities_json, reply_id):
            self.host.sent.append((self.host.owner, peer, topic, text,
                                   json.loads(entities_json), reply_id))
            return True

        self.host.send_formatted = send_formatted
        dialog = self.open_confirmation(GROUP, 19, reply_id=37)
        self.host.topic = 20
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, GROUP, 19, self.command, [], 37)], self.host.logs)

    def test_changed_account_does_not_send(self):
        dialog = self.open_confirmation(GROUP, 19)
        self.host.account = 1
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertFalse(self.host.sent)

    def test_resend_to_original_group(self):
        dialog = self.open_confirmation(GROUP)
        self.host.peer = 77
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, GROUP, self.command)])

    def test_resend_to_original_topic(self):
        dialog = self.open_confirmation(GROUP, 19)
        self.host.topic = 20
        self.bridge.runtime.finish_alert(self.owner, dialog, -1)
        self.assertEqual(self.host.sent, [(self.owner, GROUP, 19, self.command)])


if __name__ == '__main__':
    if SANDBOXED:
        source = FIXTURE.read_bytes()
        cases = {case.digest: case for case in (MurinTest, RPCommandsTest, ParanoiaTest)}
        case = cases.get(hashlib.sha256(source).hexdigest())
        if case is None:
            sys.exit('Expected original RPCommands 1.4, Murin Language 2.0 or Paranoia 1.2.0 file')
        unittest.main(defaultTest=case.__name__)
    elif sys.argv[1:] and all(path.endswith('.plugin') for path in sys.argv[1:]):
        for path in sys.argv[1:]:
            sandbox(path)
    else:
        unittest.main()
