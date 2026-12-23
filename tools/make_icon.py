"""Draws the AccessWord icon (a white page on a blue rounded square) into src/app.ico.

No libraries needed. Run: python tools/make_icon.py
"""
import os
import struct

SIZES = [16, 20, 24, 32, 40, 48, 64, 256]
SS = 4  # samples per pixel side, for smooth edges


def lerp(a, b, t):
    return tuple(a[i] + (b[i] - a[i]) * t for i in range(len(a)))


def inside_round_rect(x, y, x0, y0, x1, y1, r):
    if x < x0 or x > x1 or y < y0 or y > y1:
        return False
    cx = min(max(x, x0 + r), x1 - r)
    cy = min(max(y, y0 + r), y1 - r)
    return (x - cx) ** 2 + (y - cy) ** 2 <= r * r


TOP = (59, 130, 246)      # blue
BOTTOM = (67, 56, 202)    # indigo
PAGE = (255, 255, 255)
FOLD = (199, 210, 254)
LINE = (129, 140, 248)


def sample(x, y):
    """Colour (r, g, b, a) at x, y in 0..1."""
    if not inside_round_rect(x, y, 0.04, 0.04, 0.96, 0.96, 0.2):
        return (0, 0, 0, 0)
    c = lerp(TOP, BOTTOM, y) + (255,)
    px0, py0, px1, py1, fold = 0.27, 0.16, 0.73, 0.84, 0.14
    if px0 <= x <= px1 and py0 <= y <= py1:
        dx, dy = x - (px1 - fold), y - py0  # folded top-right corner
        if dx > 0 and dy < fold:
            if dx > dy:
                return c  # cut away: background shows
            return FOLD + (255,)
        for ly, lw in ((0.40, 0.34), (0.52, 0.34), (0.64, 0.22)):
            if abs(y - ly) <= 0.035 and px0 + 0.07 <= x <= px0 + 0.07 + lw:
                return LINE + (255,)
        return PAGE + (255,)
    return c


def render(n):
    rows = []
    for py in range(n):
        row = []
        for px in range(n):
            acc = [0.0, 0.0, 0.0, 0.0]
            for sy in range(SS):
                for sx in range(SS):
                    r, g, b, a = sample((px + (sx + 0.5) / SS) / n, (py + (sy + 0.5) / SS) / n)
                    acc[0] += r * a
                    acc[1] += g * a
                    acc[2] += b * a
                    acc[3] += a
            a = acc[3] / (SS * SS)
            if acc[3] > 0:
                row.append((acc[0] / acc[3], acc[1] / acc[3], acc[2] / acc[3], a))
            else:
                row.append((0, 0, 0, 0))
        rows.append(row)
    return rows


def dib(n, rows):
    head = struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    pix = bytearray()
    for row in reversed(rows):  # bottom-up
        for r, g, b, a in row:
            pix += bytes((int(b + 0.5), int(g + 0.5), int(r + 0.5), int(a + 0.5)))
    mask_row = ((n + 31) // 32) * 4
    return head + bytes(pix) + bytes(mask_row * n)


def main():
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "app.ico")
    images = [dib(n, render(n)) for n in SIZES]
    data = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for n, img in zip(SIZES, images):
        data += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(img), offset)
        offset += len(img)
    for img in images:
        data += img
    with open(out, "wb") as f:
        f.write(data)
    print("wrote", os.path.normpath(out), len(data), "bytes")


if __name__ == "__main__":
    main()
