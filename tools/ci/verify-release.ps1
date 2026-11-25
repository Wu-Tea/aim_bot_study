param([Parameter(Mandatory)][string]$Base)
$ErrorActionPreference = 'Stop'
# Run from a fresh worktree. SDKs and the Python environment belong to the worker.
if (Test-Path native/build) { throw 'Release validation requires a fresh native/build directory' }
$cm = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (!$cm) {
    $cm = (Get-ChildItem "${env:ProgramFiles}/Microsoft Visual Studio/2022/*/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" | Select-Object -First 1).FullName
}
foreach ($name in 'TensorRT_ROOT','CUDA_PATH','NATIVE_OPENCV_ROOT','SDL2_DLL','VIGEM_CLIENT_DLL','AIM_CI_OPENCV_DLL') {
    $value = [Environment]::GetEnvironmentVariable($name)
    if (!$value -or !(Test-Path -LiteralPath $value)) { throw "Missing worker dependency: $name" }
}
$env:PATH = "$env:CUDA_PATH/bin;$env:TensorRT_ROOT/bin;$env:PATH"
$configure = @('-S','native','-B','native/build','-A','x64','-DNATIVE_ENABLE_VIGEM=ON',
    '-DNATIVE_ADS_SCENE_MOTION=ON',"-DNATIVE_OPENCV_ROOT=$env:NATIVE_OPENCV_ROOT",
    "-DTensorRT_ROOT=$env:TensorRT_ROOT","-DCUDAToolkit_ROOT=$env:CUDA_PATH",
    "-DSDL2_DLL=$env:SDL2_DLL","-DViGEmClient_DLL=$env:VIGEM_CLIENT_DLL")
& $cm @configure
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cm --build native/build --config Release --target cod_native_runtime cod_native_base_tests cod_native_functional_tests -- /m:1
if ($LASTEXITCODE) { exit $LASTEXITCODE }
Copy-Item -LiteralPath $env:AIM_CI_OPENCV_DLL -Destination native/build/Release/
# The fixture registers its virtual pad with the shipped SDL instance. A second
# loaded copy at the SDK input path has a separate device list.
$env:SDL2_DLL = (Resolve-Path native/build/Release/SDL2.dll).Path
$env:VIGEM_CLIENT_DLL = (Resolve-Path native/build/Release/ViGEmClient.dll).Path
Push-Location python/desktop_app/web_ui
try {
    npm.cmd ci --no-audit --no-fund
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
    npm.cmd run build
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
} finally { Pop-Location }

# The full product index also protects desktop and runtime cases across renames/deletions.
$index = 'python/tools/app_check_cases.tsv'
$previous = git show "${Base}:$index"
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$current = Import-Csv $index -Delimiter "`t" | ForEach-Object { "$($_.suite).$($_.case)" }
foreach ($row in ($previous | ConvertFrom-Csv -Delimiter "`t")) {
    $id = "$($row.suite).$($row.case)"
    if ($current -cnotcontains $id) { throw "Base product contract missing: $id" }
}
& ./tools/ci/run-behavior.ps1 -Runner ./native/build/Release/cod_native_base_tests.exe -Base $Base
& $cm -S tests/bo7_l2_timeline_20261125 -B runs/bank-build -A x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cm --build runs/bank-build --config Release
if ($LASTEXITCODE) { exit $LASTEXITCODE }
python tests/behavior_bank/run.py --suite simulation --bo7-build runs/bank-build/Release --out runs/behavior-bank/simulation
if ($LASTEXITCODE) { exit $LASTEXITCODE }
python python/tools/check_app.py --full
exit $LASTEXITCODE
