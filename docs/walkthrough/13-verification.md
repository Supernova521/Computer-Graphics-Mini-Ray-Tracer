# 实现审阅与复验

12 步已经连成一条可运行的 CPU 光追链路。相机、场景查询、材质、采样和输出的职责清楚，离线和展台复用渲染核心；带独立测试场景和对照图，方便定位故障。完成度足以支撑这次课程展示。当前画质中最明显的是 3 spp、M=6 的主图在半影有采样颗粒。展台每轮在 UI 线程等待 CPU 渲染完成，高分辨率或关闭 BVH 时会卡顿。

## 审阅里改了哪些实现

| 发现 | 处理与验证 |
|---|---|
| 两层距离相差很小时，旧并列规则可能用材质号选中后面一层，结果取决于访问顺序。 | [hitPrecedes（geometry.h L324）](../../raytracer/include/rt/geometry.h#L324) 先以实际最小 t 比较，精确同距时才走并列规则。[closestHit（scene.h L198）](../../raytracer/include/rt/scene.h#L198) 和 BVH 共用它，[sameBenchResult（bench.h L133）](../../raytracer/include/rt/bench.h#L133) 严格核对图元编号。新增相距 $5\times10^{-6}$ 的双层测试。 |
| 光滑金属的 GGX 分母被固定常量截平，高光的解析峰值失真。 | [distributionGGX（brdf.h L51）](../../raytracer/include/rt/brdf.h#L51) 将分母写成两项非负数相加，粗糙度在有效范围内可直接计算。新增三个低粗糙度峰值测试。 |
| 圆柱在端盖的顶点法线正确，三角形绕序导出的几何法线却反向。 | [makeCylinderMesh（mesh.h L311）](../../raytracer/include/rt/mesh.h#L311) 交换端盖的两个环顶点，保留朝外的几何朝向。[testCylinderCaps（rt_selftest.cpp L709）](../../raytracer/tests/rt_selftest.cpp#L709) 从两端确认 `frontFace` 和法线符号。 |
| 平滑着色法线可倾斜到几何边缘处，直接用它偏移阴影起点会增大自遮挡与漏光风险。 | [lightVisible（integrator.h L130）](../../raytracer/include/rt/integrator.h#L130) 从面向观察侧的几何法线偏移后重新指向灯，使用有限区间。BRDF 和高光仍用平滑法线。透射沿几何法线的另一侧起步。 |
| 零长度方向会让球求交除以零，零宽高仍可能走进离线出图。 | [intersectSphere（geometry.h L125）](../../raytracer/include/rt/geometry.h#L125) 拒绝零方向和非正半径。[main（main.cpp L289）](../../raytracer/src/main.cpp#L289) 在创建场景前拒绝非正输出宽高。 |
| 旧阶段验证只汇总已出现的指标，甚至给缺图的输入返回成功。 | [finish_phase（verify.py L342）](../../raytracer/scripts/verify.py#L342) 为每阶段列出必做项，并把圆度计入阶段 1。阶段脚本在渲染或转换失败时立即报错。阶段 3 的 `-Quick` 使用单独 CSV，保留完整基准。 |
| 最终粗糙度组先前用独立测试架，缺少主场景的同机位对照。 | [Render-Case（run_final.ps1 L34）](../../raytracer/scripts/run_final.ps1#L34) 统一在星图室固定机位生成六组，并写对应的整帧参数与计时表。阶段 5 检查粗糙度组的背景一致与铜环区域变化。 |
| 展台累计结束后调曝光，旧纹理可能继续显示。滚轮范围也超出图像。 | [drawUI（viewer_main.cpp L471）](../../raytracer/src/viewer_main.cpp#L471) 在曝光改变时立即用原线性缓冲重映射，滚轮仅响应悬停的图像。smoke 在交换缓冲前抓取当前帧。 |

## 当前复验结果

| 项目 | 本次结果 |
|---|---|
| Windows 构建 | `build.ps1 -Viewer` 构建离线、数值测试、交互展台三项成功。 |
| C++ 自检 | 6,124 次断言，0 失败。 |
| 图像验收 | `phase1` 至 `phase5` 全部通过。圆轮廓的包围盒分别为 164×164、290×290，棋格 UV 总体分类准确率 98.06%。 |
| 阴影、镜面、玻璃 | 移灯后阴影质心移动 209.7 px；单独镜面测试中镜内高亮从 473 个降至 0；玻璃 IOR 两档在指定球内区域的显示色平均差为 0.2960。 |
| BVH 一致性 | 棋格与单手的验收 PPM 最大像素差为 0。额外以 224×168、1 spp、同一随机种子分别渲染两个场景，暴力和 BVH 的线性 PFM 逐字节相同。 |
| BVH 射线基准 | 1/4/16 只手、每组 4,096 条主射线、五次计时，三个规模命中与遮挡结果均无差异。`speedup` 是这批射线的计时比值，建树单列。[完整 CSV](../../renders/bench_bvh.csv) |
| 采样 | 1/4 线程用同一种子时 PPM 哈希相同。像素 spp 由 1 到 4 到 16，相对 64 spp 的线性 RMSE 为 0.05406、0.02734、0.01178。 |
| 主场景粗糙度 | 固定 800×450、4 spp，两个相邻档位在环所在区域分别有 1,109 与 1,303 个像素发生超过 2/255 的变化，检查用的背景块保持一致。 |
| 展台与最终出图 | 生成 900×506 主图、六组对照、参数表与拼图。OpenGL 3.3 隐藏窗口加载 HDR 并读回 1400×820 完整画面。此次窗体验收覆盖初始化、渐进渲染和读回。 |

## 五个复现脚本怎样分工

| 命令 | 执行范围 |
|---|---|
| [build.ps1](../../raytracer/scripts/build.ps1) | [Build-Target（build.ps1 L50）](../../raytracer/scripts/build.ps1#L50) 统一给 g++ 传 C++17、优化、警告与头文件目录。普通构建产生 CLI 和 C++ 自检；`-Viewer` 加入 ImGui 及 OpenGL 相关依赖；`-All` 构建 Assimp 网格导出器。 |
| [run_phase1.ps1](../../raytracer/scripts/run_phase1.ps1) · [run_phase2.ps1](../../raytracer/scripts/run_phase2.ps1) | 在脚本里选择能导入 NumPy 和 Pillow 的 Python，调用 CLI 生成指定测试图，运行自检并验收。阶段 1 的 `-SkipHand` 省略耗时的手部暴力渲染。 |
| [run_phase3.ps1](../../raytracer/scripts/run_phase3.ps1) · [run_phase4.ps1](../../raytracer/scripts/run_phase4.ps1) | 阶段 3 生成暴力/BVH 对照、计时 CSV 和 HDR 旋转图，`-Quick` 使用 1,024 条射线、一次计时。阶段 4 生成粗糙度、像素抖动与面灯的图像及采样 PFM。 |
| [run_final.ps1](../../raytracer/scripts/run_final.ps1) · [拼图入口（make_contact_sheet.py L70）](../../raytracer/scripts/make_contact_sheet.py#L70) | 最终脚本生成固定机位的离线图与 CSV。拼图用 Pillow 将六组缩略图和主视觉排到同一张 PNG。[load_font（make_contact_sheet.py L55）](../../raytracer/scripts/make_contact_sheet.py#L55) 尝试可用中文字体，缺少时用默认字体。 |

## 图像验证如何读

| 函数 | 接收什么、验证什么 |
|---|---|
| [main（verify.py L981）](../../raytracer/scripts/verify.py#L981)、[cmd_png（verify.py L324）](../../raytracer/scripts/verify.py#L324)、[cmd_compare（verify.py L338）](../../raytracer/scripts/verify.py#L338) | 命令行按子命令调函数。`png` 将 PPM 转为常用预览格式，`compare` 输出两张显示图的差异 JSON。 |
| [read_ppm（verify.py L48）](../../raytracer/scripts/verify.py#L48)、[read_pfm（verify.py L54）](../../raytracer/scripts/verify.py#L54)、[read_linear（verify.py L72）](../../raytracer/scripts/verify.py#L72) | PPM 按 0–255 的 sRGB 像素读取并归一化。PFM 按比例符号解释字节序、读取浮点并反转行。`read_linear` 优先用同名 PFM，只有 PPM 时解码 sRGB 得到色调映射后的线性显示值。 |
| [max_abs_diff（verify.py L88）](../../raytracer/scripts/verify.py#L88)、[rmse（verify.py L92）](../../raytracer/scripts/verify.py#L92)、[compare_images（verify.py L96）](../../raytracer/scripts/verify.py#L96) | 最大绝对差用于抓最明显的单个通道偏差，RMSE 是逐元素平方差的均方根，也受到大量小误差影响。`compare_images` 先查尺寸，随后统计两项指标和发生变化的像素数。 |
| [object_mask（verify.py L112）](../../raytracer/scripts/verify.py#L112)、[bbox_of（verify.py L121）](../../raytracer/scripts/verify.py#L121)、[circle_stats（verify.py L128）](../../raytracer/scripts/verify.py#L128) | 取四角颜色的中位数估计背景，按颜色距离得到前景掩码，再求最小包围矩形、宽高比及前景填充率。 |
| [camera_basis（verify.py L154）](../../raytracer/scripts/verify.py#L154)、[camera_rays（verify.py L171）](../../raytracer/scripts/verify.py#L171)、[intersect_sphere_np（verify.py L189）](../../raytracer/scripts/verify.py#L189) | NumPy 独立模拟相机基向量、每像素中心方向、球的有效交点。[checker_prediction（verify.py L205）](../../raytracer/scripts/verify.py#L205) 与背板平面相交重建 UV，[classify_checker（verify.py L249）](../../raytracer/scripts/verify.py#L249) 按红色在 RGB 中的占比分辨两种棋格。它验证棋格布局和对角线两侧，而单元测试直接验证重心坐标。 |
| [mesh_info（verify.py L304）](../../raytracer/scripts/verify.py#L304)、[cmd_phase1（verify.py L355）](../../raytracer/scripts/verify.py#L355) | 前者核对手部网格头的数量和字节数；阶段 1 汇总方向变化、中心颜色、圆度、棋格反序和手部可见性。 |
| [luminance（verify.py L456）](../../raytracer/scripts/verify.py#L456)、[cmd_phase2（verify.py L461）](../../raytracer/scripts/verify.py#L461) | 先用 Rec.709 权重对显示 RGB 求亮度统计，再用固定区域比较阴影质心、镜中高亮和玻璃球内变化。 |
| [cmd_phase3（verify.py L575）](../../raytracer/scripts/verify.py#L575) | 检查棋格和手在两种后端下的像素一致性，对照 CSV 中的图元数、次数和一致性，再检查 HDR 经纬图和旋转。 |
| [file_md5（verify.py L681）](../../raytracer/scripts/verify.py#L681)、[linear_rmse（verify.py L689）](../../raytracer/scripts/verify.py#L689)、[softness（verify.py L695）](../../raytracer/scripts/verify.py#L695)、[floor_mean（verify.py L798）](../../raytracer/scripts/verify.py#L798) | 分块哈希比对整个文件；读 PFM 后量化线性误差；模糊亮度后估计平均梯度；取固定的地面区域均值。它们分别用于线程复现、采样收敛、半影变化和近轴亮度对照。 |
| [cmd_phase4（verify.py L711）](../../raytracer/scripts/verify.py#L711)、[cmd_phase5（verify.py L828）](../../raytracer/scripts/verify.py#L828) | 前者在分立实验场景中检查 GGX、像素和灯面采样。后者检查最终六组图与窗口截图。阶段 5 的 spp 图只有 PPM 时比较的是线性显示值；原始辐亮度的收敛结果见阶段 4 的 PFM。 |

### 尚存的实现边界

- 光线追踪采用 Whitted 风格。镜面与玻璃会递归，漫反射和金属主要计算显式直接光。金属的 HDR 贡献以单个方向近似，粗糙反射环境的完整积分和多次漫反射属于进一步的渲染功能。
- 阴影查询把命中的几何当作遮挡体。玻璃球的透射在相机和二次光路呈现，来自灯的穿透、焦散以及嵌套介质需要另外建模。因此玻璃独立对照场景关闭了阴影，主场景仍可在玻璃下看到近似的暗影。
- BVH 对已有静态几何建立索引，场景几何改变时需要重新建树。浮点边界使用固定世界尺度偏移与容差，当前校验针对项目尺度。展台的鼠标交互与曝光改动经过构建和代码路径核对，窗口复验采用隐藏帧，覆盖范围见上表。

回到[导读](00-start.md) · [本次最终渲染参数](../../renders/final/final_performance.csv)
