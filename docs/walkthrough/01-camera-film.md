# 第 1 步　让一个像素发出一条射线

打开方向图，向右看时红色分量增大，向上看时绿色分量增大。此图尚未放入任何物体，仅用颜色显示相机射线的世界方向。这样能单独检查相机朝向、上下翻转和画幅比例。[默认方向图](../../renders/step1_direction.png) · [绕目标旋转 35°](../../renders/step1_direction_yaw35.png)

## 跟一个像素走一遍

| 顺序 | 源码入口 | 传进什么，得到什么 |
|---|---|---|
| 1 | [离线入口 main（main.cpp L289）](../../raytracer/src/main.cpp#L289)、[makeDirectionScene（scenes.h L40）](../../raytracer/include/rt/scenes.h#L40) | `render --scene direction` 选中空场景、位于 (0,0,3) 的相机和 40° 垂直视场。入口自动选用 Direction 调试模式。 |
| 2 | [lookAt（camera.h L149）](../../raytracer/include/rt/camera.h#L149)、[setViewport（camera.h L93）](../../raytracer/include/rt/camera.h#L93)、[updateBasis（camera.h L70）](../../raytracer/include/rt/camera.h#L70) | 先用位置和目标确定朝向，再用实际宽高更新画幅比例以及投影平面的半宽、半高。 |
| 3 | [renderImage（integrator.h L484）](../../raytracer/include/rt/integrator.h#L484)、[generateRay（camera.h L114）](../../raytracer/include/rt/camera.h#L114) | 按连续的行段分配工作线程。对线程负责的每个像素先生成采样位置，再换成一条世界空间射线。 |
| 4 | [debugColor（integrator.h L97）](../../raytracer/include/rt/integrator.h#L97)、[at（film.h L100）](../../raytracer/include/rt/film.h#L100) | 把方向分量映射成 RGB，多个样本在像素内平均。Direction 分支直接写颜色，连场景求交都可以跳过。 |
| 5 | [savePPM（film.h L160）](../../raytracer/include/rt/film.h#L160)、[savePFM（film.h L193）](../../raytracer/include/rt/film.h#L193) | PPM 写供观看的颜色。传 `--pfm` 时另存原始浮点 RGB，可用于数值比较。 |

### 相机为什么需要三个方向

`forward = normalize(target − position)` 指向画面中央。`right = normalize(cross(forward, upRef))` 找到同时垂直于前方和参考上方的向量。再算 `trueUp = normalize(cross(right, forward))`，相机俯仰时画面的竖直方向也随之转动。当前参考上方默认为 +Y，视线几乎竖直时切换为 +Z。[safeNormalize（core.h L71）](../../raytracer/include/rt/core.h#L71) 先看长度平方，过小就返回零向量。相机位置与目标重合时，`updateBasis` 另行选用 −Z 朝向。

想象把投影平面放在眼前一个单位处。镜头上边和中心方向夹角为垂直视场的一半，直角三角形给出 `halfHeight = tan(vfov/2)`。方形像素要求 `halfWidth/halfHeight = width/height`。因此换成竖屏会收窄水平视野，圆球仍应是圆形。[orbit（camera.h L131）](../../raytracer/include/rt/camera.h#L131) 也接受目标、距离、偏航和俯仰。它先把角度换为弧度，用球坐标算出眼睛位置，随后复用同一套基向量计算。

### 逐项读 `generateRay`

1. `px, py` 表示像素格的位置，`jitterX, jitterY` 表示格内偏移。函数的默认值是 (0.5,0.5)。实际渲染循环显式传入随机偏移，1 spp 也会抖动。
2. `sx = 2(px+jitterX)/width − 1` 把图像从左到右映到 −1 至 +1。`sy = 1 − 2(py+jitterY)/height` 让图像顶部对应相机上方。行号向下增大，所以这一式子符号相反。
3. `forward + right*(sx*halfWidth) + trueUp*(sy*halfHeight)` 是从眼睛指向采样点的位移。归一化后成为方向 `D`，与眼睛位置 `O` 一起构造 [Ray 的带参构造函数（core.h L144）](../../raytracer/include/rt/core.h#L144)。任意参数 `t` 对应点 `O+tD`，由 [Ray::at（core.h L149）](../../raytracer/include/rt/core.h#L149) 求值。单位方向下，`t` 就是距离。
4. 朝 −Z 的相机若穿过画面正中，得到 `D=(0,0,−1)`。`debugColor` 计算 `(D+1)/2=(0.5,0.5,0)`。这是线性颜色。写入 PPM 时，前两通道会接近 188/255，直接拿像素值和 0.5 比较会误判。

## Film 怎样把数值变成图片

| 函数 | 操作及原因 |
|---|---|
| [Film(w,h)（film.h L88）](../../raytracer/include/rt/film.h#L88)、[resize（film.h L90）](../../raytracer/include/rt/film.h#L90)、[clear（film.h L97）](../../raytracer/include/rt/film.h#L97) | 按 `width*height` 分配行优先的浮点 RGB 数组。`resize` 会清零整幅图，`clear` 可在相同尺寸下重新清零。默认构造先留空。 |
| [可写 at（film.h L100）](../../raytracer/include/rt/film.h#L100)、[只读 at（film.h L109）](../../raytracer/include/rt/film.h#L109)、[add（film.h L118）](../../raytracer/include/rt/film.h#L118)、[divideBy（film.h L126）](../../raytracer/include/rt/film.h#L126) | 像素 (x,y) 对应下标 `y*width+x`。`at` 提供引用，`add` 加入一次贡献，`divideBy` 做全图平均。当前离线循环在寄存器里累加单像素，再一次写入平均值。 |
| [mapped（film.h L137）](../../raytracer/include/rt/film.h#L137)、[sanitizeColor（core.h L93）](../../raytracer/include/rt/core.h#L93) | 对线性颜色乘曝光，清除负值和非有限值。调试视图选 None，把结果限制在 [0,1]，方便从已知方向预测颜色。 |
| [toneMapReinhard（film.h L56）](../../raytracer/include/rt/film.h#L56)、[toneMapACES（film.h L48）](../../raytracer/include/rt/film.h#L48) | Reinhard 逐通道算 `x/(1+x)`。正式出图默认用 ACES 拟合曲线，把很亮的灯和较暗的墙压进显示器的范围。 |
| [linearToSRGB（film.h L62）](../../raytracer/include/rt/film.h#L62)、[toByte（film.h L73）](../../raytracer/include/rt/film.h#L73) | sRGB 在暗部用线性段，在较亮处用幂函数编码。`toByte` 再夹取、乘 255 并四舍五入。先平均后编码，才能让光能按线性数量相加。 |
| [savePPM（film.h L160）](../../raytracer/include/rt/film.h#L160)、[savePFM（film.h L193）](../../raytracer/include/rt/film.h#L193) | P6 PPM 写头和从上到下的 8 位 RGB 行。PFM 写 `PF` 和负比例标记小端，再从下到上写 32 位浮点。后者保留大于 1 的高光。 |

其它模式也经过 `debugColor`。Depth 先把最近交点距离映成 `t/(1+t)`，近处较暗，远处逐渐接近白色。PrimitiveId 将整数编号混合后拆成三个字节，通过颜色区分相邻图元；它适合看划分与选中形状。

## 自己验证

在 `project/raytracer` 下运行。改变 `--yaw` 要同时提供正的 `--distance`，入口才会启用轨道相机。

```powershell
.\build\night_rt.exe render --scene direction --width 320 --height 180 --distance 3 --yaw 35 --out "$env:TEMP\direction.ppm"
```

[testCamera（rt_selftest.cpp L53）](../../raytracer/tests/rt_selftest.cpp#L53) 用指定的中心采样点比较射线与 `forward` 的点积，应接近 1。[cmd_phase1（verify.py L355）](../../raytracer/scripts/verify.py#L355) 还会对旋转图中心区域的平均 sRGB 和解析预测进行比较。下一步沿着同一条射线寻找第一个交点。[第 2 步](02-spheres.md)
