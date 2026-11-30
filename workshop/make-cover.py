#!/usr/bin/env python3
"""Draw the Workshop cover at full resolution."""
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont

image = Image.new("RGB", (1280, 1280), "#252c2c")
draw = ImageDraw.Draw(image)
accent = "#8fbab1"
font = subprocess.check_output(
    ["fc-match", "-f", "%{file}", "DejaVu Sans:style=Bold"], text=True
).strip()

draw.rectangle((54, 54, 1224, 1224), outline=accent, width=4)
draw.rectangle((54, 54, 1224, 78), fill=accent)
draw.text((128, 154), "WORKERS & RESOURCES MODS", font=ImageFont.truetype(font, 44), fill=accent)
draw.multiline_text((123, 302), "Efficient\nLogistics", spacing=0,
                    font=ImageFont.truetype(font, 124), fill="#f6ede0")

# A truck leaves the depot and follows a route connecting three destinations.
draw.line((325, 894, 680, 894, 680, 757, 1032, 757), fill=accent, width=8, joint="curve")
for x, y in ((414, 894), (680, 757), (1032, 757)):
    draw.ellipse((x-18, y-18, x+18, y+18), fill="#252c2c", outline=accent, width=6)
draw.rectangle((130, 769, 273, 856), outline=accent, width=8)
draw.line((273, 798, 309, 798, 340, 828, 340, 856, 273, 856), fill=accent, width=8, joint="curve")
for x in (177, 304):
    draw.ellipse((x-22, 836, x+22, 880), fill="#252c2c", outline=accent, width=8)
draw.text((128, 1092), "TesmioLoader  ·  Game 1.2.0.9", font=ImageFont.truetype(font, 44), fill=accent)
image.save(Path(__file__).with_name("previewimage.png"), optimize=True)
