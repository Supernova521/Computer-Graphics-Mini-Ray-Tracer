# ============================================================================
#  scripts/run_extension_bvh.ps1 -- reproduce Steps 17-20
# ============================================================================
#  Usage (from project root):
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_bvh.ps1
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_bvh.ps1 -SkipBuild
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_bvh.ps1 -SkipStep20
#
#  Outputs: renders/extension/step17 .. step20, logs/, bvh_report.json,
#           bvh_report.md, charts and difference images.
# ============================================================================

param(
    [switch]$SkipBuild,
    [switch]$SkipViewer,
    [switch]$SkipSelfTest,
    [switch]$SkipStep17,
    [switch]$SkipStep18,
    [switch]$SkipStep19,
    [switch]$SkipStep20,
    [int]$Threads = 4
)

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ProjectRoot = Split-Path -Parent $RaytracerRoot
$ExtensionRoot = Join-Path $ProjectRoot "renders\extension"
$LogDir = Join-Path $ExtensionRoot "logs"
$script:Exe = Join-Path $RaytracerRoot "build\night_rt.exe"

foreach ($step in 17..20) {
    New-Item -ItemType Directory -Force -Path (Join-Path $ExtensionRoot ("step$step")) | Out-Null
}
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $ExtensionRoot "step19\runs") | Out-Null
New-Item -ItemType Directory -Force -Path (Join-Path $ExtensionRoot "step20\images") | Out-Null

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
        & $p -c "import numpy, PIL, matplotlib" 2>&1 | Out-Null
        $code = $LASTEXITCODE
        $ErrorActionPreference = $oldPref
        if ($code -eq 0) { return $p }
    }
    throw "no Python with numpy+Pillow+matplotlib found"
}

function Invoke-NightRt {
    param([string]$LogPath, [string[]]$Arguments, [string]$Label = "")
    $lines = & $script:Exe @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        $lines | ForEach-Object { Write-Host ("$_") }
        throw "command failed: $Label"
    }
    $text = @($lines | ForEach-Object { $_.ToString() })
    $text | Set-Content -Path $LogPath -Encoding utf8
    if ($Label -ne "") { Write-Host $Label }
}

function Invoke-Viewer {
    param([string]$LogPath, [string[]]$Arguments)
    $lines = & ".\build\viewer.exe" @Arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        $lines | ForEach-Object { Write-Host ("$_") }
        throw "viewer failed"
    }
    $text = @($lines | ForEach-Object { $_.ToString() })
    $text | Set-Content -Path $LogPath -Encoding utf8
    $text | ForEach-Object { Write-Host ("$_") }
}

$Python = Resolve-Python

if (-not $SkipBuild) {
    $buildArgs = @("-ExecutionPolicy", "Bypass", "-File",
                   (Join-Path $PSScriptRoot "build.ps1"))
    if (-not $SkipViewer) { $buildArgs += "-Viewer" }
    & powershell @buildArgs
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

Push-Location $RaytracerRoot
try {
    if (-not $SkipSelfTest) {
        $selfTestLines = @(& ".\build\rt_selftest.exe" 2>&1)
        if ($LASTEXITCODE -ne 0) {
            $selfTestLines | ForEach-Object { Write-Host ("$_") }
            throw "self-test failed"
        }
        $selfTestLines | Set-Content -Path (Join-Path $LogDir "selftest.log") -Encoding utf8
        $selfTestLines | ForEach-Object { Write-Host ("$_") }
    }

    if (-not $SkipStep17) {
        Write-Host ">>> Step 17: occlusion traversal comparison"
        Invoke-NightRt -LogPath (Join-Path $LogDir "step17_occlusion.log") -Arguments @(
            "bench", "--mode", "occlusion",
            "--rays", "512", "--reps", "5", "--closest-rays", "1024",
            "--width", "320", "--height", "180", "--seed", "2026",
            "--csv", "..\renders\extension\step17\occlusion_summary.csv",
            "--rays-csv", "..\renders\extension\step17\occlusion_rays.csv",
            "--closest-csv", "..\renders\extension\step17\closest_queries.csv"
        ) -Label "step17 done"
    }

    if (-not $SkipStep18) {
        Write-Host ">>> Step 18: median and SAH tree structure checks"
        Invoke-NightRt -LogPath (Join-Path $LogDir "step18_bvhcheck.log") -Arguments @(
            "bvhcheck", "--leaf", "6",
            "--csv", "..\renders\extension\step18\bvh_tree_stats.csv"
        ) -Label "step18 done"
    }

    if (-not $SkipStep19) {
        Write-Host ">>> Step 19: schedule and thread matrix (18 configurations)"
        function Invoke-ScheduleConfig {
            param([string]$Role, [string]$Schedule, [int]$Threads,
                  [int]$Width, [int]$Height, [int]$AreaSamples)
            $preview = if ($Role -eq "preview") { "1" } else { "0" }
            $label = "${Role}_${Schedule}_t${Threads}"
            $csvRel = "..\renders\extension\step19\runs\$label.csv"
            $logPath = Join-Path $LogDir ("schedule_" + $label + ".log")
            Invoke-NightRt -LogPath $logPath -Arguments @(
                "schedulebench", "--preview", $preview,
                "--schedule", $Schedule, "--threads", "$Threads",
                "--width", "$Width", "--height", "$Height",
                "--passes", "6", "--area-samples", "$AreaSamples",
                "--env", "1", "--seed", "2026", "--adaptive", "0",
                "--label", $label, "--csv", $csvRel
            ) -Label ""
        }
        $schedules = @("rows", "16x16", "32x16")
        $threadChoices = @(1, 4, 0)
        foreach ($schedule in $schedules) {
            foreach ($t in $threadChoices) {
                Invoke-ScheduleConfig -Role "static" -Schedule $schedule -Threads $t `
                    -Width 320 -Height 180 -AreaSamples 4
                Invoke-ScheduleConfig -Role "preview" -Schedule $schedule -Threads $t `
                    -Width 96 -Height 54 -AreaSamples 2
            }
        }
        Write-Host "step19 scheduled configurations done"
        if (-not $SkipViewer) {
            Write-Host ">>> Step 19: viewer pass timing and stale-task smoke"
            Invoke-Viewer -LogPath (Join-Path $ExtensionRoot "step19\viewer_timing.log") -Arguments @(
                "--smoke", "--hidden", "--frames", "3", "--timing",
                "--screenshot", "..\renders\extension\step19\viewer_timing.ppm"
            )
            Invoke-Viewer -LogPath (Join-Path $ExtensionRoot "step19\viewer_reset.log") -Arguments @(
                "--reset-smoke", "--hidden", "--timing", "--frames", "2",
                "--screenshot", "..\renders\extension\step19\viewer_reset.ppm"
            )
            Invoke-Viewer -LogPath (Join-Path $ExtensionRoot "step19\viewer_drag.log") -Arguments @(
                "--drag-smoke", "--hidden", "--timing", "--frames", "2",
                "--screenshot", "..\renders\extension\step19\viewer_drag.ppm"
            )
        }
    }

    if (-not $SkipStep20) {
        Write-Host ">>> Step 20: brute / median / SAH ray and frame comparison"
        Write-Host "    (brute-force full frames at 160x90; this takes several minutes)"
        Invoke-NightRt -LogPath (Join-Path $LogDir "step20_compare.log") -Arguments @(
            "bench", "--mode", "compare",
            "--hands", "1,4,16", "--include-night", "1",
            "--rays", "4096", "--reps", "5",
            "--width", "160", "--height", "90",
            "--threads", "$Threads", "--spp", "1", "--leaf", "6",
            "--seed", "2026",
            "--csv", "..\renders\extension\step20\bvh_compare.csv",
            "--raw-csv", "..\renders\extension\step20\bvh_compare_raw.csv",
            "--rays-csv", "..\renders\extension\step20\bvh_rays.csv",
            "--image-dir", "..\renders\extension\step20\images"
        ) -Label "step20 done"
    }
}
finally {
    Pop-Location
}

# Convert frame PPMs to PNG before the verifier builds sheets/report.
if (-not $SkipStep20) {
    & $Python (Join-Path $PSScriptRoot "verify.py") png `
        (Join-Path $ExtensionRoot "step20\images\*.ppm")
    if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }
}

& $Python (Join-Path $PSScriptRoot "verify_phase2_extension.py") --extension $ExtensionRoot
if ($LASTEXITCODE -ne 0) { throw "phase2 verification failed" }
