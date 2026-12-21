# 第 7 步　用包围盒减少三角形测试

单只手有 17,448 个三角形。暴力后端为一条主射线扫描全部图元，BVH 先检查射线是否穿过一组图元共同的包围盒。射线若与盒子不相交，盒内形状也不会命中。两种后端返回同一种 `Hit`，因此可以固定相机、材质和采样位置，逐射线、逐像素比较结果。[暴力图](../../renders/step7_hand_brute.png) · [BVH 图](../../renders/step7_hand_bvh.png) · [本机射线基准](../../renders/bench_bvh.csv)

> 步骤 17–20 在此基础上升级为可选中位数/16 桶 SAH、近端优先遮挡遍历、分块调度和三后端对照实验；实现与验收见 [步骤 17–20 记录](../progress/08-steps-17-20.md) 与 [bvh_report.md](../../renders/extension/bvh_report.md)。

## AABB 如何求交

AABB 是轴对齐包围盒，只需保存三轴的最小值与最大值。[默认构造（core.h L218）](../../raytracer/include/rt/core.h#L218) 用 `min=+∞, max=−∞` 表示空盒。[已知边界的构造（core.h L219）](../../raytracer/include/rt/core.h#L219) 直接保存两角。[valid（core.h L222）](../../raytracer/include/rt/core.h#L222) 判断各轴是否满足 `min≤max`。[expand(point)（core.h L227）](../../raytracer/include/rt/core.h#L227) 逐轴把最小值往小更新、最大值往大更新。[expand(box)（core.h L233）](../../raytracer/include/rt/core.h#L233) 用同样方式合并另一有效盒。[extent（core.h L242）](../../raytracer/include/rt/core.h#L242) 返回跨度；[center（core.h L252）](../../raytracer/include/rt/core.h#L252) 算中心。[surfaceArea（core.h L246）](../../raytracer/include/rt/core.h#L246) 用跨度 $x,y,z$ 算 $2(xy+yz+zx)$，可用来估计盒子的表面积，当前建树只依赖跨度。

[intersectAABB（core.h L276）](../../raytracer/include/rt/core.h#L276) 把盒看成 x、y、z 三组由平行面限定的范围。三组范围共同约束射线参数 $t$。

1. 初始区间 `[t0,t1]=[tMin,tMax]`。以 x 为例，解 $x_{min}\le O_x+tD_x\le x_{max}$，得到与两侧平面相交的参数。若 $D_x<0$，射线先穿过 max 面，交换两个参数得到从近到远的 `tn,tf`。
2. 取交集 `t0=max(t0,tn), t1=min(t1,tf)`。例如 x 允许 [2,5]，y 允许 [3,7]，两轴共同允许 [3,5]。若 z 只允许 [6,9]，这条射线就不可能穿过盒。
3. 当某轴的方向分量小于 `kAxisEpsilon` 时按平行处理，直接检查起点是否在该轴范围。代码仅在 `t0>t1` 时排除，允许区间只剩一个值，平面三角形的零厚度盒也可以命中。
4. 成功时通过可选的 `tEnter` 输出进入盒子的参数。起点已在盒内时，进入参数会被裁到射线有效起点。盒命中只是继续查询的条件，具体击中的图元还要做精确求交。

## 索引数组如何变成树

| 函数 | 它处理的数据 |
|---|---|
| [buildBvh（scene.h L92）](../../raytracer/include/rt/scene.h#L92)、[build（bvh.h L76）](../../raytracer/include/rt/bvh.h#L76) | 场景记录建树耗时并开启 BVH。BVH 清空旧节点，让 `indices` 初始保存所有图元的数组下标，然后对子区间建根。建树只重排下标，场景里的原图元顺序可继续用于暴力对照。 |
| [buildNode（bvh.h L289）](../../raytracer/include/rt/bvh.h#L289) | 为 `[first,first+count)` 内的元素同时求两个盒。图元实际边界的并集用作节点包围盒。质心的盒子用于找跨度最长轴，沿该轴用 `nth_element` 找到中间位置、分成两批，再对两段递归。最后把子节点下标写回当前节点。 |
| [isLeaf（bvh.h L54）](../../raytracer/include/rt/bvh.h#L54)、[valid（bvh.h L64）](../../raytracer/include/rt/bvh.h#L64)、[nodeCount（bvh.h L65）](../../raytracer/include/rt/bvh.h#L65) | 内部节点用 `left,right` 指向子树，叶节点用 `start,count` 指向下标数组的一段，`count>0` 即是叶。默认叶尺寸 6，质心挤在一起时也直接成叶。后两个函数分别回答树能否使用、树有多少节点。 |

建树让节点数随图元数增长，平衡的中位划分也限制了遍历栈需要的深度。场景新增、删除、移动图元以后要重新建树，因为旧的盒和下标不再代表新几何。

## 最近命中和阴影各怎样遍历

| 函数 | 源码执行顺序 |
|---|---|
| [Bvh::closestHit（bvh.h L101）](../../raytracer/include/rt/bvh.h#L101) | 先查根盒。显式栈存「节点编号、进盒参数」。左右盒都中时先压较远盒，再压较近盒，于是弹栈时先访问近侧。叶中发现更近的真实交点，就缩小 `bestT`。已经排队的节点若 `tEnter>bestT`，可直接跳过。 |
| [Bvh::occluded（bvh.h L211）](../../raytracer/include/rt/bvh.h#L211) | 也先查盒，用固定的阴影区间上界裁剪。它只要一个遮挡即可返回 true，当前分支先压右再压左，未按两盒进入时间排序。 |
| [Scene::closestHit（scene.h L198）](../../raytracer/include/rt/scene.h#L198)、[Scene::occluded（scene.h L244）](../../raytracer/include/rt/scene.h#L244) | 检查 `useBvh` 和树是否有效，分派给树或暴力版本。最近命中共用 [hitPrecedes（geometry.h L324）](../../raytracer/include/rt/geometry.h#L324)。先取严格更小的 `t`，只有 `t` 完全相等才按材质、盒子最小角、类型和图元编号比较。 |
| [Scene::bounds（scene.h L263）](../../raytracer/include/rt/scene.h#L263) | 独立合并全场景的图元盒。这个函数不需要先建树。 |

## 性能实验读哪一列

| 入口 | 如何解释测量 |
|---|---|
| [runBench（main.cpp L165）](../../raytracer/src/main.cpp#L165)、[parseIntList（main.cpp L140）](../../raytracer/src/main.cpp#L140)、[makeHandArrayScene（scenes.h L574）](../../raytracer/include/rt/scenes.h#L574) | 读入同一份手部网格，按规模应用矩阵、复制几何。正式用 1、4、16 只手，分别得到 17,448、69,792、279,168 个图元。 |
| [makeBenchRays（bench.h L81）](../../raytracer/include/rt/bench.h#L81) | 在画面上划小格，用固定随机种子在每格取一个位置。位置已含随机偏移，调用相机时额外偏移为 0。同一规模下两种后端读取相同射线数组。 |
| [evaluateRay（bench.h L111）](../../raytracer/include/rt/bench.h#L111)、[sameBenchResult（bench.h L133）](../../raytracer/include/rt/bench.h#L133) | 查询最近命中，命中后沿一个固定方向追加有限遮挡查询。比较是否命中、距离（容差 $10^{-4}$）、材质、图元编号与遮挡。 |
| [runBenchPass（bench.h L154）](../../raytracer/include/rt/bench.h#L154)、[median（bench.h L171）](../../raytracer/include/rt/bench.h#L171) | 跑完一批射线并计时，可选择保存每条查询的输出。重复测试后排序取中位数，偶数次取中间两个数的平均。 |
| [benchmarkHandArray（bench.h L189）](../../raytracer/include/rt/bench.h#L189)、[writeBenchCsv（bench.h L283）](../../raytracer/include/rt/bench.h#L283) | 分开记录建树和追踪时间，核对两种结果，再多次实测。加速比是 `brute_ms/bvh_ms`。统计的图元测试数以输入主射线数作分母，命中后的遮挡也计入分子。CSV 写盘在计时之外。 |
| [TraceStats::reset（core.h L194）](../../raytracer/include/rt/core.h#L194)、[TraceStats::merge（core.h L197）](../../raytracer/include/rt/core.h#L197) | 前者恢复零计数，后者按字段合并。整帧渲染复用这些函数汇总线程本地统计。 |

```powershell
.\build\night_rt.exe bench --hands 1,4 --rays 64 --reps 1 --csv "$env:TEMP\bvh-demo.csv"
```

短命令可先查看输出列。正式实验用 [run_phase3.ps1](../../raytracer/scripts/run_phase3.ps1)，默认 4,096 条主射线和五次计时。[testAABB（rt_selftest.cpp L238）](../../raytracer/tests/rt_selftest.cpp#L238) 覆盖平行轴、零厚度和裁剪。[testBvhConsistency（rt_selftest.cpp L611）](../../raytracer/tests/rt_selftest.cpp#L611) 比较不同后端并检查近邻两层应选离相机更近的一层。整帧时间还包含着色和多采样，解释时应看单独的整帧测量。[第 8 步](08-hdr.md)
