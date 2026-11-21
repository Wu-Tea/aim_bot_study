import ctypes
import io
import json
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest.mock import patch

from desktop_app import hidhide
from desktop_app.runtime import kernel, process_identity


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


class ProtectionTests(unittest.TestCase):
    def test_driver_ownership_and_verified_input(self):
        pads = [dict(id='physical', path='pad'), dict(id='virtual', path='ds4')]
        group = {'devices': [dict(symbolicLink=p['path'].upper(), present=True, gamingDevice=True,
                                  deviceInstancePath=p['id']) for p in pads]}
        self.assertEqual(hidhide.match_device(pads, [group], '', lambda x: x == 'physical'), ('physical', ['physical']))
        self.assertIsNone(hidhide.match_device(pads, [group], 'virtual', lambda x: x == 'physical'))
        self.assertIsNone(hidhide.match_device(pads, [group], '', lambda x: True))
        with tempfile.TemporaryDirectory() as td:
            exe = Path(td) / 'cod_native_runtime.exe'
            journal = Path(td) / 'journal.json'
            for driver in (FakeDriver(), FakeDriver(True, apps=('dsx.exe',), hidden=('other',)),
                           FakeDriver(True, apps=(str(exe).casefold(),), hidden=('pad',))):
                initial = driver.state()
                lease = hidhide.Lease(driver, journal)
                lease.allow(exe)
                lease.hide(['PAD'])
                self.assertTrue(driver.cloak and 'pad' in driver.state()[3])
                driver.apps.add('another.exe')
                if journal.exists():
                    hidhide.Lease(driver, journal).recover()
                self.assertEqual(driver.state(), (initial[0], initial[1], initial[2] | {'another.exe'}, initial[3]))
            driver = FakeDriver(False, hidden=('dsx-pad',))
            lease = hidhide.Lease(driver, journal)
            with self.assertRaises(ValueError):
                lease.hide(['pad'])
            self.assertEqual(driver.commands, [])
            with self.assertRaises(ValueError):
                hidhide.Lease(FakeDriver(inverse=True), journal).allow(exe)
            driver = FakeDriver()
            lease = hidhide.Lease(driver, journal)
            lease.allow(exe)
            lease.hide(['pad'])
            driver.hidden.add('new-dsx-rule')
            lease.restore()
            self.assertTrue(driver.cloak)
            self.assertEqual(driver.hidden, {'new-dsx-rule'})

    def test_wait_for_delivery_and_restore_on_child_exit(self):
        # Real Windows process and event handles; all driver operations stay in memory.
        with tempfile.TemporaryDirectory() as td, subprocess.Popen(
                [sys.executable, '-c', 'input()'], stdin=subprocess.PIPE, text=True,
                creationflags=subprocess.CREATE_NO_WINDOW) as child:
            folder = Path(td)
            driver = FakeDriver()
            published = queue.Queue()
            actual_hide = threading.Event()
            original_run = driver.run
            def run(*args):
                result = original_run(*args)
                if '--dev-hide' in args:
                    actual_hide.set()
                return result
            driver.run = run
            record = json.dumps([child.pid, process_identity(child.pid)]) + '\n'
            try:
                with (patch.object(hidhide, 'Driver', return_value=driver),
                      patch.object(hidhide, 'journal_path', return_value=folder / 'lease.json'),
                      patch.object(hidhide.subprocess, 'check_output', return_value=b'[]'),
                      patch.object(hidhide, 'match_device', return_value=('pad', ['HID-PAD'])),
                      patch.object(sys, 'stdin', io.StringIO(record)),
                      patch('builtins.print', side_effect=lambda msg, **kw: published.put(json.loads(msg)))):
                    worker = threading.Thread(target=hidhide.guard, args=(folder / 'runtime.exe', '', folder))
                    worker.start()
                    try:
                        ready = published.get(timeout=5)
                        self.assertFalse(driver.cloak)
                        kernel.OpenEventW.restype = ctypes.c_void_p
                        event = kernel.OpenEventW(2, False, ready['event'])
                        self.assertTrue(event)
                        try:
                            self.assertTrue(kernel.SetEvent(event))
                        finally:
                            kernel.CloseHandle(event)
                        self.assertTrue(actual_hide.wait(timeout=3))
                    finally:
                        child.communicate('\n', timeout=5)
                        worker.join(timeout=5)
                    self.assertFalse(worker.is_alive())
                self.assertEqual(driver.state(), (False, False, set(), set()))
                self.assertFalse((folder / 'lease.json').exists())
            finally:
                if child.poll() is None:
                    child.communicate('\n', timeout=5)
