#!/usr/bin/env python3
"""
Writes GIS georeference sidecar files for an orthophoto, from the map's georeference
(the one in public/maps/<id>/map.json, or the saved calibration in data/maps/<id>.json).

    python tools/write-worldfiles.py [--geotiff] <map-id> <image.png> [<image2.png> ...]

For every image (full resolution or a scaled-down copy of the same photo) it writes, next to it:
    <name>.pgw       world file (6 lines, pixel centre of the top-left pixel, with rotation)
    <name>.prj       coordinate system (ESRI WKT)
    <name>.png.aux.xml  GDAL / QGIS side file (coordinate system + geotransform)
in Israel TM Grid (EPSG:2039). QGIS, ArcGIS and GDAL open the PNG in place.
With --geotiff it also writes <name>.tif: the same image as a georeferenced GeoTIFF
(RGB + alpha, deflate, 512 px tiles, overviews for large images; needs rasterio).

Needs Python 3 with Pillow and pyproj (pip install pillow pyproj).
Re-run after a new map calibration.
"""
import json
import math
import os
import sys

from PIL import Image
from pyproj import CRS, Transformer

Image.MAX_IMAGE_PIXELS = None
TARGET_EPSG = 2039  # Israel 1993 / Israeli TM Grid
WGS_A = 6378137.0
WGS_F = 1 / 298.257223563
WGS_E2 = WGS_F * (2 - WGS_F)


def load_georef(map_id):
    here = os.path.dirname(os.path.abspath(__file__))
    meta = json.load(open(os.path.join(here, "..", "public", "maps", map_id, "map.json"), encoding="utf-8"))
    saved = os.path.join(here, "..", "data", "maps", f"{map_id}.json")
    source = "default fit"
    if os.path.exists(saved):
        meta["affine"] = json.load(open(saved, encoding="utf-8"))["affine"]
        source = "saved calibration"
    return meta, source


def en_to_latlon(origin, e, n):
    """Local tangent plane around the scenario origin (same formula as the map and Unreal)."""
    lat0 = math.radians(origin["lat"])
    w = 1 - WGS_E2 * math.sin(lat0) ** 2
    m_radius = WGS_A * (1 - WGS_E2) / w ** 1.5
    n_radius = WGS_A / math.sqrt(w)
    return origin["lat"] + math.degrees(n / m_radius), origin["lon"] + math.degrees(e / (n_radius * math.cos(lat0)))


def solve_affine(samples):
    """Least-squares X = a*x + b*y + c from [(x, y, X)]; returns (a, b, c)."""
    sxx = sxy = syy = sx = sy = s1 = 0.0
    bx = by = b1 = 0.0
    for x, y, v in samples:
        sxx += x * x; sxy += x * y; syy += y * y; sx += x; sy += y; s1 += 1
        bx += x * v; by += y * v; b1 += v
    m = [[sxx, sxy, sx], [sxy, syy, sy], [sx, sy, s1]]
    r = [bx, by, b1]
    # Gaussian elimination
    for i in range(3):
        p = max(range(i, 3), key=lambda k: abs(m[k][i]))
        m[i], m[p] = m[p], m[i]
        r[i], r[p] = r[p], r[i]
        for k in range(i + 1, 3):
            f = m[k][i] / m[i][i]
            for j in range(i, 3):
                m[k][j] -= f * m[i][j]
            r[k] -= f * r[i]
    out = [0.0, 0.0, 0.0]
    for i in (2, 1, 0):
        out[i] = (r[i] - sum(m[i][j] * out[j] for j in range(i + 1, 3))) / m[i][i]
    return out


def write_geotiff(src, dst, gt, source):
    import numpy as np
    import rasterio
    from rasterio.enums import ColorInterp, Resampling
    from rasterio.transform import Affine

    A, B, C, D, E, F = gt
    pixels = np.array(Image.open(src).convert("RGBA"))
    height, width = pixels.shape[:2]
    with rasterio.open(dst, "w", driver="GTiff", width=width, height=height, count=4, dtype="uint8",
                       crs=f"EPSG:{TARGET_EPSG}", transform=Affine(A, B, C, D, E, F), tiled=True,
                       blockxsize=512, blockysize=512, compress="deflate", predictor=2,
                       photometric="RGB", alpha="YES", BIGTIFF="IF_SAFER") as out:
        for band in range(4):
            out.write(pixels[..., band], band + 1)
        out.colorinterp = [ColorInterp.red, ColorInterp.green, ColorInterp.blue, ColorInterp.alpha]
        out.update_tags(SOURCE=os.path.basename(src), GEOREFERENCE=f"SimSpark map georeference ({source})")
    if max(width, height) > 2000:
        with rasterio.open(dst, "r+") as out:
            out.build_overviews([2, 4, 8, 16], Resampling.average)


def main():
    args = sys.argv[1:]
    geotiff = "--geotiff" in args
    args = [a_ for a_ in args if a_ != "--geotiff"]
    if len(args) < 2:
        print(__doc__)
        sys.exit(1)
    meta, source = load_georef(args[0])
    a, b, c, d, e, f = meta["affine"]
    to_target = Transformer.from_crs("EPSG:4326", f"EPSG:{TARGET_EPSG}", always_xy=True)
    wkt_esri = CRS.from_epsg(TARGET_EPSG).to_wkt(version="WKT1_ESRI")
    wkt_gdal = CRS.from_epsg(TARGET_EPSG).to_wkt(version="WKT1_GDAL")

    for path in args[1:]:
        width, height = Image.open(path).size
        sx, sy = meta["width"] / width, meta["height"] / height  # this image's pixel -> full-res pixel

        # sample a grid of pixel positions (corner-based coordinates), map them to the target grid
        samples_x, samples_y = [], []
        for gy in range(11):
            for gx in range(11):
                px, py = width * gx / 10, height * gy / 10
                fx, fy = px * sx, py * sy
                lat, lon = en_to_latlon(meta["origin"], a * fx + b * fy + c, d * fx + e * fy + f)
                X, Y = to_target.transform(lon, lat)
                samples_x.append((px, py, X))
                samples_y.append((px, py, Y))
        A, B, C = solve_affine(samples_x)
        D, E, F = solve_affine(samples_y)
        resid = max(
            max(abs(A * x + B * y + C - v) for x, y, v in samples_x),
            max(abs(D * x + E * y + F - v) for x, y, v in samples_y),
        )

        base, _ = os.path.splitext(path)
        # world file: centre of the top-left pixel
        with open(base + ".pgw", "w") as fw:
            for v in (A, D, B, E, A * 0.5 + B * 0.5 + C, D * 0.5 + E * 0.5 + F):
                fw.write(f"{v:.10f}\n")
        with open(base + ".prj", "w") as fp:
            fp.write(wkt_esri)
        # GDAL geotransform: top-left corner of the top-left pixel
        with open(path + ".aux.xml", "w") as fx_:
            fx_.write(
                "<PAMDataset>\n"
                f"  <SRS dataAxisToSRSAxisMapping=\"1,2\">{wkt_gdal.replace('&', '&amp;').replace('<', '&lt;')}</SRS>\n"
                f"  <GeoTransform>{C:.10f}, {A:.12f}, {B:.12f}, {F:.10f}, {D:.12f}, {E:.12f}</GeoTransform>\n"
                "</PAMDataset>\n"
            )
        size = math.hypot(A, D)
        rot = math.degrees(math.atan2(D, A))
        corners = [(0, 0), (width, 0), (width, height), (0, height)]
        if geotiff:
            write_geotiff(path, base + ".tif", (A, B, C, D, E, F), source)
        print(f"{os.path.basename(path)}: {width}x{height}, {size * 100:.2f} cm/px, rotation {rot:.2f} deg, fit residual {resid * 1000:.1f} mm ({source})")
        for px, py in corners:
            print(f"   corner ({px},{py}) -> ITM {A * px + B * py + C:.2f}, {D * px + E * py + F:.2f}")


if __name__ == "__main__":
    main()
