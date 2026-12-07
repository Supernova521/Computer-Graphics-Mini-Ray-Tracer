# 第 12 步　把星图室装起来，并逐帧显示在展台

主画面有三个读图锚点。左侧立镜里能找到画面外的航标灯，中间玻璃球让背板的星线弯折，黄铜双环用高光把轮廓从深蓝背景中提出来。从 [makeNightScene（night_scene.h L64）](../../raytracer/include/rt/night_scene.h#L64) 打开源码，就能按顺序找到这些几何、材质和灯光。[主视觉](../../renders/final/final_hero.png) · [六组拼图](../../renders/final_contact_sheet.png) · [展台截图](../../renders/viewer_smoke.png)

## 1. 主场景怎样搭出来

离线的 `render --scene night` 和展台的初始化都调用同一个 `makeNightScene(ior,ringRoughness)`。它返回 `SceneSetup`，包含图元、光源、纹理和固定机位。坐标 y 向上，桌面 y=0，相机位于 +Z 一侧。

| 在场景函数里按顺序找 | 要看哪个函数，理解哪项数据 |
|---|---|
| 石台、金边、背墙和木条 | [addBox（scene.h L143）](../../raytracer/include/rt/scene.h#L143) 把轴对齐盒的八个角组成六个朝外四边形，[addQuad（scene.h L130）](../../raytracer/include/rt/scene.h#L130) 把每面分成两片三角形，所以每盒产生 12 个三角形。在 `z=−2.72` 放背墙，另在相机后侧布置遮光墙，镜子和玻璃的二次射线能击中它。 |
| 星图与黄铜框 | [makeStarChartTexture（starchart.h L164）](../../raytracer/include/rt/starchart.h#L164) 在 CPU 生成 1024×696 的 RGB 纹理。挂到漫反射背板的材质后，把四角 UV 贴到 `z=−2.60` 的两三角形上。四条金属盒围住边。 |
| 实心玻璃、底座与双环 | 玻璃中心 (0.62,1.22,0.10)、半径 0.78，仍用解析球。[makeCylinderMesh（mesh.h L311）](../../raytracer/include/rt/mesh.h#L311) 生成底座，[makeTorusMesh（mesh.h L218）](../../raytracer/include/rt/mesh.h#L218) 生成双环，再分别旋转平移。环材质保留漫反射的金色，代码把 `metallic` 设为 0、`specularScale` 设为 0.12，让 GGX 高光作为亮边。测试架里的纯金属仍使用 1 和 1。 |
| 镜面圆盘 | [makeDiskMesh（mesh.h L278）](../../raytracer/include/rt/mesh.h#L278) 建圆心加圆周的三角扇，局部法线 +Z。将「从镜面指向相机」与「从镜面指向灯」的单位向量相加、归一化，得到目标镜面法线。该角平分方向让相机沿镜中心出的反射指向灯。 |
| 镜面姿态 | [basisFromNormal（night_scene.h L43）](../../raytracer/include/rt/night_scene.h#L43) 用世界上方向和目标法线取两次叉积，得到局部 X、Y 轴。把右、上、法线放进矩阵前三列，世界位置放最后一列。这样局部圆盘的 +Z 就转到所需世界方向。 |
| 航标灯及主照明 | 航标灯是发光圆柱和金属支架。点灯与面灯共享中心 (−2.7,4.5,3.0)，切换其中一种作为主照明。另有低强度点光做冷补光、航标灯补光和背侧补光。场景仍使用较弱的常量环境项。 |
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
| [renderWidth（viewer_main.cpp L149）](../../raytracer/src/viewer_main.cpp#L149)、[renderHeight（viewer_main.cpp L152）](../../raytracer/src/viewer_main.cpp#L152)、[resetAccumulation（viewer_main.cpp L365）](../../raytracer/src/viewer_main.cpp#L365) | 前两者以 960×540 为基准，乘分辨率百分比。拖动预览约降至三分之一，并保留最小 160×90。重置时将 Film 和 `samples_` 清零，同时设置渲染参数和相机尺寸。 |
| [applySceneParameters（viewer_main.cpp L311）](../../raytracer/src/viewer_main.cpp#L311)、[applyLightSize（viewer_main.cpp L344）](../../raytracer/src/viewer_main.cpp#L344)、[buildBvh（viewer_main.cpp L352）](../../raytracer/src/viewer_main.cpp#L352) | 按材质名更新玻璃 IOR 和黄铜环粗糙度，把光路、采样和环境选项写入 settings。灯边从原始大小重算，中心固定，调 `L_e A` 保持强度。BVH 在初始化建好，交互开关选择查询后端。 |
| [drawUI（viewer_main.cpp L471）](../../raytracer/src/viewer_main.cpp#L471)、[updateCameraDrag（viewer_main.cpp L454）](../../raytracer/src/viewer_main.cpp#L454) | ImGui 画左侧图和右侧控件。悬停图像后滚轮可改变相机距离，左键拖动调整偏航和俯仰。拖动开始时清空并切低分辨率，释放后回到常态分辨率重新累加。改曝光会用现有的线性样本重新上传显示颜色。 |
| [renderOnePass（viewer_main.cpp L378）](../../raytracer/src/viewer_main.cpp#L378) | 进度未达到目标时，以现在的 `samples_` 作 `sampleOffset` 用 CPU 渲染 1 spp。每个像素加到 `accum_`，总样本数加一。拖动时用 4 spp 上限、每着色点 M=1，常态用面板设定值。 |
| [updateTexture（viewer_main.cpp L406）](../../raytracer/src/viewer_main.cpp#L406) | 每像素取 `accum_/samples_`，然后曝光、ACES、sRGB 和 8 位量化，打包成 RGBA8。`glTexImage2D` 将连续的 CPU 字节交给 OpenGL，ImGui::Image 使用该纹理 ID 把画面画在窗口中。纹理过滤使用 GL_LINEAR，缩放展示时混合相邻像素。 |
| [run（viewer_main.cpp L613）](../../raytracer/src/viewer_main.cpp#L613) | 每帧轮询系统事件并构建 ImGui 界面，按需计算一轮 CPU 样本，再设置 OpenGL 视口、清屏、绘制 ImGui 数据。普通模式交换缓冲显示；smoke 在交换前用 `glReadPixels` 读取当前完整画面。 |
| [saveScreenshot（viewer_main.cpp L434）](../../raytracer/src/viewer_main.cpp#L434)、[shutdown（viewer_main.cpp L675）](../../raytracer/src/viewer_main.cpp#L675) | 保存按钮把 CPU 累加图均值写成 PPM，画面只包括渲染图；smoke 的窗口读回还含面板，写盘时反转行序。退出时依次删除 GL 纹理、释放 ImGui 后端和上下文、销毁窗口并终止 GLFW。 |

### 哪些地方可以联系到以前的 OpenGL 作业

窗口事件、视口、二维纹理上传和 ImGui 后端仍走 OpenGL。球三角形求交、BVH、BRDF、阴影与折射都在 CPU 的 C++ 循环中算完，GPU 收到的是已经编码的画面。此处使用的展示 shader 由 ImGui OpenGL3 后端提供，相关编译单元在 [build.ps1 的 Build-Target（build.ps1 L50）](../../raytracer/scripts/build.ps1#L50) 及 `-Viewer` 分支中一同编译。交互时每帧只追踪约 12 毫秒，画面从上往下补齐，窗口在出图期间仍能响应。拖动相机时保留上一张画面，停住后再按新机位重算。大分辨率、关闭 BVH 或提高灯面样本仍会让整张图更慢补完。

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
& $graphicsPython scripts\verify.py png '..\renders\final\*.ppm' ..\renders\viewer_smoke.ppm
& $graphicsPython scripts\make_contact_sheet.py
& $graphicsPython scripts\verify.py phase5
```

[拼图入口（make_contact_sheet.py L70）](../../raytracer/scripts/make_contact_sheet.py#L70) 按组排版。[cmd_phase5（verify.py L828）](../../raytracer/scripts/verify.py#L828) 检查镜中亮灯、球内折射变化、铜环区域变化、环境旋转、点面灯差异、采样变化和展台截图。主图的 3 spp、M=6 适合作为快速验收，阴影仍有可见噪声。调整成片采样时，优先按第 10、11 步区分要降低的是像素锯齿还是灯面噪声。[实现审阅与验收复现](13-verification.md)
