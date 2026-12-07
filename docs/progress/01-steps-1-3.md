# 第 1 部分进度：步骤 1–3（相机、解析球、三角形与暴力基线）

> 状态：**已完成并通过自动验证**
> 完成时间：2026-12-06
> 对应计划：`docs/00-plan.md` 第 4 节「第 1 部分」
> 产物目录：`project/raytracer/`、`project/renders/`

---

## 1. 本部分做了什么

| 步骤 | 目标 | 完成情况 |
|---|---|---|
| 1 · 相机与出图 | 轨道相机、`generateRay`、线性 RGB 缓冲、PPM 输出、方向着色 | ✅ 640×360 方向图；旋转机位方向图变化；中心像素与相机公式误差 0.0005 |
| 2 · 解析球求交 | Ray/Hit、有效区间、近远根、法线/正反面/材质号 | ✅ 球心射线 t=r；球旁未命中；法线图在 16:9 与 9:16 都是正圆 |
| 3 · 三角形与暴力基线 | 双面 Möller–Trumbore、UV/法线插值、棋格背板、Hand-1 网格、最近命中/遮挡、顺序无关 | ✅ 棋格图顺序反转逐像素差 0；Hand-1 17,448 三角形导入；UV 预测准确率 98.06% |

本部分只实现**基础光路与暴力遍历**。镜面/玻璃、BVH、HDR、GGX、面光源分别在第 2–4 部分加入；当前代码里已经预留了对应枚举/字段/接口，但尚未启用。

---

## 2. 目录与文件逐项说明

> 这一节按“文件 → 里面的每一段代码在做什么”解释。所有源码都带中文详细注释，这里给出整体职责与关键设计。

### 2.1 `raytracer/include/rt/core.h`

**作用**：整个工程的公共底座。

- **常量**：`kPi`、`kTwoPi`、`kEpsilon`、`kRayOffset`（阴影/递归射线偏移 1e-4）、`kAxisEpsilon`（平行轴判定 1e-8）、`kInfinity`。
- **工具函数**：
  - `safeNormalize`：长度过小返回零向量，防止 NaN；
  - `faceForward`：把法线翻到朝向观察者一侧，双面表面着色用；
  - `reflect`：理想镜面 `D−2(D·N)N`；
  - `sanitizeColor`：清 NaN/负值；
  - `mul`：逐分量乘；
  - `solveQuadratic`：数值稳定的二次方程求根（供球求交；当前球求交用直接公式，函数保留给扩展）。
- **`Ray`**：`origin/dir/tMin/tMax`，`dir` 约定为单位向量；`at(t)` 取点。区间语义 `[tMin,tMax]`。
- **`Hit`**：`hit/t/position/geometricNormal/normal/frontFace/uv/material/primitive`。
  - `geometricNormal` 永远朝外，用于正反面、阴影偏移、折射；
  - `normal` 是插值着色法线，已翻到与几何法线同侧。
- **`AABB`**：空盒 `min=+∞/max=−∞`，`expand(point/box)`、`extent`、`surfaceArea`、`center`。
- **`intersectAABB`**：三轴 slab。显式处理：
  1. `|dir[axis]|<1e-8` 的平行轴：只检查起点是否在 slab 内；
  2. 零厚度盒（min==max）：仍可命中；
  3. 起点在盒内：`t0` 被 `tMin` 裁剪后仍返回 true；
  4. `tMax` 有限时正确裁剪。

### 2.2 `raytracer/include/rt/camera.h`

**作用**：把 homework2 的轨道相机参数转成逐像素射线。

- **`Camera` 字段**：`position/target/worldUp/vfovDeg/width/height/aspect`，缓存 `forward/right/trueUp/halfWidth/halfHeight`。
- **`updateBasis()`**：
  - `forward = normalize(target−position)`；
  - `right = normalize(cross(forward, worldUp))`；
  - `trueUp = cross(right, forward)`；
  - `halfH=tan(vfov/2)`，`halfW=halfH·aspect`；
  - 当视线与 up 平行时改参考轴，避免叉积退化。
- **`generateRay(px,py,jx,jy)`**：
  - NDC：`sx=((px+jx)/w)·2−1`，`sy=1−((py+jy)/h)·2`；
  - 方向：`forward + right·sx·halfW + trueUp·sy·halfH`，再归一化；
  - 像素中心传 `jx=jy=0.5`，抗锯齿传 `[0,1)` 抖动。
- **`orbit(target,distance,yaw,pitch,vfov)`**：完全复用 homework2 的球坐标参数化，便于对照机位。
- **`lookAt(position,target,vfov)`**：直接用位置/目标构造。

> 关键验收点：**垂直视场固定、水平视场随 aspect 变化**，所以同一个球在不同窗口比例下像素半径一致。

### 2.3 `raytracer/include/rt/film.h`

**作用**：线性颜色缓冲 + 输出。

- `Film` 保存 `vector<vec3>`，行 0 为图像最上方；
- `add` / `divideBy` / `at`；
- **色调映射**：
  - `ToneMapMode::None`（调试、方向、法线）；
  - `Reinhard`；
  - `ACES`（Narkowicz 拟合，默认）；
- **sRGB 编码**：IEC 分段函数；
- **`savePPM`**：P6、8bit、sRGB、行序自上而下；
- **`savePFM`**：PF 浮点、小端、行序自下而上（PFM 规范），供 Python 在线性空间做 RMSE/分类。

### 2.4 `raytracer/include/rt/sampling.h`

**作用**：可复现随机数与半球采样（为步骤 10 打基础）。

- **SplitMix64 / hashCombine**：把 `(seed,pixel,sample,dimension)` 打散成 PCG 种子；
- **`Rng`（PCG32）**：64 位状态、32 位输出；`nextUint/nextFloat/next2D`；
- **`forPixelSample`**：同一组参数永远生成同一序列，且与线程无关；
- **Hammersley**：`radicalInverseVdC` + `hammersley2D`，作为固定样本对照；
- **余弦半球采样**：`cosineSampleHemisphere`、Duff 正交基、`localToWorld`。

第 1 部分只用了 `next2D()` 做像素抖动；步骤 10 会把它扩展成正式 spp 采样。

### 2.5 `raytracer/include/rt/geometry.h`

**作用**：球/三角形求交与统一图元。

- **`SphereShape{center,radius}`**；
- **`TriangleShape{v0,v1,v2,n0,n1,n2,uv0,uv1,uv2,hasVertexNormals}`**；
- **`Primitive`**：`type/material/sphere/triangle/bounds/centroid`；
- **`intersectSphere`**：
  - 代入 `a=d·d、b=(o−c)·d、c=|o−c|²−r²`；
  - `t0=(−b−√disc)/a`，不在区间再试 `t1`；
  - 写入 t、位置、朝外法线、正反面、经纬 UV；
- **`intersectTriangle`（双面 Möller–Trumbore）**：
  - `det=e1·(d×e2)`，`|det|<1e-8` 判平行；
  - `u/v` 容差 `1e-6`，最后 clamp 并归一化 `u+v`；
  - 几何法线 `cross(v1−v0,v2−v0)`；插值法线若与几何法线反向则翻转；
  - UV 用 `(w,u,v)` 重心权重插值；
- **构造器**：
  - `makeSpherePrimitive`：包围盒 = 中心 ± 半径；
  - `makeTrianglePrimitive`：包围盒 = 三顶点 min/max，质心 = 平均。

### 2.6 `raytracer/include/rt/texture.h`

**作用**：程序化棋格 + 内存图像纹理（星图会在第 5 部分用 Image 类型）。

- `TextureKind::{Solid,Checker,Image}`；
- `checkerScale` 是 `vec2`，保证世界空间格子可以是正方形；
- `sampleImage`：UV → 像素中心坐标 → 双线性；`repeatU/repeatV` 控制循环/夹紧；
- `sample`：switch 分派；棋格用 `floor(u·scale)` 的奇偶。

### 2.7 `raytracer/include/rt/material.h`

**作用**：材质类型与预设。

- 类型：`Lambert / Mirror / Dielectric / Metal / Emissive`；
- 字段：`albedo/emission/roughness/ior/absorption/albedoTexture`；
- 预设：
  - `makeLambert`、`makeMirror`、`makeDielectric`、`makeMetal`、`makeEmissive`；
  - 金属 F0：Gold/Copper/Brass/Iron（与 homework2 的 Gold/Copper 对齐）；
- `albedoTexture` 是 `Scene::textures` 的下标，避免每个图元复制纹理。

### 2.8 `raytracer/include/rt/brdf.h`

**作用**：第 4 步的 Lambert、第 6 步的介质 Fresnel、第 9 步的 GGX 先写好。

- `distributionGGX(NdotH,roughness)`：`a=r²`，`D=a²/(π((N·H)²(a²−1)+1)²)`；
- `geometrySchlickGGX` / `geometrySmith`：直接光 `k=(r+1)²/8`；
- `fresnelSchlick` / `fresnelSchlickRoughness`；
- `fresnelF0FromIor(η)`：`((η−1)/(η+1))²`；
- `refractDirection(I,N,η,T)`：返回是否折射；`η²sin²θi>1` 时返回 false（全反射）；
- `evalDirectBRDF`：
  - Lambert 返回 `albedo/π`；
  - Metal 返回 `D·G·F/(4NdotV·NdotL)`，`F0=albedo`，粗糙度下限 0.03；
  - Mirror/Dielectric/Emissive 直接光为 0（交给递归分支）。

### 2.9 `raytracer/include/rt/light.h`

**作用**：点光源 + 矩形面光源（第 11 步会启用）。

- `PointLight{position,intensity,enabled}`：`radianceAt(p)=I/r²`；
- `RectLight{corner,edgeU,edgeV,emission}`：
  - `area()=|U×V|`，`normal()=normalize(U×V)`；
  - `samplePoint(u,v)=C+uU+vV`；
  - `setTotalPower(power,color)`：`Le=color·power/A`，保证改变灯面尺寸时总功率一致；
  - `totalPower()=Le·A`。

### 2.10 `raytracer/include/rt/scene.h`

**作用**：场景容器与两种查询。

- **资源**：`materials/textures/primitives/pointLights/areaLight/background/ambient`；
- **`addSphere/addTriangle/addQuad`**：`addQuad` 生成两个三角形，UV 依次 `(0,0)(1,0)(1,1)(0,1)`；
- **`resolveAlbedo`**：按材质纹理下标取色；
- **`closestHit`（暴力基线）**：
  - 遍历所有图元，`bestT` 收紧区间；
  - 并列规则（与存储顺序无关）：距离更小 → 材质号更小 → 包围盒 min 字典序 → 图元类型；
  - 统计 `primitiveTests`；
- **`occluded`**：任意命中即 true，统计 `primitiveTests`；
- **`bounds()`**：全场景包围盒。

> 顺序无关测试依赖这里的并列规则；反转图元后颜色/图元编号仍然稳定。

### 2.11 `raytracer/include/rt/mesh.h`

**作用**：自有二进制网格与 Hand-1 接入。

- **`TriangleMesh`**：positions/normals/uvs/indices + `triangleCount/bounds`；
- **`loadRtMesh`**：
  - 校验 magic `RTMESH1`、顶点/三角形数量上限、文件截断、索引越界；
  - 若法线全 0 则视为无顶点法线；
- **`addMeshToScene`**：
  - 顶点用 `model * vec4(p,1)`；
  - 法线用 `transpose(inverse(mat3(model)))`；
  - 无顶点法线时用面法线并标记 `hasVertexNormals=false`；
- **`makeFitTransform`**：
  - 按 AABB 把网格缩放到 `targetSize`、中心平移到指定位置；
  - FBX 以厘米建模时也能适配以米为单位的场景。

### 2.12 `raytracer/include/rt/integrator.h`

**作用**：Whitted 主循环（第 1 部分只有主射线 + 直接光）。

- **`DebugMode`**：Direction / Normal / Depth / PrimitiveId；
- **`RenderSettings`**：分辨率、spp、最大深度、种子、线程数、曝光、色调映射、调试模式、阴影/BVH/环境/面光源开关；
- **`debugColor`**：
  - Direction：`0.5(dir+1)`；
  - Normal：`0.5(N+1)`，N 用 `faceForward`；
  - Depth：`t/(t+1)`；
  - PrimitiveId：整数哈希伪彩色；
- **`shadeSurface`**：
  - Emissive 直接返回 emission；
  - Mirror/Dielectric 暂返回 0（第 2 部分递归）；
  - Lambert/Metal：解析贴图 → 朝向观察者法线 → 环境常数 → 逐点光源；
  - 点光：`L=I/r²`，`NdotL>0`，阴影射线从 `p+N·ε` 到 `dist−2ε`，`occluded` 命中则跳过；
  - 最后 `f_r·L_i·NdotL` 累加；
- **`traceRay`**：最近命中 → `shadeSurface`；未命中返回背景；
- **`renderImage`**：
  - 按行分块多线程，每线程独立 `TraceStats`；
  - 每像素、每样本：维度 0 的 RNG 做抖动，维度 1 的 RNG 留路径采样；
  - 调试 Direction 即使未命中也要着色；
  - 累加后除以 spp；
  - 合并统计、记录墙钟耗时。

### 2.13 `raytracer/include/rt/scenes.h`

**作用**：第 1 部分的三个场景。

- **`SceneSetup{Scene,Camera}`**；
- **`makeDirectionScene`**：空场景，相机 `(0,0,3)→(0,0,0)`，vfov 40；
- **`makeSphereScene`**：原点、半径 1 的球，相机 `(0,0,6)`，vfov 50（保证 9:16 也完整）；
- **`makeCheckerScene`**：
  - 背板 `z=−3`、14×8、UV 0..1，棋格 scale `(14,8)`（世界空间 1×1 格）；
  - 主球 r=1、小球 r=0.55；
  - 点光 `(−3.5,4.2,4)`、强度 55；环境 0.03；
  - 相机 `(0,0.35,7.5)→(0,0,−0.8)`，vfov 40；
- **`makeHandScene`**：
  - 读 `assets/hand_static.mesh`；
  - 归一化到 2.4、放原点；
  - 浅灰 Lambert + 点光 + 相机 `(0,0,5.5)`。

### 2.14 `raytracer/src/main.cpp`

**作用**：离线 CLI。

- 支持 `render` 子命令；
- 参数：`--scene/--out/--pfm/--width/--height/--spp/--seed/--threads/--debug/--exposure/--shadows/--reverse/--yaw/--pitch/--distance/--fov/--mesh`；
- 场景默认调试模式：direction→Direction，sphere→Normal；
- **调试视图强制 `ToneMapMode::None`**（重要修复，见第 5 节）；
- `--reverse` 反转图元顺序（顺序无关测试）；
- 轨道机位 `--distance/--yaw/--pitch`；
- 输出 PPM/PFM，自动创建目录；
- 打印 scene/分辨率/spp/线程/耗时/相机射线/阴影射线/图元测试数/命中数。

### 2.15 `raytracer/tools/export_hand_mesh.cpp`

**作用**：一次性把 `Hand-1/data/Hand.fbx` 导出成自有格式。

- assimp 标志：`Triangulate | PreTransformVertices | GenSmoothNormals | JoinIdenticalVertices | SortByPType`；
- 合并所有子网格，局部索引加 `vertexOffset`；
- 打印世界包围盒（min≈(4.47,0.68,−4.59)，max≈(18.14,20.47,4.26)）；
- 写 `RTMESH1`：8B magic + 2×uint32 + positions + normals + uvs + indices；
- 运行结果：**9,211 顶点、17,448 三角形、504,144 字节**。

### 2.16 `raytracer/tests/rt_selftest.cpp`

**作用**：不依赖窗口/图像的数值测试。

- 相机：中心射线/旋转不一致/两种画幅像素半径；
- 球：球心 t=r、外部 t=2、旁射未命中、区间裁剪、正反面；
- 三角形：正面/背面、UV 插值、共享边、外部、平行；
- AABB：普通、平行轴、零厚度、起点在内、区间裁剪；
- 采样：同种子一致、不同流不同、均值、余弦半球、Hammersley。
- 输出 `checks/failures`，返回失败数。

### 2.17 `raytracer/scripts/verify.py`

**作用**：图像验证与工具。

- `read_ppm/read_pfm/read_linear`；
- `compare_images`：max/mean/RMSE/差异像素；
- `object_mask/bbox/circle_stats`：球轮廓宽高比与填充率；
- `checker_prediction/classify_checker`：
  - 按与 C++ 相同的相机/平面参数重算每个像素的棋格奇偶；
  - 排除球体；
  - 用色度 `r/(r+g+b)` 分组求阈值，统计准确率；
  - 分别统计对角线两侧（`u<=v`、`u>v`），验证两个三角形 UV 连续；
- `mesh_info`：校验 `RTMESH1` 头与文件大小、三角形数；
- `phase1` 子命令汇总所有验收项并输出 JSON。

### 2.18 `raytracer/scripts/build.ps1` / `run_phase1.ps1`

- `build.ps1`：编译 `raytracer.exe`、`rt_selftest.exe`，`-All` 时编译 `export_hand_mesh.exe`；
- `run_phase1.ps1`：一键重跑本部分全部渲染 + 单元测试 + 图像验证；
  - 自动在多个 Python 解释器中寻找带 numpy+Pillow 的那个；
  - 支持 `-SkipHand`、`-SkipBuild`。

### 2.19 产物与资源

- `raytracer/assets/hand_static.mesh`：由 FBX 导出，504 KB；
- `raytracer/assets/studio_small_01_1k.hdr`：从 homework2 复制，供第 3 部分使用；
- `raytracer/third_party/stb_image.h`：从 homework2 复制（保留版权头），供 HDR 解码；
- `renders/`：所有 PPM/PFM/PNG。

---

## 3. 关键设计说明

### 3.1 为什么 `Hit` 要保存两种法线

- 阴影偏移、折射界面需要**几何法线**：它由球心/绕序决定，不会因平滑插值而偏离真实表面；
- 光照需要**着色法线**：Hand-1 网格的平滑法线能让手看起来圆润；
- 两者分开后，第 2 部分的玻璃折射不会因为平滑法线而把光线折错方向。

### 3.2 为什么用“线性缓冲 + 最后统一色调映射”

- 多 spp 累加必须在线性空间；如果在每个样本里 gamma，平均会偏亮；
- 暴力/BVH、不同 spp 的 RMSE 需要在线性空间比较；
- 调试视图是例外：本身已是显示值，必须 `ToneMapMode::None`。

### 3.3 顺序无关的并列规则

共享边/零厚度面会出现浮点距离几乎相等。若直接“后来者覆盖”，反转图元顺序就会改变图元编号甚至颜色。`closestHit` 用“距离 → 材质 → AABB min → 类型”的稳定规则，只影响并列情形，保证与存储顺序无关。

### 3.4 多线程可复现

随机流的种子由 `(seed,pixelIndex,sampleIndex,dimension)` 决定，而不是“线程本地递增”。因此线程数从 1 改到 4、8，输出应逐像素一致。

---

## 4. 验证结果

### 4.1 单元测试

命令：

```powershell
cd project/raytracer
.\build\rt_selftest.exe
```

结果：

```
== rt_selftest (part 1: steps 1-3) ==
checks: 2078, failures: 0
ALL PASS
```

### 4.2 图像与几何验证

命令：

```powershell
cd project
python raytracer\scripts\verify.py phase1
```

关键结果：

| 检查 | 结果 | 判定 |
|---|---|---|
| 方向图旋转前后差异 | mean abs diff 0.1468；100% 像素变化 | ✅ |
| 中心像素与相机公式 | 最大误差 **0.00049**（sRGB） | ✅ |
| 16:9 球轮廓 | 164×164 px，填充率 0.777 | ✅ 圆 |
| 9:16 球轮廓 | 290×290 px，填充率 0.785 | ✅ 圆 |
| 图元顺序反转 | **max diff = 0，差异像素 0** | ✅ |
| 棋格 UV 预测 | 总体 **98.06%**；下三角 99.30%、上三角 96.87% | ✅ 对角线连续 |
| Hand 网格 | 9,211 顶点 / **17,448 三角形** / 504,144 B，头校验通过 | ✅ |
| Hand 图像主体占比 | 9.64%，包围盒 188×302 | ✅ |

> 棋格 UV 准确率不是 100% 的原因：球体阴影处暗部色度接近阈值，以及像素级抗锯齿/阴影边界；对角线两侧都 >96%，足以说明两个三角形的 UV 映射连续。

### 4.3 性能（第 1 部分基线，单位 ms）

| 场景 | 分辨率 | spp | 线程 | 时间 | 图元测试 |
|---|---:|---:|---:|---:|---:|
| direction | 640×360 | 1 | 4 | 7.0 | 0 |
| sphere（法线） | 800×450 | 1 | 4 | 10.7 | 360,000 |
| checker | 800×450 | 1 | 1 | 65.3 | 2,821,296 |
| checker HQ | 1200×675 | 4 | 4 | 236.2 | 25,391,519 |
| hand（暴力） | 640×480 | 1 | 4 | 40,375.6 | 5,855,171,667 |

> Hand 暴力基线每秒约 1.45 亿次图元测试，这正是第 3 部分 BVH 要解决的痛点。

---

## 5. 遇到的问题与修复

1. **调试图被 ACES 压亮**
   - 现象：方向图中心应为 (0.5,0.5,0)，实测 sRGB≈(0.808,0.808,0)；中心方向检查误差 0.10。
   - 原因：`savePPM` 默认 ACES，把 0.5 映射到 0.616。
   - 修复：`main.cpp` 在 `debug != None` 时强制 `ToneMapMode::None`；复测误差 0.0005。

2. **球体区间测试预期错误**
   - 原测试认为 `tMin=2.5` 应未命中，但球有远根 t=4，仍会命中球内表面。
   - 修复：改为 `tMin=4.5` 才完全错过，并补充“命中远根 t=4”的断言。

3. **零厚度 AABB 的平行射线测试预期错误**
   - 射线沿 X、z=0 时正好落在零厚度平面内，应该命中，而不是未命中。
   - 修复：把“未命中”的平行射线移到 z=0.5；另加“平行且在平面内”命中用例。

4. **Hand 网格运行期依赖 assimp**
   - 方案：开发期用 assimp C API 导出 `hand_static.mesh`，运行期只读自有格式，零 assimp 依赖。

5. **PowerShell 脚本无法执行**
   - 现象 1：默认执行策略禁止 `.ps1` → 用 `powershell -ExecutionPolicy Bypass -File`。
   - 现象 2：脚本含中文但无 BOM，Windows PowerShell 5.1 按 ANSI 解析导致语法错误 → 统一保存为 UTF-8 **带 BOM**。
   - 现象 3：PATH 首个 Python 是 miniconda，没有 numpy → `run_phase1.ps1` 自动遍历 `Get-Command python -All`，选第一个能 import numpy+PIL 的解释器。

6. **棋格背板初始构图偏小**
   - 初始 10×4.5 背板在 16:9 下四周露出背景；改为 14×8 后铺满画面，棋格世界尺寸仍为 1×1。

---

## 6. 本部分产物清单

```
project/
├─ raytracer/
│  ├─ include/rt/{core,camera,film,sampling,geometry,texture,material,brdf,light,scene,mesh,integrator,scenes}.h
│  ├─ src/main.cpp
│  ├─ tools/export_hand_mesh.cpp
│  ├─ tests/rt_selftest.cpp
│  ├─ scripts/{build.ps1,run_phase1.ps1,verify.py}
│  ├─ assets/{hand_static.mesh,studio_small_01_1k.hdr}
│  ├─ third_party/stb_image.h
│  └─ build/{raytracer.exe,rt_selftest.exe,export_hand_mesh.exe}
├─ renders/
│  ├─ step1_direction.ppm/png
│  ├─ step1_direction_yaw35.ppm/png
│  ├─ step2_sphere_normals_16x9.ppm/png
│  ├─ step2_sphere_normals_9x16.ppm/png
│  ├─ step3_checker.ppm/png + .pfm
│  ├─ step3_checker_rev.ppm/png
│  ├─ step3_checker_hq.ppm/png
│  └─ step3_hand.ppm/png
└─ docs/progress/01-steps-1-3.md
```

---

## 7. 下一部分计划（步骤 4–6）

1. **步骤 4**：点光源 Lambert + 距离衰减 + 法线偏移 + `occluded` 硬阴影；做“移动灯、影子移动”“障碍移到灯后恢复受光”的验证。
2. **步骤 5**：`traceRay(depth)` 递归 + 镜面反射 + 画外自发光灯块；验证直视看不到、镜中能看到、移动灯镜像移动。
3. **步骤 6**：实心玻璃 Snell 折射 + 全反射 + Schlick Fresnel；验证 IOR 1.0/1.5、球内临界角、入/出球交点。
4. 新增对应场景、单元测试、进度文档 `02-steps-4-6.md`。
