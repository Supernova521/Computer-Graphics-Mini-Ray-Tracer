# 第 9 步　用 GGX 算黄铜环的高光

固定光源和机位，依次查看粗糙度 0.12、0.35、0.65 的黄铜环。观察最亮的一圈有多宽，以及偏离最亮处之后亮度下降得有多快。这个测试架用纯金属参数，最终星图室另有风格化材质。[0.12](../../renders/step9_rough012.png) · [0.35](../../renders/step9_rough035.png) · [0.65](../../renders/step9_rough065.png)

## 先看环、材质与方向

[makeMetalScene（scenes.h L420）](../../raytracer/include/rt/scenes.h#L420) 调用 [makeTorusMesh（mesh.h L218）](../../raytracer/include/rt/mesh.h#L218) 生成环面。设大半径为 R，小半径为 r。参数 u 绕主圆，v 绕管截面。固定 u 时，截面上一点到 z 轴的距离是 `R+r cos v`，其高度是 `r sin v`。所以三维位置为 $((R+r\cos v)\cos u,(R+r\cos v)\sin u,r\sin v)$。指向截面外侧的解析法线为 $(\cos v\cos u,\cos v\sin u,\sin v)$。两个角度各取一圈样本，把相邻四点拆成两个三角形。重复接缝上的顶点使相同的空间位置分别保留 UV 的 0 和 1。场景用矩阵将网格倾斜并平移。

[makeMetal（material.h L122）](../../raytracer/include/rt/material.h#L122) 保存颜色到 `albedo`，金属分支把它解释为正入射反射率 `F0`。此处 `metallic=1`，实际漫反射分量为零。黄铜三个反射通道的比例不同，所以高光有颜色。[shadeSurface（integrator.h L161）](../../raytracer/include/rt/integrator.h#L161) 已得到单位向量 `N,V,L`。[evalDirectBRDF（brdf.h L155）](../../raytracer/include/rt/brdf.h#L155) 用 `H=normalize(V+L)` 找出能把该灯光反向观察者的微小镜面法线。

## 将公式拆成三个函数

$$
f_s(V,L)=\frac{D(N,H)\,G(N,V,L)\,F(V,H)}{4(N\cdot V)(N\cdot L)} .
$$

| 源码 | 中间量和意义 |
|---|---|
| [distributionGGX（brdf.h L51）](../../raytracer/include/rt/brdf.h#L51) | 取 $a=r^2$ 和 $q=(N\cdot H)^2$，求 $a^2/[\pi((1-q)+qa^2)^2]$。D 是微表面法线指向 H 附近的分布密度。粗糙度小时，分布集中在宏观法线附近，因此峰值高、亮斑窄。 |
| [geometrySchlickGGX（brdf.h L67）](../../raytracer/include/rt/brdf.h#L67) | 对一个方向的余弦 $x$ 计算 $x/[x(1-k)+k]$，其中 $k=(r+1)^2/8$。其它微表面可能挡住入射光，也可能挡住观察者对产生反射的微表面的视线。 |
| [geometrySmith（brdf.h L74）](../../raytracer/include/rt/brdf.h#L74) | 分别计算观察方向 V 和光照方向 L 的遮蔽近似并相乘。场景中物体之间的遮挡由阴影射线另外处理。 |
| [fresnelSchlick（brdf.h L85）](../../raytracer/include/rt/brdf.h#L85) | 逐通道求 $F_0+(1-F_0)(1-V\cdot H)^5$。正对小镜面时取 F0，掠射时反射比例趋近 1。入射或出射方向都可用于这个夹角的余弦，因为 $V\cdot H=L\cdot H$。 |
| [evalDirectBRDF（brdf.h L155）](../../raytracer/include/rt/brdf.h#L155) | 先排除 `N·V≤0` 或 `N·L≤0`，以 D、G、F 合成镜面项，乘 `specularScale`，再加 `albedo*(1−metallic)/π`。式子外的灯强、距离、表面入射余弦与可见性由 `shadeSurface` 计算。 |
| [fresnelSchlickRoughness（brdf.h L92）](../../raytracer/include/rt/brdf.h#L92) | 把掠射端点换成 `max(1−roughness,F0)`，用于金属沿单个反射方向读取 HDR 时的强度调整。当前环境贡献没有按 GGX 预过滤，直接灯会形成随粗糙度展宽的高光，环境细节仍靠一次方向查图。 |

### 低粗糙度的峰值为什么值得单测

当 `H=N` 时，D 化为 $1/(\pi r^4)$。例如 r=0.12 时，理论峰值约为 1,535。D 是密度，允许大于 1。旧实现给整个分母设固定下界，极窄的高光会被截平。现实现将分母内写成两个非负项，在粗糙度本身夹到 [0.03,1] 后直接求值。[testGGXAndAreaLight（rt_selftest.cpp L722）](../../raytracer/tests/rt_selftest.cpp#L722) 在 0.03、0.12、0.35 三档检查 `D*π*r^4≈1`，也检查较粗糙的材料在离轴方向上拥有更高的贡献。

```powershell
.\build\night_rt.exe render --scene metal --roughness 0.12 --bvh 1 --width 400 --height 225 --spp 4 --out "$env:TEMP\metal.ppm"
```

[cmd_phase4（verify.py L711）](../../raytracer/scripts/verify.py#L711) 在环所在区域统计超过亮度阈值的像素数、峰值及均值。PPM 的颜色经过 ACES 与 8 位量化，饱和区只能说明显示端到达上限。要检查刚才的解析峰值，直接测 BRDF 函数或查看线性数据。[第 10 步](10-sampling.md)
