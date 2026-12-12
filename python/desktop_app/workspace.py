"""JSON owns saved profiles; runtime TOML is a disposable, generated snapshot."""
from copy import deepcopy
from dataclasses import dataclass
from datetime import datetime, timezone
import os
from pathlib import Path
import re
import tomllib
import uuid

from .curves import curve_document, decode_points, encode_points, seed_points, curve_runtime_mapping
from .fields import COMMON_FIELDS, GAME_FIELDS, field_value, validate_fields
from .parameter_catalog import configured_value, LEGACY_PATHS
from .settings import effective, literal, lookup
from .storage import decode_json, desktop_dir, json_bytes, read_optional, staged_file, write_lock

FIELDS = [f for f in GAME_FIELDS + COMMON_FIELDS if not f[0].startswith('gamepad.aim_response_curve.') and f[0] not in LEGACY_PATHS and f[0] != 'runtime.profile']
LEGACY_GAME_LABELS = {'default': '通用 / COD', 'apex': 'Apex Legends', 'bo3': 'COD · Black Ops III'}


@dataclass(frozen=True)
class ProfileImport:
    files: dict
    text: str
    choices: list
    profile: dict | None = None


def export_filename(name, suffix):
    stem = re.sub(r'[<>:"/\\|?*\x00-\x1f]', '_', name).strip(' .') or '配置'
    if stem.split('.')[0].upper() in {'CON','PRN','AUX','NUL',*[f'{prefix}{i}' for prefix in ('COM','LPT') for i in range(1,10)]}:
        stem = '_' + stem
    return stem + suffix


def put(document, path, value):
    parts = path.split('.')
    target = document
    for part in parts[:-1]:
        target = target.setdefault(part, {})
    target[parts[-1]] = value


def toml_text(document):
    """Serialize scalar native settings without dropping unexposed fields."""
    lines = []
    def table(data, parts):
        for key in data:
            if not re.fullmatch(r'[a-z0-9_]+', key):
                raise ValueError('配置字段名称无效：' + key)
        scalars = [(k, v) for k, v in data.items() if not isinstance(v, dict)]
        if parts:
            lines.extend(['', '[' + '.'.join(parts) + ']'])
        lines.extend(k + ' = ' + literal(v) for k, v in scalars)
        for key, value in data.items():
            if isinstance(value, dict):
                table(value, parts + [key])
    table(document, [])
    return '\n'.join(lines).lstrip() + '\n'


def projection(profile):
    data = deepcopy(profile['config'])
    put(data, 'runtime.game', profile['game'])
    algorithm = profile['curve']['algorithm']
    put(data, 'gamepad.aim_response_curve.algorithm', algorithm)
    if algorithm == 'custom_lut':
        put(data, 'gamepad.aim_response_curve.custom_points', encode_points(profile['curve']['definition']['points']))
    for key, value in curve_runtime_mapping(profile['curve']['definition']).items():
        put(data, 'gamepad.aim_response_curve.' + key, value)
    validate_fields(data, [profile['game']])
    return data


def snapshot(config, game, project, defaults=None):
    """Resolve inheritance once on explicit import; never inherit while editing."""
    # An explicit import chooses which game's overrides to flatten. A common
    # config may be imported for any supported game; this choice is never made
    # implicitly when opening an existing profile.
    common = deepcopy({key:value for key,value in config.items() if key != 'games'})
    put(common, 'runtime.game', game)
    data = deepcopy(effective(dict(common, games=config.get('games', {})), game))
    put(data, 'runtime.game', game)
    validate_fields(data, [game])
    for field in FIELDS:
        value = configured_value(data, field[0], (defaults or {}).get(field[0], field[3]))
        put(data, field[0], field_value(field, value))
    algorithm = lookup(data, 'gamepad.aim_response_curve.algorithm', (defaults or {}).get('gamepad.aim_response_curve.algorithm', 'linear'))
    if algorithm == 'custom_lut':
        points = decode_points(lookup(data, 'gamepad.aim_response_curve.custom_points', ''))
    else:
        points = seed_points(algorithm, project)
    mapping = lookup(data, 'gamepad.aim_response_curve', {})
    metadata = dict(deadzone=dict(start=mapping.get('input_start', 0), end=mapping.get('input_end', 0)),
                    compensation=dict(start=mapping.get('output_start', 0), end=mapping.get('output_end', 0)))
    data.get('gamepad', {}).pop('aim_response_curve', None)
    return {'config': data, 'curve': {'algorithm': algorithm, 'definition': curve_document('响应曲线', points, metadata)}}


class ProfileRepository:
    def __init__(self, root, curve_source=None, *, mouse=False):
        self.root = Path(root)
        self.mouse = mouse
        self.folder = self.root / ('profiles/mouse/library' if mouse else 'profiles/library')
        self.desktop = desktop_dir(self.root, mouse=mouse)
        self.runtime_folder = self.desktop / 'runtime-profiles'
        self.backups = self.desktop / 'profile-backups'
        self.deleted = self.desktop / 'deleted-profiles'
        self.curve_source = Path(curve_source or root)
        self.errors = []

    def path(self, identifier):
        if not isinstance(identifier, str) or not re.fullmatch(r'p_[a-f0-9]{32}', identifier):
            raise ValueError('配置标识无效。')
        return self.folder / (identifier + '.json')

    def runtime_path(self, profile):
        return self.runtime_folder / self.path(profile['id']).with_suffix('.toml').name

    def legacy_runtime_path(self, profile):
        return self.path(profile['id']).with_suffix('.toml')

    def prepare_runtime(self, profile):
        """Publish a saved profile for explicit start/apply, never on plain Save.

        Old sidecar TOMLs remain untouched. A generated snapshot cannot veto a
        JSON save or become a second editable source of profile data.
        """
        source, expected = self.read(self.path(profile['id']))
        if source != profile:
            raise ValueError('配置已变化，请重新载入后再启动或应用。')
        raw = toml_text(projection(source)).encode('utf-8')
        path = self.runtime_path(profile)
        with write_lock(self.root, mouse=self.mouse):
            if read_optional(self.path(profile['id'])) != expected:
                raise ValueError('配置已被外部修改，请重新载入后再启动或应用。')
            if read_optional(path) != raw:
                with staged_file(self.runtime_folder, raw) as candidate:
                    if read_optional(self.path(profile['id'])) != expected:
                        raise ValueError('配置已被外部修改，请重新载入后再启动或应用。')
                    os.replace(candidate, path)
        return path

    def read(self, path):
        raw = Path(path).read_bytes()
        data = decode_json(raw)
        self.check(data)
        if Path(path).stem != data['id']:
            raise ValueError('配置文件名与标识不一致。')
        return data, raw

    def entries(self):
        return [data for data, _raw in self.read_entries()]

    def read_entries(self, opened=None):
        """Validated documents with the exact bytes used for optimistic writes."""
        entries, self.errors = [], []
        for path in sorted(self.folder.glob('p_*.json')):
            try:
                entries.append(opened if opened and path.stem == opened[0]['id'] else self.read(path))
            except (OSError, ValueError, TypeError, KeyError) as error:
                self.errors.append(f'{path.name}：{error}')
        return sorted(entries,key=lambda entry:(entry[0].get('created_at_utc',''),entry[0]['id']))

    def check(self, data):
        try:
            self._check(data)
        except (KeyError, TypeError, AttributeError, OverflowError, RecursionError) as error:
            raise ValueError('配置内容不完整或字段类型错误。') from error

    def _check(self, data):
        if not isinstance(data, dict) or type(data.get('schema_version')) is not int or data.get('schema_version') != 2:
            raise ValueError('不支持的配置格式。')
        self.path(data.get('id'))
        if 'created_at_utc' in data and not isinstance(data['created_at_utc'],str):
            raise ValueError('配置创建时间格式无效。')
        if not isinstance(data.get('game'), str) or not re.fullmatch(r'[a-z0-9_]+', data['game']):
            raise ValueError('运行配置标识无效。')
        if not isinstance(data.get('name'), str) or not 1 <= len(data['name'].strip()) <= 80:
            raise ValueError('配置名称应为 1～80 个字符。')
        if not isinstance(data.get('config'), dict) or 'games' in data['config']:
            raise ValueError('配置必须是独立快照。')
        for state in (data, data['initial']):
            if not isinstance(state,dict) or not isinstance(state.get('config'),dict) or not isinstance(state.get('curve'),dict):
                raise ValueError('配置快照格式无效。')
            if 'games' in state['config']:raise ValueError('配置快照不能包含游戏继承表。')
            curve = state['curve']
            if curve['algorithm'] not in ('linear', 'cod_dynamic_legacy_lut', 'custom_lut'):
                raise ValueError('曲线类型无效。')
            definition = curve['definition']
            if not isinstance(definition,dict) or type(definition.get('schema_version')) is not int or definition.get('schema_version') not in (1, 2) or definition.get('kind') != 'normalized_stick_response' or definition.get('interpolation') != 'piecewise_linear':
                raise ValueError('曲线格式无效。')
            curve_document(definition['name'], definition['points'], definition)
            if curve['algorithm'] != 'custom_lut' and definition['points'] != seed_points(curve['algorithm'], self.curve_source):
                raise ValueError('预设曲线的点位与原生算法不一致。')
            toml_text(projection(dict(data, config=state['config'], curve=curve)))

    def create(self, name, game='custom', defaults=None, source=None, validate=None):
        if not isinstance(game, str) or not re.fullmatch(r'[a-z0-9_]+', game):
            raise ValueError('运行配置标识无效。')
        base = {'runtime': {'game': game}} if source is None else source
        state = snapshot(base, game, self.curve_source, defaults)
        data = {'schema_version': 2, 'id': 'p_' + uuid.uuid4().hex, 'name': name.strip(),
                'game': game, 'created_at_utc':datetime.now(timezone.utc).isoformat(), **state, 'initial': deepcopy(state)}
        self.save(data, None, validate)
        return data

    def duplicate(self, profile, name, validate=None):
        data = deepcopy(profile)
        data.update(id='p_' + uuid.uuid4().hex, name=name.strip(), created_at_utc=datetime.now(timezone.utc).isoformat(),
                    initial=deepcopy({'config': data['config'], 'curve': data['curve']}))
        self.save(data, None, validate)
        return data

    def save(self, data, expected, validate=None):
        self.check(data)
        path = self.path(data['id'])
        def unchanged():
            if read_optional(path) != expected:
                raise ValueError('配置已被外部修改，请重新载入后再保存。')
        unchanged()
        original = decode_json(expected) if expected is not None else None
        same = original == data
        if validate:
            raw = toml_text(projection(data)).encode('utf-8')
            with staged_file(self.folder, raw, '.toml') as candidate:
                validate(candidate)
            unchanged()
        if same:
            return expected

        raw = json_bytes(data)
        with staged_file(self.folder, raw) as candidate, write_lock(self.root, mouse=self.mouse):
            unchanged()
            if expected is None:
                # On Windows rename refuses a name claimed by another writer.
                candidate.rename(path)
                return raw
            stamp = datetime.now().strftime('%Y%m%d-%H%M%S-%f')
            backup = self.backups / f'{path.stem}-{stamp}.json'
            with staged_file(self.backups, expected) as previous:
                unchanged()
                previous.rename(backup)
                try:
                    unchanged()
                    os.replace(candidate, path)
                except (OSError, ValueError):
                    # A failed commit isn't a version. Only roll back our own
                    # staged copy if the original is still intact.
                    if read_optional(path) == expected and read_optional(backup) == expected:
                        backup.rename(previous)
                    raise
        return raw

    def delete(self, profile, expected):
        """Archive the JSON, any old sidecar and any generated runtime snapshot."""
        with write_lock(self.root, mouse=self.mouse):
            return self._archive(profile, expected)

    def _archive(self, profile, expected):
        path = self.path(profile['id'])
        runtime = self.runtime_path(profile)
        if path.read_bytes() != expected:
            raise ValueError('配置已被外部修改，请重新载入后再删除。')
        archive = self.deleted / (profile['id'] + '-' + uuid.uuid4().hex)
        archive.mkdir(parents=True)
        moved = []
        try:
            for source, destination in ((self.legacy_runtime_path(profile), archive / path.with_suffix('.toml').name),
                                        (runtime, archive / 'runtime' / runtime.name), (path, archive / path.name)):
                if source == path and read_optional(path) != expected:
                    raise ValueError('配置已被外部修改，请重新载入后再删除。')
                if source == path or source.exists():
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    source.rename(destination)
                    moved.append((source, destination))
        except (OSError, ValueError):
            for source, destination in reversed(moved):
                destination.rename(source)
            raise
        return archive

    def history_version(self, profile, stamp):
        if not isinstance(stamp, str) or not re.fullmatch(r'[0-9]{8}-[0-9]{6}-[0-9]{6}', stamp):
            raise ValueError('历史版本标识无效。')
        identifier = self.path(profile['id']).stem
        path = self.backups / f'{identifier}-{stamp}.json'
        if path.is_symlink():
            raise ValueError('历史版本不能是文件链接。')
        try:
            data = decode_json(path.read_bytes())
        except FileNotFoundError:
            raise ValueError('该版本已移走，请重新打开配置历史。') from None
        if not isinstance(data, dict) or data.get('id') != identifier or data.get('game') != profile['game']:
            raise ValueError('历史版本不属于此配置。')
        self.check(data)
        # History restores settings only. Identity, rename and reset baseline belong to the live profile.
        return dict(profile, config=data['config'], curve=data['curve'])

    def history(self, profile, before=None):
        identifier = self.path(profile['id']).stem
        entries, errors = [], []
        previous = self.history_version(profile, before) if before else profile
        for path in sorted(self.backups.glob(f'{identifier}-*.json'), reverse=True):
            stamp = path.stem[len(identifier)+1:]
            if before and stamp >= before:
                continue
            try:
                when = datetime.strptime(stamp, '%Y%m%d-%H%M%S-%f')
                version = self.history_version(profile, stamp)
            except (OSError, ValueError, RecursionError) as error:
                errors.append(f'{path.name}：{error}')
                continue
            if version == previous:
                continue
            if len(entries) == 30:
                return dict(entries=entries, errors=errors, more=True)
            entries.append(dict(stamp=stamp, label=when.strftime('%Y-%m-%d %H:%M:%S.%f')[:-3]))
            previous = version
        return dict(entries=entries, errors=errors, more=False)

    def read_import(self, path):
        """Decode the chosen version once. V1 metadata requires its matching TOML."""
        path = Path(path)
        files = {path: path.read_bytes()}
        if path.suffix.lower() == '.json':
            data = decode_json(files[path])
            if not isinstance(data, dict):
                raise ValueError('配置 JSON 必须是对象。')
            if data.get('kind') == 'normalized_stick_response':
                raise ValueError('这是响应曲线文件，请从曲线库导入。')
            version = data.get('schema_version')
            if type(version) is not int or version not in (1, 2):
                raise ValueError('不支持的配置格式或版本。')
            if version == 2:
                self.check(data)
                return ProfileImport(files, toml_text(projection(data)), [data['game']], data)
            if not all(isinstance(data.get(k), str) and data[k] for k in ('id', 'name', 'game')):
                raise ValueError('旧版配置资料不完整。')
            path = path.with_suffix('.toml')
            try:
                files[path] = path.read_bytes()
            except FileNotFoundError:
                raise ValueError(f'导入旧版配置还需要同目录下的 {path.name}。') from None
        text = files[path].decode('utf-8-sig')
        document = tomllib.loads(text)
        branches = document.get('games', {})
        if not isinstance(branches, dict):
            raise ValueError('配置分支格式无效。')
        games = [lookup(document, 'runtime.game', 'default'), *branches]
        if not all(isinstance(g, str) and re.fullmatch(r'[a-z0-9_]+', g) for g in games):
            raise ValueError('配置分支名称无效。')
        return ProfileImport(files, text, list(dict.fromkeys(games)))

    def import_text(self, path):
        return self.read_import(path).text

    def import_choices(self, path):
        return self.read_import(path).choices

    def import_file(self, path, name, game, defaults=None, validate=None):
        return self.import_snapshot(self.read_import(path), name, game, defaults, validate)

    def import_snapshot(self, source, name, game, defaults=None, validate=None):
        if any(read_optional(path) != raw for path, raw in source.files.items()):
            raise ValueError('导入文件已变化，请重新选择。')
        if source.profile is not None:
            return self.duplicate(source.profile, name, validate)
        return self.create(name, game, defaults, tomllib.loads(source.text), validate)
