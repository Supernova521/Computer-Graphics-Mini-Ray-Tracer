#!/usr/bin/env python3
# ============================================================================
#  scripts/verify_phase2_extension.py -- Steps 17-20 checks, charts, UI logs
# ============================================================================
#  Reads the CSVs/logs/images produced by run_extension_bvh.ps1. Requires
#  numpy, Pillow, matplotlib and the helper module scripts/verify.py.
# ============================================================================

import argparse
import csv
import json
import math
import os
import re
import sys
from datetime import datetime
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

SCRIPTS = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPTS))
import verify as v  # noqa: E402

LUM = np.array([0.2126, 0.7152, 0.0722], dtype=np.float64)


class Report:
    def __init__(self):
        self.checks = []
        self.metrics = {}

    def check(self, name, passed, required=True, **details):
        self.checks.append({"name": name, "pass": bool(passed),
                            "required": bool(required), **details})
        status = "PASS" if passed else ("FAIL" if required else "WARN")
        print(f"[{status}] {name}")
        if details:
            print("       " + json.dumps(details, ensure_ascii=False))
        return bool(passed)

    def metric(self, name, value):
        self.metrics[name] = value

    def required_ok(self):
        return all(c["pass"] for c in self.checks if c["required"])

    def write(self, root):
        generated = datetime.now().astimezone().isoformat(timespec="seconds")
        payload = {
            "generated": generated,
            "overall_pass": self.required_ok(),
            "checks": self.checks,
            "metrics": self.metrics,
            "settings": {
                "step17": {
                    "rays_per_surface": 512, "surfaces":
                        ["table", "base", "wall"], "reps": 5,
                    "closest_rays": 1024, "leaf_size": 6,
                    "bvh": "median", "seed": 2026,
                },
                "step18": {"leaf_size": 6,
                           "cases": ["single_primitive", "coincident_centroids",
                                     "elongated_triangles",
                                     "collinear_degenerate", "hand1", "night"]},
                "step19": {
                    "static": "320x180, 6 passes, M=4, 1/4/auto threads",
                    "preview": "96x54, 6 passes, M=2, 1/4/auto threads",
                    "schedules": ["rows", "16x16", "32x16"],
                    "adaptive": 0, "env": "studio_small_01_1k.hdr",
                    "seed": 2026,
                    "viewer_drag": "2 s drag, 96x54 preview, release to 992x558, target 12 spp",
                },
                "step20": {
                    "groups": ["hand1", "hand4", "hand16", "night"],
                    "rays": 4096, "frame_reps": 5, "width": 160,
                    "height": 90, "threads": 4, "spp": 1, "leaf": 6,
                    "frame_area_light": "off", "frame_shadows": "binary",
                    "frame_hdr": "off", "frame_points": "main only for night",
                    "seed": 2026,
                },
            },
            "charts": [
                "step17/step17_occlusion.png",
                "step19/step19_schedule_static.png",
                "step19/step19_schedule_preview.png",
                "step19/step19_viewer_phases.png",
                "step19/step19_drag_phases.png",
                "step20/step20_frame_times.png",
                "step20/step20_frame_ratios.png",
                "step20/step20_frames_sheet.png",
                "step20/step20_diff_sheet.png",
            ],
        }
        (root / "bvh_report.json").write_text(
            json.dumps(payload, indent=2, ensure_ascii=False), encoding="utf-8")
        lines = [
            "# Steps 17-20 BVH and scheduling verification",
            "",
            f"Generated: {generated}",
            "",
            f"Overall: **{'PASS' if self.required_ok() else 'FAIL'}**",
            "",
            "| Check | Result |",
            "|---|---|",
        ]
        for c in self.checks:
            status = "PASS" if c["pass"] else ("FAIL" if c["required"] else "WARN")
            lines.append(f"| {c['name']} | {status} |")
        lines += ["", "## Charts", ""]
        for chart in payload["charts"]:
            if (root / chart).exists():
                lines.append(f"- [{chart}]({chart})")
        lines += ["", "## Metrics", "", "```json",
                  json.dumps(self.metrics, indent=2, ensure_ascii=False),
                  "```", ""]
        (root / "bvh_report.md").write_text("\n".join(lines), encoding="utf-8")


def read_csv(path):
    with open(path, newline="", encoding="utf-8-sig") as handle:
        return list(csv.DictReader(handle))


def number(row, key):
    return float(row[key])


def load_font(size=16):
    for name in ("arial.ttf", "DejaVuSans.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default()


def save_chart(fig, path):
    fig.tight_layout()
    fig.savefig(path, dpi=150)
    plt.close(fig)


def parse_viewer_passes(log_text):
    passes = []
    pattern = re.compile(
        r"pass\[(\w+)\] n=(\d+) total=([0-9.]+) ms startup=([0-9.]+) "
        r"trace=([0-9.]+) accumulate=([0-9.]+) denoise=([0-9.]+) "
        r"upload=([0-9.]+) threads=(\d+) size=(\d+)x(\d+)")
    for line in log_text.splitlines():
        match = pattern.search(line)
        if match:
            passes.append({
                "phase": match.group(1), "n": int(match.group(2)),
                "total_ms": float(match.group(3)),
                "startup_ms": float(match.group(4)),
                "trace_ms": float(match.group(5)),
                "accumulate_ms": float(match.group(6)),
                "denoise_ms": float(match.group(7)),
                "upload_ms": float(match.group(8)),
                "threads": int(match.group(9)),
                "width": int(match.group(10)), "height": int(match.group(11)),
            })
    return passes


def parse_viewer_summary(log_text):
    pattern = re.compile(
        r"viewer_summary: samples=(\d+) target=(\d+) size=(\d+)x(\d+) "
        r"stale_results_dropped=(\d+)")
    for line in log_text.splitlines():
        match = pattern.search(line)
        if match:
            return {
                "samples": int(match.group(1)), "target": int(match.group(2)),
                "width": int(match.group(3)), "height": int(match.group(4)),
                "stale_results_dropped": int(match.group(5)),
            }
    return None


def check_step17(report, root):
    step = root / "step17"
    summary_path = step / "occlusion_summary.csv"
    rays_path = step / "occlusion_rays.csv"
    closest_path = step / "closest_queries.csv"
    missing = [str(p.name) for p in (summary_path, rays_path, closest_path)
               if not p.exists()]
    report.check("step17.files", not missing, missing=missing)
    if missing:
        return
    summary = read_csv(summary_path)
    rays = read_csv(rays_path)
    closest = read_csv(closest_path)
    surfaces = [r["surface"] for r in summary]
    report.check("step17.three_surface_groups",
                 surfaces == ["table", "base", "wall"],
                 surfaces=surfaces)
    mismatch_keys = ["fixed_mismatches_vs_brute", "near_mismatches_vs_brute",
                     "fixed_vs_near_mismatches"]
    mismatches = {key: sum(int(row[key]) for row in summary)
                  for key in mismatch_keys}
    report.check("step17.occlusion_results_identical", all(
        v == 0 for v in mismatches.values()), mismatches=mismatches)
    report.check("step17.ray_counts", len(rays) == 3 * 512,
                 rows=len(rays), expected=3 * 512)
    ray_mismatch = 0
    for row in rays:
        if not (row["brute_occluded"] == row["fixed_occluded"] ==
                row["near_occluded"]):
            ray_mismatch += 1
    report.check("step17.per_ray_occlusion_identical", ray_mismatch == 0,
                 mismatches=ray_mismatch)
    aabb_fixed = sum(float(row["fixed_aabb_tests"]) for row in rays)
    aabb_near = sum(float(row["near_aabb_tests"]) for row in rays)
    report.check("step17.near_first_reduces_aabb_tests",
                 aabb_near <= aabb_fixed and aabb_near < aabb_fixed,
                 fixed_aabb_tests=int(aabb_fixed),
                 near_aabb_tests=int(aabb_near))
    report.check("step17.closest_hit_identical",
                 len(closest) == 1 and int(closest[0]["mismatches"]) == 0,
                 rows=len(closest),
                 mismatches=int(closest[0]["mismatches"]) if closest else -1)
    report.metric("step17_occlusion", {
        "surfaces": [
            {key: row[key] for key in (
                "surface", "rays", "brute_ms", "fixed_ms", "near_ms",
                "brute_prim_per_ray", "fixed_aabb_per_ray",
                "fixed_prim_per_ray", "near_aabb_per_ray",
                "near_prim_per_ray")} for row in summary],
        "fixed_aabb_total": int(aabb_fixed),
        "near_aabb_total": int(aabb_near),
        "closest": closest[0] if closest else {},
        "mismatches": mismatches,
    })

    # Small summary chart (log scale because brute force is far slower).
    labels = [row["surface"] for row in summary]
    x = np.arange(len(labels))
    width = 0.25
    fig, ax = plt.subplots(figsize=(7.2, 3.6))
    for idx, (key, name, color) in enumerate((
            ("brute_ms", "brute", "#c0504d"),
            ("fixed_ms", "BVH fixed order", "#4f81bd"),
            ("near_ms", "BVH near-first", "#9bbb59"))):
        values = [float(row[key]) for row in summary]
        ax.bar(x + (idx - 1) * width, values, width, label=name, color=color)
    ax.set_yscale("log")
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.set_ylabel("query time (ms, log scale)")
    ax.set_title("Step 17: fixed-order vs near-first occlusion")
    ax.legend(fontsize=8)
    ax.grid(axis="y", alpha=0.25)
    save_chart(fig, step / "step17_occlusion.png")


def check_step18(report, root):
    path = root / "step18" / "bvh_tree_stats.csv"
    missing = [] if path.exists() else [str(path.name)]
    report.check("step18.files", not missing, missing=missing)
    if missing:
        return
    rows = read_csv(path)
    report.check("step18.twelve_rows", len(rows) == 12, rows=len(rows))
    cases = {row["case"] for row in rows}
    expected_cases = {"single_primitive", "coincident_centroids",
                      "elongated_triangles", "collinear_degenerate",
                      "hand1", "night"}
    report.check("step18.cases", cases == expected_cases, cases=sorted(cases))
    valid = [row for row in rows if row["valid"] == "1"]
    report.check("step18.all_trees_valid", len(valid) == len(rows),
                 valid=len(valid), total=len(rows))
    report.check("step18.all_within_stack_capacity",
                 all(int(row["max_depth"]) < int(row["stack_capacity"])
                     for row in rows),
                 stack_capacity=int(rows[0]["stack_capacity"]) if rows else 0)
    single = [r for r in rows if r["case"] == "single_primitive"]
    coincident = [r for r in rows if r["case"] == "coincident_centroids"]
    report.check("step18.single_and_coincident_direct_leaf",
                 len(single) == 2 and all(int(r["nodes"]) == 1 for r in single)
                 and len(coincident) == 2
                 and all(int(r["nodes"]) == 1 for r in coincident),
                 single_nodes=[r["nodes"] for r in single],
                 coincident_nodes=[r["nodes"] for r in coincident])
    expected_sah = {"elongated_triangles": 1, "hand1": 1, "night": 1,
                    "single_primitive": 0, "coincident_centroids": 0,
                    "collinear_degenerate": 0}
    sah_used_ok = all(
        int(r["sah_used"]) == expected_sah[r["case"]]
        for r in rows if r["strategy"] == "sah")
    report.check("step18.sah_used_as_expected", sah_used_ok,
                 expected=expected_sah)
    normal_sah = [r for r in rows if r["strategy"] == "sah" and
                  r["case"] in ("elongated_triangles", "hand1", "night")]
    report.check("step18.sah_leaf_cap_respected",
                 all(int(r["max_leaf_primitives"]) <= 4 * int(rows[0]["leaf_size"])
                     for r in normal_sah),
                 leaf_size=int(rows[0]["leaf_size"]) if rows else 0,
                 max_leaf=[r["max_leaf_primitives"] for r in normal_sah])
    report.metric("step18_tree_stats", [
        {key: row[key] for key in (
            "case", "strategy", "primitives", "nodes", "leaves", "max_depth",
            "avg_leaf_size", "max_leaf_primitives", "build_ms", "sah_used",
            "valid", "stack_capacity")} for row in rows])


def check_step19(report, root):
    step = root / "step19"
    roles = ["static", "preview"]
    schedules = ["rows", "16x16", "32x16"]
    requested_threads = [1, 4, 0]
    expected_labels = [f"{role}_{schedule}_t{threads}"
                       for role in roles for schedule in schedules
                       for threads in requested_threads]
    run_dir = step / "runs"
    rows = []
    missing = []
    for label in expected_labels:
        path = run_dir / f"{label}.csv"
        if not path.exists():
            missing.append(str(path.name))
            continue
        loaded = read_csv(path)
        if loaded:
            rows.extend(loaded)
    report.check("step19.schedule_files", not missing, missing=missing)
    report.check("step19.eighteen_configurations", len(rows) == 18,
                 rows=len(rows))
    if missing or len(rows) != 18:
        return

    # Merge into one table for documentation and charting.
    fieldnames = list(rows[0].keys())
    with open(step / "schedule_compare.csv", "w", newline="",
              encoding="utf-8-sig") as handle:
        writer = csv.DictWriter(handle, fieldnames=fieldnames)
        writer.writeheader()
        for row in sorted(rows, key=lambda r: (
                r["role"], r["schedule"], int(r["threads_requested"]))):
            writer.writerow(row)

    hash_ok = True
    hash_metrics = {}
    for role in roles:
        subset = [r for r in rows if r["role"] == role]
        raw_hashes = sorted({r["raw_hash"] for r in subset})
        display_hashes = sorted({r["display_hash"] for r in subset})
        hash_metrics[role] = {"raw_hashes": raw_hashes,
                              "display_hashes": display_hashes,
                              "configs": len(subset)}
        if len(raw_hashes) != 1 or len(display_hashes) != 1:
            hash_ok = False
    report.check("step19.threads_and_schedules_identical_images",
                 hash_ok, hashes=hash_metrics)
    report.check("step19.thread_counts_requested_and_actual",
                 all((r["threads_requested"] == "1" and r["threads_actual"] == "1")
                     or (r["threads_requested"] == "4" and r["threads_actual"] == "4")
                     or (r["threads_requested"] == "0" and
                         int(r["threads_actual"]) >= 1)
                     for r in rows),
                 actual_threads=sorted({(r["threads_requested"],
                                         r["threads_actual"]) for r in rows}))
    report.check("step19.phase_timing_present",
                 all(float(r[col]) > 0.0 for r in rows
                     for col in ("first_total_ms", "steady_total_ms",
                                 "steady_render_ms", "steady_trace_ms",
                                 "peak_working_set_mb")),
                 rows=len(rows))
    # Trace should dominate the steady pass.
    dominant = all(float(r["steady_trace_ms"]) >= float(r["steady_accumulate_ms"])
                   and float(r["steady_trace_ms"]) >= float(r["steady_denoise_ms"])
                   for r in rows)
    report.check("step19.trace_is_dominant_phase", dominant)

    summary_rows = []
    for r in rows:
        summary_rows.append({
            "role": r["role"], "schedule": r["schedule"],
            "threads_requested": int(r["threads_requested"]),
            "threads_actual": int(r["threads_actual"]),
            "first_total_ms": float(r["first_total_ms"]),
            "steady_total_ms": float(r["steady_total_ms"]),
            "steady_trace_ms": float(r["steady_trace_ms"]),
            "steady_startup_ms": float(r["steady_startup_ms"]),
            "steady_accumulate_ms": float(r["steady_accumulate_ms"]),
            "steady_denoise_ms": float(r["steady_denoise_ms"]),
            "steady_setup_ms": float(r["steady_setup_ms"]),
            "peak_working_set_mb": float(r["peak_working_set_mb"]),
        })
    report.metric("step19_schedule", summary_rows)

    # Charts: steady totals by schedule/thread, and viewer phase breakdown.
    for role in roles:
        subset = [r for r in rows if r["role"] == role]
        x = np.arange(len(schedules))
        width = 0.25
        fig, ax = plt.subplots(figsize=(7.2, 3.8))
        for idx, thread in enumerate(requested_threads):
            values = []
            for schedule in schedules:
                match = [r for r in subset if r["schedule"] == schedule and
                         int(r["threads_requested"]) == thread]
                values.append(float(match[0]["steady_total_ms"]) if match else 0.0)
            label = "auto" if thread == 0 else f"{thread} thread" + ("s" if thread > 1 else "")
            ax.bar(x + (idx - 1) * width, values, width, label=label)
        ax.set_yscale("log")
        ax.set_xticks(x)
        ax.set_xticklabels(schedules)
        ax.set_ylabel("steady pass median (ms, log scale)")
        ax.set_title(f"Step 19: {'drag preview 96x54' if role == 'preview' else 'static 320x180'}")
        ax.legend(fontsize=8)
        ax.grid(axis="y", alpha=0.25)
        save_chart(fig, step / f"step19_schedule_{role}.png")

    timing_log = step / "viewer_timing.log"
    reset_log = step / "viewer_reset.log"
    if timing_log.exists():
        text = timing_log.read_text(encoding="utf-8", errors="replace")
        passes = parse_viewer_passes(text)
        summary = parse_viewer_summary(text)
        report.check("step19.viewer_timing_log",
                     len(passes) >= 2 and summary is not None and
                     all(p["upload_ms"] > 0 and p["trace_ms"] > 0 for p in passes),
                     passes=len(passes), upload_ms=[round(p["upload_ms"], 2) for p in passes],
                     summary=summary, required=False)
        if passes:
            labels = [f"pass {p['n']}" for p in passes]
            x = np.arange(len(passes))
            phases = [
                ("startup_ms", "worker startup"),
                ("trace_ms", "ray tracing"),
                ("accumulate_ms", "accumulate"),
                ("denoise_ms", "denoise"),
                ("upload_ms", "texture upload"),
            ]
            fig, ax = plt.subplots(figsize=(7.4, 3.8))
            width = 0.15
            for idx, (key, name) in enumerate(phases):
                ax.bar(x + (idx - 2) * width, [p[key] for p in passes],
                       width, label=name)
            ax.set_yscale("log")
            ax.set_xticks(x)
            ax.set_xticklabels(labels)
            ax.set_ylabel("ms (log scale)")
            ax.set_title("Step 19: viewer pass phases (992x558)")
            ax.legend(fontsize=8, ncol=2)
            ax.grid(axis="y", alpha=0.25)
            save_chart(fig, step / "step19_viewer_phases.png")
        report.metric("step19_viewer_timing", {
            "passes": passes, "summary": summary,
        })
    else:
        report.check("step19.viewer_timing_log", False,
                     reason="missing viewer_timing.log", required=False)

    if reset_log.exists():
        text = reset_log.read_text(encoding="utf-8", errors="replace")
        passes = parse_viewer_passes(text)
        summary = parse_viewer_summary(text)
        triggered = "Reset camera while pass is pending" in text
        report.check("step19.viewer_stale_task_dropped",
                     triggered and summary is not None and
                     summary["stale_results_dropped"] >= 1 and
                     summary["samples"] == summary["target"],
                     summary=summary, reset_triggered=triggered,
                     passes=len(passes), required=False)
        report.metric("step19_viewer_reset", {
            "passes": passes, "summary": summary,
        })
    else:
        report.check("step19.viewer_stale_task_dropped", False,
                     reason="missing viewer_reset.log", required=False)

    drag_log = step / "viewer_drag.log"
    if drag_log.exists():
        text = drag_log.read_text(encoding="utf-8", errors="replace")
        passes = parse_viewer_passes(text)
        summary = parse_viewer_summary(text)
        preview_passes = [p for p in passes
                          if p["phase"] == "async" and p["width"] == 96
                          and p["height"] == 54]
        restored_passes = [p for p in passes
                           if p["phase"] == "async" and p["width"] == 992
                           and p["height"] == 558]
        drag_match = re.search(r"drag:\s*(\d+)\s+previews\s+in\s+([0-9.]+)\s+s",
                               text)
        preview_count = int(drag_match.group(1)) if drag_match else 0
        drag_seconds = float(drag_match.group(2)) if drag_match else 0.0
        report.check("step19.viewer_drag_preview_and_restore",
                     drag_match is not None and preview_count > 0 and
                     len(preview_passes) > 0 and len(restored_passes) > 0 and
                     summary is not None and summary["samples"] == summary["target"]
                     and summary["target"] == 12 and
                     summary["width"] == 992 and summary["height"] == 558 and
                     summary["stale_results_dropped"] >= 1,
                     drag_previews=preview_count, drag_seconds=drag_seconds,
                     preview_passes_logged=len(preview_passes),
                     restored_passes_logged=len(restored_passes),
                     summary=summary, required=False)
        if preview_passes and restored_passes:
            def mean_phase(items, key):
                return sum(p[key] for p in items) / len(items)
            groups = [
                ("drag preview 96x54", preview_passes),
                ("restored 992x558", restored_passes),
            ]
            phases = [
                ("startup_ms", "worker startup"),
                ("trace_ms", "ray tracing"),
                ("accumulate_ms", "accumulate"),
                ("denoise_ms", "denoise"),
                ("upload_ms", "texture upload"),
            ]
            x = np.arange(len(groups))
            width = 0.16
            fig, ax = plt.subplots(figsize=(7.4, 3.8))
            for idx, (key, name) in enumerate(phases):
                ax.bar(x + (idx - 2) * width,
                       [mean_phase(items, key) for _, items in groups],
                       width, label=name)
            ax.set_yscale("log")
            ax.set_xticks(x)
            ax.set_xticklabels([label for label, _ in groups])
            ax.set_ylabel("mean per-pass ms (log scale)")
            ax.set_title("Step 19: drag preview vs restored pass phases")
            ax.legend(fontsize=8, ncol=2)
            ax.grid(axis="y", alpha=0.25)
            save_chart(fig, step / "step19_drag_phases.png")
        report.metric("step19_viewer_drag", {
            "drag_previews": preview_count, "drag_seconds": drag_seconds,
            "preview_passes": len(preview_passes),
            "restored_passes": len(restored_passes),
            "preview_mean": {
                key: sum(p[key] for p in preview_passes) / len(preview_passes)
                for key in ("total_ms", "startup_ms", "trace_ms",
                            "accumulate_ms", "denoise_ms", "upload_ms")
            } if preview_passes else {},
            "restored_mean": {
                key: sum(p[key] for p in restored_passes) / len(restored_passes)
                for key in ("total_ms", "startup_ms", "trace_ms",
                            "accumulate_ms", "denoise_ms", "upload_ms")
            } if restored_passes else {},
            "summary": summary,
        })
    else:
        report.check("step19.viewer_drag_preview_and_restore", False,
                     reason="missing viewer_drag.log", required=False)


def check_step20(report, root):
    step = root / "step20"
    summary_path = step / "bvh_compare.csv"
    raw_path = step / "bvh_compare_raw.csv"
    rays_path = step / "bvh_rays.csv"
    images_dir = step / "images"
    missing = [p.name for p in (summary_path, raw_path, rays_path)
               if not p.exists()]
    report.check("step20.files", not missing, missing=missing)
    if missing:
        return
    groups = ["hand1", "hand4", "hand16", "night"]
    summary = read_csv(summary_path)
    raw = read_csv(raw_path)
    rays = read_csv(rays_path)
    report.check("step20.four_groups",
                 [r["group"] for r in summary] == groups,
                 groups=[r["group"] for r in summary])
    per_group = {r["group"]: r for r in summary}
    checks_ok = True
    ray_mismatch_ok = True
    for g in groups:
        if g not in per_group:
            checks_ok = False
            continue
        row = per_group[g]
        if (row["median_tree_valid"] != "1" or row["sah_tree_valid"] != "1" or
                int(row["median_ray_mismatches"]) != 0 or
                int(row["sah_ray_mismatches"]) != 0 or
                int(row["sah_vs_median_ray_mismatches"]) != 0 or
                int(row["median_frame_diff_pixels"]) != 0 or
                int(row["sah_frame_diff_pixels"]) != 0 or
                int(row["sah_vs_median_frame_diff_pixels"]) != 0):
            checks_ok = False
        if (int(row["rays"]) != 4096 or int(row["frame_reps"]) < 5 or
                int(row["width"]) != 160 or int(row["height"]) != 90 or
                int(row["threads"]) != 4 or int(row["spp"]) != 1 or
                int(row["leaf_size"]) != 6):
            checks_ok = False
    report.check("step20.tree_valid_and_results_identical", checks_ok,
                 summary=[{k: row[k] for k in (
                     "group", "median_tree_valid", "sah_tree_valid",
                     "median_ray_mismatches", "sah_ray_mismatches",
                     "sah_vs_median_ray_mismatches",
                     "median_frame_diff_pixels", "sah_frame_diff_pixels",
                     "sah_vs_median_frame_diff_pixels")} for row in summary])
    report.check("step20.raw_alternation_count", len(raw) == 60,
                 rows=len(raw), expected=60)
    reps_by_key = {}
    for row in raw:
        key = (row["group"], row["backend"])
        reps_by_key.setdefault(key, set()).add(int(row["repetition"]))
    report.check("step20.raw_repetitions",
                 all(sorted(vals) == [0, 1, 2, 3, 4]
                     for vals in reps_by_key.values()) and
                 len(reps_by_key) == 12,
                 keys=len(reps_by_key))
    report.check("step20.per_ray_file", len(rays) == 4 * 4096 * 3,
                 rows=len(rays), expected=4 * 4096 * 3)

    # Directly compare the three per-ray files, not just the summary column.
    by_group = {}
    for row in rays:
        key = (row["group"], int(row["ray"]), row["backend"])
        by_group[key] = row
    direct_mismatch = 0
    missing_backend = 0
    for g in groups:
        for ray in range(4096):
            ref = by_group.get((g, ray, "brute"))
            if ref is None:
                missing_backend += 1
                continue
            for backend in ("median", "sah"):
                other = by_group.get((g, ray, backend))
                if other is None:
                    missing_backend += 1
                    continue
                if (ref["hit"] != other["hit"] or
                        ref["primitive"] != other["primitive"] or
                        ref["material"] != other["material"] or
                        ref["occluded"] != other["occluded"] or
                        abs(float(ref["t"]) - float(other["t"])) > 1e-5):
                    direct_mismatch += 1
    report.check("step20.independent_ray_comparison",
                 direct_mismatch == 0 and missing_backend == 0,
                 mismatches=direct_mismatch, missing=missing_backend)

    image_names = [f"compare_{g}_{b}.ppm" for g in groups
                   for b in ("brute", "median", "sah")]
    missing_images = [n for n in image_names if not (images_dir / n).exists()]
    report.check("step20.images", not missing_images, missing=missing_images)

    # Build frame + diff sheets, and publish individual difference images.
    if not missing_images:
        # Difference images from linear PFM data.
        diff_sheet = Image.new("RGB", (2 * 360 + 30, len(groups) * 230 + 80),
                               (18, 21, 28))
        draw = ImageDraw.Draw(diff_sheet)
        title_font = load_font(17)
        label_font = load_font(13)
        draw.text((12, 10), "Step 20: frame differences (amplified, max|delta| shown)",
                  fill=(230, 233, 240), font=title_font)
        frames_sheet = Image.new("RGB", (3 * 360 + 40, len(groups) * 230 + 80),
                                 (18, 21, 28))
        frames_draw = ImageDraw.Draw(frames_sheet)
        frames_draw.text((12, 10), "Step 20: frames from the three backends (160x90, 2x)",
                         fill=(230, 233, 240), font=title_font)
        max_diffs = {}
        for row_idx, g in enumerate(groups):
            arrays = {}
            for backend in ("brute", "median", "sah"):
                arrays[backend] = v.read_pfm(images_dir / f"compare_{g}_{backend}.pfm")
                frame_image = Image.open(images_dir / f"compare_{g}_{backend}.ppm").convert("RGB")
                frame_image = frame_image.resize((320, 180), Image.Resampling.NEAREST)
                x = 20 + ("brute", "median", "sah").index(backend) * 360
                y = 75 + row_idx * 230
                frames_sheet.paste(frame_image, (x, y))
                frames_draw.text((x, y - 20), f"{g}: {backend}", fill=(205, 213, 225),
                                 font=label_font)
            for col, (left, right, label) in enumerate((
                    ("brute", "median", "median vs brute"),
                    ("brute", "sah", "SAH vs brute"))):
                diff = np.abs(arrays[left] - arrays[right]).max(axis=2)
                max_diff = float(diff.max())
                max_diffs[f"{g}_{right}_vs_{left}"] = max_diff
                # Amplify small differences; this image is expected to be black
                # when all three backends agree.
                vis = np.clip(diff * 255.0 * 64.0, 0.0, 1.0)
                gray = (vis * 255.0).astype(np.uint8)
                diff_img = Image.fromarray(gray, mode="L").convert("RGB")
                diff_img = diff_img.resize((320, 180), Image.Resampling.NEAREST)
                diff_img.save(images_dir / f"diff_{g}_{right}_vs_{left}.png")
                x = 20 + col * 360
                y = 75 + row_idx * 230
                diff_sheet.paste(diff_img, (x, y))
                draw.text((x, y - 20),
                          f"{g}: {label} (max|d|={max_diff:.3g})",
                          fill=(205, 213, 225), font=label_font)
        diff_sheet.save(step / "step20_diff_sheet.png")
        frames_sheet.save(step / "step20_frames_sheet.png")
        report.metric("step20_max_frame_diff", max_diffs)

    report.metric("step20_groups", [
        {key: row[key] for key in (
            "group", "primitives", "median_build_ms", "sah_build_ms",
            "brute_frame_ms", "median_frame_ms", "sah_frame_ms",
            "median_speedup_vs_brute", "sah_speedup_vs_brute",
            "sah_vs_median_frame_ratio", "median_total_ms", "sah_total_ms",
            "median_ray_mismatches", "sah_ray_mismatches",
            "sah_vs_median_ray_mismatches", "median_frame_diff_pixels",
            "sah_frame_diff_pixels", "sah_vs_median_frame_diff_pixels",
            "brute_ray_check_ms", "median_ray_check_ms", "sah_ray_check_ms")}
        for row in summary])

    # Charts.
    x = np.arange(len(groups))
    width = 0.25
    fig, ax = plt.subplots(figsize=(7.4, 3.8))
    for idx, (key, name, color) in enumerate((
            ("brute_frame_ms", "brute", "#c0504d"),
            ("median_frame_ms", "median BVH", "#4f81bd"),
            ("sah_frame_ms", "SAH", "#9bbb59"))):
        ax.bar(x + (idx - 1) * width, [float(per_group[g][key]) for g in groups],
               width, label=name, color=color)
    ax.set_yscale("log")
    ax.set_xticks(x)
    ax.set_xticklabels(groups)
    ax.set_ylabel("median frame time (ms, log scale)")
    ax.set_title("Step 20: full-frame timing (160x90, 4 threads, 5 reps)")
    ax.legend(fontsize=8)
    ax.grid(axis="y", alpha=0.25)
    save_chart(fig, step / "step20_frame_times.png")

    fig, ax = plt.subplots(figsize=(7.4, 3.8))
    width = 0.3
    ax.bar(x - width / 2, [float(per_group[g]["median_speedup_vs_brute"])
                           for g in groups], width, label="brute / median")
    ax.bar(x + width / 2, [float(per_group[g]["sah_speedup_vs_brute"])
                           for g in groups], width, label="brute / SAH")
    ax2 = ax.twinx()
    ax2.plot(x, [float(per_group[g]["sah_vs_median_frame_ratio"])
                 for g in groups], "ko-", linewidth=1.5,
             label="median / SAH (>1 = SAH faster)")
    ax.set_yscale("log")
    ax.set_xticks(x)
    ax.set_xticklabels(groups)
    ax.set_ylabel("speed-up vs brute (log)")
    ax2.set_ylabel("median / SAH time ratio")
    ax.set_title("Step 20: speed-up and SAH-vs-median ratio")
    lines1, labels1 = ax.get_legend_handles_labels()
    lines2, labels2 = ax2.get_legend_handles_labels()
    ax.legend(lines1 + lines2, labels1 + labels2, fontsize=8, loc="upper left")
    ax.grid(axis="y", alpha=0.25)
    save_chart(fig, step / "step20_frame_ratios.png")


def main():
    parser = argparse.ArgumentParser(
        description="verify extension steps 17-20")
    parser.add_argument("--extension", default=str(
        v.PROJECT_ROOT / "renders" / "extension"))
    args = parser.parse_args()
    root = Path(args.extension)
    report = Report()
    if not root.exists():
        print("missing extension render directory: " + str(root))
        return 2
    try:
        check_step17(report, root)
        check_step18(report, root)
        check_step19(report, root)
        check_step20(report, root)
    finally:
        report.write(root)
    passed = report.required_ok()
    required = [c for c in report.checks if c["required"]]
    print("")
    print(f"overall: {'PASS' if passed else 'FAIL'}  "
          f"({sum(1 for c in required if c['pass'])}/{len(required)} required checks passed)")
    print("report: " + str(root / "bvh_report.md"))
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
