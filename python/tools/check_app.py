"""Ordinary app checks: configuration, native behavior, and isolated WebView2 UI.

python python/tools/check_app.py [--scope config|gui|all] [--build] [--full]
No application profiles, gameplay output, input desktop or mouse are modified.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import os
from pathlib import Path
import shutil
import subprocess
import sys
import time

from app_check_cases import (AREA_PATHS, direct_checks, impacted_areas, read_index, registered_cases,
                             select_cases, working_changes)

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'python'))
from desktop_app.test_desktop import run_isolated


def cmake_tool(name):
    installed = shutil.which(name)
    if installed:
        return installed
    cmake = shutil.which('cmake')
    if cmake:
        sibling = Path(cmake).with_name(name + '.exe')
        if sibling.is_file():
            return str(sibling)
    bundled = next(iter(Path(os.environ['ProgramFiles']).glob(
        f'Microsoft Visual Studio/2022/*/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/{name}.exe')), None)
    if not bundled:
        raise RuntimeError(f'{name} not found; install the native build tools first.')
    return str(bundled)


@contextmanager
def timed_stage(name):
    started = time.perf_counter()
    print(f'[Check] {name}', flush=True)
    try:
        yield
    finally:
        print(f'[Timing] {name}: {time.perf_counter() - started:.3f}s', flush=True)


def run_native_boundaries(native, jobs, cases):
    suites = {}
    for case in cases:
        suites.setdefault(case.suite, []).append(case.name)

    def run_suite(suite):
        runner = 'cod_native_base_tests.exe' if suite.startswith('Base') else 'cod_native_functional_tests.exe'
        for case in suites[suite]:
            subprocess.check_call([str(native / runner), '--case', f'{suite}.{case}',
                                   '--artifacts', str(ROOT / 'runs/app-checks/native' / suite / case)],
                                  cwd=ROOT, stdout=sys.stdout, stderr=sys.stderr,
                                  creationflags=subprocess.CREATE_NO_WINDOW)

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        list(pool.map(run_suite, suites))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--scope', choices=('config','gui','all'), default='all')
    parser.add_argument('--build', action='store_true', help='Build Release runtime and ordinary native test runners first.')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--inventory', action='store_true', help='Print the discovered case, tier, related areas and source as TSV.')
    mode.add_argument('--full', action='store_true', help='Run all indexed product boundaries.')
    mode.add_argument('--area', nargs='+', choices=sorted(AREA_PATHS), help='Core plus the selected areas and their integration checks.')
    mode.add_argument('--changed', nargs='*', metavar='PATH', help='Select by path; omit paths to inspect staged, unstaged and new files.')
    parser.add_argument('--list', action='store_true', help='Print the selected indexed checks without running them.')
    parser.add_argument('--jobs', type=int, default=3, help='Concurrent native test suites (default: 3; use 1 for serial timing).')
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    if args.scope != 'all' and (args.area or args.changed is not None or args.list or args.inventory):
        parser.error('index options require the default scope')
    started = time.perf_counter()
    environment = os.environ.copy()
    environment['PYTHONPATH'] = str(ROOT / 'python') + os.pathsep + environment.get('PYTHONPATH','')
    os.environ['PYTHONPATH'] = environment['PYTHONPATH']
    native = ROOT / 'native/build/Release'
    if args.build:
        with timed_stage('native build'):
            subprocess.check_call([cmake_tool('cmake'), '--build', str(ROOT/'native/build'), '--config','Release','--target',
                'cod_native_runtime','cod_native_base_tests','cod_native_functional_tests','--parallel','6'],
                cwd=ROOT, stdout=sys.stdout, stderr=sys.stderr, creationflags=subprocess.CREATE_NO_WINDOW)
    if args.scope == 'all':
        index = read_index()
        if args.inventory:
            entries = {(c.suite, c.name): c for c in index}
            print('suite\tcase\ttier\tareas\tregistration_source')
            for source, registered in sorted(registered_cases(ROOT), key=lambda item: (item[1].suite, item[1].name)):
                case = entries.pop((registered.suite, registered.name), registered)
                print(case.suite, case.name, case.tier, ','.join(sorted(case.areas)),
                      source.relative_to(ROOT).as_posix(), sep='\t')
            if entries:
                raise ValueError(f'Indexed tests missing from discovery: {sorted(entries)}')
            return 0
        paths = []
        areas = set(args.area) if args.area else None
        full = args.full
        if args.changed is not None:
            paths = args.changed or working_changes(ROOT)
            areas, unknown = impacted_areas(paths, ROOT)
            if unknown:
                print('[Check] full product coverage for unmapped paths:', ', '.join(unknown), flush=True)
                full, areas = True, None
        if areas is not None:
            print('[Check] areas:', ', '.join(sorted(areas | {'core'})), flush=True)
        cases = select_cases(index, full, areas)
        if paths:
            known = {(case.suite, case.name) for case in cases}
            cases.extend(case for case in direct_checks(ROOT, paths) if (case.suite, case.name) not in known)
        native_cases = [case for case in cases if case.native]
        desktop_cases = [case for case in cases if not case.native and case.suite != 'WebView2']
        smoke = any(case.suite == 'WebView2' for case in cases)
        print(f'[Check] {len(native_cases)} native, {len(desktop_cases)} desktop, {int(smoke)} WebView2', flush=True)
        if args.list:
            for case in cases:
                print(f'{case.suite}.{case.name}')
            return 0
    if args.scope in ('config','all'):
        with timed_stage('native tests'):
            if args.scope == 'all':
                run_native_boundaries(native, args.jobs, native_cases)
            else:
                for executable,suite in (('cod_native_base_tests.exe','BaseContracts'),
                                         ('cod_native_functional_tests.exe','FeatureAutoFireAndMarker')):
                    subprocess.check_call([str(native/executable),'--artifacts',str(ROOT/'runs/app-checks/native'),
                        '--suite',suite], cwd=ROOT, env=environment, stdout=sys.stdout, stderr=sys.stderr,
                        creationflags=subprocess.CREATE_NO_WINDOW)
    if args.scope == 'config':
        with timed_stage('configuration tests'):
            subprocess.check_call([sys.executable,'-m','unittest','discover','-s','python/tests','-p','test_desktop_app.py'],
                                  cwd=ROOT, env=environment, stdout=sys.stdout, stderr=sys.stderr,
                                  creationflags=subprocess.CREATE_NO_WINDOW)
    elif args.scope == 'gui' or desktop_cases:
        with timed_stage('desktop tests'):
            desktop_args = ['discover', '-s', 'python/tests', '-p', 'test_desktop*.py']
            if args.scope == 'all':
                desktop_args = [f'python.tests.test_desktop_{case.suite}.test_{case.name}'
                                for case in desktop_cases]
            status = run_isolated(['-m', 'unittest', *desktop_args], cwd=ROOT, timeout=120)
        if status:return status
    if args.scope == 'gui' or (args.scope == 'all' and smoke):
        with timed_stage('WebView2 smoke'):
            status = run_isolated(['python/tools/benchmarks/desktop_web_host_smoke.py'], cwd=ROOT, timeout=90)
        if status:return status
    print(f'App checks completed: scope={args.scope}; GUI checks use a private Windows desktop.')
    print(f'[Timing] total: {time.perf_counter() - started:.3f}s')
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except subprocess.CalledProcessError as error:raise SystemExit(error.returncode)
    except subprocess.TimeoutExpired as error:
        print(f'App check timed out after {error.timeout}s: {error.cmd}', file=sys.stderr)
        raise SystemExit(1)
