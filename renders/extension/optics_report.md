# Steps 13-16 optics verification

Generated: 2026-12-21T20:19:49+08:00

Overall: **PASS**

| Check | Result |
|---|---|
| step13.files | PASS |
| step13.ior1_matches_no_sphere | PASS |
| step13.ior15_normal_incidence_transmission | PASS |
| step13.binary_shadow_is_black | PASS |
| step13.transmissive_changes_shadow | PASS |
| step13.no_sphere_is_visible | PASS |
| step14.files | PASS |
| step14.center_is_thicker_than_edge | PASS |
| step14.blue_matches_beer_lambert | PASS |
| step14.amber_matches_beer_lambert | PASS |
| step14.blue_absorbs_red_most | PASS |
| step14.amber_absorbs_blue_most | PASS |
| step15.files | PASS |
| step15.roughness_broadens_highlights | PASS |
| step15.pure_metal_beats_legacy_blowout | PASS |
| step15.direct_and_environment_both_contribute | PASS |
| step15.night_split_images_differ | PASS |
| step16.files | PASS |
| step16.cold_fill_changes_image | PASS |
| step16.final_lights_change_mirror_region | PASS |
| step16.mirror_core_wall_and_pole_are_distinct | PASS |
| step16.beacon_fill_is_not_self_occluded | PASS |
| step16.power_increases_brightness | PASS |
| step16.size_changes_shadow_image | PASS |
| step16.renders_csv_exists | PASS |
| step16.Le_times_area_invariant | PASS |
| step16.Le_decreases_when_area_grows | PASS |
| step16.ior100_comparison_changes_glass_region | PASS |
| step16.viewer_screenshot | PASS |

## Selected parameters

- Step 15 brass: pure metal (metallic=1, specularScale=1), roughness outer-ring-brass=0.3, inner-ring-brass=0.12, base-brass=0.55, mirror-frame-brass=0.3
- Step 14 glass: clear=(0,0,0), blue=(0.38,0.11,0.045), amber=(0.045,0.12,0.40) per unit length.

## Key metrics

```json
{
  "step13_no_sphere_vs_ior100": {
    "max_abs_diff": 2.384185791015625e-07,
    "rmse": 1.1497013132604948e-08
  },
  "step13_shadow_probe": {
    "world_point": [
      -1.072340425531915,
      0.0,
      -0.9829787234042556
    ],
    "pixel": [
      232.61515818741532,
      242.2746595552768
    ],
    "no_sphere_rgb": [
      0.3263701425523174,
      0.3263701425523174,
      0.3185994266247263
    ],
    "ior150_rgb": [
      0.3007825156863855,
      0.3007825156863855,
      0.2936210322136782
    ],
    "ior150_ratio": [
      0.9215993636371618,
      0.9215993636371618,
      0.9215993742497541
    ],
    "binary_rgb": [
      0.0,
      0.0,
      0.0
    ]
  },
  "step13_binary_vs_transmissive_mean_abs_diff": 0.023230766612200433,
  "step14_geometry": {
    "center_impact_over_radius": 0.008373833340966322,
    "center_chord": 1.4999766261229466,
    "edge_impact_over_radius": 0.6540056626916955,
    "edge_chord": 1.349917254192714,
    "radius": 0.75,
    "ior": 1.5
  },
  "step14_blue": {
    "center_measured": [
      0.5651554235057961,
      0.8475791795862495,
      0.9345697954412612
    ],
    "center_predicted": [
      0.565530461760233,
      0.8478958841326697,
      0.9347287037860315
    ],
    "edge_measured": [
      0.598818025595425,
      0.8619938167548974,
      0.9410498300379323
    ],
    "edge_predicted": [
      0.598715616968444,
      0.8620078531637181,
      0.9410619790845988
    ],
    "max_relative_error": 0.0006631618980693741
  },
  "step14_amber": {
    "center_measured": [
      0.9345555058732812,
      0.8349411987818084,
      0.5488087530052222
    ],
    "center_predicted": [
      0.9347287037860315,
      0.8352725542349451,
      0.5488167672602965
    ],
    "edge_measured": [
      0.9410421864458736,
      0.8504385733925943,
      0.5832293296289003
    ],
    "edge_predicted": [
      0.9410619790845988,
      0.8504496490354401,
      0.5827675406830282
    ],
    "max_relative_error": 0.0007924067722284004
  },
  "step15_highlight_coverage": {
    "pure_r012": {
      "roughness": 0.12,
      "coverage_above_0.65": 0.020892857142857144,
      "pixels_above_0.65": 1755,
      "roi_pixels": 84000,
      "max_linear_luminance": 1510.5807633911131
    },
    "pure_r030": {
      "roughness": 0.3,
      "coverage_above_0.65": 0.09159523809523809,
      "pixels_above_0.65": 7694,
      "roi_pixels": 84000,
      "max_linear_luminance": 293.53568130187983
    },
    "pure_r055": {
      "roughness": 0.55,
      "coverage_above_0.65": 0.17376190476190476,
      "pixels_above_0.65": 14596,
      "roi_pixels": 84000,
      "max_linear_luminance": 294.1519791931152
    },
    "legacy_r030": {
      "roughness": 0.3,
      "metallic": 0.0,
      "specular_scale": 0.12,
      "coverage_above_0.65": 0.2873095238095238,
      "pixels_above_0.65": 24134
    },
    "roi": "x=230..580, y=130..370 of 800x450",
    "threshold": "sRGB luminance > 0.65"
  },
  "step15_brass_split_r030": {
    "mean_direct_contribution_in_roi": 0.3116918283506996,
    "mean_environment_contribution_in_roi": 0.19914885972918814,
    "direct_vs_composite_mean_abs_diff": 0.05349412318262488,
    "env_vs_composite_mean_abs_diff": 0.10802359193448291
  },
  "step15_night_split": {
    "direct_vs_composite_mean_abs_diff": 0.050598136891290384,
    "env_vs_composite_mean_abs_diff": 0.15352612737170795
  },
  "step16_light_steps": {
    "main_to_mainfill_mean_abs_diff": 0.0065784108351695505,
    "mainfill_to_final_mean_abs_diff": 0.006437340663185118,
    "final_minus_mainfill_mirror_mean_lum": 0.05701419035755478
  },
  "step16_mirror_regions": {
    "beacon_core_luminance": 0.7774861484593838,
    "pole_luminance": 0.13306521942110178,
    "blue_wall_luminance": 0.42307547303921567,
    "pole_over_wall": 0.3145188693289429,
    "mirror_roi_mean_luminance": 0.4264184167243368
  },
  "step16_beacon_fill": {
    "mean_abs_diff": 0.002975626361655773,
    "pixels_above_0.01": 4155,
    "mean_luminance_on": 0.01014987107502723,
    "mean_luminance_off": 0.0071644098992374745
  },
  "step16_power_sweep_mean_linear_luminance": {
    "025": 0.04158208822422767,
    "050": 0.07776404112904897,
    "100": 0.15012794636037638
  },
  "step16_size_sweep_mean_linear_luminance": {
    "075": 0.1552123044215144,
    "100": 0.15012794636037638,
    "150": 0.14975703729312462
  },
  "step16_le_a": {
    "le": {
      "step16_power_100": [
        170.455,
        146.591,
        119.318
      ],
      "step16_size_075": [
        303.03,
        260.606,
        212.121
      ],
      "step16_size_100": [
        170.455,
        146.591,
        119.318
      ],
      "step16_size_150": [
        75.758,
        65.152,
        53.03
      ]
    },
    "le_a": {
      "step16_power_100": [
        600.0,
        516.0,
        420.0
      ],
      "step16_size_075": [
        600.0,
        516.0,
        420.0
      ],
      "step16_size_100": [
        600.0,
        516.0,
        420.0
      ],
      "step16_size_150": [
        600.0,
        516.0,
        420.0
      ]
    }
  },
  "step16_ior100_vs_final": {
    "mean_abs_diff": 0.03585743064515575,
    "sphere_region_mean_abs_diff": 0.11795465626471609,
    "sphere_region_changed_fraction": 0.38593548387096777
  }
}
```
