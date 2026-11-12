"""Render the plugin's PNG icons from the Font Awesome SVGs in ./fontawesome.

Usage: python -I art/build_icons.py <chrome.exe> <output dir, e.g. sdPlugin>

Needs Pillow. Each output size is rendered by headless Chrome at an exact
integer multiple of that size, then box-filtered down (plain supersampling):
crisp edges, without the blur of resampling by a fractional factor.
"""

import math
import re
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image

ART_DIR = Path(__file__).resolve().parent
ICON_DIR = ART_DIR / "fontawesome"

BACKGROUND = "#0A1423"
ACTIVE = "#FFFFFF"
INACTIVE = "#545B65"
MONOCHROME = "#FFFFFF"  # Stream Deck action list / category icons

MIN_RENDER_SIZE = 1024  # supersampling target before downscaling
CANVAS = 288  # coordinate space for layouts below


def load_icon(name):
    svg = (ICON_DIR / f"{name}.svg").read_text(encoding="utf-8")
    view_box = re.search(r'viewBox="([^"]+)"', svg).group(1)
    paths = re.findall(r'<path d="([^"]+)"', svg)
    return view_box, paths


def glyph(name, x, y, width, height, color):
    """Place an icon inside a box, keeping its aspect ratio, centered."""
    view_box, paths = load_icon(name)
    body = "".join(f'<path fill="{color}" d="{d}"/>' for d in paths)
    return (
        f'<svg x="{x}" y="{y}" width="{width}" height="{height}" '
        f'viewBox="{view_box}" preserveAspectRatio="xMidYMid meet">{body}</svg>'
    )


def document(content, background=None):
    """An SVG document template; `{size}` is filled in per rendered size."""
    bg = f'<rect width="{CANVAS}" height="{CANVAS}" fill="{background}"/>' if background else ""
    return (
        "<!doctype html><html><head><style>html,body{{margin:0;background:transparent;}}"
        "svg{{display:block}}</style></head><body>"
        '<svg xmlns="http://www.w3.org/2000/svg" width="{size}" height="{size}" '
        f'viewBox="0 0 {CANVAS} {CANVAS}">{bg}{content}</svg></body></html>'
    )


def pair(left_color, right_color):
    """Headphones and monitor side by side, like a two-device toggle."""
    return glyph("headphones-simple", 28, 92, 104, 104, left_color) + glyph(
        "display", 156, 92, 104, 104, right_color
    )


def single(name, color, size):
    offset = (CANVAS - size) / 2
    return glyph(name, offset, offset, size, size, color)


# Key images: twice the classic 72/144, matching the 288px images the Stream
# Deck app produces for custom icons; it scales them down per device, which
# stays sharp on HiDPI screens where 144px would be scaled up and look blurry.
KEY = [144, 288]
ACTION = [20, 40]  # action list icons
CATEGORY = [28, 56]  # category icon in the action list

ICONS = {
    # Toggle action: state 0 = primary device active, state 1 = secondary
    "toggle-primary": (document(pair(ACTIVE, INACTIVE), BACKGROUND), KEY),
    "toggle-secondary": (document(pair(INACTIVE, ACTIVE), BACKGROUND), KEY),
    # Set action: state 0 = the device is active
    "set-active": (document(single("volume-high", ACTIVE, 150), BACKGROUND), KEY),
    "set-inactive": (document(single("volume-high", INACTIVE, 150), BACKGROUND), KEY),
    "action-toggle": (document(single("headphones-simple", MONOCHROME, 260)), ACTION),
    "action-set": (document(single("volume-high", MONOCHROME, 260)), ACTION),
    "category": (document(single("sliders", MONOCHROME, 250)), CATEGORY),
    "plugin": (document(pair(ACTIVE, INACTIVE), BACKGROUND), KEY),
}


def render(chrome, template, size, work_dir):
    """Render at an integer multiple of `size`, then box-filter down."""
    factor = math.ceil(MIN_RENDER_SIZE / size)
    render_size = size * factor
    page = work_dir / "icon.html"
    page.write_text(template.format(size=render_size), encoding="utf-8")
    screenshot = work_dir / "screenshot.png"
    subprocess.run(
        [
            chrome,
            "--headless=new",
            "--disable-gpu",
            "--hide-scrollbars",
            "--force-device-scale-factor=1",
            "--default-background-color=00000000",
            f"--window-size={render_size},{render_size}",
            f"--screenshot={screenshot}",
            page.as_uri(),
        ],
        check=True,
        capture_output=True,
    )
    with Image.open(screenshot) as image:
        image = image.convert("RGBA").crop((0, 0, render_size, render_size))
        return image.reduce(factor)  # exact area average of factor x factor blocks


def main():
    chrome, out_dir = sys.argv[1], Path(sys.argv[2])
    out_dir.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        work_dir = Path(tmp)
        for name, (template, sizes) in ICONS.items():
            for size, suffix in zip(sizes, ["", "@2x"]):
                target = out_dir / f"{name}{suffix}.png"
                render(chrome, template, size, work_dir).save(target, optimize=True)
                print(target)


if __name__ == "__main__":
    main()
