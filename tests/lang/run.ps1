# Run the Flint language v0.1 test corpus.
param(
    [string]$Flintc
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

$casesRoot = $PSScriptRoot
$passed = 0
$failed = 0

foreach ($file in Get-ChildItem -LiteralPath (Join-Path $casesRoot 'check') -Filter '*.fl' | Sort-Object Name) {
    $output = (& $Flintc --check $file.FullName 2>&1 | Out-String).Trim()
    if ($LASTEXITCODE -ne 0) {
        $failed++
        Write-Host "[FAIL] check $($file.Name)"
        Write-Host $output
    } else {
        $passed++
        Write-Host "[PASS] check $($file.Name)"
    }
}

foreach ($file in Get-ChildItem -LiteralPath (Join-Path $casesRoot 'fail') -Filter '*.fl' | Sort-Object Name) {
    $expectedPath = [IO.Path]::ChangeExtension($file.FullName, '.expected')
    if (-not (Test-Path -LiteralPath $expectedPath)) {
        throw "missing expected file: $expectedPath"
    }
    $expected = (Get-Content -LiteralPath $expectedPath -Raw).Trim()
    $output = (& $Flintc --check $file.FullName 2>&1 | Out-String).Trim()
    if ($LASTEXITCODE -ne 1 -or $output -notmatch [regex]::Escape($expected)) {
        $failed++
        Write-Host "[FAIL] fail $($file.Name)"
        Write-Host "  expected: $expected"
        Write-Host "  output:   $output"
    } else {
        $passed++
        Write-Host "[PASS] fail $($file.Name)"
    }
}

Write-Host "[lang] $passed passed, $failed failed"
if ($failed -ne 0) { exit 1 }
exit 0
