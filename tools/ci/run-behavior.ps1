param(
    [Parameter(Mandatory)][string]$Runner,
    [Parameter(Mandatory)][string]$Base,
    [string]$Artifacts = 'runs/dev-behavior'
)
$ErrorActionPreference = 'Stop'
$manifest = 'tools/ci/dev-behavior.txt'
$baseFiles = git ls-tree --name-only $Base -- $manifest
if ($LASTEXITCODE -ne 0) { throw "Cannot inspect base revision $Base" }
$cases = @(Get-Content -LiteralPath $manifest)
if ($baseFiles -contains $manifest) {
    $previous = git show "${Base}:$manifest"
    if ($LASTEXITCODE -ne 0) { throw "Cannot read the base behavior list" }
    $cases += $previous
}
$cases = @($cases | Sort-Object -Unique)
if (!$cases.Count) { throw 'Empty behavior list' }
foreach ($case in $cases) {
    if ($case -notmatch '^Base\w+\.\w+$') { throw "Invalid case: $case" }
    & $Runner --case $case --artifacts (Join-Path $Artifacts $case)
    if ($LASTEXITCODE -ne 0) { throw "Behavior check failed: $case" }
}
