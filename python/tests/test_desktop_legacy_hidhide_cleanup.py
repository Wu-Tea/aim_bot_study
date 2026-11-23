import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from desktop_app.legacy_hidhide_cleanup import cleanup_record


class FakeDriver:
    def __init__(self, cloak=False, inverse=False, apps=(), hidden=()):
        self.cloak, self.inverse = cloak, inverse
        self.apps, self.hidden = set(apps), set(hidden)
        self.commands = []

    def state(self):
        return self.cloak, self.inverse, self.apps.copy(), {device.casefold() for device in self.hidden}

    def run(self, *args):
        if args == ('--dev-gaming',):
            return '[]'
        commands = iter(args)
        for cmd in commands:
            self.commands.append(cmd)
            if cmd == '--app-reg':
                self.apps.add(next(commands).casefold())
            elif cmd == '--app-unreg':
                self.apps.remove(next(commands).casefold())
            elif cmd == '--dev-hide':
                self.hidden.add(next(commands))
            elif cmd == '--dev-unhide':
                self.hidden.discard(next(commands))
            elif cmd in ('--cloak-on', '--cloak-off'):
                self.cloak = cmd == '--cloak-on'
            else:
                raise AssertionError(cmd)


class CleanupTests(unittest.TestCase):
    def test_only_recorded_additions_are_restored(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'journal.json'
            for record, expected in [
                    ({'app':'added.exe','devices':['Edge'],'before_cloak':[]}, False),
                    ({'apps':['added.exe'],'devices':['Edge'],'before_cloak':[], 'members':{}}, True)]:
                manual = {'other'} if expected else set()
                driver = FakeDriver(True, apps={'manual.exe','added.exe'}, hidden={'Edge'} | manual)
                path.write_text(json.dumps(record), encoding='utf8')
                cleanup_record(driver,path)
                self.assertEqual(driver.state(), (expected, False, {'manual.exe'}, manual))
                self.assertFalse(path.exists())
            record = {'members':{'watcher':{'pid':123,'identity':{'created':12},'devices':['ManualPad']}},
                      'devices':[], 'apps':[]}
            driver = FakeDriver(True, apps={'manual.exe'}, hidden={'ManualPad'})
            path.write_text(json.dumps(record), encoding='utf8')
            with patch('desktop_app.runtime.process_identity',return_value={'created':12}):
                with self.assertRaises(ValueError):
                    cleanup_record(driver,path)
            self.assertTrue(path.exists())
            with patch('desktop_app.runtime.process_identity',return_value=None):
                cleanup_record(driver,path)
            self.assertEqual(driver.commands, [])
