$ErrorActionPreference = "Continue"
$compiler = ".\taintc.exe"
$passed = 0
$failed = 0

Write-Host "=== Running OK tests ==="
foreach ($f in Get-ChildItem "tests\ok\*.tl" | Sort-Object Name) {
    $out = & $compiler $f.FullName 2>&1
    if ($LASTEXITCODE -eq 0) {
        Write-Host "[PASS] ok/$($f.Name)"
        $passed++
    } else {
        Write-Host "[FAIL] ok/$($f.Name) (expected exit 0, got $LASTEXITCODE)"
        Write-Host $out
        $failed++
    }
}

Write-Host "`n=== Running BAD tests ==="
foreach ($f in Get-ChildItem "tests\bad\*.tl" | Sort-Object Name) {
    $out = & $compiler $f.FullName 2>&1
    if ($LASTEXITCODE -ne 0) {
        Write-Host "[PASS] bad/$($f.Name)"
        $passed++
    } else {
        Write-Host "[FAIL] bad/$($f.Name) (expected non-zero exit, got 0)"
        $failed++
    }
}

Write-Host "`n=== Feature checks ==="
# 1. Interpreter --run on bool_logic.tl
$runOut = (& $compiler --run tests\ok\bool_logic.tl 2>&1) -join "`n"
if ($LASTEXITCODE -eq 0 -and $runOut.Trim() -eq "42") {
    Write-Host "[PASS] --run bool_logic.tl == 42"
    $passed++
} else {
    Write-Host "[FAIL] --run bool_logic.tl (got '$runOut')"
    $failed++
}

# 2. Redundant sanitizer warning
$warnOut = (& $compiler tests\ok\redundant_warn.tl 2>&1) -join "`n"
if ($LASTEXITCODE -eq 0 -and $warnOut -match "redundant 'sanitize_sql'") {
    Write-Host "[PASS] redundant sanitizer warning"
    $passed++
} else {
    Write-Host "[FAIL] redundant sanitizer warning (got '$warnOut')"
    $failed++
}

# 3. RISC-V backend output
$rvOut = (& $compiler --dump-riscv tests\ok\bool_logic.tl 2>&1) -join "`n"
if ($LASTEXITCODE -eq 0 -and $rvOut -match "\.globl main" -and $rvOut -match "ecall") {
    Write-Host "[PASS] --dump-riscv generates RV32IM assembly"
    $passed++
} else {
    Write-Host "[FAIL] --dump-riscv"
    $failed++
}

# 4. JSON output for HTML viewer
$jsonOut = (& $compiler --dump-json tests\bad\loop_leak.tl 2>&1) -join "`n"
try {
    $parsed = $jsonOut | ConvertFrom-Json
    if ($parsed.violations.Count -eq 1 -and $parsed.blocks.Count -ge 4) {
        Write-Host "[PASS] --dump-json valid JSON with loop_leak violation"
        $passed++
    } else {
        Write-Host "[FAIL] --dump-json unexpected structure"
        $failed++
    }
} catch {
    Write-Host "[FAIL] --dump-json invalid JSON: $_"
    $failed++
}

Write-Host "`nSummary: $passed passed, $failed failed"
if ($failed -gt 0) { exit 1 } else { exit 0 }
