# 夜航星图室 · Mini Ray Tracer —— 总体实施计划

> 本文是项目的总计划书：先说明目标、约束、目录结构和依赖，再给出「12 步 → 5 个实施部分」的拆分、每部分的验收方式和进度文档命名。
> 详细实现与测试结果分别记录在 `docs/progress/` 下的阶段进度文档中。

---

## 1. 目标与依据

依据 `project/Mini_Ray_Tracer.html`（方案原文，已抽出纯文本到 `docs/reference/brief_text.txt`，两张构图参考图抽取为 `docs/reference/reference_1.png` / `reference_2.png`）。

最终目标：

1. 用 **C++17 + GLM** 在 CPU 上实现 Whitted 风格光线追踪，输出 PPM/PNG；
2. 覆盖方案「12 步」的全部内容：
   - 步骤 1–6：相机与出图、解析球、三角形 + 暴力基线、点光硬阴影、镜面反射、实心玻璃折射；
   - 步骤 7–11：AABB + BVH 与计时、HDR 环境贴图、GGX 金属直接光、蒙特卡洛采样、矩形面光源软阴影；
   - 步骤 12：整合「夜航星图室」场景、六组对照图、暴力/BVH 性能表、OpenGL 3.3 + ImGui 可交互展台。
3. 每一步都有可量化的验证：数值单元测试、图像统计、暴力/BVH 逐像素/逐射线对照、性能计时。

课程硬性要求（方案第 5 页转述）：球与三角形求交；阴影、镜面、折射至少两项（本项目全做）；AABB + BVH 与性能对照；另加矩形面光源与软阴影、GGX、HDR 环境、蒙特卡洛采样四项深化。

---

## 2. 环境与依赖

| 项目 | 选择 | 说明 |
|---|---|---|
| 编译器 | `g++` 15.2.0（MSYS2 UCRT64，`C:\Users\26654\AppData\Local\msys64-gcc\g++.cmd`） | 无 CMake/Make，故提供 PowerShell 构建脚本 + 可选 Makefile |
| 语言标准 | C++17 | 与作业一致 |
| 数学库 | GLM 0.9.8.5，位于 `raytracer/third_party/glm` | 通过 `-Ithird_party` 引入。报告中注明来源与版本 |
| 图像解码 | `raytracer/third_party/stb_image.h` | 只用于 HDR/调试图解码 |
| HDR 环境 | `raytracer/assets/studio_small_01_1k.hdr`（1024×512，Radiance RGBE） | 项目自包含 |
| 手部网格 | `raytracer/assets/Hand.fbx`（17,448 三角形，16 骨骼） | 用 `third_party/lib/assimp.dll` **离线导出一次**为 `assets/hand_static.mesh`；最终渲染器不再依赖 assimp |
| 窗口版 | GLFW 3.4、GLEW 与 ImGui，均在 `raytracer/third_party` | 构建时把 DLL 复制到 `raytracer/build/`；窗口版单独构建 |
| Python 验证 | Python 3.10 + NumPy + Pillow（harness 提供） | 读 PPM/PFM，做统计、对照、拼图 |

> 结论：运行离线光追只需要 `raytracer.exe` 和 `assets/`；窗口版额外需要 `glfw3.dll` 与 ImGui 源文件（构建时静态编译 ImGui）。

---

## 3. 目录结构

```
project/
├─ Mini_Ray_Tracer.html              # 方案原文（不改动）
├─ README.md                         # 项目总说明：构建、运行、结果索引
├─ PROGRESS.md                       # 进度总表（每部分完成后更新）
├─ docs/
│  ├─ 00-plan.md                     # 本文件：总体计划
│  ├─ reference/                     # 方案抽出的纯文本、两张构图参考图
│  └─ progress/
│     ├─ 01-steps-1-3.md             # 第一部分进度与逐文件说明
│     ├─ 02-steps-4-6.md             # 第二部分
│     ├─ 03-steps-7-8.md             # 第三部分
│     ├─ 04-steps-9-11.md            # 第四部分
│     └─ 05-step-12.md               # 第五部分（整合与交付）
├─ renders/                          # 所有输出图（PPM + PNG）与性能 CSV
├─ raytracer/
│  ├─ include/rt/                    # 全部渲染器头文件（header-only 便于逐步演示）
│  │  ├─ core.h                      # 常量、Ray、Hit、AABB、通用数学
│  │  ├─ camera.h                    # 轨道相机与像素射线
│  │  ├─ film.h                      # 线性颜色缓冲、色调映射、PPM/PFM 输出
│  │  ├─ sampling.h                  # PCG32 随机数、分层/Hammersley、半球采样
│  │  ├─ geometry.h                  # 球/三角形求交、Primitive、AABB
│  │  ├─ material.h                  # 材质类型、金属预设、BRDF 参数
│  │  ├─ brdf.h                      # Lambert、GGX/Smith/Schlick、介质 Fresnel
│  │  ├─ scene.h                     # 场景容器、closestHit/occluded、统计
│  │  ├─ mesh.h                      # 自定义二进制网格读取 + 场景接入
│  │  ├─ bvh.h                       # 中位数分割 BVH、近子树优先、提前退出
│  │  ├─ envmap.h                    # HDR 读取、经纬映射、双线性采样
│  │  ├─ light.h                     # 点光源、矩形面光源与面积采样
│  │  ├─ texture.h                   # 程序化棋格 / 星图背板纹理
│  │  ├─ integrator.h                # Whitted 递归、直接光、软阴影、spp 累积
│  │  ├─ scenes.h                    # 各步骤测试场景 + 夜航星图室主场景
│  │  ├─ bench.h                     # 射线基准、暴力/BVH 对照、计时
│  │  ├─ viewer.h                    # GLFW/OpenGL/ImGui 展台（窗口版）
│  │  └─ image.h                     # PPM/PFM 读入（供测试）
│  ├─ src/
│  │  ├─ main.cpp                    # 离线 CLI：render / test / bench / env-probe
│  │  └─ viewer_main.cpp             # 窗口版入口
│  ├─ tools/export_hand_mesh.cpp     # assimp 一次性导出 FBX → hand_static.mesh
│  ├─ tests/rt_selftest.cpp          # 数值/逻辑单元测试
│  ├─ scripts/
│  │  ├─ verify.py                   # PPM→PNG、统计、RMSE/差异图、拼图
│  │  ├─ build.ps1                   # 构建离线版/窗口版
│  │  └─ run_acceptance.ps1          # 一键生成验收图与表
│  ├─ third_party/                   # stb、GLM、ImGui、GLFW/GLEW/assimp
│  ├─ assets/                        # hand_static.mesh、Hand.fbx、studio_small_01_1k.hdr
│  └─ build/                         # 中间产物与可执行文件（不提交）
```

命名约定：

- 坐标：桌面为 `y=0`，`+Y` 向上，相机在 `+Z` 侧；单位约等于米。
- 线性颜色缓冲 `glm::vec3`，输出阶段统一 ACES 色调映射 + sRGB 编码。
- 每个头文件顶部有「模块职责 / 数据流 / 与其他模块关系」注释；每个函数前有参数、返回值和数学公式说明。
- 统计量统一用 `TraceStats`（图元测试次数、AABB 测试次数、射线数），保证 BVH 对照口径一致。

---

## 4. 实施拆分（5 个部分）

> 每部分完成后**停下来**：编译、跑测试、出图，然后写 `docs/progress/0X-*.md`，并在 `PROGRESS.md` 更新状态。下一部分开始前先复核上一部分产物。

### 第 1 部分：步骤 1–3（基础光路）

| 步骤 | 实现 | 验收 |
|---|---|---|
| 1 相机与出图 | `Camera`（位置/目标/up/vfov/aspect，缓存正交基，像素中心发射）；`Film` 线性缓冲 + ACES/sRGB + PPM/PFM；方向调试着色 | 中心射线方向≈forward；旋转相机方向图改变；16:9 与 9:16 下球保持圆形 |
| 2 解析球 | `Ray/Hit` 有效区间；球方程选近根；记录 t、位置、朝外法线、正反面、材质、图元号 | 球心发球射线 t=r；擦边未命中；法线可视化球 |
| 3 三角形与暴力基线 | 双面 Möller–Trumbore；重心插值 UV/法线；棋格背板（两三角形）；Hand-1 网格导入；全局遍历最近命中与任意遮挡 | 棋格跨对角线连续；交换图元顺序图像一致（逐像素=0）；球/背板遮挡正确 |

产物：`renders/step1_direction*.png`、`step2_sphere_normals.png`、`step3_checker.png`、`step3_hand.png`；`docs/progress/01-steps-1-3.md`。

### 第 2 部分：步骤 4–6（直接光、反射、折射）

| 步骤 | 实现 | 验收 |
|---|---|---|
| 4 点光与硬阴影 | Lambert + 距离衰减；法线偏移起点；`occluded` 有限阴影射线 | 移动灯影子移动；障碍移到灯后恢复受光；阴影边界像素统计 |
| 5 镜面反射 | `trace(ray, depth)` 递归；`R = D−2(D·N)N`；深度上限；画外自发光灯块 | 直视图无灯、镜中有灯；移动灯块镜像移动；相对镜面在深度处终止 |
| 6 实心玻璃折射 | Snell + 全反射；Schlick + F0；反射/透射加权；两侧 IOR 相同直透 | IOR 1.0 vs 1.5 星线直通/弯折；球内临界角全反射且颜色有限；记录入/出交点 |

产物：`renders/step4_*.png`、`step5_*.png`、`step6_*.png`；`docs/progress/02-steps-4-6.md`。

### 第 3 部分：步骤 7–8（加速与环境）

| 步骤 | 实现 | 验收 |
|---|---|---|
| 7 AABB/BVH/计时 | 三轴 slab（平行轴、零厚度）；最长质心轴中位数分割；叶 4–8 图元；近子树优先；遮挡提前退出；统计与计时 | 暴力/BVH 同图逐像素最大差 0；4,096 条射线命中距离/材质/图元号一致；1/4/16 手阵列建树/追踪/测试数/加速比 |
| 8 HDR 环境 | `stbi_loadf` 保留 CPU 浮点；纬经 UV；水平 repeat、垂直 clamp；双线性；环境旋转 | 合成环境图核对上下/地平线；空场景方向探针；旋转环境镜球亮区转动；真实灯倒影仍由几何决定 |

产物：`renders/step7_*.png`、`renders/step8_*.png`、`renders/bench_bvh.csv`；`docs/progress/03-steps-7-8.md`。

### 第 4 部分：步骤 9–11（材质与采样）

| 步骤 | 实现 | 验收 |
|---|---|---|
| 9 GGX 金属 | D/G/F 移入 C++；`f_r = D·G·F/(4 N·V N·L)`；Copper/Gold 预设；粗糙度下界 | 同机位 0.12/0.35/0.65 三张铜环，高光由窄变宽；镜面仍清晰 |
| 10 蒙特卡洛 | PCG32（种子 + 像素 + 样本 + 维度）；像素抖动；线性累积；输出统一色调映射；spp 1/4/16/64 | 同种子同参数 MD5 一致；噪声随 spp 下降；与 64spp 参考算 RMSE/耗时 |
| 11 矩形面光源 | 角点 + 两边；均匀抽 M 点；贡献 `f·Le·V·cosx·cosy/(r²pA)`；总功率一致缩放 Le | 灯面变宽半影变宽、接触处仍锐；M=1/4/16 噪声与耗时对照；点光/面光同功率对照 |

产物：`renders/step9_rough*.png`、`renders/step10_spp*.png`、`renders/step11_*.png`；`docs/progress/04-steps-9-11.md`。

### 第 5 部分：步骤 12（整合与交付）

- 场景：石台 + 黄铜镶边、玻璃球 + 解析几何、两圈铜环（三角网格）、星图背板（程序化纹理 + 黄铜框）、立镜 + 支架、画外航标灯、暖主光（矩形）+ 冷补光、深蓝背墙、HDR 环境。
- 交互：GLFW + OpenGL 3.3 + ImGui 全屏四边形显示 CPU 纹理；控件：镜面开关、IOR、铜环粗糙度、环境旋转、灯面尺寸、像素 spp、灯面样本数、BVH 开关、固定机位/拖动低分辨率预览。
- 验收：六组同机位对照（倒影、折射、金属粗糙度、环境旋转、点光/面光、采样数）、暴力/BVH 同图、性能表、参数表；`docs/progress/05-step-12.md`。
- 产物：`renders/final_*.png`、`renders/acceptance_*.png`、`renders/performance.csv`、`README.md`。

---

## 5. 测试与验证策略

1. **C++ 单元测试**（`rt_selftest`）：
   - 相机：中心射线与 forward 夹角 < 1e-6；不同宽高比球体投影半径一致；
   - 球：球心射线 t = r；外切线未命中；法线朝外；近距离有效区间；
   - 三角形：重心坐标、背面命中、UV 插值、共享边一致性；
   - AABB：平行轴、零厚度、射线起点在盒内、区间裁剪；
   - 介质：Snell 方向、临界角全反射、IOR 相等直透、Fresnel 范围；
   - 采样：同种子序列一致、均匀性卡方/均值、分层；
   - 面光源：总功率缩放、样本点位于矩形内、单面朝向；
   - BVH：与暴力逐射线一致（命中/未命中、t、材质、图元号）。
2. **图像验证**（`scripts/verify.py`）：
   - PPM 头/尺寸/通道检查；转 PNG 供人工查看；
   - 球体轮廓的圆度（检测边缘拟合圆，横竖比例）；
   - 棋格连续性（沿对角线扫描颜色跳变次数）；
   - 同图最大绝对差/RMSE、差异热图；
   - 阴影移动：两张图像素差区域随灯位置移动；
   - 折射：IOR 1.0/1.5 在球内区域的差异；
   - 噪声：不同 spp 与参考图的 RMSE 随 spp 下降；
   - 拼图：六组对照、粗糙度三联、spp 四联。
3. **性能验证**（`bench`）：
   - 固定 4,096 条相机射线（固定种子），分别用暴力/BVH，比每射线命中结果与图元测试数；
   - 整帧渲染计时：预热 1 次，测 5 次取中位数；输出 CSV（分辨率、spp、建树 ms、追踪 ms、图元测试/射线、AABB 测试/射线、加速比）；
   - 1/4/16 手阵列（17,448 / 69,792 / 279,168 三角形）。

所有测试结果写进对应阶段的进度文档，异常必须解释（例如阴影偏移导致的擦边像素差异）。

---

## 6. 风险与对策

| 风险 | 对策 |
|---|---|
| GLM 0.9.8.5 较旧，部分 API 不兼容 C++17 | 只用 vec/mat 基础功能；必要时自己写小工具函数 |
| Hand.fbx 需要 assimp，且 `.lib` 是 MSVC 格式 | 已验证可用 MinGW 直接链接 `assimp.dll` 的 C API；**只导出一次**成自有格式，运行期零依赖 |
| 全分辨率 + 高 spp + 玻璃递归很慢 | 离线验收用 640×360 或 800×450；交互版用低分辨率预览 + 累积；支持多线程（可选） |
| 窗口环境无桌面 | 已实测 GLFW 可创建 OpenGL 3.3 上下文；窗口版失败时仍可全功能离线渲染 |
| 玻璃/镜面递归爆炸 | 深度上限可调；介质路径用 Schlick 加权而非分裂；镜面只反射一条 |
| 星图纹理是程序化生成，细节多 | 先在 1024×704 内存纹理上用 SDF 画，双线性采样；先粗线大箭头校验构图 |

---

## 7. 当前状态

- [x] 方案阅读、参考图抽取、工具链探测（g++ / GLFW / assimp / HDR）
- [x] 第 1 部分（步骤 1–3）
- [x] 第 2 部分（步骤 4–6）
- [x] 第 3 部分（步骤 7–8）
- [x] 第 4 部分（步骤 9–11）
- [x] 第 5 部分（步骤 12）

> 每完成一项就把 `PROGRESS.md` 与对应进度文档补齐，再进入下一部分。
