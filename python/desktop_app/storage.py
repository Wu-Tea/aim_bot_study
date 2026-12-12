"""Local file commits shared by the desktop repositories."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import tempfile


def desktop_dir(root, *, mouse=False):
    base = Path(root) / 'runs/desktop'
    return base / 'mouse' if mouse else base


@contextmanager
def write_lock(root, *, mouse=False):
    """Serialize the final check and commit across desktop instances, never the native validator."""
    import msvcrt
    folder = desktop_dir(root, mouse=mouse)
    folder.mkdir(parents=True, exist_ok=True)
    with (folder / '.storage.lock').open('a+b') as lock:
        lock.seek(0)
        try:
            msvcrt.locking(lock.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError as exc:
            raise ValueError('其他窗口正在保存文件，请稍后重试。') from exc
        try:
            yield
        finally:
            msvcrt.locking(lock.fileno(), msvcrt.LK_UNLCK, 1)


def json_bytes(data):
    return json.dumps(data, ensure_ascii=False, indent=2, allow_nan=False).encode('utf-8')


def decode_json(raw):
    def reject_constant(value):
        raise ValueError(f'JSON 中存在无效数值 {value}。')

    def unique_keys(items):
        data = {}
        for key, value in items:
            if key in data:
                raise ValueError(f'JSON 中的字段「{key}」重复。')
            data[key] = value
        return data

    try:
        return json.loads(raw.decode('utf-8-sig'), parse_constant=reject_constant,
                          object_pairs_hook=unique_keys)
    except RecursionError:
        raise ValueError('JSON 文件嵌套过深。') from None


def read_optional(path):
    try:
        return path.read_bytes()
    except FileNotFoundError:
        return None


@contextmanager
def staged_file(folder, raw, suffix='.tmp'):
    folder.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix='.candidate-', suffix=suffix, dir=folder)
    candidate = Path(name)
    try:
        with os.fdopen(fd, 'wb') as stream:
            stream.write(raw)
            stream.flush()
            os.fsync(stream.fileno())
        yield candidate
    finally:
        candidate.unlink(missing_ok=True)


def atomic_write(path, raw):
    with staged_file(path.parent, raw) as candidate:
        os.replace(candidate, path)
