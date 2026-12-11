"""Bridge lifecycle tests use temporary profiles and a non-actuating runtime double."""
from copy import deepcopy
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
from desktop_app.web_service import WorkspaceService
from desktop_app.runtime import RuntimeManager
from project_paths import PROJECT_ROOT


class TestRuntime:
    def __init__(self):
        self.real = RuntimeManager(PROJECT_ROOT)
        self.executable = self.real.executable
        self.record = None
        self.fail_start = False
        self.fail_reload = False
        self.starts = 0
        self.stops = 0

    def validate(self, path, games): self.real.validate(path, games)
    def inspect_defaults(self, game, text=None): return self.real.inspect_defaults(game, text)
    def ads_geometry_policy(self): return self.real.ads_geometry_policy()
    def inspect_model(self, path):
        if path == 'broken.engine': raise ValueError('模型损坏')
        return {'input_width':480,'input_height':384}
    def active(self, *, scan_now=False): return self.record
    def begin_orbit(self, options): raise ValueError('测试适配器不输出虚拟手柄。')
    def status(self): return {'phase':'running' if self.record else 'stopped','record':self.record,'initialized':bool(self.record)}
    def start(self, game, document, path, identifier):
        self.starts += 1
        if self.fail_start: raise ValueError('测试启动失败')
        self.record = dict(game=game,config_path=str(path),profile_id=identifier,process_id=123,process_created=133333333333333337)
        from desktop_app.curve_binding import runtime_curve_binding
        from desktop_app.settings import lookup
        self.record['model_path'] = lookup(document, 'runtime.vision.model_path', '')
        self.record['vision_enabled'] = lookup(document, 'runtime.vision.enabled', True)
        self.record['curve_binding'] = runtime_curve_binding(document, game)
        return self.record
    def stop(self): self.stops += 1; self.record = None
    def reload_config(self):
        if self.fail_reload: raise ValueError('测试通道故障')
        if self.record and self.record.get('curve_binding'):
            import tomllib
            from desktop_app.curve_binding import runtime_curve_binding
            document=tomllib.loads(Path(self.record['config_path']).read_text(encoding='utf-8-sig'))
            if runtime_curve_binding(document,self.record['game']) != self.record['curve_binding']:
                return {'status':3,'revision':2,'message':'曲线设置需要重启'}
        return {'status':2,'revision':2,'message':'applied'}
    def control_status(self): return None
    def frame_rates(self, record): return None
    def fusion_state(self): return None
    def input_devices(self): return [{'id':'test-controller','name':'测试手柄'}]


class WebServiceTests(unittest.TestCase):
    def test_canvas_manual_curve_preserves_ai_only_stick_output(self):
        draft = deepcopy(self.profile)
        draft['curve']['algorithm'] = 'linear'
        draft['values'].update({
            'runtime.vision.capture_fps': 40,
            'runtime.vision.enemy_cue_enabled': True,
            'gamepad.ai_aim.ads_free_initial_scale': 3400,
            'gamepad.bodylock.output_limit_y': .3,
            'gamepad.follow_response_curve': True,
            'gamepad.output_transfer.enabled': True,
            'gamepad.output_transfer.response_model': 'output_lut',
        })
        scene = dict(target=[0, -140], crosshair=[0, 0], size=[42, 112], direction=1, mode='follow')
        self.addCleanup(self.service.close_canvas)

        def replay(manual_curve):
            draft['values']['gamepad.output_transfer.custom_points'] = manual_curve
            session = self.call('canvas_begin', dict(draft=draft, scene=scene))
            frames = [f for _ in range(15) for f in self.call('canvas_frames', dict(id=session['id'], speed=0))]
            self.assertEqual(session['hz'], 32)
            self.assertTrue(all(f['mode'] == 'body_lock' for f in frames))
            self.assertAlmostEqual(max(f['assist'][1] for f in frames), .3, places=5)
            self.assertAlmostEqual(max(abs(f['stick'][1]) for f in frames), .3, places=5)
            return [f['stick'] for f in frames]

        baseline = replay('0:0;1:1')
        self.assertEqual(replay('0:0;0.3:0.6;1:1'), baseline)

    def test_canvas_cruise_modes_move_the_target_at_requested_speed(self):
        scene = dict(target=[0, 0], crosshair=[0, 0], size=[42, 112], direction=1, mode='follow')
        session = self.call('canvas_begin', dict(draft=self.profile, scene=scene))
        self.addCleanup(self.service.close_canvas)
        def advance(cruise, speed):
            return self.call('canvas_frames', dict(id=session['id'], cruise=cruise, speed=speed))
        start = advance('horizontal', 60)[-1]['target']
        self.assertAlmostEqual(start[0], 4)
        self.assertEqual(start[1], 0)
        previous = start
        for frame in advance('random', 120):
            x, y = frame['target']
            self.assertAlmostEqual((x - previous[0]) ** 2 + (y - previous[1]) ** 2, 4)
            self.assertNotEqual(y, previous[1])
            previous = [x, y]
        self.assertTrue(all(f['target'] == previous for f in advance('random', 0)))
        self.assertTrue(all(f['target'][1] == previous[1] for f in advance('horizontal', 200)))

    def test_canvas_follow_uses_profile_limit_for_identified_demo_target(self):
        draft = deepcopy(self.profile)
        draft['values'].update({
            'runtime.vision.capture_fps': 200,
            'gamepad.ai_aim.ads_free_initial_scale': 3400,
            'gamepad.bodylock.minimum_position_stick': 1,
            'gamepad.bodylock.arrival_radius_px': 2,
            'gamepad.bodylock.response_time_x_ms': 10,
            'gamepad.bodylock.response_time_y_ms': 10,
        })
        scene = dict(target=[140, 0], crosshair=[0, 0], size=[42, 112], direction=1, mode='follow')
        self.addCleanup(self.service.close_canvas)
        def peak(limit, check_enemy):
            draft['values']['gamepad.bodylock.output_limit_x'] = limit
            draft['values']['runtime.vision.enemy_cue_enabled'] = check_enemy
            session = self.call('canvas_begin', dict(draft=draft, scene=scene))
            frames = [f for _ in range(15) for f in self.call('canvas_frames', dict(id=session['id'], speed=0))]
            self.assertTrue(all(f['mode'] == 'body_lock' for f in frames))
            return max(abs(f['stick'][0]) for f in frames)
        self.assertGreater(peak(1, True), .36)
        self.assertLessEqual(peak(.35, True), .35001)
        self.assertLessEqual(peak(1, False), .35001)

    def test_canvas_motion_uses_draft_ads_camera_calibration(self):
        draft = deepcopy(self.profile)
        draft['curve']['algorithm'] = 'linear'
        draft['values'].update({'runtime.vision.capture_fps': 30, 'gamepad.output_transfer.enabled': False})
        self.addCleanup(self.service.close_canvas)
        for gain in (500, 3400):
            with self.subTest(gain=gain):
                draft['values']['gamepad.ai_aim.ads_free_initial_scale'] = gain
                scene = dict(target=[140, 0], crosshair=[0, 0], size=[42, 112], direction=1, mode='acquire')
                session = self.call('canvas_begin', dict(draft=draft, scene=scene))
                frame = self.call('canvas_frames', dict(id=session['id'], speed=0))[0]
                self.assertEqual(frame['ticks'], 1)
                self.assertGreater(frame['stick'][0], 0)
                self.assertAlmostEqual(frame['crosshair'][0], frame['stick'][0] * gain / 60)

    def test_canvas_runs_unsaved_profile_at_target_capture_rate_times_point_eight(self):
        draft = deepcopy(self.profile)
        draft['values']['runtime.vision.capture_fps'] = 120
        scene = dict(target=[105, 15], crosshair=[0, 0], size=[42, 112], direction=1, mode='acquire')
        def simulate():
            session = self.call('canvas_begin', dict(draft=draft, scene=scene))
            try:
                return [f for _ in range(15) for f in self.call('canvas_frames', dict(id=session['id'], speed=0))]
            finally:
                self.call('canvas_end', session)
        self.addCleanup(self.service.close_canvas)
        normal = simulate()
        self.assertEqual(normal[-1]['hz'], 96)
        self.assertLessEqual(abs(normal[-1]['ticks'] - 96), 1)
        self.assertEqual({f['mode'] for f in normal}, {'ads_snap', 'body_lock'})
        self.assertTrue(all(f['target'] == scene['target'] for f in normal))
        self.assertGreater(normal[-1]['crosshair'][0], 80)
        draft['curve']['algorithm'] = 'custom_lut'
        draft['curve']['definition']['points'] = [[0, 0], [.5, .04], [1, 1]]
        curved = simulate()
        self.assertNotAlmostEqual(normal[5]['crosshair'][0], curved[5]['crosshair'][0], places=2)
        draft['values']['runtime.vision.capture_fps'] = 137
        draft['values']['gamepad.ads.output_limit_x'] = draft['values']['gamepad.bodylock.output_limit_x'] = 0
        limited = simulate()
        self.assertAlmostEqual(limited[-1]['hz'], 109.6)
        self.assertLessEqual(abs(limited[-1]['ticks'] - 109.6), 1)
        self.assertTrue(all(f['crosshair'][0] == f['stick'][0] == 0 for f in limited))
        self.assertGreater(limited[-1]['crosshair'][1], 0)
        draft['values']['runtime.vision.enabled'] = False
        self.assertTrue(all(f['mode'] == 'manual' and f['crosshair'] == [0, 0] for f in simulate()))
        self.assertEqual(self.runtime.starts, 0)
        self.assertEqual(self.call('reload', self.profile)['values'], self.profile['values'])

    def test_canvas_cruise_supports_horizontal_and_random_direction(self):
        draft = deepcopy(self.profile)
        draft['values']['runtime.vision.capture_fps'] = 120
        scene = dict(target=[40, 15], crosshair=[0, 0], size=[42, 112], direction=1, mode='follow')
        self.addCleanup(self.service.close_canvas)
        session = self.call('canvas_begin', dict(draft=draft, scene=scene))
        horizontal = [f for _ in range(5) for f in self.call('canvas_frames', dict(id=session['id'], speed=120, cruise='horizontal'))]
        self.assertTrue(all(abs(f['target'][1] - 15) < 1e-6 for f in horizontal))
        self.assertGreater(abs(horizontal[-1]['target'][0] - 40), 10)
        stopped = self.call('canvas_frames', dict(id=session['id'], speed=0, cruise='random'))
        self.assertTrue(all(f['target'] == horizontal[-1]['target'] for f in stopped))
        random_frames = [f for _ in range(25) for f in self.call('canvas_frames', dict(id=session['id'], speed=150, cruise='random'))]
        xs = [f['target'][0] for f in random_frames]
        ys = [f['target'][1] for f in random_frames]
        edge_x = min(draft['values']['runtime.vision.capture_width'] * .42, 340) + 1e-6
        edge_y = min(draft['values']['runtime.vision.capture_height'] * .42, 240) + 1e-6
        self.assertTrue(all(-edge_x <= x <= edge_x and -edge_y <= y <= edge_y for x, y in zip(xs, ys)))
        self.assertGreater(max(ys) - min(ys), 5)
        self.assertGreater(max(xs) - min(xs), 5)
        self.assertFalse(self.service.dispatch('canvas_frames', dict(id=session['id'], speed=100, cruise='diagonal'))['ok'])
        grid = self.call('geometry', dict(
            values={k: draft['values'][k] for k in self.call('bootstrap')['geometry_fields']},
            mode='acquire', height=22, pose='standing', offset=[0, 0], motion='2d'))
        self.assertEqual((grid['samples_2d']['cols'], grid['samples_2d']['rows']), (25, 25))
        self.assertEqual(len(grid['samples_2d']['sticks']), 625)
        self.assertEqual(tuple(grid['samples_2d']['sticks'][12 * 25 + 12]), tuple(grid['stick']))

    def test_touch_sequences_are_ordered_and_profile_local(self):
        upper, lower, gap = ('gamepad.touch_sequence.' + key for key in ('upper', 'lower', 'gap_ms'))
        draft = deepcopy(self.profile)
        self.assertEqual([draft['values'][p] for p in (upper, lower, gap)], ['', '', 50])
        draft['values'].update({upper: 'LB,A,A', lower: 'DOWN,RT', gap: 80})
        saved = self.call('save', draft)['profile']
        self.call('select', saved)
        self.service = WorkspaceService(self.temp.name, self.runtime, curve_source=PROJECT_ROOT)
        reopened = self.call('bootstrap', {'selected_only': True})['profiles'][0]
        self.assertEqual([reopened['values'][p] for p in (upper, lower, gap)], ['LB,A,A', 'DOWN,RT', 80])
        other = self.call('create', {'name': '另一套配置'})
        self.assertEqual(other['values'][upper], '')
        self.assertFalse(other['values'][upper + '_repeat'])
        reopened['values'].update({upper: 'A@10,A@80', upper + '_repeat': True})
        reopened = self.call('save', reopened)['profile']
        from desktop_app.workspace import projection, toml_text
        native = self.runtime.inspect_defaults('custom', toml_text(projection(self.service.states[reopened['id']][0])))
        self.assertEqual(native[upper], 'A@10,A@80')
        self.assertTrue(native[upper + '_repeat'])
        self.assertFalse(native[lower + '_repeat'])
        for path, bad in [(upper, 'A,,B'), (upper, 'INVALID'), (upper, 'A@'), (upper, 'A@5001'), (gap, 0)]:
            invalid = deepcopy(reopened)
            invalid['values'][path] = bad
            self.assertFalse(self.service.dispatch('save', invalid)['ok'])
        reopened['values'][upper] = ''
        cleared = self.call('save', reopened)['profile']
        self.assertEqual(cleared['values'][upper], '')
        self.assertEqual(cleared['values'][lower], 'DOWN,RT')

    def test_translation_start_persists_mode_and_skips_model_inspection(self):
        draft = deepcopy(self.profile)
        self.assertTrue(draft['values']['runtime.vision.enabled'])
        draft['values'].update({'runtime.vision.enabled': False, 'runtime.vision.model_path': ''})
        with patch.object(self.runtime, 'inspect_model', side_effect=AssertionError('unexpected model load')):
            result = self.call('start', draft)
        self.assertFalse(result['profile']['config']['runtime']['vision']['enabled'])
        import tomllib
        path = Path(result['status']['record']['config_path'])
        self.assertFalse(tomllib.loads(path.read_text(encoding='utf-8'))['runtime']['vision']['enabled'])
        draft = result['profile']
        draft['values']['runtime.vision.enabled'] = True
        rejected = self.service.dispatch('start', draft)
        self.assertFalse(rejected['ok'])
        self.assertIn('「AI 瞄准辅助」需要识别模型', rejected['error'])
        manager = RuntimeManager(self.temp.name)
        with patch.object(manager, 'active', return_value=result['status']['record']):
            with self.assertRaisesRegex(ValueError, '仅手柄转译.*AI 瞄准辅助.*识别调试窗口'):
                manager.set_fusion(True)
        self.assertEqual(self.runtime.stops, 0)

    def test_response_learning_is_removed_and_manual_calibration_is_preserved(self):
        fields=self.call('bootstrap')['fields']
        self.assertFalse(any('learning' in f['path'] for f in fields))
        self.assertTrue(any(f['path'].endswith('body_free_initial_scale') for f in fields))
        self.assertTrue(any(f['path'].endswith('ads_free_initial_scale') for f in fields))
        for command in ('learning_export','learning_stage'):
            self.assertFalse(self.service.dispatch(command)['ok'])

    def test_control_channel_error_is_visible_without_losing_runtime_status(self):
        draft=deepcopy(self.profile)
        draft['values']['runtime.vision.model_path']='test.engine'
        self.call('start',draft)
        with (patch.object(self.runtime,'control_status',side_effect=ValueError('配置通道版本不匹配')),
              patch.object(self.runtime,'frame_rates',side_effect=OSError('帧率不可读'))):
            status=self.call('status')
            self.assertEqual(status['phase'],'running')
            self.assertIsNone(status['control'])
            self.assertEqual(status['control_error'],'配置通道版本不匹配')
            self.assertEqual(status['rates_error'],'帧率不可读')
            self.assertFalse(self.service.dispatch('learning_export')['ok'])

    def test_only_physical_camera_priors_are_exposed_and_legacy_slow_values_are_inert(self):
        draft=deepcopy(self.profile)
        aim=draft['config'].setdefault('gamepad',{}).setdefault('ai_aim',{})
        aim.update(body_slow_initial_scale=123,ads_slow_initial_scale=456)
        draft['values']['gamepad.ai_aim.body_vertical_initial_scale']=1300
        draft['values']['gamepad.ai_aim.ads_vertical_initial_scale']=2100
        draft['values']['gamepad.ai_aim.body_free_initial_scale']=1700
        draft['values']['gamepad.ai_aim.ads_free_initial_scale']=2500
        saved=self.call('save',draft)['profile']
        fields=self.call('bootstrap')['fields']
        priors=[f for f in fields if f['path'].endswith('_initial_scale')]
        self.assertEqual([f['label'] for f in priors],['腰射','腰射垂直','开镜','开镜垂直'])
        self.assertFalse(any('_slow_initial_scale' in key for key in saved['values']))
        self.assertEqual(saved['config']['gamepad']['ai_aim']['body_slow_initial_scale'],123)
        from desktop_app.workspace import projection,toml_text
        native=self.runtime.inspect_defaults('custom',toml_text(projection(self.service.states[saved['id']][0])))
        self.assertNotIn('gamepad.ai_aim.body_slow_initial_scale',native)
        self.assertNotIn('gamepad.ai_aim.ads_slow_initial_scale',native)
        self.assertEqual(native['gamepad.ai_aim.body_vertical_initial_scale'],1300)
        self.assertEqual(native['gamepad.ai_aim.ads_vertical_initial_scale'],2100)
        self.assertEqual(native['gamepad.ai_aim.body_free_initial_scale'],1700)
        self.assertEqual(native['gamepad.ai_aim.ads_free_initial_scale'],2500)

    def test_independent_prepared_curves_and_running_binding(self):
        from desktop_app.curves import encode_points
        draft=deepcopy(self.profile)
        draft['values'].update({
            'runtime.vision.model_path':'test.engine',
            'gamepad.follow_response_curve':True,
            'gamepad.output_transfer.enabled':True,
            'gamepad.output_transfer.response_model':'output_lut',
            'gamepad.output_transfer.custom_points':encode_points([[0,0],[.5,.46],[1,1]]),
            'gamepad.output_transfer.curve_name':'Prepared C',
            'gamepad.output_transfer.deadzone':0,
        })
        draft['curve']['algorithm']='custom_lut'
        draft['curve']['definition'].update(name='Target B',points=[[0,0],[.5,.21],[1,1]])
        saved=self.call('save',draft)['profile']
        self.assertNotEqual(saved['curve_binding']['ai_points'],saved['curve_binding']['output']['custom_points'])
        # Non-actuating runtime double records the launch snapshot exactly as
        # RuntimeManager does; saving cannot rewrite running-state evidence.
        saved=self.call('start',saved)['profile']
        running=deepcopy(self.runtime.record['curve_binding'])
        self.assertEqual(running,saved['curve_binding'])
        saved['values']['gamepad.output_transfer.custom_points']='0:0;1:1'
        saved['values']['gamepad.output_transfer.curve_name']='线性 1:1'
        saved['values']['gamepad.follow_response_curve']=False
        changed=self.call('save',saved)['profile']
        self.assertEqual(changed['curve'],saved['curve'])
        self.assertEqual(self.runtime.record['curve_binding'],running)
        self.assertNotEqual(changed['curve_binding'],running)
        reopened=self.call('reload',{'id':saved['id']})
        self.assertEqual(reopened['curve_binding'],changed['curve_binding'])

    def test_generic_curve_snapshot_survives_library_changes(self):
        from desktop_app.curves import encode_points
        from desktop_app.workspace import projection, toml_text
        a=[[0,0],[.5,.25],[1,1]]
        b=[[0,0],[.5,.15],[1,1]]
        library=self.call('curve_library_save', {'name':'A','points':a})
        identifier=next(e['id'] for e in library['entries'] if e['name']=='A')
        draft=deepcopy(self.profile)
        draft['values'].update({
            'gamepad.follow_response_curve':True,
            'gamepad.output_transfer.enabled':True,
            'gamepad.output_transfer.response_model':'custom_lut',
            'gamepad.output_transfer.custom_points':encode_points(a),
            'gamepad.output_transfer.curve_name':'A',
            'gamepad.output_transfer.deadzone':0,
            'gamepad.ai_aim.body_free_initial_scale':25000,
        })
        draft['curve']['algorithm']='custom_lut'
        draft['curve']['definition'].update(name='B', points=b, translation_name='A to B')
        saved=self.call('save',draft)['profile']
        self.call('curve_library_save',{'id':identifier,'name':'A changed','points':[[0,0],[1,1]]})
        self.call('curve_library_archive',{'id':identifier})
        reopened=self.call('reload',{'id':saved['id']})
        self.assertEqual(reopened['values'],saved['values'])
        self.assertEqual(reopened['curve'],saved['curve'])
        doc=self.service.states[saved['id']][0]
        actual=self.runtime.inspect_defaults('custom',toml_text(projection(doc)))
        self.assertEqual(actual['gamepad.output_transfer.curve_name'],'A')
        self.assertEqual(actual['gamepad.output_transfer.custom_points'],encode_points(a))
        self.assertEqual(actual['gamepad.ai_aim.body_free_initial_scale'],25000)

    def test_deadzone_settings_roundtrip_and_runtime_binding(self):
        draft=deepcopy(self.profile)
        draft['values'].update({
            'gamepad.follow_response_curve':True,
            'gamepad.output_transfer.enabled':True,
            'gamepad.output_transfer.response_model':'output_lut',
            'gamepad.output_transfer.custom_points':'0:0;1:1',
            'gamepad.output_transfer.deadzone':.2,
            'gamepad.output_transfer.outer_deadzone':.1,
        })
        saved=self.call('save',draft)['profile']
        reopened=self.call('reload',{'id':saved['id']})
        for key,value in [('deadzone',.2),('outer_deadzone',.1)]:
            self.assertEqual(reopened['values']['gamepad.output_transfer.'+key],value)
            self.assertEqual(reopened['curve_binding']['output'][key],value)
        for key in ['deadzone','outer_deadzone']:
            invalid=deepcopy(reopened)
            invalid['values']['gamepad.output_transfer.'+key]=.51
            self.assertFalse(self.service.dispatch('save',invalid)['ok'])
        invalid=deepcopy(reopened)
        for key in ['deadzone','outer_deadzone']:
            invalid['values']['gamepad.output_transfer.'+key]=.5
        self.assertFalse(self.service.dispatch('save',invalid)['ok'])

    def test_library_windows_survive_profile_projection_and_export(self):
        from desktop_app.curves import curve_document, curve_runtime_mapping, encode_points, read_curve
        from desktop_app.workspace import projection, toml_text
        a = curve_document('游戏响应', [[0,0],[.5,.2],[1,1]], dict(deadzone=dict(start=.2,end=.1)))
        b = curve_document('目标', [[0,0],[1,1]], dict(deadzone=dict(start=.05,end=.02)))
        c = self.call('curve_compose', dict(base=a,target=b,name='补偿结果'))
        entries = self.call('curve_library_save', c)['entries']
        saved_curve = next(e for e in entries if e['name']==c['name'])
        self.assertEqual(saved_curve['compensation'], c['compensation'])
        export = Path(self.temp.name)/'curve.json'
        with patch.object(self.service,'_choose',return_value=str(export)):
            self.call('curve_export',c)
            self.assertEqual(self.call('curve_import'),read_curve(export))
        draft=deepcopy(self.profile)
        draft['curve']=dict(algorithm='custom_lut',definition=b)
        draft['values'].update({'gamepad.follow_response_curve':True,
            'gamepad.output_transfer.enabled':True,'gamepad.output_transfer.response_model':'output_lut',
            'gamepad.output_transfer.custom_points':encode_points(c['points']),
            'gamepad.output_transfer.curve_name':c['name'],'gamepad.output_transfer.deadzone':0,
            **{'gamepad.output_transfer.'+key:value for key,value in curve_runtime_mapping(c).items()}})
        saved=self.call('save',draft)['profile']
        doc=self.service.states[saved['id']][0]
        native=self.runtime.inspect_defaults('custom',toml_text(projection(doc)))
        for key,value in curve_runtime_mapping(c).items():
            self.assertAlmostEqual(native['gamepad.output_transfer.'+key],value,places=6)
        self.assertEqual(saved['curve_binding']['ai_mapping']['input_start'],.05)
        reopened=self.call('reload',dict(id=saved['id']))
        self.assertEqual(reopened['curve'],saved['curve'])
        self.assertEqual(reopened['curve_binding'],saved['curve_binding'])

    def test_cod_linear_reference_compensation_roundtrip(self):
        draft=deepcopy(self.profile)
        self.assertEqual(draft['values']['gamepad.output_transfer.response_model'], 'power')
        draft['values'].update({
            'gamepad.follow_response_curve':True,
            'gamepad.output_transfer.enabled':True,
            'gamepad.output_transfer.response_model':'cod_linear_legacy_lut',
            'gamepad.output_transfer.deadzone':0,
            'gamepad.output_transfer.axial':False,
        })
        saved=self.call('save',draft)['profile']
        self.assertEqual(saved['curve'],draft['curve'])
        self.assertEqual(saved['values']['gamepad.output_transfer.response_model'],'cod_linear_legacy_lut')
        self.assertEqual(saved['values']['gamepad.output_transfer.deadzone'],0)
        copied=self.call('copy',{**saved,'name':'参考补偿副本'})
        self.assertEqual(copied['values'],saved['values'])
        saved['values']['gamepad.output_transfer.response_model']='mw4_exact'
        self.assertFalse(self.service.dispatch('save',saved)['ok'])

    def test_curve_translation_persists_without_replacing_curve(self):
        path = 'gamepad.follow_response_curve'
        draft = deepcopy(self.profile)
        self.assertFalse(draft['values'][path])
        boot = self.call('bootstrap')
        draft = deepcopy(boot['profiles'][0])
        field = next(f for f in boot['fields'] if f['path'] == path)
        self.assertFalse(field['hot_reload'])
        self.assertEqual(field['group'], '响应曲线')
        draft['curve']['algorithm'] = 'cod_dynamic_legacy_lut'
        draft['curve']['definition']['points'] = boot['seeds']['cod_dynamic_legacy_lut']
        for enabled in (True, False, True):
            draft['values'][path] = enabled
            saved = self.call('save', draft)['profile']
            self.assertEqual(saved['values'][path], enabled)
            self.assertEqual(saved['curve'], draft['curve'])
            draft = saved
        reopened = WorkspaceService(self.temp.name, self.runtime, curve_source=PROJECT_ROOT)
        result = reopened.dispatch('bootstrap')['data']['profiles'][0]
        self.assertTrue(result['values'][path])
        self.assertEqual(result['curve'], draft['curve'])

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.runtime = TestRuntime()
        self.service = WorkspaceService(self.temp.name,self.runtime,curve_source=PROJECT_ROOT)
        self.profile = self.call('create',{'name':'任意场景'})

    def tearDown(self): self.temp.cleanup()

    def test_orbit_measurement_owns_output_until_finished(self):
        from desktop_app.orbit_calibration import OrbitCalibration
        options = dict(mode='ads', axis='horizontal', fov=90, ratio=.8)
        with self.assertRaises(ValueError):
            OrbitCalibration(self.runtime.executable, {**options, 'ratio': 0})
        with patch.object(self.runtime, 'begin_orbit') as create:
            self.runtime.record = {'process_id': 42}
            self.assertFalse(self.service.dispatch('orbit_begin', options)['ok'])
            create.assert_not_called()
            self.runtime.record = None
            job = create.return_value
            job.id = 'measurement'
            self.assertEqual(self.call('orbit_begin', options), {'id': job.id})
            self.assertFalse(self.service.dispatch('start', self.profile)['ok'])
            self.call('orbit_end', {'id': 'older-job'})
            job.close.assert_not_called()
            job.status.return_value = {'running': False, 'result': {'seconds': 1.34}}
            self.assertEqual(self.call('orbit_poll', {'id': job.id}), job.status.return_value)
            job.close.assert_called_once()
            self.call('orbit_begin', options)
            job.status.side_effect = ValueError('未识别到完整转圈')
            self.assertFalse(self.service.dispatch('orbit_poll', {'id': job.id})['ok'])
            self.assertIsNone(self.service.orbit)

    def test_theme_preference_defaults_and_survives_reopening(self):
        self.call('select', self.profile)
        self.assertEqual(self.call('bootstrap')['theme'], 'frosted')
        self.assertEqual(self.call('set_theme', {'theme': 'mottled'}), {'theme': 'mottled', 'custom_theme': None})
        reopened = WorkspaceService(self.temp.name, self.runtime, curve_source=PROJECT_ROOT)
        response = reopened.dispatch('bootstrap', {'selected_only': True})
        self.assertTrue(response['ok'], response.get('error'))
        bootstrap = response['data']
        self.assertEqual(bootstrap['theme'], 'mottled')
        self.assertEqual(bootstrap['selected'], self.profile['id'])
        self.assertEqual(bootstrap['profiles'][0]['values'], self.profile['values'])
        self.assertFalse(reopened.dispatch('set_theme', {'theme': 'unknown'})['ok'])
        with patch.object(reopened.preferences, 'write', side_effect=PermissionError('只读')):
            self.assertFalse(reopened.dispatch('set_theme', {'theme': 'gradient'})['ok'])
        self.assertEqual(reopened.preferences.read()['theme'], 'mottled')
        self.call('set_theme', {'theme': 'frosted'})
        self.assertEqual(reopened.dispatch('bootstrap')['data']['theme'], 'frosted')

    def test_custom_theme_persists_updates_and_can_be_cleared(self):
        self.assertFalse(self.service.dispatch('set_theme', {'theme': 'custom'})['ok'])
        options = dict(color1='686570', color2='#436970', color3='#AB759A',
                       frosted=False, transparency=34.5, highlight=60, pattern='multi', seed=14589)
        saved = self.call('set_theme', {'theme': 'custom', 'custom_theme': options})['custom_theme']
        self.assertEqual(saved, {**options, 'color1': '#686570'})
        self.assertEqual(self.call('bootstrap')['theme'], 'custom')
        for bad in ({'color1': 'red'}, {'frosted': 1}, {'transparency': 41}, {'highlight': float('nan')},
                    {'pattern': 'unknown'}, {'seed': -1}):
            result = self.service.dispatch('set_theme', {'theme': 'custom', 'custom_theme': {**options, **bad}})
            self.assertFalse(result['ok'], bad)
        self.assertEqual(self.call('set_theme', {'theme': 'gradient'})['custom_theme'], saved)
        self.assertEqual(self.call('set_theme', {'theme': 'custom'})['custom_theme'], saved)
        updated = self.call('set_theme', {'theme': 'custom', 'custom_theme': {**options, 'highlight': 33}})
        self.assertEqual(updated['custom_theme']['highlight'], 33)
        self.assertEqual(self.call('set_theme', {'theme': 'frosted', 'custom_theme': None}),
                         {'theme': 'frosted', 'custom_theme': None})
        self.assertNotIn('custom_theme', self.service.preferences.read())

    def test_old_custom_theme_restores_new_fields(self):
        self.service.preferences.write({'theme': 'custom', 'custom_theme': {
            'color1': '#686570', 'color2': '#436970', 'frosted': True, 'transparency': 9.5, 'highlight': 70,
        }})
        appearance = self.call('bootstrap')
        self.assertEqual(appearance['theme'], 'custom')
        self.assertEqual(appearance['custom_theme']['pattern'], 'mottled')
        self.assertEqual(appearance['custom_theme']['color3'], '#8C729D')
        self.assertEqual(appearance['custom_theme']['transparency'], 9.5)

    def call(self,command,p=None):
        result=self.service.dispatch(command,p)
        self.assertTrue(result['ok'],result.get('error'))
        return result['data']

    def test_manual_fire_choices_preserve_legacy_until_explicit_selection(self):
        path = 'gamepad.auto_fire.manual_fire_input'
        boot = self.call('bootstrap')
        field = next(f for f in boot['fields'] if f['path'] == path)
        self.assertEqual(field['choices'], {'RT': 'RT', 'RB': 'RB'})
        draft = deepcopy(boot['profiles'][0])
        draft['values'][path] = 'both'
        saved = self.call('save', draft)['profile']
        self.assertEqual(saved['values'][path], 'both')
        for button in ('RB', 'RT'):
            saved['values'][path] = button
            saved = self.call('save', saved)['profile']
            self.assertEqual(saved['values'][path], button)

    def test_capture_is_global_immediate_and_requires_stopped_assistant(self):
        before = deepcopy(self.profile)
        self.assertEqual(self.call('status')['capture']['state'], 'off')
        with patch('desktop_app.web_service.set_capture_enabled') as setter:
            self.call('capture', {'enabled': True})
            setter.assert_called_once_with(Path(self.temp.name).resolve(), True)
            setter.reset_mock()
            self.runtime.record = {'process_id': 123}
            result = self.service.dispatch('capture', {'enabled': False})
            self.assertFalse(result['ok'])
            self.assertIn('先停止配置', result['error'])
            setter.assert_not_called()
            self.runtime.record = None
            self.assertFalse(self.service.dispatch('capture', {'enabled': 'false'})['ok'])
            setter.assert_not_called()
        self.assertEqual(self.profile, before)

    def test_crud_independent_drafts_and_conflict(self):
        p=deepcopy(self.profile);p['values']['gamepad.assist.input_deadzone']=0
        q=self.call('copy',{**p,'name':'副本'})
        self.assertNotEqual(p['id'],q['id'])
        self.assertEqual(q['values']['gamepad.assist.input_deadzone'],0)
        saved=self.call('save',p)['profile']
        self.assertEqual(saved['values']['gamepad.assist.input_deadzone'],0)
        self.assertFalse(self.service.dispatch('save',p)['ok'])
        renamed=self.call('rename',{**saved,'name':'新的名称','values':{}})
        self.assertEqual(renamed['name'],'新的名称')
        archive=self.call('delete',renamed)
        self.assertTrue(Path(archive).is_dir())
        self.assertFalse(self.service.repo.path(p['id']).exists())
        self.assertTrue(self.service.repo.path(q['id']).exists())

    def test_new_profile_requires_explicit_model_choice(self):
        self.assertEqual(self.profile['values']['runtime.vision.model_path'],'')
        self.assertFalse(self.service.dispatch('start',self.profile)['ok'])
        self.assertEqual(self.runtime.starts,0)

    def test_directional_haptics_schema_save_reload_and_validation(self):
        fields = {f['path']: f for f in self.call('bootstrap')['fields']}
        enabled = 'gamepad.detection_haptics.enabled'
        strength = 'gamepad.detection_haptics.strength'
        for path in (enabled, strength):
            self.assertEqual(fields[path]['group'], '人物震动提醒')
            self.assertFalse(fields[path]['advanced'])
            self.assertTrue(fields[path]['hot_reload'])
        self.assertEqual(fields[strength]['scale'], 100)
        self.assertEqual(fields[strength]['unit'], '%')
        p = self.call('reload', {'id': self.profile['id']})
        self.assertFalse(p['values'][enabled])
        self.assertAlmostEqual(p['values'][strength], .24)
        p['values'].update({enabled: True, strength: .42})
        p = self.call('save', p)['profile']
        reopened = self.call('reload', {'id': p['id']})
        self.assertTrue(reopened['values'][enabled])
        self.assertAlmostEqual(reopened['values'][strength], .42)
        for value in (-.01, 1.01, float('nan')):
            bad = deepcopy(reopened); bad['values'][strength] = value
            self.assertFalse(self.service.dispatch('save', bad)['ok'])
        bad = deepcopy(reopened); bad['values'][enabled] = 'false'
        self.assertFalse(self.service.dispatch('save', bad)['ok'])

    def test_cue_offset_schema_persistence_and_native_validation(self):
        path = 'runtime.vision.cue_pickup_offset_y_px'
        field = next(f for f in self.call('bootstrap')['fields'] if f['path'] == path)
        self.assertEqual(field['group'], '目标与识别')
        self.assertEqual(field['unit'], 'px')
        self.assertFalse(field['hot_reload'])
        draft = self.call('reload', {'id': self.profile['id']})
        self.assertEqual(draft['values'][path], 40)
        for value in (10, 72.5, 512):
            draft['values'][path] = value
            saved = self.call('save', draft)['profile']
            draft = self.call('reload', {'id': saved['id']})
            self.assertEqual(draft['values'][path], value)
        for value in (-1, 0, 9.99, 513, float('nan')):
            bad = deepcopy(draft); bad['values'][path] = value
            self.assertFalse(self.service.dispatch('save', bad)['ok'])

    def test_enemy_cue_switch_is_profile_local_and_preserves_friendly_filter(self):
        path = 'runtime.vision.enemy_cue_enabled'
        other = self.call('create', {'name': '独立 cue 配置'})
        fields = {f['path']: f for f in self.call('bootstrap')['fields']}
        self.assertEqual(fields[path]['group'], '目标与识别')
        self.assertFalse(fields[path]['hot_reload'])
        draft = self.call('reload', {'id': self.profile['id']})
        self.assertTrue(draft['values'][path])
        friendly = draft['values']['runtime.vision.friendly_filter_enabled']
        for value in (False, True, False):
            draft['values'][path] = value
            saved = self.call('save', draft)['profile']
            draft = self.call('reload', {'id': saved['id']})
            self.assertEqual(draft['values'][path], value)
            self.assertEqual(draft['values']['runtime.vision.friendly_filter_enabled'], friendly)
        bad = deepcopy(draft); bad['values'][path] = 'false'
        self.assertFalse(self.service.dispatch('save', bad)['ok'])
        self.assertTrue(self.call('reload', {'id': other['id']})['values'][path])

    def test_marker_palette_schema_persistence_and_native_validation(self):
        fields = {f['path']: f for f in self.call('bootstrap')['fields']}
        enemy = 'runtime.vision.enemy_marker_color'
        friendly = 'runtime.vision.friendly_marker_color'
        for path in (enemy, friendly):
            self.assertEqual(fields[path]['group'], '目标与识别')
            self.assertFalse(fields[path]['hot_reload'])
        p = self.call('reload', {'id': self.profile['id']})
        self.assertEqual(p['values'][enemy], '#FF00FF')
        self.assertEqual(p['values'][friendly], '#00FFFF')
        p['values'].update({enemy: 'ff0000', friendly: '#00ff00'})
        saved = self.call('save', p)['profile']
        reopened = self.call('reload', {'id': saved['id']})
        self.assertEqual(reopened['values'][enemy], '#FF0000')
        self.assertEqual(reopened['values'][friendly], '#00FF00')
        for value in ('invalid', '#FFFFFF', '#000000', '#00FF00', '#10FF00'):
            bad = deepcopy(reopened); bad['values'][enemy] = value
            self.assertFalse(self.service.dispatch('save', bad)['ok'])
        self.assertEqual(self.call('reload', {'id': saved['id']})['values'][enemy], '#FF0000')

    def test_recoil_one_to_fifty_percent_matches_schema_and_persistence(self):
        field=next(f for f in self.call('bootstrap')['fields'] if f['path']=='gamepad.recoil.output_amount')
        self.assertEqual(tuple(field['limits']),(.01,.5))
        self.assertEqual(field['scale'],100)
        p=self.call('reload',{'id':self.profile['id']})
        for value in (.01,.05,.14,.5):
            p['values']['gamepad.recoil.output_amount']=value
            p=self.call('save',p)['profile']
            self.assertEqual(p['values']['gamepad.recoil.output_amount'],value)
        for value in (0,.009,.501,1):
            p['values']['gamepad.recoil.output_amount']=value
            self.assertFalse(self.service.dispatch('save',p)['ok'])

    def test_start_returns_process_identity_without_waiting_for_status_poll(self):
        p=deepcopy(self.profile)
        p['values'].update({'runtime.vision.model_path':'test.engine',
            'runtime.vision.tensor_width':480,'runtime.vision.tensor_height':384,
            'runtime.vision.capture_width':480,'runtime.vision.capture_height':384})
        result=self.call('start',p)
        self.assertEqual(result['status']['phase'],'starting')
        self.assertEqual(result['status']['record'],self.runtime.record)
        self.assertEqual(self.runtime.starts,1)

    def test_no_hidden_numeric_coercion_or_invalid_persistence(self):
        for path,value in [('gamepad.assist.input_deadzone',-.1),('runtime.vision.capture_fps',1.5),
                           ('gamepad.recoil.enabled','false'),('gamepad.ads.output_limit_x',float('nan'))]:
            with self.subTest(path=path):
                p=deepcopy(self.profile);p['values'][path]=value
                self.assertFalse(self.service.dispatch('save',p)['ok'])
                self.assertEqual(self.call('reload',{'id':p['id']})['values'],self.profile['values'])
                self.profile=self.call('reload',{'id':p['id']})

    def test_saved_state_survives_start_and_reload_failures(self):
        p=deepcopy(self.profile);p['values']['runtime.vision.model_path']='test.engine'
        self.runtime.fail_start=True
        r=self.call('start',p)
        self.assertIn('error',r);self.assertNotEqual(r['profile']['revision'],p['revision'])
        self.runtime.fail_start=False
        r=self.call('start',r['profile']);self.assertNotIn('error',r)
        self.runtime.fail_reload=True
        r['profile']['values']['gamepad.ads.output_limit_x'] = .44
        r=self.call('save',{**r['profile'],'apply':True})
        self.assertIn('error',r);self.assertIn('profile',r)

    def test_application_plan_compares_edits_to_acknowledged_runtime(self):
        draft = deepcopy(self.profile)
        draft['values']['runtime.vision.model_path'] = 'test.engine'
        draft = self.call('start', draft)['profile']
        plan = lambda: self.call('application_plan', draft)
        self.assertEqual(plan(), 'current')
        binding = 'gamepad.touch_sequence.upper'
        draft['values']['gamepad.ads.output_limit_x'] = .44
        self.assertEqual(plan(), 'apply')
        draft['values'][binding] = 'X@50'
        self.assertEqual(plan(), 'restart')
        draft['values'][binding] = ''
        self.assertEqual(plan(), 'apply')
        draft['values'][binding] = 'A@100'
        sidecar = self.service.repo.runtime_path(draft)
        before = sidecar.read_bytes()
        with patch.object(self.runtime, 'reload_config', side_effect=AssertionError):
            result = self.call('save', {**draft, 'apply': True})
            self.assertEqual(result['reload']['status'], 3)
        self.assertEqual(sidecar.read_bytes(), before)
        self.service = WorkspaceService(self.temp.name, self.runtime, curve_source=PROJECT_ROOT)
        draft = self.call('reload', {'id': draft['id']})
        self.assertEqual(plan(), 'restart')
        draft['values'][binding] = ''
        with patch.object(self.runtime, 'reload_config', return_value={'request_id': 73, 'status': 1}):
            draft = self.call('save', {**draft, 'apply': True})['profile']
        with patch.object(self.runtime, 'control_status', return_value={'request_id': 73, 'status': 1}):
            self.assertEqual(plan(), 'pending')
        with patch.object(self.runtime, 'control_status', return_value={'request_id': 73, 'status': 2}):
            self.assertEqual(plan(), 'current')
        self.runtime.record['process_created'] += 1
        self.assertEqual(plan(), 'restart')

    def test_saved_and_applied_profiles_have_distinct_storage_lifecycles(self):
        p=deepcopy(self.profile);p['values']['runtime.vision.model_path']='test.engine'
        p=self.call('start',p)['profile']
        runtime_path=self.service.repo.runtime_path(p)
        previous=runtime_path.read_bytes()
        p['values']['gamepad.ai_aim.ads_free_initial_scale']=3400.
        p=self.call('save',p)['profile']
        self.assertEqual(runtime_path.read_bytes(),previous)
        with patch.object(self.service.repo,'prepare_runtime',side_effect=OSError('CACHE_FAILED')):
            result=self.call('save',{**p,'apply':True})
        self.assertIn('配置已保存，尚未应用',result['error'])
        self.assertEqual(result['profile']['values']['gamepad.ai_aim.ads_free_initial_scale'],3400.)
        self.assertEqual(runtime_path.read_bytes(),previous)
        applied=self.call('save',{**result['profile'],'apply':True})
        self.assertEqual(applied['reload']['status'],2)
        self.assertNotEqual(runtime_path.read_bytes(),previous)

    def test_legacy_running_profile_requires_restart_without_overwriting_sidecar(self):
        p=deepcopy(self.profile);p['values']['runtime.vision.model_path']='test.engine'
        p=self.call('save',p)['profile']
        legacy=self.service.repo.legacy_runtime_path(p)
        legacy.write_bytes(b'preserved legacy runtime')
        self.runtime.record=dict(game=p['game'],profile_id=p['id'],config_path=str(legacy),
                                 process_id=123,process_created=133333333333333337)
        p['values']['gamepad.ai_aim.ads_free_initial_scale']=3400.
        result=self.call('save',{**p,'apply':True})
        self.assertEqual(result['reload']['status'],3)
        self.assertEqual(legacy.read_bytes(),b'preserved legacy runtime')
        self.assertFalse(self.service.dispatch('delete',result['profile'])['ok'])
        identity=[123,'133333333333333337']
        with patch.object(self.service.repo,'prepare_runtime',side_effect=OSError('CACHE_FAILED')):
            failed=self.call('start',{**result['profile'],'confirmed_runtime':identity})
        self.assertIn('配置已保存，启动失败',failed['error'])
        self.assertEqual(self.runtime.stops,0)
        started=self.call('start',{**failed['profile'],'confirmed_runtime':identity})
        self.assertEqual(self.runtime.stops,1)
        self.assertEqual(Path(started['status']['record']['config_path']),self.service.repo.runtime_path(p))
        self.assertEqual(legacy.read_bytes(),b'preserved legacy runtime')

    def test_model_failure_does_not_stop_or_save(self):
        self.runtime.record={'game':'custom','process_id':1,'process_created':133333333333333337,'config_path':'other.toml'}
        p=deepcopy(self.profile);p['values']['runtime.vision.model_path']='broken.engine'
        self.assertFalse(self.service.dispatch('start',p)['ok'])
        self.assertEqual(self.runtime.stops,0)
        self.assertEqual(self.service.states[p['id']][2],p['revision'])

    def test_restart_confirmation_preserves_64_bit_identity(self):
        p=deepcopy(self.profile);p['values']['runtime.vision.model_path']='test.engine'
        self.runtime.record={'game':'custom','process_id':1,'process_created':133333333333333337,'config_path':'other.toml'}
        r=self.call('start',p)
        self.assertEqual(r['needs_restart'],[1,'133333333333333337'])
        self.assertEqual(self.runtime.stops,0)
        r=self.call('start',{**p,'confirmed_runtime':r['needs_restart']})
        self.assertEqual(self.runtime.stops,1);self.assertEqual(self.runtime.starts,1)

    def test_external_edit_is_not_overwritten(self):
        path=self.service.repo.path(self.profile['id'])
        external=path.read_bytes()+b'\n';path.write_bytes(external)
        self.assertFalse(self.service.dispatch('save',self.profile)['ok'])
        self.assertEqual(path.read_bytes(),external)

    def test_bootstrap_reads_once_and_keeps_snapshot_conflict_protection(self):
        path=self.service.repo.path(self.profile['id'])
        read=self.service.repo.read
        original=path.read_bytes()
        external=original+b'\n'
        def changing_file(candidate):
            snapshot=read(candidate)
            path.write_bytes(external)
            return snapshot
        with patch.object(self.service.repo,'read',side_effect=changing_file) as reader:
            loaded=self.call('bootstrap')['profiles'][0]
        self.assertEqual(reader.call_count,1)
        self.assertEqual(self.service.states[loaded['id']][1],original)
        self.assertFalse(self.service.dispatch('save',loaded)['ok'])
        self.assertEqual(path.read_bytes(),external)
        # Explicit reload must still read the current file and establish a new revision.
        reloaded=self.call('reload',{'id':loaded['id']})
        self.assertNotEqual(loaded['revision'],reloaded['revision'])
        self.call('save',reloaded)

    def test_bootstrap_preserves_valid_profiles_and_reports_corrupt_files(self):
        bad=self.service.repo.path('p_'+'0'*32)
        bad.write_bytes(b'{broken')
        with patch.object(self.service.repo,'read',wraps=self.service.repo.read) as reader:
            boot=self.call('bootstrap')
        self.assertEqual(reader.call_count,2)
        self.assertEqual([p['id'] for p in boot['profiles']],[self.profile['id']])
        self.assertEqual(len(boot['errors']),1)
        self.assertIn(bad.name,boot['errors'][0])
        self.assertEqual(bad.read_bytes(),b'{broken')

    def test_selected_profile_opens_before_catalog_without_losing_its_revision(self):
        current=self.call('create',{'name':'正在编辑'})
        self.call('select',current)
        with patch.object(self.service.repo,'read',wraps=self.service.repo.read) as reader:
            boot=self.call('bootstrap',{'selected_only':True})
            self.assertTrue(boot['profiles_pending'])
            self.assertEqual([item['id'] for item in boot['profiles']],[current['id']])
            reader.assert_called_once_with(self.service.repo.path(current['id']))
        current=boot['profiles'][0]
        current['values']['gamepad.ads.output_limit_x']=.47
        saved=self.call('save',current)['profile']
        with patch.object(self.service.repo,'read',wraps=self.service.repo.read) as reader:
            rest=self.call('profile_catalog',{'selected':current['id']})
            reader.assert_called_once_with(self.service.repo.path(self.profile['id']))
        self.assertEqual(rest['order'],[self.profile['id'],current['id']])
        self.assertEqual([item['id'] for item in rest['profiles']],[self.profile['id']])
        self.assertEqual(self.call('save',saved)['profile']['values']['gamepad.ads.output_limit_x'],.47)

    def test_reset_recovers_invalid_draft(self):
        p=deepcopy(self.profile);p['values']['runtime.vision.capture_fps']=''
        reset=self.call('reset',p)
        self.assertEqual(reset['values'],self.profile['values'])
        self.assertEqual(reset['revision'],self.profile['revision'])

    def test_real_geometry_and_custom_curve_roundtrip(self):
        p=deepcopy(self.profile)
        result=self.call('geometry',dict(values=p['values'],height=22,pose='standing',offset=[0,0],mode='follow'))
        self.assertEqual(result['stick'],(0.,0.))
        p['curve']['algorithm']='custom_lut';p['curve']['definition']['points']=[[0,0],[.4,.25],[1,1]]
        saved=self.call('save',p)['profile']
        text=self.call('raw',saved)
        restored=self.call('raw_apply',{**saved,'text':text})
        self.assertEqual(restored['curve'],saved['curve'])
        self.assertEqual(restored['revision'],saved['revision'])

    def test_near_point_preview_uses_only_active_stage(self):
        values = dict(self.profile['values'])
        def preview(mode):
            return self.call('geometry', dict(values=values, height=22, pose='standing',
                                             offset=[4, 0], mode=mode))['stick']
        values['gamepad.bodylock.minimum_position_stick'] = 0.
        values['gamepad.bodylock.arrival_radius_px'] = 4.
        ads, follow = preview('acquire'), preview('follow')
        values['gamepad.bodylock.arrival_radius_px'] = 16.
        self.assertEqual(preview('acquire'), ads)
        self.assertGreater(preview('follow')[0], 0)
        self.assertLess(preview('follow')[0], follow[0])
        follow = preview('follow')
        values['gamepad.ads.minimum_position_stick'] = 0.
        values['gamepad.ads.arrival_radius_px'] = 64.
        self.assertNotEqual(preview('acquire'), ads)
        self.assertEqual(preview('follow'), follow)

    def test_preview_contract_is_sufficient_and_preserves_validation(self):
        values=self.profile['values']
        paths=self.call('bootstrap')['geometry_fields']
        projected={path: values[path] for path in paths}
        self.assertLess(len(projected),len(values))
        for mode in ('acquire','follow'):
            for pose in ('standing','crouching','wide'):
                p=dict(height=22,pose=pose,offset=[70,-30],mode=mode)
                self.assertEqual(self.call('geometry',dict(p,values=values)),
                                 self.call('geometry',dict(p,values=projected)))
        for path in paths:
            invalid={**projected,path:''}
            # Inputs specific to the other mode are validated when that mode is used.
            results=[self.service.dispatch('geometry',dict(values=invalid,height=22,
                pose='standing',offset=[70,0],mode=mode)) for mode in ('acquire','follow')]
            self.assertTrue(any(not result['ok'] for result in results),path)

    def test_pose_bounds_and_motion_reuse_static_native_preview(self):
        import random
        rng=random.Random(20261117)
        for mode in ('acquire','follow'):
            for pose,aspect in [('standing',672/1650),('crouching',742/1066),('wide',1716/545),('run_left',707/977),('run_right',743/987)]:
                p=dict(values=self.profile['values'],height=rng.choice([1,22,60,90]),pose=pose,
                       body_aspect=aspect,offset=[70,rng.uniform(-100,100)],mode=mode)
                path=self.call('geometry',{**p,'motion':True})
                self.assertAlmostEqual(path['body_width']/path['body_height'],aspect)
                self.assertEqual(len(path['samples']),161)
                for index in [0,80,160,*rng.sample(range(161),5)]:
                    sample=path['samples'][index]
                    single=self.call('geometry',{**p,'offset':[sample['x'],p['offset'][1]]})
                    self.assertEqual(sample['stick'],single['stick'])
                    for field in ('aim','region','radius','follow_radius','admission'):
                        self.assertEqual(path[field],single[field])
        self.assertEqual(self.runtime.starts,0)
        self.assertEqual(self.call('reload',{'id':self.profile['id']})['values'],self.profile['values'])

    def test_preview_rejects_invalid_scenario_inputs(self):
        p=dict(values=self.profile['values'],height=22,pose='standing',offset=[70,0],mode='acquire')
        for change in ({'body_aspect':0},{'body_aspect':6},{'body_aspect':float('nan')},{'pose':'unknown'},{'mode':'unknown'}):
            self.assertFalse(self.service.dispatch('geometry',{**p,**change})['ok'])

    def test_unexposed_raw_parameters_survive_save(self):
        # This valid native parameter has no visible form control.
        text=self.call('raw',self.profile)
        text=text.replace('[runtime.vision]', '[runtime.vision]\nrequire_isotropic_resize = false')
        draft=self.call('raw_apply',{**self.profile,'text':text})
        self.assertFalse(draft['config']['runtime']['vision']['require_isotropic_resize'])
        saved=self.call('save',draft)['profile']
        reopened=self.call('reload',{'id':saved['id']})
        self.assertFalse(reopened['config']['runtime']['vision']['require_isotropic_resize'])

    def test_model_dimension_proposal_does_not_save(self):
        draft=deepcopy(self.profile);draft['values']['runtime.vision.model_path']='test.engine'
        draft['values']['runtime.vision.tensor_width']=640
        result=self.call('start',draft)
        self.assertEqual(result['needs_model_sync']['runtime.vision.tensor_width'],480)
        self.assertEqual(self.runtime.starts,0)
        self.assertEqual(self.service.states[draft['id']][2],draft['revision'])

    def test_delete_current_runtime_is_rejected(self):
        p=self.profile
        self.runtime.record={'game':p['game'],'config_path':str(self.service.repo.runtime_path(p)),'process_id':1}
        self.assertFalse(self.service.dispatch('delete',p)['ok'])
        self.assertTrue(self.service.repo.path(p['id']).is_file())


if __name__=='__main__': unittest.main()
