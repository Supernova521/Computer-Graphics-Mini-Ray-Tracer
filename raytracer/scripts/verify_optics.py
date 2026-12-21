#!/usr/bin/env python3
# ============================================================================
#  scripts/verify_optics.py -- image and numeric checks for Steps 13-16
# ============================================================================
#  Reads the products under renders/extension/step13..step16, checks the
#  acceptance conditions, writes JSON/Markdown reports, and makes contact sheets.
#  Requires: numpy, Pillow, and the helper module scripts/verify.py.
# ============================================================================

import argparse
import csv
import json
import math
import sys
from datetime import datetime
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageOps

SCRIPTS = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))

import verify as v  # noqa: E402

LUM = np.array([0.2126, 0.7152, 0.0722], dtype=np.float64)

# Scene constants matching rt/scenes.h and rt/night_scene.h.
GLASS_CAMERA_POS = np.array([0.4, 2.45, 4.7])
GLASS_CAMERA_TARGET = np.array([0.0, 1.05, 0.0])
GLASS_CENTER = np.array([0.0, 1.05, 0.0])
GLASS_RADIUS = 0.75
GLASS_VFOV = 36.0
GLASS_LIGHT_POS = np.array([2.4, 3.4, 2.2])
GLASS_IOR = 1.5

NIGHT_CAMERA_POS = np.array([0.1, 2.0, 6.25])
NIGHT_CAMERA_TARGET = np.array([0.0, 1.14, -0.05])
NIGHT_VFOV = 31.0

# Selected Step 15 parameters.
NIGHT_BRASS = {
    "outer-ring-brass": 0.30,
    "inner-ring-brass": 0.12,
    "base-brass": 0.55,
    "mirror-frame-brass": 0.30,
}
BLUE_SIGMA = np.array([0.38, 0.11, 0.045])
AMBER_SIGMA = np.array([0.045, 0.12, 0.40])


class Report:
    def __init__(self):
        self.checks = []
        self.metrics = {}

    def check(self, name, passed, required=True, **details):
        self.checks.append({
            "name": name,
            "pass": bool(passed),
            "required": bool(required),
            **details,
        })
        status = "PASS" if passed else ("FAIL" if required else "WARN")
        print(f"[{status}] {name}")
        if details:
            print("       " + json.dumps(pretty(details), ensure_ascii=False))

    def metric(self, name, value):
        self.metrics[name] = value

    def overall_pass(self):
        return all(c["pass"] for c in self.checks if c["required"])

    def write(self, extension_root):
        generated = datetime.now().astimezone().isoformat(timespec="seconds")
        payload = {
            "generated": generated,
            "overall_pass": self.overall_pass(),
            "checks": self.checks,
            "metrics": self.metrics,
            "selected_parameters": {
                "step15_brass_roughness": NIGHT_BRASS,
                "step15_brass_metallic": 1.0,
                "step15_brass_specular_scale": 1.0,
                "step14_glass_presets": {
                    "blue": BLUE_SIGMA.tolist(),
                    "amber": AMBER_SIGMA.tolist(),
                    "clear": [0.0, 0.0, 0.0],
                },
                "step16_lighting_source": "rt/night_scene.h NightLightingPreset",
                "step16_final_lighting": {
                    "main_center": [-2.7, 4.5, 3.0],
                    "main_size": [2.2, 1.6],
                    "main_power": 600.0,
                    "main_color": [1.0, 0.86, 0.70],
                    "cold_fill_position": [2.7, 3.8, 3.7],
                    "cold_fill_intensity": [6.5, 11.0, 18.0],
                    "beacon_fill_position": [-3.10, 1.80, 2.95],
                    "beacon_fill_intensity": [2.2, 1.0, 0.28],
                    "back_fill_position": [-6.2, 3.0, 5.0],
                    "back_fill_intensity": [4.0, 8.0, 14.0],
                    "ambient_color": [0.018, 0.014, 0.008],
                    "environment_intensity": 0.75,
                    "exposure": 1.0,
                },
            },
        }
        (extension_root / "optics_report.json").write_text(
            json.dumps(payload, indent=2, ensure_ascii=False), encoding="utf-8")
        lines = [
            "# Steps 13-16 optics verification",
            "",
            f"Generated: {generated}",
            "",
            f"Overall: **{'PASS' if self.overall_pass() else 'FAIL'}**",
            "",
            "| Check | Result |",
            "|---|---|",
        ]
        for c in self.checks:
            status = "PASS" if c["pass"] else ("FAIL" if c["required"] else "WARN")
            lines.append(f"| {c['name']} | {status} |")
        lines += ["", "## Selected parameters", ""]
        lines.append(
            "- Step 15 brass: pure metal (metallic=1, specularScale=1), "
            "roughness " + ", ".join(
                f"{k}={v}" for k, v in NIGHT_BRASS.items()))
        lines.append("- Step 14 glass: clear=(0,0,0), blue=(0.38,0.11,0.045), "
                     "amber=(0.045,0.12,0.40) per unit length.")
        lines += ["", "## Key metrics", "", "```json",
                  json.dumps(pretty(self.metrics), indent=2,
                             ensure_ascii=False), "```", ""]
        (extension_root / "optics_report.md").write_text(
            "\n".join(lines), encoding="utf-8")


def pretty(value):
    if isinstance(value, dict):
        return {k: pretty(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [pretty(v) for v in value]
    if isinstance(value, (np.floating, np.integer)):
        return value.item()
    return value


def linear_lum(img):
    return img @ LUM


def srgb_lum(img):
    return img @ LUM


def mean_abs_diff(a, b):
    return float(np.mean(np.abs(a - b)))


def read_pfm(path):
    return v.read_pfm(path).astype(np.float64)


def read_ppm(path):
    return v.read_ppm(path)


def project_point(point, pos, target, width, height, vfov):
    cam_pos, forward, right, up, half_w, half_h = v.camera_basis(
        list(pos), list(target), width, height, vfov)
    rel = np.asarray(point, dtype=np.float64) - cam_pos
    z = float(np.dot(rel, forward))
    if z <= 1e-9:
        return None
    sx = float(np.dot(rel, right)) / z / half_w
    sy = float(np.dot(rel, up)) / z / half_h
    return ((sx + 1.0) * 0.5 * width, (1.0 - sy) * 0.5 * height)


def pixel_ray(x, y, width, height, pos, target, vfov):
    cam_pos, forward, right, up, half_w, half_h = v.camera_basis(
        list(pos), list(target), width, height, vfov)
    sx = ((x + 0.5) / width) * 2.0 - 1.0
    sy = 1.0 - ((y + 0.5) / height) * 2.0
    direction = forward + right * (sx * half_w) + up * (sy * half_h)
    return direction / np.linalg.norm(direction)


def sphere_impact_parameter(direction, origin, center):
    rel = center - origin
    return float(np.linalg.norm(np.cross(rel, direction)))


def dielectric_chord(impact, radius, ior):
    ratio = impact / (radius * ior)
    if ratio >= 1.0:
        return 0.0
    return 2.0 * radius * math.sqrt(max(0.0, 1.0 - ratio * ratio))


def patch_mean(img, x, y, radius=3, fractional=False):
    h, w = img.shape[:2]
    cx = int(round(x))
    cy = int(round(y))
    x0 = max(0, cx - radius)
    x1 = min(w, cx + radius + 1)
    y0 = max(0, cy - radius)
    y1 = min(h, cy + radius + 1)
    return img[y0:y1, x0:x1].mean(axis=(0, 1))


def load_font(size=17):
    for name in ("arial.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def contact_sheet(items, out_path, cols=2, cell_w=480, cell_h=300,
                  title="", title_height=34):
    pad = 10
    label_h = 28
    rows = max(1, math.ceil(len(items) / cols))
    width = cols * cell_w + (cols + 1) * pad
    height = title_height + rows * (cell_h + label_h + pad) + pad
    sheet = Image.new("RGB", (width, height), (16, 19, 26))
    draw = ImageDraw.Draw(sheet)
    font = load_font(17)
    small = load_font(14)
    if title:
        draw.text((pad, 8), title, fill=(230, 233, 240), font=font)
    for index, (path, label) in enumerate(items):
        row = index // cols
        col = index % cols
        x = pad + col * (cell_w + pad)
        y = title_height + pad + row * (cell_h + label_h + pad)
        draw.text((x, y), label, fill=(205, 213, 225), font=small)
        image_y = y + label_h
        if Path(path).exists():
            image = Image.open(path).convert("RGB")
            image = ImageOps.contain(image, (cell_w, cell_h),
                                     Image.Resampling.LANCZOS)
            ox = x + (cell_w - image.width) // 2
            oy = image_y + (cell_h - image.height) // 2
            sheet.paste(image, (ox, oy))
        else:
            draw.text((x + 8, image_y + 8), "missing", fill=(240, 120, 120),
                      font=small)
    sheet.save(out_path)


def make_crops(final_ppm, out_dir):
    image = Image.open(final_ppm).convert("RGB")
    boxes = {
        "step16_crop_ring": (330, 70, 670, 420),
        "step16_crop_mirror": (90, 120, 320, 390),
        "step16_crop_shadow": (240, 310, 660, 450),
    }
    outputs = {}
    for name, box in boxes.items():
        crop = image.crop(box)
        # 2x for readability; nearest-neighbour keeps the source pixels honest.
        crop = crop.resize((crop.width * 2, crop.height * 2),
                           Image.Resampling.NEAREST)
        path = out_dir / (name + ".png")
        crop.save(path)
        outputs[name] = path
    return outputs


def check_step13(report, root):
    step = root / "step13"
    names = ["step13_no_sphere", "step13_binary", "step13_ior100",
             "step13_ior150"]
    missing = [n for n in names if not (step / (n + ".ppm")).exists()
               or not (step / (n + ".pfm")).exists()]
    report.check("step13.files", not missing, missing=missing)
    if missing:
        return
    no_sphere = read_pfm(step / "step13_no_sphere.pfm")
    ior100 = read_pfm(step / "step13_ior100.pfm")
    ior150 = read_pfm(step / "step13_ior150.pfm")
    binary = read_pfm(step / "step13_binary.pfm")
    diff100 = np.abs(no_sphere - ior100)
    report.metric("step13_no_sphere_vs_ior100", {
        "max_abs_diff": float(diff100.max()),
        "rmse": float(np.sqrt(np.mean(diff100 ** 2))),
    })
    report.check("step13.ior1_matches_no_sphere",
                 float(diff100.max()) <= 5e-5,
                 max_abs_diff=float(diff100.max()),
                 tolerance=5e-5)

    # Shadow center: the point-light ray through the sphere center hits the
    # table at y=0. A camera ray to that point should see 0.96^2 = 0.9216.
    light = GLASS_LIGHT_POS
    center = GLASS_CENTER
    s = float(center[1] / (light[1] - center[1]))
    shadow_point = center + s * (center - light)
    h, w = no_sphere.shape[:2]
    projected = project_point(shadow_point, GLASS_CAMERA_POS,
                              GLASS_CAMERA_TARGET, w, h, GLASS_VFOV)
    px, py = projected
    patch_no = patch_mean(no_sphere, px, py, radius=3)
    patch_150 = patch_mean(ior150, px, py, radius=3)
    patch_binary = patch_mean(binary, px, py, radius=3)
    ratio = patch_150 / np.maximum(patch_no, 1e-12)
    report.metric("step13_shadow_probe", {
        "world_point": [float(x) for x in shadow_point],
        "pixel": [float(px), float(py)],
        "no_sphere_rgb": [float(x) for x in patch_no],
        "ior150_rgb": [float(x) for x in patch_150],
        "ior150_ratio": [float(x) for x in ratio],
        "binary_rgb": [float(x) for x in patch_binary],
    })
    report.check("step13.ior15_normal_incidence_transmission",
                 bool(np.max(np.abs(ratio - 0.9216)) <= 2e-3),
                 expected=0.9216,
                 measured=[float(x) for x in ratio],
                 tolerance=2e-3)
    report.check("step13.binary_shadow_is_black",
                 float(np.max(patch_binary)) <= 1e-5,
                 measured_max=float(np.max(patch_binary)))

    diff_binary_transmissive = mean_abs_diff(
        read_ppm(step / "step13_binary.ppm"),
        read_ppm(step / "step13_ior150.ppm"))
    report.metric("step13_binary_vs_transmissive_mean_abs_diff",
                  diff_binary_transmissive)
    report.check("step13.transmissive_changes_shadow",
                 diff_binary_transmissive > 0.005,
                 mean_abs_diff=diff_binary_transmissive)
    report.check("step13.no_sphere_is_visible",
                 float(no_sphere.mean()) > 0.05,
                 mean_linear=float(no_sphere.mean()))

    contact_sheet([
        (step / "step13_no_sphere.ppm", "No sphere (geometry omitted)"),
        (step / "step13_binary.ppm", "Binary shadow, IOR 1.5"),
        (step / "step13_ior100.ppm", "IOR 1.0, transmissive"),
        (step / "step13_ior150.ppm", "IOR 1.5, transmissive"),
    ], step / "step13_contact.png", cols=2, cell_w=560, cell_h=315,
        title="Step 13: glass transmission shadow")


def check_step14(report, root):
    step = root / "step14"
    names = ["step14_clear", "step14_blue", "step14_amber"]
    missing = [n for n in names if not (step / (n + ".ppm")).exists()
               or not (step / (n + ".pfm")).exists()]
    report.check("step14.files", not missing, missing=missing)
    if missing:
        return
    clear = read_pfm(step / "step14_clear.pfm")
    images = {
        "blue": read_pfm(step / "step14_blue.pfm"),
        "amber": read_pfm(step / "step14_amber.pfm"),
    }
    h, w = clear.shape[:2]

    center_points = []
    for x in (w // 2 - 1, w // 2):
        for y in (h // 2 - 1, h // 2):
            center_points.append((x, y))

    # Pick a symmetric horizontal pair whose mean b/R is close to 0.65.
    y_top, y_bottom = h // 2 - 1, h // 2
    target = 0.65
    best = None
    for left in range(w // 2 - 1, 1, -1):
        right = w - 1 - left
        points = [(left, y_top), (right, y_top),
                  (left, y_bottom), (right, y_bottom)]
        ratios = []
        for x, y in points:
            direction = pixel_ray(x, y, w, h, GLASS_CAMERA_POS,
                                  GLASS_CAMERA_TARGET, GLASS_VFOV)
            b = sphere_impact_parameter(direction, GLASS_CAMERA_POS,
                                        GLASS_CENTER)
            ratios.append(b / GLASS_RADIUS)
        mean_ratio = float(np.mean(ratios))
        if best is None or abs(mean_ratio - target) < abs(best[1] - target):
            best = (points, mean_ratio)
        if mean_ratio > target + 0.05:
            break
    edge_points, edge_impact_ratio = best

    def point_data(points):
        rows = []
        for x, y in points:
            direction = pixel_ray(x, y, w, h, GLASS_CAMERA_POS,
                                  GLASS_CAMERA_TARGET, GLASS_VFOV)
            b = sphere_impact_parameter(direction, GLASS_CAMERA_POS,
                                        GLASS_CENTER)
            rows.append((x, y, b, dielectric_chord(b, GLASS_RADIUS, GLASS_IOR)))
        return rows

    def measured_ratio(points, image):
        samples = []
        for x, y in points:
            samples.append(image[y, x] / np.maximum(clear[y, x], 1e-12))
        return np.mean(samples, axis=0)

    center_data = point_data(center_points)
    edge_data = point_data(edge_points)
    center_chord = float(np.mean([d[3] for d in center_data]))
    edge_chord = float(np.mean([d[3] for d in edge_data]))
    report.metric("step14_geometry", {
        "center_impact_over_radius": float(np.mean(
            [d[2] / GLASS_RADIUS for d in center_data])),
        "center_chord": center_chord,
        "edge_impact_over_radius": edge_impact_ratio,
        "edge_chord": edge_chord,
        "radius": GLASS_RADIUS,
        "ior": GLASS_IOR,
    })
    report.check("step14.center_is_thicker_than_edge",
                 center_chord > edge_chord + 0.05,
                 center_chord=center_chord, edge_chord=edge_chord)

    for label, sigma in (("blue", BLUE_SIGMA), ("amber", AMBER_SIGMA)):
        measured = {}
        predicted = {}
        for where, data in (("center", center_data), ("edge", edge_data)):
            points = [(x, y) for x, y, _, _ in data]
            meas = measured_ratio(points, images[label])
            pred = np.mean(
                [np.exp(-sigma * chord) for _, _, _, chord in data], axis=0)
            measured[where] = [float(x) for x in meas]
            predicted[where] = [float(x) for x in pred]
        max_rel = 0.0
        for where in ("center", "edge"):
            m = np.asarray(measured[where])
            p = np.asarray(predicted[where])
            max_rel = max(max_rel, float(np.max(np.abs(m - p) / p)))
        report.metric("step14_" + label, {
            "center_measured": measured["center"],
            "center_predicted": predicted["center"],
            "edge_measured": measured["edge"],
            "edge_predicted": predicted["edge"],
            "max_relative_error": max_rel,
        })
        report.check(f"step14.{label}_matches_beer_lambert",
                     max_rel <= 0.03,
                     max_relative_error=max_rel,
                     center_measured=measured["center"],
                     edge_measured=measured["edge"])
    blue_center = np.asarray(report.metrics["step14_blue"]["center_measured"])
    amber_center = np.asarray(report.metrics["step14_amber"]["center_measured"])
    report.check("step14.blue_absorbs_red_most",
                 bool(blue_center[0] < blue_center[1] < blue_center[2]),
                 transmitted_rgb=[float(x) for x in blue_center])
    report.check("step14.amber_absorbs_blue_most",
                 bool(amber_center[2] < amber_center[1] < amber_center[0]),
                 transmitted_rgb=[float(x) for x in amber_center])

    contact_sheet([
        (step / "step14_clear.ppm", "Clear glass"),
        (step / "step14_blue.ppm", "Light blue: red absorbed most"),
        (step / "step14_amber.ppm", "Amber: blue absorbed most"),
    ], step / "step14_contact.png", cols=3, cell_w=480, cell_h=270,
        title="Step 14: glass absorption presets (IOR 1.5)")


def check_step15(report, root):
    step = root / "step15"
    required = [
        "step15_brass_r012", "step15_brass_r030", "step15_brass_r055",
        "step15_brass_legacy_r030", "step15_brass_direct_r030",
        "step15_brass_env_r030", "step15_night_direct",
        "step15_night_env", "step15_night_composite",
    ]
    missing = [n for n in required if not (step / (n + ".ppm")).exists()
               or not (step / (n + ".pfm")).exists()]
    report.check("step15.files", not missing, missing=missing)
    if missing:
        return

    roi = (slice(130, 370), slice(230, 580))  # covers the torus close-up
    coverage = {}
    for tag, roughness in (("012", 0.12), ("030", 0.30), ("055", 0.55)):
        srgb = read_ppm(step / f"step15_brass_r{tag}.ppm")
        linear = read_pfm(step / f"step15_brass_r{tag}.pfm")
        lum = srgb_lum(srgb)
        count = int(np.count_nonzero(lum[roi] > 0.65))
        coverage[tag] = {
            "roughness": roughness,
            "coverage_above_0.65": count / lum[roi].size,
            "pixels_above_0.65": count,
            "roi_pixels": int(lum[roi].size),
            "max_linear_luminance": float(linear_lum(linear)[roi].max()),
        }
    legacy_srgb = read_ppm(step / "step15_brass_legacy_r030.ppm")
    legacy_lum = srgb_lum(legacy_srgb)
    legacy_count = int(np.count_nonzero(legacy_lum[roi] > 0.65))
    legacy = {
        "roughness": 0.30,
        "metallic": 0.0,
        "specular_scale": 0.12,
        "coverage_above_0.65": legacy_count / legacy_lum[roi].size,
        "pixels_above_0.65": legacy_count,
    }
    report.metric("step15_highlight_coverage", {
        "pure_r012": coverage["012"],
        "pure_r030": coverage["030"],
        "pure_r055": coverage["055"],
        "legacy_r030": legacy,
        "roi": "x=230..580, y=130..370 of 800x450",
        "threshold": "sRGB luminance > 0.65",
    })
    report.check("step15.roughness_broadens_highlights",
                 coverage["012"]["pixels_above_0.65"]
                 < coverage["030"]["pixels_above_0.65"]
                 < coverage["055"]["pixels_above_0.65"],
                 pixels=[coverage[t]["pixels_above_0.65"]
                         for t in ("012", "030", "055")])
    report.check("step15.pure_metal_beats_legacy_blowout",
                 legacy["pixels_above_0.65"] > coverage["030"]["pixels_above_0.65"],
                 legacy_pixels=legacy["pixels_above_0.65"],
                 pure_pixels=coverage["030"]["pixels_above_0.65"])

    direct = read_pfm(step / "step15_brass_direct_r030.pfm")
    env = read_pfm(step / "step15_brass_env_r030.pfm")
    composite = read_pfm(step / "step15_brass_r030.pfm")
    env_contribution = float(np.mean((composite - direct)[roi]))
    direct_contribution = float(np.mean((composite - env)[roi]))
    report.metric("step15_brass_split_r030", {
        "mean_direct_contribution_in_roi": direct_contribution,
        "mean_environment_contribution_in_roi": env_contribution,
        "direct_vs_composite_mean_abs_diff": mean_abs_diff(direct, composite),
        "env_vs_composite_mean_abs_diff": mean_abs_diff(env, composite),
    })
    report.check("step15.direct_and_environment_both_contribute",
                 direct_contribution > 0.002 and env_contribution > 0.002,
                 direct_contribution=direct_contribution,
                 environment_contribution=env_contribution)

    night_direct = read_pfm(step / "step15_night_direct.pfm")
    night_env = read_pfm(step / "step15_night_env.pfm")
    night_comp = read_pfm(step / "step15_night_composite.pfm")
    report.metric("step15_night_split", {
        "direct_vs_composite_mean_abs_diff": mean_abs_diff(night_direct, night_comp),
        "env_vs_composite_mean_abs_diff": mean_abs_diff(night_env, night_comp),
    })
    report.check("step15.night_split_images_differ",
                 mean_abs_diff(night_direct, night_comp) > 0.003
                 and mean_abs_diff(night_env, night_comp) > 0.003,
                 direct_vs_composite=mean_abs_diff(night_direct, night_comp),
                 env_vs_composite=mean_abs_diff(night_env, night_comp))

    contact_sheet([
        (step / "step15_brass_r012.ppm", "Pure metal roughness 0.12"),
        (step / "step15_brass_r030.ppm", "Pure metal roughness 0.30"),
        (step / "step15_brass_r055.ppm", "Pure metal roughness 0.55"),
        (step / "step15_brass_legacy_r030.ppm",
         "Legacy brass: metallic 0, specularScale 0.12"),
    ], step / "step15_brass_contact.png", cols=2, cell_w=560, cell_h=315,
        title="Step 15: pure GGX brass vs legacy parameters")
    contact_sheet([
        (step / "step15_brass_direct_r030.ppm", "Direct light only"),
        (step / "step15_brass_env_r030.ppm", "HDR environment reflection only"),
        (step / "step15_brass_r030.ppm", "Composite"),
    ], step / "step15_split_contact.png", cols=3, cell_w=480, cell_h=270,
        title="Step 15: direct light / environment / composite")
    contact_sheet([
        (step / "step15_night_direct.ppm", "Night scene: direct lights only"),
        (step / "step15_night_env.ppm", "Night scene: environment only"),
        (step / "step15_night_composite.ppm", "Night scene: composite"),
    ], step / "step15_night_split.png", cols=3, cell_w=480, cell_h=270,
        title="Step 15: selected brass parameters in the night scene")


def check_step16(report, root):
    step = root / "step16"
    required = [
        "step16_main_only", "step16_main_plus_fill", "step16_final",
        "step16_fill_only", "step16_beacon_only", "step16_beacon_off",
        "step16_back_only", "step16_power_025", "step16_power_050",
        "step16_power_100", "step16_size_075", "step16_size_100",
        "step16_size_150", "step16_ior100",
    ]
    missing = [n for n in required if not (step / (n + ".ppm")).exists()
               or not (step / (n + ".pfm")).exists()]
    report.check("step16.files", not missing, missing=missing)
    if missing:
        return

    main = read_pfm(step / "step16_main_only.pfm")
    mainfill = read_pfm(step / "step16_main_plus_fill.pfm")
    final = read_pfm(step / "step16_final.pfm")
    main_srgb = read_ppm(step / "step16_main_only.ppm")
    mainfill_srgb = read_ppm(step / "step16_main_plus_fill.ppm")
    final_srgb = read_ppm(step / "step16_final.ppm")
    mirror_roi = (slice(150, 350), slice(120, 290))
    report.metric("step16_light_steps", {
        "main_to_mainfill_mean_abs_diff": mean_abs_diff(main, mainfill),
        "mainfill_to_final_mean_abs_diff": mean_abs_diff(mainfill, final),
        "final_minus_mainfill_mirror_mean_lum": float(
            (srgb_lum(final_srgb) - srgb_lum(mainfill_srgb))[mirror_roi].mean()),
    })
    report.check("step16.cold_fill_changes_image",
                 mean_abs_diff(main, mainfill) > 0.004,
                 mean_abs_diff=mean_abs_diff(main, mainfill))
    report.check("step16.final_lights_change_mirror_region",
                 mean_abs_diff(mainfill, final) > 0.004
                 and float((srgb_lum(final_srgb) - srgb_lum(mainfill_srgb))[
                     mirror_roi].mean()) > 0.005,
                 mean_abs_diff=mean_abs_diff(mainfill, final),
                 mirror_delta=float((srgb_lum(final_srgb) - srgb_lum(
                     mainfill_srgb))[mirror_roi].mean()))

    lum = srgb_lum(final_srgb)
    core = lum[212:240, 186:208].mean()
    pole = lum[250:278, 190:199].mean()
    bg = lum[250:270, 160:176].mean()
    report.metric("step16_mirror_regions", {
        "beacon_core_luminance": float(core),
        "pole_luminance": float(pole),
        "blue_wall_luminance": float(bg),
        "pole_over_wall": float(pole / max(bg, 1e-9)),
        "mirror_roi_mean_luminance": float(lum[mirror_roi].mean()),
    })
    report.check("step16.mirror_core_wall_and_pole_are_distinct",
                 core > bg * 1.15 and pole < bg * 0.65,
                 core=float(core), wall=float(bg), pole=float(pole))

    beacon_on = read_ppm(step / "step16_beacon_only.ppm")
    beacon_off = read_ppm(step / "step16_beacon_off.ppm")
    beacon_diff = np.abs(beacon_on - beacon_off).mean(axis=2)
    report.metric("step16_beacon_fill", {
        "mean_abs_diff": float(beacon_diff.mean()),
        "pixels_above_0.01": int(np.count_nonzero(beacon_diff > 0.01)),
        "mean_luminance_on": float(srgb_lum(beacon_on).mean()),
        "mean_luminance_off": float(srgb_lum(beacon_off).mean()),
    })
    report.check("step16.beacon_fill_is_not_self_occluded",
                 float(beacon_diff.mean()) > 0.001
                 and int(np.count_nonzero(beacon_diff > 0.01)) > 200,
                 mean_abs_diff=float(beacon_diff.mean()),
                 bright_pixels=int(np.count_nonzero(beacon_diff > 0.01)))

    power_means = {}
    for tag in ("025", "050", "100"):
        img = read_pfm(step / f"step16_power_{tag}.pfm")
        power_means[tag] = float(linear_lum(img).mean())
    report.metric("step16_power_sweep_mean_linear_luminance", power_means)
    report.check("step16.power_increases_brightness",
                 power_means["025"] < power_means["050"] < power_means["100"],
                 means=power_means)

    size_means = {}
    for tag in ("075", "100", "150"):
        img = read_pfm(step / f"step16_size_{tag}.pfm")
        size_means[tag] = float(linear_lum(img).mean())
    report.metric("step16_size_sweep_mean_linear_luminance", size_means)
    report.check("step16.size_changes_shadow_image",
                 mean_abs_diff(read_pfm(step / "step16_size_075.pfm"),
                               read_pfm(step / "step16_size_150.pfm")) > 0.002,
                 mean_size_075=size_means["075"],
                 mean_size_150=size_means["150"])

    # Le*A must stay constant while the lamp area changes. Read the values
    # printed by the renderer and stored by run_extension_optics.ps1.
    csv_path = root / "renders.csv"
    csv_ok = csv_path.exists()
    report.check("step16.renders_csv_exists", csv_ok)
    le_a = {}
    le = {}
    if csv_ok:
        with open(csv_path, newline="", encoding="utf-8-sig") as handle:
            rows = {row["name"]: row for row in csv.DictReader(handle)}
        for name in ("step16_power_100", "step16_size_075",
                     "step16_size_100", "step16_size_150"):
            row = rows.get(name)
            if row and row.get("LeA_r"):
                le_a[name] = [float(row["LeA_r"]), float(row["LeA_g"]),
                              float(row["LeA_b"])]
                le[name] = [float(row["Le_r"]), float(row["Le_g"]),
                            float(row["Le_b"])]
        same_power = False
        if len(le_a) == 4:
            baseline = np.array(le_a["step16_size_100"])
            same_power = all(
                np.allclose(np.array(le_a[name]), baseline, atol=0.02)
                for name in le_a)
        report.metric("step16_le_a", {"le": le, "le_a": le_a})
        report.check("step16.Le_times_area_invariant",
                     same_power,
                     le_a=le_a)
        report.check("step16.Le_decreases_when_area_grows",
                     "step16_size_075" in le
                     and "step16_size_150" in le
                     and le["step16_size_075"][0] > le["step16_size_100"][0]
                     > le["step16_size_150"][0],
                     le=le)

    ior100 = read_pfm(step / "step16_ior100.pfm")
    sphere_roi = (slice(80, 390), slice(330, 680))
    diff = np.abs(final - ior100)
    report.metric("step16_ior100_vs_final", {
        "mean_abs_diff": float(diff.mean()),
        "sphere_region_mean_abs_diff": float(diff[sphere_roi].mean()),
        "sphere_region_changed_fraction": float(
            np.count_nonzero(diff[sphere_roi].max(axis=2) > 0.01)
            / (diff[sphere_roi].shape[0] * diff[sphere_roi].shape[1])),
    })
    report.check("step16.ior100_comparison_changes_glass_region",
                 float(diff[sphere_roi].mean()) > 0.005,
                 sphere_region_mean_abs_diff=float(diff[sphere_roi].mean()))

    contact_sheet([
        (step / "step16_main_only.ppm", "Main light only"),
        (step / "step16_main_plus_fill.ppm", "Main + cold fill"),
        (step / "step16_final.ppm", "Final: all lights + HDR"),
    ], step / "step16_lights_contact.png", cols=3, cell_w=560, cell_h=315,
        title="Step 16: lighting presets (same camera, exposure, IOR 1.5)")
    contact_sheet([
        (step / "step16_fill_only.ppm", "Cold fill only"),
        (step / "step16_beacon_only.ppm", "Beacon auxiliary light only"),
        (step / "step16_beacon_off.ppm", "Same preset, beacon light disabled"),
        (step / "step16_back_only.ppm", "Camera-behind cool back fill only"),
    ], step / "step16_isolated_lights.png", cols=2, cell_w=560, cell_h=315,
        title="Step 16: single-light checks (no HDR)")
    contact_sheet([
        (step / "step16_power_025.ppm", "Main power x0.25"),
        (step / "step16_power_050.ppm", "Main power x0.50"),
        (step / "step16_power_100.ppm", "Main power x1.00"),
    ], step / "step16_power_sweep.png", cols=3, cell_w=480, cell_h=270,
        title="Step 16: main-light power sweep (main-only, no HDR)")
    contact_sheet([
        (step / "step16_size_075.ppm", "Light size x0.75"),
        (step / "step16_size_100.ppm", "Light size x1.00"),
        (step / "step16_size_150.ppm", "Light size x1.50"),
    ], step / "step16_size_sweep.png", cols=3, cell_w=480, cell_h=270,
        title="Step 16: lamp-area sweep (same main power, main-only)")
    contact_sheet([
        (step / "step16_final.ppm", "Final lights, IOR 1.5"),
        (step / "step16_ior100.ppm", "Final lights, IOR 1.0"),
    ], step / "step16_ior_compare.png", cols=2, cell_w=560, cell_h=315,
        title="Step 16: IOR 1.0 vs 1.5 with final lighting")

    crops = make_crops(step / "step16_final.ppm", step)
    contact_sheet([
        (crops["step16_crop_ring"], "Brass rings"),
        (crops["step16_crop_mirror"], "Mirror: beacon, pole and blue wall"),
        (crops["step16_crop_shadow"], "Glass shadow and table"),
    ], step / "step16_crops.png", cols=3, cell_w=480, cell_h=360,
        title="Step 16: details of the final lighting")

    viewer = step / "viewer_optics.ppm"
    if viewer.exists():
        viewer_img = read_ppm(viewer)
        report.check("step16.viewer_screenshot",
                     viewer_img.shape[1] == 1400 and viewer_img.shape[0] == 820
                     and float(viewer_img.mean()) > 0.02,
                     width=int(viewer_img.shape[1]),
                     height=int(viewer_img.shape[0]),
                     mean=float(viewer_img.mean()), required=False)
    else:
        report.check("step16.viewer_screenshot", False,
                     reason="missing viewer_optics.ppm (run without -SkipViewer)",
                     required=False)


def main():
    parser = argparse.ArgumentParser(description="verify extension steps 13-16")
    parser.add_argument("--extension", default=str(
        v.PROJECT_ROOT / "renders" / "extension"))
    args = parser.parse_args()
    root = Path(args.extension)
    report = Report()
    if not root.exists():
        print("missing extension render directory: " + str(root))
        return 2
    try:
        check_step13(report, root)
        check_step14(report, root)
        check_step15(report, root)
        check_step16(report, root)
    finally:
        report.write(root)
    passed = report.overall_pass()
    required = [c for c in report.checks if c["required"]]
    print("")
    print(f"overall: {'PASS' if passed else 'FAIL'}  "
          f"({sum(1 for c in required if c['pass'])}/{len(required)} "
          "required checks passed)")
    print("report: " + str(root / "optics_report.md"))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
