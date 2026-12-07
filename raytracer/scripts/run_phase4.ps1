# ============================================================================
#  scripts/run_phase4.ps1  —— 复现第 4 部分（步骤 9–11）的全部图与验证
# ============================================================================
#  用法：
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase4.ps1
#
#  产物：
#      ../renders/step9_rough{012,035,065}.ppm
#      ../renders/step10_spp{1,4,16,64}.ppm/.pfm
#      ../renders/step10_repro_{a,b,c}.ppm
#      ../renders/step11_point.ppm
#      ../renders/step11_area_s1_m4.ppm
#      ../renders/step11_area_size{050,150}.ppm
#      ../renders/step11_m{1,4,16,64}.ppm/.pfm
# ============================================================================

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Renders = Join-Path $RaytracerRoot "..\renders"
$BuildScript = Join-Path $PSScriptRoot "build.ps1"

function Resolve-Python {
    $candidates = @()
    $cmd = Get-Command python -All -ErrorAction SilentlyContinue
    if ($cmd) {
        $candidates += ($cmd | ForEach-Object { $_.Source })
    }
    $candidates += "python"
    foreach ($p in $candidates) {
        $oldPref = $ErrorActionPreference
        $ErrorActionPreference = "SilentlyContinue"
        & $p -c "import numpy, PIL" 2>&1 | Out-Null
        $code = $LASTEXITCODE
        $ErrorActionPreference = $oldPref
        if ($code -eq 0) { return $p }
    }
    throw "no Python with numpy+Pillow found"
}

& powershell -ExecutionPolicy Bypass -File $BuildScript
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$Python = Resolve-Python
New-Item -ItemType Directory -Force -Path $Renders | Out-Null

Push-Location $RaytracerRoot
try {
    $Exe = ".\build\night_rt.exe"
    function Invoke-Raytracer {
        & $Exe @args
        if ($LASTEXITCODE -ne 0) { throw "raytracer failed: $args" }
    }

    Write-Host ">>> step 9: copper ring roughness 0.12 / 0.35 / 0.65"
    foreach ($r in @("0.12", "0.35", "0.65")) {
        $tag = $r.Replace(".", "")
        Invoke-Raytracer render --scene metal --roughness $r --width 800 --height 450 `
            --spp 4 --bvh 1 --out "$Renders\step9_rough$tag.ppm" --threads 4
    }

    Write-Host ">>> step 10: spp 1/4/16/64 (glass star lines, fixed seed)"
    foreach ($s in @(1, 4, 16, 64)) {
        Invoke-Raytracer render --scene glass --ior 1.5 --width 800 --height 450 `
            --spp $s --seed 1234 --threads 4 `
            --out "$Renders\step10_spp$s.ppm" --pfm "$Renders\step10_spp$s.pfm"
    }

    Write-Host ">>> step 10: reproducibility (same seed, 1 vs 4 threads)"
    Invoke-Raytracer render --scene glass --ior 1.5 --width 400 --height 225 `
        --spp 8 --seed 999 --threads 1 --out "$Renders\step10_repro_a.ppm"
    Invoke-Raytracer render --scene glass --ior 1.5 --width 400 --height 225 `
        --spp 8 --seed 999 --threads 4 --out "$Renders\step10_repro_b.ppm"
    Invoke-Raytracer render --scene glass --ior 1.5 --width 400 --height 225 `
        --spp 8 --seed 1000 --threads 4 --out "$Renders\step10_repro_c.ppm"

    Write-Host ">>> step 11: point light vs rectangular area light"
    Invoke-Raytracer render --scene area --width 800 --height 450 --spp 4 --bvh 1 `
        --out "$Renders\step11_point.ppm" --threads 4
    Invoke-Raytracer render --scene area --width 800 --height 450 --spp 4 --bvh 1 `
        --area 1 --area-samples 4 `
        --out "$Renders\step11_area_s1_m4.ppm" --threads 4

    Write-Host ">>> step 11: light size 0.5 / 1.5 (same total power)"
    Invoke-Raytracer render --scene area --width 800 --height 450 --spp 8 --bvh 1 `
        --area 1 --area-samples 16 --light-size 0.5 `
        --out "$Renders\step11_area_size050.ppm" --threads 4
    Invoke-Raytracer render --scene area --width 800 --height 450 --spp 8 --bvh 1 `
        --area 1 --area-samples 16 --light-size 1.5 `
        --out "$Renders\step11_area_size150.ppm" --threads 4

    Write-Host ">>> step 11: light samples M = 1 / 4 / 16 / 64"
    foreach ($m in @(1, 4, 16, 64)) {
        Invoke-Raytracer render --scene area --width 640 --height 360 --spp 8 --seed 777 `
            --bvh 1 --area 1 --area-samples $m --threads 4 `
            --out "$Renders\step11_m$m.ppm" --pfm "$Renders\step11_m$m.pfm"
    }

    Write-Host ">>> unit tests"
    & ".\build\rt_selftest.exe"
    if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

    Write-Host ">>> verify images"
    & $Python scripts\verify.py png "$Renders\step9*.ppm" "$Renders\step10*.ppm" "$Renders\step11*.ppm"
    if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }
    & $Python scripts\verify.py phase4 --renders $Renders
    if ($LASTEXITCODE -ne 0) { throw "phase4 verification failed" }
}
finally {
    Pop-Location
}
