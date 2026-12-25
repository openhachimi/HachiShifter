#!/usr/bin/env python3
"""Render the HachiShifter DMG background and a Finder-style preview.

Requires Pillow and macOS system fonts/icons.  Run with:
    PYTHONPATH=build/tools-python python3 tools/render_macos_dmg_art.py
"""

from __future__ import annotations

import argparse
import math
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont


ROOT = Path(__file__).resolve().parent.parent
AVENIR = Path("/System/Library/Fonts/Avenir Next.ttc")
CJK = Path("/System/Library/Fonts/Hiragino Sans GB.ttc")
APPLICATIONS_ICON = Path(
    "/System/Library/CoreServices/CoreTypes.bundle/Contents/Resources/"
    "ApplicationsFolderIcon.icns"
)

W, H = 800, 450
S = 2

INK = "#3f2612"
INK_SOFT = "#7d5a3a"
GOLD = "#cb932c"
GOLD_DEEP = "#b77b18"
CREAM = "#fffaf2"


def scaled(value: float) -> int:
    return int(round(value * S))


def mix(a: tuple[int, int, int], b: tuple[int, int, int], t: float):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def font(path: Path, size: float, index: int = 0) -> ImageFont.FreeTypeFont:
    return ImageFont.truetype(str(path), scaled(size), index=index)


def tracked_width(text: str, face: ImageFont.FreeTypeFont, tracking: float) -> float:
    return sum(face.getlength(ch) for ch in text) + scaled(tracking) * (len(text) - 1)


def draw_tracked(
    draw: ImageDraw.ImageDraw,
    center: tuple[float, float],
    text: str,
    face: ImageFont.FreeTypeFont,
    colour: str,
    tracking: float,
) -> None:
    x = center[0] * S - tracked_width(text, face, tracking) / 2
    for ch in text:
        draw.text((x, center[1] * S), ch, font=face, fill=colour, anchor="lm")
        x += face.getlength(ch) + scaled(tracking)


def cubic(
    p0: tuple[float, float],
    p1: tuple[float, float],
    p2: tuple[float, float],
    p3: tuple[float, float],
    count: int = 90,
):
    points = []
    for index in range(count + 1):
        t = index / count
        u = 1 - t
        points.append(
            (
                (u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0]) * S,
                (u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]) * S,
            )
        )
    return points


def sparkle(draw: ImageDraw.ImageDraw, center: tuple[float, float], radius: float, fill) -> None:
    cx, cy = center[0] * S, center[1] * S
    r, waist = radius * S, radius * S * 0.22
    points = []
    for index in range(8):
        angle = -math.pi / 2 + index * math.pi / 4
        reach = r if index % 2 == 0 else waist
        points.append((cx + math.cos(angle) * reach, cy + math.sin(angle) * reach))
    draw.polygon(points, fill=fill)


def radial_halos(background: Image.Image) -> None:
    glow = Image.new("RGBA", background.size)
    draw = ImageDraw.Draw(glow)
    for cx, cy, radius, alpha in ((400, 40, 190, 125), (200, 230, 126, 150), (600, 230, 126, 135)):
        draw.ellipse(
            ((cx - radius) * S, (cy - radius) * S, (cx + radius) * S, (cy + radius) * S),
            fill=(255, 255, 255, alpha),
        )
    glow = glow.filter(ImageFilter.GaussianBlur(scaled(34)))
    background.alpha_composite(glow)

    rings = Image.new("RGBA", background.size)
    draw = ImageDraw.Draw(rings)
    for cx, cy, radius in ((200, 230, 109), (600, 230, 109)):
        draw.ellipse(
            ((cx - radius) * S, (cy - radius) * S, (cx + radius) * S, (cy + radius) * S),
            outline=(193, 148, 72, 72),
            width=scaled(1.25),
        )
    background.alpha_composite(rings)


def bottom_corner_arcs(background: Image.Image) -> None:
    layer = Image.new("RGBA", background.size)
    draw = ImageDraw.Draw(layer)
    for cx, cy, radius, colour in (
        (20, 424, 95, (202, 154, 77, 58)),
        (20, 424, 112, (202, 154, 77, 35)),
        (780, 424, 95, (202, 154, 77, 58)),
        (780, 424, 112, (202, 154, 77, 35)),
    ):
        draw.arc(
            ((cx - radius) * S, (cy - radius) * S, (cx + radius) * S, (cy + radius) * S),
            180,
            360,
            fill=colour,
            width=scaled(1.25),
        )
    background.alpha_composite(layer)


def install_arrow(background: Image.Image) -> None:
    shadow = Image.new("RGBA", background.size)
    pointer = Image.new("RGBA", background.size)
    sdraw = ImageDraw.Draw(shadow)
    pdraw = ImageDraw.Draw(pointer)
    p0, p1, p2, p3 = (303, 243), (343, 151), (457, 151), (497, 243)
    points = cubic(p0, p1, p2, p3)
    for index in range(len(points) - 1):
        t = index / (len(points) - 1)
        colour = mix((219, 158, 62), (187, 127, 27), t)
        x1, y1 = points[index]
        x2, y2 = points[index + 1]
        width = scaled(4.2)
        sdraw.line((x1 + scaled(1), y1 + scaled(4), x2 + scaled(1), y2 + scaled(4)), fill=(84, 49, 16, 40), width=width)
        pdraw.line((x1, y1, x2, y2), fill=(*colour, 255), width=width)
        pdraw.ellipse((x2 - width / 2, y2 - width / 2, x2 + width / 2, y2 + width / 2), fill=(*colour, 255))
    dx, dy = p3[0] - p2[0], p3[1] - p2[1]
    length = math.hypot(dx, dy)
    ux, uy = dx / length, dy / length
    nx, ny = -uy, ux
    end = (p3[0] * S, p3[1] * S)
    tip = (end[0] + ux * scaled(9), end[1] + uy * scaled(9))
    base = (end[0] - ux * scaled(11), end[1] - uy * scaled(11))
    head = [
        tip,
        (base[0] + nx * scaled(8.5), base[1] + ny * scaled(8.5)),
        (base[0] - nx * scaled(8.5), base[1] - ny * scaled(8.5)),
    ]
    pdraw.polygon(head, fill=(178, 117, 19, 255))
    shadow = shadow.filter(ImageFilter.GaussianBlur(scaled(2.4)))
    background.alpha_composite(shadow)
    background.alpha_composite(pointer)

    beads = Image.new("RGBA", background.size)
    bdraw = ImageDraw.Draw(beads)
    for t in (0.18, 0.5, 0.82):
        x = (
            (1 - t) ** 3 * p0[0]
            + 3 * (1 - t) ** 2 * t * p1[0]
            + 3 * (1 - t) * t * t * p2[0]
            + t**3 * p3[0]
        ) * S
        y = (
            (1 - t) ** 3 * p0[1]
            + 3 * (1 - t) ** 2 * t * p1[1]
            + 3 * (1 - t) * t * t * p2[1]
            + t**3 * p3[1]
        ) * S
        radius = scaled(4.5)
        bdraw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=(255, 250, 239, 235))
        inner = scaled(2.1)
        bdraw.ellipse((x - inner, y - inner, x + inner, y + inner), fill=(207, 148, 48, 255))
    background.alpha_composite(beads)


def render_background() -> Image.Image:
    gradient = Image.new("RGB", (1, H * S))
    top, bottom = (255, 252, 245), (249, 232, 207)
    for y in range(H * S):
        # Ease into the warm lower glow rather than using a linear ramp.
        t = (y / (H * S - 1)) ** 1.35
        gradient.putpixel((0, y), mix(top, bottom, t))
    background = gradient.resize((W * S, H * S), Image.Resampling.BICUBIC).convert("RGBA")

    radial_halos(background)
    bottom_corner_arcs(background)
    install_arrow(background)

    decoration = Image.new("RGBA", background.size)
    draw = ImageDraw.Draw(decoration)
    for center, radius, alpha in (
        ((126, 38), 6.0, 115),
        ((683, 47), 4.0, 105),
        ((672, 87), 2.4, 92),
        ((118, 83), 2.7, 85),
    ):
        sparkle(draw, center, radius, (202, 147, 54, alpha))
    background.alpha_composite(decoration)

    draw = ImageDraw.Draw(background)
    title_face = font(AVENIR, 42, 0)
    parts = (("HachiShifter", INK), (" Next", GOLD_DEEP))
    total_width = sum(title_face.getlength(part) for part, _ in parts)
    x = W * S / 2 - total_width / 2
    for part, colour in parts:
        draw.text((x, scaled(61)), part, font=title_face, fill=colour, anchor="lm")
        x += title_face.getlength(part)

    caption_face = font(AVENIR, 9.6, 5)
    caption = "SINGING VOICE EDITOR"
    caption_half = tracked_width(caption, caption_face, 2.0) / (2 * S)
    draw_tracked(draw, (400, 95), caption, caption_face, INK_SOFT, 2.0)
    for direction in (-1, 1):
        start = 400 + direction * (caption_half + 14)
        end = 400 + direction * (caption_half + 46)
        draw.line((start * S, 95 * S, end * S, 95 * S), fill=(199, 151, 78, 150), width=scaled(1))
        draw.ellipse(
            (end * S - scaled(1.7), 95 * S - scaled(1.7), end * S + scaled(1.7), 95 * S + scaled(1.7)),
            fill=(199, 151, 78, 185),
        )

    label_face = font(CJK, 13.2, 2)
    label = "拖入 Applications 文件夹即可安装"
    label_width = draw.textlength(label, font=label_face) / S
    pill = Image.new("RGBA", background.size)
    pdraw = ImageDraw.Draw(pill)
    pdraw.rounded_rectangle(
        (
            (400 - label_width / 2 - 12) * S,
            121 * S,
            (400 + label_width / 2 + 12) * S,
            149 * S,
        ),
        radius=scaled(14),
        fill=(255, 252, 244, 155),
        outline=(207, 161, 87, 95),
        width=scaled(0.75),
    )
    background.alpha_composite(pill)
    draw = ImageDraw.Draw(background)
    draw.text((400 * S, 135 * S), label, font=label_face, fill="#774a22", anchor="mm")

    draw_tracked(draw, (400, 348), "DRAG TO APPLICATIONS", font(AVENIR, 8.8, 5), "#95704d", 1.8)
    draw.line((334 * S, 393 * S, 466 * S, 393 * S), fill=(196, 151, 85, 110), width=scaled(0.8))
    draw.text(
        (400 * S, 415 * S),
        "macOS 13.3+   ·   github.com/openhachimi/HachiShifter",
        font=font(AVENIR, 10.2, 5),
        fill="#8c6b4f",
        anchor="mm",
    )
    return background.convert("RGB")


def icns_to_png(source: Path, destination: Path) -> None:
    subprocess.run(
        ["sips", "-s", "format", "png", str(source), "--out", str(destination)],
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )


def draw_icon_with_shadow(
    canvas: Image.Image, icon: Image.Image, center: tuple[float, float], size: float
) -> None:
    side = scaled(size)
    x = scaled(center[0]) - side // 2
    y = scaled(center[1]) - side // 2
    resized = icon.convert("RGBA").resize((side, side), Image.Resampling.LANCZOS)
    shadow = Image.new("RGBA", canvas.size)
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle(
        (x + scaled(1.5), y + scaled(5), x + side - scaled(1.5), y + side + scaled(5)),
        radius=scaled(10),
        fill=(65, 39, 17, 105),
    )
    shadow = shadow.filter(ImageFilter.GaussianBlur(scaled(5.0)))
    canvas.alpha_composite(shadow)
    canvas.alpha_composite(resized, (x, y))


def render_preview(background: Image.Image) -> Image.Image:
    margin = 32
    title_height = 28
    window_w, window_h = W, title_height + H
    canvas = Image.new("RGBA", ((W + margin * 2) * S, (window_h + margin * 2) * S), (240, 236, 230, 255))
    shadow = Image.new("RGBA", canvas.size)
    sd = ImageDraw.Draw(shadow)
    sd.rounded_rectangle(
        (
            scaled(margin + 4),
            scaled(margin + 9),
            scaled(margin + window_w - 4),
            scaled(margin + window_h + 9),
        ),
        radius=scaled(15),
        fill=(44, 31, 19, 115),
    )
    shadow = shadow.filter(ImageFilter.GaussianBlur(scaled(12)))
    canvas.alpha_composite(shadow)

    mask = Image.new("L", canvas.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle(
        (scaled(margin), scaled(margin), scaled(margin + window_w), scaled(margin + window_h)),
        radius=scaled(13),
        fill=255,
    )
    window = Image.new("RGBA", canvas.size)
    wd = ImageDraw.Draw(window)
    wd.rounded_rectangle(
        (scaled(margin), scaled(margin), scaled(margin + window_w), scaled(margin + window_h)),
        radius=scaled(13),
        fill=(250, 245, 237, 255),
    )
    # Chrome area, then the content background at its natural aspect.
    top = scaled(margin + title_height)
    content = background.resize((W * S, H * S), Image.Resampling.LANCZOS).convert("RGBA")
    window.alpha_composite(content, (scaled(margin), top))

    # Finder-like toolbar and traffic lights.
    chrome = Image.new("RGBA", canvas.size)
    cd = ImageDraw.Draw(chrome)
    cd.rectangle(
        (scaled(margin), scaled(margin), scaled(margin + window_w), top),
        fill=(251, 247, 240, 245),
    )
    cd.line((scaled(margin), top - 1, scaled(margin + window_w), top - 1), fill=(184, 164, 136, 80))
    for index, colour in enumerate(((255, 95, 87), (254, 188, 46), (40, 200, 64))):
        cx = margin + 18 + index * 20
        cy = margin + title_height / 2
        r = 5.5
        cd.ellipse(
            (scaled(cx - r), scaled(cy - r), scaled(cx + r), scaled(cy + r)),
            fill=(*colour, 255),
        )
        cd.ellipse(
            (scaled(cx - r), scaled(cy - r), scaled(cx + r), scaled(cy + r)),
            outline=(0, 0, 0, 35),
            width=scaled(0.5),
        )
    cd.text(
        (scaled(margin + window_w / 2), scaled(margin + title_height / 2)),
        "HachiShifter Next",
        font=font(AVENIR, 12, 5),
        fill=(73, 56, 38, 255),
        anchor="mm",
    )
    window.alpha_composite(chrome)

    # Real app icon and macOS Applications folder icon.
    app_icon = Image.open(ROOT / "juce/resources/icon.png").convert("RGBA")
    with tempfile.TemporaryDirectory(prefix="hachi-dmg-preview-") as folder:
        apps_png = Path(folder) / "ApplicationsFolderIcon.png"
        icns_to_png(APPLICATIONS_ICON, apps_png)
        apps_icon = Image.open(apps_png).convert("RGBA")
        content_y = margin + title_height
        draw_icon_with_shadow(window, app_icon, (200, content_y + 230), 136)
        draw_icon_with_shadow(window, apps_icon, (600, content_y + 230), 136)

    # Finder draws labels separately from the artwork; replicate its bottom labels.
    labels = ImageDraw.Draw(window)
    label_font = font(AVENIR, 13.5, 5)
    for text, cx in (("HachiShifter Next", 200), ("Applications", 600)):
        y = margin + title_height + 316
        for dx, dy, colour in ((0, 2, (255, 252, 244, 180)), (0, 0, (48, 32, 20, 255))):
            labels.text(
                (scaled(cx + dx), scaled(y + dy)),
                text,
                font=label_font,
                fill=colour,
                anchor="mm",
            )

    window.putalpha(ImageChops.multiply(window.getchannel("A"), mask))
    canvas.alpha_composite(window)
    return canvas.convert("RGB")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--preview",
        type=Path,
        default=ROOT / "docs/images/macos-dmg-preview.png",
        help="The Finder-style preview output path.",
    )
    args = parser.parse_args()
    (ROOT / "resources/dmg").mkdir(parents=True, exist_ok=True)
    background = render_background()
    background.save(ROOT / "resources/dmg/background@2x.png", optimize=True)
    background.resize((W, H), Image.Resampling.LANCZOS).save(
        ROOT / "resources/dmg/background.png", optimize=True
    )
    args.preview.parent.mkdir(parents=True, exist_ok=True)
    preview = render_preview(background)
    preview.resize((preview.width // S, preview.height // S), Image.Resampling.LANCZOS).save(
        args.preview, optimize=True
    )
    print(f"Wrote {ROOT / 'resources/dmg/background.png'}")
    print(f"Wrote {ROOT / 'resources/dmg/background@2x.png'}")
    print(f"Wrote {args.preview}")


if __name__ == "__main__":
    main()
