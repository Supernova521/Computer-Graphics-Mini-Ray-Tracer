# 第 12 步　把星图室装起来，并逐帧显示在展台

主画面有三个读图锚点。左侧立镜里能找到画面外的航标灯，中间玻璃球让背板的星线弯折，黄铜双环用高光把轮廓从深蓝背景中提出来。从 [makeNightScene（night_scene.h L152）](../../raytracer/include/rt/night_scene.h#L152) 打开源码，就能按顺序找到这些几何、材质和灯光。步骤 13–16 已更新材质、透射阴影与共享灯光预设，详见 [07-steps-13-16.md](../progress/07-steps-13-16.md)。[步骤 12 基准主视觉](../../renders/final/final_hero.png) · [步骤 13–16 最终灯光](../../renders/extension/step16/step16_final.png) · [六组拼图](../../renders/final_contact_sheet.png) · [展台截图](../../renders/extension/step16/viewer_optics.png)

## 1. 主场景怎样搭出来

离线的 `render --scene night` 和展台的初始化都调用同一个 `makeNightScene(ior, brass, lighting, glassSigmaA)`（后三项有默认值）。它返回 `SceneSetup`，包含图元、光源、纹理和固定机位。坐标 y 向上，桌面 y=0，相机位于 +Z 一侧。

| 在场景函数里按顺序找 | 要看哪个函数，理解哪项数据 |
|---|---|
| 石台、金边、背墙和木条 | [addBox（scene.h L143）](../../raytracer/include/rt/scene.h#L143) 把轴对齐盒的八个角组成六个朝外四边形，[addQuad（scene.h L130）](../../raytracer/include/rt/scene.h#L130) 把每面分成两片三角形，所以每盒产生 12 个三角形。在 `z=−2.72` 放背墙，另在相机后侧布置遮光墙，镜子和玻璃的二次射线能击中它。 |
| 星图与黄铜框 | [makeStarChartTexture（starchart.h L164）](../../raytracer/include/rt/starchart.h#L164) 在 CPU 生成 1024×696 的 RGB 纹理。挂到漫反射背板的材质后，把四角 UV 贴到 `z=−2.60` 的两三角形上。四条金属盒围住边。 |
| 实心玻璃、底座与双环 | 玻璃中心 (0.62,1.22,0.10)、半径 0.78，仍用解析球。[makeCylinderMesh（mesh.h L311）](../../raytracer/include/rt/mesh.h#L311) 生成底座，[makeTorusMesh（mesh.h L218）](../../raytracer/include/rt/mesh.h#L218) 生成双环，再分别旋转平移。步骤 13–16 后，外环、内环、底座、镜框分别使用独立纯金属材质和粗糙度（0.30 / 0.12 / 0.55 / 0.30），旧版 `metallic=0, specularScale=0.12` 仅保留在 `--brass-legacy` 对照中，详见 [07-steps-13-16.md](../progress/07-steps-13-16.md)。 |
| 镜面圆盘 | [makeDiskMesh（mesh.h L278）](../../raytracer/include/rt/mesh.h#L278) 建圆心加圆周的三角扇，局部法线 +Z。将「从镜面指向相机」与「从镜面指向灯」的单位向量相加、归一化，得到目标镜面法线。该角平分方向让相机沿镜中心出的反射指向灯。 |
| 镜面姿态 | [basisFromNormal（night_scene.h L43）](../../raytracer/include/rt/night_scene.h#L43) 用世界上方向和目标法线取两次叉积，得到局部 X、Y 轴。把右、上、法线放进矩阵前三列，世界位置放最后一列。这样局部圆盘的 +Z 就转到所需世界方向。 |
| 航标灯及主照明 | 航标灯是发光圆柱和金属支架。点灯与面灯共享中心 (−2.7,4.5,3.0)，切换其中一种作为主照明。步骤 13–16 后主灯位置、面积、强度、冷色补光、航标辅助光和相机背后冷光都由共享的 `NightLightingPreset` 提供；航标辅助光已移到灯罩外部，背后墙扩大并单独使用冷色照明。场景仍使用较弱的常量环境项。 |
| 固定相机 | `Camera::lookAt((0.1,2,6.25),(0,1.14,−0.05),31°)`。离线成片调整输出大小时复用此机位；展台可拖动相机再通过 Reset camera 回到初始位置。 |

圆柱函数先生成底圈和顶圈的侧壁顶点，侧法线沿径向；再为端盖生成单独的圆心和顶点圈，端盖法线固定为上下方向。两套顶点允许侧壁与盖子的交界有一条硬边。按圆周参数递增排列，底盖得到 −Y，顶盖翻转绕序得到 +Y。[testCylinderCaps（rt_selftest.cpp L709）](../../raytracer/tests/rt_selftest.cpp#L709) 从上下各发一条射线确认端盖为正面命中，且几何法线符号正确。圆盘是一个平面三角扇，扇形索引复用圆心，最后一片用取模连接首尾。

## 2. 星图是怎么画到墙上的

| 函数 | 算法和参数 |
|---|---|
| [StarChartCanvas 构造（starchart.h L47）](../../raytracer/include/rt/starchart.h#L47)、[blend（starchart.h L52）](../../raytracer/include/rt/starchart.h#L52) | 画布分配 `w*h` 个线性 RGB 像素，按从下到上的纹理 v 约定布局。混合时先检查像素边界，按覆盖量 `alpha` 做 `dst*(1−alpha)+src*alpha`。 |
| [drawLine（starchart.h L62）](../../raytracer/include/rt/starchart.h#L62) | 构造线段和线宽的局部扫描盒。测试每个像素中心，把它投影到线段上并将参数 t 夹到 [0,1]，这给出离该像素最近的线段点。距离小于半线宽的像素着色，边缘约一个像素使用渐变覆盖。 |
| [drawCircle（starchart.h L89）](../../raytracer/include/rt/starchart.h#L89)、[fillCircle（starchart.h L109）](../../raytracer/include/rt/starchart.h#L109) | 前者用 `abs(distance−radius)` 找到圆周附近的像素，用类似线段的覆盖量描边。后者用 `radius+0.5−distance` 判断填充覆盖量，因此圆内部着色，边缘渐变。 |
| [fillTriangle（starchart.h L127）](../../raytracer/include/rt/starchart.h#L127) | 在轴对齐扫描盒内，使用二维边函数得到有向子三角形面积，除以原面积得到三个重心权重。三个权重全非负时填入像素，用于北向箭头的尖部。 |
| [makeStarChartTexture（starchart.h L164）](../../raytracer/include/rt/starchart.h#L164) | 先铺深蓝渐变并加中央亮晕，然后画边框、圆、刻度、星座连线、金色星标、北箭头。固定 PCG 种子产生微小星点，最后画细网格。把画布交给 [makeImageTexture（texture.h L154）](../../raytracer/include/rt/texture.h#L154)，包装尺寸、颜色数组和循环设置。 |
| [wrap（texture.h L55）](../../raytracer/include/rt/texture.h#L55)、[sampleImage（texture.h L67）](../../raytracer/include/rt/texture.h#L67) | `wrap` 将 UV 钳位到 [0,1]，循环轴使用 `x-floor(x)`。星图两轴都夹取。用 `u*(w−1)`、`v*(h−1)` 定位四邻，从局部 `fetch` 读取它们，先沿 x 再沿 y 插值。[sample（texture.h L100）](../../raytracer/include/rt/texture.h#L100) 将图像纹理派给这个函数，[resolveAlbedo（scene.h L168）](../../raytracer/include/rt/scene.h#L168) 用三角形插出的 UV 来查颜色。 |

## 3. 展台一帧的调用顺序

| 位置 | 职责及状态 |
|---|---|
| [main（viewer_main.cpp L692）](../../raytracer/src/viewer_main.cpp#L692)、[parseOptions（viewer_main.cpp L65）](../../raytracer/src/viewer_main.cpp#L65) | 解析 `--smoke`、`--hidden`、`--frames`、`--screenshot`，再跑初始化、循环和退出。smoke 创建隐藏窗口，在指定帧抓取整个窗口像素。 |
| [initialize（viewer_main.cpp L176）](../../raytracer/src/viewer_main.cpp#L176) | 用 GLFW 开 OpenGL 3.3 核心窗口，把上下文设为当前并加载 GLEW 函数，再启动 ImGui 后端。初始图像是一张 1×1 RGBA 纹理。然后建场景、读 HDR、缓存灯基准、建 BVH、设置相机和累加缓冲。 |
| [initCamera（viewer_main.cpp L279）](../../raytracer/src/viewer_main.cpp#L279)、[applyCamera（viewer_main.cpp L293）](../../raytracer/src/viewer_main.cpp#L293)、[resetCamera（viewer_main.cpp L299）](../../raytracer/src/viewer_main.cpp#L299) | 由初始位置减目标得到轨道偏移。长度是距离，`atan2(off.x,off.z)` 是偏航，`asin(off.y/distance)` 是俯仰。随后用 `Camera::orbit` 重建相机。Reset 复制已存的基准轨道并清空采样。 |
| [renderWidth（viewer_main.cpp L155）](../../raytracer/src/viewer_main.cpp#L155)、[renderHeight（viewer_main.cpp L159）](../../raytracer/src/viewer_main.cpp#L159)、[resetAccumulation（viewer_main.cpp L374）](../../raytracer/src/viewer_main.cpp#L374) | 前两者以 960×540 为基准，乘分辨率百分比。拖动预览宽度最多 96 px，并保持目标宽高比。重置时清空 Film 和 `samples_`，递增 generation，使尚未完成的旧机位结果在返回后被丢弃。 |
| [applySceneParameters（viewer_main.cpp L311）](../../raytracer/src/viewer_main.cpp#L311)、[applyLightSize（viewer_main.cpp L344）](../../raytracer/src/viewer_main.cpp#L344)、[buildBvh（viewer_main.cpp L352）](../../raytracer/src/viewer_main.cpp#L352) | 按材质名更新玻璃 IOR 和黄铜环粗糙度，把光路、采样和环境选项写入 settings。灯边从原始大小重算，中心固定，调 `L_e A` 保持强度。BVH 在初始化建好，交互开关选择查询后端。 |
| [drawUI（viewer_main.cpp L577）](../../raytracer/src/viewer_main.cpp#L577)、[updateCameraDrag（viewer_main.cpp L560）](../../raytracer/src/viewer_main.cpp#L560) | ImGui 画左侧图和右侧控件。悬停图像后滚轮可改变相机距离，左键拖动调整偏航和俯仰。拖动开始时切到低分辨率预览，松开后回到全分辨率累积。曝光改动只重映射已有线性样本。 |
| [renderInteractiveFrame（viewer_main.cpp L478）](../../raytracer/src/viewer_main.cpp#L478)、[launchBackgroundPass（viewer_main.cpp L498）](../../raytracer/src/viewer_main.cpp#L498)、[collectBackgroundPass（viewer_main.cpp L538）](../../raytracer/src/viewer_main.cpp#L538) | 每帧只轮询后台 pass 是否完成；完成后才在 UI 线程合并累积和上传纹理。后台任务捕获相机、采样设置和当前 generation；相机改变后旧结果不合入新图。预览使用 M=2，机位稳定时最多累积 4 spp；完整分辨率使用面板的 spp/M。 |
| [updateTexture（viewer_main.cpp L564）](../../raytracer/src/viewer_main.cpp#L564) | 每像素取 `accum_/samples_`，再曝光、ACES、sRGB、8 位量化并上传 RGBA8。纹理过滤使用 GL_LINEAR，缩放显示时插值相邻像素。 |
| [run（viewer_main.cpp L720）](../../raytracer/src/viewer_main.cpp#L720) | 每帧轮询系统事件并构建 ImGui 界面；普通模式不等待后台光追，smoke 模式可选择同步验收或 `--async-smoke` 后台路径。交换缓冲显示，smoke 在退出前用 `glReadPixels` 读取画面。 |
| [saveScreenshot、writeScreenshotPair、timestampedScreenshotPath](../../raytracer/src/viewer_main.cpp) | 按钮把当前显示分支的 RGBA8 转成 RGB，smoke 则从完整窗口读回并翻成自上而下的 RGB；共用同一套函数配对写出 PPM 和 PNG。按钮使用时间戳，命令行保留指定路径或默认固定文件名。 |
| [shutdown](../../raytracer/src/viewer_main.cpp) | 请求取消并等待后台任务结束，再依次删除 GL 纹理、释放 ImGui 后端和上下文、销毁窗口并终止 GLFW。 |

### 哪些地方可以联系到以前的 OpenGL 作业

OpenGL 负责纹理显示和界面，CPU 后台执行光追。拖动预览宽度上限为 96 px，M=2，新机位提交间隔至少 33 ms。首轮采样像素中心，停住后追加抖动样本。松开后单独累积正常画质。材质、灯光和 BVH 参数变化会请求取消旧任务，主循环继续响应，等后台退出后再更新共享场景。高分辨率、关闭 BVH 或提高灯面采样数都会增加收敛时间。

### 清晰度与显示选项

默认窗口的图像区域为 992×558。Balanced 和 Clean 均以此为 100% 分辨率，分别使用 12 spp、M=4 和 32 spp、M=8。Fast 降到 40%。展台使用随机平移的 R2 子像素序列。Denoise 切换显示分支，开启时先按每个样本的 RGB 峰值压缩高光，再对显示图抑制孤立亮点和双边滤波。此处理会改变真实高光的亮度。关闭后显示原始线性累积的色调映射结果。保存截图使用当前显示分支。

### 截图格式与文件命名

交互式 **Save screenshot** 只保存当前渲染图；smoke 保存含面板的完整 `1400×820` 窗口。两条路径都先取得从上到下排列的 8 位 RGB，再交给 `writeScreenshotPair()`。PPM 直接写 P6 数据，PNG 用 stb_image_write 无损编码，因此同一对文件的解码像素逐字节一致。PNG 实现只在 [stb_image_write_impl.cpp](../../raytracer/src/stb_image_write_impl.cpp) 展开，构建脚本将它加入 `$ViewerSources`；查看器运行时不调用 Python。

| 触发方式 | 文件命名 |
|---|---|
| Save screenshot | `../renders/viewer_screenshot_YYYYMMDD_HHMMSS.ppm` 和同名 `.png`，使用本机时区 |
| 同秒重复点击或名字已占用 | 共用 `_2`、`_3` 等编号；任一格式已存在都会跳过该名字 |
| smoke 未指定 `--screenshot` | `../renders/viewer_smoke.ppm` 和 `viewer_smoke.png`，不附加时间戳 |
| `--screenshot xxx.ppm` 或 `xxx.png` | 保留显式路径，同时输出同 stem 的另一格式，重复执行覆盖该文件对 |

输出目录需要已存在；写盘失败时会输出具体路径，smoke 返回非零退出码。PPM 仍保留给 `verify.py phase5` 检查；自动生成的 PNG 可直接查看。以下命令从 `raytracer` 运行：

```powershell
.\build\viewer.exe --smoke --frames 3
.\build\viewer.exe --async-smoke --screenshot build\async.png
.\build\viewer.exe --drag-smoke --screenshot build\drag.ppm
```

### 自适应采样与几何引导降噪

静止画面以 [Progressive](../../raytracer/include/rt/progressive.h) 逐像素累计，替代上文的全局除法与显示双边滤波。`Adaptive` 开启时，从第 6 轮开始每两轮检查无纹理 Lambert 像素的亮度样本方差。若 `sqrt(s²/n) < 0.003 + 0.045 * mean` 就停采，之后按实际计数求均值。R2 样本相关，此规则是启发式，可能漏掉罕见高光。已观察到材质切换的像素、贴图、金属、镜面和玻璃采满上限。Fast 默认只有 4 轮，不触发停采。`avg spp` 为实际主射线数除以像素数。

`Denoise` 即时切换原始平均值和高光压缩后的两轮 5×5 À-Trous 输出。滤波间隔为 1、2，以第一交点的深度、法线、反照率、材质及在线亮度方差调权，跨材质像素和非目标表面跳过空间滤波。两种输出在后台同时生成，关闭显示开关仍会计算滤波。拖动预览沿用轻量显示滤波。`--drag-smoke` 使用隐藏窗口，跳过交换缓冲并等待事件最多 4 ms，计数反映纹理更新，不能直接解释为屏幕帧率。

在 `raytracer` 下运行以下独立对照，先用 `build.ps1` 创建 build 目录。

```powershell
g++ -std=c++17 -O2 -fno-tree-vectorize -Wall -Wextra -Iinclude -Ithird_party tests/progressive_bench.cpp src/stb_image_impl.cpp -o build/progressive_bench.exe
.\build\progressive_bench.exe
```

320×180、M=4、上限 12 spp，固定种子 2026，四次轮换顺序。参考图使用种子 947、64 spp。四组与参考图均使用同一高光压缩，RMSE 在色调映射前计算。计时包含逐轮采样、累积和所选滤波，不含场景初始化、图像写盘和 UI。本机 30 工作线程的单机位记录如下。

| 模式 | 平均 spp | 射线总数 | 耗时中位数 ms | 全图 RMSE |
|---|---:|---:|---:|---:|
| 统一 | 12 | 6945639 | 871.25 | 0.016433 |
| 统一 + À-Trous | 12 | 6945639 | 977.95 | 0.016195 |
| 自适应 | 8.92 | 5526398 | 738.75 | 0.016740 |
| 自适应 + À-Trous | 8.92 | 5526398 | 760.20 | 0.016268 |

## 4. 六组如何复现

[run_final.ps1 的 Render-Case（run_final.ps1 L34）](../../raytracer/scripts/run_final.ps1#L34) 固定 `night`、BVH、HDR 和线程，每次构造一个 CLI 命令，从输出中的 `time=… ms` 取耗时。生成的 PPM 和本次 [整帧参数与时间](../../renders/final/final_performance.csv) 放在 `renders/final`。同组相机、种子和分辨率一致，各组只主动改变表中的对象。

| 对照 | 独立变化 |
|---|---|
| 立镜 | `--mirror 1/0` |
| 实心球 | `--ior 1.0/1.5` |
| 黄铜双环 | `--roughness 0.12/0.35/0.65`，同机位 4 spp |
| HDR | `--env-rotation 0/90/180` |
| 主灯 | `--area 0/1` |
| 相机样本 | `--spp 1/2/4` |

在 `project/raytracer` 下执行以下命令。Python 要能导入 NumPy 和 Pillow。构建脚本会把 `third_party/lib` 里的 GLFW、GLEW DLL 复制到 `build/`。

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -Viewer
powershell -ExecutionPolicy Bypass -File scripts\run_final.ps1 -SkipBuild
.\build\viewer.exe --smoke --hidden --frames 3 --screenshot ..\renders\viewer_smoke.ppm
$graphicsPython = Get-Command python -All | Where-Object {
    & $_.Source -c "import numpy, PIL" 2>$null
    $LASTEXITCODE -eq 0
} | Select-Object -First 1 -ExpandProperty Source
if (-not $graphicsPython) { throw "Python with NumPy and Pillow is required" }
& $graphicsPython scripts\verify.py png '..\renders\final\*.ppm'
& $graphicsPython scripts\make_contact_sheet.py
& $graphicsPython scripts\verify.py phase5
```

[拼图入口（make_contact_sheet.py L70）](../../raytracer/scripts/make_contact_sheet.py#L70) 按组排版。[cmd_phase5（verify.py L828）](../../raytracer/scripts/verify.py#L828) 检查镜中亮灯、球内折射变化、铜环区域变化、环境旋转、点面灯差异、采样变化和展台截图。主图的 3 spp、M=6 适合作为快速验收，阴影仍有可见噪声。调整成片采样时，优先按第 10、11 步区分要降低的是像素锯齿还是灯面噪声。[实现审阅与验收复现](13-verification.md)
