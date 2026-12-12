"""Desktop bridge: UI drafts are proposals; repository/native validation owns writes."""
from copy import deepcopy
import math
from pathlib import Path
import threading
import time
import tomllib
import uuid

from .workspace import FIELDS, ProfileRepository, projection, snapshot, toml_text, put, export_filename
from .fields import field_presentation, field_value, CHOICE_LABELS, SEQUENCE_KEYS
from .parameter_catalog import configured_value
from .settings import UiPreferences, lookup, ui_theme_preferences
from .curves import CurveLibrary, curve_document, read_curve, seed_points, compose_curves, validate_source, decode_points
from .long_capture import capture_status, set_capture_enabled
from .curve_binding import runtime_curve_binding
from .profile_application import AppliedConfiguration, flat_settings
from .storage import atomic_write, json_bytes, read_optional

# The preview contract owns both validation and the browser's invalidation keys.
# Adding a geometry input requires adding it here; unrelated fields stay local.
GEOMETRY_PATHS = (
    'runtime.vision.capture_width', 'runtime.vision.capture_height',
    'runtime.vision.target_height_ratio', 'runtime.vision.target_wide_low_height_ratio',
    'gamepad.ads.pickup_base_radius_px', 'gamepad.bodylock.activation_range_px',
    'gamepad.ads.minimum_position_stick', 'gamepad.ads.arrival_radius_px',
    'gamepad.bodylock.minimum_position_stick', 'gamepad.bodylock.arrival_radius_px',
    'gamepad.ads.output_limit_x', 'gamepad.ads.output_limit_y', 'gamepad.ads.response_time_ms',
    'gamepad.bodylock.response_time_x_ms', 'gamepad.bodylock.response_time_y_ms',
    'gamepad.bodylock.output_limit_x', 'gamepad.bodylock.output_limit_y',
)
GEOMETRY_FIELDS = {f[0]: f for f in FIELDS if f[0] in GEOMETRY_PATHS}


def schema():
    result = []
    for path, label, kind, default, limits in FIELDS:
        meta = field_presentation(path)
        # Keep legacy "both" readable/persistable, but offer only single buttons in the GUI.
        choices = ('RT', 'RB') if path == 'gamepad.auto_fire.manual_fire_input' else limits
        if path.startswith('mouse.'): group = '鼠标控制'
        elif path == 'runtime.vision.enabled': group = '启动模式'
        elif path == 'gamepad.follow_response_curve': group = '响应曲线'
        elif path.startswith('runtime.vision.'):
            group = '目标与识别' if path.endswith(('friendly_filter_enabled', 'enemy_cue_enabled', 'enemy_marker_color', 'friendly_marker_color', 'target_height_ratio', 'target_wide_low_height_ratio', 'cue_pickup_offset_y_px')) else '捕获与模型'
        elif path.startswith('runtime.input.'): group = '输入设备'
        elif path.startswith('runtime.'): group = '诊断记录'
        elif path.startswith('gamepad.touch_sequence.'): group = '触摸板按键序列'
        elif path.startswith('gamepad.enemy_mark.'): group = '目标与识别'
        elif path.startswith('gamepad.output_transfer.'): group = '响应曲线'
        elif path.endswith('_initial_scale'): group = '响应标定'
        elif path.startswith(('gamepad.recoil.', 'gamepad.auto_fire.')): group = '开火与压枪'
        elif path.startswith('gamepad.bodylock.'): group = '跟枪抓取'
        elif path.startswith('gamepad.ads.'): group = '定位抓取'
        elif path.startswith('gamepad.assist.'): group = '辅助输入'
        elif path.startswith('gamepad.detection_haptics.'): group = '人物震动提醒'
        else: group = '手动介入'
        advanced = meta.get('advanced', False) or path in ('gamepad.ads.activation_trigger','gamepad.ads.scope_ready_trigger')
        result.append(dict(path=path, label=meta.get('label', label), kind=kind.__name__,
            limits=limits, scale=meta.get('display_scale', 1), unit=meta.get('unit', ''),
            help=meta.get('help', ''), advanced=advanced, group=group,
            choices={value: CHOICE_LABELS.get(value, value) for value in choices} if kind is str and choices else None,
            hot_reload=meta.get('hot_reload'), readonly=path in ('runtime.vision.tensor_width','runtime.vision.tensor_height','runtime.input.device_name')))
        if path in ('gamepad.touch_sequence.upper', 'gamepad.touch_sequence.lower'):
            result[-1]['sequence_keys'] = SEQUENCE_KEYS
    order = ['gamepad.ads.output_limit_x','gamepad.ads.output_limit_y','gamepad.ads.response_time_ms',
             'gamepad.bodylock.output_limit_x','gamepad.bodylock.output_limit_y',
             'gamepad.bodylock.response_time_x_ms','gamepad.bodylock.response_time_y_ms']
    return sorted(result, key=lambda f: order.index(f['path']) if f['path'] in order else len(order))


class WorkspaceService:
    def __init__(self, root, manager=None, dialogs=None, curve_source=None, *, mouse=False):
        from .runtime import RuntimeManager
        self.root = Path(root).resolve()
        self.manager = manager or RuntimeManager(self.root)
        # The host chooses the repository once. No profile or RPC can redirect writes.
        self.input_mode = 'mouse' if mouse else 'gamepad'
        self.repo = ProfileRepository(self.root, curve_source, mouse=mouse)
        self.curves = None if mouse else CurveLibrary(self.root, self.repo.curve_source)
        self.preferences = UiPreferences(self.root, mouse=mouse)
        self.applied_config = AppliedConfiguration(self.root, mouse=mouse)
        self.dialogs = dialogs
        self.lock = threading.RLock()
        self.states = {}
        self.imports = {}
        self.policy = None
        self.canvas = None
        self.orbit = None
        self.upgrade_warning = ''

    def _validator(self, game):
        return lambda path: self.manager.validate(path, [game])

    def _open(self, identifier):
        return self._opened(*self.repo.read(self.repo.path(identifier)))

    def _opened(self, doc, raw):
        revision = uuid.uuid4().hex
        view = self._view(doc, revision)
        self.states[doc['id']] = (doc, raw, revision)
        return view

    def _catalog_views(self, entries, skip=None):
        views = []
        for doc, raw in entries:
            if doc['id'] == skip:
                continue
            try:
                views.append(self._opened(doc, raw))
            except (OSError, ValueError, TypeError, KeyError) as error:
                self.repo.errors.append(f"{doc['name']}：{error}")
        return views

    def _view(self, doc, revision):
        # One-time presentation of old profiles as explicit input mappings.
        # Newly saved settings carry C directly and never recompute it here.
        input_curve = None
        transfer = lookup(doc['config'], 'gamepad.output_transfer', {})
        model = transfer.get('response_model', 'power')
        if not self.repo.mouse and transfer.get('enabled') and model in ('cod_linear_legacy_lut', 'custom_lut'):
            a = curve_document(transfer.get('curve_name') or '旧版输入响应', seed_points('cod_linear_legacy_lut', self.repo.curve_source) if model == 'cod_linear_legacy_lut' else decode_points(transfer['custom_points']))
            a = curve_document(a['name'], a['points'], dict(deadzone=dict(start=transfer.get('deadzone', .16), end=transfer.get('outer_deadzone', 0))))
            b = doc['curve']['definition'] if lookup(doc['config'], 'gamepad.follow_response_curve', False) else curve_document('线性 1:1', seed_points('linear', self.repo.curve_source))
            input_curve = compose_curves(a, b, '已保存的手柄转译曲线')
        return dict(id=doc['id'], name=doc['name'], game=doc['game'], revision=revision,
            input_curve=input_curve,
            config=deepcopy(doc['config']),
            values={f[0]: configured_value(doc['config'], f[0], f[3]) for f in FIELDS},
            curve_binding=runtime_curve_binding(projection(doc)),
            curve=deepcopy(doc['curve']))

    def _saved(self, payload):
        identifier = payload['id']
        self.repo.path(identifier)
        if identifier not in self.states or self.states[identifier][2] != payload.get('revision'):
            raise ValueError('配置版本已变化，请重新载入后再操作。')
        return self.states[identifier]

    def _candidate(self, payload):
        saved, expected, revision = self._saved(payload)
        doc = deepcopy(saved)
        if not isinstance(payload.get('config'), dict) or 'games' in payload['config']:
            raise ValueError('配置草稿必须是独立配置对象。')
        doc['config'] = deepcopy(payload['config'])
        values = payload.get('values', {})
        if not isinstance(values, dict) or set(values) != {f[0] for f in FIELDS}:
            raise ValueError('参数集合不完整，请重新载入界面。')
        for field in FIELDS:
            raw = values[field[0]]
            if field[2] is bool and type(raw) is not bool:
                raise ValueError(field[1] + '必须是开关值。')
            if field[2] in (float, int) and (type(raw) not in (int, float) or not math.isfinite(raw)):
                raise ValueError(field[1] + '必须是有限数值。')
            if field[2] is int and raw != int(raw):
                raise ValueError(field[1] + '必须是整数。')
            value = field_value(field, raw)
            # A newly introduced setting may still be inherited by an older file.
            # Preserve absence unless the user edits the effective value.
            if lookup(doc['config'], field[0]) is None and value == configured_value(doc['config'], field[0], field[3]):
                continue
            put(doc['config'], field[0], value)
        doc['curve'] = deepcopy(payload['curve'])
        self.repo.check(doc)
        return doc, expected

    def _save(self, doc, expected, *, runtime=False):
        # Start and Apply must validate even a file loaded from another app.
        validate = self._validator(doc['game']) if runtime or doc != self.states[doc['id']][0] else None
        revision = uuid.uuid4().hex
        view = self._view(doc, revision)
        raw = self.repo.save(doc, expected, validate)
        self.states[doc['id']] = (deepcopy(doc), raw, revision)
        return view

    def _owns(self, doc, record):
        if not record or record.get('game') != doc['game']: return False
        if record.get('input_mode', 'gamepad') != self.input_mode: return False
        if record.get('profile_id'): return record['profile_id'] == doc['id']
        return Path(record.get('config_path', self.root / 'config.toml')).resolve() in (
            self.repo.runtime_path(doc).resolve(), self.repo.legacy_runtime_path(doc).resolve())

    def _choose(self, mode, name='', filters=(), directory=''):
        if self.dialogs is None: raise ValueError('文件选择器尚未就绪。')
        return self.dialogs(mode, name, filters, directory)

    def _model_directory(self, config):
        # The draft may already point to a model that hasn't been saved yet.
        current = lookup(config, 'runtime.vision.model_path')
        if current:
            model = self.root / current
            if model.parent != model.parent.parent and model.is_file():
                return str(model.parent)
        models = self.root / 'models'
        library = models / 'library'
        if library.is_dir():
            return str(library)
        return str(models if models.is_dir() else self.root)

    def _export(self, data, name):
        selected = self._choose('save', name, ('JSON 文件 (*.json)',))
        if not selected: return None
        path = Path(selected).resolve()
        # Export cannot bypass repository optimistic-write or active-config ownership.
        active = self.manager.active()
        active_path = Path(active['config_path']).resolve() if active and active.get('config_path') else None
        protected = ('profiles', 'runs/desktop', 'resources/curves')
        if (any(path.is_relative_to(self.root / part) for part in protected)
                or path == active_path or path == self.root / 'config.toml'):
            raise ValueError('请导出到配置库、运行记录和内置曲线目录以外的位置。')
        atomic_write(path, json_bytes(data))
        return str(path)

    def dispatch(self, command, payload=None):
        """One explicit RPC boundary. Errors remain visible; no implicit fallback runtime."""
        payload = payload or {}
        try:
            if command == 'status': return {'ok': True, 'data': self._status()}
            with self.lock:
                return {'ok': True, 'data': self._dispatch(command, payload)}
        except Exception as error:
            return {'ok': False, 'error': str(error) or type(error).__name__}

    def _status(self):
        status = self.manager.status()
        record = status.get('record')
        status['rates'] = None
        if record and record.get('input_mode') == 'mouse':
            status.update(control=None, fusion=False)
            status.pop('output', None)
            return status
        if record and record.get('vision_enabled', True):
            try:
                status['rates'] = self.manager.frame_rates(record)
            except (OSError, ValueError) as error:
                status['rates_error'] = str(error)
        status['control'] = None
        if record:
            try:
                status['control'] = self.manager.control_status()
            except (OSError, ValueError) as error:
                status['control_error'] = str(error)
        status['fusion'] = bool(self.manager.fusion_state())
        status['capture'] = capture_status(self.root, record)
        status.pop('output', None)
        return status

    def close_orbit(self):
        with self.lock:
            if self.orbit:
                self.orbit.close()
                self.orbit = None

    def close_canvas(self):
        with self.lock:
            if self.canvas is not None:
                self.canvas.close()
                self.canvas = None

    def _dispatch(self, command, p):
        if command in ('start', 'stop') and p.get('input_mode', 'gamepad' if command == 'start' else self.input_mode) != self.input_mode:
            raise ValueError('请在对应的助手中操作此配置。')
        if self.repo.mouse and (command.startswith(('curve_', 'orbit_', 'canvas_')) or command in ('geometry', 'fusion', 'capture')):
            raise ValueError('请在手柄助手中使用此功能。')
        if not self.repo.mouse and command == 'mouse_devices':
            raise ValueError('请在鼠标助手中选择输入鼠标。')
        if command == 'orbit_begin':
            if self.orbit or self.manager.active(scan_now=True):
                raise ValueError('请先停止正在运行的助手或标定，再开始测量。')
            self.orbit = self.manager.begin_orbit(p)
            return {'id': self.orbit.id}
        if command in ('orbit_poll', 'orbit_end'):
            if self.orbit is None or self.orbit.id != p.get('id'):
                if command == 'orbit_end': return
                raise ValueError('本次标定已结束。')
            try:
                state = self.orbit.status() if command == 'orbit_poll' else {'running': False}
            except Exception:
                self.close_orbit()
                raise
            if not state['running']: self.close_orbit()
            return state
        if command == 'start' and self.orbit:
            raise ValueError('请先结束满杆转速标定，再启动助手。')
        if command == 'canvas_begin':
            from .canvas_preview import CanvasPreview
            doc, _ = self._candidate(p['draft'])
            self.close_canvas()
            self.canvas = CanvasPreview(self.manager.executable.with_name('canvas_preview.exe'),
                                        toml_text(projection(doc)), p['scene'])
            return dict(id=self.canvas.id, hz=self.canvas.hz)
        if command == 'canvas_end':
            if self.canvas is not None and self.canvas.id == p['id']:
                self.close_canvas()
            return
        if command == 'canvas_frames':
            if self.canvas is None or self.canvas.id != p['id']:
                raise ValueError('画布试算已结束。')
            try:
                # Four display frames per bridge crossing. Native time is independent
                # of the 60 Hz presentation clock and retains fractional control ticks.
                cruise = p.get('cruise', 'horizontal')
                return [self.canvas.advance(1 / 60, p['speed'], cruise) for _ in range(4)]
            except Exception:
                self.close_canvas()
                raise
        if command == 'capture':
            if type(p.get('enabled')) is not bool:
                raise ValueError('性能采集必须是开关值。')
            from .runtime import launch_lock
            with launch_lock(self.root):
                if self.manager.active():
                    raise ValueError('请先停止配置，再更改性能采集开关。')
                set_capture_enabled(self.root, p['enabled'])
            return dict(status=self._status(), message='性能采集已开启，最长 12 小时。' if p['enabled'] else '性能采集已关闭，已有日志保留。')
        if command == 'bootstrap':
            preferences = self.preferences.read()
            selected = preferences.get('profile_id')
            current = None
            if p.get('selected_only') and selected:
                try:
                    current = self._open(selected)
                except (OSError, ValueError, TypeError, KeyError):
                    # A missing or invalid selection needs the normal catalog
                    # scan to find another usable profile and report errors.
                    pass
            profiles = [current] if current else self._catalog_views(self.repo.read_entries())
            pending = bool(current and any(path.stem != selected for path in self.repo.folder.glob('p_*.json')))
            return dict(profiles=profiles,
                errors=[] if current else self.repo.errors, profiles_pending=pending,
                upgrade_warning=self.upgrade_warning,
                selected=selected,
                **ui_theme_preferences(preferences),
                fields=schema(), geometry_fields=GEOMETRY_PATHS,
                seeds={} if self.repo.mouse else {key: seed_points(key, self.repo.curve_source) for key in ('linear','cod_dynamic_legacy_lut','cod_linear_legacy_lut')})
        if command == 'profile_catalog':
            identifier = p['selected']
            opened = self.states.get(identifier)
            entries = self.repo.read_entries(opened[:2] if opened else None)
            profiles = self._catalog_views(entries, identifier)
            visible = {identifier, *(item['id'] for item in profiles)}
            return dict(profiles=profiles, order=[d['id'] for d, _ in entries if d['id'] in visible],
                        errors=self.repo.errors)
        if command == 'select':
            doc = self.states[p['id']][0]
            self.preferences.save_profile(doc['id'], doc['game'])
            return True
        if command == 'set_theme':
            theme = p.get('theme')
            if 'custom_theme' in p:
                return self.preferences.save_theme(theme, custom_theme=p['custom_theme'])
            return self.preferences.save_theme(theme)
        if command == 'reload': return self._open(p['id'])
        if command in ('profile_history', 'history_preview', 'history_restore'):
            doc, expected, revision = self._saved(p)
            if read_optional(self.repo.path(doc['id'])) != expected:
                raise ValueError('配置已被外部修改，请重新载入后再查看历史。')
            if command == 'profile_history':
                return self.repo.history(doc, p.get('before'))
            historical = self.repo.history_version(doc, p['stamp'])
            if command == 'history_restore':
                preview = p['preview']
                if (preview['id'] != doc['id'] or preview['config'] != historical['config']
                        or preview['curve'] != historical['curve']):
                    raise ValueError('历史版本已变化，请重新查看差异。')
                self._validate_draft(historical)
            return self._view(historical, revision)
        if command == 'reset':
            saved, _, revision = self._saved(p)
            doc = deepcopy(saved); doc.update(deepcopy(doc['initial']))
            return self._view(doc, revision)
        if command == 'create':
            if not self.manager.executable.is_file(): raise ValueError('请先构建原生程序，才能读取新配置的默认参数。')
            defaults = self.manager.inspect_defaults('custom', '[runtime]\ngame = "custom"\n')
            # A native built-in model path is not a user choice for a new profile.
            defaults['runtime.vision.model_path'] = ''
            doc = self.repo.create(p['name'], defaults=defaults, validate=self._validator('custom'))
            return self._open(doc['id'])
        if command in ('save','start','application_plan','copy','export_profile','raw','raw_apply'):
            doc, expected = self._candidate(p)
            if command == 'application_plan':
                active = self.manager.active()
                if not self._owns(doc, active): return 'inactive'
                mode, _ = self.applied_config.plan(active, flat_settings(projection(doc)), self.manager.control_status)
                return mode
            if command == 'copy':
                new = self.repo.duplicate(doc, p['name'], self._validator(doc['game']))
                return self._open(new['id'])
            if command == 'export_profile': return self._export(doc, export_filename(doc['name'], '.json'))
            if command == 'raw': return toml_text(projection(doc))
            if command == 'raw_apply':
                text = p['text']
                source = tomllib.loads(text)
                if 'games' in source: raise ValueError('完整配置编辑只接受当前独立配置；多分支文件请使用导入。')
                defaults = self.manager.inspect_defaults(doc['game'], text)
                doc.update(snapshot(source, doc['game'], self.repo.curve_source, defaults))
                self.repo.check(doc)
                self._validate_draft(doc)
                return self._view(doc, p['revision'])
            if command == 'start':
                mouse = self.repo.mouse
                if mouse:
                    if not lookup(doc['config'], 'runtime.vision.enabled', True):
                        raise ValueError('鼠标模式需要启用画面识别。')
                    if not isinstance(p.get('mouse_device'), dict):
                        raise ValueError('请先刷新并选择要使用的鼠标。')
                    if p['mouse_device'].get('unavailable') or type(p['mouse_device'].get('id')) is not int:
                        raise ValueError('所选鼠标尚未就绪，请检查驱动后刷新。')
                if lookup(doc['config'], 'runtime.vision.enabled', True):
                    model = lookup(doc['config'],'runtime.vision.model_path','')
                    if not model: raise ValueError('「AI 瞄准辅助」需要识别模型。请在「行为设置 → 画面感知」选择模型。')
                    changes = self._model_changes(doc['config'], self.manager.inspect_model(model))
                    if changes: return {'needs_model_sync': changes}
                active = self.manager.active()
                if active and (mouse or active.get('input_mode') == 'mouse'):
                    raise ValueError('请先停止当前配置，再启动鼠标或手柄。')
                identity = [active.get('process_id'), str(active.get('process_created'))] if active else None
                if active and p.get('confirmed_runtime') != identity:
                    labels = []
                    if self._owns(doc, active):
                        paths = self.applied_config.restart_fields(active, flat_settings(projection(doc)))
                        labels = [field['label'] for field in schema() if field['path'] in paths]
                    return {'needs_restart': identity, 'name': active.get('game'), 'restart_fields': labels}
                saved = self._save(doc, expected, runtime=True)
                try:
                    current = self.manager.active()
                    current_identity = [current.get('process_id'), str(current.get('process_created'))] if current else None
                    if current_identity != identity:
                        raise ValueError('运行实例在校验期间发生变化，请重新确认启动。')
                    runtime_path = self.repo.prepare_runtime(doc)
                    if active:
                        self.manager.stop()
                        deadline = time.monotonic() + 8
                        while self.manager.active():
                            if time.monotonic() > deadline: raise ValueError('已请求正常退出，但旧程序尚未退出。请查看日志。')
                            time.sleep(.05)
                    document = projection(doc)
                    options = {'mouse_device': p['mouse_device']} if mouse else {}
                    record = self.manager.start(doc['game'], document, runtime_path, doc['id'], **options)
                    try:
                        self.applied_config.started(record, document)
                    except OSError as error:
                        record['state_warning'] = '已启动，无法记录生效配置：' + str(error)
                    return {'profile': saved, 'status': {'phase': 'starting', 'record': record},
                        'message': '正在等待鼠标就绪。' if mouse else '启动请求已提交，正在等待程序和手柄就绪。'}
                except Exception as error:
                    return {'profile': saved, 'error': '配置已保存，启动失败：' + str(error)}
            saved = self._save(doc, expected, runtime=bool(p.get('apply')))
            active = self.manager.active()
            if p.get('apply') and self._owns(doc, active):
                try:
                    if active.get('input_mode') == 'mouse':
                        return {'profile': saved, 'message': '已保存，停止后重新启动鼠标使修改生效。'}
                    if Path(active['config_path']).resolve() != self.repo.runtime_path(doc).resolve():
                        return {'profile': saved, 'reload': {'status': 3, 'message': '配置已保存，请重启配置以使用新版配置存储。'}}
                    values = flat_settings(projection(doc))
                    mode, state = self.applied_config.plan(active, values, self.manager.control_status)
                    if mode == 'restart':
                        return {'profile': saved, 'reload': {'status': 3, 'message': '这组设置需要重启配置。'}}
                    if mode == 'pending':
                        return {'profile': saved, 'message': '配置已保存，上一次应用仍在等待确认。'}
                    if mode == 'current':
                        return {'profile': saved, 'message': '配置已生效。'}
                    self.repo.prepare_runtime(doc)
                    state['attempt'] = values
                    self.applied_config.store.write(state)
                    reply = self.manager.reload_config()
                    self.applied_config.acknowledge(state, reply)
                    return {'profile': saved, 'reload': reply}
                except Exception as error: return {'profile': saved, 'error': '配置已保存，尚未应用：' + str(error)}
            return {'profile': saved, 'message': '配置已保存。' if self._owns(doc, active) else '配置已保存，将在下次启动时生效。'}
        if command == 'rename':
            saved, expected, _ = self._saved(p)
            # Rename saved metadata only; preserve the front-end parameter draft.
            doc = deepcopy(saved); doc['name'] = p['name'].strip()
            return self._save(doc, expected)
        if command == 'delete':
            doc, expected, _ = self._saved(p)
            if self._owns(doc, self.manager.active()): raise ValueError('请先停止此配置，再删除。')
            archive = self.repo.delete(doc, expected)
            del self.states[doc['id']]
            return str(archive)
        if command == 'import_choose':
            path = self._choose('open', '', ('配置文件 (*.json;*.toml)',))
            if not path: return None
            source = self.repo.read_import(path)
            token = uuid.uuid4().hex
            self.imports = {token: source}
            return dict(token=token, choices=source.choices, name=Path(path).stem)
        if command == 'import':
            source = self.imports.get(p['token'])
            if source is None: raise ValueError('导入选择已过期，请重新选择文件。')
            if p['game'] not in source.choices: raise ValueError('请选择文件中存在的配置分支。')
            defaults = self.manager.inspect_defaults(p['game'], source.text) if source.profile is None else None
            doc = self.repo.import_snapshot(source, p['name'], p['game'], defaults, self._validator(p['game']))
            del self.imports[p['token']]
            return self._open(doc['id'])
        if command == 'model':
            path = self._choose('open', '', ('TensorRT 模型 (*.engine)',),
                                directory=self._model_directory(p['config']))
            if not path: return None
            shape = self.manager.inspect_model(path)
            if Path(path).is_relative_to(self.root / 'models'):
                path = Path(path).relative_to(self.root).as_posix()
            return dict(path=path, shape=shape, changes=self._model_changes(p['config'], shape))
        if command == 'devices': return self.manager.input_devices()
        if command == 'mouse_devices':
            if self.manager.active(scan_now=True) or self.orbit:
                raise ValueError('请先停止正在运行的配置或测速。')
            return self.manager.mouse_devices()
        if command == 'stop':
            self.manager.stop(input_mode=self.input_mode)
            return '已请求正常退出。'
        if command == 'fusion': self.manager.set_fusion(bool(p['enabled'])); return True
        if command == 'logs':
            from .runtime import tail
            status = self.manager.status(); record = status.get('record') or status.get('last_record')
            return {'stdout': tail(record.get('stdout_path','')) if record else '', 'stderr': tail(record.get('stderr_path','')) if record else ''}
        if command == 'curve_import':
            path = self._choose('open','',('响应曲线 (*.json)',))
            return read_curve(path) if path else None
        if command == 'curve_export':
            data = curve_document(p['name'],p['points'],p)
            if 'source' in p: data['source'] = validate_source(p['source'])
            return self._export(data, export_filename(p['name'],'.json'))
        if command == 'curve_library': return self.curves.catalog()
        if command == 'curve_library_save':
            if p.get('id'): self.curves.update(p['id'], p)
            else: self.curves.create(p['name'], p['points'], p.get('source', {'kind':'manual'}), p)
            return self.curves.catalog()
        if command == 'curve_library_archive':
            self.curves.archive(p['id'], p.get('original')); return self.curves.catalog()
        if command == 'curve_compose': return compose_curves(p['base'], p['target'], p['name'])
        if command == 'geometry': return self._geometry(p)
        raise ValueError('不支持的界面操作：' + str(command))

    def _validate_draft(self, doc):
        import tempfile
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'draft.toml'
            path.write_text(toml_text(projection(doc)), encoding='utf-8')
            self.manager.validate(path, [doc['game']])

    @staticmethod
    def _model_changes(config, shape):
        w,h = shape['input_width'],shape['input_height']
        proposed = {'tensor_width':w,'tensor_height':h}
        cw,ch = (lookup(config,'runtime.vision.'+key) for key in ('capture_width','capture_height'))
        if lookup(config,'runtime.vision.require_isotropic_resize',True) and cw*h != ch*w:
            divisor=math.gcd(w,h); ux,uy=w//divisor,h//divisor
            factor=max(math.ceil(32/min(ux,uy)),min(round(cw/ux),8192//max(ux,uy)))
            proposed.update(capture_width=ux*factor,capture_height=uy*factor)
        return {'runtime.vision.'+key:value for key,value in proposed.items() if lookup(config,'runtime.vision.'+key)!=value}

    def prepare_geometry(self):
        with self.lock:
            if self.policy is None:
                self.policy = self.manager.ads_geometry_policy()

    def _geometry(self, p):
        from .ads_geometry import envelope, admission, acquisition_example, follow_response_example
        self.prepare_geometry()
        if self.policy.get('parameter_semantics') != 'range-response-v5': raise ValueError('原生预览版本不匹配，请更新原生程序。')
        v=p['values']
        def n(path): return field_value(GEOMETRY_FIELDS[path],v[path])
        width,height=n('runtime.vision.capture_width'),n('runtime.vision.capture_height')
        fraction=float(p['height'])/100
        x,y=map(float,p['offset'])
        if not all(math.isfinite(z) for z in (fraction,x,y)) or not .01<=fraction<=.9: raise ValueError('预览尺寸或位置无效。')
        aspects={'standing':.35,'crouching':.8,'wide':2.4,'run_left':707/977,'run_right':743/987}
        if p['pose'] not in aspects or p['mode'] not in ('acquire','follow'):
            raise ValueError('预览姿态或阶段无效。')
        # Image bounds are scenario inputs, never changes to production tracking.
        aspect=float(p.get('body_aspect',aspects[p['pose']]))
        if not math.isfinite(aspect) or not .1<=aspect<=5:
            raise ValueError('预览身体宽高比无效。')
        bh=height*fraction; bw=bh*aspect
        args=(self.policy,bw,bh,height,n('runtime.vision.target_height_ratio'),n('runtime.vision.target_wide_low_height_ratio'))
        g=envelope(*args,n('gamepad.ads.pickup_base_radius_px'))
        g['follow_radius']=envelope(*args,n('gamepad.bodylock.activation_range_px'))['radius']
        stage = 'gamepad.ads' if p['mode'] == 'acquire' else 'gamepad.bodylock'
        extra=dict(radius_px=g['radius'] if p['mode']=='acquire' else g['follow_radius'],
            minimum_stick=n(stage+'.minimum_position_stick'),arrival_radius_px=n(stage+'.arrival_radius_px'))
        if p['mode']=='acquire':
            limits=(n('gamepad.ads.output_limit_x'),n('gamepad.ads.output_limit_y'))
            horizon=n('gamepad.ads.response_time_ms')/1000
            def response(px, py=y):
                return acquisition_example(self.policy,g['normalized_height'],*limits,px,py,
                    nominal_horizon=horizon,output_limits=True,**extra)
        else:
            times=(n('gamepad.bodylock.response_time_x_ms'),n('gamepad.bodylock.response_time_y_ms'))
            limits=(n('gamepad.bodylock.output_limit_x'),n('gamepad.bodylock.output_limit_y'))
            def response(px, py=y):
                return follow_response_example(self.policy,*times,*limits,px,py,**extra)
        # The stationary scenario already supplies a measured point. Observation
        # noise handling in the runtime does not threshold the resulting stick.
        def stick(px, py=y): return response(px, py)['stick']
        g.update(width=width,height=height,body_width=bw,body_height=bh,admission=admission(self.policy,bw,bh,width,height),
            stick=stick(x), preview_pixels_per_second=self.policy['feedback_calibration'])
        motion = p.get('motion')
        if motion is True:
            # Bounded path samples reuse the exact static preview calculation.
            # Browser playback never sends a per-frame RPC or actuator command.
            g['samples']=[{'x':width*(i/160-.5),'stick':stick(width*(i/160-.5))} for i in range(161)]
        elif motion == '2d':
            # Compact 2D grid for standalone random-direction cruise (zero per-frame RPCs).
            steps = 24
            g['samples_2d'] = {
                'cols': steps + 1,
                'rows': steps + 1,
                'sticks': [
                    stick(width * (i / steps - .5), height * (j / steps - .5))
                    for j in range(steps + 1)
                    for i in range(steps + 1)
                ],
            }
        return g
