# 第 4 步　一个表面点为什么会落入阴影

先在图中挑地面上的一点。相机射线回答「从镜头能看到哪个点」，从该点发向灯的阴影射线再回答「这盏灯能否照到这里」。点灯只有一个位置，所以一盏点灯在单次采样中只有可见和被挡两种结果。[灯在左侧](../../renders/step4_shadow_left.png) · [灯在右侧](../../renders/step4_shadow_right.png)

## 调用次序

| 源码入口 | 读法 |
|---|---|
| [makeShadowScene（scenes.h L186）](../../raytracer/include/rt/scenes.h#L186) | 在 `y=0` 建一块地板，球心高度和半径均为 1.1，球与地面相切。灯位于 `(lightX,5,3)`，移动横坐标即可做左右对照。场景还加了很弱的常量环境光。 |
| [makeLambert（material.h L89）](../../raytracer/include/rt/material.h#L89)、[addMaterial（scene.h L105）](../../raytracer/include/rt/scene.h#L105) | 创建漫反射材质并保存反照率 `albedo`。它表示表面各颜色通道能反射多少入射光。 |
| [traceRay（integrator.h L437）](../../raytracer/include/rt/integrator.h#L437)、[shadeSurface（integrator.h L161）](../../raytracer/include/rt/integrator.h#L161) | 最近交点若是 Lambert，进入直接光着色。用 `resolveAlbedo` 取得纹理或常色，令 `V=−ray.dir` 指向观察者，随后逐盏灯累加。 |
| [evalDirectBRDF（brdf.h L155）](../../raytracer/include/rt/brdf.h#L155)、[mul（core.h L103）](../../raytracer/include/rt/core.h#L103) | Lambert 分支返回 `albedo/π`。`mul` 对 RGB 分量分别相乘，让彩色照明与材料分通道作用。 |
| [lightVisible（integrator.h L130）](../../raytracer/include/rt/integrator.h#L130)、[occluded（scene.h L244）](../../raytracer/include/rt/scene.h#L244) | 前者构造一条端点在灯前的射线。后者在这个有限区间内求「任意遮挡」，找到一个图元即结束。 |
| [PointLight::radianceAt（light.h L37）](../../raytracer/include/rt/light.h#L37) | 输入位置 `p`，返回 `intensity/r²`。渲染内循环已算出距离平方，直接复用该值；这个独立方法也被数值测试使用。 |

## 按 `shadeSurface` 中的数据顺序计算

1. 令 `toLight = light.position − hit.position`，得到由表面指向光源的位移。`dist2=dot(toLight,toLight)` 是距离平方，`L=toLight/sqrt(dist2)` 是单位方向。保存两者，余弦项用方向，衰减项用距离。
2. 朝观察者的一侧确定后，`N` 表示用于明暗过渡的着色法线，`Ng` 是同侧的几何法线。`N·L` 是入射光束在表面上的投影因子。灯落在几何面背侧，或着色余弦非正时，跳过这盏灯。平滑三角形上的这两种法线可能不同。
3. 点源的强度 `I` 分布到随距离平方增长的面积上，得到 `I/dist2`。若距离从 1 变成 2，其他量固定，直接贡献变为四分之一。Lambert BRDF 给每个出射方向相同的值 `ρ/π`。半球上投影余弦的积分等于 π，这个归一化使总反射比例为 `ρ`。
4. 开启阴影时，`lightVisible` 从 `P+εNg`出发，重新按「灯 − 新起点」算方向和长度。射线只查 `[ε, 新距离−ε]`。起点偏移避免浮点误差让表面遮住自己，终点裁剪保证灯后面的物体不会遮住灯。两端太近而无有效线段时，直接判为可见。
5. 一盏可见点灯贡献 $L_o=(\rho/\pi)\,(I/r^2)\max(0,N\cdot L)$。例如 `ρ=0.5, I=8, r=2, N·L=1`，单通道结果就是 `1/π≈0.318`。被挡时这一项为零；弱常量环境项仍可使影子有亮度。

## 怎样验证有限长度

```powershell
.\build\night_rt.exe render --scene shadow --light-x -4 --out "$env:TEMP\shadow-left.ppm"
.\build\night_rt.exe render --scene shadow --light-x 4 --out "$env:TEMP\shadow-right.ppm"
```

[testShadows（rt_selftest.cpp L354）](../../raytracer/tests/rt_selftest.cpp#L354) 在通向灯的射线上改变遮挡物的位置，同时检查灯前、灯后及平方反比。[cmd_phase2（verify.py L461）](../../raytracer/scripts/verify.py#L461) 的内部函数 [shadow_centroid（verify.py L472）](../../raytracer/scripts/verify.py#L472) 切出图像下半部，根据暗像素求横向质心。机位固定，灯从左移到右，影子的质心应向左移。移动机位或分辨率后，这个固定取样区域也需要相应调整。[第 5 步](05-mirror.md)
