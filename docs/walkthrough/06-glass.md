# 第 6 步　光线怎样穿过实心玻璃球

沿球中心看，正入射的方向几乎不偏。观察偏离球心的金线，光在前表面和后表面各折射一次，最后击中的背板位置随 IOR 而变。把两张图中**球外的同一条线**当参照，就能读出球内弯折了多少。[IOR 1.0](../../renders/step6_glass_ior100.png) · [IOR 1.5](../../renders/step6_glass_ior150.png)

## 从场景找到介质分支

[makeGlassScene（scenes.h L320）](../../raytracer/include/rt/scenes.h#L320) 在 `z=−2.5` 布置棋格背板和独立的金色标线，在 `(0.2,1.4,0)` 放半径 1 的解析球。[makeDielectric（material.h L110）](../../raytracer/include/rt/material.h#L110) 把折射率写入 `ior`。此测试场景默认关闭直接光的阴影查询，便于看清透过球的标线。[traceRay（integrator.h L437）](../../raytracer/include/rt/integrator.h#L437) 遇到 Dielectric 后进入 [traceDielectric（integrator.h L362）](../../raytracer/include/rt/integrator.h#L362)。关闭 `--glass` 会返回背景色；做直通对照应保持玻璃开启并用 `--ior 1.0`。

### 交点怎样决定折射率比

| 射线碰到的界面 | 判据 | 朝向入射介质的 `N` | `eta=n入/n出` |
|---|---|---|---|
| 空气进入球 | `frontFace=true` | 几何外法线 | `1/ior` |
| 球内射向空气 | `frontFace=false` | 几何外法线取负 | `ior` |

前一次求交用了近根，透射射线的起点移入球内，第二次求交自然找到远侧球面。实现假定球外为空气。这套规则适用于当前的单个实心玻璃球。多个彼此嵌套、折射率不同的介质需要另外记录当前介质，`Material::absorption` 在这条路径中也还没有参与着色。

### 逐项读 `refractDirection`

1. [refractDirection（brdf.h L126）](../../raytracer/include/rt/brdf.h#L126) 接收指向界面的单位方向 `I`、朝入射侧的单位法线 `N` 和 `eta`。`cosI=clamp(−N·I,0,1)`，再用 `sin²I=1−cos²I`。钳位防止浮点误差把余弦推出合法范围。
2. Snell 定律为 $n_i\sin\theta_i=n_t\sin\theta_t$，所以 `sin²T=eta²*sin²I`。若它超过 1，实数折射角不存在，函数返回 false，由调用方只追踪反射。玻璃折射率 1.5 射向空气时，临界角约为 $\arcsin(1/1.5)=41.8^\circ$。
3. 能折射时，先求 `cosT=sqrt(1−sin²T)`。入射向量的切向分量是 `I+cosI*N`，乘 `eta` 后得到透射切向分量；透射进入 `−N` 那一侧，法向分量是 `−cosT*N`。相加得到 $T=\eta I+(\eta\cos\theta_i-\cos\theta_t)N$，输出到引用参数 `T`。
4. 空气中以 30° 入射到 1.5 的玻璃，切向分量从 0.5 变为 1/3，折射角约为 19.47°。这个数能直接对照 [testReflectionRefraction（rt_selftest.cpp L410）](../../raytracer/tests/rt_selftest.cpp#L410)，也可用来检查自己有没有把 `eta` 写倒。

### 两条子射线的颜色怎么合并

[fresnelF0FromIor（brdf.h L109）](../../raytracer/include/rt/brdf.h#L109) 计算正入射反射率 $F_0=((\eta-1)/(\eta+1))^2$。空气与 1.5 玻璃的 $F_0$ 为 0.04。`traceDielectric` 用 Schlick 近似 $F=F_0+(1-F_0)(1-\cos\theta_i)^5$，把反射和透射的结果按 $F L_r+(1-F)L_t$ 合并。正入射时单个界面约反射 4%，透射 96%。另一侧的界面还会再次分配。

| 分支 | 发出的子射线 |
|---|---|
| 达到递归上限 | 返回零，防止内反射无限往返。 |
| `eta≈1` | 从 `P−εN` 沿原方向继续追踪一次，两侧光学性质相同，方向直通。 |
| 全反射 | 从 `P+εN` 沿 [reflect（core.h L87）](../../raytracer/include/rt/core.h#L87) 的结果追踪一次，能量全部记入这条分支。 |
| 普通介质界面 | 从 `P+εN` 发反射，从 `P−εN` 发折射。两条都调用 `traceRay(depth+1)`，等结果都返回后再加权。一个相机样本可以产生多条二次射线。 |

## 验证

```powershell
.\build\night_rt.exe render --scene glass --ior 1.5 --depth 6 --spp 2 --out "$env:TEMP\glass.ppm"
```

把同一命令的 IOR 改为 1 并另存一张。[cmd_phase2（verify.py L461）](../../raytracer/scripts/verify.py#L461) 在球内固定区域统计平均差与明显变化的像素数。若球内变黑，先查递归上限是否允许两次界面穿越，再查透射起点是否确实落在另一侧。[第 7 步](07-bvh.md)
