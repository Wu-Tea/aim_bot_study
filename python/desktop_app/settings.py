from __future__ import annotations

from copy import deepcopy
from datetime import datetime
import json
import math
import os
from pathlib import Path
import re
import tempfile
import tomllib
import uuid

from .storage import atomic_write, decode_json, desktop_dir, json_bytes, read_optional, write_lock


UI_THEMES = ('frosted', 'mottled', 'gradient', 'custom', *(f'texture-{n:02d}' for n in range(1, 21)))
UI_SURFACES = ('auto', 'pure', 'frost', 'silk', 'brushed', 'weave', 'dots')
UI_GLASS_STYLES = ('liquid', 'airy', 'frosted')
DEFAULT_UI_THEME = 'frosted'


def validate_custom_theme(options):
    if not isinstance(options, dict):
        raise ValueError('自定义主题格式无效。')
    colors = {}
    for key in ('color1', 'color2', 'color3'):
        color = options.get(key, '#8C729D' if key == 'color3' else None)
        if not isinstance(color, str) or not re.fullmatch(r'#?[0-9a-fA-F]{6}', color):
            raise ValueError('主题颜色须为六位 HEX。')
        colors[key] = '#' + color.lstrip('#').upper()
    frosted = options.get('frosted')
    transparency, highlight = options.get('transparency'), options.get('highlight')
    if type(frosted) is not bool:
        raise ValueError('磨砂须为开关值。')
    if type(transparency) not in (int, float) or not 0 <= transparency <= 40:
        raise ValueError('材质透明度须在 0% 到 40% 之间。')
    if type(highlight) not in (int, float) or not 0 <= highlight <= 100:
        raise ValueError('高光须在 0% 到 100% 之间。')
    pattern, seed = options.get('pattern', 'mottled'), options.get('seed', 1261)
    if pattern not in ('linear', 'mottled', 'multi'):
        raise ValueError('请选择可用的背景样式。')
    if type(seed) is not int or not 0 <= seed <= 0xffffffff:
        raise ValueError('色块分布值无效。')
    surface = options.get('surface', 'auto')
    if surface not in UI_SURFACES:
        raise ValueError('请选择可用的背景材质。')
    glass = options.get('glass', 'liquid')
    if glass not in UI_GLASS_STYLES:
        raise ValueError('请选择可用的界面质感。')
    translucency = options.get('translucency', 45)
    if type(translucency) not in (int, float) or not 0 <= translucency <= 100:
        raise ValueError('界面通透度须在 0% 到 100% 之间。')
    result = dict(**colors, frosted=frosted, transparency=transparency, highlight=highlight, pattern=pattern, seed=seed)
    if surface != 'auto':
        result['surface'] = surface
    if glass != 'liquid':
        result['glass'] = glass
    if translucency != 45:
        result['translucency'] = translucency
    return result


def ui_theme_preferences(data):
    theme = data.get('theme')
    custom = data.get('custom_theme')
    if custom is not None:
        try:
            custom = validate_custom_theme(custom)
        except ValueError:
            custom = None
    if theme not in UI_THEMES or (theme == 'custom' and custom is None):
        theme = DEFAULT_UI_THEME
    return {'theme': theme, 'custom_theme': custom}


class UiPreferences:
    """Desktop preferences are independent of native runtime configuration."""
    def __init__(self, root, *, mouse=False):
        self.root = Path(root)
        self.mouse = mouse
        self.path = desktop_dir(root, mouse=mouse) / 'ui.json'

    def read(self):
        try:
            data = decode_json(self.path.read_bytes())
            return data if isinstance(data, dict) else {}
        except (OSError, ValueError):
            return {}

    def _for_update(self):
        raw = read_optional(self.path)
        if raw is None:
            return {}
        try:
            data = decode_json(raw)
            if isinstance(data, dict):
                return data
        except ValueError:
            pass
        # Preserve damaged preferences before replacing them with usable defaults.
        atomic_write(self.path.parent / 'damaged' / f'ui-{uuid.uuid4().hex}.json', raw)
        return {}

    def save_game(self, game):
        with write_lock(self.root, mouse=self.mouse):
            data = self._for_update()
            if data.get('game') != game:
                self.write(dict(data, game=game))

    def write(self, data):
        atomic_write(self.path, json_bytes(data))

    def save_profile(self, identifier, game):
        with write_lock(self.root, mouse=self.mouse):
            data = self._for_update()
            if data.get('profile_id') != identifier or data.get('game') != game:
                self.write(dict(data, profile_id=identifier, game=game))

    def save_theme(self, theme, *, custom_theme=...):
        if theme not in UI_THEMES:
            raise ValueError('请选择可用的主题。')
        with write_lock(self.root, mouse=self.mouse):
            data = self._for_update()
            updated = {**data, 'theme': theme}
            if custom_theme is None:
                updated.pop('custom_theme', None)
            elif custom_theme is not ...:
                updated['custom_theme'] = validate_custom_theme(custom_theme)
            appearance = ui_theme_preferences(updated)
            if appearance['theme'] != theme:
                raise ValueError('请先保存自定义主题。')
            if updated != data:
                self.write(updated)
            return appearance


def merge(base, overrides):
    result = deepcopy(base)
    for key, value in overrides.items():
        result[key] = merge(result.get(key, {}), value) if isinstance(value, dict) else value
    return result


def effective(document, game):
    common = {key: value for key, value in document.items() if key != 'games'}
    declared = lookup(common, 'runtime.game', 'default')
    if not document.get('games') and declared != 'default' and game != declared:
        raise ValueError(f'独立配置属于 {declared}，不能按 {game} 使用。')
    if game != 'default' and game not in document.get('games', {}) and lookup(common, 'runtime.game') != game:
        raise ValueError(f'游戏配置不存在：{game}')
    return merge(common, document.get('games', {}).get(game, {}))


def lookup(document, path, default=None):
    value = document
    for part in path.split('.'):
        if not isinstance(value, dict) or part not in value:
            return default
        value = value[part]
    return value


def literal(value):
    if isinstance(value, bool):
        return 'true' if value else 'false'
    if isinstance(value, (int, float)):
        if not math.isfinite(value):
            raise ValueError('数值必须有限')
        return str(value)
    if isinstance(value, str):
        return json.dumps(value, ensure_ascii=False)
    raise ValueError('此字段只接受文本、数字或开关')


def comment(line):
    quote = None
    escaped = False
    for index, char in enumerate(line):
        if escaped:
            escaped = False
        elif quote == '"' and char == '\\':
            escaped = True
        elif quote:
            if char == quote:
                quote = None
        elif char in ('"', "'"):
            quote = char
        elif char == '#':
            return line[index:].rstrip('\r\n')
    return ''


def update_text(text, updates):
    """Edit keys without rewriting unrelated data. None restores inheritance."""
    tomllib.loads(text)
    lines = text.splitlines(keepends=True)
    for path, value in updates.items():
        section, key = path.rsplit('.', 1)
        if not re.fullmatch(r'[a-z0-9_.]+', path):
            raise ValueError(f'配置字段无效：{path}')
        begin = end = None
        for index, line in enumerate(lines):
            header = re.match(r'^\s*\[([^\]]+)\]\s*(?:#.*)?$', line.strip())
            if header:
                if begin is not None:
                    end = index
                    break
                if header[1] == section:
                    begin = index + 1
        if begin is None:
            if value is None:
                continue
            if lines and not lines[-1].endswith('\n'):
                lines[-1] += '\n'
            lines.extend([f'\n[{section}]\n', f'{key} = {literal(value)}\n'])
            continue
        end = end if end is not None else len(lines)
        for index in range(begin, end):
            if re.match(r'^\s*' + re.escape(key) + r'\s*=', lines[index]):
                suffix = comment(lines[index])
                if value is None:
                    lines[index] = suffix + '\n' if suffix else ''
                    break
                lines[index] = f'{key} = {literal(value)}' + (f' {suffix}' if suffix else '') + '\n'
                break
        else:
            if value is not None:
                lines.insert(begin, f'{key} = {literal(value)}\n')
    result = ''.join(lines)
    tomllib.loads(result)
    return result


class ConfigStore:
    def __init__(self, root, path=None):
        self.root = Path(root)
        self.path = Path(path) if path is not None else self.root / 'config.toml'

    def read(self):
        raw = self.path.read_bytes()
        text = raw.decode('utf-8-sig')
        return text, tomllib.loads(text), raw

    def save(self, text, expected_content, validate=None):
        tomllib.loads(text)
        if self.read()[2] != expected_content:
            raise ValueError('配置已被其他程序修改，请重新载入后再保存。')
        handle, filename = tempfile.mkstemp(prefix='.config-', suffix='.toml', dir=self.path.parent)
        candidate = Path(filename)
        try:
            with os.fdopen(handle, 'w', encoding='utf-8', newline='\n') as stream:
                stream.write(text)
                stream.flush()
                os.fsync(stream.fileno())
            if validate:
                validate(candidate)
            with write_lock(self.root):
                if self.read()[2] != expected_content:
                    raise ValueError('校验期间配置发生变化，请重新载入。')
                if text == expected_content.decode('utf-8-sig'):
                    return
                backup = self.root / 'runs/desktop/config-backups'
                name = datetime.now().strftime('%Y%m%d-%H%M%S') + '-' + uuid.uuid4().hex[:8] + '.toml'
                atomic_write(backup / name, expected_content)
                os.replace(candidate, self.path)
        finally:
            candidate.unlink(missing_ok=True)

    def migrate_games(self):
        text, data, digest = self.read()
        updates = {}
        if 'apex' not in data.get('games', {}):
            updates.update({
                'games.apex.runtime.vision.model_path': 'models/archive/apex/specialist-20260914/apex_480x384.engine',
                'games.apex.gamepad.aim_response_curve.algorithm': 'linear',
                'games.apex.gamepad.recoil.hipfire_multiplier': .5,
            })
        if 'bo3' not in data.get('games', {}):
            legacy_path = self.root / 'config.bo3.toml'
            legacy = tomllib.loads(legacy_path.read_text(encoding='utf-8-sig')) if legacy_path.exists() else {
                'gamepad': {'output_transfer': {'enabled': True, 'axial': False, 'deadzone': .16, 'game_exponent': 1.0},
                            'aim_response_curve': {'algorithm': 'linear'}}}
            def flatten(table, prefix):
                for key, value in table.items():
                    if isinstance(value, dict):
                        flatten(value, prefix + '.' + key)
                    else:
                        updates[prefix + '.' + key] = value
            flatten(legacy, 'games.bo3')
        if updates:
            self.save(update_text(text, updates), digest)
        return bool(updates)
