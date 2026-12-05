"""Builds fixtures/sample.3mf: a Bambu-style 3MF with two plates, thumbnails and slice_info."""
import io, zipfile
from PIL import Image, ImageDraw

def png(color, text):
    im = Image.new("RGB", (512, 512), (46, 50, 58))
    d = ImageDraw.Draw(im)
    d.rectangle([140, 160, 372, 380], fill=color)
    d.text((200, 250), text, fill=(255, 255, 255))
    b = io.BytesIO(); im.save(b, "PNG"); return b.getvalue()

slice_info = """<?xml version="1.0" encoding="UTF-8"?>
<config>
  <header><header_item key="X-BBL-Client-Type" value="slicer"/></header>
  <plate>
    <metadata key="index" value="1"/>
    <metadata key="printer_model_id" value="C12"/>
    <metadata key="nozzle_diameters" value="0.4"/>
    <metadata key="prediction" value="5025"/>
    <metadata key="weight" value="38.42"/>
    <object identify_id="101" name="Bracket left" skipped="false" />
    <object identify_id="155" name="Bracket right" skipped="false" />
    <object identify_id="190" name="Spacer" skipped="true" />
    <filament id="1" tray_info_idx="GFA00" type="PLA" color="#FFFFFF" used_m="10.2" used_g="30.40" />
    <filament id="3" tray_info_idx="GFG00" type="PETG" color="#F97316" used_m="2.6" used_g="8.02" />
  </plate>
  <plate>
    <metadata key="index" value="2"/>
    <metadata key="prediction" value="900"/>
    <metadata key="weight" value="4.1"/>
    <filament id="2" type="PLA" color="#111111" used_g="4.1" />
  </plate>
</config>"""

with zipfile.ZipFile("fixtures/sample.3mf", "w") as z:
    z.writestr("[Content_Types].xml", "<Types/>", compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("3D/3dmodel.model", "<model>" + "x" * 20000 + "</model>", compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Metadata/plate_1.gcode", "G28\n" * 5000, compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Metadata/plate_1.png", png((249, 115, 22), "PLATE 1"), compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Metadata/plate_1_small.png", png((249, 115, 22), "1"), compress_type=zipfile.ZIP_STORED)
    z.writestr("Metadata/plate_2.gcode", "G28\n" * 100, compress_type=zipfile.ZIP_DEFLATED)
    z.writestr("Metadata/plate_2.png", png((59, 130, 246), "PLATE 2"), compress_type=zipfile.ZIP_STORED)
    z.writestr("Metadata/slice_info.config", slice_info, compress_type=zipfile.ZIP_DEFLATED)
print("ok")
