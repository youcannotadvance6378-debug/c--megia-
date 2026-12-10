#!/usr/bin/env python3
"""Genera icon.png (128x128) con el numero de version. Uso: python3 tools/make_icon.py 0.5.5"""
import sys
from PIL import Image, ImageDraw, ImageFont
ver = sys.argv[1] if len(sys.argv) > 1 else "0.0"
S = 4; W = 128 * S
img = Image.new("RGB", (W, W))
d = ImageDraw.Draw(img)
for y in range(W):                       # degradado azul -> verde
    t = y / W
    d.line([(0, y), (W, y)], fill=(int(20 + 20*t), int(120 + 80*t), int(210 - 70*t)))
def rr(box, r, **k): d.rounded_rectangle([c*S for c in box], r*S, **k)
rr((8, 30, 66, 74), 6, fill=(30, 30, 36))          # consola portatil (dibujo propio)
rr((12, 34, 62, 70), 3, fill=(70, 150, 230))
rr((2, 32, 12, 72), 4, fill=(0, 190, 230))
rr((62, 32, 72, 72), 4, fill=(240, 70, 70))
rr((78, 26, 124, 78), 10, fill=(40, 40, 46))       # mando con pantalla
rr((84, 32, 118, 66), 3, fill=(80, 190, 150))
d.ellipse([c*S for c in (80, 68, 90, 78)], fill=(90, 90, 100))
d.ellipse([c*S for c in (112, 68, 122, 78)], fill=(90, 90, 100))
for x in (70, 71, 72, 73):                          # ondas entre las dos pantallas
    pass
for i, r in enumerate((4, 8, 12)):
    d.arc([c*S for c in (66-r, 52-r, 66+r, 52+r)], -50, 50, fill=(255, 255, 255), width=3*S//2)
img = img.resize((128, 128), Image.LANCZOS)
d = ImageDraw.Draw(img)
try: f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 17)
except Exception: f = ImageFont.load_default()
d.rounded_rectangle((6, 88, 122, 122), 8, fill=(0, 0, 0, 255))
d.text((64, 96), "FRAME TAP", font=ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 12) if f else None, fill="white", anchor="mm")
d.text((64, 112), "U  " + ver, font=f, fill=(120, 255, 200), anchor="mm")
img.save("icon.png")
