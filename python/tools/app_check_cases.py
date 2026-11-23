"""Map changed project paths to the indexed app contracts that consume them."""
import csv
from dataclasses import dataclass
from fnmatch import fnmatchcase
from pathlib import Path
import subprocess
import unittest


# Overlapping patterns select the union. Shared orchestration, build files and unseen
# source paths fall back to the complete product check.
AREA_PATHS = {
    'vision': ('native/vision_native/*target*', 'native/vision_native/*cue*',
               'native/runtime_app/vision_controller_adapter*', 'native/runtime_app/selection_execution*',
               'native/controller_native/target_coordinator*'),
    'capture': ('native/vision_native/*dxgi*', 'native/vision_native/*preprocess*',
                'native/vision_native/*engine*', 'native/vision_native/*readback*',
                'native/vision_native/*resize*', 'native/runtime_app/vision_service*',
                'native/runtime_app/viewport*', 'python/tests/test_desktop_model_inspection.py'),
    'ads': ('native/controller_native/ads_*', 'native/controller_native/aim_scope*',
            'python/desktop_app/ads_geometry.py', 'python/tests/test_desktop_ads_geometry.py'),
    'follow': ('native/controller_native/bodylock_*', 'native/controller_native/response_model_aim_solver*',
               'native/controller_native/aim_dynamics_shaper*', 'native/controller_native/target_coordinator*',
               'native/runtime_app/vision_controller_adapter*'),
    'manual': ('native/controller_native/*intent*', 'native/controller_native/*manual*',
               'native/controller_native/*stick_transfer*', 'native/controller_native/transfer_*',
               'native/runtime_app/manual_relay*', 'python/desktop_app/curve*.py',
               'python/tests/test_desktop_*curve*.py'),
    'devices': ('native/controller_native/*ds4*', 'native/controller_native/sdl_*',
                'native/controller_native/io_recovery*', 'native/controller_native/virtual_gamepad*',
                'native/runtime_app/manual_relay*', 'python/desktop_app/legacy_hidhide_cleanup.py',
                'python/tests/test_desktop_legacy_hidhide_cleanup.py'),
    'actions': ('native/controller_native/auto_fire*', 'native/controller_native/touchpad*',
                'native/controller_native/*recoil*', 'native/recoil_native/*',
                'native/controller_native/weapon_recognizer*', 'native/runtime_app/*haptics*',
                'native/runtime_app/person_detection_gesture*'),
    'config': ('config*.toml', 'native/controller_native/runtime_config*',
               'native/controller_native/editable_parameters.json', 'native/runtime_app/runtime_reload*',
               'python/desktop_app/workspace.py', 'python/desktop_app/profiles.py',
               'python/desktop_app/curve*.py', 'python/desktop_app/settings.py',
               'python/tests/test_desktop_workspace.py', 'python/tests/test_desktop_*curve*.py',
               'python/tests/test_desktop_control_protocol.py'),
    'desktop': ('python/desktop_app/web_ui/*', 'python/desktop_app/web_host.py',
                'python/desktop_app/window_frame.py', 'python/desktop_app/gui.py',
                'python/tests/test_desktop_isolation.py', 'python/tools/benchmarks/desktop_web_host_smoke.py'),
    'diagnostics': ('native/runtime_app/*telemetry*', 'native/runtime_app/*trace*',
                    'native/runtime_app/*frame_rate*', 'native/runtime_app/ads_*',
                    'tools/long_capture/*', 'python/desktop_app/long_capture.py',
                    'python/desktop_app/frame_rates.py', 'python/tests/test_desktop_frame_rates.py'),
}


@dataclass(frozen=True)
class Case:
    tier: str
    areas: frozenset
    suite: str
    name: str

    @property
    def native(self):
        return self.suite.startswith(('Base', 'Feature'))


def read_index():
    with Path(__file__).with_suffix('.tsv').open(encoding='utf-8', newline='') as stream:
        rows = csv.DictReader(stream, delimiter='\t')
        cases = [Case(r['tier'], frozenset(r['areas'].split(',')), r['suite'], r['case']) for r in rows]
    seen = set()
    for case in cases:
        key = (case.suite, case.name)
        if (key in seen or not all(key) or case.tier not in ('daily', 'full')
                or case.areas.difference(AREA_PATHS, {'core'})):
            raise ValueError(f'Invalid or duplicate app test index entry: {case}')
        seen.add(key)
    if not cases:
        raise ValueError('Empty app test index')
    return cases


def working_changes(root):
    paths = set()
    for args in (('diff', 'HEAD', '--name-only', '--no-renames', '-z'),
                 ('ls-files', '--others', '--exclude-standard', '-z')):
        output = subprocess.check_output(['git', *args], cwd=root)
        paths.update(p.decode('utf-8') for p in output.split(b'\0') if p)
    return sorted(paths)


def impacted_areas(paths, root):
    selected = set()
    unmatched = []
    for path in paths:
        # Use lexical paths so deleted files and both sides of renames still route.
        absolute = Path(path)
        if absolute.is_absolute():
            try:
                path = absolute.relative_to(root).as_posix()
            except ValueError:
                unmatched.append(path)
                continue
        name = Path(path).as_posix().lower()
        matches = {area for area, patterns in AREA_PATHS.items()
                   if any(fnmatchcase(name, pattern.lower()) for pattern in patterns)}
        if matches:
            selected.update(matches)
        elif not (name.endswith('.md') or name.startswith('.agent-context/')):
            unmatched.append(path)
    return selected, unmatched


def select_cases(index, full, areas):
    if areas is None:
        return [case for case in index if full or case.tier == 'daily']
    return [case for case in index if case.areas.intersection(areas | {'core'})]


def registered_cases(root, *, native=True, desktop=True):
    """Read the test runners' own discovery results, without executing test bodies."""
    if native:
        for runner in ('base', 'functional'):
            exe = root / 'native/build/Release' / f'cod_native_{runner}_tests.exe'
            lines = subprocess.check_output([exe, '--list-sources'], encoding='utf-8').splitlines()
            for line in lines:
                source, identifier = line.split('\t')
                suite, name = identifier.split('.', 1)
                yield Path(source), Case('specialist', frozenset(), suite, name)
    if desktop:
        loader = unittest.TestLoader()
        pending = list(loader.discover(str(root / 'python/tests'), 'test_desktop*.py'))
        if loader.errors:
            raise RuntimeError('\n'.join(loader.errors))
        while pending:
            test = pending.pop()
            if isinstance(test, unittest.TestSuite):
                pending.extend(test)
                continue
            module, cls, method = test.id().rsplit('.', 2)
            suite = module.removeprefix('test_desktop_') + '.' + cls
            yield root / 'python/tests' / (module + '.py'), Case('specialist', frozenset(), suite, method.removeprefix('test_'))
        yield root / 'python/tools/benchmarks/desktop_web_host_smoke.py', Case(
            'specialist', frozenset(), 'WebView2', 'desktop_web_host_smoke')


def direct_checks(root, paths):
    owners = set()
    for path in paths:
        source = (root / path).resolve()
        owners.add(source)
        if source.suffix.lower() in ('.cpp', '.h', '.cu'):
            owners.add(source.with_name(source.stem + '_tests.cpp'))
    native = any(p.is_relative_to(root / 'native') for p in owners)
    desktop = any(p.is_relative_to(root / 'python/tests') or p.name == 'desktop_web_host_smoke.py'
                  for p in owners)
    return [case for source, case in registered_cases(root, native=native, desktop=desktop)
            if source in owners]
