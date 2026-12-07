# 第 10 步　一个像素采几次，为什么结果会收敛

只在像素中心发一条射线时，一条细星线可能正好落在两个中心之间。改变射线在像素格内的位置，同一个像素有时见到线、有时见到背景。将这些颜色按比例平均，得到该像素覆盖区域的平均亮度。第 10 步也把随机数入口接入递归，供下一步在矩形灯上抽点。[1 spp](../../renders/step10_spp1.png) · [4 spp](../../renders/step10_spp4.png) · [16 spp](../../renders/step10_spp16.png) · [64 spp](../../renders/step10_spp64.png)

## 一个像素的估计式从哪里来

记 $C(u,v)$ 为从像素内坐标 $(u,v)$ 发出一条相机射线得到的线性颜色，像素区域缩放成 $[0,1)^2$。若位置是均匀抽样，区域上积分等于这些随机位置上的期望。

$$
C_\mathrm{pixel}=\int_0^1\int_0^1 C(u,v)\,du\,dv,\qquad
\widehat C=\frac1S\sum_{s=0}^{S-1} C(u_s,v_s).
$$

例如一根亮度为 1 的细线盖住像素的四分之一，背景是 0。理想平均值为 0.25。一次只可能得到 0 或 1，多抽几次后，命中亮线的比例逐渐逼近 1/4。在独立同分布且方差有限的模型下，样本均值的方差为单样本方差除以 $S$，标准差约按 $1/\sqrt S$ 降低。两次单独渲染比较的差值仍会受抽样波动影响。

## 随机数发生器逐个函数读

| 源码 | 每一步的变量 |
|---|---|
| [splitMix64（sampling.h L34）](../../raytracer/include/rt/sampling.h#L34) | 先把输入加一个 64 位常量，再交替做「右移后异或」和「乘常量」。乘法按无符号整数规则截成 64 位，多轮混合使相邻输入的输出位分布开。 |
| [hashCombine（sampling.h L42）](../../raytracer/include/rt/sampling.h#L42) | 混合第二个数，与第一个数及常量组合，再混合一次。按固定次序把全局种子、像素号、样本号、用途编号合在一起。 |
| [默认构造（sampling.h L51）](../../raytracer/include/rt/sampling.h#L51)、[带种子的构造（sampling.h L55）](../../raytracer/include/rt/sampling.h#L55) | 默认值给出一组固定状态。带参构造混合 seed 与 seq，将 seq 变成奇数增量，推进一次状态，加入 seed 后再推进一次。俩同参数对象从同样的状态出发。 |
| [forPixelSample（sampling.h L67）](../../raytracer/include/rt/sampling.h#L67) | 由 `(seed,pixelIndex,sampleIndex,dimension)` 建局部 Rng。当前 dimension=0 给像素抖动，=1 给路径中的随机采样。递归路径通过引用顺序消费后者，线程编号没有参与种子。 |
| [nextUint（sampling.h L77）](../../raytracer/include/rt/sampling.h#L77) | 用 `oldState * 6364136223846793005 + inc` 推进下一状态。用旧状态的移位和异或构造 32 位输出，再取旧状态高五位决定循环右移几位。内部状态是 64 位，单次输出是 32 位。 |
| [nextFloat（sampling.h L87）](../../raytracer/include/rt/sampling.h#L87)、[next2D（sampling.h L92）](../../raytracer/include/rt/sampling.h#L92) | 将 32 位输出右移 8 位，得到 0 到 $2^{24}-1$，再除以 $2^{24}$，落在 [0,1)。连续取两次组成像素抖动或灯面 UV。 |

## 一次渲染怎样分配工作

1. [main（main.cpp L289）](../../raytracer/src/main.cpp#L289) 读取 `--spp`、`--seed`、`--threads`。[renderImage（integrator.h L484）](../../raytracer/include/rt/integrator.h#L484) 先重设 Film，再按有效高度与线程设置划出互不重叠的行段。线程数为 0 时尝试采用硬件并发数。先看哪个线程负责哪几行，再看它内部的像素和样本循环。
2. `pixelIndex=y*width+x` 为像素编号，`sampleIndex=s+sampleOffset` 是该像素内的样本编号。拿到两个局部随机流后，抖动流生成 (jx,jy)，传入 [generateRay（camera.h L114）](../../raytracer/include/rt/camera.h#L114)。路径流送给 [traceRay（integrator.h L437）](../../raytracer/include/rt/integrator.h#L437)，直接光分支需要时再消费。
3. 给当前像素的线性和 `sum` 加上结果。这一步有多少次累加由 spp 决定，和反射次数、面光采样数并非同一量。每个线程按同一顺序加自己像素的样本，无需跨线程合并同一个像素。
4. 内层样本循环结束，把 `sum/spp` 写入 Film。所有线程 `join` 后，按 [TraceStats::merge（core.h L197）](../../raytracer/include/rt/core.h#L197) 汇总计数。保存 PPM 时才做曝光、ACES 和 sRGB。对不同 spp 的误差比较应取线性的 PFM。
5. 第 12 步的 [renderOnePass（viewer_main.cpp L378）](../../raytracer/src/viewer_main.cpp#L378) 每次只算 1 spp，把上一轮已完成的样本数写入 `sampleOffset`。同一像素会依次用到编号 0、1、2……，提高目标 spp 后才有新信息。如果每次都用编号 0，累加只会反复复制同一张抖动画面。

### 同一头文件中的扩展函数

[radicalInverseVdC（sampling.h L108）](../../raytracer/include/rt/sampling.h#L108) 用移位和掩码反转整数的 32 个二进制位，再除以 $2^{32}$。例如整数 3 的低位是 `11`，翻成二进制小数 `0.11` 得 0.75。[hammersley2D（sampling.h L118）](../../raytracer/include/rt/sampling.h#L118) 将 `i/count` 和这个反转小数配成二维点。它们由测试覆盖，主渲染的像素与矩形面光源用 PCG32 抽样。

[cosineSampleHemisphere（sampling.h L134）](../../raytracer/include/rt/sampling.h#L134) 用 `r=√u1, φ=2πu2` 均匀抽圆盘，再提升到单位半球上 `z=√(1−u1)`。以面积均匀抽圆盘时，半径小于 r 的概率是 $r^2$，因此半径取平方根。圆盘是半球在切面上的投影，密度换算后为 $\cos\theta/\pi$。[buildOrthonormalBasis（sampling.h L148）](../../raytracer/include/rt/sampling.h#L148) 根据半球法线 n 构造两个垂直于 n 的单位轴，挑 n.z 的符号避免分母接近零。[localToWorld（sampling.h L158）](../../raytracer/include/rt/sampling.h#L158) 用三个轴的线性组合把局部样本旋到世界。[sampleCosineHemisphere（sampling.h L165）](../../raytracer/include/rt/sampling.h#L165) 把两步连起来，供以后增加漫反射方向抽样。

## 验证

```powershell
.\build\night_rt.exe render --scene glass --width 400 --height 225 --spp 8 --seed 999 --threads 1 --out "$env:TEMP\sample-a.ppm"
.\build\night_rt.exe render --scene glass --width 400 --height 225 --spp 8 --seed 999 --threads 4 --out "$env:TEMP\sample-b.ppm"
Get-FileHash "$env:TEMP\sample-a.ppm","$env:TEMP\sample-b.ppm"
```

这两张图在同一编译产物上应逐字节相同。[testSampling（rt_selftest.cpp L295）](../../raytracer/tests/rt_selftest.cpp#L295) 单测随机序列与样本范围。[cmd_phase4（verify.py L711）](../../raytracer/scripts/verify.py#L711) 还比较不同 spp 的线性 PFM。本次玻璃场景相对 64 spp 参考图的 RMSE 为 0.05406、0.02734、0.01178（1、4、16 spp）。64 spp 同样是有限采样图，适合作为这个实验的近似参考。[第 11 步](11-area-light.md)
