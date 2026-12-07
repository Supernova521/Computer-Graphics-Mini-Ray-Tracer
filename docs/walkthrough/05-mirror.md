# 第 5 步　镜子怎样看见画面外的灯

相机直视时，画外的航标灯没有投影到画面里。从镜面命中点沿反射方向追踪，射线却可以碰到灯的真实几何。移动灯的位置后，倒影会移动。这组对照检验了镜子和灯之间的空间关系。[开启镜面](../../renders/step5_mirror.png) · [关闭镜面](../../renders/step5_mirror_off.png) · [抬高航标灯](../../renders/step5_mirror_lamp_high.png)

## 先在源码里认出三样东西

| 位置 | 在这个实验中的职责 |
|---|---|
| [makeMirrorScene（scenes.h L233）](../../raytracer/include/rt/scenes.h#L233) | 在 `z=0.5` 放平板镜，用另外四片长条做镜框。默认相机位于 `(0,1.6,8)`。航标灯球在 `(−3.4,1.6,3.5)`，位于主视野外，支架也是几何。灯旁还有一盏点光，给普通表面提供直接光。 |
| [makeMirror（material.h L99）](../../raytracer/include/rt/material.h#L99) | 生成 Mirror 类型，保存 RGB 反射色 `tint`。实验镜面略偏冷色，理想白镜的三个通道均为 1。 |
| [makeEmissive（material.h L134）](../../raytracer/include/rt/material.h#L134) | 把发光材质的 `emission` 设为线性 RGB。射线打到灯球就能读出它的亮度。直接照明使用场景的点灯或矩形灯列表，普通自发光球在此积分器中只在被命中时贡献颜色。 |

## 推导方向，再看递归

把单位入射方向 `D` 分成沿平面的切向分量和垂直平面的法向分量。法向投影为 $(D\cdot N)N$，切向为 $D-(D\cdot N)N$。镜面保留切向、翻转法向，于是

$$R=D-2(D\cdot N)N.$$

例如 `N=(0,0,1)`、`D=(1,0,−1)/√2`，结果 `R=(1,0,1)/√2`。入射和出射相对法线的夹角相等。[reflect（core.h L87）](../../raytracer/include/rt/core.h#L87) 就计算这一个向量，物体、灯具与颜色都由调用方处理。

1. [traceRay（integrator.h L437）](../../raytracer/include/rt/integrator.h#L437) 用 `closestHit` 找到最近表面，读取材质类型。遇到 Mirror 且开关开启，传入当前命中记录、射线和深度给 [traceMirror（integrator.h L319）](../../raytracer/include/rt/integrator.h#L319)。开关关闭时返回 `0.02*tint`，实验中的镜子因此接近黑色。
2. `traceMirror` 先检查 `depth>=maxDepth`。到上限时该反射分支返回零。否则用 `frontFace` 把几何法线朝向来光的一侧，用上式求 `R`。改法线符号并不改变反射方向，但会改变射线起点偏移的那一侧。
3. 以 `P+εN` 为新起点，方向 `R`，深度加一，递归调用 `traceRay`。若命中灯球，子调用立即返回 `emission`；若打到漫反射物体，则走第 4 步的着色；若逃出场景，则返回环境图或背景。
4. 子调用返回后，`traceMirror` 逐通道乘 `tint`。例如反射到 `(6,3,0.9)` 的光源，就用镜面的三个系数分别缩放这三个数，再把结果一路返回到原相机像素。追踪计数 `reflectionRays` 只在真的发出子射线时增加。

[Material::isReflective（material.h L79）](../../raytracer/include/rt/material.h#L79) 把 Mirror 和 Dielectric 都标为可产生理想反射。实际积分器通过 `traceRay` 中的 `switch` 分派，因此下一步的玻璃可以在反射之外再产生透射。

## 验证

```powershell
.\build\night_rt.exe render --scene mirror --mirror 1 --spp 2 --out "$env:TEMP\mirror-on.ppm"
.\build\night_rt.exe render --scene mirror --mirror 0 --spp 2 --out "$env:TEMP\mirror-off.ppm"
```

[bright_stats（verify.py L507）](../../raytracer/scripts/verify.py#L507) 在固定镜面区域内计数高亮像素，并计算质心。开镜时镜内出现灯，关镜时消失；改变 `--lamp-y` 时，高亮质心应随之移动。[testReflectionRefraction（rt_selftest.cpp L410）](../../raytracer/tests/rt_selftest.cpp#L410) 检查反射数值，[testRecursionFinite（rt_selftest.cpp L490）](../../raytracer/tests/rt_selftest.cpp#L490) 让一条射线在两面镜子间往返，检查深度上限能终止递归。[第 6 步](06-glass.md)
