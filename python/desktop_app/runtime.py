from __future__ import annotations

import ctypes
from contextlib import contextmanager
from ctypes import wintypes as w
from datetime import datetime, timezone
import json
import hashlib
import os
from pathlib import Path
import subprocess
import threading
import tempfile
import tomllib
import uuid
import time

from .settings import effective, lookup
from .fields import COMMON_FIELDS, GAME_FIELDS, field_value, validate_fields
from .long_capture import attach_capture

CREATE_NO_WINDOW = 0x08000000
kernel = ctypes.WinDLL('kernel32', use_last_error=True)
kernel.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
kernel.OpenProcess.restype = w.HANDLE
kernel.CloseHandle.argtypes = [w.HANDLE]
kernel.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, ctypes.POINTER(w.DWORD)]
kernel.GetProcessTimes.argtypes = [w.HANDLE] + [ctypes.POINTER(w.FILETIME)] * 4
kernel.GetExitCodeProcess.argtypes = [w.HANDLE, ctypes.POINTER(w.DWORD)]
kernel.OpenEventW.argtypes = [w.DWORD, w.BOOL, w.LPCWSTR]
kernel.OpenEventW.restype = w.HANDLE
kernel.SetEvent.argtypes = [w.HANDLE]
kernel.CreateMutexW.argtypes = [ctypes.c_void_p, w.BOOL, w.LPCWSTR]
kernel.CreateMutexW.restype = w.HANDLE
kernel.WaitForSingleObject.argtypes = [w.HANDLE, w.DWORD]
kernel.ReleaseMutex.argtypes = [w.HANDLE]


@contextmanager
def launch_lock(root, wait_ms=0):
    name = 'Local\\cod_native_launch_' + hashlib.sha256(os.path.normcase(str(root)).encode()).hexdigest()[:16]
    handle = kernel.CreateMutexW(None, False, name)
    if not handle:
        raise OSError('无法创建启动锁')
    acquired = kernel.WaitForSingleObject(handle, wait_ms) in (0, 128)
    try:
        if not acquired:
            raise ValueError('另一个入口正在处理启动，请等待它完成。')
        yield
    finally:
        if acquired:
            kernel.ReleaseMutex(handle)
        kernel.CloseHandle(handle)


def process_identity(pid):
    handle = kernel.OpenProcess(0x1000, False, int(pid))
    if not handle:
        return None
    try:
        exit_code = w.DWORD()
        if not kernel.GetExitCodeProcess(handle, ctypes.byref(exit_code)) or exit_code.value != 259:
            return None
        size = w.DWORD(32768)
        path = ctypes.create_unicode_buffer(size.value)
        times = [w.FILETIME() for _ in range(4)]
        if not kernel.QueryFullProcessImageNameW(handle, 0, path, ctypes.byref(size)):
            return None
        if not kernel.GetProcessTimes(handle, *[ctypes.byref(value) for value in times]):
            return None
        return {'path': os.path.normcase(os.path.abspath(path.value)),
                'created': (times[0].dwHighDateTime << 32) | times[0].dwLowDateTime}
    finally:
        kernel.CloseHandle(handle)


class ProcessEntry(ctypes.Structure):
    _fields_ = [('dwSize', w.DWORD), ('cntUsage', w.DWORD), ('th32ProcessID', w.DWORD),
                ('th32DefaultHeapID', ctypes.c_size_t), ('th32ModuleID', w.DWORD),
                ('cntThreads', w.DWORD), ('th32ParentProcessID', w.DWORD),
                ('pcPriClassBase', w.LONG), ('dwFlags', w.DWORD), ('szExeFile', w.WCHAR * 260)]


def matching_processes(executable):
    kernel.CreateToolhelp32Snapshot.argtypes = [w.DWORD, w.DWORD]
    kernel.CreateToolhelp32Snapshot.restype = w.HANDLE
    kernel.Process32FirstW.argtypes = [w.HANDLE, ctypes.POINTER(ProcessEntry)]
    kernel.Process32NextW.argtypes = [w.HANDLE, ctypes.POINTER(ProcessEntry)]
    snapshot = kernel.CreateToolhelp32Snapshot(2, 0)
    if snapshot == ctypes.c_void_p(-1).value:
        raise OSError('无法枚举运行程序')
    result = []
    try:
        entry = ProcessEntry()
        entry.dwSize = ctypes.sizeof(entry)
        more = kernel.Process32FirstW(snapshot, ctypes.byref(entry))
        while more:
            if entry.szExeFile.lower() == executable.name.lower():
                identity = process_identity(entry.th32ProcessID)
                if identity and identity['path'] == os.path.normcase(str(executable)):
                    result.append(entry.th32ProcessID)
            more = kernel.Process32NextW(snapshot, ctypes.byref(entry))
    finally:
        kernel.CloseHandle(snapshot)
    return result


def tail(path, size=65536):
    try:
        with Path(path).open('rb') as stream:
            stream.seek(0, 2)
            stream.seek(max(0, stream.tell() - size))
            return stream.read().decode('utf-8', errors='replace')
    except OSError:
        return ''


def startup_output(path):
    # Readiness is established at startup and must survive a growing log.
    try:
        with Path(path).open('rb') as stream:
            return stream.read(65536).decode('utf-8', errors='replace')
    except OSError:
        return ''


class RuntimeManager:
    def __init__(self, root):
        self.root = Path(root).resolve()
        self.executable = self.root / 'native/build/Release/cod_native_runtime.exe'
        self.state_path = self.root / 'runs/runtime/background/native_runtime_state.json'
        self.lock = threading.Lock()
        self.child = None
        self.launch_record = None
        self._next_process_scan = 0
        self.stopping_pid = None
        self._model_inspection = None
        self._model_inspection_lock = threading.Lock()

    def validate(self, config_path, games):
        document = tomllib.loads(Path(config_path).read_text(encoding='utf-8-sig'))
        validate_fields(document, games)
        for game in games:
            result = subprocess.run([str(self.executable), '--config', str(config_path), '--game', game,
                                     '--dump-effective-config'], cwd=self.root,
                                    capture_output=True, creationflags=CREATE_NO_WINDOW, timeout=30)
            error = result.stderr.decode('utf-8', errors='replace').strip()
            if result.returncode or 'unknown config key:' in error:
                raise ValueError(f'{game} 配置校验失败：\n{error or result.stdout.decode("utf-8", errors="replace")}')

    def input_devices(self):
        """Native enumeration only; no config, model, controller output or log files."""
        if not self.executable.is_file():
            raise ValueError('请先构建原生程序，再刷新手柄列表。')
        result = subprocess.run([str(self.executable), '--list-input-devices'], cwd=self.executable.parent,
                                capture_output=True, creationflags=CREATE_NO_WINDOW, timeout=10)
        if result.returncode:
            raise ValueError('无法识别手柄：' + result.stderr.decode('utf-8', errors='replace').strip())
        devices = json.loads(result.stdout.decode('utf-8'))
        if not isinstance(devices, list) or any(not isinstance(d, dict) or not isinstance(d.get('id'), str) or
            not d['id'] or not isinstance(d.get('name'), str) or not d['name'] for d in devices):
            raise ValueError('原生手柄列表格式无效。')
        if len({d['id'] for d in devices}) != len(devices):
            raise ValueError('原生手柄标识重复，无法确定选择。')
        return devices

    def ads_geometry_policy(self):
        """Read the production geometry policy, without starting a runtime."""
        if not self.executable.is_file():
            raise ValueError('请先构建原生程序，再查看触发范围。')
        result = subprocess.run([str(self.executable), '--describe-ads-geometry'], cwd=self.executable.parent,
            capture_output=True, creationflags=CREATE_NO_WINDOW, timeout=10)
        if result.returncode:
            raise ValueError('原生程序尚未提供范围预览，请构建更新版本。')
        from .ads_geometry import validate_policy
        return validate_policy(json.loads(result.stdout.decode('utf-8')))

    def inspect_defaults(self, game, config_text=None):
        """Use the native loader for absent fields, including profile defaults."""
        if not self.executable.is_file():
            return {}
        config_path = self.root / 'config.toml'
        candidate = None
        try:
            if config_text is not None:
                handle, filename = tempfile.mkstemp(prefix='.inspect-config-', suffix='.toml', dir=self.root)
                candidate = Path(filename)
                with os.fdopen(handle, 'w', encoding='utf-8', newline='\n') as stream:
                    stream.write(config_text)
                config_path = candidate
            result = subprocess.run([str(self.executable), '--config', str(config_path),
                                     '--game', game, '--dump-effective-config'], cwd=self.root,
                                    capture_output=True, creationflags=CREATE_NO_WINDOW, timeout=30)
        finally:
            if candidate is not None:
                candidate.unlink(missing_ok=True)
        if result.returncode:
            raise ValueError('无法读取原生配置：' + result.stderr.decode('utf-8', errors='replace').strip())
        lines = result.stdout.decode('utf-8').splitlines()
        if not lines or lines[-1] != '# effective-config complete':
            raise ValueError('原生配置读回不完整，已停止读取；请确认已构建新版原生程序。')
        fields = {field[0]: field for field in GAME_FIELDS + COMMON_FIELDS}
        values = {}
        for line in lines[:-1]:
            setting, separator, _source = line.rpartition(' source=')
            path, equals, raw = setting.partition('=')
            if not separator or not equals or path not in fields:
                continue
            field = fields[path]
            value = raw == '1' if field[2] is bool else field_value(field, raw)
            values[path] = value
        return values

    def begin_orbit(self, options):
        from .orbit_calibration import OrbitCalibration
        return OrbitCalibration(self.executable, options)

    def active(self, *, scan_now=False):
        paths = [self.state_path] + [self.state_path.parent / game / self.state_path.name for game in ('apex', 'bo3')]
        for path in paths:
            try:
                record = json.loads(path.read_text(encoding='utf-8-sig'))
                identity = process_identity(record['process_id'])
                if not identity or identity['path'] != os.path.normcase(str(self.executable)):
                    continue
                if record.get('process_created') and record['process_created'] != identity['created']:
                    continue
                record.setdefault('game', path.parent.name if path != self.state_path else 'default')
                record.setdefault('stdout_path', str(path.parent / 'native_runtime.stdout.log'))
                record.setdefault('stderr_path', str(path.parent / 'native_runtime.stderr.log'))
                return record
            except (OSError, ValueError, KeyError, TypeError):
                continue
        if self.launch_record:
            record = self.launch_record
            if process_identity(record['process_id']) == dict(
                    path=os.path.normcase(str(self.executable)), created=record['process_created']):
                return record.copy()
            self.launch_record = None
        if scan_now or time.monotonic() >= self._next_process_scan:
            self._next_process_scan = time.monotonic() + 1
            for pid in matching_processes(self.executable):
                # Probes, device enumeration and the controller share an exe.
                # Only the resident controller publishes this PID-specific event.
                handle = kernel.OpenEventW(0x100000, False, f'Local\\cod_native_runtime_stop_{pid}')
                if not handle:
                    continue
                try:
                    identity = process_identity(pid)
                    if identity and identity['path'] == os.path.normcase(str(self.executable)):
                        self.launch_record = dict(process_id=pid, process_created=identity['created'],
                            game='未知配置', recovered=True)
                        return self.launch_record.copy()
                finally:
                    kernel.CloseHandle(handle)
        return None

    def inspect_model(self, path):
        # Shape is derived from these two files. Reuse it only while both file
        # identities are unchanged; the runtime still loads the engine on start.
        model = (self.root / path).resolve()
        def identity(file):
            stat = file.stat()
            return (str(file), stat.st_dev, stat.st_ino, stat.st_size,
                    stat.st_mtime_ns, stat.st_ctime_ns)
        with self._model_inspection_lock:
            if not model.is_file():
                raise ValueError('识别模型文件不存在：' + str(model))
            key = (identity(model), identity(self.executable))
            if self._model_inspection and self._model_inspection[0] == key:
                return dict(self._model_inspection[1])
            shape = self._read_model_shape(model)
            if key != (identity(model), identity(self.executable)):
                raise ValueError('模型或原生程序在读取期间发生变化，请重新选择模型。')
            self._model_inspection = (key, dict(shape))
            return shape

    def _read_model_shape(self, path):
        model = (self.root / path).resolve()
        if not model.is_file():
            raise ValueError('识别模型文件不存在：' + str(model))
        result = subprocess.run([str(self.executable), '--inspect-engine', str(model)],
                                cwd=self.root, capture_output=True,
                                creationflags=CREATE_NO_WINDOW, timeout=45)
        if result.returncode:
            raise ValueError('模型读取失败：' + result.stderr.decode('utf-8', errors='replace').strip())
        try:
            shape = json.loads(result.stdout.decode('utf-8'))
            if not isinstance(shape,dict) or any(type(shape.get(k)) is not int or not 32 <= shape[k] <= 8192
                for k in ('input_width','input_height')):
                raise ValueError('模型输入尺寸不在支持范围内')
        except (ValueError,UnicodeError) as error:
            raise ValueError('模型尺寸读取失败：' + str(error)) from error
        return shape

    def start(self, game, document, config_path=None, profile_id=None):
        with self.lock, launch_lock(self.root):
            active = self.active(scan_now=True)
            if active:
                raise ValueError(f'当前正在运行 {active["game"]}，请先停止配置，或选择「切换运行配置」。')
            validate_fields(document, [game])
            settings = effective(document, game)
            vision_enabled = lookup(settings, 'runtime.vision.enabled', True)
            model_path = lookup(settings, 'runtime.vision.model_path', '')
            model = self.root / model_path
            if not self.executable.is_file():
                raise ValueError('运行程序不存在，请先完成 Native 构建。')
            if vision_enabled and not model.is_file():
                raise ValueError(f'模型文件不存在：{model}')
            if vision_enabled and os.environ.get('FUSION_FORCE_OFF', '').lower() in ('1', 'true', 'on'):
                raise ValueError('FUSION_FORCE_OFF 环境设置禁止启动当前显示通道。')
            session = datetime.now().strftime('%Y%m%d-%H%M%S') + '-' + uuid.uuid4().hex[:6]
            logs = self.root / 'runs/desktop/sessions' / session
            logs.mkdir(parents=True)
            stdout = logs / 'runtime.stdout.log'
            stderr = logs / 'runtime.stderr.log'
            env = os.environ.copy()
            env['GAMEPAD_INPUT_LOG'] = '1'
            env['FUSION_SESSION'] = env.get('FUSION_SESSION', '').strip() or 'dev'
            env['FUSION_ENABLED'] = '1' if vision_enabled else '0'
            env['FUSION_SHOW_ALL_DETECTIONS'] = '0'
            config_path = Path(config_path or self.root / 'config.toml').resolve()
            capture_folder = attach_capture(self.root, session, config_path, env) if vision_enabled else None
            arguments = [str(self.executable), '--config', str(config_path), '--game', game]
            with stdout.open('wb') as out, stderr.open('wb') as err:
                self.child = subprocess.Popen(arguments, cwd=self.root, env=env, stdout=out, stderr=err,
                                              creationflags=CREATE_NO_WINDOW)
                identity = process_identity(self.child.pid)
            if not identity:
                self.child.wait(timeout=1)
                raise ValueError(tail(stderr) or '程序启动后立即退出，请查看日志。')
            from .curve_binding import runtime_curve_binding
            record = {'process_id': self.child.pid, 'process_created': identity['created'], 'game': game,
                      'model_path': model_path, 'vision_enabled': vision_enabled,
                      'curve_binding': runtime_curve_binding(document, game),
                      'executable_path': str(self.executable), 'config_path': str(config_path), 'profile_id': profile_id,
                      'stdout_path': str(stdout), 'stderr_path': str(stderr),
                      'fusion_session': env['FUSION_SESSION'], 'fusion_channel_enabled': vision_enabled,
                      'started_at_utc': datetime.now(timezone.utc).isoformat()}
            self.launch_record = record.copy()
            if capture_folder:
                record['capture_directory'] = str(capture_folder)
            try:
                self.state_path.parent.mkdir(parents=True, exist_ok=True)
                temporary = self.state_path.with_suffix('.tmp')
                payload = json.dumps(record, ensure_ascii=False, indent=2)
                temporary.write_text(payload, encoding='utf-8')
                temporary.replace(self.state_path)
                if capture_folder:
                    (capture_folder / 'runtime.json').write_text(payload, encoding='utf-8')
            except OSError as error:
                record['state_warning'] = f'程序已启动，运行记录写入失败：{error}'
            self.launch_record = record.copy()
            self.stopping_pid = None
            return record

    def stop(self):
        with self.lock:
            record = self.active(scan_now=True)
            if not record:
                return
            name = f'Local\\cod_native_runtime_stop_{record["process_id"]}'
            event = kernel.OpenEventW(2, False, name)
            if not event:
                raise ValueError('该运行实例不支持正常退出信号，请从原启动入口停止后更新程序。')
            try:
                if not kernel.SetEvent(event):
                    raise OSError('发送退出请求失败')
            finally:
                kernel.CloseHandle(event)
            self.stopping_pid = record['process_id']

    def reload_config(self):
        from .control import reload_config
        with self.lock, launch_lock(self.root):
            record = self.active()
            if not record:
                raise ValueError('配置未运行，设置会在下次启动配置时生效。')
            document = tomllib.loads(Path(record.get('config_path', self.root / 'config.toml')).read_text(encoding='utf-8-sig'))
            validate_fields(document, [record['game']])
            return reload_config(record)

    def control_status(self):
        from .control import control_state
        record = self.active()
        if not record:
            return None

        # Reload acknowledgement and channel failure are different states.
        # The UI must expose recovery instead of silently displaying blanks.
        return control_state(record)

    def frame_rates(self,record):
        from .frame_rates import read_frame_rates
        return read_frame_rates(record)

    def fusion_state(self):
        path = self.root / 'runs/fusion_canvas/background/fusion_canvas_state.json'
        try:
            record = json.loads(path.read_text(encoding='utf-8-sig'))
            identity = process_identity(record['process_id'])
            expected = self.root / 'native/build/Release/fusion_canvas.exe'
            if identity and identity['path'] == os.path.normcase(str(expected)) and (
                not record.get('process_created') or record['process_created'] == identity['created']):
                return record
        except (OSError, ValueError, KeyError, TypeError):
            pass
        return None

    def set_fusion(self, enabled):
        record = self.fusion_state()
        if enabled and record:
            return record
        if not enabled and not record:
            return None
        if enabled:
            active = self.active()
            if not active:
                raise ValueError('请选择「AI 瞄准辅助」并启动配置，再打开识别调试窗口。')
            if not active.get('vision_enabled', True):
                raise ValueError('当前模式为「仅手柄转译」。请选择「AI 瞄准辅助」并重启配置，再打开识别调试窗口。')
            deadline = time.monotonic() + 25
            while not self.status().get('initialized'):
                if not self.active() or time.monotonic() >= deadline:
                    raise ValueError('原生程序尚未准备好，识别调试窗口未启动。')
                time.sleep(.05)
            # Start-Process descendants can inherit pipe handles on Windows.
            # Waiting for pipe EOF would wait for the canvas lifetime, even
            # after the launcher exits. Files give this invocation ownership
            # of launcher completion without tying it to the display process.
            logs = self.root / 'runs/fusion_canvas/background'
            logs.mkdir(parents=True, exist_ok=True)
            with (logs / 'gui-launch.stdout.log').open('wb') as out, (logs / 'gui-launch.stderr.log').open('wb') as err:
                result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                    str(self.root / 'scripts/launch/gamepad_fusion_background_start.ps1'), '-AttachOnly'], cwd=self.root,
                    stdout=out, stderr=err, stdin=subprocess.DEVNULL,
                    creationflags=CREATE_NO_WINDOW, timeout=50)
            if result.returncode:
                log = tail(self.root / 'runs/fusion_canvas/background/launcher.log')
                raise ValueError('识别调试窗口启动失败：\n' + (log.splitlines()[-1] if log else tail(logs / 'gui-launch.stderr.log')))
            record = self.fusion_state()
            if not record:
                raise ValueError('未能读取识别调试窗口状态。')
            identity = process_identity(record['process_id'])
            record['process_created'] = identity['created']
            path = self.root / 'runs/fusion_canvas/background/fusion_canvas_state.json'
            path.write_text(json.dumps(record, ensure_ascii=False, indent=2), encoding='utf-8')
            return record
        # Close the owned canvas through its window lifecycle; the native
        # controller process is unaffected by this display switch.
        user32 = ctypes.WinDLL('user32', use_last_error=True)
        callback_type = ctypes.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
        user32.GetWindowThreadProcessId.argtypes = [w.HWND, ctypes.POINTER(w.DWORD)]
        user32.PostMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
        windows = []
        def collect(window, _):
            pid = w.DWORD()
            user32.GetWindowThreadProcessId(window, ctypes.byref(pid))
            if pid.value == record['process_id']:
                windows.append(window)
            return True
        callback = callback_type(collect)
        user32.EnumWindows.argtypes = [callback_type, w.LPARAM]
        user32.EnumWindows(callback, 0)
        if not windows:
            raise ValueError('识别调试窗口尚未就绪，无法正常关闭。')
        for window in windows:
            user32.PostMessageW(window, 0x0010, 0, 0)
        deadline = time.monotonic() + 5
        while self.fusion_state():
            if time.monotonic() >= deadline:
                raise ValueError('识别调试窗口尚未退出，请查看显示日志。')
            time.sleep(.05)
        return None

    def status(self):
        active = self.active()
        if not active:
            try:
                last = json.loads(self.state_path.read_text(encoding='utf-8-sig'))
                error = tail(last.get('stderr_path', ''))
                exit_code = self.child.poll() if self.child and self.child.pid == last['process_id'] else None
                started = 'initialized; entering controller loop' in startup_output(last.get('stdout_path', ''))
                if '[NativeRuntime][Error]' in error or exit_code not in (None, 0) or not started:
                    return {'phase': 'failed', 'record': None, 'last_record': last,
                            'error': error or f'程序在初始化完成前退出，退出码：{exit_code if exit_code is not None else "未知"}。'}
            except (OSError, ValueError, KeyError):
                pass
            if self.child:
                self.child.poll()
            return {'phase': 'stopped', 'record': None}
        if active.get('recovered'):
            phase = 'stopping' if self.stopping_pid == active['process_id'] else 'recovered'
            return {'phase': phase, 'record': active}
        output, error = tail(active['stdout_path']), tail(active['stderr_path'])
        startup = startup_output(active['stdout_path'])
        initialized = 'initialized; entering controller loop' in startup
        device = ''
        for line in startup.splitlines():
            if 'physical input backend=SDL' in line and 'name="' in line:
                device = line.split('name="', 1)[1].rsplit('"', 1)[0]
        connected = bool(device) or ('| connected' in startup)
        phase = 'stopping' if self.stopping_pid == active['process_id'] else (
            'running' if initialized and connected else 'waiting_device' if initialized else 'starting')
        return {'phase': phase, 'record': active, 'device': device or ('XInput 手柄' if connected else '未检测到手柄'),
                'virtual_connected': 'virtual DualShock 4 gamepad is online' in startup,
                'initialized': initialized, 'error': error, 'output': output}
