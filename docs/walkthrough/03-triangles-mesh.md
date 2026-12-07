# 第 3 步　三角形、连续的棋格与手部网格

棋格背板只有两个三角形，手有 17,448 个。把它们都写成同一种 `Primitive` 后，同一个最近命中函数就能画出两者。先看棋格确认几何和 UV，再看手理解网格导入。[棋格与前景球](../../renders/step3_checker.png) · [静态手模型](../../renders/step3_hand.png)

## 一次三角形求交怎样工作

[intersectTriangle（geometry.h L186）](../../raytracer/include/rt/geometry.h#L186) 的输入是三个顶点、可选顶点法线、UV、射线和有效区间。它同时求解三个未知数 $t,u,v$，满足

$$
O+tD=v_0+u(v_1-v_0)+v(v_2-v_0).
$$

| 代码中的量 | 推理过程 |
|---|---|
| `e1, e2, pvec, det` | `e1=v1−v0`，`e2=v2−v0`。算 `pvec=D×e2` 与 `det=e1·pvec`。这个标量三重积是线性系统的行列式。绝对值太小表示平行或三角形退化，无法得到稳定的唯一解。使用绝对值让背面也参与求交。 |
| `tvec, u` | `tvec=O−v0`。上式对 `D×e2` 做点积，包含 `D` 和 `e2` 的项消失，只剩边 `e1` 前的系数 `u`，即 `dot(tvec,pvec)/det`。源码给边界留约 $10^{-6}$ 余量。 |
| `qvec, v, t` | 改用 `qvec=tvec×e1` 消去另一组项，得到 `v=dot(D,qvec)/det` 与 `t=dot(e2,qvec)/det`。`v<0` 或 `u+v>1` 表示点在边界外，`t` 还要在射线区间内。 |
| `w, geoN, shadingN` | 对容差范围内的 `u,v` 夹取，必要时按比例使和为 1，取 `w=1−u−v`。几何法线为 `normalize(e1×e2)`。若有顶点法线，则按 `w,u,v` 插值、归一化，并对齐几何法线所在半球。 |
| `hit.uv` | `w*uv0+u*uv1+v*uv2`。例如 `u=0.25,v=0.25` 时三个权重为 0.5、0.25、0.25。共享边上，对面那个顶点的权重降到零；相邻面只要为两端指定相同 UV，沿边就能对上棋格。 |

## 棋格场景的函数

| 源码 | 输入、操作和去向 |
|---|---|
| [makeCheckerScene（scenes.h L78）](../../raytracer/include/rt/scenes.h#L78)、[addQuad（scene.h L130）](../../raytracer/include/rt/scene.h#L130) | 在 `z=−3` 放一块 14×8 的板。四角 UV 分别为 (0,0)、(1,0)、(1,1)、(0,1)，用 `012` 和 `023` 两个三角形覆盖。前景放两个球用于观察遮挡。 |
| [addTriangle（scene.h L119）](../../raytracer/include/rt/scene.h#L119)、[makeTrianglePrimitive（geometry.h L281）](../../raytracer/include/rt/geometry.h#L281) | 前者用三个位置建平面三角形。后者也能保存三个法线与 UV，逐点扩张包围盒，计算三顶点平均位置给第 7 步建树。 |
| [makeCheckerTexture（texture.h L136）](../../raytracer/include/rt/texture.h#L136)、[标量重载（texture.h L148）](../../raytracer/include/rt/texture.h#L148)、[addTexture（scene.h L110）](../../raytracer/include/rt/scene.h#L110) | 棋格工厂保存两种颜色和 U/V 每轴格数，标量重载让两轴相同。场景把纹理存入数组，再把下标写入材质的 `albedoTexture`。[makeSolidTexture（texture.h L128）](../../raytracer/include/rt/texture.h#L128) 可建立常色纹理。 |
| [resolveAlbedo（scene.h L168）](../../raytracer/include/rt/scene.h#L168)、[sample（texture.h L100）](../../raytracer/include/rt/texture.h#L100) | 有有效纹理编号时读取纹理，否则取材质常色。棋格计算 `floor(u*14)` 与 `floor(v*8)`，用两者和的奇偶性在两种颜色之间切换。图像纹理分支在第 12 步用于背板。 |
| [closestHit（scene.h L198）](../../raytracer/include/rt/scene.h#L198)、[primitiveLess（scene.h L187）](../../raytracer/include/rt/scene.h#L187)、[hitPrecedes（geometry.h L324）](../../raytracer/include/rt/geometry.h#L324) | 暴力版遍历所有图元，求交上界从 `ray.tMax` 缩到当前最小 `t`。只有更近的候选能替换当前结果。完全同距时，再按材质、包围盒最小角、类型、当前场景图元号依次比较。ID 图显示数组下标，主动倒序数组也会重新编号。 |
| [occluded（scene.h L244）](../../raytracer/include/rt/scene.h#L244) | 只问给定区间内是否碰到任何图元。找到第一个即可返回 true。这个布尔接口到第 4 步用来计算阴影。 |

## 一只手怎样从 FBX 变成可求交的三角形

1. **一次性导出。** [导出工具 main（export_hand_mesh.cpp L46）](../../raytracer/tools/export_hand_mesh.cpp#L46) 用 Assimp 三角化、烘焙节点变换、生成平滑法线并合并可复用顶点。[toVec3（export_hand_mesh.cpp L44）](../../raytracer/tools/export_hand_mesh.cpp#L44) 把 Assimp 向量复制成三个 float。拼多个子网格时给面索引加 `vertexOffset`，最后把顶点属性和索引分别写入 `RTMESH1` 文件。项目已经附带 [hand_static.mesh](../../raytracer/assets/hand_static.mesh)，正常渲染直接读它。
2. **读回静态几何。** [loadRtMesh（mesh.h L73）](../../raytracer/include/rt/mesh.h#L73) 先核对魔数与计数，再读位置、法线、UV、索引四个连续块。读不全或索引越界都会返回错误。所有法线均为零时清空法线表，供下游选平面法线。[triangleCount（mesh.h L56）](../../raytracer/include/rt/mesh.h#L56) 用索引数除以 3。
3. **摆放。** [TriangleMesh::bounds（mesh.h L58）](../../raytracer/include/rt/mesh.h#L58) 把各个位置纳入包围盒。[makeFitTransform（mesh.h L403）](../../raytracer/include/rt/mesh.h#L403) 先平移局部中心到原点，再按最长边等比缩放，最后移到目标。GLM 写成 `T目标·S·T负中心`，乘列向量时从右向左生效。
4. **展开。** [addMeshToScene（mesh.h L163）](../../raytracer/include/rt/mesh.h#L163) 每三个索引取一面。位置乘四维模型矩阵且 `w=1`，法线乘线性部分的逆转置再归一化。原因是变换后的法线仍须垂直于变换后的切向量，即 $(M^{-T}n)\cdot(Mt)=n\cdot t=0$。最后写入世界空间图元。
5. **渲染。** [makeHandScene（scenes.h L135）](../../raytracer/include/rt/scenes.h#L135) 使用静态手、点灯和固定机位。加载失败会报告错误并放一个后备球，看到球时先检查工作目录和 `--mesh`。BVH 在第 7 步接入，这里的暴力遍历作为正确性基准。

## 验证

```powershell
.\build\night_rt.exe render --scene checker --width 320 --height 180 --seed 7 --out "$env:TEMP\checker.ppm"
.\build\night_rt.exe render --scene checker --width 320 --height 180 --seed 7 --reverse --out "$env:TEMP\checker_rev.ppm"
python scripts\verify.py compare "$env:TEMP\checker.ppm" "$env:TEMP\checker_rev.ppm"
```

比较正常着色的两张图，`max_abs_diff` 应为 0。[testTriangle（rt_selftest.cpp L171）](../../raytracer/tests/rt_selftest.cpp#L171) 单独检验重心坐标、背面、平行射线和共享边。[checker_prediction（verify.py L205）](../../raytracer/scripts/verify.py#L205) 再用相机与板的方程独立预测棋格，[classify_checker（verify.py L249）](../../raytracer/scripts/verify.py#L249) 分两侧统计实际命中率，可抓出其中一半 UV 反向的错误。[第 4 步](04-point-shadows.md)
