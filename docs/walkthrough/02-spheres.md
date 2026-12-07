# 第 2 步　沿着射线找到球面

这里解决可见性的第一个问题。给定相机射线、球心和半径，求出有效区间里第一个交点，再用交点法线着色。图中的颜色来自法线的三个方向分量，材质里填写的红色在此调试模式下不起作用。[横屏法线图](../../renders/step2_sphere_normals_16x9.png) · [竖屏法线图](../../renders/step2_sphere_normals_9x16.png)

## 怎样从场景走到求交函数

| 位置 | 函数及其作用 |
|---|---|
| 场景定义 | [makeSphereScene（scenes.h L55）](../../raytracer/include/rt/scenes.h#L55) 注册一个 Lambert 材质，把半径 1 的球放在原点。相机放在 (0,0,6)，朝原点，垂直视场 50°。 |
| 图元存储 | [addMaterial（scene.h L105）](../../raytracer/include/rt/scene.h#L105) 返回材质数组的下标。[addSphere（scene.h L115）](../../raytracer/include/rt/scene.h#L115) 调用 [makeSpherePrimitive（geometry.h L266）](../../raytracer/include/rt/geometry.h#L266)，填入球心、半径、材质号、包围盒 `C±r` 和质心 `C`。有了解析描述，球面无需细分成三角形。 |
| 场景查询 | [closestHit（scene.h L198）](../../raytracer/include/rt/scene.h#L198) 接受 Ray 和输出参数 Hit。[intersectPrimitive（geometry.h L95）](../../raytracer/include/rt/geometry.h#L95) 看类型标签选中 [intersectSphere（geometry.h L125）](../../raytracer/include/rt/geometry.h#L125)，成功后补上材质号。场景查询再记录实际数组中的图元号。 |
| 显示 | [renderImage（integrator.h L484）](../../raytracer/include/rt/integrator.h#L484) 的 Normal 分支命中后调用 [debugColor（integrator.h L97）](../../raytracer/include/rt/integrator.h#L97)，未命中返回背景。[faceForward（core.h L81）](../../raytracer/include/rt/core.h#L81) 把显示用法线翻向观察者，再把 [−1,1] 映为 [0,1]。 |

## 从球面方程推出代码的两个根

球上的点 `P` 满足 $|P-C|^2=r^2$，射线上有 $P=O+tD$。记 `oc=O−C`。代入并把点积展开，

$$
(D\cdot D)t^2 + 2(oc\cdot D)t + oc\cdot oc-r^2=0.
$$

1. `a=dot(D,D)`，`b=dot(oc,D)`，`c=dot(oc,oc)−r*r`。源码的 `b` 已经取了一次项系数的一半，因此 `disc=b*b−a*c`，求根时分母为 `a`。非单位方向也能求得参数 `t`。零方向和非正半径直接返回失败。
2. `disc<0` 时直线与球没有实交点。`disc=0` 时是切线，两个根重合，可以命中。`disc>0` 时计算 `t0=(−b−sqrt(disc))/a` 和 `t1=(−b+sqrt(disc))/a`。
3. 先检查较小的 `t0` 是否落在闭区间 `[tMin,tMax]`。如果近根在起点身后，或被区间下界裁掉，再检查远根。只保留一个根会让球内向外发出的射线看不见出口，后面的玻璃折射会出错。
4. 以相机 `O=(0,0,3)`、`D=(0,0,−1)` 和单位球为例，得到 `a=1, b=−3, c=8, disc=1`。两个根是 2 和 4。默认区间先命中 `(0,0,1)`。改成 `tMin=2.5` 后，函数返回背后的 `(0,0,−1)`。

[solveQuadratic（core.h L110）](../../raytracer/include/rt/core.h#L110) 是另一个可复用的通用二次方程函数。它接收完整的一次项系数，用 `q/a` 和 `c/q` 减少求两个根时的相消；球的实际路径直接使用上述半系数公式。

## Hit 里的值由谁填写

| 字段 | 如何计算，后续谁会用 |
|---|---|
| `t, position` | 选中根后用 [Ray::at（core.h L149）](../../raytracer/include/rt/core.h#L149) 算世界坐标。最近交点比较读取 `t`，阴影和二次射线从 `position` 附近出发。 |
| `geometricNormal, normal` | `normalize(P−C)` 指向球外。解析球的几何法线与着色法线相等。第 3 步的平滑网格会分别保存两者。 |
| `frontFace` | `dot(D,outward)<0` 表示射线从外侧打到表面。求交时保留朝外法线，第 6 步才能区分进玻璃和出玻璃。 |
| `uv` | `atan2(n.z,n.x)/(2π)+0.5` 得到经度，`acos(clamp(n.y))/π` 得到从上向下的纬度坐标。经度绕一圈，纬度从北极 0 走到南极 1。 |

## 验证时看什么

```powershell
.\build\night_rt.exe render --scene sphere --debug normal --width 180 --height 320 --out "$env:TEMP\sphere.ppm"
```

[testSphere（rt_selftest.cpp L114）](../../raytracer/tests/rt_selftest.cpp#L114) 覆盖球内出射、近根和远根、未命中、零方向及闭区间边界。[circle_stats（verify.py L128）](../../raytracer/scripts/verify.py#L128) 从图像四角估计背景，取前景包围盒及填充率。正确的球要在**每一张图内部**横径约等于竖径。两图的垂直像素数不同，球在两张图中所占的像素直径也会不同。下一步把同样的 `Hit` 接口用到离散网格上。[第 3 步](03-triangles-mesh.md)
