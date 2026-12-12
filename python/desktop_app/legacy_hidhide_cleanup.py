"""One-time rollback of HidHide changes recorded by retired desktop releases."""
import json
import os
from pathlib import Path
import subprocess
import time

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


def cleanup_record(driver, path):
    """Caller owns the old cross-release mutex. Only the additions lists confer ownership."""
    from .runtime import process_identity
    record = json.loads(path.read_text(encoding='utf-8'))
    if not isinstance(record, dict) or not isinstance(record.get('members', {}), dict):
        raise ValueError('旧版 HidHide 恢复记录无效。')
    owners = [record, *record.get('members', {}).values()]
    for owner in owners:
        if not isinstance(owner, dict):
            raise ValueError('旧版 HidHide 进程记录无效。')
        if 'pid' in owner:
            if type(owner['pid']) is not int or not isinstance(owner.get('identity'), dict):
                raise ValueError('旧版 HidHide 进程记录无效。')
            if process_identity(owner['pid']) == owner['identity']:
                raise ValueError('请退出旧版助手后重新打开新版，以清理旧版留下的 HidHide 规则。')

    devices = record.get('devices', [])
    apps = record.get('apps', [])
    legacy_app = [record['app']] if record.get('app') else []
    for items in (devices, apps, legacy_app, record.get('before_cloak', [])):
        if not isinstance(items, list) or not all(isinstance(v, str) and v and not v.startswith('-') for v in items):
            raise ValueError('旧版 HidHide 恢复记录无效。')
    cloak, inverse, allowed, hidden = driver.state()
    remove_devices = {v.casefold(): v for v in devices if v.casefold() in hidden}
    remove_apps = {v.casefold(): v for v in apps + legacy_app if v.casefold() in allowed}
    args = []
    for device in remove_devices.values():
        args.extend(('--dev-unhide', device))
    disable = (cloak and not inverse and 'before_cloak' in record and
               hidden - remove_devices.keys() == set(record['before_cloak']))
    if disable:
        args.append('--cloak-off')
    for app in remove_apps.values():
        args.extend(('--app-unreg', app))
    if args:
        driver.run(*args)
        current_cloak, _, allowed, hidden = driver.state()
        if (disable and current_cloak) or hidden.intersection(remove_devices) or allowed.intersection(remove_apps):
            raise ValueError('旧版 HidHide 规则尚未清理完成。')
    path.unlink()


def cleanup_if_needed():
    path = Path(os.environ['LOCALAPPDATA']) / 'AimLabGamepadAssistant/hidhide-session.json'
    if not path.is_file():
        return ''
    from .runtime import launch_lock
    try:
        with launch_lock(path, wait_ms=1500):
            if path.is_file():
                cli = cli_path()
                if not cli:
                    raise ValueError('仍有旧版恢复记录，但无法找到 HidHideCLI。')
                cleanup_record(Driver(cli), path)
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        return f'旧版 HidHide 清理尚未完成：{error}'
    return ''
