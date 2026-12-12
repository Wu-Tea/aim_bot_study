"""Shared form schema and configuration type/range checks."""
import math
from .parameter_catalog import CATALOG, PARAMETERS, CATALOG_FIELDS, HOT_FIELDS, configured_value, validate_relationships
from .parameter_help import HELP_TEXT, DISPLAY_UNITS

# path, label, type, fallback, allowed values/range
SEQUENCE_KEYS = {
    'A': 'A / ×', 'B': 'B / ○', 'X': 'X / □', 'Y': 'Y / △',
    'LB': 'LB / L1', 'RB': 'RB / R1', 'LT': 'LT / L2', 'RT': 'RT / R2',
    'L3': 'L3', 'R3': 'R3', 'UP': '方向上', 'DOWN': '方向下',
    'LEFT': '方向左', 'RIGHT': '方向右', 'BACK': 'Back / Share', 'START': 'Start / Options',
}
GAME_FIELDS = [
    ('gamepad.touch_sequence.upper', '触摸板右上区', str, '', None),
    ('gamepad.touch_sequence.lower', '触摸板右下区', str, '', None),
    ('gamepad.touch_sequence.upper_repeat', '右上区按住循环', bool, False, None),
    ('gamepad.touch_sequence.lower_repeat', '右下区按住循环', bool, False, None),
    ('gamepad.touch_sequence.gap_ms', '两步之间的间隔', int, 50, (1, 5000)),
    ('runtime.vision.enabled', '启用 AI 瞄准辅助', bool, True, None),
    ('gamepad.follow_response_curve', '跟随当前曲线转译', bool, False, None),
    ('runtime.vision.model_path', '识别模型', str, '', None),
    ('runtime.vision.enemy_marker_color', '敌方标识颜色', str, '#FF00FF', None),
    ('runtime.vision.enemy_cue_enabled', '用敌方头顶标识辅助', bool, True, None),
    ('runtime.vision.friendly_marker_color', '友方标识颜色', str, '#00FFFF', None),
    ('runtime.vision.friendly_filter_enabled', '排除友方目标', bool, True, None),
    ('gamepad.enemy_mark.enabled', '自动标记敌人', bool, True, None),
    ('runtime.vision.target_height_ratio', '瞄点位置（从框顶向下）', float, .35, (.01, .99)),
    ('runtime.vision.target_wide_low_height_ratio', '宽矮目标瞄点（从框顶向下）', float, .65, (.01, .99)),
    ('runtime.vision.cue_pickup_offset_y_px', '仅有标识时瞄点下移', float, 40.0, (10, 512)),
    ('gamepad.aim_response_curve.algorithm', 'AI 响应曲线', str, 'linear', ('linear', 'cod_dynamic_legacy_lut', 'custom_lut')),
    ('gamepad.aim_response_curve.custom_points', '自定义曲线控制点', str, '', None),
    ('gamepad.ads.strength_scale', '定位抓取横向倍率', float, 1.0, (0, 3)),
    ('gamepad.ads.vertical_strength_scale', '定位抓取纵向倍率', float, 1.0, (0, 3)),
    ('gamepad.ai_aim.hipfire_multiplier', '腰射 AI 力度倍率', float, 1.0, (0, 3)),
    ('gamepad.ai_aim.body_free_initial_scale', '腰射', float, 0.0, (0, None)),
    ('gamepad.ai_aim.body_vertical_initial_scale', '腰射垂直', float, 0.0, (0, None)),
    ('gamepad.ai_aim.ads_free_initial_scale', '开镜', float, 0.0, (0, None)),
    ('gamepad.ai_aim.ads_vertical_initial_scale', '开镜垂直', float, 0.0, (0, None)),
    ('gamepad.recoil.enabled', '开火自动压枪', bool, True, None),
    ('gamepad.recoil.feedback_amount', '开镜压枪力度', float, .2, (0, 1)),
    ('gamepad.recoil.hipfire_multiplier', '腰射压枪力度', float, 1.0, (0, 1)),
    ('gamepad.output_transfer.enabled', '游戏响应补偿', bool, False, None),
    ('gamepad.output_transfer.response_model', '游戏响应模型', str, 'power', ('power', 'cod_linear_legacy_lut', 'custom_lut', 'output_lut')),
    ('gamepad.output_transfer.custom_points', '基准曲线数据', str, '', None),
    ('gamepad.output_transfer.curve_name', '基准曲线名称', str, '', None),
    ('gamepad.output_transfer.deadzone', '起点死区', float, .16, (0, .5)),
    ('gamepad.output_transfer.outer_deadzone', '终点死区', float, 0., (0, .5)),
    ('gamepad.output_transfer.input_start', '曲线映射 input_start', float, 0., (0, 1)),
    ('gamepad.output_transfer.input_end', '曲线映射 input_end', float, 0., (0, 1)),
    ('gamepad.output_transfer.output_start', '曲线映射 output_start', float, 0., (0, 1)),
    ('gamepad.output_transfer.output_end', '曲线映射 output_end', float, 0., (0, 1)),
    ('gamepad.output_transfer.axial', '轴向死区补偿', bool, False, None),
    ('gamepad.output_transfer.game_exponent', '游戏响应指数', float, 1.0, (1, 3)),
    ('gamepad.auto_fire.fire_output', '自动开火按键', str, 'RB', ('RT', 'RB')),
    ('gamepad.auto_fire.manual_fire_input', '手动开火按键', str, 'both', ('both', 'RT', 'RB')),
]
GAME_FIELDS += CATALOG_FIELDS
MOUSE_RESPONSE = {'mouse.' + item['key']: item for item in CATALOG['mouse_response']}
GAME_FIELDS += [(key, meta['label'], float, float(meta['default']), (meta['min'], meta['max']))
                for key, meta in MOUSE_RESPONSE.items()]
GAME_FIELDS += [
    ('mouse.independent_response', '独立调节定位与跟随', bool, False, None),
    ('mouse.dpi', '鼠标 DPI', float, 1200., (0, None)),
    ('mouse.sensitivity', '游戏灵敏度', float, 5., (0, None)),
    ('mouse.fov', '水平视野角', float, 104., (0, 180)),
    ('mouse.ads_multiplier', '开镜灵敏度倍率', float, 1., (0, None)),
    ('mouse.speed', '辅助速度', float, 2., (0.5, 3)),
    ('mouse.breakaway', '手动脱离倍率', float, 4., (1, 8)),
    ('mouse.bodylock_deadzone', '手动微动过滤', float, 0.5, (0, 0.9)),
    ('mouse.bodylock_range_px', '跟随基础半径', float, 180., (0, 2048)),
    ('mouse.bodylock_accel_ms', '加速时间', float, 40., (0, 250)),
    ('mouse.bodylock_decel_ms', '减速时间', float, 25., (0, 250)),
    ('mouse.bodylock_point_tolerance_px', '跟随容差', float, 3., (0, 16)),
    ('mouse.recoil_enabled', '开火补偿', bool, True, None),
    ('mouse.recoil_require_ads', '仅开镜时补偿', bool, True, None),
    ('mouse.recoil_counts_per_second', '补偿速度', float, 30., (0, 10000)),
    ('mouse.log_enabled', '详细记录', bool, True, None),
    ('mouse.log_max_mb', '单次记录上限', int, 2048, (1, 65536)),
]
GAME_FIELDS.append(('gamepad.detection_haptics.enabled', '发现目标震动提醒', bool, False, None))
COMMON_FIELDS = [
    ('runtime.profile', '性能档位', str, 'legacy', ('legacy', 'balanced', 'performance', 'low_latency')),
    ('runtime.vision.capture_fps', '识别帧率上限', int, 200, (1, 1000)),
    ('runtime.vision.idle_capture_fps', '待机识别帧率', int, 60, (1, 240)),
    ('runtime.vision.capture_width', '采集宽度', int, 640, (32, 8192)),
    ('runtime.vision.capture_height', '采集高度', int, 512, (32, 8192)),
    ('runtime.vision.tensor_width', '模型输入宽度', int, 480, (32, 8192)),
    ('runtime.vision.tensor_height', '模型输入高度', int, 384, (32, 8192)),
    ('runtime.input.auto_detect', '自动选择手柄', bool, True, None),
    ('runtime.input.controller_index', 'XInput 手柄编号', int, 0, (0, 3)),
    ('runtime.input.device_id', '输入手柄', str, '', None),
    ('runtime.input.device_name', '手柄名称', str, '', None),
    ('runtime.telemetry.enabled', '记录控制日志', bool, False, None),
    ('runtime.performance.enabled', '记录性能摘要', bool, False, None),
]

CHOICE_LABELS = {
    'power': '死区 / 幂函数', 'cod_linear_legacy_lut': 'COD 线性',
    'legacy': '原生默认',
    'custom_lut': '自定义曲线', 'output_lut': '手柄转译曲线',
    'linear': '线性 1:1', 'cod_dynamic_legacy_lut': 'COD 动态',
    'both': 'RT 或 RB', 'balanced': '均衡', 'performance': '性能优先',
    'low_latency': '低延迟', 'pascal_balanced': 'Pascal 显卡均衡',
}

# Display semantics shared by labels, entries, units and validation. Native
# storage keeps normalized fractions; users never enter ambiguous 0..1 values.
DISPLAY_FIELDS = {
    **MOUSE_RESPONSE,
    'mouse.independent_response': {'help': '当前为$value。开启后使用本页的范围、速度上限和响应时间。关闭后恢复旧版鼠标计算方式，保留独立参数。'},
    'mouse.dpi': {'help': '鼠标实际 DPI 为 $value。填写每圈距离时用它换算移动计数，不修改硬件设置。'},
    'mouse.sensitivity': {'help': '每圈距离为 0 时，按灵敏度 $value 和默认转动系数 0.0066°/计数估算。不同游戏的灵敏度单位可能不同，实测距离优先。'},
    'mouse.fov': {'unit': '°', 'help': '按 16∶9 的水平视野角 $value 估算中心响应，其他宽高比保持垂直视野角。'},
    'mouse.ads_multiplier': {'unit': '×', 'help': '开镜转动角度按腰射的 $value 换算，再按开镜视野角估计屏幕位移。开镜校准后优先使用校准结果。'},
    'mouse.speed': {'unit': '×', 'help': '辅助移动速度按 $value 缩放，不改变手动移动速度。'},
    'mouse.breakaway': {'unit': '×', 'help': '单轴手动速度超过基础响应的 $value 时，整次移动保留原始计数。不可低于辅助速度。'},
    'mouse.bodylock_deadzone': {'unit': '%', 'display_scale': 100, 'help': '跟随时按轴过滤小幅手动抖动，阈值为脱离速度的 $value。设为 0% 关闭。'},
    'mouse.bodylock_range_px': {'unit': 'px', 'help': '按目标大小调整 $value 的基础半径。设为 0 沿用行为设置，否则至少 16 px。'},
    'mouse.bodylock_accel_ms': {'unit': 'ms', 'help': '从静止加速到最大速度用时 $value。设为 0 沿用行为设置，否则至少 1 ms。'},
    'mouse.bodylock_decel_ms': {'unit': 'ms', 'help': '从最大速度减速到静止用时 $value。设为 0 沿用行为设置，否则至少 1 ms。'},
    'mouse.bodylock_point_tolerance_px': {'unit': 'px', 'help': '水平和垂直方向分别允许 $value 的位置误差。设为 0 沿用行为设置。'},
    'mouse.recoil_enabled': {'help': '开火时的向下移动补偿当前为$value。'},
    'mouse.recoil_require_ads': {'help': '当前为$value。关闭后，腰射开火也使用相同的补偿速度。'},
    'mouse.recoil_counts_per_second': {'unit': '计数/秒', 'help': '开火补偿启用时，按 $value 向下移动。'},
    'mouse.log_enabled': {'help': '当前为$value。启用时按控制周期写入独立的本次运行日志。'},
    'mouse.log_max_mb': {'unit': 'MB', 'help': '每次运行最多记录 $value 的控制明细。旧日志会保留。'},
    'runtime.vision.target_height_ratio': {'label':'瞄点位置（从框顶向下）','display_scale':100,'unit':'%'},
    'runtime.vision.cue_pickup_offset_y_px': {'unit':'px'},
    'runtime.vision.target_wide_low_height_ratio': {'label':'宽矮目标瞄点（从框顶向下）','display_scale':100,'unit':'%'},
    'gamepad.recoil.feedback_amount': {'label':'开镜压枪力度','display_scale':100,'unit':'%'},
    'gamepad.recoil.hipfire_multiplier': {'label':'腰射压枪力度','display_scale':100,'unit':'%'},
    'gamepad.output_transfer.deadzone': {'label':'起点死区','display_scale':100,'unit':'%'},
    'gamepad.output_transfer.outer_deadzone': {'label':'终点死区','display_scale':100,'unit':'%'},
    'gamepad.ai_aim.hipfire_multiplier': {'label':'腰射辅助增益','unit':'×'},
    'gamepad.output_transfer.game_exponent': {'label':'游戏响应指数'},
}

for _prior in ('body_free_initial_scale', 'ads_free_initial_scale', 'body_vertical_initial_scale', 'ads_vertical_initial_scale'):
    DISPLAY_FIELDS['gamepad.ai_aim.' + _prior] = {'unit':'px/s'}


def field_presentation(path):
    result = {**PARAMETERS.get(path, {}), **DISPLAY_FIELDS.get(path, {}), **DISPLAY_UNITS.get(path, {})}
    result['hot_reload'] = path in HOT_FIELDS
    if path in HELP_TEXT:
        result['help'] = HELP_TEXT[path]
    if path == 'gamepad.touch_sequence.gap_ms':
        result.update(unit='ms', help='上一步松开后，等待 $value 再按下下一键。')
    return result


def field_value(field, raw):
    _, label, kind, _, limits = field
    if field[0] in ('gamepad.touch_sequence.upper', 'gamepad.touch_sequence.lower'):
        if not isinstance(raw, str):
            raise ValueError(f'{label}的按键序列包含无效按键。')
        for step in raw.split(',') if raw else ():
            key, sep, delay = step.partition('@')
            if key not in SEQUENCE_KEYS:
                raise ValueError(f'{label}的按键序列包含无效按键。')
            if sep and (not delay.isascii() or not delay.isdecimal() or int(delay) > 5000):
                raise ValueError(f'{label}的步骤等待须为 0 至 5000 ms 的整数。')
    try:
        value = bool(raw) if kind is bool else kind(raw)
    except (ValueError, TypeError):
        raise ValueError(f'“{label}”的输入格式不正确。') from None
    if kind in (float, int) and (not math.isfinite(value) or (value < limits[0] or (limits[1] is not None and value > limits[1]))):
        scale=field_presentation(field[0]).get('display_scale',1)
        unit=field_presentation(field[0]).get('unit','')
        raise ValueError(f'“{label}”应为不小于 {limits[0]*scale:g} 的有限数值。' if limits[1] is None else f'“{label}”应在 {limits[0]*scale:g}～{limits[1]*scale:g}{unit} 之间。')
    if kind is str and limits and value not in limits:
        raise ValueError(f'“{label}”的选项无效。')
    if field[0] in ('mouse.dpi','mouse.sensitivity','mouse.ads_multiplier') and value <= 0:
        raise ValueError(f'“{label}”必须大于 0。')
    if field[0] == 'mouse.fov' and not 0 < value < 180:
        raise ValueError('水平视野角必须大于 0° 且小于 180°。')
    if field[0] == 'mouse.bodylock_range_px' and 0 < value < 16:
        raise ValueError('跟随基础半径应为 0 或至少 16 px。')
    if field[0] in ('mouse.bodylock_accel_ms','mouse.bodylock_decel_ms') and 0 < value < 1:
        raise ValueError(f'“{label}”应为 0 或至少 1 ms。')
    if field[0].endswith('_marker_color'):
        import re
        if not re.fullmatch(r'#?[0-9a-fA-F]{6}', value):
            raise ValueError(f'“{label}”应为六位 HEX，例如 #FF00FF。')
        value = '#' + value.lstrip('#').upper()
    if field[0].endswith('_initial_scale') and value != 0 and value < 80:
        raise ValueError(f'“{label}”应为 0（继承）或不小于 80 的有限数值。')
    if field[0].endswith('custom_points') and value:
        from .curves import decode_points
        decode_points(value)
    return value


def validate_fields(document, games):
    from .settings import effective, lookup
    for game in games:
        data = effective(document, game)
        if lookup(data, 'gamepad.aim_response_curve.algorithm') == 'custom_lut':
            from .curves import decode_points
            decode_points(lookup(data, 'gamepad.aim_response_curve.custom_points', ''))
        for field in GAME_FIELDS + COMMON_FIELDS:
            value = configured_value(data, field[0])
            if value is None:
                continue
            kind = field[2]
            valid_type = type(value) in (int, float) if kind is float else type(value) is kind
            if not valid_type:
                raise ValueError(f'{game} 的“{field[1]}”配置类型不正确。')
            field_value(field, value)
        validate_relationships(data)
        if lookup(data, 'mouse.breakaway', 4) < lookup(data, 'mouse.speed', 2):
            raise ValueError('手动脱离倍率不能低于辅助速度。')
        if lookup(data, 'mouse.ads_arrival_radius_px', 8) > lookup(data, 'mouse.ads_pickup_radius_px', 150):
            raise ValueError('鼠标定位完成半径不能大于定位基础半径。')
        if lookup(data, 'gamepad.output_transfer.deadzone', .16) + lookup(data, 'gamepad.output_transfer.outer_deadzone', 0.) >= 1:
            raise ValueError('起点死区与终点死区之和必须小于 100%，请保留有效输入区间。')

        from .curves import curve_window
        for section in ('aim_response_curve', 'output_transfer'):
            mapping = lookup(data, 'gamepad.' + section, {})
            for side in ('input', 'output'):
                curve_window({'window': dict(start=mapping.get(side+'_start', 0), end=mapping.get(side+'_end', 0))}, 'window')
