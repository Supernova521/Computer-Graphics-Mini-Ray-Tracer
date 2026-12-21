# 夜航星图室 · Mini Ray Tracer

计算机图形学选题 9 的 CPU 光线追踪项目。目标：搭一台黄铜星仪，让观众在立镜中发现画面外的航标灯，透过玻璃球看到弯折的星图；完成方案中的 12 步开发、六组同机位对照、BVH 性能实验与 OpenGL + ImGui 交互展台。当前已继续完成路线图的步骤 13–20：玻璃透射阴影与吸收、黄铜材质校准、共享灯光预设与镜中环境，以及近端优先遮挡遍历、SAH BVH、分块调度和三后端对照实验。

- 方案原文：[`Mini_Ray_Tracer.html`](Mini_Ray_Tracer.html)
- 总体计划：[`docs/00-plan.md`](docs/00-plan.md)
- 后续路线图：[`docs/01-roadmap.md`](docs/01-roadmap.md)
- 进度总表：[`PROGRESS.md`](PROGRESS.md)
- [步骤 13–16 开发与验收记录](docs/progress/07-steps-13-16.md)
- [步骤 17–20 开发与验收记录](docs/progress/08-steps-17-20.md)
- [步骤 17–20 自动验证报告](renders/extension/bvh_report.md)
- [展台优化记录（后台渲染、自适应采样与降噪）](docs/progress/06-viewer-optimization.md)
- 逐部分详细记录：[`docs/progress/`](docs/progress/)
- 构图参考：[`docs/reference/`](docs/reference/)
- 步骤 12 基准拼图：[`renders/final_contact_sheet.png`](renders/final_contact_sheet.png)
- 步骤 12 基准主视觉：[`renders/final/final_hero.png`](renders/final/final_hero.png)
- 步骤 13–16 最终灯光图：[`renders/extension/step16/step16_final.png`](renders/extension/step16/step16_final.png)
- 展台截图：[`renders/extension/step16/viewer_optics.png`](renders/extension/step16/viewer_optics.png)
- 步骤 19 展台计时/新控件截图：[`renders/extension/step19/viewer_timing.png`](renders/extension/step19/viewer_timing.png)
- 步骤 20 三后端帧拼图：[`renders/extension/step20/step20_frames_sheet.png`](renders/extension/step20/step20_frames_sheet.png)
- 步骤 20 差异图（全黑表示逐像素一致）：[`renders/extension/step20/step20_diff_sheet.png`](renders/extension/step20/step20_diff_sheet.png)

## 第一次读项目

从[十二步源码导读](docs/walkthrough/00-start.md)进入。每一步有独立文档，包含源码行号、函数参数与执行顺序、数学原理和运行示例。[实现审阅与复验](docs/walkthrough/13-verification.md)记录了本次修复、验收结果与当前实现边界。

## 完成状态

| 步骤 | 内容 | 状态 |
|---|---|---|
| 1–3 | 相机与出图、解析球、三角形 / 暴力基线 / Hand-1 网格 | ✅ |
| 4–6 | 点光硬阴影、镜面反射、实心玻璃折射 | ✅ |
| 7–8 | AABB + BVH、计时与规模实验、HDR 环境贴图 | ✅ |
| 9–11 | GGX 金属、蒙特卡洛采样、矩形面光源与软阴影 | ✅ |
| 12 | 夜航星图室整合、六组同机位对照、ImGui 展台 | ✅ |
| 13–16 | 玻璃透射阴影、`sigmaA` 吸收、黄铜校准、共享灯光预设与镜中环境 | ✅ |
| 17–20 | 近端优先遮挡、SAH BVH、分块调度与计时、暴力/中位数/SAH 三后端对照 | ✅ |

当前单元测试累计 **6292 项检查，0 失败**（步骤 1–20）；步骤 13–16 的 `verify_optics.py` 为 **28/28 必需检查通过**，步骤 17–20 的 `verify_phase2_extension.py` 为 **29/29 必需检查通过**（另有 3 项 viewer 日志检查通过）。步骤 12 的 `renders/final/` 基准图保留，新验收产物在 `renders/extension/`。

## 快速开始

环境：Windows + g++（MSYS2 UCRT64 15.2.0）+ Python（numpy/Pillow/matplotlib，仅验证脚本需要）。GLM、ImGui、GLFW、GLEW 与 assimp 已放在 `raytracer/third_party`。下面的命令都在 `project` 目录执行。

```powershell
# 1. 构建离线渲染器与单元测试（输出 raytracer\build\night_rt.exe）
powershell -ExecutionPolicy Bypass -File raytracer\scripts\build.ps1

# 2. 单元测试
.\raytracer\build\rt_selftest.exe

# 3. 分阶段复现（每步都会重新出图并验证）
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase1.ps1   # 步骤 1–3
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase2.ps1   # 步骤 4–6
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase3.ps1   # 步骤 7–8
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase4.ps1   # 步骤 9–11

# 4. 步骤 12：六组同机位对照 + 主视觉
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_final.ps1

# 4b. 步骤 13–16：光学与灯光全部图、展台截图和自动验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_optics.ps1

# 4c. 步骤 17–20：遮挡/SAH/调度/三后端对照与自动验证（整帧暴力对照需数分钟）
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_bvh.ps1

# 5. 交互展台（构建时会把 GLFW、GLEW 的 DLL 复制到 build\）
powershell -ExecutionPolicy Bypass -File raytracer\scripts\build.ps1 -Viewer
Push-Location raytracer
# 自动生成 viewer_smoke.ppm 和同名 PNG。
.\build\viewer.exe --smoke --hidden --frames 3 --screenshot ..\renders\viewer_smoke.ppm
Pop-Location

# 6. 手动渲染示例（在 raytracer 下）
cd raytracer
.\build\night_rt.exe render --scene night --area 1 --area-samples 4 `
    --width 800 --height 450 --spp 2 --bvh 1 `
    --env assets\studio_small_01_1k.hdr --env-intensity 0.75 `
    --out ..\renders\demo.ppm
$graphicsPython = Get-Command python -All | Where-Object {
    & $_.Source -c "import numpy, PIL" 2>$null
    $LASTEXITCODE -eq 0
} | Select-Object -First 1 -ExpandProperty Source
if (-not $graphicsPython) { throw "Python with NumPy and Pillow is required" }
& $graphicsPython scripts\verify.py png ..\renders\demo.ppm

# 7. 单项验证
& $graphicsPython scripts\verify.py png '..\renders\final\*.ppm'
& $graphicsPython scripts\make_contact_sheet.py
& $graphicsPython scripts\verify.py phase5
```

查看器截图会同时保存 **PPM 和 PNG**，两份文件使用相同的 8 位 RGB 像素，PNG 可直接打开，PPM 保留用于验收。截图由查看器内置编码器写出，运行时无需 Python 或 Pillow。

交互面板的 **Save screenshot** 保存当前渲染图，文件名为 `renders/viewer_screenshot_YYYYMMDD_HHMMSS.ppm` 和同名 `.png`，时间使用本机时区。同秒重复保存会追加 `_2`、`_3` 等编号；任一格式已存在都会避开该名字。smoke 截取含面板的整个窗口，默认仍写 `renders/viewer_smoke.ppm`，并额外生成 `viewer_smoke.png`。`--screenshot xxx.ppm` 或 `xxx.png` 保留指定路径，同时写出同 stem 的另一格式；命令行截图不追加时间戳，重复运行会覆盖指定文件对。

> Windows PowerShell 默认禁止运行未签名 `.ps1`，因此使用 `-ExecutionPolicy Bypass -File`；脚本统一保存为 UTF-8 with BOM。
> 主程序可执行文件名为 `build\night_rt.exe`：本机安全策略会删除名为 `raytracer.exe` 的 `-O2` 产物，改用该名字并在构建脚本中固定（详见 `docs/progress/05-step-12.md` 第 7 节）。

## 目录结构

```
project/
├─ raytracer/
│  ├─ include/rt/            # core / camera / film / geometry / scene / bvh / envmap /
│  │                         # integrator / scenes / night_scene / starchart / ...
│  ├─ src/main.cpp           # 离线 CLI（render / bench / bvhcheck / schedulebench / envprobe / envdump）
│  ├─ src/viewer_main.cpp    # OpenGL 3.3 + ImGui 交互展台
│  ├─ src/stb_image_impl.cpp # stb_image 唯一实现单元
│  ├─ tools/                 # Hand.fbx → RTMESH1
│  ├─ tests/rt_selftest.cpp  # 数值 / 逻辑单元测试
│  ├─ scripts/               # build / run_phase1-4 / run_final / run_extension_optics / run_extension_bvh / verify / verify_phase2_extension / contact sheet
│  ├─ assets/                # hand_static.mesh、Hand.fbx、studio_small_01_1k.hdr
│  ├─ third_party/           # stb_image.h、GLM、ImGui、GLFW/GLEW/assimp
│  └─ build/                 # night_rt.exe、viewer.exe、rt_selftest.exe
├─ renders/                  # 步骤图、final/（步骤 12 基准）、extension/（步骤 13–20）、BVH CSV
├─ docs/
│  ├─ 00-plan.md
│  ├─ reference/
│  ├─ walkthrough/           # 十二步源码讲解、导读、复验
│  └─ progress/              # 阶段开发记录
├─ PROGRESS.md
└─ Mini_Ray_Tracer.html
```

## 复用的素材 / 第三方

| 内容 | 现在的位置 | 使用方式 |
|---|---|---|
| GLM 0.9.8.5 | `raytracer/third_party/glm` | `-Ithird_party` |
| stb_image.h | `raytracer/third_party/stb_image.h` | HDR 解码 |
| stb_image_write.h v1.19 | `raytracer/third_party/stb_image_write.h` | 查看器原生 PNG 截图；单独的 `stb_image_write_impl.cpp` 实现单元 |
| studio_small_01_1k.hdr（1024×512） | `raytracer/assets/studio_small_01_1k.hdr` | 环境贴图 |
| Hand.fbx（17,448 三角形） | `raytracer/assets/Hand.fbx` | 已导出为 `assets/hand_static.mesh`；需要重导时用 `-All` |
| assimp.dll | `raytracer/third_party/lib/assimp.dll` | 仅 `build.ps1 -All` 构建导出工具 |
| GLFW 3.4 / GLEW 2.2 | `raytracer/third_party/lib` | 构建展台时复制到 `raytracer/build/` |
| ImGui 1.93 WIP | `raytracer/third_party/imgui` | 展台 UI |
| 构图参考 | 方案 HTML 内嵌 webp | `docs/reference/reference_*.png` |

## 渲染器设计要点

- 坐标：桌面 `y=0`，`+Y` 向上，相机在 `+Z`；单位约等于米。
- 线性 RGB 缓冲，输出阶段统一 ACES 色调映射 + sRGB 编码；调试视图不做色调映射。
- `Hit` 同时保存几何法线与着色法线：前者用于正反面 / 阴影偏移 / 折射，后者用于光照。
- 随机流由 `(seed, pixel, sample, dimension)` 唯一决定，多线程逐字节可复现；`sampleOffset` 支持渐进式累积。
- 点光 / 面光统一按“入射辐亮度 × BRDF × 余弦 × 可见性”累加；面光按面积采样，灯面缩放时保持正向强度 Le·A。
- 玻璃阴影默认走直线透射：不透明体挡黑，玻璃界面按 `1−F` 衰减，按介质分段应用 `exp(−sigmaA·d)`；`--shadow-mode binary` 保留旧的二值遮挡。该近似不产生焦散。
- 夜景灯光位置、尺寸和强度由 `NightLightingPreset` 统一提供；离线 `--light-preset` 与展台下拉共用同一组预设，主灯始终只启用面光或点光之一。
- BVH：默认质心最长轴中位数分割，可选 16 桶 SAH；叶 6（SAH 最多放宽到 4×leafSize，超过强制切分）；近端优先遮挡遍历、提前退出；与暴力遍历共用 `hitPrecedes` 并列规则。
- 调度：行 / 16×16 / 32×16 动态任务队列，任务与像素循环都检查取消标志；随机流固定，线程数和调度不改变结果；viewer 后台结果按 generation 丢弃过期任务。
- 对照基准：4096 条固定射线逐条核对命中、材质、`t` 与遮挡；整帧 5 轮轮转计时并保留所有原始值。

## 验证结果摘要

- 球体圆度：16:9 = 164×164，9:16 = 290×290。
- 图元顺序反转：`max diff = 0`；棋格 UV 预测总体 98.06%。
- 阴影移动 209.7 px；镜面开关高亮 473 → 0。
- 玻璃 IOR 1.0/1.5 球内平均差 0.2960。
- BVH 在 1/4/16 只手的 4,096 射线基准中均无命中差异；测试图像的暴力/BVH 逐像素差为 0。[基准 CSV](renders/bench_bvh.csv)
- HDR 1024×512；环境旋转 0/90/180 有明显变化。
- GGX 亮像素 1,486 → 12,261 → 23,310（0.12/0.35/0.65）。
- 同种子 1/4 线程 MD5 一致；spp 1/4/16 RMSE 0.05406/0.02734/0.01178。
- 面光源边缘梯度 0.00773 → 0.00708 → 0.00567；M 的 RMSE 0.262/0.128/0.058。
- 星图室 39,899 图元、16,383 BVH 节点；二值阴影时 800×450 / 2 spp / M=4 约 6 s（4 线程）；默认透射阴影会明显更慢。步骤 17/19 的二值遮挡优化与调度计时见 `renders/extension/bvh_report.md`；透射路径仍按多界面最近命中处理。
- 六组最终对照 + 主视觉 900×506 全部生成，`phase5` 全部 PASS（步骤 12 基准；之后灯光参数已更新为步骤 16 的预设）。
- 步骤 13：无球 vs IOR 1.0 线性最大差 2.38e-7；正入射 IOR 1.5 阴影透射率 0.92160。
- 步骤 14：淡蓝球心/边缘透过率约 (0.565/0.848/0.935)/(0.599/0.862/0.941)，与 Beer–Lambert 最大相对误差 0.07%；琥珀 0.08%。
- 步骤 15：纯金属高光覆盖 2.09% → 9.16% → 17.38%（粗糙度 0.12/0.30/0.55）；旧参数 28.73%。
- 步骤 16：灯面尺寸 ×0.75/1.0/1.5 时 `Le×A` 恒定 (600,516,420)，`Le` 为 303.030/170.455/75.758；`verify_optics.py` 28/28 通过。
- 步骤 17：三类遮挡结果差异 0；近端优先 AABB 测试 211,834 → 208,798；1024 射线最近命中加速 110.88×、差异 0。
- 步骤 18：12 棵测试树全部校验通过；星图室 median/SAH 节点 16,383/17,953、最大深度 13/19、建树 8.11/24.30 ms。
- 步骤 19：3 调度 × 3 线程的 18 组图像哈希一致；viewer 静止 pass 的 trace 占 91.5–97.8%、worker 启动 <2%、纹理上传 2–6%；拖动预览单独记录在 [viewer_drag.log](renders/extension/step19/viewer_drag.log)，常驻线程池原型因总收益不稳定及间歇挂起未保留；Reset camera 期间的过期后台任务被丢弃。
- 步骤 20：4 组 × 4096 固定射线及整帧都逐像素一致；星图室 SAH 比 median 快约 10×，但 hand1/hand16 的 SAH 纯渲染略慢，建树合计也更慢。详见 [bvh_report.md](renders/extension/bvh_report.md)。

## 阶段开发记录

- 第 1 部分（步骤 1–3）：[`docs/progress/01-steps-1-3.md`](docs/progress/01-steps-1-3.md)
- 第 2 部分（步骤 4–6）：[`docs/progress/02-steps-4-6.md`](docs/progress/02-steps-4-6.md)
- 第 3 部分（步骤 7–8）：[`docs/progress/03-steps-7-8.md`](docs/progress/03-steps-7-8.md)
- 第 4 部分（步骤 9–11）：[`docs/progress/04-steps-9-11.md`](docs/progress/04-steps-9-11.md)
- 第 5 部分（步骤 12）：[`docs/progress/05-step-12.md`](docs/progress/05-step-12.md)
- 扩展步骤 13–16：[`docs/progress/07-steps-13-16.md`](docs/progress/07-steps-13-16.md)
- 扩展步骤 17–20：[`docs/progress/08-steps-17-20.md`](docs/progress/08-steps-17-20.md)
