# ============================================================================
#  scripts/build.ps1  —— 一键构建离线光追、单元测试、网格导出工具
# ============================================================================
#  用法（在 project 目录）：
#      pwsh -File raytracer/scripts/build.ps1
#      pwsh -File raytracer/scripts/build.ps1 -All
#      pwsh -File raytracer/scripts/build.ps1 -Viewer
#
#  说明：
#  * 编译器使用 PATH 中的 g++（本机为 MSYS2 UCRT64 15.2.0）；
#  * GLM、ImGui、GLFW、GLEW、assimp 都在 raytracer/third_party，不访问上一级目录；
#  * 网格导出工具链接 third_party/lib/assimp.dll，只在 -All 时构建；
#  * 展台需要的 glfw3.dll、glew32.dll 会复制到 build/，运行时不必再改 PATH；
#  * 产物统一放在 raytracer/build/。
# ============================================================================

param(
    [switch]$All,
    [switch]$Clean,
    [switch]$Viewer
)

$ErrorActionPreference = "Stop"

# 工程路径：scripts -> raytracer。第三方库都在 raytracer/third_party。
$RaytracerRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$ThirdParty = Join-Path $RaytracerRoot "third_party"
$NativeLib = Join-Path $ThirdParty "lib"
$BuildDir = Join-Path $RaytracerRoot "build"

Write-Host "raytracer root : $RaytracerRoot"
Write-Host "third party    : $ThirdParty"

if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
}
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

# 公共编译选项。
$CommonFlags = @(
    "-std=c++17",
    "-O2",
    "-fno-tree-vectorize",
    "-Wall",
    "-Wextra",
    "-Iinclude",
    "-Ithird_party"
)

function Copy-RuntimeDll {
    param([string[]]$Dlls)
    foreach ($dll in $Dlls) {
        if (-not (Test-Path $dll)) {
            throw "missing runtime library: $dll"
        }
        Copy-Item $dll -Destination $BuildDir -Force
    }
}

# 构建一个可执行文件；失败时抛异常并保留编译器输出。
function Build-Target {
    param(
        [string]$Description,
        [string[]]$Source,
        [string]$Output,
        [string[]]$Extra = @()
    )
    Write-Host ">>> $Description"
    $ArgsList = @($Source) + @("-o", $Output) + $Extra + $CommonFlags
    & g++ @ArgsList
    if ($LASTEXITCODE -ne 0) {
        throw "build failed ($Description), exit code $LASTEXITCODE"
    }
}

Push-Location $RaytracerRoot
try {
    Build-Target `
        -Description "offline raytracer (CLI)" `
        -Source @("src\main.cpp", "src\stb_image_impl.cpp") `
        -Output "build\night_rt.exe" `
        -Extra @("-lpsapi")

    Build-Target `
        -Description "unit tests (steps 1-20)" `
        -Source @("tests\rt_selftest.cpp") `
        -Output "build\rt_selftest.exe"

    if ($All) {
        # 导出工具需要 assimp.dll；MinGW 可以直接链接 DLL 的 C 导出符号。
        $AssimpDll = Join-Path $NativeLib "assimp.dll"
        Build-Target `
            -Description "hand mesh exporter (assimp)" `
            -Source "tools\export_hand_mesh.cpp" `
            -Output "build\export_hand_mesh.exe" `
            -Extra @($AssimpDll)
        Copy-RuntimeDll @($AssimpDll)
    }

    if ($Viewer) {
        $ImguiRoot = Join-Path $ThirdParty "imgui"
        $GlfwDll = Join-Path $NativeLib "glfw3.dll"
        $GlewDll = Join-Path $NativeLib "glew32.dll"
        $ViewerSources = @(
            "src\viewer_main.cpp",
            "src\stb_image_impl.cpp",
            "src\stb_image_write_impl.cpp",
            (Join-Path $ImguiRoot "imgui.cpp"),
            (Join-Path $ImguiRoot "imgui_draw.cpp"),
            (Join-Path $ImguiRoot "imgui_tables.cpp"),
            (Join-Path $ImguiRoot "imgui_widgets.cpp"),
            (Join-Path $ImguiRoot "backends\imgui_impl_glfw.cpp"),
            (Join-Path $ImguiRoot "backends\imgui_impl_opengl3.cpp")
        )
        Build-Target `
            -Description "OpenGL + ImGui viewer" `
            -Source $ViewerSources `
            -Output "build\viewer.exe" `
            -Extra @(
                "-I$ImguiRoot",
                "-I$ImguiRoot\backends",
                $GlfwDll,
                $GlewDll,
                "-lopengl32",
                "-lgdi32"
            )
        Copy-RuntimeDll @($GlfwDll, $GlewDll)
    }

    Write-Host ""
    Write-Host "build OK -> $BuildDir"
} finally {
    Pop-Location
}
