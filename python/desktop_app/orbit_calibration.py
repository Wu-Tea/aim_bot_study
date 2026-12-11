import json
import math
import os
import subprocess
import time
import uuid


ERRORS = {
    'orbit_cancelled': '已停止标定。',
    'orbit_device': '未能发送虚拟 DS4 报告，请检查虚拟手柄驱动。',
    'orbit_focus': '请在倒计时内切回游戏，并保持游戏在前台。',
    'orbit_fullscreen': '请让游戏画面铺满所在显示器，再重新测量。',
    'orbit_display': '无法读取游戏所在的显示器。',
    'orbit_timeout': '未识别到两个周期一致的完整转圈。请确认镜头在转动，面向有明显纹理的静止场景，并核对当前视野角。',
    'orbit_range': '测得速度低于标定范围，请核对视野角和纵横转速比。',
}


class OrbitCalibration:
    def __init__(self, executable, options):
        mode, axis = options.get('mode'), options.get('axis')
        fov, ratio = options.get('fov'), options.get('ratio')
        if (mode not in ('hip', 'ads') or axis not in ('horizontal', 'vertical')
                or any(type(v) not in (int, float) or not math.isfinite(v) for v in (fov, ratio))
                or not 0 < fov < 180 or ratio <= 0):
            raise ValueError('视野角需大于 0 且小于 180 度，纵横转速比须大于零。')
        self.id = uuid.uuid4().hex
        self.started = time.monotonic()
        self.proc = subprocess.Popen(
            [str(executable), '--measure-orbit', mode, axis, str(fov), str(ratio)], cwd=executable.parent,
            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            env={**os.environ, 'GAMEPAD_INPUT_LOG': '0'}, creationflags=subprocess.CREATE_NO_WINDOW)

    def status(self):
        if self.proc.poll() is None:
            if time.monotonic() - self.started > 45:
                raise ValueError(ERRORS['orbit_timeout'])
            return {'running': True}
        output = self.proc.stdout.read()
        if self.proc.returncode:
            detail = self.proc.stderr.read().decode('utf-8', errors='replace').strip()
            key = detail.split()[-1] if detail else ''
            raise ValueError(ERRORS.get(key, '标定失败，请检查屏幕采集和虚拟手柄。' + detail))
        result = json.loads(output)
        if any(not math.isfinite(result[k]) or result[k] <= 0 for k in ('seconds', 'horizontal', 'vertical')):
            raise ValueError('原生标定结果无效，请重新测量。')
        return {'running': False, 'result': result}

    def close(self):
        self.proc.stdin.close()
        try:
            self.proc.wait(timeout=1)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.proc.stdout.close()
        self.proc.stderr.close()
