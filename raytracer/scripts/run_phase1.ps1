# ============================================================================
#  scripts/run_phase1.ps1  —— 复现第 1 部分（步骤 1–3）的全部图与验证
# ============================================================================
#  用法：
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase1.ps1
#      powershell -ExecutionPolicy Bypass -File scripts\run_phase1.ps1 -SkipHand
#
#  产物：
#      ../renders/step1_direction.ppm / _yaw35.ppm
#      ../renders/step2_sphere_normals_16x9.ppm / _9x16.ppm
#      ../renders/step3_checker*.ppm / .pfm
#      ../renders/step3_hand.ppm
#      ../renders/*.png（由 verify.py 转换）
# ============================================================================

param(
    [switch]$SkipHand,
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Renders = Join-Path $RaytracerRoot "..\renders"
$BuildScript = Join-Path $PSScriptRoot "build.ps1"

# 本机 PATH 里可能有多个 Python（例如 miniconda 没有 numpy/Pillow）。
# 这里逐个尝试 `Get-Command python -All` 列出的解释器，选第一个能
# 成功导入 numpy 与 PIL 的，避免脚本换台机器就失败。
function Resolve-Python {
    $candidates = @()
    $cmd = Get-Command python -All -ErrorAction SilentlyContinue
    if ($cmd) {
        $candidates += ($cmd | ForEach-Object { $_.Source })
    }
    # 兜底：直接调用 PATH 中的 python。
    $candidates += "python"
    foreach ($p in $candidates) {
        # 失败的候选解释器会往 stderr 打印 Traceback；临时关闭 Stop 行为，
        # 只根据退出码判断，避免第一个候选失败就终止整个脚本。
        $oldPref = $ErrorActionPreference
        $ErrorActionPreference = "SilentlyContinue"
        & $p -c "import numpy, PIL" 2>&1 | Out-Null
        $code = $LASTEXITCODE
        $ErrorActionPreference = $oldPref
        if ($code -eq 0) {
            return $p
        }
    }
    throw "no Python with numpy+Pillow found; pass a working interpreter to scripts/verify.py"
}

$Python = Resolve-Python
Write-Host "python: $Python"

if (-not $SkipBuild) {
    & powershell -ExecutionPolicy Bypass -File $BuildScript
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

New-Item -ItemType Directory -Force -Path $Renders | Out-Null
Push-Location $RaytracerRoot
try {
    $Exe = ".\build\night_rt.exe"
    function Invoke-Raytracer {
        & $Exe @args
        if ($LASTEXITCODE -ne 0) { throw "raytracer failed: $args" }
    }

    Write-Host ">>> step 1: direction maps"
    Invoke-Raytracer render --scene direction --width 640 --height 360 `
        --out "$Renders\step1_direction.ppm" --threads 4
    Invoke-Raytracer render --scene direction --width 640 --height 360 `
        --distance 3 --yaw 35 --pitch 0 `
        --out "$Renders\step1_direction_yaw35.ppm" --threads 4

    Write-Host ">>> step 2: analytic sphere (normal debug, two aspect ratios)"
    Invoke-Raytracer render --scene sphere --debug normal --width 800 --height 450 `
        --out "$Renders\step2_sphere_normals_16x9.ppm" --threads 4
    Invoke-Raytracer render --scene sphere --debug normal --width 450 --height 800 `
        --out "$Renders\step2_sphere_normals_9x16.ppm" --threads 4

    Write-Host ">>> step 3: checker board + brute-force baseline"
    Invoke-Raytracer render --scene checker --width 800 --height 450 --spp 1 --seed 7 `
        --out "$Renders\step3_checker.ppm" --pfm "$Renders\step3_checker.pfm" `
        --threads 1
    Invoke-Raytracer render --scene checker --width 800 --height 450 --spp 1 --seed 7 `
        --reverse --out "$Renders\step3_checker_rev.ppm" --threads 1
    Invoke-Raytracer render --scene checker --width 1200 --height 675 --spp 4 --seed 7 `
        --out "$Renders\step3_checker_hq.ppm" --threads 4

    if (-not $SkipHand) {
        Write-Host ">>> step 3: Hand-1 mesh (17,448 triangles, brute force)"
        Invoke-Raytracer render --scene hand --width 640 --height 480 `
            --out "$Renders\step3_hand.ppm" --threads 4
    }

    Write-Host ">>> unit tests"
    & ".\build\rt_selftest.exe"
    if ($LASTEXITCODE -ne 0) { throw "unit tests failed" }

    Write-Host ">>> verify images"
    & $Python scripts\verify.py png "$Renders\step1_*.ppm" "$Renders\step2_*.ppm" "$Renders\step3_*.ppm"
    if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }
    $verifyFlags = @()
    if ($SkipHand) { $verifyFlags += "--skip-hand" }
    & $Python scripts\verify.py phase1 --renders $Renders @verifyFlags
    if ($LASTEXITCODE -ne 0) { throw "phase1 verification failed" }
}
finally {
    Pop-Location
}
