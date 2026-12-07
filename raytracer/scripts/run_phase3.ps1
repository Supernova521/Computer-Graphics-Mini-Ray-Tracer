# ============================================================================
#  scripts/run_phase3.ps1  —— 复现第 3 部分（步骤 7–8）的全部图与基准
# ============================================================================
#  用法：
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase3.ps1
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase3.ps1 -Quick
#
#  产物：
#      ../renders/step7_checker_{bvh,brute}.ppm
#      ../renders/step7_hand_{bvh,brute}.ppm
#      ../renders/step7_handarray{4,16}_bvh.ppm
#      ../renders/step8_env_rot{0,90,180}.ppm
#      ../renders/env_equirect.ppm
#      ../renders/bench_bvh.csv
# ============================================================================

param(
    [switch]$Quick
)

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Renders = Join-Path $RaytracerRoot "..\renders"
$BuildScript = Join-Path $PSScriptRoot "build.ps1"
$EnvHdr = Join-Path $RaytracerRoot "assets\studio_small_01_1k.hdr"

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

    Write-Host ">>> step 7: BVH vs brute-force (checker)"
    Invoke-Raytracer render --scene checker --width 800 --height 450 --spp 1 --seed 7 `
        --bvh 1 --out "$Renders\step7_checker_bvh.ppm" --threads 4
    Invoke-Raytracer render --scene checker --width 800 --height 450 --spp 1 --seed 7 `
        --out "$Renders\step7_checker_brute.ppm" --threads 4

    Write-Host ">>> step 7: Hand-1 mesh, BVH vs brute-force (640x480)"
    Invoke-Raytracer render --scene hand --width 640 --height 480 `
        --bvh 1 --out "$Renders\step7_hand_bvh.ppm" --threads 4
    if (-not $Quick) {
        Invoke-Raytracer render --scene hand --width 640 --height 480 `
            --out "$Renders\step7_hand_brute.ppm" --threads 4
    }

    Write-Host ">>> step 7: 4 / 16 hand arrays with BVH"
    Invoke-Raytracer render --scene handarray --hands 4 --width 640 --height 480 --spp 1 `
        --bvh 1 --out "$Renders\step7_handarray4_bvh.ppm" --threads 4
    Invoke-Raytracer render --scene handarray --hands 16 --width 640 --height 480 --spp 1 `
        --bvh 1 --out "$Renders\step7_handarray16_bvh.ppm" --threads 4

    Write-Host ">>> step 7: 1/4/16 hands ray benchmark"
    if ($Quick) {
        Invoke-Raytracer bench --hands "1,4,16" --rays 1024 --reps 1 `
            --csv "$Renders\bench_bvh_quick.csv"
    } else {
        Invoke-Raytracer bench --hands "1,4,16" --rays 4096 --reps 5 `
            --csv "$Renders\bench_bvh.csv"
    }

    Write-Host ">>> step 8: HDR environment"
    Invoke-Raytracer envdump --env $EnvHdr --out "$Renders\env_equirect.ppm"
    Invoke-Raytracer render --scene envsphere --width 800 --height 450 --spp 2 `
        --env $EnvHdr --env-rotation 0 `
        --out "$Renders\step8_env_rot0.ppm" --threads 4
    Invoke-Raytracer render --scene envsphere --width 800 --height 450 --spp 2 `
        --env $EnvHdr --env-rotation 90 `
        --out "$Renders\step8_env_rot90.ppm" --threads 4
    Invoke-Raytracer render --scene envsphere --width 800 --height 450 --spp 2 `
        --env $EnvHdr --env-rotation 180 `
        --out "$Renders\step8_env_rot180.ppm" --threads 4

    Write-Host ">>> unit tests"
    & ".\build\rt_selftest.exe"
    if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

    Write-Host ">>> verify images"
    & $Python scripts\verify.py png "$Renders\step7*.ppm" "$Renders\step8*.ppm" "$Renders\env_equirect.ppm"
    if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }
    $verifyFlags = @()
    if ($Quick) { $verifyFlags += "--quick" }
    & $Python scripts\verify.py phase3 --renders $Renders @verifyFlags
    if ($LASTEXITCODE -ne 0) { throw "phase3 verification failed" }
}
finally {
    Pop-Location
}
