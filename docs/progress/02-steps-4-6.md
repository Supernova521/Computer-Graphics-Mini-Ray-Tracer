# 第 2 部分进度：步骤 4–6（点光硬阴影、镜面反射、实心玻璃折射）

> 状态：**已完成并通过自动验证**
> 完成时间：2026-12-06
> 对应计划：`docs/00-plan.md` 第 4 节「第 2 部分」
> 主要改动：`include/rt/integrator.h`、`include/rt/scenes.h`、`src/main.cpp`、`tests/rt_selftest.cpp`、`scripts/verify.py`

---

## 1. 本部分做了什么

| 步骤 | 目标 | 完成情况 |
|---|---|---|
| 4 · 点光源与硬阴影 | Lambert 直接光、平方反比衰减、法线偏移、有限长度遮挡射线 | ✅ 灯左/右移动，阴影质心移动 209.7 px；遮挡球移到灯后恢复受光（单元测试） |
| 5 · 镜面反射 | `traceRay(depth)` 递归、`R=D−2(D·N)N`、深度上限、画外自发光灯块 | ✅ 直视画面无灯，镜中有灯（473 个高亮像素）；灯升高，镜像上移 47.2 px；相对镜面在 depth 处终止 |
| 6 · 实心玻璃折射 | 进出界面判定、Snell、全反射、Schlick Fresnel、两侧同 IOR 直透 | ✅ IOR 1.0 星线直通、1.5 明显弯折；球内区域平均差 0.2735；入/出球交点与临界角单元测试通过 |

---

## 2. 改动与新增文件逐项说明

### 2.1 `include/rt/integrator.h`（核心改动）

新增/扩展：

1. **`TraceStats` 两个字段**（在 `scene.h`）：`reflectionRays`、`refractionRays`，用于统计递归射线数量。
2. **递归框架**：
   - `traceRay(scene, ray, depth, settings, rng, stats)` 先求最近命中；
   - 未命中 → `scene.background`；
   - `Emissive` → 直接返回 `emission`；
   - `Mirror` → `traceMirror`；
   - `Dielectric` → `traceDielectric`；
   - `Lambert/Metal` → `shadeSurface` 直接光。
3. **`traceMirror`**：
   - `N = frontFace ? geometricNormal : -geometricNormal`（永远朝向入射侧）；
   - `R = reflect(ray.dir, N)`；
   - 起点 `hit.position + N·ε`；
   - 返回 `mat.albedo × traceRay(depth+1)`；
   - `depth >= maxDepth` 返回黑色（有限值）。
4. **`traceDielectric`**：
   - 由 `frontFace` 判断进入/离开：
     - 进入：`eta = 1/ior`；
     - 离开：`eta = ior/1`。
   - `cosI = clamp(-dot(N,ray.dir),0,1)`；
   - `|eta−1|<1e-4`：方向不变，起点 `p−N·ε`，**不产生反射分量**；
   - `refractDirection` 返回 false → 全反射，只追踪反射；
   - 否则 `F0=((eta−1)/(eta+1))²`，`F=F0+(1−F0)(1−cosI)^5`；
   - 反射射线 `p+N·ε`、折射射线 `p+T·ε`，颜色 `F·reflection + (1−F)·refraction`；
   - 深度上限返回黑色。
5. **`shadeSurface` 不变**：Mirror/Dielectric 的直接光仍为 0，颜色全部来自递归分支。

> 为什么用“方向偏移”而不是“法线偏移”：反射射线在 N 侧，折射射线在 T 侧（`dot(N,T)<0`），按方向偏移天然落在正确一侧，减少自相交。

### 2.2 `include/rt/scenes.h`（新增三个场景）

#### `makeShadowScene(lightX)`

- 地面：`y=0` 的 20×20 四边形（两个三角形），深灰 Lambert；
- 球：`(0,1.1,0)`、半径 1.1，暖色 Lambert；
- 点光：`(lightX,5,3)`、强度 120；
- 相机：`(0,2.6,7) → (0,0.9,0)`、vfov 40；
- 用法：`--light-x -4` / `--light-x 4` 生成左右两图。

#### `makeMirrorScene(lampX, lampZ, lampY)`

- 后墙 `z=−1.2`：12×10 深蓝 Lambert，给镜框外一点环境；
- 镜面 `z=0.5`、5.2×3.4、法线 +Z、`makeMirror(0.94,0.97,1.0)`；
- 镜框：四条暗金色薄四边形；
- 画外灯：自发光球 `(lampX,lampY,lampZ)`，默认 `(-3.4,1.6,3.5)`；
  - 相机 `(0,1.6,8)`、vfov 40；灯在水平视场外（阈值约 2.91，灯中心 −3.4）；
  - 镜面反射点约 `x = lampX·(lampZ−0.5)/(camZ+lampZ−1) ≈ −2.43`，在镜面半宽 2.6 内；
- 灯架：4cm 宽深色竖条；
- 灯旁点光：`(lampX,lampY+1.2,lampZ)`、强度 18。

#### `makeGlassScene(ior)`

- 背板 `z=−2.5`、10×6、棋格 40×24（世界格子 0.25×0.25）；
- 玻璃球：`(0.2,1.4,0)`、半径 1、`makeDielectric(ior)`；
- 金色星线：竖条、横条、斜条 + 两片交叉的四角星，位于 `z=−2.47`，自发光 `(3.0,2.1,0.45)`；
  - IOR 1.0 时是细直线；IOR 1.5 时在球内被明显放大/弯折；
- 点光 `(-3,4,3)`、强度 60；环境 0.12；
- **默认关闭阴影**（`SceneSetup::enableShadows=false`）：避免玻璃球以二值遮挡在背板上压出一大片硬阴影，干扰对折射图案的观察；命令行 `--shadows 1` 可覆盖。

### 2.3 `src/main.cpp`

新增参数：

| 参数 | 作用 |
|---|---|
| `--depth <int>` | 最大递归深度（默认 6） |
| `--mirror <0|1>` | 镜面递归开关 |
| `--glass <0|1>` | 玻璃递归开关 |
| `--ior <float>` | 玻璃折射率 |
| `--light-x <float>` | 阴影场景点光 x |
| `--lamp-x/--lamp-y/--lamp-z` | 镜面场景航标灯位置 |

新增场景名：`shadow`、`mirror`、`glass`。

阴影开关逻辑：

- `--shadows` 未指定（哨兵 −1）→ 用 `SceneSetup::enableShadows`；
- 显式指定 → 覆盖场景推荐值（玻璃场景默认关，`--shadows 1` 可开）。

统计输出新增 `reflect_rays` / `refract_rays`。

### 2.4 `tests/rt_selftest.cpp`

新增三组测试：

1. **`testShadows`**
   - 地面 + 球 + 点光；
   - 球在灯与接收点之间：`occluded` 为 true；
   - 球移到灯后（y=6 > 灯 y=5）：`occluded` 为 false；
   - 平方反比：r=1 → 10、r=2 → 2.5。
2. **`testReflectionRefraction`**
   - `reflect` 45° 入射；
   - Snell：30° 入射空气→玻璃，`T.x=1/3`、`T.z=−sqrt(8/9)`、`|T|=1`、`n1 sinθ1 = n2 sinθ2`；
   - 60° 玻璃→空气全反射返回 false；
   - eta=1 时 T=I；
   - `F0(1.5)=0.04`、`F0(1.0)=0`；
   - 玻璃球入球 t=2 / 出球 t=2（相对入射点），位置 z=±1，正反面正确。
3. **`testRecursionFinite`**
   - 两个相对镜面：`maxDepth=4`，结果有限、非负、反射射线 ≥3；
   - 玻璃球内斜射：结果有限、非负，折射/反射射线 >0（覆盖全反射/折射两条路径不产生 NaN）。

### 2.5 `scripts/verify.py`（新增 `phase2`）

- **阴影移动**：图像下半部亮度 <0.06 的像素作为阴影，比较左右灯阴影质心；
- **镜面开关**：镜面区域（185,80）–（615,360）内亮度 >0.6 的像素数；开镜 >50、关镜 =0、镜外 =0；
- **灯具移动**：灯低/高两图亮斑质心的 y 差（灯升 → 像升，y 变小）；
- **玻璃 IOR**：球心投影 (400,240)、半径 120 的圆内，比较 IOR 1.0/1.5 的平均绝对差与变化像素数。

### 2.6 `scripts/run_phase2.ps1`

一键重跑步骤 4–6 全部图 + 单元测试 + phase2 验证；自动选择带 numpy/Pillow 的 Python。

---

## 3. 数学与实现要点

### 3.1 阴影射线的有限长度

- 起点：`p + N·ε`，N 朝向观察者；因为只有 `NdotL>0` 才继续，N 与 L 同侧；
- 终点：`dist − 2ε`，避免把灯面/灯体自身当作遮挡；
- `occluded` 只做布尔判定，找到任意命中就返回，不维护最近距离。

### 3.2 镜面

- 反射方向 `R = D − 2(D·N)N`；
- 起点在 N 侧；
- 镜面本身不参与直接光照（否则会出现不属于任何光源的“高光”）；
- 关闭镜面时返回 `albedo×0.02` 的暗色，便于做“开/关”对照。

### 3.3 玻璃

- 进入/离开由 `frontFace` 判断，而不是靠射线方向或材质 id；
- `eta = n_incident / n_transmitted`；
- 全反射条件：`eta²(1−cos²I) > 1`；
- Fresnel 用 Schlick，`F0` 由相对 `eta` 计算；进入/离开的 F0 相同（0.04）；
- 两侧 IOR 相同：直接透射，反射权重为零（严格按方案要求，而不是让 Schlick 产生 `(1−cos)^5` 的残余反射）；
- 深度上限：`traceRay` 在镜面/介质分支检查 `depth >= maxDepth`，返回黑色，避免无限递归；
- 不做 Beer–Lambert 吸收（`absorption` 字段保留），首版玻璃无色。

---

## 4. 验证结果

### 4.1 单元测试

```
== rt_selftest (part 1-2: steps 1-6) ==
checks: 2111, failures: 0
ALL PASS
```

### 4.2 图像验证

命令：

```powershell
cd project
python raytracer\scripts\verify.py phase2
```

关键结果：

| 检查 | 结果 | 判定 |
|---|---|---|
| 阴影移动 | 左灯阴影质心 x=504.3，右灯 x=294.6，位移 **209.7 px** | ✅ |
| 镜面开/关 | 开镜 473 个高亮像素；关镜 0；镜外 0 | ✅ |
| 灯升高 | 亮斑质心 y 248.1 → 200.9，上移 **47.2 px** | ✅ |
| 玻璃 IOR | 球内平均绝对差 **0.2735**；34,984 个像素变化（掩码 45,220） | ✅ |

### 4.3 性能（800×450，第 2 部分）

| 场景 | spp | 线程 | 时间 | 反射射线 | 折射射线 | 图元测试 |
|---|---:|---:|---:|---:|---:|---:|
| shadow（左/右） | 1 | 4 | 28.9 / 21.4 ms | 0 | 0 | 1.75M |
| mirror | 2 | 4 | 100.7 ms | 240,231 | 0 | 18.8M |
| glass IOR 1.0 | 8 | 4 | 251.4 ms | 0 | 770,094 | 47.5M |
| glass IOR 1.5 | 8 | 4 | 574.9 ms | 2,310,282 | 2,310,282 | 97.5M |

> 玻璃递归同时追踪反射+折射，图元测试数约为直通的 2 倍；这是后续 BVH 与采样优化的重点。

---

## 5. 遇到的问题与修复

1. **镜面里看不到灯 / 直视却看到灯**
   - 第一次：灯 `x=−2.5`，相机在 z=8 时的水平半宽约 2.91，灯直接出现在画面左缘；
   - 第二次：灯改到 `x=−3.5` 后直视消失，但镜面半宽只有 2.0，反射点 `x≈−2.5` 落在镜外，镜中无灯；
   - 修复：把镜面半宽扩到 2.6、灯默认 `x=−3.4`，反射点约 `x≈−2.43` 进入镜面；直视灯边缘约 −3.2，仍在水平视场外。
   - 同时修正了最初虚拟像交点的计算错误（把 `lampX·t` 误写成 `lampX·(1−t)`）。

2. **玻璃球投下整片硬阴影**
   - 现象：IOR 1.5 图右侧背板出现一大块黑色扇形，遮挡折射图案；
   - 原因：`occluded` 把玻璃球当作完全不透明，二值阴影；
   - 修复：玻璃场景默认关闭阴影（`SceneSetup::enableShadows=false`），并在文档中说明这是首版近似；命令行可覆盖。

3. **玻璃场景缺少可辨认的“星线”**
   - 初始只有棋格，球心是单一色块，难以说明“弯折”；
   - 修复：在背板上加竖直/水平/斜向金色自发光细条 + 四角星，IOR 1.0 时是直细线，IOR 1.5 时被明显放大和弯折。

4. **PowerShell 自动验证脚本选择错 Python**
   - 现象：嵌套 PowerShell 的 PATH 首项是 miniconda，没有 numpy；
   - 修复：脚本遍历 `Get-Command python -All`，逐个尝试 `import numpy, PIL`，选第一个成功的。

5. **`--shadows` 默认值覆盖场景推荐值**
   - 修复：用 `-1` 作为“未指定”哨兵；未指定时采用场景推荐值。

---

## 6. 本部分产物

```
renders/
├─ step4_shadow_left.ppm/png      # 灯在左，影子在右
├─ step4_shadow_right.ppm/png     # 灯在右，影子在左
├─ step5_mirror.ppm/png           # 镜中有画外灯
├─ step5_mirror_off.ppm/png       # 关闭镜面，镜中无灯
├─ step5_mirror_lamp_low.ppm/png  # 灯低，镜像低
├─ step5_mirror_lamp_high.ppm/png # 灯高，镜像高
├─ step6_glass_ior100.ppm/png     # 星线直通
└─ step6_glass_ior150.ppm/png     # 星线弯折
```

新增/修改代码：

- `include/rt/integrator.h`：递归、镜面、玻璃、终止
- `include/rt/scenes.h`：shadow / mirror / glass 场景
- `include/rt/scene.h`：`reflectionRays`/`refractionRays`
- `src/main.cpp`：新场景与参数
- `tests/rt_selftest.cpp`：步骤 4–6 单元测试
- `scripts/verify.py`：`phase2`
- `scripts/run_phase2.ps1`：一键复现

---

## 7. 下一部分计划（步骤 7–8）

1. **BVH**：中位数分割、叶子 4–8 个图元、近子树优先、遮挡提前退出、AABB 平行轴/零厚度；
2. **对照**：暴力 vs BVH 逐射线命中结果；同图 max diff 应为 0；1/4/16 手阵列计时与加速比；
3. **HDR 环境**：`stbi_loadf`、经纬映射、水平 repeat/垂直 clamp、双线性、环境旋转；
4. 新增 `bench_bvh.csv`、进度文档 `03-steps-7-8.md`。
