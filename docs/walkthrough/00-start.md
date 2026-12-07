# 夜航星图室　从零读懂 12 步实现

这个项目在 CPU 上用射线画一间星图室。镜中能看到相机直视范围外的航标灯，玻璃球会改变星图在球内的位置，黄铜环的高光随粗糙度改变。第一次打开项目，可以先看[主视觉](../../renders/final/final_hero.png)和[六组对照](../../renders/final_contact_sheet.png)，然后按下表从相机一路追到像素。

每篇文档给出对应的实际文件、函数入口与当前行号，并用一条具体射线或一个像素讲清楚变量如何产生。点击函数引用可打开源码，行号也可在编辑器里用 Go to Line 定位。代码和文档路径都以当前项目为准。

## 先认清入口和目录

| 位置 | 第一次打开时看什么 |
|---|---|
| [原始任务方案](../../Mini_Ray_Tracer.html) | 看选题、参考构图和 12 步验收要求。 |
| [离线程序 main（main.cpp L289）](../../raytracer/src/main.cpp#L289) | 根据命令选择渲染、射线基准、HDR 探针或 HDR 预览。平时从 `night_rt.exe render` 进入。 |
| [交互展台 main（viewer_main.cpp L692）](../../raytracer/src/viewer_main.cpp#L692) | 创建 GLFW/OpenGL 窗口，复用相同的 C++ 场景和渲染器，把颜色缓冲显示在 ImGui 中。 |
| [raytracer/include/rt](../../raytracer/include/rt) | 实际渲染代码。大多写在按主题命名的 C++ 头文件中，定义可直接跟着调用跳转。 |
| [raytracer/assets](../../raytracer/assets) | 静态手部网格 `hand_static.mesh` 与 HDR 棚拍环境。 |
| [build.ps1](../../raytracer/scripts/build.ps1)、[rt_selftest.cpp](../../raytracer/tests/rt_selftest.cpp)、[verify.py](../../raytracer/scripts/verify.py) | 构建脚本、C++ 数值自检、Python 图像验收。 |
| [renders](../../renders)、[docs/progress](../progress) | 已生成的图片与实测表，以及历次开发记录。当前行为以本导读链接到的源码为准。 |

```mermaid
flowchart TD
    A["离线命令"] --> C["场景与相机"]
    B["展台控件"] --> C
    C --> D["CPU 按像素追踪"]
    D --> E["线性颜色缓冲"]
    E --> F["离线图像"]
    E --> G["OpenGL 纹理"]
```

## 第一次跑起来

在 `project` 目录运行。构建工具是 Windows PowerShell 和 PATH 中的 `g++`，脚本直接用 C++17 编译。GLM、ImGui、GLFW 和 GLEW 都在 `raytracer/third_party`。构建会把程序写进 `raytracer/build`。这一组命令只需要离线运行依赖。

```powershell
powershell -ExecutionPolicy Bypass -File raytracer\scripts\build.ps1
Set-Location raytracer
.\build\rt_selftest.exe
.\build\night_rt.exe render --scene direction --width 320 --height 180 --out "$env:TEMP\direction.ppm"
```

当前工作目录是 `project/raytracer`，这样默认的 `assets/...` 输入和 `../renders/...` 输出都能找到。PPM 如果在编辑器中无法预览，可以用 NumPy 和 Pillow 转为 PNG。本机并存多套 Python，以下命令可找出有这两个包的解释器。后续章节中的 `python` 可替换成 `& $graphicsPython`。

```powershell
$graphicsPython = Get-Command python -All | Where-Object {
    & $_.Source -c "import numpy, PIL" 2>$null
    $LASTEXITCODE -eq 0
} | Select-Object -First 1 -ExpandProperty Source
if (-not $graphicsPython) { throw "Python with NumPy and Pillow is required" }
& $graphicsPython scripts\verify.py png "$env:TEMP\direction.ppm"
```

窗体构建、DLL 与截图命令在[第 12 步](12-night-viewer.md)，观察或复现实测的方法在[实现审阅与复验](13-verification.md)。

### 命令行入口的辅助函数

| 函数 | 具体作用 |
|---|---|
| [printUsage（main.cpp L42）](../../raytracer/src/main.cpp#L42) | 输出命令、场景和开关说明，可用 `--help` 读取。t 和弧度在源码中出现，CLI 接收的是角度值。 |
| [getArg（main.cpp L91）](../../raytracer/src/main.cpp#L91)、[hasFlag（main.cpp L102）](../../raytracer/src/main.cpp#L102) | 前者依次找第一个同名键并取后一个字符串，找不到时用默认值。后者检查单独存在的开关，适用于 `--help` 和 `--reverse` 等。 |
| [getInt（main.cpp L116）](../../raytracer/src/main.cpp#L116)、[getFloat（main.cpp L111）](../../raytracer/src/main.cpp#L111)、[parseDebug（main.cpp L122）](../../raytracer/src/main.cpp#L122) | 前两个从字符串转成整数和浮点，入口会另查画幅是否为正。调试名会映射到 Direction、Normal、Depth、PrimitiveId 或 None。默认球场景使用 Normal，方向场景使用 Direction。 |
| [parseIntList（main.cpp L140）](../../raytracer/src/main.cpp#L140)、[ensureParentDirectory（main.cpp L131）](../../raytracer/src/main.cpp#L131) | 将 `1,4,16` 拆成基准规模数组；在写出图片或 CSV 前尝试创建父目录。 |
| [main（main.cpp L289）](../../raytracer/src/main.cpp#L289) | 根据子命令分派。对于 `render`，按顺序读参数、建场景、加载环境、设置灯和相机、可选建树、执行渲染、写 PPM/PFM、打印统计。 |

## 逐步阅读索引

| 步骤 | 阅读入口 | 跟到哪个函数，先理解什么 |
|---:|---|---|
| 1 | [相机和出图](01-camera-film.md) | [generateRay（camera.h L114）](../../raytracer/include/rt/camera.h#L114) 把像素位置变成世界方向，Film 把线性颜色写成图。 |
| 2 | [解析球](02-spheres.md) | [intersectSphere（geometry.h L125）](../../raytracer/include/rt/geometry.h#L125) 求两个根并选择有效根，填入 `Hit`。 |
| 3 | [三角形、棋格、手部网格](03-triangles-mesh.md) | [intersectTriangle（geometry.h L186）](../../raytracer/include/rt/geometry.h#L186) 得到重心权重，暴力扫描找最近交点，模型展开成三角图元。 |
| 4 | [点光与硬阴影](04-point-shadows.md) | [lightVisible（integrator.h L130）](../../raytracer/include/rt/integrator.h#L130) 把「光能不能照到」变成一次有限遮挡查询。 |
| 5 | [镜面反射](05-mirror.md) | [traceMirror（integrator.h L319）](../../raytracer/include/rt/integrator.h#L319) 构造反射射线，递归读到镜中物体的颜色。 |
| 6 | [实心玻璃折射](06-glass.md) | [traceDielectric（integrator.h L362）](../../raytracer/include/rt/integrator.h#L362) 按进出界面选择折射率比，再将反射与透射的颜色加权。 |
| 7 | [AABB、BVH 与性能实验](07-bvh.md) | [closestHit（bvh.h L101）](../../raytracer/include/rt/bvh.h#L101) 先跳过无关包围盒，再求叶内图元。 |
| 8 | [HDR 环境](08-hdr.md) | [EnvironmentMap::sample（envmap.h L138）](../../raytracer/include/rt/envmap.h#L138) 用逃逸方向查浮点贴图。 |
| 9 | [GGX 金属](09-ggx.md) | [evalDirectBRDF（brdf.h L155）](../../raytracer/include/rt/brdf.h#L155) 用 D、G、F 计算直接灯的高光。 |
| 10 | [像素采样与随机数](10-sampling.md) | [renderImage（integrator.h L484）](../../raytracer/include/rt/integrator.h#L484) 累加同一像素不同位置的线性颜色。 |
| 11 | [矩形灯和软阴影](11-area-light.md) | [samplePoint（light.h L76）](../../raytracer/include/rt/light.h#L76) 在灯面选点，把每个样本的可见性纳入面积积分。 |
| 12 | [最终场景和 ImGui 展台](12-night-viewer.md) | [makeNightScene（night_scene.h L64）](../../raytracer/include/rt/night_scene.h#L64) 整合几何和灯，[renderOnePass（viewer_main.cpp L378）](../../raytracer/src/viewer_main.cpp#L378) 逐轮更新画面。 |

### 阅读时常见的四种量

| 名字 | 在代码中对应什么 |
|---|---|
| `Ray` | 起点 `origin`、方向 `dir`、有效区间 `[tMin,tMax]`。主射线来自相机，阴影线通向灯，反射与折射线来自交点。 |
| `Hit` | 找到的参数 t、世界位置、几何法线、着色法线、正反面、UV、材质与图元编号。 |
| `Scene / SceneSetup` | `Scene` 管理几何、纹理、光源和查询后端。`SceneSetup` 给场景配上相机和默认阴影开关。 |
| `Film / RenderSettings` | `Film` 存逐像素线性 RGB。`RenderSettings` 基本包含画幅、采样数、递归深度、灯光与材质分支开关。 |

继续看[第 1 步的像素射线](01-camera-film.md)，也可以直接跳到[实现审阅与当前复验结果](13-verification.md)。
