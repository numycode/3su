#!/usr/bin/env python3
"""Makes cia/banner.png (256x128) and cia/banner.wav for the .cia's HOME
Menu banner from icon.png. Needs Pillow 10.1+ (its built-in font).
Run from the repository root: python3 tools/make_cia_assets.py"""

import math
import struct
import wave

from PIL import Image, ImageDraw, ImageFont

W, H = 256, 128
BG_TOP, BG_BOTTOM = (0x1B, 0x1C, 0x25), (0x14, 0x15, 0x1B)
ACCENT, ACCENT_ALT = (0xFF, 0x6F, 0xA8), (0x6F, 0xC3, 0xFF)


def banner():
    img = Image.new("RGBA", (W, H))
    px = img.load()
    for y in range(H):
        t = y / (H - 1)
        c = tuple(round(a + (b - a) * t) for a, b in zip(BG_TOP, BG_BOTTOM))
        for x in range(W):
            px[x, y] = c + (255,)
    d = ImageDraw.Draw(img)
    d.rectangle([0, H - 6, W // 2, H - 1], fill=ACCENT)
    d.rectangle([W // 2, H - 6, W - 1, H - 1], fill=ACCENT_ALT)
    icon = Image.open("icon.png").convert("RGBA").resize((88, 88), Image.LANCZOS)
    img.alpha_composite(icon, (16, (H - 6 - 88) // 2))
    font = ImageFont.load_default(size=58)
    d.text((118, 22), "3su", font=font, fill=(255, 255, 255))
    small = ImageFont.load_default(size=15)
    d.text((121, 88), "rhythm game", font=small, fill=(0xA0, 0xA3, 0xB8))
    img.convert("RGB").save("cia/banner.png")


def chime():
    # Two soft rising notes, about a second, 16-bit mono.
    rate = 22050
    notes = [(659.25, 0.0), (987.77, 0.16)]
    n = int(rate * 1.1)
    samples = []
    for i in range(n):
        t = i / rate
        v = 0.0
        for freq, start in notes:
            if t >= start:
                u = t - start
                v += math.sin(2 * math.pi * freq * u) * math.exp(-u * 4.5) * min(1.0, u * 200)
        samples.append(int(max(-1.0, min(1.0, v * 0.35)) * 32767))
    with wave.open("cia/banner.wav", "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(rate)
        w.writeframes(struct.pack("<%dh" % len(samples), *samples))


if __name__ == "__main__":
    banner()
    chime()
