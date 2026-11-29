# ===========================================================================
# Build the C seed compiler and run the first smoke test.
#
# The seed is compiled by a host C compiler. That compiler is the stage-0
# seed; there is no project-specific assembly seed.
# ===========================================================================
param(
    [string]$CC
)

$ErrorActionPreference = 'Stop'
if (-not $IsWindows) {
    throw "The C seed currently emits PE32+ and can only run its smoke test on Windows. Use build-lang.sh or build-lang.ps1 for the portable front end."
}
$root = $PSScriptRoot
$build = Join-Path $root 'build'
$source = Join-Path $root 'bootstrap\flintc0.c'
$seedExe = Join-Path $build 'flintc0.exe'
$smoke = Join-Path $root 'tests\smoke.fl'
$sample = Join-Path $build 'smoke.exe'

function Find-CCompiler {
    param([string]$Explicit)

    if ($Explicit) {
        if (-not (Test-Path -LiteralPath $Explicit)) {
            throw "CC does not exist: $Explicit"
        }
        return (Resolve-Path -LiteralPath $Explicit).Path
    }

    if ($env:CC) {
        if (-not (Test-Path -LiteralPath $env:CC)) {
            throw "CC points to a missing file: $env:CC"
        }
        return (Resolve-Path -LiteralPath $env:CC).Path
    }

    foreach ($name in @('gcc', 'clang')) {
        $command = Get-Command -Name $name -CommandType Application -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($command) { return $command.Source }
    }

    $roots = @(
        (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages'),
        'C:\Program Files\WinLibs',
        'C:\msys64\mingw64',
        'C:\mingw64',
        'C:\MinGW'
    )
    foreach ($rootPath in $roots) {
        if (-not (Test-Path -LiteralPath $rootPath)) { continue }
        $found = Get-ChildItem -LiteralPath $rootPath -Filter 'gcc.exe' -Recurse -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($found) { return $found.FullName }
    }

    throw @"
No C compiler found.
Install GCC/Clang or set CC to the absolute path of a C compiler.
"@
}

$compiler = Find-CCompiler -Explicit $CC
New-Item -ItemType Directory -Force -Path $build | Out-Null

Write-Host "[flintc0] C compiler: $compiler"
& $compiler -std=c11 -O2 -Wall -Wextra -o $seedExe $source
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $seedExe)) {
    throw "C seed build failed ($LASTEXITCODE)"
}
Write-Host "[flintc0] seed compiler built: $seedExe"

& $seedExe $smoke $sample
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $sample)) {
    throw "C seed failed to compile smoke.fl ($LASTEXITCODE)"
}

& $sample
$exitCode = $LASTEXITCODE
if ($exitCode -ne 20) {
    throw "smoke test returned $exitCode, expected 20"
}
Write-Host "[smoke] exit code 20"
exit 0