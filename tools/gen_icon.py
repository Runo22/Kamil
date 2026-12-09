#!/usr/bin/env python3
"""Writes res/kamil.ico and res/kamil-light.ico from res/kamil-icon.png and res/kamil-icon-light.png.

res/kamil-icon.png is the app icon (slate keycap, blue rim, two white chevrons): the owner's Stitch
image, cut out with a transparent outside and recoloured. res/kamil-icon-light.png is the same icon
in ice blue (light body, the same blue rim, blue chevrons) for light surfaces: the tray uses it on a
light taskbar and the launcher's footer in the light theme. Both are final art; edit them, not the .ico. Every size Windows asks for is scaled down from the
masters; the small ones (16-32 px) get a light unsharp mask so the chevrons stay crisp.

Usage: python tools/gen_icon.py   (needs Pillow; run it after changing res/kamil-icon.png)
"""
from pathlib import Path

from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)


def write(master_name: str, ico_name: str) -> None:
    master = Image.open(ROOT / "res" / master_name).convert("RGBA")
    images = []
    for n in SIZES:
        im = master.resize((n, n), Image.LANCZOS)
        if n <= 32:
            im = im.filter(ImageFilter.UnsharpMask(radius=0.6, percent=60, threshold=0))
        images.append(im)
    out = ROOT / "res" / ico_name
    images[-1].save(out, format="ICO", sizes=[(n, n) for n in SIZES], append_images=images[:-1])
    print(f"{out}: {', '.join(str(n) for n in SIZES)}")


def main() -> None:
    write("kamil-icon.png", "kamil.ico")
    write("kamil-icon-light.png", "kamil-light.ico")


if __name__ == "__main__":
    main()
