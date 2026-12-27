"""Draws the icons of the four programs into src: app.ico (Doc, a page on blue), sheet.ico (a grid on green),
slide.ico (a slide on orange) and pdf.ico (a page with a band on red).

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


PAGE = (255, 255, 255)
# top, bottom, fold, line
COLOURS = {
    "app": ((59, 130, 246), (67, 56, 202), (199, 210, 254), (129, 140, 248)),
    "sheet": ((34, 197, 94), (21, 101, 52), (187, 247, 208), (74, 180, 110)),
    "slide": ((251, 146, 60), (194, 65, 12), (254, 215, 170), (240, 140, 80)),
    "pdf": ((248, 113, 113), (153, 27, 27), (254, 202, 202), (225, 90, 90)),
}
KIND = "app"


def sample(x, y):
    """Colour (r, g, b, a) at x, y in 0..1."""
    TOP, BOTTOM, FOLD, LINE = COLOURS[KIND]
    if not inside_round_rect(x, y, 0.04, 0.04, 0.96, 0.96, 0.2):
        return (0, 0, 0, 0)
    c = lerp(TOP, BOTTOM, y) + (255,)
    if KIND == "sheet":
        if 0.18 <= x <= 0.82 and 0.22 <= y <= 0.78:
            for g in (0.18, 0.39, 0.61, 0.82):
                if abs(x - g) <= 0.022:
                    return LINE + (255,)
            for g in (0.22, 0.41, 0.59, 0.78):
                if abs(y - g) <= 0.022:
                    return LINE + (255,)
            return (FOLD if y < 0.41 else PAGE) + (255,)
        return c
    if KIND == "slide":
        if 0.16 <= x <= 0.84 and 0.26 <= y <= 0.74:
            if 0.36 <= y <= 0.43 and 0.24 <= x <= 0.66:
                return LINE + (255,)
            if (0.53 <= y <= 0.57 or 0.63 <= y <= 0.67) and 0.24 <= x <= 0.76:
                return FOLD + (255,)
            return PAGE + (255,)
        return c
    if KIND == "pdf" and 0.18 <= x <= 0.82 and 0.52 <= y <= 0.72:
        return LINE + (255,)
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


def draw(kind):
    global KIND
    KIND = kind
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", kind + ".ico")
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
    for k in COLOURS:
        draw(k)
