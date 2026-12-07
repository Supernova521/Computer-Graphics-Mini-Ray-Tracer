# ============================================================================
#  scripts/run_final.ps1  —— 生成步骤 12 的六组同机位对照与主视觉图
# ============================================================================
#  用法：
#      powershell -ExecutionPolicy Bypass -File scripts\run_final.ps1
#      powershell -ExecutionPolicy Bypass -File scripts\run_final.ps1 -SkipBuild
#
#  所有图使用方案指定机位：
#      相机 (0.1,2.0,6.25) → (0,1.14,-0.05)，垂直视场 31°
#  输出到 ../renders/final/。
# ============================================================================

param(
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"

$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$Out = Join-Path $RaytracerRoot "..\renders\final"
$EnvHdr = Join-Path $RaytracerRoot "assets\studio_small_01_1k.hdr"

if (-not $SkipBuild) {
    & powershell -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "build.ps1")
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

New-Item -ItemType Directory -Force -Path $Out | Out-Null
Push-Location $RaytracerRoot
try {
    $Exe = ".\build\night_rt.exe"
    $Base = @("--scene", "night", "--bvh", "1", "--env", $EnvHdr,
              "--env-intensity", "0.75", "--threads", "4")
    function Render-Case {
        param([string]$Name, [int]$Spp = 2, [int]$M = 4, [int]$W = 800,
              [int]$H = 450, [int]$Area = 1, [string[]]$Extra = @())
        $lines = & $Exe render @Base --width $W --height $H --spp $Spp --area $Area `
            --area-samples $M --out "$Out\final_$Name.ppm" @Extra
        if ($LASTEXITCODE -ne 0) { throw "render failed: $Name" }
        $timing = $lines | Select-String '^time=([0-9.]+) ms'
        if (-not $timing) { throw "missing render timing: $Name" }
        $elapsed = $timing.Matches[0].Groups[1].Value
        Write-Host "$Name  ${elapsed} ms"
        [pscustomobject]@{image=$Name; width=$W; height=$H; spp=$Spp;
            area_samples=($Area * $M); ms=$elapsed; threads=4; backend="BVH";
            scene="night-chart-room"}
    }

    $rows = @(
        Render-Case hero -W 900 -H 506 -Spp 3 -M 6
        foreach ($s in @(1, 2, 4)) { Render-Case "spp_$s" -Spp $s }
        Render-Case reflection_on
        Render-Case reflection_off -Extra @("--mirror", "0")
        Render-Case refraction_ior100 -Extra @("--ior", "1.0")
        Render-Case refraction_ior150 -Extra @("--ior", "1.5")
        foreach ($r in @("0.12", "0.35", "0.65")) {
            $tag = $r.Replace(".", "")
            Render-Case "roughness_$tag" -Spp 4 -Extra @("--roughness", $r)
        }
        foreach ($angle in @(0, 90, 180)) {
            $name = "env_{0:D3}" -f $angle
            Render-Case $name -Extra @("--env-rotation", "$angle")
        }
        Render-Case light_point -Area 0
        Render-Case light_area
    )
    $rows | Export-Csv -Path "$Out\final_performance.csv" -NoTypeInformation -Encoding UTF8
}
finally {
    Pop-Location
}
