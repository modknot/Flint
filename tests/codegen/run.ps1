# Compile Flint sources with the C backend, build the generated C, and run it.
param(
    [string]$Flintc,
    [string]$CC
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Flintc) {
    $exeName = if ($IsWindows) { 'flintc.exe' } else { 'flintc' }
    $Flintc = Join-Path $root "build/$exeName"
}
if (-not (Test-Path -LiteralPath $Flintc)) {
    throw "flintc not found: $Flintc"
}

if (-not $CC) {
    foreach ($name in @('cc', 'gcc', 'clang')) {
        $command = Get-Command -Name $name -CommandType Application -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($command) { $CC = $command.Source; break }
    }
}
if (-not $CC -or -not (Test-Path -LiteralPath $CC)) {
    throw "C compiler not found for codegen tests"
}

$casesRoot = $PSScriptRoot
$workRoot = Join-Path $root 'build/codegen'
New-Item -ItemType Directory -Force -Path $workRoot | Out-Null
$exeSuffix = if ($IsWindows) { '.exe' } else { '' }
$passed = 0
$failed = 0

foreach ($file in Get-ChildItem -LiteralPath $casesRoot -Filter '*.fl' | Sort-Object Name) {
    $name = [IO.Path]::GetFileNameWithoutExtension($file.Name)
    $expectedPath = Join-Path $casesRoot "$name.exit"
    if (-not (Test-Path -LiteralPath $expectedPath)) {
        throw "missing expected exit file: $expectedPath"
    }
    $expected = [int](Get-Content -LiteralPath $expectedPath -Raw).Trim()
    $cPath = Join-Path $workRoot "$name.c"
    $exePath = Join-Path $workRoot "$name$exeSuffix"

    $emitOutput = (& $Flintc --emit-c $file.FullName $cPath 2>&1 | Out-String).Trim()
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "[FAIL] codegen $($file.Name) (emit-c)"
        Write-Host $emitOutput
        continue
    }

    $ccOutput = (& $CC -std=c11 -O2 -Wall -Wextra -o $exePath $cPath 2>&1 | Out-String).Trim()
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "[FAIL] codegen $($file.Name) (cc)"
        Write-Host $ccOutput
        continue
    }

    & $exePath
    $actual = $LASTEXITCODE
    if ($actual -ne $expected) {
        $failed++
        Write-Host "[FAIL] codegen $($file.Name)"
        Write-Host "  expected exit $expected, got $actual"
    } else {
        $passed++
        Write-Host "[PASS] codegen $($file.Name)"
    }
}

Write-Host "[codegen] $passed passed, $failed failed"
if ($failed -ne 0) { exit 1 }
exit 0
