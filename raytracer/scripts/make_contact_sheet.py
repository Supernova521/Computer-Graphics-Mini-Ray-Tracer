#!/usr/bin/env python3
# ============================================================================
#  scripts/make_contact_sheet.py  —— 把六组同机位对照拼成一张验收图
# ============================================================================
#  输入：../renders/final/*.ppm（run_final.ps1 生成）
#  输出：../renders/final_contact_sheet.png
#
#  版式：3 列缩略图，每组一行小标题；最后一行是主视觉。
#  中文字体优先使用 Windows 的微软雅黑，找不到则退回默认字体。
# ============================================================================

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

PROJECT = Path(__file__).resolve().parents[2]
FINAL = PROJECT / "renders" / "final"
OUT = PROJECT / "renders" / "final_contact_sheet.png"

THUMB_W = 460
THUMB_H = int(THUMB_W * 9 / 16)

# (section title, [(file, label), ...])
GROUPS = [
    ("Reflection / 倒影", [
        ("final_reflection_on.ppm", "Mirror ON"),
        ("final_reflection_off.ppm", "Mirror OFF"),
    ]),
    ("Refraction / 折射", [
        ("final_refraction_ior100.ppm", "IOR 1.00"),
        ("final_refraction_ior150.ppm", "IOR 1.50"),
    ]),
    ("Metal roughness / 铜环粗糙度", [
        ("final_roughness_012.ppm", "roughness 0.12"),
        ("final_roughness_035.ppm", "roughness 0.35"),
        ("final_roughness_065.ppm", "roughness 0.65"),
    ]),
    ("Environment rotation / 环境旋转", [
        ("final_env_000.ppm", "env 0°"),
        ("final_env_090.ppm", "env 90°"),
        ("final_env_180.ppm", "env 180°"),
    ]),
    ("Point vs area light / 点光与面光", [
        ("final_light_point.ppm", "point light"),
        ("final_light_area.ppm", "area light"),
    ]),
    ("Pixel spp / 像素采样数", [
        ("final_spp_1.ppm", "spp 1"),
        ("final_spp_2.ppm", "spp 2"),
        ("final_spp_4.ppm", "spp 4"),
    ]),
]


def load_font(size):
    candidates = [
        r"C:\Windows\Fonts\msyh.ttc",
        r"C:\Windows\Fonts\simhei.ttf",
        r"C:\Windows\Fonts\simsun.ttc",
    ]
    for path in candidates:
        if Path(path).exists():
            try:
                return ImageFont.truetype(path, size)
            except OSError:
                pass
    return ImageFont.load_default()


def main():
    font_title = load_font(30)
    font_section = load_font(24)
    font_label = load_font(18)

    # 先计算行高：每个 section 标题 + 一行缩略图。
    rows = []
    for title, items in GROUPS:
        rows.append((title, items))
    hero_path = FINAL / "final_hero.ppm"

    margin = 24
    section_h = 34
    label_h = 28
    row_h = section_h + THUMB_H + label_h + 16
    hero_h = int((OUT.parent / "final" / "final_hero.ppm").exists()) * 0
    total_h = margin * 2 + 70 + row_h * len(rows) + (THUMB_H + 60 if hero_path.exists() else 0)
    total_w = margin * 2 + THUMB_W * 3 + 24 * 2

    canvas = Image.new("RGB", (total_w, total_h), (18, 24, 34))
    draw = ImageDraw.Draw(canvas)

    draw.text((margin, margin), "Night Chart Room · Mini Ray Tracer", font=font_title,
              fill=(230, 238, 250))
    draw.text((margin, margin + 40), "All six comparisons use the fixed Night Chart Room camera",
              font=font_label, fill=(150, 185, 210))

    y = margin + 80
    for title, items in rows:
        draw.text((margin, y), title, font=font_section, fill=(120, 210, 230))
        y += section_h
        for i, (name, label) in enumerate(items):
            path = FINAL / name
            x = margin + i * (THUMB_W + 24)
            if path.exists():
                img = Image.open(path).convert("RGB").resize(
                    (THUMB_W, THUMB_H), Image.LANCZOS)
                canvas.paste(img, (x, y))
            else:
                draw.rectangle([x, y, x + THUMB_W, y + THUMB_H],
                               outline=(90, 100, 120))
                draw.text((x + 12, y + 12), "missing", font=font_label,
                          fill=(200, 120, 120))
            draw.text((x, y + THUMB_H + 4), label, font=font_label,
                      fill=(200, 215, 230))
        y += THUMB_H + label_h + 16

    if hero_path.exists():
        hero = Image.open(hero_path).convert("RGB")
        scale = min((total_w - margin * 2) / hero.width,
                    (THUMB_H + 40) / hero.height)
        size = (int(hero.width * scale), int(hero.height * scale))
        hero = hero.resize(size, Image.LANCZOS)
        canvas.paste(hero, ((total_w - size[0]) // 2, y))
        draw.text((margin, y + size[1] + 6), "Hero image / 主视觉（900×506, 3 spp, M=6）",
                  font=font_label, fill=(200, 215, 230))

    canvas.save(OUT)
    print(f"wrote {OUT} ({canvas.width}x{canvas.height})")


if __name__ == "__main__":
    main()
