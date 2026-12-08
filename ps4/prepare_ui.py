#!/usr/bin/env python3
"""Prepare the approved Arabic PS4 artwork for the 1080p framebuffer.

Arabic glyphs are already shaped in the original raster image. Never redraw
this text using Pillow's basic font renderer.
"""
from pathlib import Path
import sys
from PIL import Image

SOURCE = Path("ps4/assets/images/ui.png")
SIZE = (1920, 1080)


def main() -> int:
    output = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("build/ps4app/assets/images/ui.png")
    if not SOURCE.is_file():
        raise SystemExit(f"Missing approved interface artwork: {SOURCE}")

    source = Image.open(SOURCE).convert("RGB")
    scale = min(SIZE[0] / source.width, SIZE[1] / source.height)
    fitted_size = (int(round(source.width * scale)), int(round(source.height * scale)))
    resampling = getattr(Image, "Resampling", Image)
    fitted = source.resize(fitted_size, resample=resampling.LANCZOS)

    # Preserve the entire artwork and its aspect ratio; pad only a possible 1px edge.
    canvas = Image.new("RGB", SIZE, source.getpixel((0, 0)))
    canvas.paste(fitted, ((SIZE[0] - fitted.width) // 2, (SIZE[1] - fitted.height) // 2))
    output.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(output, format="PNG", optimize=True)

    check = Image.open(output)
    if check.size != SIZE:
        raise SystemExit(f"Wrong interface dimensions: {check.size}; expected {SIZE}")
    print(f"Approved Arabic UI prepared: {output} ({check.width}x{check.height})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
