# 项目进度总表 · 夜航星图室 Mini Ray Tracer

> 本文件是全局进度索引；每个部分的详细说明（逐文件、逐段作用、测试结果、问题修复）在 `docs/progress/` 下。
> 方案原文：`project/Mini_Ray_Tracer.html`；总体计划：`docs/00-plan.md`。

[十二步源码导读](docs/walkthrough/00-start.md) · [实现审阅与复验](docs/walkthrough/13-verification.md) · [步骤 13–16 光学与灯光](docs/progress/07-steps-13-16.md)

## 12 步实施状态

| 步骤 | 内容 | 状态 | 函数讲解 | 主要产物 |
|---:|---|---|---|---|
| 1 | 相机与出图 | ✅ 已完成 | [第 1 步](docs/walkthrough/01-camera-film.md) | `renders/step1_direction*.png` |
| 2 | 解析球求交 | ✅ 已完成 | [第 2 步](docs/walkthrough/02-spheres.md) | `renders/step2_sphere_normals_*.png` |
| 3 | 三角形与暴力基线 | ✅ 已完成 | [第 3 步](docs/walkthrough/03-triangles-mesh.md) | `renders/step3_checker*.png`、`step3_hand.png` |
| 4 | 点光源与硬阴影 | ✅ 已完成 | [第 4 步](docs/walkthrough/04-point-shadows.md) | `renders/step4_shadow_*.png` |
| 5 | 镜面反射 | ✅ 已完成 | [第 5 步](docs/walkthrough/05-mirror.md) | `renders/step5_mirror*.png` |
| 6 | 实心玻璃折射 | ✅ 已完成 | [第 6 步](docs/walkthrough/06-glass.md) | `renders/step6_glass_ior*.png` |
| 7 | AABB、BVH 与计时 | ✅ 已完成 | [第 7 步](docs/walkthrough/07-bvh.md) | `renders/step7_*.png`、`bench_bvh.csv` |
| 8 | HDR 环境贴图 | ✅ 已完成 | [第 8 步](docs/walkthrough/08-hdr.md) | `renders/step8_env_rot*.png` |
| 9 | GGX 金属直接光照 | ✅ 已完成 | [第 9 步](docs/walkthrough/09-ggx.md) | `renders/step9_rough*.png` |
| 10 | 简单蒙特卡洛采样 | ✅ 已完成 | [第 10 步](docs/walkthrough/10-sampling.md) | `renders/step10_spp*.png` |
| 11 | 矩形面光源与软阴影 | ✅ 已完成 | [第 11 步](docs/walkthrough/11-area-light.md) | `renders/step11_*.png` |
| 12 | 整合星图室与交互演示 | ✅ 已完成 | [第 12 步](docs/walkthrough/12-night-viewer.md) | `renders/final/*`、`final_contact_sheet.png`、`viewer_smoke.png` |

## 扩展步骤 13–16（2026-12-21 完成）

| 步骤 | 内容 | 状态 | 验收产物 |
|---:|---|---|---|
| 13 | 玻璃透射阴影（直线透射率、二值/透射切换） | ✅ 已完成 | [Step 13 拼图](renders/extension/step13/step13_contact.png) |
| 14 | 玻璃厚度与 `sigmaA` 吸收、三种颜色预设 | ✅ 已完成 | [Step 14 拼图](renders/extension/step14/step14_contact.png) |
| 15 | 黄铜四部件粗糙度、旧参数对照、直接光/环境分离 | ✅ 已完成 | [Step 15 拼图](renders/extension/step15/step15_brass_contact.png) |
| 16 | 共享灯光预设、航标辅助光外移、镜中背景墙 | ✅ 已完成 | [Step 16 最终灯光](renders/extension/step16/step16_final.png) |

专项验证 `verify_optics.py` 为 **28/28 必需检查通过**，完整说明见 [07-steps-13-16.md](docs/progress/07-steps-13-16.md)。旧的 `renders/final/` 作为步骤 12 基准保留。

## 当前可运行功能

下面的命令都在 `project` 目录执行。

```powershell
# 构建
powershell -ExecutionPolicy Bypass -File raytracer\scripts\build.ps1

# 单元测试（步骤 1–16；当前累计 6226 项检查）
.\raytracer\build\rt_selftest.exe

# 重现第 1 部分全部图与验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase1.ps1

# 重现第 2 部分全部图与验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase2.ps1

# 重现第 3 部分全部图、基准与验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase3.ps1

# 重现第 4 部分全部图与验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_phase4.ps1

# 步骤 12：六组同机位对照 + 主视觉
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_final.ps1

# 步骤 13–16：光学与灯光全部图、展台截图、自测与图像验证
powershell -ExecutionPolicy Bypass -File raytracer\scripts\run_extension_optics.ps1

# 步骤 12：交互展台（构建时复制 GLFW、GLEW DLL，再做隐藏窗口截图）
powershell -ExecutionPolicy Bypass -File raytracer\scripts\build.ps1 -Viewer
Push-Location raytracer
.\build\viewer.exe --smoke --hidden --frames 3 --screenshot ..\renders\viewer_smoke.ppm
Pop-Location

# 单张渲染（示例）
cd raytracer
.\build\night_rt.exe render --scene night --area 1 --area-samples 4 --width 800 --height 450 --spp 2 --bvh 1 --env assets\studio_small_01_1k.hdr --out ..\renders\demo.ppm
```

> 主程序可执行文件名为 `build\night_rt.exe`（原因见 `docs/progress/05-step-12.md` 第 7 节）。

## 验证快照

- 单元测试：`checks 6226 / failures 0`（步骤 1–16）
- 球体圆度：16:9 = 164×164，9:16 = 290×290
- 图元顺序反转：`max diff = 0`
- 棋格 UV 预测：总体 98.06%，对角线两侧 99.30% / 96.87%
- 阴影移动：质心位移 209.7 px；镜面开关：473 → 0 个高亮像素
- 玻璃 IOR 1.0/1.5：球内平均差 0.2960
- BVH 在 1/4/16 只手的 4,096 射线基准中均无命中差异；测试图像的暴力/BVH 逐像素差为 0。[基准 CSV](renders/bench_bvh.csv)
- 整帧 Hand-1 640×480：暴力 20,996.6 ms → BVH 38.5 ms
- HDR：1024×512，顶部/底部亮度 0.011 / 0.619，旋转 90° 差异 0.209
- GGX：亮像素 1,486 → 12,261 → 23,310（粗糙度 0.12/0.35/0.65）
- 采样：同种子 1/4 线程 MD5 一致；spp 1/4/16 的 RMSE 0.05406/0.02734/0.01178
- 面光源：边缘梯度 0.00773 → 0.00708 → 0.00567（点/0.5×/1.5×）；M 的 RMSE 0.262/0.128/0.058
- 步骤 12：六组对照 + 主视觉 900×506 全部生成；phase5 全部 PASS
- 星图室：39,899 图元、16,383 BVH 节点；800×450 / 2 spp / M=4 约 6 s（4 线程，二值阴影时）
- 步骤 13：无球 vs IOR 1.0 线性最大差 2.38e-7；正入射 IOR 1.5 阴影透射率 0.92160（理论 0.9216）
- 步骤 14：淡蓝球心/边缘透过率 (0.565/0.848/0.935) 与 (0.599/0.862/0.941)；与 Beer–Lambert 最大相对误差 0.07%；琥珀最大 0.08%
- 步骤 15：纯金属高光覆盖 2.09% → 9.16% → 17.38%（粗糙度 0.12/0.30/0.55）；旧参数 28.73%
- 步骤 16：主灯 600、灯面 2.2×1.6、曝光 1.0；灯面 ×0.75/1.0/1.5 时 `Le×A` 保持 (600,516,420)，`Le` 为 303.030/170.455/75.758
- 步骤 13–16：`verify_optics.py` 28/28 必需检查通过；展台截图 1400×820 正常
- 性能提示：新默认启用玻璃透射阴影后，整帧渲染明显慢于二值阴影；步骤 17/19 会继续优化遮挡查询与调度

## 目录导航

- `raytracer/include/rt/`：全部渲染器头文件（含逐段中文注释）
- `raytracer/src/main.cpp`：离线 CLI
- `raytracer/tests/rt_selftest.cpp`：数值单元测试
- `raytracer/scripts/`：构建、复现、图像验证脚本（含 `run_extension_optics.ps1`、`verify_optics.py`）
- `raytracer/assets/`：导出的手部网格、HDR 环境
- `renders/`：所有渲染结果；步骤 13–16 的新产物在 `renders/extension/`
- `docs/reference/`：方案纯文本、两张构图参考图
