# Build the Flint language front end and run the language test corpus.
param(
    [string]$CC
)

$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$build = Join-Path $root 'build'
$srcDir = Join-Path $root 'src'
$exeName = if ($IsWindows) { 'flintc.exe' } else { 'flintc' }
$exe = Join-Path $build $exeName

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
    foreach ($name in @('cc', 'gcc', 'clang')) {
        $command = Get-Command -Name $name -CommandType Application -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($command) { return $command.Source }
    }
    $roots = @()
    if ($env:LOCALAPPDATA) {
        $roots += (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages')
    }
    $roots += @(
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
    throw "No C compiler found."
}

$compiler = Find-CCompiler -Explicit $CC
New-Item -ItemType Directory -Force -Path $build | Out-Null
$sources = @(Get-ChildItem -LiteralPath $srcDir -Filter '*.c' | Sort-Object Name | ForEach-Object { $_.FullName })
if ($sources.Count -eq 0) { throw "No C sources found in $srcDir" }

$arguments = @('-std=c11', '-O2', '-Wall', '-Wextra', '-o', $exe) + $sources
& $compiler @arguments
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $exe)) {
    throw "front end build failed ($LASTEXITCODE)"
}
Write-Host "[flintc] front end built: $exe"

& (Join-Path $root 'tests/lang/run.ps1') -Flintc $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& (Join-Path $root 'tests/codegen/run.ps1') -Flintc $exe -CC $compiler
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
exit 0
