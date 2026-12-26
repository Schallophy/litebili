#!/usr/bin/env python3
"""Generate the litebili app icon from flat vector shapes.

Usage:
    python3 scripts/generate_icon.py
Requires Pillow (pip install pillow) and macOS `iconutil`.
"""

from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw

SIZE = 1024
SS = 2  # supersampling factor for crisp anti-aliased edges

BG = (0, 0, 0, 255)
WHITE = (248, 249, 252, 255)
BRAND_DARK = (24, 24, 27, 255)
PINK = (255, 122, 158, 255)

# All coordinates below are on a 1024 × 1024 canvas.
ICON_BOX = (105, 105, 919, 919)
ICON_RADIUS = 214

FRAME_BOX = (242, 372, 780, 726)
FRAME_RADIUS = 100
FRAME_STROKE = 60
FRAME_INNER_RADIUS = 44

# White frame is cut along A → B; the pink corner sits below a parallel line,
# leaving a dark diagonal gap between them.
CUT_A = (600, 726)
CUT_B = (780, 562)
PINK_A = (628, 726)
PINK_B = (780, 584)

EYE_WIDTH = 46
EYE_HEIGHT = 124
EYE_RADIUS = 23
EYE_TOP = 494
EYE_OFFSET = 72

ANTENNA_WIDTH = 60
ANTENNA_CAP = 30
ANTENNA_TOP_Y = 286
ANTENNA_BOTTOM_Y = 382
ANTENNA_TOP_OFFSET = 117
ANTENNA_BOTTOM_OFFSET = 62


def s(value: float) -> float:
    return value * SS


def box(values: tuple[float, float, float, float]) -> tuple[float, float, float, float]:
    return tuple(s(v) for v in values)  # type: ignore[return-value]


def rounded_mask(rect: tuple[float, float, float, float], radius: float, fill: int = 255) -> Image.Image:
    mask = Image.new("L", (SIZE * SS, SIZE * SS), 0)
    ImageDraw.Draw(mask).rounded_rectangle(box(rect), radius=s(radius), fill=fill)
    return mask


def draw_icon(with_background: bool = True, foreground: tuple[int, int, int, int] = WHITE) -> Image.Image:
    canvas_size = SIZE * SS
    icon = Image.new("RGBA", (canvas_size, canvas_size), (0, 0, 0, 0))

    # 1. Solid rounded-square background (optional: the sidebar mark is transparent).
    if with_background:
        background_mask = rounded_mask(ICON_BOX, ICON_RADIUS)
        background = Image.new("RGBA", (canvas_size, canvas_size), BG)
        icon.paste(background, (0, 0), background_mask)

    # 2. White TV frame: antennae, outer rounded rectangle, inner cut-out.
    frame_mask = Image.new("L", (canvas_size, canvas_size), 0)
    frame_draw = ImageDraw.Draw(frame_mask)
    cx = (FRAME_BOX[0] + FRAME_BOX[2]) / 2.0

    for sign in (-1.0, 1.0):
        top = (cx + sign * ANTENNA_TOP_OFFSET, ANTENNA_TOP_Y)
        bottom = (cx + sign * ANTENNA_BOTTOM_OFFSET, ANTENNA_BOTTOM_Y)
        frame_draw.line(
            [(s(top[0]), s(top[1])), (s(bottom[0]), s(bottom[1]))],
            fill=255,
            width=int(s(ANTENNA_WIDTH)),
        )
        frame_draw.ellipse(
            box((top[0] - ANTENNA_CAP, top[1] - ANTENNA_CAP, top[0] + ANTENNA_CAP, top[1] + ANTENNA_CAP)),
            fill=255,
        )
        frame_draw.ellipse(
            box((bottom[0] - ANTENNA_CAP, bottom[1] - ANTENNA_CAP, bottom[0] + ANTENNA_CAP, bottom[1] + ANTENNA_CAP)),
            fill=255,
        )

    frame_draw.rounded_rectangle(box(FRAME_BOX), radius=s(FRAME_RADIUS), fill=255)
    inner_box = (
        FRAME_BOX[0] + FRAME_STROKE,
        FRAME_BOX[1] + FRAME_STROKE,
        FRAME_BOX[2] - FRAME_STROKE,
        FRAME_BOX[3] - FRAME_STROKE,
    )
    frame_draw.rounded_rectangle(box(inner_box), radius=s(FRAME_INNER_RADIUS), fill=0)

    # Eyes inside the screen.
    for sign in (-1.0, 1.0):
        eye_center_x = cx + sign * EYE_OFFSET
        eye_box = (
            eye_center_x - EYE_WIDTH / 2.0,
            EYE_TOP,
            eye_center_x + EYE_WIDTH / 2.0,
            EYE_TOP + EYE_HEIGHT,
        )
        frame_draw.rounded_rectangle(box(eye_box), radius=s(EYE_RADIUS), fill=255)

    # Diagonal cut at the bottom-right of the white frame.
    frame_draw.polygon(
        [
            (s(CUT_A[0]), s(CUT_A[1])),
            (s(CUT_B[0]), s(CUT_B[1])),
            (s(SIZE), s(CUT_B[1])),
            (s(SIZE), s(SIZE)),
            (s(CUT_A[0]), s(SIZE)),
        ],
        fill=0,
    )

    white = Image.new("RGBA", (canvas_size, canvas_size), foreground)
    icon.paste(white, (0, 0), frame_mask)

    # 3. Pink bottom-right corner: diagonal wedge intersected with the outer frame shape.
    outer_mask = rounded_mask(FRAME_BOX, FRAME_RADIUS)
    wedge_mask = Image.new("L", (canvas_size, canvas_size), 0)
    ImageDraw.Draw(wedge_mask).polygon(
        [
            (s(PINK_A[0]), s(PINK_A[1])),
            (s(PINK_B[0]), s(PINK_B[1])),
            (s(SIZE), s(PINK_B[1])),
            (s(SIZE), s(SIZE)),
            (s(PINK_A[0]), s(SIZE)),
        ],
        fill=255,
    )
    pink_mask = ImageChops.multiply(outer_mask, wedge_mask)
    pink = Image.new("RGBA", (canvas_size, canvas_size), PINK)
    icon.paste(pink, (0, 0), pink_mask)

    return icon.resize((SIZE, SIZE), Image.Resampling.LANCZOS)


def main() -> int:
    root = Path(__file__).resolve().parent.parent
    assets = root / "assets"
    assets.mkdir(exist_ok=True)

    master = draw_icon()
    master_path = assets / "AppIcon-1024.png"
    master.save(master_path)

    # 透明图层：同时用于 Icon Composer 前景与侧栏品牌图形。
    mark = draw_icon(with_background=False)
    icon_dir = assets / "AppIcon.icon"
    if icon_dir.exists():
        shutil.rmtree(icon_dir)
    (icon_dir / "Assets").mkdir(parents=True)
    mark.save(icon_dir / "Assets" / "LiteBili.png")
    (icon_dir / "icon.json").write_text(
        """{
  "fill" : { "solid" : "srgb:0.00000,0.00000,0.00000,1.00000" },
  "groups" : [
    {
      "layers" : [
        { "glass" : true, "image-name" : "LiteBili.png", "name" : "LiteBili" }
      ]
    }
  ],
  "supported-platforms" : { "squares" : [ "macOS" ] }
}
""",
        encoding="utf-8",
    )

    bounds = mark.getbbox()
    if bounds is None:
        print("brand mark is empty", file=sys.stderr)
        return 1
    padding = 32
    crop = (
        max(0, bounds[0] - padding),
        max(0, bounds[1] - padding),
        min(SIZE, bounds[2] + padding),
        min(SIZE, bounds[3] + padding),
    )
    mark_path = assets / "BrandMark.png"
    mark.crop(crop).save(mark_path)

    # 浅色侧栏使用深色版本的同形图形，粉色切角保持不变。
    mark_on_light = draw_icon(with_background=False, foreground=BRAND_DARK)
    light_mark_path = assets / "BrandMark-OnLight.png"
    mark_on_light.crop(crop).save(light_mark_path)

    temp_dir = Path(tempfile.mkdtemp(prefix="litebili-icon-"))
    iconset = temp_dir / "litebili.iconset"
    iconset.mkdir()
    try:
        for base in (16, 32, 128, 256, 512):
            for scale, suffix in ((1, ""), (2, "@2x")):
                pixels = base * scale
                resized = master.resize((pixels, pixels), Image.Resampling.LANCZOS)
                resized.save(iconset / f"icon_{base}x{base}{suffix}.png")
        subprocess.run(
            ["iconutil", "-c", "icns", str(iconset), "-o", str(assets / "AppIcon.icns")],
            check=True,
        )

        # macOS 26+ 使用 Icon Composer 资源；传统 AppIcon.icns 继续供旧系统回退。
        compiled_dir = temp_dir / "compiled"
        compiled_dir.mkdir()
        subprocess.run(
            [
                "xcrun", "actool", str(icon_dir),
                "--compile", str(compiled_dir),
                "--app-icon", "AppIcon",
                "--enable-on-demand-resources", "NO",
                "--enable-icon-stack-fallback-generation", "disabled",
                "--development-region", "en",
                "--target-device", "mac",
                "--platform", "macosx",
                "--minimum-deployment-target", "13.0",
                "--output-partial-info-plist", str(compiled_dir / "partial.plist"),
                "--warnings", "--errors",
            ],
            check=True,
            stdout=subprocess.DEVNULL,
        )
        shutil.copyfile(compiled_dir / "Assets.car", assets / "Assets.car")
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)

    print(f"wrote {master_path.relative_to(root)}, assets/BrandMark.png, assets/BrandMark-OnLight.png, "
          "assets/AppIcon.icns, assets/AppIcon.icon and assets/Assets.car")
    return 0


if __name__ == "__main__":
    sys.exit(main())
