# 第 11 步　把一个点灯换成一片矩形

对一个接收面的命中点，矩形灯上有些位置能看见，有些位置被遮住。全部可见是亮区，全部被挡是本影，部分可见就形成半影。灯越大，几何上过渡区域往往越宽。往同一块灯面多抽几次，能更准确地估计这一点收到了多少光。[点灯](../../renders/step11_point.png) · [0.5 倍面灯](../../renders/step11_area_size050.png) · [1.5 倍面灯](../../renders/step11_area_size150.png)

## 矩形如何表示与抽样

| 函数 | 输入和输出 |
|---|---|
| [makeAreaScene（scenes.h L474）](../../raytracer/include/rt/scenes.h#L474) | 建地板、墙、黄铜环和支架。主灯中心为 (−2.7,4.5,2.5)，保存一盏矩形面灯与同位置的一个主点灯。CLI 二选一，控制实验的变化量。 |
| [crossUV（light.h L60）](../../raytracer/include/rt/light.h#L60)、[area（light.h L63）](../../raytracer/include/rt/light.h#L63)、[normal（light.h L66）](../../raytracer/include/rt/light.h#L66) | 用角点 `corner` 与边 `U,V` 表示灯。叉积 `U×V` 垂直于灯，长度为面积 A，除以长度得到单面发光方向。U 沿 +X、V 沿 +Z 时法线指向 −Y，因此能照亮下方。 |
| [samplePoint（light.h L76）](../../raytracer/include/rt/light.h#L76)、[center（light.h L81）](../../raytracer/include/rt/light.h#L81) | `samplePoint(u,v)=corner+uU+vV`。若两个参数都均匀取自 [0,1)，变换把单位面积按常数 A 放大，所以灯面密度 $p_A=1/A$。`center` 用 (0.5,0.5) 求中心。 |
| [setTotalPower（light.h L92）](../../raytracer/include/rt/light.h#L92)、[totalPower（light.h L98）](../../raytracer/include/rt/light.h#L98) | 前者取 `emission=colorRatio·totalPower/A`，后者返回 `emission·A`。这个乘积是项目用来标定灯的正向强度，以下会说明它和物理总通量的关系。 |

## 把着色点的方向积分改写成面积积分

设着色点为 $x$，灯上的采样点为 $y$，方向 $\omega=(y-x)/r$，$r=\|y-x\|$。小块面积 $dA$ 斜着看时投影成 $dA\cos\theta_y$，对应单位球方向的面积还要除以 $r^2$。因此有

$$d\omega=\frac{\cos\theta_y}{r^2}\,dA.$$

绘制表面本来的方向积分含有 $f_r L_e V \cos\theta_x\,d\omega$。把上式代入，变成在灯面上积 $f_r L_e V \cos\theta_x\cos\theta_y/r^2$。均匀面积采样的每项除以 $p_A=1/A$，最后取 M 项的平均，所以程序对每个可见样本乘

$$
w=\frac{A\,\max(0,N_x\cdot\omega)\,\max(0,N_y\cdot(-\omega))}{r^2}.
$$

1. [shadeSurface（integrator.h L161）](../../raytracer/include/rt/integrator.h#L161) 的面光分支确认开关、灯是否启用与面积是否有效，使用 [next2D（sampling.h L92）](../../raytracer/include/rt/sampling.h#L92) 抽取 M 组二维样本，逐个查灯面点。
2. `toLight=y−hit.position`，由此求 `dist2` 与单位向量 L。着色余弦 `NdotL=dot(N,L)`，灯面余弦 `lightCos=dot(nLight,−L)`。灯面法线与方向都以世界坐标表达。后侧和几何法线以下的样本贡献为零。
3. [lightVisible（integrator.h L130）](../../raytracer/include/rt/integrator.h#L130) 从命中点偏移后发有限阴影射线，终点在灯面样本前。可见性按每个样本分别决定，一个被挡的样本不阻止检查其它位置。
4. [evalDirectBRDF（brdf.h L155）](../../raytracer/include/rt/brdf.h#L155) 根据 Lambert 或金属取 `f`，计算 `weight=NdotL*lightCos*area/dist2`，乘以 `light.emission` 再逐通道乘 `f`。累加后除以原始样本总数 M。跳过的样本等价于贡献 0，仍计在分母里。否则会把半遮挡的区域算得过亮。

## 切换主灯、改尺寸与改采样数

[main（main.cpp L289）](../../raytracer/src/main.cpp#L289) 用 `--area 1` 选择矩形主灯，并关闭同位置的主点灯。多盏灯场景中的补光保留。调整 `--light-size` 时，先保存中心，边同时按比例缩放，再由 `center−0.5*(U+V)` 重算角点。两边各放大 s 倍，面积变为 $s^2A$，所以 `setTotalPower` 把发光辐亮度降为原来的 $1/s^2$，保持 $L_e A$ 恒定。对于均匀单面的面源，物理总通量为 $\pi L_e A$；若点灯向各方向均匀发出强度 I，总通量为 $4\pi I$。当前点/面主灯对照取 $I=L_e A$，匹配光轴方向的强度标尺，因此近似匹配灯下亮度。

* **`--light-size`** 改变灯的张角和真实半影范围。
* **`--area-samples M`** 固定灯的尺寸，在一次表面着色时用更多能见度样本降低灯面抽样噪声。
* **`--spp`** 控制每个像素发出的相机样本，改善细线、物体边缘，也会间接增加处理过的灯面样本数。

```powershell
.\build\night_rt.exe render --scene area --area 1 --light-size 1.5 --area-samples 16 --spp 8 --bvh 1 --threads 4 --out "$env:TEMP\area.ppm"
```

用 [run_phase4.ps1](../../raytracer/scripts/run_phase4.ps1) 可以复现整个实验。[testGGXAndAreaLight（rt_selftest.cpp L722）](../../raytracer/tests/rt_selftest.cpp#L722) 验证边叉积得到的法线、面积、采样点范围、缩放后的 $L_e A$ 以及近轴亮度。[softness（verify.py L695）](../../raytracer/scripts/verify.py#L695) 在固定区域算模糊后的梯度均值，越小意味着这一组图的平均变化较缓。[cmd_phase4（verify.py L711）](../../raytracer/scripts/verify.py#L711) 也取 M=64 的线性图作参考。本次 M=1、4、16 的 RMSE 分别约为 0.2625、0.1281、0.0583。[第 12 步](12-night-viewer.md)
