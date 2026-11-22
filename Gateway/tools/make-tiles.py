#!/usr/bin/env python3
"""
Cuts an orthophoto into a tile pyramid for the gateway's map (step 3.4).

    python tools/make-tiles.py <image.png> <map-id> "<name>" <georef.json>

Writes public/maps/<map-id>/<z>/<x>_<y>.jpg and public/maps/<map-id>/map.json.
Needs Python 3 with Pillow (pip install pillow) - run once per map on any PC; the gateway
itself only serves the files.

georef.json gives the pixel -> ground mapping of the FULL-resolution image:
    {
      "origin": { "lat": ..., "lon": ... },          # the scenario's georeference origin
      "affine": [a, b, c, d, e, f]                   # E = a*x + b*y + c ; N = d*x + e*y + f
    }                                                # x, y = image pixel (y down); E, N = metres
"""
import json
import math
import os
import sys

from PIL import Image

Image.MAX_IMAGE_PIXELS = None
TILE = 256
BACKGROUND = (11, 16, 22)


def main():
    if len(sys.argv) != 5:
        print(__doc__)
        sys.exit(1)
    src, map_id, name, georef_file = sys.argv[1:]
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "public", "maps", map_id)
    georef = json.load(open(georef_file, encoding="utf-8"))

    image = Image.open(src)
    width, height = image.size
    if image.mode != "RGB":
        base = Image.new("RGB", image.size, BACKGROUND)
        base.paste(image, mask=image.convert("RGBA").split()[3])
        image = base

    max_zoom = max(0, math.ceil(math.log2(max(width, height) / TILE)))
    count = 0
    for z in range(max_zoom, -1, -1):
        scale = 2 ** (z - max_zoom)
        level = image if z == max_zoom else image.resize((max(1, round(width * scale)), max(1, round(height * scale))), Image.LANCZOS)
        folder = os.path.join(root, str(z))
        os.makedirs(folder, exist_ok=True)
        for ty in range(math.ceil(level.height / TILE)):
            for tx in range(math.ceil(level.width / TILE)):
                tile = level.crop((tx * TILE, ty * TILE, min((tx + 1) * TILE, level.width), min((ty + 1) * TILE, level.height)))
                tile.save(os.path.join(folder, f"{tx}_{ty}.jpg"), quality=82, optimize=True)
                count += 1
        print(f"zoom {z}: {level.width} x {level.height}")

    meta = {
        "id": map_id,
        "name": name,
        "width": width,
        "height": height,
        "tileSize": TILE,
        "maxZoom": max_zoom,
        "origin": georef["origin"],
        "affine": georef["affine"],
        "source": os.path.basename(src),
    }
    with open(os.path.join(root, "map.json"), "w", encoding="utf-8") as f:
        json.dump(meta, f, indent=2)
    print(f"{count} tiles -> {root}")


if __name__ == "__main__":
    main()
