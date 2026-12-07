# ============================================================================
#  scripts/run_phase2.ps1  —— 复现第 2 部分（步骤 4–6）的全部图与验证
# ============================================================================
#  用法：
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase2.ps1
#
#  产物：
#      ../renders/step4_shadow_left/right.ppm
#      ../renders/step5_mirror.ppm / _off / _lamp_low / _lamp_high
#      ../renders/step6_glass_ior100/150.ppm
#      单元测试 + phase2 图像验证
# ============================================================================

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Renders = Join-Path $RaytracerRoot "..\renders"
$BuildScript = Join-Path $PSScriptRoot "build.ps1"

# 选一个能 import numpy+Pillow 的 Python（PATH 里可能有多个）。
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

    Write-Host ">>> step 4: point light + hard shadow (move the light)"
    Invoke-Raytracer render --scene shadow --light-x -4 --width 800 --height 450 `
        --out "$Renders\step4_shadow_left.ppm" --threads 4
    Invoke-Raytracer render --scene shadow --light-x 4 --width 800 --height 450 `
        --out "$Renders\step4_shadow_right.ppm" --threads 4

    Write-Host ">>> step 5: mirror reflection, on/off and lamp movement"
    Invoke-Raytracer render --scene mirror --width 800 --height 450 --spp 2 `
        --out "$Renders\step5_mirror.ppm" --threads 4
    Invoke-Raytracer render --scene mirror --width 800 --height 450 --spp 2 --mirror 0 `
        --out "$Renders\step5_mirror_off.ppm" --threads 4
    Invoke-Raytracer render --scene mirror --width 800 --height 450 --spp 2 --lamp-y 1.2 `
        --out "$Renders\step5_mirror_lamp_low.ppm" --threads 4
    Invoke-Raytracer render --scene mirror --width 800 --height 450 --spp 2 --lamp-y 2.0 `
        --out "$Renders\step5_mirror_lamp_high.ppm" --threads 4

    Write-Host ">>> step 6: solid glass sphere, IOR 1.0 vs 1.5"
    Invoke-Raytracer render --scene glass --ior 1.0 --width 800 --height 450 --spp 2 `
        --out "$Renders\step6_glass_ior100.ppm" --threads 4
    Invoke-Raytracer render --scene glass --ior 1.5 --width 800 --height 450 --spp 2 `
        --out "$Renders\step6_glass_ior150.ppm" --threads 4

    Write-Host ">>> unit tests"
    & ".\build\rt_selftest.exe"
    if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

    Write-Host ">>> verify images"
    & $Python scripts\verify.py png "$Renders\step4*.ppm" "$Renders\step5*.ppm" "$Renders\step6*.ppm"
    if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }
    & $Python scripts\verify.py phase2 --renders $Renders
    if ($LASTEXITCODE -ne 0) { throw "phase2 verification failed" }
}
finally {
    Pop-Location
}
