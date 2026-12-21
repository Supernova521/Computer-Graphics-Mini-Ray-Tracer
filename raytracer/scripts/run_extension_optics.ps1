# ============================================================================
#  scripts/run_extension_optics.ps1 -- reproduce Steps 13-16
# ============================================================================
#  Usage (from project root):
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_optics.ps1
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_optics.ps1 -SkipBuild
#      powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_optics.ps1 -SkipViewer
#
#  Outputs: renders/extension/step13 .. step16, logs/, renders.csv,
#           optics_report.json, optics_report.md, and contact sheets.
# ============================================================================

param(
    [switch]$SkipBuild,
    [switch]$SkipViewer,
    [switch]$SkipSelfTest,
    [int]$Threads = 4
)

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ProjectRoot = Split-Path -Parent $RaytracerRoot
$ExtensionRoot = Join-Path $ProjectRoot "renders\extension"
$LogDir = Join-Path $ExtensionRoot "logs"
$EnvHdr = Join-Path $RaytracerRoot "assets\studio_small_01_1k.hdr"
$ExePath = Join-Path $RaytracerRoot "build\night_rt.exe"
$script:ThreadCount = $Threads
$script:Rows = New-Object System.Collections.ArrayList

New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$OutDirs = @{}
foreach ($step in 13..16) {
    $dir = Join-Path $ExtensionRoot ("step$step")
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $OutDirs["step$step"] = $dir
}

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

function Invoke-Render {
    param(
        [int]$Step,
        [string]$Name,
        [string]$Scene,
        [string[]]$Extra = @(),
        [int]$Width = 640,
        [int]$Height = 360,
        [int]$Spp = 1,
        [int]$AreaSamples = 0,
        [int]$Seed = 1,
        [switch]$Bvh,
        [string]$Env = "",
        [string]$EnvIntensity = "",
        [string]$Power = "",
        [string]$LightSize = "",
        [string]$ShadowMode = "",
        [string]$GlassTint = "",
        [string]$Note = ""
    )

    $outDir = $OutDirs["step$Step"]
    if (-not $outDir) { throw "missing output directory for step $Step" }
    $outPpm = Join-Path $outDir ($Name + ".ppm")
    $outPfm = Join-Path $outDir ($Name + ".pfm")
    $argList = @(
        "render", "--scene", $Scene,
        "--width", "$Width", "--height", "$Height", "--spp", "$Spp",
        "--seed", "$Seed", "--threads", "$script:ThreadCount",
        "--out", $outPpm, "--pfm", $outPfm
    )
    if ($Bvh) { $argList += @("--bvh", "1") }
    if ($Env) { $argList += @("--env", $Env) }
    if ($EnvIntensity -ne "") { $argList += @("--env-intensity", $EnvIntensity) }
    if ($AreaSamples -gt 0) { $argList += @("--area-samples", "$AreaSamples") }
    if ($Power -ne "") { $argList += @("--power", $Power) }
    if ($LightSize -ne "") { $argList += @("--light-size", $LightSize) }
    if ($ShadowMode -ne "") { $argList += @("--shadow-mode", $ShadowMode) }
    if ($GlassTint -ne "") { $argList += @("--glass-tint", $GlassTint) }
    if ($Extra.Count -gt 0) { $argList += $Extra }

    $lines = @(& $ExePath @argList 2>&1)
    if ($LASTEXITCODE -ne 0) {
        $lines | ForEach-Object { Write-Host ("$_") }
        throw "render failed: step$Step/$Name"
    }
    $lineText = @($lines | ForEach-Object { $_.ToString() })
    $logPath = Join-Path $LogDir ($Name + ".log")
    $lineText | Set-Content -Path $logPath -Encoding utf8
    $text = ($lineText -join "`n")

    $msText = ""
    if ($text -match "time=([0-9.]+) ms") { $msText = $Matches[1] }

    $mainMode = ""
    $mainPower = ""
    $area = ""
    $le = @("", "", "")
    $leA = @("", "", "")
    $exposure = ""
    $lightPattern = "main_light=(\w+) power=([0-9.]+) area=([0-9.]+) " +
        "Le=\(([^)]+)\) Le\*A=\(([^)]+)\) exposure=([0-9.]+)"
    if ($text -match $lightPattern) {
        $mainMode = $Matches[1]
        $mainPower = $Matches[2]
        $area = $Matches[3]
        $leParts = @($Matches[4] -split "\s+")
        $leAParts = @($Matches[5] -split "\s+")
        if ($leParts.Count -ge 3) {
            $le[0] = $leParts[0]; $le[1] = $leParts[1]; $le[2] = $leParts[2]
        }
        if ($leAParts.Count -ge 3) {
            $leA[0] = $leAParts[0]; $leA[1] = $leAParts[1]; $leA[2] = $leAParts[2]
        }
        $exposure = $Matches[6]
    }

    # Record a workspace-relative command so renders.csv can be reused on another
    # machine (the renderer itself still runs with the resolved absolute paths).
    $displayArgs = @()
    $rayRootPrefix = $RaytracerRoot.TrimEnd("\") + "\"
    $projRootPrefix = $ProjectRoot.TrimEnd("\") + "\"
    foreach ($arg in $argList) {
        $textArg = [string]$arg
        $displayArgs += $textArg.Replace($rayRootPrefix, "").Replace($projRootPrefix, "..\")
    }

    $row = [pscustomobject]@{
        step = "step$Step"
        name = $Name
        scene = $Scene
        width = $Width
        height = $Height
        spp = $Spp
        area_samples = if ($AreaSamples -gt 0) { $AreaSamples } else { "" }
        seed = $Seed
        threads = $script:ThreadCount
        bvh = if ($Bvh) { 1 } else { 0 }
        env = if ($Env) { "studio_small_01_1k.hdr" } else { "" }
        env_intensity = $EnvIntensity
        power = $Power
        light_size = $LightSize
        shadow_mode = $ShadowMode
        glass_tint = $GlassTint
        note = $Note
        ms = $msText
        main_light = $mainMode
        area_m2 = $area
        Le_r = $le[0]; Le_g = $le[1]; Le_b = $le[2]
        LeA_r = $leA[0]; LeA_g = $leA[1]; LeA_b = $leA[2]
        exposure = $exposure
        command = ("night_rt.exe " + ($displayArgs -join " "))
    }
    [void]$script:Rows.Add($row)
    Write-Host ("step{0}/{1}: {2} ms" -f $Step, $Name, $msText)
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

    # ------------------------------------------------------------------
    #  Step 13: transmission shadow, with a genuine no-sphere control
    # ------------------------------------------------------------------
    Invoke-Render -Step 13 -Name "step13_no_sphere" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 2 -Bvh -Extra @("--no-sphere", "--shadow-mode", "transmissive") `
        -ShadowMode "transmissive" -Note "no-sphere control (sphere geometry omitted)"
    Invoke-Render -Step 13 -Name "step13_binary" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 2 -Bvh -Extra @("--ior", "1.5") `
        -ShadowMode "binary" -Note "old binary shadow, sphere present"
    Invoke-Render -Step 13 -Name "step13_ior100" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 2 -Bvh -Extra @("--ior", "1.0") `
        -ShadowMode "transmissive" -Note "IOR 1.0, colorless, no absorption"
    Invoke-Render -Step 13 -Name "step13_ior150" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 2 -Bvh -Extra @("--ior", "1.5") `
        -ShadowMode "transmissive" -Note "IOR 1.5 straight-line transmission"

    # ------------------------------------------------------------------
    #  Step 14: thickness and absorption, three glass presets
    # ------------------------------------------------------------------
    Invoke-Render -Step 14 -Name "step14_clear" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 4 -Bvh -Extra @("--ior", "1.5") `
        -ShadowMode "transmissive" -GlassTint "clear" -Note "clear reference for absorption ratio"
    Invoke-Render -Step 14 -Name "step14_blue" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 4 -Bvh -Extra @("--ior", "1.5") `
        -ShadowMode "transmissive" -GlassTint "blue" -Note "blue glass preset"
    Invoke-Render -Step 14 -Name "step14_amber" -Scene "glassshadow" `
        -Width 640 -Height 360 -Spp 4 -Bvh -Extra @("--ior", "1.5") `
        -ShadowMode "transmissive" -GlassTint "amber" -Note "amber glass preset"

    # ------------------------------------------------------------------
    #  Step 15: brass roughness, legacy control, direct/env split
    # ------------------------------------------------------------------
    foreach ($r in @("0.12", "0.30", "0.55")) {
        $tag = $r.Replace(".", "")
        Invoke-Render -Step 15 -Name ("step15_brass_r" + $tag) -Scene "metal" `
            -Width 800 -Height 450 -Spp 6 -Bvh -Env $EnvHdr -EnvIntensity "1.0" `
            -Extra @("--roughness", $r) `
            -Power "" -LightSize "" -Note ("pure GGX brass, roughness " + $r)
    }
    Invoke-Render -Step 15 -Name "step15_brass_legacy_r030" -Scene "metal" `
        -Width 800 -Height 450 -Spp 6 -Bvh -Env $EnvHdr -EnvIntensity "1.0" `
        -Extra @("--roughness", "0.30", "--brass-legacy", "1") `
        -Note "legacy brass metallic=0 specularScale=0.12"
    Invoke-Render -Step 15 -Name "step15_brass_direct_r030" -Scene "metal" `
        -Width 800 -Height 450 -Spp 6 -Bvh `
        -Extra @("--roughness", "0.30") -Note "direct light only (no HDR)"
    Invoke-Render -Step 15 -Name "step15_brass_env_r030" -Scene "metal" `
        -Width 800 -Height 450 -Spp 6 -Bvh -Env $EnvHdr -EnvIntensity "1.0" `
        -Extra @("--roughness", "0.30", "--point", "0") -Note "environment reflection only"
    Invoke-Render -Step 15 -Name "step15_night_direct" -Scene "night" `
        -Width 800 -Height 450 -Spp 2 -Bvh -AreaSamples 4 `
        -Extra @("--light-preset", "final", "--area", "1") `
        -Note "selected brass in night scene, all direct lights only"
    Invoke-Render -Step 15 -Name "step15_night_env" -Scene "night" `
        -Width 800 -Height 450 -Spp 2 -Bvh -Env $EnvHdr -EnvIntensity "0.75" `
        -Extra @("--light-preset", "final", "--area", "0", "--point", "0") `
        -Note "selected brass in night scene, environment reflection only"
    Invoke-Render -Step 15 -Name "step15_night_composite" -Scene "night" `
        -Width 800 -Height 450 -Spp 2 -Bvh -Env $EnvHdr -EnvIntensity "0.75" `
        -AreaSamples 4 -Extra @("--light-preset", "final", "--area", "1") `
        -Note "selected brass in night scene, direct + environment"

    # ------------------------------------------------------------------
    #  Step 16: shared lighting presets, power/size sweeps, IOR 1.0 check
    # ------------------------------------------------------------------
    foreach ($preset in @("main", "main-fill", "final")) {
        $name = switch ($preset) {
            "main" { "step16_main_only" }
            "main-fill" { "step16_main_plus_fill" }
            default { "step16_final" }
        }
        Invoke-Render -Step 16 -Name $name -Scene "night" `
            -Width 800 -Height 450 -Spp 3 -Bvh -Env $EnvHdr -EnvIntensity "0.75" `
            -AreaSamples 4 -Extra @("--light-preset", $preset, "--area", "1") `
            -Note ("night lighting preset: " + $preset)
    }
    foreach ($preset in @("fill", "beacon", "back")) {
        Invoke-Render -Step 16 -Name ("step16_" + $preset + "_only") -Scene "night" `
            -Width 640 -Height 360 -Spp 2 -Bvh -Extra @("--light-preset", $preset) `
            -Note ("single lighting group: " + $preset)
    }
    Invoke-Render -Step 16 -Name "step16_beacon_off" -Scene "night" `
        -Width 640 -Height 360 -Spp 2 -Bvh `
        -Extra @("--light-preset", "beacon", "--point", "0") `
        -Note "same camera as beacon_only with its point light disabled"
    foreach ($p in @("0.25", "0.50", "1.00")) {
        $tag = $p.Replace(".", "")
        Invoke-Render -Step 16 -Name ("step16_power_" + $tag) -Scene "night" `
            -Width 640 -Height 360 -Spp 2 -Bvh -AreaSamples 4 -Power $p `
            -Extra @("--light-preset", "main", "--area", "1") `
            -Note ("main-light power x" + $p + ", main-only preset, no HDR")
    }
    foreach ($s in @("0.75", "1.00", "1.50")) {
        if ($s -eq "1.00") { $name = "step16_size_100" } else {
            $name = "step16_size_" + $s.Replace(".", "")
        }
        Invoke-Render -Step 16 -Name $name -Scene "night" `
            -Width 640 -Height 360 -Spp 2 -Bvh -AreaSamples 4 -LightSize $s `
            -Extra @("--light-preset", "main", "--area", "1") `
            -Note ("main-light size x" + $s + ", same total power, no HDR")
    }
    Invoke-Render -Step 16 -Name "step16_ior100" -Scene "night" `
        -Width 800 -Height 450 -Spp 3 -Bvh -Env $EnvHdr -EnvIntensity "0.75" `
        -AreaSamples 4 -Extra @("--light-preset", "final", "--area", "1", "--ior", "1.0") `
        -GlassTint "clear" -Note "final lights, IOR 1.0 comparison"
}
finally {
    Pop-Location
}

$script:Rows | Export-Csv -Path (Join-Path $ExtensionRoot "renders.csv") -NoTypeInformation -Encoding UTF8

# Per-step parameter sheets, as requested by the roadmap for each stepNN folder.
foreach ($step in 13..16) {
    $stepName = "step$step"
    $stepRows = @($script:Rows | Where-Object { $_.step -eq $stepName })
    $stepRows | Export-Csv -Path (Join-Path $OutDirs[$stepName] "parameters.csv") `
        -NoTypeInformation -Encoding UTF8
}

# Viewer screenshot (shows the new controls and the final transmissive shadow).
if (-not $SkipViewer) {
    Push-Location $RaytracerRoot
    try {
        & ".\build\viewer.exe" --smoke --hidden --frames 3 `
            --screenshot "..\renders\extension\step16\viewer_optics.ppm"
        if ($LASTEXITCODE -ne 0) { throw "viewer smoke run failed" }
    }
    finally {
        Pop-Location
    }
}

# Convert every PPM to a sibling PNG, then run the numeric/image verification.
& $Python (Join-Path $PSScriptRoot "verify.py") png `
    (Join-Path $ExtensionRoot "step13\*.ppm") `
    (Join-Path $ExtensionRoot "step14\*.ppm") `
    (Join-Path $ExtensionRoot "step15\*.ppm") `
    (Join-Path $ExtensionRoot "step16\*.ppm")
if ($LASTEXITCODE -ne 0) { throw "PNG conversion failed" }

& $Python (Join-Path $PSScriptRoot "verify_optics.py") --extension $ExtensionRoot
if ($LASTEXITCODE -ne 0) { throw "optics verification failed" }
