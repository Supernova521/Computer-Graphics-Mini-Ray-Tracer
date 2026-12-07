# 第 8 步　根据逃逸方向读取 HDR 环境

射线没有打中场景几何时，按它的方向查询一张覆盖整个球面的经纬图。镜球反射出去的射线也能看到这张图，因此部分区域像镜中的摄影棚灯。只旋转环境图时，高亮区域发生变化，镜球本身的轮廓不动。[经纬图](../../renders/env_equirect.png) · [旋转 0°](../../renders/step8_env_rot0.png) · [旋转 90°](../../renders/step8_env_rot90.png)

## 先追文件怎么变成一张浮点图

| 代码 | 作用 |
|---|---|
| [stb_image_impl.cpp](../../raytracer/src/stb_image_impl.cpp)、[EnvironmentMap::load（envmap.h L55）](../../raytracer/include/rt/envmap.h#L55) | 独立编译单元定义 `STB_IMAGE_IMPLEMENTATION`，负责链接实际解码实现。`stbi_loadf` 关闭竖直翻转后读取三通道浮点，检查尺寸，把从顶到低的各行复制到 `pixels[y*width+x]`，释放解码缓冲，再设 `loaded=true`。HDR 的亮灯常大于 1。 |
| [main（main.cpp L289）](../../raytracer/src/main.cpp#L289)、[environmentColor（scene.h L177）](../../raytracer/include/rt/scene.h#L177) | CLI 读取 `--env`、`--env-rotation`、`--env-intensity`。`environmentColor` 以弧度接收旋转角，查图后乘线性强度。场景缺图时返回常量背景。 |
| [makeEnvSphereScene（scenes.h L548）](../../raytracer/include/rt/scenes.h#L548)、[traceRay（integrator.h L437）](../../raytracer/include/rt/integrator.h#L437) | 单位反射色的镜球用于显现环境。主射线打空直接查图；击中镜球则递归发反射射线，反射射线打空时按自己的方向查图。 |
| [EnvironmentMap::sample（envmap.h L138）](../../raytracer/include/rt/envmap.h#L138)、[sampleUV（envmap.h L156）](../../raytracer/include/rt/envmap.h#L156) | `sample` 把三维方向变成经纬 UV。`sampleUV` 已有 UV，执行横向循环与竖向夹取。两者最终都把 UV 换算为图片连续坐标，调用 `samplePixel`。 |

## 从方向到查图坐标

1. 归一化方向 `d=(x,y,z)`。在 xz 平面用 `φ=atan2(z,x)` 得到方位角。换算 `u=φ/(2π)+0.5`。+X、+Z、−Z 分别落在 0.5、0.75、0.25。−X 可以表示为两端同一经线。
2. `v=acos(clamp(y,−1,1))/π`。方向越往上，y 越接近 1，v 越接近 0。+Y 对应上边，地平线是 v=0.5，−Y 对应下边。夹取避免浮点舍入使 acos 输入越界。
3. 把 `rotationRad/(2π)` 加到横坐标，减 `floor(u)` 让坐标总落在 [0,1)。例如加 90° 会把同一查图方向移动 1/4 纹理宽度。航标灯的真实三维位置仍由场景几何决定。

### `samplePixel` 为什么减 0.5

[samplePixel（envmap.h L94）](../../raytracer/include/rt/envmap.h#L94) 收到的是 `x=u*width`、`y=v*height`。左上 texel 覆盖连续坐标的 [0,1] 区间，中心在 0.5。为了让这个中心成为数组中的整数下标 0，先算 `fx=x−0.5`、`fy=y−0.5`。`floor(fx)` 给左邻下标，`tx=fx−floor(fx)` 给它到右邻的插值比例。

宽为 4 时，`u=0.125` 得到 `x=0.5,tx=0`，完整读取第 0 列。`u=0` 时，左邻下标为 −1，右邻是 0。内部 `wrapX` 把 −1 环绕到末列，两列混合便能跨接缝。`clampY` 把上下越界行夹到首尾行，避免把北极与南极相混。取出四个相邻颜色后，按 `tx` 沿 x 插两次，再按 `ty` 沿 y 插一次。这个过程在 HDR 的浮点 RGB 上计算。

星图背板的普通图像纹理采用 `u*(width−1)` 的端点约定。读出环绕与半像素坐标时，应定位此处的环境图函数。

## 用已知方向复核

```powershell
.\build\night_rt.exe envprobe --env assets\studio_small_01_1k.hdr
.\build\night_rt.exe render --scene envsphere --env assets\studio_small_01_1k.hdr --env-rotation 90 --out "$env:TEMP\env90.ppm"
```

[runEnvProbe（main.cpp L220）](../../raytracer/src/main.cpp#L220) 输出六个轴向的 RGB 和亮度。[runEnvDump（main.cpp L260）](../../raytracer/src/main.cpp#L260) 把 HDR 本身交给 Film 生成 ACES 预览。[testEnvironment（rt_selftest.cpp L539）](../../raytracer/tests/rt_selftest.cpp#L539) 造了一幅每行异色的 4×4 图，验证极点和地平线插值，再用 4×1 图验证经度旋转。

环境图在本项目中用于背景、逸出的镜面或折射射线，以及金属额外的一次方向查询。漫反射照明使用点灯、面灯和常量环境项。[第 9 步](09-ggx.md)
