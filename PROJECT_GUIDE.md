# 夜航星图室 · Mini Ray Tracer 项目总览

夜航星图室是计算机图形学选题 9 的 **C++17 CPU Whitted-style 光线追踪器**。主场景是一台黄铜星仪。立镜里可以看到画面外的航标灯，玻璃球里可以看到经过折射的星图。`night_rt.exe` 负责离线渲染和基准测试，`viewer.exe` 提供交互展台。球与三角形求交、阴影/反射/折射、AABB 和 BVH 均已实现，面光软阴影、GGX、HDR 环境贴图与简单蒙特卡洛采样也已接入。[原始方案](Mini_Ray_Tracer.html)

![夜航星图室固定机位主图](renders/final/final_hero.png)

## 已实现功能及源码位置

| 功能 | 当前实现 | 代码入口 |
|---|---|---|
| 相机与主射线 | 透视相机、视场和视口比例、绕目标点旋转。支持方向、法线、深度和图元 ID 调试图。 | `Camera::generateRay()`、`debugColor()`。[camera.h](raytracer/include/rt/camera.h) · [integrator.h](raytracer/include/rt/integrator.h) |
| 球体与三角形求交 | 解析球选择有效的最近根，三角形用双面 Möller–Trumbore，再用重心坐标插值 UV 与着色法线。交点记录几何法线、正反面、材质和图元编号。 | `intersectSphere()`、`intersectTriangle()`、`Hit`。[geometry.h](raytracer/include/rt/geometry.h) · [core.h](raytracer/include/rt/core.h) |
| 场景、网格和纹理 | 支持球和三角图元，以及四边形、圆环、圆盘和圆柱网格。手部 FBX 可经 Assimp 离线导出 `RTMESH1` 静态网格。支持纯色、棋格、数组图像纹理和程序化星图。 | `Scene`、`loadRtMesh()`、`addMeshToScene()`、`makeStarChartTexture()`。[scene.h](raytracer/include/rt/scene.h) · [mesh.h](raytracer/include/rt/mesh.h) · [export_hand_mesh.cpp](raytracer/tools/export_hand_mesh.cpp) · [texture.h](raytracer/include/rt/texture.h) · [starchart.h](raytracer/include/rt/starchart.h) |
| 暴力遍历、AABB 和 BVH | 同一场景可切换暴力遍历和 BVH。包围盒用 slab 法，BVH 按质心轴分割。查最近命中时先访问近子树，查遮挡时命中一个即可提前退出。基准记录建树、追踪、求交次数和命中一致性。 | `intersectAABB()`、`Bvh::build()`、`closestHit()`、`occluded()`、`benchmarkHandArray()`。[core.h](raytracer/include/rt/core.h) · [bvh.h](raytracer/include/rt/bvh.h) · [bench.h](raytracer/include/rt/bench.h) |
| 点光与硬阴影 | Lambert 直接光照，点光按距离衰减。阴影射线从经偏移的交点出发，在到灯的有限线段内查遮挡。 | `PointLight`、`lightVisible()`、`shadeSurface()`。[light.h](raytracer/include/rt/light.h) · [integrator.h](raytracer/include/rt/integrator.h) |
| 镜面与实心玻璃 | 镜面递归追踪反射光。玻璃用 Snell 定律求折射，Schlick 近似分配反射和透射，处理全反射与递归深度上限。 | `traceMirror()`、`traceDielectric()`、`refractDirection()`。[integrator.h](raytracer/include/rt/integrator.h) · [brdf.h](raytracer/include/rt/brdf.h) · [material.h](raytracer/include/rt/material.h) |
| GGX 材质 | 直接光实现 Cook–Torrance 风格的分布项、几何项和 Fresnel 项，粗糙度影响金属高光。 | `evalDirectBRDF()`、`distributionGGX()`、`geometrySmith()`、`fresnelSchlick()`。[brdf.h](raytracer/include/rt/brdf.h) |
| HDR 环境 | 用 stb_image 读浮点经纬图，按方向双线性采样，可旋转和缩放强度。射线打空时可读取环境，粗糙金属当前有沿镜面方向读取环境的近似贡献。 | `EnvironmentMap::load()`、`sample()`、`Scene::environmentColor()`。[envmap.h](raytracer/include/rt/envmap.h) · [scene.h](raytracer/include/rt/scene.h) · [stb_image_impl.cpp](raytracer/src/stb_image_impl.cpp) |
| 矩形面光与软阴影 | 均匀抽取 `M` 个灯面点，计算 BRDF、几何权重与可见性后求平均。灯面尺寸会改变半影宽度，修改面积时按代码中的功率约定重新标定辐亮度。 | `RectLight::samplePoint()`、`setTotalPower()`、`shadeSurface()`。[light.h](raytracer/include/rt/light.h) · [integrator.h](raytracer/include/rt/integrator.h) |
| 蒙特卡洛采样与输出 | 像素内随机抖动、灯面随机采样，按种子和像素/样本号复现。`spp` 是每个像素的样本数，`M` 是每次面光直接照明采样的灯面点数。Film 在线性 RGB 中累积，保存线性 PFM 或显示用 PPM。 | `Rng::forPixelSample()`、`renderImage()`、`renderImageRows()`、`Film::savePFM()`、`savePPM()`。[sampling.h](raytracer/include/rt/sampling.h) · [integrator.h](raytracer/include/rt/integrator.h) · [film.h](raytracer/include/rt/film.h) |
| 离线渲染与交互展台 | 离线程序整图渲染并写文件。展台在后台逐轮渲染，主线程将 `RGBA8` 上传到 OpenGL 纹理，由 ImGui 绘制图像和控件。 | [main.cpp](raytracer/src/main.cpp) · [viewer_main.cpp](raytracer/src/viewer_main.cpp) |
| 查看器截图 | 同一份显示用 8 位 RGB 同时写出 PPM 和 PNG。按钮截图使用本机时间戳和重名编号，smoke 默认保留固定文件名。 | `writeScreenshotPair()`、`timestampedScreenshotPath()`。[viewer_main.cpp](raytracer/src/viewer_main.cpp) · [stb_image_write_impl.cpp](raytracer/src/stb_image_write_impl.cpp) |
| 验收与复现 | C++ 自检、Python 图像验收、五阶段复现脚本、最终六组对照及计时表。 | [rt_selftest.cpp](raytracer/tests/rt_selftest.cpp) · [verify.py](raytracer/scripts/verify.py) · [run_final.ps1](raytracer/scripts/run_final.ps1) |

按实现顺序阅读可从[十二步源码导读](docs/walkthrough/00-start.md)进入。展台从 `Viewer::run()` 调用 `renderInteractiveFrame()` 处理交互，同步 smoke 使用 `renderOnePass()`。

## 场景示例

独立测试场景在 [scenes.h](raytracer/include/rt/scenes.h)，星图室在 [night_scene.h](raytracer/include/rt/night_scene.h)。

| `--scene` | 看什么、怎样对照 | 现成示例 |
|---|---|---|
| `direction` | 从射线方向生成颜色，可用 `--distance 4 --yaw 35` 检查相机转动。 | [默认](renders/step1_direction.png) · [旋转](renders/step1_direction_yaw35.png) |
| `sphere` | 看解析球法线。改变画布宽高比，检查球轮廓是否保持圆形。 | [横屏](renders/step2_sphere_normals_16x9.png) · [竖屏](renders/step2_sphere_normals_9x16.png) |
| `checker` | 棋格跨三角形对角线保持连续，用 `--reverse` 调换图元顺序。 | [正常](renders/step3_checker.png) · [反序](renders/step3_checker_rev.png) |
| `hand` | 真实手部三角网格，用 `--mesh` 指定转换后的 `.mesh`，对照暴力与 BVH。 | [模型](renders/step3_hand.png) · [暴力](renders/step7_hand_brute.png) · [BVH](renders/step7_hand_bvh.png) |
| `shadow` | 用 `--light-x` 左右移动点光，观察阴影随灯变化。 | [灯在左](renders/step4_shadow_left.png) · [灯在右](renders/step4_shadow_right.png) |
| `mirror` | 用 `--mirror 0/1` 和 `--lamp-x`、`--lamp-y`、`--lamp-z` 对照画外灯在镜中的倒影。 | [有镜像](renders/step5_mirror.png) · [关闭镜面](renders/step5_mirror_off.png) |
| `glass` | 比较 `--ior 1.0` 与 `--ior 1.5`，看球内星线如何偏折。 | [IOR 1.0](renders/step6_glass_ior100.png) · [IOR 1.5](renders/step6_glass_ior150.png) |
| `metal` | 改变 `--roughness`，在同一机位看高光宽度和峰值。 | [0.12](renders/step9_rough012.png) · [0.35](renders/step9_rough035.png) · [0.65](renders/step9_rough065.png) |
| `area` | 用 `--area 0/1` 切换点光/面光。用 `--light-size` 和 `--area-samples` 比较半影宽度与噪声。 | [点光](renders/step11_point.png) · [较小面光](renders/step11_area_size050.png) · [较大面光](renders/step11_area_size150.png) |
| `envsphere` | 传入 `--env`，改 `--env-rotation` 检查球面和 HDR 背景方向。 | [0°](renders/step8_env_rot0.png) · [90°](renders/step8_env_rot90.png) · [180°](renders/step8_env_rot180.png) |
| `handarray` | 用 `--hands 1`、`4` 或 `16` 复制手网格，比较加速结构随规模的变化。 | [4 只手](renders/step7_handarray4_bvh.png) · [16 只手](renders/step7_handarray16_bvh.png) |
| `night` | 黄铜双环、石台、立镜、玻璃球、程序化星图、画外航标灯、暖色主灯与冷色补光。固定机位可对照倒影、折射、粗糙度、环境旋转、点光/面光和 spp。 | [主图](renders/final/final_hero.png) · [六组对照](renders/final_contact_sheet.png) · [展台](renders/viewer_smoke.png) |

## 在 Windows 上运行

打开 PowerShell，进入本文所在的 `project` 目录。构建脚本使用 PATH 中的 MSYS2/MinGW `g++` 和 C++17。GLM、GLFW、GLEW、ImGui、Assimp、stb_image 和 stb_image_write 随项目提供。OpenGL 3.3 用于展台，Python 的 NumPy 与 Pillow 用于图像转换和验收。[README.md](README.md) · [构建脚本](raytracer/scripts/build.ps1)

### 构建并打开交互展台

~~~powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\raytracer\scripts\build.ps1 -Viewer
.\raytracer\build\rt_selftest.exe

Push-Location .\raytracer
.\build\viewer.exe
Pop-Location
~~~

普通构建可省略 `-Viewer`，得到离线渲染程序和自检。`-Viewer` 另外生成展台，并将 GLFW 与 GLEW 的 DLL 放进 `build`。从 `raytracer` 启动程序可解析 `assets` 的相对路径。窗口图像上按左键拖动相机，滚轮缩放。右侧面板可调镜面、IOR、粗糙度、面灯和尺寸、M、HDR 朝向、spp、分辨率、BVH 和曝光，也能重置相机/采样和保存截图。[展台入口](raytracer/src/viewer_main.cpp)

### 查看器截图

**Save screenshot** 保存当前显示分支的渲染图，不包含面板；一次点击生成 `../renders/viewer_screenshot_YYYYMMDD_HHMMSS.ppm` 和同名 `.png`。时间戳使用本机时区，且两份文件共用一次命名。同秒重名时从 `_2` 起递增，只要 PPM 或 PNG 任一文件已存在就避开该名字。

smoke 保存含面板的完整窗口，默认尺寸 `1400×820`。命令行默认路径为 `../renders/viewer_smoke.ppm`，同时输出 `viewer_smoke.png`，保持固定名称供 `verify.py phase5` 读取。显式指定 `.ppm` 或 `.png` 时，保留指定路径并输出同 stem 的另一格式；重复执行会覆盖该文件对。两种格式使用同一份 8 位 RGB 数据，PNG 编码由 C++ 内置的 stb_image_write 完成，查看器运行时无需 Python。

以下命令从 `raytracer` 执行，均自动生成一对文件：

~~~powershell
.\build\viewer.exe --smoke --frames 3
.\build\viewer.exe --async-smoke --screenshot build\preview.png
~~~

### 离线出图、HDR 与性能基准

以下示例在 `project/raytracer` 执行。`--out` 生成显示用 PPM，`--pfm` 额外保存线性浮点图。离线默认以单线程运行，需显式加 `--bvh 1` 启用 BVH。`--threads 0` 自动取硬件线程数。

~~~powershell
.\build\night_rt.exe --help
.\build\night_rt.exe render --scene sphere --width 320 --height 180 --out ..\renders\demo_sphere.ppm

$nightArgs = @(
    '--scene', 'night', '--width', '640', '--height', '360', '--spp', '2',
    '--bvh', '1', '--area', '1', '--area-samples', '4', '--threads', '0',
    '--env', 'assets\studio_small_01_1k.hdr', '--env-intensity', '0.75'
)
.\build\night_rt.exe render @nightArgs --out ..\renders\demo_night.ppm --pfm ..\renders\demo_night.pfm

.\build\night_rt.exe envprobe --env assets\studio_small_01_1k.hdr
.\build\night_rt.exe envdump --env assets\studio_small_01_1k.hdr --out ..\renders\demo_env.ppm
.\build\night_rt.exe bench --hands '1,4,16' --rays 4096 --reps 5 --csv ..\renders\bench_demo.csv
~~~

比较 `--bvh 0/1` 或 `--area 0/1` 时，固定机位、随机种子、分辨率、spp 与 M。手部完整基准中的大场景暴力遍历耗时较久，快速试跑可用 `--hands 1 --rays 1024 --reps 1`。[现有 BVH 性能表](renders/bench_bvh.csv) · [星图室出图参数和耗时](renders/final/final_performance.csv)

### 复现验收、生成 PNG 和重导网格

从本文所在的 `project` 运行下列脚本。阶段 1–4 分别生成步骤 1–3、4–6、7–8、9–11 的数据，最终脚本生成六组对照、主图和 CSV。

~~~powershell
foreach ($phase in 1..4) {
    powershell -NoProfile -ExecutionPolicy Bypass -File ".\raytracer\scripts\run_phase$phase.ps1"
}
powershell -NoProfile -ExecutionPolicy Bypass -File .\raytracer\scripts\run_final.ps1
~~~

转图、拼图和展台验收从 `project/raytracer` 执行。前文的 `-Viewer` 构建会生成下面用到的展台程序。

~~~powershell
$graphicsPython = Get-Command python -All | Where-Object {
    & $_.Source -c "import numpy, PIL" 2>$null
    $LASTEXITCODE -eq 0
} | Select-Object -First 1 -ExpandProperty Source
if (-not $graphicsPython) { throw "Python with NumPy and Pillow is required" }

.\build\viewer.exe --smoke --hidden --frames 3 --screenshot ..\renders\viewer_smoke.ppm
& $graphicsPython scripts\verify.py png ..\renders\demo_night.ppm
& $graphicsPython scripts\verify.py png '..\renders\final\*.ppm'
& $graphicsPython scripts\make_contact_sheet.py
foreach ($phase in 1..5) { & $graphicsPython scripts\verify.py "phase$phase" }
~~~

项目已提供可加载的 `assets/hand_static.mesh`。若需重导 FBX，可在 `project/raytracer` 用 `powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -All` 生成导出器，再执行 `.\build\export_hand_mesh.exe assets\Hand.fbx ..\renders\hand_reexport.mesh`。[分阶段记录](PROGRESS.md) · [图像验收脚本](raytracer/scripts/verify.py)

## 性能实测与交互瓶颈

当前自检记录为 **6,124 项通过**，现有图片的五阶段验收通过。星图室有约 **39,899 个图元**。玻璃会继续追踪反射与折射，每个有效面光样本都可能发出一条阴影射线。分辨率、spp、光源采样 M、几何复杂度和递归深度都会影响开销。[实现审阅](docs/walkthrough/13-verification.md)

| 实测条件 | 结果 |
|---|---|
| 星图室离线对照，128×72、1 spp、M=4、4 线程 | 暴力约 **13.45 秒**，BVH 约 **82.8 ms**，建树另计约 **6.6 ms**。两张线性 PFM 逐字节一致。 |
| 星图室整轮渲染，528×297、1 spp、M=4、32 线程、BVH 开启 | 约 **550 ms**。共 156,816 条主射线、约 125 万条阴影射线、约 16.7 万条反射与折射射线。 |
| 展台默认 528×297，目标 12 spp、M=4 | 以隐藏窗口测正常交互分支，帧耗时中位数约 **25 ms**，其中光追约 **18.5 ms**，整图颜色转换约 **3 ms**，纹理上传的 CPU 调用约 **0.08 ms**。前 120 帧经过 **3.03 秒**，首轮进行到第 **161/297** 行。 |
| 拖动与 BVH 切换 | 模拟连续 24 帧拖动期间，176×99 预览更新纹理 **0 次**。240×135 短测中，开启/关闭 BVH 的帧耗时中位数分别约为 **23/707 ms**。 |

### 旧版瓶颈与当前实现

- 上表记录旧版同步时间片的测量。`15be7c8` 引入 80 ms 节流。当前展台改为后台整轮渲染，新机位预览最短提交间隔为 33 ms，宽度最多 96 px，M=2，停住后最多累积 4 spp。松手恢复面板设定。
- [交互调度](raytracer/src/viewer_main.cpp#L485) 在连续拖动中允许当前预览完成，再提交最新机位。控件改动请求取消旧任务，后台退出后再应用最新场景参数。展台使用等面积分层面光采样，离线默认仍用独立均匀采样。
- 在 `raytracer` 下运行 `./build/viewer.exe --drag-smoke --screenshot build/drag.ppm`，程序模拟两秒相机转动，报告预览上传次数和松手后首轮耗时。该测试不包含真实鼠标输入和显示器延迟。
- 每完成一轮或修改曝光时，`updateTexture()` 重新平均、曝光、编码整图，再上传 `RGBA8`。

### 尚可实现的性能与交互改进

| 方向 | 做法与验收 |
|---|---|
| 后台渲染与固定线程池 | 将光追移出界面循环，用常驻线程处理二维小块，让单行也能分给多线程。给每次相机/材质变化新的编号，取消过期任务，发布与最新参数匹配的缓冲。对照帧耗时 P95、最长卡顿和第一个可见预览的延时。 |
| 跟手预览与渐进累积 | 已实现节流低分辨率预览、后台 pass、过期结果丢弃及松手恢复全分辨率。仍建议在目标机器测量持续转动、突然变向、拖停累积和调控件时的交互延迟。 |
| 部分上传和自写显示 shader | 固定尺寸时用 `glTexSubImage2D()` 更新变化区域。若将线性 HDR 上传至 GPU，可由自写片元着色器完成曝光、色调映射和显示编码。分别测动态曝光、局部刷新和光追耗时。 |
| 加速结构改进 | 在相同网格和同一批射线上比较中位划分与 SAH，并测试不同叶子大小。重复模型可复用局部 BVH，再建实例层加速结构。记录建树、遍历、求交次数和内存。 |
| 修正擦边时的 BVH 一致性 | 一条距三角形边缘外侧约 `5e-7` 的测试射线被三角形重心容差接受，BVH 精确边界会先剪掉它。可统一求交边界定义，或用与容差匹配的保守包围盒，回归擦边、共享边、近平行射线和逐像素一致性。[三角形求交](raytracer/include/rt/geometry.h#L186) · [包围盒求交](raytracer/include/rt/core.h#L276) |

当前演示可用 BVH 开启、低分辨率和低 M 的窗口预览，最终静态图在固定机位离线提高 spp 与 M。展示暴力/BVH 差异时可配合小场景和性能表。

## 场景与效果还有哪些可拓展

| 方向 | 可实现的场景实验 |
|---|---|
| 完善构图、布光和模型细节 | 保留镜中航标与球内折射两条光路。调整镜子、星图和暖冷灯的相对位置，给镜框、台座和星仪增加倒角、刻度与刻痕。用同机位、同曝光前后对照检查倒影清晰度、半影和视觉焦点。 |
| 接入 PBR 材质纹理 | 在现有 UV 和纹理结构上扩展 albedo、roughness、metallic 与法线纹理。生成切线基，把法线贴图用于 BRDF。先用不同光照和环境下的金属度×粗糙度材质台核对，再应用到黄铜、石台与墙面。 |
| 有色玻璃、粗糙透射和透明阴影 | 用射线在玻璃内的长度做 Beer–Lambert 吸收，增加多层介质状态和透射可见性。需要磨砂玻璃时增加微表面透射。用同材质不同厚度的试件检查颜色、折射范围和影子。 |
| 间接照明、粗糙环境反射和焦散 | 用 Cornell box 或星仪旁的暖色反光板验证一跳漫反射的色溢。再加入 GGX 方向采样与环境重要性采样，呈现粗糙反射的模糊宽度。若要突出玻璃焦散，可做灯—玻璃—地面的小场景，研究光子映射或双向路径对这类光路的效果。 |
| 低采样画质与场景对照 | 输出线性颜色、深度、法线、反照率等独立辅助缓冲，用边缘感知降噪保留星图细线和铜环边缘。在展台加入场景选择、固定相机位和对照分屏，把材质台、多灯场景、手部阵列和夜航星图室串起来。 |

已有采样数据可作画质基线。与 64 spp 线性参考图相比，1、4、16 spp 的 RMSE 分别约为 0.0541、0.0273、0.0118。新实验可同时保留用于算误差的 PFM 与用于展示的 PNG。[采样验收](raytracer/scripts/verify.py#L711) · [六组现有对照](renders/final_contact_sheet.png)

## 与本项目相关的课程前沿选题

题号来自《CG_Final_Project_Topics_2026(2).pdf》第 6–13 页。以下是可从当前实现接入的实验起点，以及继续做到原题规模时需要做的工作。[项目原方案的六项拓展](docs/reference/brief_text.txt#L68)

| 前沿题目 | 可以从哪里接入 | 实现和评测目标 |
|---|---|---|
| **B6 GPU Path Tracer、环境采样与 MIS** | 复用 BVH、Lambert、GGX、面灯、HDR 和采样器，先在星仪旁放暖色板，加一次漫反射反弹。 | 接入随机多跳路径、GGX 方向采样、环境重要性采样、NEE 与 MIS。GPU 版需要 GPU 侧场景数据和路径调度。原题要求在 BVH、俄罗斯轮盘、NEE、MIS 中至少做三项，并报告 spp–质量–时间曲线。 |
| **A3 Real-Time Path Tracing + Denoising / Ray Reconstruction** | 用当前 1–4 spp 的软阴影作输入，并输出深度、法线与反照率。B6 完成后可换成含间接光的低采样输入。 | 比较空间降噪与时间累积，用运动向量重投影并剔除新露出区域的错误历史。记录细节损失、拖影、RMSE 和耗时，可再对照 OIDN/NRD。 |
| **A5 RTX Mega Geometry / Clustered Geometry + Ray Tracing** | 复用手模型、1/4/16 阵列和当前 BVH，先比较手部受控形变时重建与 refit。 | 增加分簇几何/meshlet，测试模型规模、build/refit 时间、内存或显存和追踪时间，观察大幅形变时包围盒重叠的影响。 |
| **B8 Participating Media / Real-Time Volumetric Clouds** | 给窗边加有限范围的均匀薄雾，沿相机射线步进，求透射和单次散射。 | 测步长、噪声、灯束和耗时。原题的实时路线还要求在抖动、时间累积与低分辨率重建中至少做两项，可进一步探索非均匀密度、多次散射和相函数采样。 |
| **A2 MegaLights / Many-Light Rendering** | 新建多灯穹顶场景，把星点做成几十到数百盏点灯或小面灯。用逐灯照明作为参考，以选灯概率校正随机样本的贡献。 | 在可比较的总功率、采样预算与固定机位下增加灯数，比较误差、可见性射线数与耗时。完整方向包含大规模动态光源与 GPU 开销分析。 |
| **A1 ReSTIR DI / GI / PT** | 以 A2 的独立随机选灯为基线，先建立像素的加权候选集合与蓄水池。 | 先做 DI 的空间和时间重用，在相同射线预算下与独立采样比较噪声、误差和帧时间，展示相机、灯移动后历史信息如何失效，再考虑 GI/PT。 |
| **B7 Differentiable / Inverse Rendering** | 用已知参数的渲染图作目标，试着从图像恢复制灯强度与铜环粗糙度，先用参数扫描建立参考。 | 引入可微前向渲染、loss 和梯度，展示两类参数的优化曲线，并分析多解性及初始化敏感性。 |
| **A4 RTX Neural Shading 与 C9/C10 神经光传输** | A4 可用现有材质函数作为参考研究小网络近似。C9/C10 可在 B6 和 Cornell box 基线完成后，探索间接光缓存或神经表示。 | 材质近似比较多个材质、画面误差、推理时间和带宽。间接光方向需要高采样路径参考，比较传统/神经方法的误差、射线数、耗时与动态稳定性。 |
| **E16/E18 生成式几何和 PBR 材质** | 完善网格和 PBR 纹理导入后，可用生成的航标道具或黄铜、石面材质扩建星图室。 | 把生成素材放回同一渲染管线重新打光，比较几何保真、纹理/PBR 一致性、重光照表现和生成时间。 |

若目标是改进现有演示，先做**后台渲染和跟手预览**，再做**材质、布光及一次间接反弹**，可同时改善操作和成图。若目标是做内容集中、容易复现的算法实验，手阵列适合接 A5，多灯场景适合从 A2 延伸到 A1。
