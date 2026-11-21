"""Session-scoped HidHide configuration for the desktop gamepad launcher."""
from contextlib import contextmanager
import ctypes
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid

HIDDEN_WINDOW = 0x08000000


def cli_path():
    programs = os.environ.get('ProgramW6432') or os.environ.get('ProgramFiles')
    if programs:
        cli = Path(programs) / 'Nefarius Software Solutions/HidHide/x64/HidHideCLI.exe'
        if cli.is_file():
            return cli
    return None


class Driver:
    def __init__(self, cli):
        self.cli = cli

    def run(self, *args):
        # Overlapping CLI processes can be denied while opening the filter driver,
        # before HidHide processes any commands. Another client may be enumerating.
        deadline = time.monotonic() + 1.0
        while True:
            result = subprocess.run([self.cli, *args], capture_output=True, stdin=subprocess.DEVNULL,
                                    timeout=8, creationflags=HIDDEN_WINDOW)
            if not (b'0x0005' in result.stderr and b'FilterDriverProxy.cpp' in result.stderr
                    and b'::Device:' in result.stderr and time.monotonic() < deadline):
                break
            time.sleep(0.05)
        if result.returncode or result.stderr.strip():
            raise ValueError('无法访问 HidHide，请检查驱动服务和配置权限。')
        try:
            return result.stdout.decode('utf-8-sig')
        except UnicodeDecodeError:
            return result.stdout.decode('mbcs')

    def state(self):
        lines = self.run('--cloak-state', '--inv-state', '--app-list', '--dev-list').splitlines()
        if not ({'--cloak-on', '--cloak-off'} & set(lines) and {'--inv-on', '--inv-off'} & set(lines)):
            raise ValueError('HidHide 未返回有效配置。')
        def values(prefix):
            return {s[len(prefix):].strip().strip('"').casefold() for s in lines if s.startswith(prefix)}
        return '--cloak-on' in lines, '--inv-on' in lines, values('--app-reg '), values('--dev-hide ')


def physical_device(instance):
    """Only accept HID devices on a physical USB/Bluetooth bus, excluding virtual DS4s."""
    cfg = ctypes.WinDLL('cfgmgr32')
    node = w.DWORD()
    if cfg.CM_Locate_DevNodeW(ctypes.byref(node), ctypes.c_wchar_p(instance), 0):
        return False
    bus = False
    for _ in range(32):
        name = ctypes.create_unicode_buffer(512)
        if cfg.CM_Get_Device_IDW(node, name, len(name), 0):
            break
        value = name.value.upper()
        if 'VIGEM' in value or 'VIRTUALPAD' in value:
            return False
        bus |= value.startswith(('USB\\ROOT_HUB', 'BTHENUM\\', 'BTHLEDEVICE\\'))
        if bus and value.startswith('PCI\\'):
            return True
        parent = w.DWORD()
        if cfg.CM_Get_Parent(ctypes.byref(parent), node, 0):
            break
        node = parent
    return False


def match_device(devices, groups, selected, physical=physical_device):
    matches = []
    for pad in devices:
        if selected and pad['id'] != selected:
            continue
        path = (pad.get('path') or '').casefold()
        for group in groups:
            for dev in group['devices']:
                if (path and dev['present'] and dev['gamingDevice']
                        and path == dev['symbolicLink'].casefold() and physical(dev['deviceInstancePath'])):
                    ids = [dev['deviceInstancePath']]
                    xusb = dev.get('xusbDeviceInstancePath')
                    if xusb and physical(xusb) and xusb.casefold() != ids[0].casefold():
                        ids.append(xusb)
                    matches.append((pad['id'], ids))
    return matches[0] if len(matches) == 1 else None


class Lease:
    """Persist only our additions before applying them, for recovery after an interrupted launch."""
    def __init__(self, driver, journal):
        self.driver = driver
        self.path = journal
        self.owned = {}

    def save(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        tmp = self.path.with_suffix('.tmp')
        tmp.write_text(json.dumps(self.owned), encoding='utf-8')
        tmp.replace(self.path)

    def recover(self):
        if self.path.exists():
            from .runtime import process_identity
            self.owned = json.loads(self.path.read_text(encoding='utf-8'))
            pid = self.owned.get('pid')
            if pid and process_identity(pid) == self.owned.get('identity'):
                self.owned = {}
                raise ValueError('另一个助手会话正在使用防双输入。')
            self.restore()

    def allow(self, exe):
        _, inverse, apps, _ = self.driver.state()
        if inverse:
            raise ValueError('HidHide 已启用反向名单，保留现有规则。')
        if str(exe).casefold() not in apps:
            self.owned['app'] = str(exe)
            self.save()
            self.driver.run('--app-reg', str(exe))
            if str(exe).casefold() not in self.driver.state()[2]:
                raise ValueError('HidHide 未放行当前版本的手柄程序。')

    def hide(self, ids):
        cloak, inverse, _, hidden = self.driver.state()
        desired = {device.casefold() for device in ids}
        if inverse or (not cloak and hidden - desired):
            raise ValueError('启用隐藏会影响其他设备，已保留现有 HidHide 配置。')
        missing = [device for device in ids if device.casefold() not in hidden]
        args = []
        if missing:
            self.owned['devices'] = missing
            for device in missing:
                args.extend(('--dev-hide', device))
        if not cloak:
            self.owned['before_cloak'] = sorted(hidden)
            args.append('--cloak-on')
        if args:
            self.save()
            self.driver.run(*args)
        cloak, inverse, _, hidden = self.driver.state()
        if not cloak or inverse or not desired <= hidden:
            raise ValueError('HidHide 未确认设备隐藏状态。')

    def restore(self, *, keep_access=False):
        if not self.owned:
            return
        cloak, _, apps, hidden = self.driver.state()
        args = []
        devices = self.owned.get('devices', [])
        added = {device.casefold() for device in devices}
        for device in devices:
            if device.casefold() in hidden:
                # HidHide needs the spelling originally passed to --dev-hide.
                args.extend(('--dev-unhide', device))
        disable = cloak and 'before_cloak' in self.owned and hidden - added == set(self.owned['before_cloak'])
        if disable:
            args.append('--cloak-off')
        app = '' if keep_access else self.owned.get('app', '')
        if app.casefold() in apps:
            args.extend(('--app-unreg', app))
        if args:
            self.driver.run(*args)
            cloak, _, apps, hidden = self.driver.state()
            if added & hidden or (disable and cloak) or app.casefold() in apps:
                raise ValueError('HidHide 设置尚未恢复，下次启动时将重试。')
        if keep_access:
            self.owned.pop('devices', None)
            self.owned.pop('before_cloak', None)
            self.save()
        else:
            self.path.unlink(missing_ok=True)
            self.owned = {}


def journal_path():
    return Path(os.environ['LOCALAPPDATA']) / 'AimLabGamepadAssistant/hidhide-session.json'


@contextmanager
def enumeration_access(exe, enabled):
    cli = cli_path() if enabled and exe.is_file() else None
    if cli:
        driver = Driver(cli)
        try:
            cloak, inverse, apps, hidden = driver.state()
        except (OSError, subprocess.SubprocessError, ValueError):
            yield
            return
        if cloak and not inverse and hidden and str(exe).casefold() not in apps:
            with access(exe, driver):
                yield
            return
    yield


@contextmanager
def access(exe, driver):
    from .runtime import launch_lock
    journal = journal_path()
    with launch_lock(journal, wait_ms=2000):
        lease = Lease(driver, journal)
        lease.recover()
        try:
            lease.allow(exe)
            yield lease
        finally:
            lease.restore()


def status_file(folder, message):
    path = folder / 'input-protection.txt'
    temp = path.with_suffix('.tmp')
    temp.write_text(message, encoding='utf-8')
    temp.replace(path)


def guard(exe, selected, folder):
    from .runtime import kernel, process_identity
    announced = False
    event = None
    try:
        driver = Driver(cli_path())
        with access(exe, driver) as lease:
            raw = subprocess.check_output([exe, '--list-input-devices'], cwd=exe.parent,
                                          stdin=subprocess.DEVNULL, creationflags=HIDDEN_WINDOW, timeout=10)
            match = match_device(json.loads(raw), json.loads(driver.run('--dev-gaming')), selected)
            note = '防双输入未生效：请连接并选定可识别的实体手柄，再启动助手。'
            event_name = ''
            if match:
                event_name = 'Local\\AimLabPadReady-' + uuid.uuid4().hex
                kernel.CreateEventW.argtypes = [w.LPVOID, w.BOOL, w.BOOL, w.LPCWSTR]
                kernel.CreateEventW.restype = w.HANDLE
                event = kernel.CreateEventW(None, True, False, event_name)
                if not event:
                    raise ctypes.WinError(ctypes.get_last_error())
                note = '等待实体输入和虚拟手柄首次交付，再启用防双输入。'
            print(json.dumps({'id': match[0] if match else '', 'message': note, 'event': event_name}), flush=True)
            announced = True
            record = sys.stdin.readline()
            if not record or (not lease.owned and not match):
                return
            pid, identity = json.loads(record)
            handle = kernel.OpenProcess(0x100000 | 0x1000, False, pid)
            if handle:
                try:
                    if identity and process_identity(pid) == identity:
                        lease.owned.update(pid=pid, identity=identity)
                        lease.save()
                        if event:
                            kernel.WaitForMultipleObjects.argtypes = [w.DWORD, ctypes.POINTER(w.HANDLE), w.BOOL, w.DWORD]
                            handles = (w.HANDLE * 2)(handle, event)
                            result = kernel.WaitForMultipleObjects(2, handles, False, 0xffffffff)
                            if result == 0:
                                return
                            if result != 1:
                                raise ctypes.WinError(ctypes.get_last_error())
                            try:
                                lease.hide(match[1])
                                status_file(folder, '防双输入已开启')
                            except (OSError, ValueError, subprocess.SubprocessError) as error:
                                # The running reader may need our app entry for an existing DSX rule.
                                status_file(folder, '防双输入未生效：' + str(error))
                                lease.restore(keep_access=True)
                        kernel.WaitForSingleObject(handle, 0xffffffff)
                finally:
                    kernel.CloseHandle(handle)
    except Exception as error:
        if announced:
            status_file(folder, '防双输入设置失败：' + str(error))
            print(str(error), file=sys.stderr)
            return
        print(json.dumps({'id': '', 'message': '防双输入未生效：' + str(error)}), flush=True)
    finally:
        if event:
            kernel.CloseHandle(event)


@contextmanager
def prepare(exe, selected, enabled, env, errors):
    note = {'id': '', 'message': ''}
    if not enabled or not cli_path():
        if enabled:
            note['message'] = '未安装 HidHide，防双输入未生效。'
        yield note, None
        return
    python = Path(sys.executable).with_name('python.exe')
    helper_env = dict(env, PYTHONPATH=str(Path(__file__).resolve().parents[1])
                      + os.pathsep + env.get('PYTHONPATH', ''))
    helper = subprocess.Popen([str(python), '-m', 'desktop_app.hidhide', str(exe), selected, str(Path(errors.name).parent)],
                              stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=errors,
                              env=helper_env, creationflags=HIDDEN_WINDOW)
    try:
        line = helper.stdout.readline()
        if line:
            note = json.loads(line)
        else:
            note['message'] = '防双输入服务未启动，请查看运行日志。'
        def bind(pid, identity):
            try:
                helper.stdin.write(json.dumps([pid, identity]).encode('ascii') + b'\n')
                helper.stdin.flush()
            except BrokenPipeError:
                pass  # The helper already reported a configuration error and released its lease.
        yield note, bind
    finally:
        try:
            helper.stdin.close()
        except BrokenPipeError:
            pass
        helper.stdout.close()


if __name__ == '__main__':
    guard(Path(sys.argv[1]), sys.argv[2], Path(sys.argv[3]))
