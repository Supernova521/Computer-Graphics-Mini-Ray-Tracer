# 第 3 部分进度：步骤 7–8（BVH、计时、HDR 环境）

> 状态：**已完成并通过自动验证**
> 完成时间：2026-12-06
> 对应计划：`docs/00-plan.md` 第 4 节「第 3 部分」
> 主要新增：`rt/bvh.h`、`rt/envmap.h`、`rt/bench.h`、`src/stb_image_impl.cpp`

---

## 1. 本部分做了什么

| 步骤 | 目标 | 完成情况 |
|---|---|---|
| 7 · AABB、BVH 与计时 | 三轴 slab、中位数分割、叶 4–8、近子树优先、遮挡提前退出、统计与计时 | ✅ 1/4/16 只手：建树 2.79/13.38/81.16 ms；4,096 射线加速 **1188.9× / 3392.3× / 13490.2×**；暴力/BVH 逐像素与逐射线结果完全一致 |
| 8 · HDR 环境贴图 | `stbi_loadf` 保留 CPU 浮点、经纬 UV、水平循环/垂直夹紧、双线性、旋转 | ✅ 1024×512 HDR；上下方向核对；旋转 0/90/180 三图差异 0.209/0.176；镜球反射随环境转动 |

---

## 2. 新增/修改文件逐项说明

### 2.1 `include/rt/bvh.h`（新增）

**作用**：层次包围盒的构建与两种查询。

- **`BvhNode`**：
  - 内部节点 `count=0`，`left/right` 为子节点下标；
  - 叶子节点 `count>0`，`[start,start+count)` 是 `indices` 的区间；
  - `bounds` 为该节点覆盖的 AABB。
- **`Bvh`**：
  - `nodes`、`indices`、`valid()`、`nodeCount()`；
  - `build(primitives, leafSize=6)`：填充 `indices=0..n-1`，递归建树；
  - `closestHit(...)`：显式栈、近子树优先、动态收紧 `bestT`；
  - `occluded(...)`：显式栈、任意命中立即返回；
  - 私有 `buildNode(...)`：计算 bounds/centroidBounds，选质心跨度最大的轴，`nth_element` 中位数分割；质心重合时做叶子。
- **遍历统计**：
  - `bvhNodeTests`：弹出并访问的节点数；
  - `aabbTests`：根节点 1 次 + 每个内部节点测试两个孩子 2 次；
  - `primitiveTests`：叶子内精确求交次数；
  - 栈元素带 `tEnter`，弹出时用 `tEnter > bestT` 剪枝，避免重复 AABB 测试。
- **并列规则**：用 `hitPrecedes`（见 2.3），保证与暴力遍历的图元编号一致。

### 2.2 `include/rt/core.h`（修改）

- **`intersectAABB` 增加可选输出 `float *tEnter`**：返回射线进入盒子的参数 t，供 BVH 近子树排序；
- **`TraceStats` 从 `scene.h` 移到 `core.h`**：避免 `bvh.h ↔ scene.h` 循环包含；
- 原有平行轴、零厚度、起点在盒内、区间裁剪逻辑保持不变。

### 2.3 `include/rt/geometry.h`（修改）

- 新增 **`hitPrecedes(a, b, primitives)`**：
  1. 距离更小者优先；
  2. 距离差 ≤1e-5 时，材质编号更小者优先；
  3. 再比较包围盒 min 的字典序；
  4. 再比较形状类型。
- `Scene::primitiveLess` 改为直接调用它；BVH 与暴力共用同一规则。

### 2.4 `include/rt/scene.h`（修改）

- 增加 `Bvh bvh; bool useBvh; int bvhLeafSize; double bvhBuildMs;`
- **`buildBvh(leafSize)`**：计时建树、设置 `useBvh=true`；
- **`closestHit` / `occluded`**：`useBvh && bvh.valid()` 时走 BVH，否则走原有暴力遍历；
- 增加环境贴图字段与 `environmentColor(dir, rotationRad)`：
  - `EnvironmentMap environment; bool hasEnvironment; float environmentIntensity;`
  - 优先 HDR，未加载时返回背景色。

### 2.5 `include/rt/envmap.h`（新增）

**作用**：HDR 经纬环境。

- `load(path, error)`：
  - `stbi_set_flip_vertically_on_load(false)`；
  - `stbi_loadf(..., 3)` → `vector<vec3>`；
  - **保留 CPU 浮点像素**（不像 homework2 上传 GL 后释放）；
  - 行 0 = 图像顶部 = +Y 天顶。
- `samplePixel(x,y)`：
  - 像素中心对齐：像素 i 中心在 i+0.5；
  - U 循环（wrap），V 夹紧（clamp）；
  - 双线性。
- `sample(dir, rotationRad)`：
  - `u = atan2(z,x)/(2π) + 0.5 + rotation/(2π)`；
  - `v = acos(clamp(y,-1,1))/π`；
  - 水平循环、垂直夹紧。
- `sampleUV(u,v)`：调试/测试用。

### 2.6 `src/stb_image_impl.cpp`（新增）

- 唯一定义 `STB_IMAGE_IMPLEMENTATION` 的翻译单元；
- 避免每个包含 `envmap.h` 的 TU 都编译 28 万行解码器；
- 构建时与 `main.cpp` 一起编译。

### 2.7 `include/rt/bench.h`（新增）

**作用**：暴力 vs BVH 的射线级基准。

- **`makeBenchRays`**：
  - 按画面宽高比分 `cols×rows` 网格；
  - 每格随机取一点，固定种子；
  - 4,096 条射线覆盖整个视锥。
- **`evaluateRay`**：
  - `closestHit`；
  - 命中后从 `p + N·ε` 向固定方向发一条长度 100 的遮挡射线，同时测试 `occluded`。
- **`sameBenchResult`**：
  - 命中/未命中；
  - `|Δt| ≤ 1e-4`；
  - 材质、图元编号；
  - 遮挡结果。
- **`benchmarkHandArray`**：
  - 对 1/4/16 只手：建 BVH → 正确性各跑一次并逐射线比较 → 预热 → 重复 `reps` 次暴力/BVH，取中位数；
  - 记录建树、暴力、BVH、加速比、图元测试/射线、AABB 测试/射线、是否一致。
- **`writeBenchCsv`**：写 CSV。

### 2.8 `include/rt/scenes.h`（修改）

新增两个场景：

- **`makeEnvSphereScene()`**：
  - 原点、半径 1.5 的镜面球；
  - 无真实光源，颜色全部来自 HDR 环境；
  - 相机 `(0,0,5)`，vfov 45。
- **`makeHandArrayScene(mesh, hands)`**：
  - 1 只：中心 `(0,1.2,0)`、尺寸 2.4、相机距离 5.5；
  - 4 只：2×2、间距 2.2、尺寸 1.8、相机距离 8；
  - 16 只：4×4、间距 1.1、尺寸 1.0、相机距离 9；
  - 每只都使用完全相同的 CPU 网格，只是模型矩阵不同。

### 2.9 `src/main.cpp`（修改）

新增参数：

| 参数 | 作用 |
|---|---|
| `--bvh <0|1>` | 使用 BVH 后端 |
| `--leaf <int>` | BVH 叶子图元数（默认 6） |
| `--hands <int>` | handarray 的手数 |
| `--env <path>` | 加载 HDR 环境 |
| `--env-rotation <deg>`、`--env-intensity <f>` | 环境旋转/强度 |

新增命令：

- **`bench`**：
  - `--hands 1,4,16 --rays 4096 --reps 5 --csv ...`；
  - 输出 CSV + 汇总表。
- **`envprobe`**：打印 +Y/−Y/±X/±Z 的颜色与亮度，核对上下方向。
- **`envdump`**：把 HDR 经纬图以 ACES 色调映射写成 PPM，直观检查内容。
- 新增场景：`envsphere`、`handarray`。
- 渲染统计新增：`reflect_rays`、`refract_rays`、`backend`、`bvh_nodes`、`bvh_build_ms`。

### 2.10 `tests/rt_selftest.cpp`（修改）

新增两组测试：

1. **`testEnvironment`**
   - 4×4 合成环境图，每行一个颜色；
   - 行中心方向 `(sqrt(1-y²), y, 0)` 采样，验证 v=0 是 +Y、v=1 是 −Y；
   - 地平线 v=0.5 混合行 1/2；
   - 4×1 水平渐变 + 旋转 90°，验证 u 偏移 0.25。
   - **遇到的问题**：最初直接用 `(0,y,0)` 作为方向，`safeNormalize` 把它归一成 `(0,±1,0)`，纬度信息丢失；后来补了水平分量。
2. **`testBvhConsistency`**
   - 地面 2 三角形 + 8×8 球阵（66 图元），leaf=4；
   - 300 条相机射线：暴力/BVH 的命中、t、材质、图元编号完全一致；
   - 同一命中点的遮挡查询一致；
   - 所有球心重合的退化场景：BVH 正确退化，命中 t=2。

### 2.11 `scripts/verify.py`（新增 `phase3`）

- **BVH vs 暴力**：两张 800×450/640×480 图逐像素比较，最大差必须为 0；
- **`bench_bvh.csv`**：
  - 行数 1/4/16；
  - 三角形数 17,448 / 69,792 / 279,168；
  - 4,096 射线、≥5 次重复；
  - 暴力 > BVH、加速比 >1、`identical=1`、`mismatches=0`；
- **环境旋转**：rot0 vs rot90、rot0 vs rot180 的平均绝对差 >0.02；
- **经纬图方向**：`env_equirect.ppm` 为 1024×512，顶部 10% 平均亮度远小于底部 10%（studio HDR 的暗天花板/亮地面）。

### 2.12 `scripts/run_phase3.ps1`（新增）

一键复现：BVH/暴力 checker、Hand 1 只、4/16 只阵列、benchmark、HDR 导出与三张旋转图、单元测试、phase3 验证。`-Quick` 只跑 1,024 射线 × 1 次，便于快速冒烟。

---

## 3. 关键实现细节

### 3.1 BVH 构建

- 整体包围盒：所有图元 `bounds` 的并集；
- 质心包围盒：所有图元 `centroid` 的并集；
- 分割轴：质心包围盒 `extent` 最大的轴；
- 中位数：`nth_element`，平均 O(n)，递归 O(n log n)；
- 叶条件：`count ≤ leafSize` 或质心跨度 ≤1e-9；
- 节点存储：`nodes[0]` 为根，子节点下标在递归返回后写入（避免 vector 扩容导致引用悬垂）。

### 3.2 遍历

- **closestHit**：
  - 根 AABB 测试；
  - 弹出节点时若 `tEnter > bestT` 直接跳过；
  - 叶子逐图元测试，`hitPrecedes` 更新；
  - 内部节点测试两个孩子 AABB，按 `tEnter` 近→远压栈（后进先出）。
- **occluded**：
  - 同样显式栈；
  - 叶子任意命中即返回 true；
  - 不需要维护最近距离，也没有近子树排序。
- **统计口径**：
  - 图元测试数 = 精确 Möller–Trumbore / 球方程调用次数；
  - AABB 测试数 = 根 1 + 每个内部节点 2 次孩子测试；
  - `bvhNodeTests` = 实际弹出的节点数。

### 3.3 环境贴图

- 方向 → UV 的映射与作业中的 GLSL 版本一致；
- HDR 行 0 是顶部；`+Y` 映射到 v=0；
- 旋转直接加在 u 上，正值让环境图向 +u 方向转；
- 未命中射线、镜面反射射线、玻璃折射/反射射线都经过 `traceRay` 的未命中分支，因此都会查询环境。

---

## 4. 验证结果

### 4.1 单元测试

```
== rt_selftest (part 1-3: steps 1-8) ==
checks: 3097, failures: 0
ALL PASS
```

### 4.2 图像一致性

| 对照 | 分辨率 | 最大绝对差 | 差异像素 |
|---|---|---:|---:|
| checker：BVH vs 暴力 | 800×450 | **0** | **0 / 360,000** |
| Hand-1：BVH vs 暴力 | 640×480 | **0** | **0 / 307,200** |

### 4.3 射线级基准（4,096 条射线，5 次中位数）

CSV：[`renders/bench_bvh.csv`](../../renders/bench_bvh.csv)

| 手数 | 三角形 | 建树 ms | 暴力 ms | BVH ms | 加速比 | 暴力图元测试/射线 | BVH 图元测试/射线 | 一致 |
|---:|---:|---:|---:|---:|---:|---:|---:|:---:|
| 1 | 17,448 | 2.79 | 791.09 | 0.665 | **1188.9×** | 18,347 | 1.42 | ✅ |
| 4 | 69,792 | 13.38 | 3,286.44 | 0.969 | **3392.3×** | 73,552 | 1.61 | ✅ |
| 16 | 279,168 | 81.16 | 14,002.83 | 1.038 | **13490.2×** | 291,337 | 1.22 | ✅ |

> 暴力没有 AABB 测试（0/射线）；BVH 约 6.4–7.9 次 AABB 测试/射线。BVH 的查询时间几乎与规模无关，因为射线只穿过少量节点。

### 4.4 整帧性能（640×480，4 线程）

| 场景 | 后端 | 时间 | 图元测试 |
|---|---|---:|---:|
| Hand-1 | 暴力 | 20,996.6 ms | 5,855,171,667 |
| Hand-1 | BVH | **38.5 ms** | 714,404 |
| 4 只阵列 | BVH | 29.5 ms（建树 12.27 ms） | 594,166 |
| 16 只阵列 | BVH | 38.8 ms（建树 71.85 ms） | 444,238 |

> 整帧加速约 **545×**（4 线程；单线程射线基准为 1188.9×，差异来自线程调度、阴影查询与固定开销）。

### 4.5 HDR 环境

- HDR：`studio_small_01_1k.hdr`，**1024×512**；
- `envprobe`：
  - +Y 亮度 0.00262（暗天花板）；
  - −Y 亮度 0.23697（亮地面）；
  - ±X / ±Z 约 0.0026–0.100。
- `env_equirect.ppm`：顶部 10% 平均亮度 0.0111，底部 10% 平均亮度 0.6191，方向正确；
- 旋转：
  - 0° vs 90° 平均绝对差 **0.2087**；
  - 0° vs 180° 平均绝对差 **0.1762**；
  - 镜球中的窗户/灯带随环境转动，背景同步变化。

---

## 5. 遇到的问题与修复

1. **BVH 与暴力遍历的并列命中**
   - 问题：BVH 访问顺序不同，共享边/零厚度面可能给出不同图元编号；
   - 修复：抽出 `hitPrecedes`（距离→材质→包围盒→类型），两种后端共用。

2. **`TraceStats` 的循环包含**
   - `bvh.h` 需要统计字段，`scene.h` 又包含 `bvh.h`；
   - 修复：把 `TraceStats` 移到 `core.h`，两者都只依赖 core。

3. **AABB 只返回布尔值，无法做近子树排序**
   - 修复：`intersectAABB` 增加可选 `tEnter` 输出。

4. **环境测试“上下方向”误报**
   - 现象：行 1/2 采样到了行 0/3；
   - 原因：测试方向 `(0,y,0)` 不是单位向量，`safeNormalize` 把它变成 `(0,±1,0)`；
   - 修复：补水平分量 `(sqrt(1-y²),y,0)`；并在注释中写明“方向必须是单位向量”。

5. **stb_image 编译过慢**
   - 若每个 TU 都包含实现，编译时间和目标文件都会膨胀；
   - 修复：`stb_image_impl.cpp` 单独实现，其他文件只包含声明。

6. **基准运行时锁住 `raytracer.exe`**
   - 现象：重新链接时报 `Permission denied`；
   - 处理：先编译到 `raytracer_hdr.exe` 测试，等基准结束后再替换；构建脚本本身不受影响。

7. **小场景 BVH 反而更慢**
   - 4 图元的 checker 场景：BVH 53.6 ms vs 暴力 25.9 ms（AABB 开销 + 线程波动）；
   - 结论：BVH 面向大网格；第 12 步的交互面板仍保留 BVH 开关，便于对照。

---

## 6. 本部分产物

```
renders/
├─ step7_checker_bvh.ppm/png
├─ step7_checker_brute.ppm/png
├─ step7_hand_bvh.ppm/png
├─ step7_hand_brute.ppm/png
├─ step7_handarray4_bvh.ppm/png
├─ step7_handarray16_bvh.ppm/png
├─ step8_env_rot0/90/180.ppm/png
├─ env_equirect.ppm/png
└─ bench_bvh.csv / bench_bvh.log
```

新增/修改代码：

- `include/rt/bvh.h`、`envmap.h`、`bench.h`
- `include/rt/core.h`、`geometry.h`、`scene.h`、`scenes.h`、`integrator.h`
- `src/stb_image_impl.cpp`、`src/main.cpp`
- `tests/rt_selftest.cpp`
- `scripts/verify.py`、`run_phase3.ps1`

---

## 7. 下一部分计划（步骤 9–11）

1. **步骤 9**：GGX 金属直接光；铜环粗糙度 0.12/0.35/0.65 三联图；
2. **步骤 10**：PCG32 像素采样、spp 1/4/16/64、同种子可复现、RMSE 与耗时；
3. **步骤 11**：矩形面光源、面积采样、总功率一致、M=1/4/16 半影噪声与耗时；
4. 新增 `04-steps-9-11.md`。
