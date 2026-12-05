"""Demo printer storage for the web demo: a few Bambu-style 3MF files
(thumbnails + slice_info, stored uncompressed) embedded as C arrays."""
import io, math, zipfile
from PIL import Image, ImageDraw

S = 256

def shade(c, f):
    return tuple(max(0, min(255, int(v * f))) for v in c) + (255,)

def iso_box(d, x, y, z, w, dpt, h, col, ox=128, oy=150, k=1.0):
    # isometric projection of an axis-aligned box
    def P(px, py, pz):
        return (ox + (px - py) * 0.87 * k, oy + (px + py) * 0.5 * k - pz * k)
    top = [P(x, y, z + h), P(x + w, y, z + h), P(x + w, y + dpt, z + h), P(x, y + dpt, z + h)]
    left = [P(x, y + dpt, z), P(x + w, y + dpt, z), P(x + w, y + dpt, z + h), P(x, y + dpt, z + h)]
    right = [P(x + w, y, z), P(x + w, y + dpt, z), P(x + w, y + dpt, z + h), P(x + w, y, z + h)]
    d.polygon(left, fill=shade(col, 0.72))
    d.polygon(right, fill=shade(col, 0.88))
    d.polygon(top, fill=shade(col, 1.05))

def cyl(d, cx, cy, z, r, h, col, ox=128, oy=150, teeth=0):
    def P(px, py, pz):
        return (ox + (px - py) * 0.87, oy + (px + py) * 0.5 - pz)
    n = 48
    pts_top, pts_bot = [], []
    for i in range(n):
        a = 2 * math.pi * i / n
        rr = r + (5 if teeth and (i // 2) % 2 == 0 else 0)
        pts_top.append(P(cx + rr * math.cos(a), cy + rr * math.sin(a), z + h))
        pts_bot.append(P(cx + rr * math.cos(a), cy + rr * math.sin(a), z))
    for i in range(n):
        j = (i + 1) % n
        poly = [pts_bot[i], pts_bot[j], pts_top[j], pts_top[i]]
        f = 0.65 + 0.35 * max(0, math.cos(2 * math.pi * i / n - 0.6))
        d.polygon(poly, fill=shade(col, f))
    d.polygon(pts_top, fill=shade(col, 1.05))

def img(draw_fn):
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    draw_fn(d)
    b = io.BytesIO(); im.save(b, "PNG", optimize=True); return b.getvalue()

WHITE, ORANGE, BLACK, BLUE, GREEN = (235, 235, 235), (249, 115, 22), (40, 40, 44), (59, 130, 246), (34, 197, 94)

def bracket(d):
    iso_box(d, -60, -20, 0, 50, 40, 12, WHITE)
    iso_box(d, -60, -20, 12, 12, 40, 60, WHITE)
    iso_box(d, 10, -20, 0, 50, 40, 12, WHITE)
    iso_box(d, 48, -20, 12, 12, 40, 60, ORANGE)

def spacer(d):
    cyl(d, 0, 0, 0, 30, 30, BLACK)
    cyl(d, 0, 0, 30, 12, 2, (20, 20, 20))

def benchy(d):
    iso_box(d, -55, -22, 0, 110, 44, 26, ORANGE)
    iso_box(d, -20, -16, 26, 44, 32, 34, ORANGE)
    iso_box(d, -14, -12, 60, 30, 24, 6, shade(ORANGE, 0.8)[:3])
    cyl(d, 40, 0, 26, 7, 30, ORANGE)

def gear(d):
    cyl(d, 0, 0, 0, 62, 22, WHITE, teeth=1)
    cyl(d, 0, 0, 22, 28, 22, BLACK)
    cyl(d, 0, 0, 44, 12, 6, ORANGE)

def stand(d):
    iso_box(d, -50, -40, 0, 100, 80, 10, BLUE)
    iso_box(d, -50, 20, 10, 100, 14, 80, BLUE)
    iso_box(d, -50, -40, 10, 100, 10, 14, GREEN)

def clips(d):
    for i in range(4):
        for j in range(3):
            cyl(d, -60 + i * 40, -40 + j * 40, 0, 12, 14, GREEN)

def slice_cfg(plates):
    out = ['<?xml version="1.0" encoding="UTF-8"?>\n<config>']
    for p in plates:
        out.append("  <plate>")
        out.append(f'    <metadata key="index" value="{p["index"]}"/>')
        out.append('    <metadata key="printer_model_id" value="C12"/>')
        out.append('    <metadata key="nozzle_diameters" value="0.4"/>')
        out.append(f'    <metadata key="prediction" value="{p["sec"]}"/>')
        out.append(f'    <metadata key="weight" value="{p["g"]}"/>')
        for oid, name in p.get("objects", []):
            out.append(f'    <object identify_id="{oid}" name="{name}" skipped="false" />')
        for fid, typ, col, g in p["fil"]:
            out.append(f'    <filament id="{fid}" type="{typ}" color="{col}" used_g="{g}" />')
        out.append("  </plate>")
    out.append("</config>")
    return "\n".join(out)

# ---- top view + pick image (each object filled with a colour encoding its identify_id)
def pick_rgb(i):
    return (i & 255, (i >> 8) & 255, (i >> 16) & 255, 255)

def top_and_pick(shapes, size=256):
    top = Image.new("RGBA", (size, size), (28, 31, 36, 255))
    pick = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    dt, dp = ImageDraw.Draw(top), ImageDraw.Draw(pick)
    # plate texture lines
    for k in range(0, size, 32):
        dt.line([(k, 0), (k, size)], fill=(36, 40, 46, 255))
        dt.line([(0, k), (size, k)], fill=(36, 40, 46, 255))
    for (oid, kind, box, col) in shapes:
        fn_t = dt.ellipse if kind == "c" else dt.rounded_rectangle
        fn_p = dp.ellipse if kind == "c" else dp.rounded_rectangle
        kw = {} if kind == "c" else {"radius": 6}
        shade = tuple(max(0, int(v * 0.6)) for v in col) + (255,)
        fn_t(box, fill=tuple(col) + (255,), outline=shade, width=3, **kw)
        fn_p(box, fill=pick_rgb(oid), **kw)
    bt, bp = io.BytesIO(), io.BytesIO()
    top.save(bt, "PNG", optimize=True)
    pick.save(bp, "PNG", optimize=True)
    return bt.getvalue(), bp.getvalue()

def make3mf(plates, thumbs, tops=None):
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w") as z:
        z.writestr("[Content_Types].xml", "<Types/>", compress_type=zipfile.ZIP_STORED)
        for k, (p, t) in enumerate(zip(plates, thumbs)):
            z.writestr(f"Metadata/plate_{p['index']}.gcode", "G28\n", compress_type=zipfile.ZIP_STORED)
            z.writestr(f"Metadata/plate_{p['index']}.png", t, compress_type=zipfile.ZIP_STORED)
            if tops and k < len(tops) and tops[k]:
                tp, pk = top_and_pick(tops[k])
                z.writestr(f"Metadata/top_{p['index']}.png", tp, compress_type=zipfile.ZIP_STORED)
                z.writestr(f"Metadata/pick_{p['index']}.png", pk, compress_type=zipfile.ZIP_STORED)
        z.writestr("Metadata/slice_info.config", slice_cfg(plates), compress_type=zipfile.ZIP_STORED)
    return b.getvalue()

FILES = [
    ("/cache/Bracket set v2.3mf", "11-24 09:12",
     [dict(index=1, sec=5025, g=38.4, objects=[(101, "Bracket left"), (155, "Bracket right")],
           fil=[(1, "PLA", "#FFFFFF", 30.4), (3, "PETG", "#F97316", 8.0)]),
      dict(index=2, sec=900, g=4.1, objects=[(201, "Spacer")], fil=[(2, "PLA", "#111111", 4.1)])],
     [bracket, spacer]),
    ("/cache/Gear housing v3.3mf", "11-23 18:40",
     [dict(index=1, sec=8460, g=96.2, objects=[(11, "Gear"), (12, "Hub"), (13, "Cap")],
           fil=[(1, "PLA", "#F5F5F5", 61.0), (2, "PLA", "#1F1F1F", 27.5), (4, "PETG", "#F97316", 7.7)])],
     [gear]),
    ("/Benchy.3mf", "11-20 11:02",
     [dict(index=1, sec=2940, g=13.9, objects=[(1, "3DBenchy")], fil=[(1, "PLA", "#F97316", 13.9)])],
     [benchy]),
    ("/model/Phone stand.3mf", "11-18 21:15",
     [dict(index=1, sec=4380, g=52.3, objects=[(1, "Stand"), (2, "Pad")],
           fil=[(1, "PETG", "#3B82F6", 47.0), (2, "TPU", "#22C55E", 5.3)])],
     [stand]),
    ("/model/Cable clips x20.3mf", "11-17 08:30",
     [dict(index=1, sec=1620, g=9.8, objects=[(i, f"Clip {i}") for i in range(1, 13)],
           fil=[(1, "PETG", "#22C55E", 9.8)])],
     [clips]),
]

W_, O_, B_, G_, BL_ = (235, 235, 235), (249, 115, 22), (40, 40, 44), (34, 197, 94), (59, 130, 246)
TOPS = {
    "/cache/Bracket set v2.3mf": [[(101, "r", (40, 70, 120, 190), W_), (155, "r", (140, 70, 220, 190), O_)],
                                  [(201, "c", (98, 98, 158, 158), B_)]],
    "/cache/Gear housing v3.3mf": [[(11, "c", (30, 40, 150, 160), W_), (12, "c", (170, 50, 230, 110), B_),
                                    (13, "c", (178, 150, 222, 194), O_)]],
    "/Benchy.3mf": [[(1, "r", (78, 100, 178, 156), O_)]],
    "/model/Phone stand.3mf": [[(1, "r", (40, 60, 216, 170), BL_), (2, "r", (40, 186, 216, 206), G_)]],
    "/model/Cable clips x20.3mf": [[(i + 1, "c", (34 + (i % 4) * 50, 44 + (i // 4) * 60, 34 + (i % 4) * 50 + 36,
                                                  44 + (i // 4) * 60 + 36), G_) for i in range(12)]],
}

out = ['// generated by make_web_files.py', '#include <cstdint>', '#include <cstddef>',
       'struct WebFile { const char* path; const char* date; const uint8_t* data; size_t size; };']
for i, (path, date, plates, draws) in enumerate(FILES):
    data = make3mf(plates, [img(f) for f in draws], TOPS.get(path))
    out.append(f"static const uint8_t kF{i}[] = {{" + ",".join(str(x) for x in data) + "};")
out.append("static const WebFile kWebFiles[] = {")
for i, (path, date, _, _) in enumerate(FILES):
    out.append(f'  {{"{path}", "{date}", kF{i}, sizeof kF{i}}},')
out.append('  {"/old_test.gcode", "10-02 14:00", nullptr, 812345},')
out.append("};")
out.append("static const size_t kWebFileCount = sizeof kWebFiles / sizeof kWebFiles[0];")
open("web_files_data.h", "w").write("\n".join(out) + "\n")
# preview sheet
sheet = Image.new("RGBA", (S * 6, S), (30, 32, 38, 255))
for k, f in enumerate([bracket, spacer, gear, benchy, stand, clips]):
    sheet.alpha_composite(Image.open(io.BytesIO(img(f))), (k * S, 0))
sheet.save("thumbs_preview.png")
print("ok")
