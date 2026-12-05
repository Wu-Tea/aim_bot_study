"""Local, stateful canvas simulation. The worker accepts elapsed time, cruise speed and cruise mode."""
import json
import math
from pathlib import Path
from queue import Empty, Queue
import subprocess
import tempfile
import threading
import uuid


def number(value, low, high):
    if type(value) not in (int, float) or not math.isfinite(value) or not low <= value <= high:
        raise ValueError('画布试算输入超出范围。')
    return value


class CanvasPreview:
    def __init__(self, executable, config, scene):
        coords = [number(v, -100000, 100000) for v in (*scene['target'], *scene['crosshair'])]
        size = [number(v, .001, 100000) for v in scene['size']]
        if len(scene['target']) != 2 or len(scene['crosshair']) != 2 or len(size) != 2:
            raise ValueError('画布坐标无效。')
        if scene['direction'] not in (-1, 1) or scene['mode'] not in ('acquire', 'follow'):
            raise ValueError('画布状态无效。')
        if not executable.is_file():
            raise ValueError('缺少原生场景试算程序，请重新构建桌面版本。')
        self.id = uuid.uuid4().hex
        self.lines = Queue()
        with tempfile.TemporaryDirectory(prefix='canvas-preview-') as folder:
            path = Path(folder) / 'draft.toml'
            path.write_text(config, encoding='utf-8')
            self.proc = subprocess.Popen([str(executable), str(path)], cwd=executable.parent,
                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                creationflags=subprocess.CREATE_NO_WINDOW, text=True, encoding='utf-8', errors='replace')
            self.reader = threading.Thread(target=self._read, daemon=True)
            self.reader.start()
            try:
                self.hz = self._exchange([*coords, *size, scene['direction'], int(scene['mode'] == 'follow')])
                number(self.hz, .8, 800)
            except Exception:
                self.close()
                raise

    def _read(self):
        try:
            for line in self.proc.stdout:
                self.lines.put(line)
        finally:
            self.lines.put(None)

    def _exchange(self, values):
        self.proc.stdin.write(' '.join(map(str, values)) + '\n')
        self.proc.stdin.flush()
        try:
            line = self.lines.get(timeout=3)
        except Empty as error:
            raise ValueError('原生画布试算超时，请重试。') from error
        if line is None:
            raise ValueError('原生画布试算已退出。')
        try:
            return json.loads(line)
        except ValueError as error:
            raise ValueError('原生画布试算失败：' + line.strip()[:500]) from error

    def advance(self, elapsed, speed, cruise='horizontal'):
        if cruise not in ('horizontal', 'random'):
            raise ValueError('画布巡航模式无效。')
        x, y, cx, cy, sx, sy, direction, mode, ticks, rx, ry, ax, ay = self._exchange(
            [number(elapsed, 1e-9, .25), number(speed, 0, 400), int(cruise == 'random')])
        return dict(target=[x, y], crosshair=[cx, cy], stick=[sx, sy], response=[rx, ry],
                    assist=[ax, ay], direction=direction, mode=mode, ticks=ticks, hz=self.hz)

    def close(self):
        try:
            self.proc.stdin.close()
        except OSError:
            pass
        try:
            self.proc.wait(timeout=.5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait()
        self.reader.join()
        self.proc.stdout.close()
