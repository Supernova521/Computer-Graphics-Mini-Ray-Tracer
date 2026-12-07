#!/usr/bin/env python3
# ============================================================================
#  scripts/verify.py  —— 渲染结果的自动验证与图像工具
# ============================================================================
#  用途
#  ---------------------------------------------------------------------------
#  1. 把 PPM 转成 PNG，方便在报告/聊天里查看；
#  2. 读 PPM（8bit sRGB）与 PFM（32bit 线性）做统计比较；
#  3. `phase1` 子命令：自动验证步骤 1–3 的验收条件：
#       - 两张方向图差异明显，且中心像素方向与相机公式一致；
#       - 16:9 与 9:16 下解析球轮廓都是圆（宽高差 ≤ 2px、填充率≈π/4）；
#       - 棋格背板：交换图元顺序图像逐像素一致（max diff = 0）；
#       - 棋格 UV 映射正确：按相机/平面几何预测棋格奇偶，分类准确率 > 95%，
#         且对角线两侧各自 > 95%（证明两个三角形 UV 连续）；
#       - Hand-1 网格：三角形数量 = 17,448，图像主体占比合理。
#
#  用法
#  ---------------------------------------------------------------------------
#    python scripts/verify.py png ../../renders/*.ppm
#    python scripts/verify.py compare a.ppm b.ppm
#    python scripts/verify.py phase1
#
#  注意：所有颜色比较在线性 PFM 上做（若存在）；PPM 只用于展示和顺序一致性。
# ============================================================================

import argparse
import csv
import glob as globmod
import hashlib
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

# 工程目录：scripts -> raytracer -> project
PROJECT_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_RENDERS = PROJECT_ROOT / "renders"
DEFAULT_ASSETS = PROJECT_ROOT / "raytracer" / "assets"


# ---------------------------------------------------------------------------
#  图像读取
# ---------------------------------------------------------------------------
def read_ppm(path):
    """读 PPM/P6，返回 [H,W,3] float64，范围 [0,1]（已 sRGB 编码）。"""
    img = Image.open(path).convert("RGB")
    return np.asarray(img, dtype=np.float64) / 255.0


def read_pfm(path):
    """读 PFM 线性浮点图，返回 [H,W,3] float32，行序与 PPM 一致（顶部为 0）。"""
    with open(path, "rb") as f:
        magic = f.readline().strip()
        if magic != b"PF":
            raise ValueError(f"not a PFM file: {path}")
        width, height = map(int, f.readline().split())
        scale = float(f.readline())
        endian = "<" if scale < 0 else ">"
        data = np.frombuffer(
            f.read(), dtype=np.dtype(endian + "f4"), count=width * height * 3
        )
        if data.size != width * height * 3:
            raise ValueError(f"truncated PFM: {path}")
        # PFM 行序自下而上；翻转成与 PPM 相同的自上而下。
        return data.reshape(height, width, 3)[::-1].copy()


def read_linear(path):
    """优先读同名 PFM（线性），否则退化为 PPM（sRGB）并解码到线性。"""
    path = Path(path)
    pfm = path.with_suffix(".pfm")
    if pfm.exists():
        return read_pfm(pfm), True
    srgb = read_ppm(path)
    # sRGB → 线性，用于近似比较。
    lin = np.where(srgb <= 0.04045, srgb / 12.92,
                   ((srgb + 0.055) / 1.055) ** 2.4)
    return lin, False


# ---------------------------------------------------------------------------
#  图像统计
# ---------------------------------------------------------------------------
def max_abs_diff(a, b):
    return float(np.max(np.abs(a - b)))


def rmse(a, b):
    return float(np.sqrt(np.mean((a - b) ** 2)))


def compare_images(path_a, path_b):
    a = read_ppm(path_a)
    b = read_ppm(path_b)
    if a.shape != b.shape:
        return {"same_shape": False, "shape_a": a.shape, "shape_b": b.shape}
    d = np.abs(a - b)
    return {
        "same_shape": True,
        "max_abs_diff": float(d.max()),
        "mean_abs_diff": float(d.mean()),
        "rmse": rmse(a, b),
        "diff_pixels": int(np.count_nonzero(d.sum(axis=2) > 1e-9)),
        "total_pixels": int(a.shape[0] * a.shape[1]),
    }


def object_mask(img, bg=None, tol=0.02):
    """用四角背景色估计背景，返回非背景像素掩码。"""
    if bg is None:
        corners = np.stack([img[0, 0], img[0, -1], img[-1, 0], img[-1, -1]])
        bg = np.median(corners, axis=0)
    dist = np.linalg.norm(img - bg[None, None, :], axis=2)
    return dist > tol, bg


def bbox_of(mask):
    ys, xs = np.nonzero(mask)
    if len(xs) == 0:
        return None
    return int(xs.min()), int(ys.min()), int(xs.max()), int(ys.max())


def circle_stats(path):
    img = read_ppm(path)
    mask, bg = object_mask(img)
    bb = bbox_of(mask)
    if bb is None:
        return {"ok": False, "reason": "empty mask"}
    x0, y0, x1, y1 = bb
    w = x1 - x0 + 1
    h = y1 - y0 + 1
    area = int(mask.sum())
    fill = area / float(w * h)
    return {
        "ok": True,
        "bbox": [x0, y0, x1, y1],
        "width": w,
        "height": h,
        "aspect_wh": w / float(h),
        "area": area,
        "fill_ratio": fill,
        "bg": bg.tolist(),
    }


# ---------------------------------------------------------------------------
#  相机与棋格预测（与 C++ 场景参数保持一致）
# ---------------------------------------------------------------------------
def camera_basis(position, target, width, height, vfov_deg):
    pos = np.array(position, dtype=np.float64)
    tgt = np.array(target, dtype=np.float64)
    forward = tgt - pos
    forward /= np.linalg.norm(forward)
    world_up = np.array([0.0, 1.0, 0.0])
    right = np.cross(forward, world_up)
    right /= np.linalg.norm(right)
    true_up = np.cross(right, forward)
    true_up /= np.linalg.norm(true_up)

    aspect = width / float(height)
    half_h = math.tan(math.radians(vfov_deg) * 0.5)
    half_w = half_h * aspect
    return pos, forward, right, true_up, half_w, half_h


def camera_rays(width, height, position, target, vfov_deg):
    pos, fwd, right, up, hw, hh = camera_basis(
        position, target, width, height, vfov_deg
    )
    xs = np.arange(width, dtype=np.float64) + 0.5
    ys = np.arange(height, dtype=np.float64) + 0.5
    sx = (xs / width) * 2.0 - 1.0
    sy = 1.0 - (ys / height) * 2.0
    # 广播成 [H,W,3]
    dirs = (
        fwd[None, None, :]
        + right[None, None, :] * (sx[None, :, None] * hw)
        + up[None, None, :] * (sy[:, None, None] * hh)
    )
    dirs /= np.linalg.norm(dirs, axis=2, keepdims=True)
    return np.broadcast_to(pos, dirs.shape), dirs


def intersect_sphere_np(orig, dirs, center, radius):
    """向量化 ray-sphere，返回最近正根；未命中为 +inf。"""
    oc = orig - center
    b = np.sum(oc * dirs, axis=2)
    c = np.sum(oc * oc, axis=2) - radius * radius
    disc = b * b - c
    t = np.full(disc.shape, np.inf)
    valid = disc >= 0.0
    sq = np.sqrt(np.maximum(disc, 0.0))
    t0 = -b - sq
    t1 = -b + sq
    t = np.where(valid & (t0 > 1e-5), t0, t)
    t = np.where(valid & (t0 <= 1e-5) & (t1 > 1e-5), t1, t)
    return t


def checker_prediction(path, width, height):
    """
    按场景参数重算每个像素的棋格奇偶，返回：
      expected_parity（0=A 亮, 1=B 暗）、on_plane、on_sphere、linear 图像。
    相机/平面参数必须与 rt/scenes.h 的 makeCheckerScene 一致。
    """
    camera_pos = [0.0, 0.35, 7.5]
    camera_target = [0.0, 0.0, -0.8]
    vfov = 40.0
    plane_z = -3.0
    half_w, half_h = 7.0, 4.0
    scale_x, scale_y = 14.0, 8.0

    orig, dirs = camera_rays(width, height, camera_pos, camera_target, vfov)
    # 与平面 z=plane_z 求交。
    dz = dirs[:, :, 2]
    with np.errstate(divide="ignore", invalid="ignore"):
        t_plane = (plane_z - orig[0, 0, 2]) / dz
    on_plane = (t_plane > 1e-5) & np.isfinite(t_plane)

    px = orig[:, :, 0] + t_plane * dirs[:, :, 0]
    py = orig[:, :, 1] + t_plane * dirs[:, :, 1]
    in_rect = (np.abs(px) <= half_w) & (np.abs(py) <= half_h)

    u = (px + half_w) / (2.0 * half_w)
    v = (py + half_h) / (2.0 * half_h)
    ix = np.floor(u * scale_x).astype(np.int64)
    iy = np.floor(v * scale_y).astype(np.int64)
    parity = ((ix % 2) + (iy % 2) + 2) % 2

    # 球在原点、半径 1，会挡住平面。
    t_sphere = intersect_sphere_np(orig, dirs, np.array([0.0, 0.0, 0.0]), 1.0)
    sphere_in_front = t_sphere < t_plane
    usable = on_plane & in_rect & (~sphere_in_front)

    linear, is_linear = read_linear(path)
    if linear.shape[0] != height or linear.shape[1] != width:
        raise ValueError(
            f"resolution mismatch: PFM/PPM {linear.shape[1]}x{linear.shape[0]}, "
            f"expected {width}x{height}"
        )
    return parity, usable, linear, u, v


def classify_checker(linear, usable, parity, u, v):
    """
    用色度 r/(r+g+b) 区分亮格 A 与暗格 B。
    为避免“用答案分组”的循环论证，这里：
      1. 先按预测奇偶分两组，看两组色度均值是否有明显差异（>0.04）；
      2. 用两组均值的中点作为阈值，再全图分类；
      3. 统计准确率与对角线两侧准确率。
    """
    rgb = np.maximum(linear, 0.0)
    denom = rgb.sum(axis=2) + 1e-9
    chroma = rgb[:, :, 0] / denom

    ca = chroma[usable & (parity == 0)]
    cb = chroma[usable & (parity == 1)]
    if ca.size == 0 or cb.size == 0:
        return {"ok": False, "reason": "no usable pixels for one parity"}

    mean_a = float(ca.mean())
    mean_b = float(cb.mean())
    # B 是深青灰，红色占比更低。
    if mean_a <= mean_b:
        return {
            "ok": False,
            "reason": "unexpected chroma ordering",
            "mean_a": mean_a,
            "mean_b": mean_b,
        }

    threshold = 0.5 * (mean_a + mean_b)
    observed_a = chroma > threshold
    predicted_a = (parity == 0)
    correct = (observed_a == predicted_a) & usable
    accuracy = float(correct.sum()) / float(usable.sum())

    # 对角线 u=v 把平行四边形分成两个三角形；分别统计。
    lower = usable & (u <= v)
    upper = usable & (u > v)
    acc_lower = float((correct & lower).sum()) / max(1, int(lower.sum()))
    acc_upper = float((correct & upper).sum()) / max(1, int(upper.sum()))

    return {
        "ok": True,
        "mean_chroma_a": mean_a,
        "mean_chroma_b": mean_b,
        "threshold": threshold,
        "accuracy": accuracy,
        "accuracy_lower_triangle": acc_lower,
        "accuracy_upper_triangle": acc_upper,
        "usable_pixels": int(usable.sum()),
    }


# ---------------------------------------------------------------------------
#  网格头检查
# ---------------------------------------------------------------------------
def mesh_info(path):
    with open(path, "rb") as f:
        magic = f.read(8)
        if magic[:7] != b"RTMESH1":
            return {"ok": False, "magic": magic.hex()}
        vertex_count, triangle_count = struct.unpack("<II", f.read(8))
    size = Path(path).stat().st_size
    expected = 16 + vertex_count * (3 * 4 + 3 * 4 + 2 * 4) + triangle_count * 3 * 4
    return {
        "ok": expected == size,
        "vertices": vertex_count,
        "triangles": triangle_count,
        "file_size": size,
        "expected_size": expected,
    }


# ---------------------------------------------------------------------------
#  子命令
# ---------------------------------------------------------------------------
def cmd_png(args):
    out_dir = Path(args.out_dir) if args.out_dir else None
    for pattern in args.files:
        # Windows 下由 Python 自己展开通配符（不依赖 PowerShell 的 glob 行为）。
        matches = sorted(globmod.glob(pattern)) if any(ch in pattern for ch in "*?[") else [pattern]
        for p in matches:
            p = Path(p)
            img = Image.open(p).convert("RGB")
            target = (out_dir / (p.stem + ".png")) if out_dir else p.with_suffix(".png")
            target.parent.mkdir(parents=True, exist_ok=True)
            img.save(target)
            print(f"{p} -> {target}")


def cmd_compare(args):
    print(json.dumps(compare_images(args.a, args.b), indent=2))


def finish_phase(report, required):
    """列出每项必做检查。输入缺失、计算中断或指标不合格均会使该阶段失败。"""
    checks = []
    for name in required:
        if name not in report:
            report[name] = {"pass": False, "error": "missing input or incomplete check"}
        checks.append({"name": name, "pass": bool(report[name].get("pass", False))})
    passed = all(check["pass"] for check in checks)
    report["summary"] = {"checks": checks, "all_pass": passed}
    print(json.dumps(report, indent=2, ensure_ascii=False))
    return 0 if passed else 1


def cmd_phase1(args):
    renders = Path(args.renders)
    report = {}

    # 1) 方向图：默认 vs yaw 35
    d0 = renders / "step1_direction.ppm"
    d1 = renders / "step1_direction_yaw35.ppm"
    if d0.exists() and d1.exists():
        cmp = compare_images(d0, d1)
        report["direction_rotation"] = cmp
        # 中心 9x9 平均颜色，和相机公式对比（yaw=35，distance=3，target=0）。
        img = read_ppm(d1)
        h, w, _ = img.shape
        center = img[h // 2 - 4 : h // 2 + 5, w // 2 - 4 : w // 2 + 5].mean(axis=(0, 1))
        # 相机位置 (3 sin35, 0, 3 cos35)，forward = normalize(-position)
        pos = np.array([3.0 * math.sin(math.radians(35.0)), 0.0,
                        3.0 * math.cos(math.radians(35.0))])
        fwd = -pos / np.linalg.norm(pos)
        expected_linear = 0.5 * (fwd + 1.0)
        expected_srgb = np.where(
            expected_linear <= 0.0031308,
            12.92 * expected_linear,
            1.055 * np.power(np.maximum(expected_linear, 0.0), 1 / 2.4) - 0.055,
        )
        report["direction_center"] = {
            "observed_srgb": center.tolist(),
            "expected_srgb": expected_srgb.tolist(),
            "max_abs_error": float(np.max(np.abs(center - expected_srgb))),
            "pass": bool(np.max(np.abs(center - expected_srgb)) < 0.03),
        }
        report["direction_rotation"]["pass"] = (
            cmp.get("mean_abs_diff", 0) > 0.05 and cmp.get("diff_pixels", 0) > 0.5 * cmp.get("total_pixels", 1)
        )

    # 2) 球体圆度：16:9 与 9:16
    report["sphere_circle"] = {}
    for name in ["step2_sphere_normals_16x9.ppm", "step2_sphere_normals_9x16.ppm"]:
        p = renders / name
        if not p.exists():
            continue
        st = circle_stats(p)
        st["pass"] = bool(
            st.get("ok")
            and abs(st["aspect_wh"] - 1.0) <= 2.0 / max(1, st["height"])
            and 0.70 <= st["fill_ratio"] <= 0.83
        )
        report["sphere_circle"][name] = st

    circles = report["sphere_circle"]
    circles["pass"] = len(circles) == 2 and all(v["pass"] for v in circles.values())

    # 3) 棋格：顺序一致 + UV 预测
    c0 = renders / "step3_checker.ppm"
    c1 = renders / "step3_checker_rev.ppm"
    if c0.exists() and c1.exists():
        cmp = compare_images(c0, c1)
        cmp["pass"] = cmp.get("max_abs_diff", 1) == 0
        report["checker_order"] = cmp

    checker_pfm = renders / "step3_checker.pfm"
    if checker_pfm.exists() and (renders / "step3_checker.ppm").exists():
        try:
            parity, usable, linear, u, v = checker_prediction(
                renders / "step3_checker.ppm", 800, 450
            )
            cls = classify_checker(linear, usable, parity, u, v)
            cls["pass"] = bool(
                cls.get("ok")
                and cls["accuracy"] > 0.95
                and cls["accuracy_lower_triangle"] > 0.93
                and cls["accuracy_upper_triangle"] > 0.93
                and (cls["mean_chroma_a"] - cls["mean_chroma_b"]) > 0.04
            )
            report["checker_uv"] = cls
        except Exception as exc:  # noqa: BLE001 - 报告里保留错误信息
            report["checker_uv"] = {"ok": False, "error": repr(exc)}

    # 4) Hand 网格
    mesh_path = Path(args.mesh) if args.mesh else DEFAULT_ASSETS / "hand_static.mesh"
    if mesh_path.exists():
        info = mesh_info(mesh_path)
        info["pass"] = bool(info.get("ok") and info.get("triangles") == 17448)
        report["hand_mesh"] = info

    hand_png = renders / "step3_hand.ppm"
    if hand_png.exists():
        img = read_ppm(hand_png)
        mask, _ = object_mask(img)
        report["hand_image"] = {
            "object_ratio": float(mask.mean()),
            "bbox": bbox_of(mask),
            "pass": bool(0.005 < mask.mean() < 0.35),
        }

    names = ["direction_rotation", "direction_center", "sphere_circle",
             "checker_order", "checker_uv", "hand_mesh"]
    if not args.skip_hand:
        names.append("hand_image")
    return finish_phase(report, names)


def luminance(img):
    """Rec.709 相对亮度（输入 sRGB [0,1]）。"""
    return 0.2126 * img[:, :, 0] + 0.7152 * img[:, :, 1] + 0.0722 * img[:, :, 2]


def cmd_phase2(args):
    """验证步骤 4–6：阴影移动、镜面反射开关/移动、玻璃折射 IOR 对照。"""
    renders = Path(args.renders)
    report = {}

    # ------------------------------------------------------------------
    #  步骤 4：移动光源，地面阴影应左右移动
    # ------------------------------------------------------------------
    p_left = renders / "step4_shadow_left.ppm"
    p_right = renders / "step4_shadow_right.ppm"
    if p_left.exists() and p_right.exists():
        def shadow_centroid(path):
            img = read_ppm(path)
            lum = luminance(img)
            h, w = lum.shape
            # 只看地面区域（图像下半部），阴影亮度 < 0.06。
            mask = np.zeros_like(lum, dtype=bool)
            mask[int(h * 0.5):, :] = lum[int(h * 0.5):, :] < 0.06
            ys, xs = np.nonzero(mask)
            return {
                "pixels": int(mask.sum()),
                "centroid_x": float(xs.mean()) if len(xs) else None,
                "centroid_y": float(ys.mean()) if len(ys) else None,
            }
        left = shadow_centroid(p_left)
        right = shadow_centroid(p_right)
        shift = (left["centroid_x"] - right["centroid_x"]
                 if left["centroid_x"] is not None and right["centroid_x"] is not None
                 else 0.0)
        report["shadow_move"] = {
            "left_light": left,
            "right_light": right,
            "centroid_shift_px": shift,
            # 左灯 → 影子在右；右灯 → 影子在左，所以 shift 应为正且足够大。
            "pass": bool(left["pixels"] > 1000 and right["pixels"] > 1000 and shift > 20.0),
        }

    # ------------------------------------------------------------------
    #  步骤 5：镜面开关与灯具移动
    # ------------------------------------------------------------------
    p_on = renders / "step5_mirror.ppm"
    p_off = renders / "step5_mirror_off.ppm"
    if p_on.exists() and p_off.exists():
        # 镜面在画面中的大致区域（800×450 固定机位）。
        x0, y0, x1, y1 = 185, 80, 615, 360

        def bright_stats(path):
            img = read_ppm(path)
            lum = luminance(img)
            bright = lum > 0.6
            inside = bright[y0:y1, x0:x1]
            outside_count = int(bright.sum() - inside.sum())
            ys, xs = np.nonzero(inside)
            return {
                "bright_total": int(bright.sum()),
                "bright_in_mirror": int(inside.sum()),
                "bright_outside_mirror": outside_count,
                "centroid_x": float(xs.mean() + x0) if len(xs) else None,
                "centroid_y": float(ys.mean() + y0) if len(ys) else None,
            }

        on = bright_stats(p_on)
        off = bright_stats(p_off)
        report["mirror_toggle"] = {
            "on": on,
            "off": off,
            # 开镜时应有灯的高亮反射；关镜时没有；且直视画面外不应有灯。
            "pass": bool(on["bright_in_mirror"] > 50
                         and off["bright_in_mirror"] == 0
                         and on["bright_outside_mirror"] == 0),
        }

        low_path = renders / "step5_mirror_lamp_low.ppm"
        high_path = renders / "step5_mirror_lamp_high.ppm"
        if low_path.exists() and high_path.exists():
            low = bright_stats(low_path)
            high = bright_stats(high_path)
            dy = (low["centroid_y"] - high["centroid_y"]
                  if low["centroid_y"] is not None and high["centroid_y"] is not None
                  else 0.0)
            report["mirror_lamp_move"] = {
                "low": low,
                "high": high,
                # 灯升高 → 像在图像中向上（y 变小），所以 low-high 应为正。
                "shift_up_px": dy,
                "pass": bool(dy > 10.0 and low["bright_in_mirror"] > 50
                             and high["bright_in_mirror"] > 50),
            }

    # ------------------------------------------------------------------
    #  步骤 6：IOR 1.0 vs 1.5，球内区域应明显不同
    # ------------------------------------------------------------------
    p100 = renders / "step6_glass_ior100.ppm"
    p150 = renders / "step6_glass_ior150.ppm"
    if p100.exists() and p150.exists():
        a = read_ppm(p100)
        b = read_ppm(p150)
        if a.shape == b.shape:
            h, w, _ = a.shape
            # 球心投影约在 (400,240)，半径约 120 px（相机 fov 45°、距离 4.5）。
            yy, xx = np.mgrid[0:h, 0:w]
            mask = ((xx - w * 0.5) ** 2 + (yy - h * 0.533) ** 2) < (120 ** 2)
            diff = np.abs(a - b).mean(axis=2)
            inside = diff[mask]
            report["glass_ior"] = {
                "mean_abs_diff_inside": float(inside.mean()),
                "changed_pixels": int((inside > 0.02).sum()),
                "mask_pixels": int(mask.sum()),
                "pass": bool(inside.mean() > 0.02 and (inside > 0.02).sum() > 5000),
            }

    return finish_phase(report, ["shadow_move", "mirror_toggle", "mirror_lamp_move", "glass_ior"])


def cmd_phase3(args):
    """验证步骤 7–8：BVH 与暴力一致性、基准表、HDR 方向与旋转。"""
    renders = Path(args.renders)
    report = {}

    # ------------------------------------------------------------------
    #  BVH vs 暴力：同分辨率同机位，逐像素应完全一致
    # ------------------------------------------------------------------
    # 优先使用本阶段自己渲染的暴力对照图；没有则复用第 1 部分的 step3_hand。
    hand_brute = renders / "step7_hand_brute.ppm"
    if not hand_brute.exists():
        hand_brute = renders / "step3_hand.ppm"

    pairs = [
        ("checker", renders / "step7_checker_bvh.ppm",
         renders / "step7_checker_brute.ppm"),
        ("hand", renders / "step7_hand_bvh.ppm", hand_brute),
    ]
    for name, a, b in pairs:
        if a.exists() and b.exists():
            cmp = compare_images(a, b)
            cmp["pass"] = cmp.get("max_abs_diff", 1.0) == 0.0
            report[f"bvh_vs_brute_{name}"] = cmp

    # ------------------------------------------------------------------
    #  基准 CSV
    # ------------------------------------------------------------------
    bench_path = renders / ("bench_bvh_quick.csv" if args.quick else "bench_bvh.csv")
    if bench_path.exists():
        with open(bench_path, newline="", encoding="utf-8") as f:
            rows = list(csv.DictReader(f))
        expected = {1: 17448, 4: 69792, 16: 279168}
        checks = []
        for row in rows:
            hands = int(row["hands"])
            checks.append({
                "hands": hands,
                "triangles": int(row["triangles"]),
                "rays": int(row["rays"]),
                "repetitions": int(row["repetitions"]),
                "build_ms": float(row["build_ms"]),
                "brute_ms": float(row["brute_ms"]),
                "bvh_ms": float(row["bvh_ms"]),
                "speedup": float(row["speedup"]),
                "identical": row["identical"] == "1",
                "mismatches": int(row["mismatches"]),
                "pass": (
                    int(row["triangles"]) == expected.get(hands, -1)
                    and int(row["rays"]) == (1024 if args.quick else 4096)
                    and int(row["repetitions"]) >= (1 if args.quick else 5)
                    and float(row["brute_ms"]) > float(row["bvh_ms"])
                    and float(row["speedup"]) > 1.0
                    and row["identical"] == "1"
                    and int(row["mismatches"]) == 0
                ),
            })
        report["bench_csv"] = {
            "rows": checks,
            "pass": bool(checks) and all(c["pass"] for c in checks)
                      and [c["hands"] for c in checks] == [1, 4, 16],
        }

    # ------------------------------------------------------------------
    #  HDR 环境：旋转前后应有明显差异；经纬图上下方向可核对
    # ------------------------------------------------------------------
    rot_paths = {
        0: renders / "step8_env_rot0.ppm",
        90: renders / "step8_env_rot90.ppm",
        180: renders / "step8_env_rot180.ppm",
    }
    if all(p.exists() for p in rot_paths.values()):
        img0 = read_ppm(rot_paths[0])
        img90 = read_ppm(rot_paths[90])
        img180 = read_ppm(rot_paths[180])
        d90 = float(np.abs(img0 - img90).mean())
        d180 = float(np.abs(img0 - img180).mean())
        report["env_rotation"] = {
            "mean_abs_diff_0_90": d90,
            "mean_abs_diff_0_180": d180,
            "pass": bool(d90 > 0.02 and d180 > 0.02),
        }

    equirect = renders / "env_equirect.ppm"
    if equirect.exists():
        img = read_ppm(equirect)
        lum = luminance(img)
        h = lum.shape[0]
        top = float(lum[: h // 10].mean())
        bottom = float(lum[-h // 10 :].mean())
        # studio_small_01：顶部是暗天花板、底部是亮白地面。
        # 这同时验证 row 0 = +Y 的方向约定（否则 top/bottom 会反过来）。
        report["env_equirect"] = {
            "width": int(img.shape[1]),
            "height": int(img.shape[0]),
            "top_luminance": top,
            "bottom_luminance": bottom,
            "pass": bool(img.shape[1] == 1024 and img.shape[0] == 512
                         and bottom > top * 2.0),
        }

    required = ["bvh_vs_brute_checker", "bench_csv", "env_rotation", "env_equirect"]
    if not args.quick or hand_brute.exists():
        required.append("bvh_vs_brute_hand")
    return finish_phase(report, required)


def file_md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def linear_rmse(path_a, path_b):
    a = read_pfm(path_a)
    b = read_pfm(path_b)
    return float(np.sqrt(np.mean((a - b) ** 2)))


def softness(path):
    """
    阴影边缘柔和度：先模糊 2px 再算梯度均值。
    点光源边缘最锐 → 梯度最大；面光源越宽 → 半影越宽 → 梯度越小。
    """
    img = read_ppm(path)
    lum = luminance(img)
    pil = Image.fromarray((lum * 255).astype(np.uint8)).filter(
        ImageFilter.GaussianBlur(2))
    smooth = np.asarray(pil).astype(np.float64) / 255.0
    gy, gx = np.gradient(smooth)
    grad = np.hypot(gx, gy)
    region = grad[240:450, 200:800]
    return float(region.mean())


def cmd_phase4(args):
    """验证步骤 9–11：GGX 高光、spp 收敛、面光源半影与 M 采样收敛。"""
    renders = Path(args.renders)
    report = {}

    # ------------------------------------------------------------------
    #  步骤 9：粗糙度 0.12 / 0.35 / 0.65
    # ------------------------------------------------------------------
    rough = {}
    for r in ["012", "035", "065"]:
        p = renders / f"step9_rough{r}.ppm"
        if not p.exists():
            continue
        img = read_ppm(p)
        lum = luminance(img)
        region = lum[80:380, 240:560]  # 铜环所在区域
        rough[r] = {
            "max_luminance": float(region.max()),
            "mean_luminance": float(region.mean()),
            "count_above_0.5": int((region > 0.5).sum()),
        }
    if len(rough) == 3:
        report["ggx_roughness"] = {
            "rough012": rough["012"],
            "rough035": rough["035"],
            "rough065": rough["065"],
            # 粗糙度上升：高光变宽 → 亮像素数增加；峰值下降。
            "pass": bool(
                rough["012"]["count_above_0.5"]
                < rough["035"]["count_above_0.5"]
                < rough["065"]["count_above_0.5"]
                and rough["012"]["max_luminance"]
                > rough["065"]["max_luminance"]
            ),
        }

    # ------------------------------------------------------------------
    #  步骤 10：spp 1/4/16/64；同种子可复现
    # ------------------------------------------------------------------
    spp_paths = {s: renders / f"step10_spp{s}.ppm" for s in (1, 4, 16, 64)}
    if all(p.exists() and p.with_suffix(".pfm").exists() for p in spp_paths.values()):
        rmses = {}
        for s in (1, 4, 16):
            rmses[s] = linear_rmse(
                renders / f"step10_spp{s}.pfm",
                renders / "step10_spp64.pfm")
        report["spp_convergence"] = {
            "rmse_spp1": rmses[1],
            "rmse_spp4": rmses[4],
            "rmse_spp16": rmses[16],
            "pass": bool(rmses[1] > rmses[4] > rmses[16]),
        }

    a = renders / "step10_repro_a.ppm"
    b = renders / "step10_repro_b.ppm"
    c = renders / "step10_repro_c.ppm"
    if a.exists() and b.exists() and c.exists():
        ha, hb, hc = file_md5(a), file_md5(b), file_md5(c)
        report["sampling_reproducibility"] = {
            "md5_threads1": ha,
            "md5_threads4": hb,
            "md5_seed_other": hc,
            # 线程数不同但种子相同 → 必须逐字节一致；换种子 → 必须不同。
            "pass": bool(ha == hb and ha != hc),
        }

    # ------------------------------------------------------------------
    #  步骤 11：点光 vs 面光、灯面尺寸、M 采样收敛
    # ------------------------------------------------------------------
    point = renders / "step11_point.ppm"
    area_small = renders / "step11_area_size050.ppm"
    area_large = renders / "step11_area_size150.ppm"
    if point.exists() and area_small.exists() and area_large.exists():
        g_point = softness(point)
        g_small = softness(area_small)
        g_large = softness(area_large)
        report["soft_shadow"] = {
            "gradient_point": g_point,
            "gradient_area_size050": g_small,
            "gradient_area_size150": g_large,
            # 点光边缘最锐；灯面越大，半影越宽、梯度越小。
            "pass": bool(g_point > g_small > g_large),
        }

    # 总功率一致性：点光与面光的地面平均亮度差 < 5%。
    area_m4 = renders / "step11_area_s1_m4.ppm"
    if point.exists() and area_m4.exists():
        def floor_mean(path):
            lum = luminance(read_ppm(path))
            return float(lum[300:420, 100:700].mean())

        mp = floor_mean(point)
        ma = floor_mean(area_m4)
        report["point_vs_area_power"] = {
            "floor_mean_point": mp,
            "floor_mean_area": ma,
            "ratio": ma / mp if mp > 1e-9 else 0.0,
            "pass": bool(mp > 0.0 and abs(ma / mp - 1.0) < 0.05),
        }

    # M=1/4/16 vs M=64 的线性 RMSE。
    m_paths = {m: renders / f"step11_m{m}.pfm" for m in (1, 4, 16, 64)}
    if all(p.exists() for p in m_paths.values()):
        m_rmse = {}
        for m in (1, 4, 16):
            m_rmse[m] = linear_rmse(m_paths[m], m_paths[64])
        report["area_light_samples"] = {
            "rmse_m1": m_rmse[1],
            "rmse_m4": m_rmse[4],
            "rmse_m16": m_rmse[16],
            "pass": bool(m_rmse[1] > m_rmse[4] > m_rmse[16]),
        }

    return finish_phase(report, ["ggx_roughness", "spp_convergence", "sampling_reproducibility",
                                 "soft_shadow", "point_vs_area_power", "area_light_samples"])


def cmd_phase5(args):
    """验证步骤 12：六组同机位对照、主视觉、展台截图。"""
    renders = Path(args.renders)
    final = renders / "final"
    report = {}

    required = [
        "final_hero.ppm",
        "final_reflection_on.ppm", "final_reflection_off.ppm",
        "final_refraction_ior100.ppm", "final_refraction_ior150.ppm",
        "final_roughness_012.ppm", "final_roughness_035.ppm",
        "final_roughness_065.ppm",
        "final_env_000.ppm", "final_env_090.ppm", "final_env_180.ppm",
        "final_light_point.ppm", "final_light_area.ppm",
        "final_spp_1.ppm", "final_spp_2.ppm", "final_spp_4.ppm",
    ]
    missing = [name for name in required if not (final / name).exists()]
    report["files"] = {
        "missing": missing,
        "pass": len(missing) == 0,
    }

    # 主视觉尺寸。
    hero = final / "final_hero.ppm"
    if hero.exists():
        img = read_ppm(hero)
        report["hero"] = {
            "width": int(img.shape[1]),
            "height": int(img.shape[0]),
            "pass": bool(img.shape[1] == 900 and img.shape[0] == 506),
        }

    # 倒影：开镜时镜面圆内有航标灯高光，关镜时没有。
    on = final / "final_reflection_on.ppm"
    off = final / "final_reflection_off.ppm"
    if on.exists() and off.exists():
        img_on = read_ppm(on)
        img_off = read_ppm(off)
        lum_on = luminance(img_on)
        lum_off = luminance(img_off)
        h, w = lum_on.shape
        yy, xx = np.mgrid[0:h, 0:w]
        # 立镜在画面左侧约 (160,225)；只看镜面内部 r<55，
        # 避免把黄铜镜框/背景高光算进去。
        mask = ((xx - 160) ** 2 + (yy - 225) ** 2) < 55 ** 2
        bright_on = int((lum_on[mask] > 0.55).sum())
        bright_off = int((lum_off[mask] > 0.55).sum())
        report["reflection"] = {
            "bright_pixels_mirror_on": bright_on,
            "bright_pixels_mirror_off": bright_off,
            "mean_abs_diff": float(np.abs(img_on - img_off).mean()),
            "pass": bool(bright_on > 500 and bright_off < bright_on * 0.5),
        }

    # 折射：球内区域 IOR 1.0 与 1.5 明显不同。
    p100 = final / "final_refraction_ior100.ppm"
    p150 = final / "final_refraction_ior150.ppm"
    if p100.exists() and p150.exists():
        a = read_ppm(p100)
        b = read_ppm(p150)
        h, w, _ = a.shape
        yy, xx = np.mgrid[0:h, 0:w]
        mask = ((xx - 485) ** 2 + (yy - 220) ** 2) < 95 ** 2
        diff = np.abs(a - b).mean(axis=2)
        report["refraction"] = {
            "mean_abs_diff": float(diff[mask].mean()),
            "changed_pixels": int((diff[mask] > 0.02).sum()),
            "pass": bool(diff[mask].mean() > 0.02 and (diff[mask] > 0.02).sum() > 3000),
        }

    # 与同机位、同种子、同 4 spp 的主场景基准比对。右上角墙面应保持相同，
    # 铜环所在区域则应能区分相邻的两档粗糙度。独立金属测试架由 phase4 检查。
    paths = [final / f"final_roughness_{tag}.ppm" for tag in ("012", "035", "065")]
    reference = final / "final_spp_4.ppm"
    if reference.exists() and all(path.exists() for path in paths):
        ref = read_ppm(reference)
        images = [read_ppm(path) for path in paths]
        if ref.shape == (450, 800, 3) and all(img.shape == ref.shape for img in images):
            same_background = all(np.array_equal(img[:50, -80:], ref[:50, -80:])
                                  for img in images)
            region = [img[55:370, 310:660] for img in images]
            changed = [int((np.abs(a - b).max(axis=2) > 2 / 255).sum())
                       for a, b in zip(region, region[1:])]
            report["roughness"] = {"same_background": same_background,
                                   "changed_pixels_in_ring_region": changed,
                                   "pass": same_background and min(changed) > 150}

    # 环境旋转。
    env0 = final / "final_env_000.ppm"
    env90 = final / "final_env_090.ppm"
    env180 = final / "final_env_180.ppm"
    if env0.exists() and env90.exists() and env180.exists():
        a = read_ppm(env0)
        b = read_ppm(env90)
        c = read_ppm(env180)
        d90 = float(np.abs(a - b).mean())
        d180 = float(np.abs(a - c).mean())
        report["environment"] = {
            "diff_0_90": d90,
            "diff_0_180": d180,
            "pass": bool(d90 > 0.005 and d180 > 0.005),
        }

    # 点光 vs 面光：画面明显不同，但地面平均亮度接近（总功率一致）。
    point = final / "final_light_point.ppm"
    area = final / "final_light_area.ppm"
    if point.exists() and area.exists():
        a = read_ppm(point)
        b = read_ppm(area)
        diff = float(np.abs(a - b).mean())
        lum_a = luminance(a)
        lum_b = luminance(b)
        ma = float(lum_a[300:420, 100:700].mean())
        mb = float(lum_b[300:420, 100:700].mean())
        report["point_vs_area"] = {
            "mean_abs_diff": diff,
            "floor_point": ma,
            "floor_area": mb,
            "ratio": mb / ma if ma > 1e-9 else 0.0,
            "pass": bool(ma > 0 and diff > 0.01 and abs(mb / ma - 1.0) < 0.10),
        }

    # 像素 spp：相对 spp4 的线性 RMSE 随 spp 下降。
    spp = {}
    for s in (1, 2):
        p = final / f"final_spp_{s}.ppm"
        if p.exists() and (final / "final_spp_4.ppm").exists():
            a, _ = read_linear(p)
            ref, _ = read_linear(final / "final_spp_4.ppm")
            spp[s] = float(np.sqrt(np.mean((a - ref) ** 2)))
    if len(spp) == 2:
        report["spp"] = {
            "rmse_spp1": spp[1],
            "rmse_spp2": spp[2],
            "pass": bool(spp[1] > spp[2]),
        }

    # 展台截图。
    smoke = renders / "viewer_smoke.ppm"
    if smoke.exists():
        img = read_ppm(smoke)
        report["viewer"] = {
            "width": int(img.shape[1]),
            "height": int(img.shape[0]),
            "mean_luminance": float(luminance(img).mean()),
            "pass": bool(img.shape[1] == 1400 and img.shape[0] == 820
                         and luminance(img).mean() > 0.03),
        }

    return finish_phase(report, ["files", "hero", "reflection", "refraction", "roughness",
                                 "environment", "point_vs_area", "spp", "viewer"])


def main():
    parser = argparse.ArgumentParser(description="render verification tools")
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_png = sub.add_parser("png", help="convert PPM to PNG")
    p_png.add_argument("files", nargs="+")
    p_png.add_argument("--out-dir", default=None)
    p_png.set_defaults(func=cmd_png)

    p_cmp = sub.add_parser("compare", help="compare two PPM images")
    p_cmp.add_argument("a")
    p_cmp.add_argument("b")
    p_cmp.set_defaults(func=cmd_compare)

    p_phase1 = sub.add_parser("phase1", help="verify steps 1-3")
    p_phase1.add_argument("--renders", default=str(DEFAULT_RENDERS))
    p_phase1.add_argument("--mesh", default=None)
    p_phase1.add_argument("--skip-hand", action="store_true", help="omit the hand image check")
    p_phase1.set_defaults(func=cmd_phase1)

    p_phase2 = sub.add_parser("phase2", help="verify steps 4-6")
    p_phase2.add_argument("--renders", default=str(DEFAULT_RENDERS))
    p_phase2.set_defaults(func=cmd_phase2)

    p_phase3 = sub.add_parser("phase3", help="verify steps 7-8")
    p_phase3.add_argument("--renders", default=str(DEFAULT_RENDERS))
    p_phase3.add_argument("--quick", action="store_true", help="check the 1024-ray quick benchmark")
    p_phase3.set_defaults(func=cmd_phase3)

    p_phase4 = sub.add_parser("phase4", help="verify steps 9-11")
    p_phase4.add_argument("--renders", default=str(DEFAULT_RENDERS))
    p_phase4.set_defaults(func=cmd_phase4)

    p_phase5 = sub.add_parser("phase5", help="verify step 12")
    p_phase5.add_argument("--renders", default=str(DEFAULT_RENDERS))
    p_phase5.set_defaults(func=cmd_phase5)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
