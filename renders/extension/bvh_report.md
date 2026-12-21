# Steps 17-20 BVH and scheduling verification

Generated: 2026-12-21T22:02:29+08:00

Overall: **PASS**

| Check | Result |
|---|---|
| step17.files | PASS |
| step17.three_surface_groups | PASS |
| step17.occlusion_results_identical | PASS |
| step17.ray_counts | PASS |
| step17.per_ray_occlusion_identical | PASS |
| step17.near_first_reduces_aabb_tests | PASS |
| step17.closest_hit_identical | PASS |
| step18.files | PASS |
| step18.twelve_rows | PASS |
| step18.cases | PASS |
| step18.all_trees_valid | PASS |
| step18.all_within_stack_capacity | PASS |
| step18.single_and_coincident_direct_leaf | PASS |
| step18.sah_used_as_expected | PASS |
| step18.sah_leaf_cap_respected | PASS |
| step19.schedule_files | PASS |
| step19.eighteen_configurations | PASS |
| step19.threads_and_schedules_identical_images | PASS |
| step19.thread_counts_requested_and_actual | PASS |
| step19.phase_timing_present | PASS |
| step19.trace_is_dominant_phase | PASS |
| step19.viewer_timing_log | PASS |
| step19.viewer_stale_task_dropped | PASS |
| step19.viewer_drag_preview_and_restore | PASS |
| step20.files | PASS |
| step20.four_groups | PASS |
| step20.tree_valid_and_results_identical | PASS |
| step20.raw_alternation_count | PASS |
| step20.raw_repetitions | PASS |
| step20.per_ray_file | PASS |
| step20.independent_ray_comparison | PASS |
| step20.images | PASS |

## Charts

- [step17/step17_occlusion.png](step17/step17_occlusion.png)
- [step19/step19_schedule_static.png](step19/step19_schedule_static.png)
- [step19/step19_schedule_preview.png](step19/step19_schedule_preview.png)
- [step19/step19_viewer_phases.png](step19/step19_viewer_phases.png)
- [step19/step19_drag_phases.png](step19/step19_drag_phases.png)
- [step20/step20_frame_times.png](step20/step20_frame_times.png)
- [step20/step20_frame_ratios.png](step20/step20_frame_ratios.png)
- [step20/step20_frames_sheet.png](step20/step20_frames_sheet.png)
- [step20/step20_diff_sheet.png](step20/step20_diff_sheet.png)

## Metrics

```json
{
  "step17_occlusion": {
    "surfaces": [
      {
        "surface": "table",
        "rays": "512",
        "brute_ms": "190.9561",
        "fixed_ms": "1.0994",
        "near_ms": "1.0814",
        "brute_prim_per_ray": "39588.9375",
        "fixed_aabb_per_ray": "138.6367",
        "fixed_prim_per_ray": "35.6641",
        "near_aabb_per_ray": "138.6367",
        "near_prim_per_ray": "35.6641"
      },
      {
        "surface": "base",
        "rays": "512",
        "brute_ms": "77.9384",
        "fixed_ms": "1.2845",
        "near_ms": "1.1487",
        "brute_prim_per_ray": "16758.3926",
        "fixed_aabb_per_ray": "145.3125",
        "fixed_prim_per_ray": "32.2500",
        "near_aabb_per_ray": "143.7578",
        "near_prim_per_ray": "30.8086"
      },
      {
        "surface": "wall",
        "rays": "512",
        "brute_ms": "132.8540",
        "fixed_ms": "1.2322",
        "near_ms": "1.0734",
        "brute_prim_per_ray": "26650.4648",
        "fixed_aabb_per_ray": "129.7891",
        "fixed_prim_per_ray": "33.5586",
        "near_aabb_per_ray": "125.4141",
        "near_prim_per_ray": "34.1523"
      }
    ],
    "fixed_aabb_total": 211834,
    "near_aabb_total": 208798,
    "closest": {
      "rays": "1024",
      "reps": "5",
      "brute_ms": "364.9291",
      "bvh_ms": "3.2913",
      "speedup": "110.8769",
      "mismatches": "0",
      "brute_prim_per_ray": "39899.0000",
      "bvh_prim_per_ray": "49.8926",
      "bvh_aabb_per_ray": "180.5566"
    },
    "mismatches": {
      "fixed_mismatches_vs_brute": 0,
      "near_mismatches_vs_brute": 0,
      "fixed_vs_near_mismatches": 0
    }
  },
  "step18_tree_stats": [
    {
      "case": "single_primitive",
      "strategy": "median",
      "primitives": "1",
      "nodes": "1",
      "leaves": "1",
      "max_depth": "0",
      "avg_leaf_size": "1.0000",
      "max_leaf_primitives": "1",
      "build_ms": "0.0029",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "single_primitive",
      "strategy": "sah",
      "primitives": "1",
      "nodes": "1",
      "leaves": "1",
      "max_depth": "0",
      "avg_leaf_size": "1.0000",
      "max_leaf_primitives": "1",
      "build_ms": "0.0001",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "coincident_centroids",
      "strategy": "median",
      "primitives": "32",
      "nodes": "1",
      "leaves": "1",
      "max_depth": "0",
      "avg_leaf_size": "32.0000",
      "max_leaf_primitives": "32",
      "build_ms": "0.0029",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "coincident_centroids",
      "strategy": "sah",
      "primitives": "32",
      "nodes": "1",
      "leaves": "1",
      "max_depth": "0",
      "avg_leaf_size": "32.0000",
      "max_leaf_primitives": "32",
      "build_ms": "0.0003",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "elongated_triangles",
      "strategy": "median",
      "primitives": "192",
      "nodes": "63",
      "leaves": "32",
      "max_depth": "5",
      "avg_leaf_size": "6.0000",
      "max_leaf_primitives": "6",
      "build_ms": "0.0137",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "elongated_triangles",
      "strategy": "sah",
      "primitives": "192",
      "nodes": "89",
      "leaves": "45",
      "max_depth": "6",
      "avg_leaf_size": "4.2667",
      "max_leaf_primitives": "6",
      "build_ms": "0.0850",
      "sah_used": "1",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "collinear_degenerate",
      "strategy": "median",
      "primitives": "64",
      "nodes": "31",
      "leaves": "16",
      "max_depth": "4",
      "avg_leaf_size": "4.0000",
      "max_leaf_primitives": "4",
      "build_ms": "0.0063",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "collinear_degenerate",
      "strategy": "sah",
      "primitives": "64",
      "nodes": "31",
      "leaves": "16",
      "max_depth": "4",
      "avg_leaf_size": "4.0000",
      "max_leaf_primitives": "4",
      "build_ms": "0.0034",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "hand1",
      "strategy": "median",
      "primitives": "17448",
      "nodes": "8191",
      "leaves": "4096",
      "max_depth": "12",
      "avg_leaf_size": "4.2598",
      "max_leaf_primitives": "5",
      "build_ms": "3.9661",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "hand1",
      "strategy": "sah",
      "primitives": "17448",
      "nodes": "8099",
      "leaves": "4050",
      "max_depth": "17",
      "avg_leaf_size": "4.3081",
      "max_leaf_primitives": "8",
      "build_ms": "16.6363",
      "sah_used": "1",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "night",
      "strategy": "median",
      "primitives": "39899",
      "nodes": "16383",
      "leaves": "8192",
      "max_depth": "13",
      "avg_leaf_size": "4.8705",
      "max_leaf_primitives": "5",
      "build_ms": "8.1113",
      "sah_used": "0",
      "valid": "1",
      "stack_capacity": "256"
    },
    {
      "case": "night",
      "strategy": "sah",
      "primitives": "39899",
      "nodes": "17953",
      "leaves": "8977",
      "max_depth": "19",
      "avg_leaf_size": "4.4446",
      "max_leaf_primitives": "7",
      "build_ms": "24.2966",
      "sah_used": "1",
      "valid": "1",
      "stack_capacity": "256"
    }
  ],
  "step19_schedule": [
    {
      "role": "static",
      "schedule": "rows",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 2326.9956,
      "steady_total_ms": 2301.5174,
      "steady_trace_ms": 2276.789,
      "steady_startup_ms": 0.294,
      "steady_accumulate_ms": 0.7119,
      "steady_denoise_ms": 18.9366,
      "steady_setup_ms": 0.0819,
      "peak_working_set_mb": 40.109
    },
    {
      "role": "static",
      "schedule": "rows",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 1649.1294,
      "steady_total_ms": 1507.7218,
      "steady_trace_ms": 1497.5123,
      "steady_startup_ms": 0.6709,
      "steady_accumulate_ms": 0.8608,
      "steady_denoise_ms": 10.0603,
      "steady_setup_ms": 0.1485,
      "peak_working_set_mb": 40.238
    },
    {
      "role": "static",
      "schedule": "rows",
      "threads_requested": 0,
      "threads_actual": 32,
      "first_total_ms": 453.7138,
      "steady_total_ms": 222.7491,
      "steady_trace_ms": 195.4155,
      "steady_startup_ms": 4.5019,
      "steady_accumulate_ms": 1.014,
      "steady_denoise_ms": 25.5933,
      "steady_setup_ms": 0.0953,
      "peak_working_set_mb": 41.062
    },
    {
      "role": "static",
      "schedule": "16x16",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 2510.0373,
      "steady_total_ms": 2169.9742,
      "steady_trace_ms": 2143.935,
      "steady_startup_ms": 0.3258,
      "steady_accumulate_ms": 0.7914,
      "steady_denoise_ms": 18.9508,
      "steady_setup_ms": 0.0741,
      "peak_working_set_mb": 40.07
    },
    {
      "role": "static",
      "schedule": "16x16",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 813.1392,
      "steady_total_ms": 952.3639,
      "steady_trace_ms": 941.8537,
      "steady_startup_ms": 0.5575,
      "steady_accumulate_ms": 0.9173,
      "steady_denoise_ms": 8.8065,
      "steady_setup_ms": 0.1369,
      "peak_working_set_mb": 40.211
    },
    {
      "role": "static",
      "schedule": "16x16",
      "threads_requested": 0,
      "threads_actual": 32,
      "first_total_ms": 554.2876,
      "steady_total_ms": 279.314,
      "steady_trace_ms": 246.3717,
      "steady_startup_ms": 5.6431,
      "steady_accumulate_ms": 2.3244,
      "steady_denoise_ms": 30.4992,
      "steady_setup_ms": 0.1582,
      "peak_working_set_mb": 41.047
    },
    {
      "role": "static",
      "schedule": "32x16",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 2114.6545,
      "steady_total_ms": 2064.9296,
      "steady_trace_ms": 2045.6792,
      "steady_startup_ms": 0.3159,
      "steady_accumulate_ms": 0.5822,
      "steady_denoise_ms": 17.2972,
      "steady_setup_ms": 0.0735,
      "peak_working_set_mb": 40.07
    },
    {
      "role": "static",
      "schedule": "32x16",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 1415.2488,
      "steady_total_ms": 699.5683,
      "steady_trace_ms": 689.2787,
      "steady_startup_ms": 0.5203,
      "steady_accumulate_ms": 0.7288,
      "steady_denoise_ms": 8.2733,
      "steady_setup_ms": 0.1297,
      "peak_working_set_mb": 40.227
    },
    {
      "role": "static",
      "schedule": "32x16",
      "threads_requested": 0,
      "threads_actual": 32,
      "first_total_ms": 452.5593,
      "steady_total_ms": 535.7223,
      "steady_trace_ms": 486.1409,
      "steady_startup_ms": 7.8826,
      "steady_accumulate_ms": 1.2777,
      "steady_denoise_ms": 44.4916,
      "steady_setup_ms": 0.1268,
      "peak_working_set_mb": 41.027
    },
    {
      "role": "preview",
      "schedule": "rows",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 170.7004,
      "steady_total_ms": 154.1482,
      "steady_trace_ms": 153.6894,
      "steady_startup_ms": 0.2725,
      "steady_accumulate_ms": 0.0426,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0049,
      "peak_working_set_mb": 35.551
    },
    {
      "role": "preview",
      "schedule": "rows",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 76.5405,
      "steady_total_ms": 58.871,
      "steady_trace_ms": 58.3671,
      "steady_startup_ms": 0.6196,
      "steady_accumulate_ms": 0.069,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0089,
      "peak_working_set_mb": 35.516
    },
    {
      "role": "preview",
      "schedule": "rows",
      "threads_requested": 0,
      "threads_actual": 32,
      "first_total_ms": 12.2877,
      "steady_total_ms": 15.9634,
      "steady_trace_ms": 15.2559,
      "steady_startup_ms": 5.0737,
      "steady_accumulate_ms": 0.151,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0101,
      "peak_working_set_mb": 35.516
    },
    {
      "role": "preview",
      "schedule": "16x16",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 181.6208,
      "steady_total_ms": 166.6933,
      "steady_trace_ms": 166.1866,
      "steady_startup_ms": 0.3309,
      "steady_accumulate_ms": 0.0639,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0092,
      "peak_working_set_mb": 35.5
    },
    {
      "role": "preview",
      "schedule": "16x16",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 98.3756,
      "steady_total_ms": 57.023,
      "steady_trace_ms": 56.3994,
      "steady_startup_ms": 0.6239,
      "steady_accumulate_ms": 0.0619,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0079,
      "peak_working_set_mb": 35.496
    },
    {
      "role": "preview",
      "schedule": "16x16",
      "threads_requested": 0,
      "threads_actual": 24,
      "first_total_ms": 63.649,
      "steady_total_ms": 75.1367,
      "steady_trace_ms": 74.4854,
      "steady_startup_ms": 3.239,
      "steady_accumulate_ms": 0.0744,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0093,
      "peak_working_set_mb": 35.512
    },
    {
      "role": "preview",
      "schedule": "32x16",
      "threads_requested": 1,
      "threads_actual": 1,
      "first_total_ms": 143.9847,
      "steady_total_ms": 136.7446,
      "steady_trace_ms": 136.2652,
      "steady_startup_ms": 0.1979,
      "steady_accumulate_ms": 0.0417,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0047,
      "peak_working_set_mb": 35.527
    },
    {
      "role": "preview",
      "schedule": "32x16",
      "threads_requested": 4,
      "threads_actual": 4,
      "first_total_ms": 57.871,
      "steady_total_ms": 50.2864,
      "steady_trace_ms": 49.8764,
      "steady_startup_ms": 0.5646,
      "steady_accumulate_ms": 0.0592,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.006,
      "peak_working_set_mb": 35.57
    },
    {
      "role": "preview",
      "schedule": "32x16",
      "threads_requested": 0,
      "threads_actual": 12,
      "first_total_ms": 150.2304,
      "steady_total_ms": 77.788,
      "steady_trace_ms": 77.0971,
      "steady_startup_ms": 2.1039,
      "steady_accumulate_ms": 0.081,
      "steady_denoise_ms": 0.0,
      "steady_setup_ms": 0.0149,
      "peak_working_set_mb": 35.5
    }
  ],
  "step19_viewer_timing": {
    "passes": [
      {
        "phase": "sync",
        "n": 1,
        "total_ms": 1449.81,
        "startup_ms": 6.71,
        "trace_ms": 1400.29,
        "accumulate_ms": 12.15,
        "denoise_ms": 22.61,
        "upload_ms": 37.23,
        "threads": 32,
        "width": 992,
        "height": 558
      },
      {
        "phase": "sync",
        "n": 2,
        "total_ms": 1920.47,
        "startup_ms": 7.44,
        "trace_ms": 1757.12,
        "accumulate_ms": 44.83,
        "denoise_ms": 116.16,
        "upload_ms": 108.52,
        "threads": 32,
        "width": 992,
        "height": 558
      },
      {
        "phase": "sync",
        "n": 3,
        "total_ms": 2619.59,
        "startup_ms": 28.61,
        "trace_ms": 2560.76,
        "accumulate_ms": 11.01,
        "denoise_ms": 44.49,
        "upload_ms": 89.05,
        "threads": 32,
        "width": 992,
        "height": 558
      }
    ],
    "summary": {
      "samples": 3,
      "target": 12,
      "width": 992,
      "height": 558,
      "stale_results_dropped": 0
    }
  },
  "step19_viewer_reset": {
    "passes": [
      {
        "phase": "async",
        "n": 1,
        "total_ms": 547.02,
        "startup_ms": 14.52,
        "trace_ms": 514.59,
        "accumulate_ms": 5.67,
        "denoise_ms": 17.84,
        "upload_ms": 14.63,
        "threads": 30,
        "width": 496,
        "height": 279
      },
      {
        "phase": "async",
        "n": 2,
        "total_ms": 381.3,
        "startup_ms": 10.37,
        "trace_ms": 361.43,
        "accumulate_ms": 2.59,
        "denoise_ms": 15.48,
        "upload_ms": 10.93,
        "threads": 30,
        "width": 496,
        "height": 279
      },
      {
        "phase": "async",
        "n": 3,
        "total_ms": 354.6,
        "startup_ms": 6.16,
        "trace_ms": 334.91,
        "accumulate_ms": 2.67,
        "denoise_ms": 15.59,
        "upload_ms": 10.92,
        "threads": 30,
        "width": 496,
        "height": 279
      },
      {
        "phase": "async",
        "n": 4,
        "total_ms": 577.54,
        "startup_ms": 6.81,
        "trace_ms": 424.86,
        "accumulate_ms": 2.59,
        "denoise_ms": 148.52,
        "upload_ms": 16.33,
        "threads": 30,
        "width": 496,
        "height": 279
      }
    ],
    "summary": {
      "samples": 4,
      "target": 4,
      "width": 496,
      "height": 279,
      "stale_results_dropped": 1
    }
  },
  "step19_viewer_drag": {
    "drag_previews": 42,
    "drag_seconds": 2.002,
    "preview_passes": 42,
    "restored_passes": 12,
    "preview_mean": {
      "total_ms": 36.47190476190477,
      "startup_ms": 10.371190476190474,
      "trace_ms": 35.1154761904762,
      "accumulate_ms": 0.13880952380952385,
      "denoise_ms": 0.0,
      "upload_ms": 0.9304761904761906
    },
    "restored_mean": {
      "total_ms": 1390.6783333333335,
      "startup_ms": 6.364166666666667,
      "trace_ms": 1353.61,
      "accumulate_ms": 8.059166666666664,
      "denoise_ms": 24.078333333333333,
      "upload_ms": 37.86416666666667
    },
    "summary": {
      "samples": 12,
      "target": 12,
      "width": 992,
      "height": 558,
      "stale_results_dropped": 1
    }
  },
  "step20_max_frame_diff": {
    "hand1_median_vs_brute": 0.0,
    "hand1_sah_vs_brute": 0.0,
    "hand4_median_vs_brute": 0.0,
    "hand4_sah_vs_brute": 0.0,
    "hand16_median_vs_brute": 0.0,
    "hand16_sah_vs_brute": 0.0,
    "night_median_vs_brute": 0.0,
    "night_sah_vs_brute": 0.0
  },
  "step20_groups": [
    {
      "group": "hand1",
      "primitives": "17448",
      "median_build_ms": "15.3409",
      "sah_build_ms": "61.6965",
      "brute_frame_ms": "1402.2709",
      "median_frame_ms": "2.1580",
      "sah_frame_ms": "2.3080",
      "median_speedup_vs_brute": "649.8012",
      "sah_speedup_vs_brute": "607.5697",
      "sah_vs_median_frame_ratio": "0.9350",
      "median_total_ms": "17.4989",
      "sah_total_ms": "64.0045",
      "median_ray_mismatches": "0",
      "sah_ray_mismatches": "0",
      "sah_vs_median_ray_mismatches": "0",
      "median_frame_diff_pixels": "0",
      "sah_frame_diff_pixels": "0",
      "sah_vs_median_frame_diff_pixels": "0",
      "brute_ray_check_ms": "3365.9095",
      "median_ray_check_ms": "2.4074",
      "sah_ray_check_ms": "2.1906"
    },
    {
      "group": "hand4",
      "primitives": "69792",
      "median_build_ms": "19.8982",
      "sah_build_ms": "56.9220",
      "brute_frame_ms": "5612.9422",
      "median_frame_ms": "2.5770",
      "sah_frame_ms": "1.9269",
      "median_speedup_vs_brute": "2178.0917",
      "sah_speedup_vs_brute": "2912.9390",
      "sah_vs_median_frame_ratio": "1.3374",
      "median_total_ms": "22.4752",
      "sah_total_ms": "58.8489",
      "median_ray_mismatches": "0",
      "sah_ray_mismatches": "0",
      "sah_vs_median_ray_mismatches": "0",
      "median_frame_diff_pixels": "0",
      "sah_frame_diff_pixels": "0",
      "sah_vs_median_frame_diff_pixels": "0",
      "brute_ray_check_ms": "4367.2761",
      "median_ray_check_ms": "1.4254",
      "sah_ray_check_ms": "0.8458"
    },
    {
      "group": "hand16",
      "primitives": "279168",
      "median_build_ms": "93.4099",
      "sah_build_ms": "255.4893",
      "brute_frame_ms": "28354.1571",
      "median_frame_ms": "2.0986",
      "sah_frame_ms": "2.1626",
      "median_speedup_vs_brute": "13510.9869",
      "sah_speedup_vs_brute": "13111.1427",
      "sah_vs_median_frame_ratio": "0.9704",
      "median_total_ms": "95.5085",
      "sah_total_ms": "257.6519",
      "median_ray_mismatches": "0",
      "sah_ray_mismatches": "0",
      "sah_vs_median_ray_mismatches": "0",
      "median_frame_diff_pixels": "0",
      "sah_frame_diff_pixels": "0",
      "sah_vs_median_frame_diff_pixels": "0",
      "brute_ray_check_ms": "35079.2983",
      "median_ray_check_ms": "1.3778",
      "sah_ray_check_ms": "1.6051"
    },
    {
      "group": "night",
      "primitives": "39899",
      "median_build_ms": "7.8557",
      "sah_build_ms": "28.0178",
      "brute_frame_ms": "8668.6005",
      "median_frame_ms": "93.5299",
      "sah_frame_ms": "9.3496",
      "median_speedup_vs_brute": "92.6827",
      "sah_speedup_vs_brute": "927.1627",
      "sah_vs_median_frame_ratio": "10.0036",
      "median_total_ms": "101.3856",
      "sah_total_ms": "37.3674",
      "median_ray_mismatches": "0",
      "sah_ray_mismatches": "0",
      "sah_vs_median_ray_mismatches": "0",
      "median_frame_diff_pixels": "0",
      "sah_frame_diff_pixels": "0",
      "sah_vs_median_frame_diff_pixels": "0",
      "brute_ray_check_ms": "3694.5694",
      "median_ray_check_ms": "19.7458",
      "sah_ray_check_ms": "3.2780"
    }
  ]
}
```
