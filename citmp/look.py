# Is the text drawn in the PDF the same as Windows draws it? Compares the ink of the first Kannada line and a Latin line.
import subprocess, sys, os
import pypdfium2 as p
from PIL import Image, ImageChops
def ink(im):
    im = im.convert("L"); b = im.point(lambda v: 255 if v < 128 else 0); box = b.getbbox(); return b.crop(box) if box else b
def same(a, b):
    a = ink(a).resize((900, 90)); b = ink(b).resize((900, 90)); a = a.point(lambda v: 255 if v > 100 else 0); b = b.point(lambda v: 255 if v > 100 else 0)
    both = sum(1 for v in ImageChops.multiply(a, b).getdata() if v > 0); any_ = sum(1 for v in ImageChops.lighter(a, b).getdata() if v > 0)
    return both / max(1, any_)
sys.stdout.reconfigure(encoding="utf-8")
KN = "ನ್ಯಾಯಶಾಸ್ತ್ರದಲ್ಲಿ ಪ್ರತ್ಯಕ್ಷ, ಅನುಮಾನ,"
d = p.PdfDocument(r"build\test\own.pdf")
pg = d[0]
t = pg.get_textpage()
def crop(what):
    s = t.search(what, match_case=True); hit = s.get_next()
    if not hit: print("not found", what); return None
    boxes = [t.get_charbox(i, loose=True) for i in range(hit[0], hit[0] + hit[1])]
    x0, y0, x1, y1 = min(b[0] for b in boxes), min(b[1] for b in boxes), max(b[2] for b in boxes), max(b[3] for b in boxes)
    k = 6; im = pg.render(scale=k).to_pil(); h = pg.get_height()
    return im.crop((int(x0 * k) - 1, int((h - y1) * k) - 2, int(x1 * k) + 2, int((h - y0) * k) + 2))
def windows(what, font):
    f = os.path.abspath("w.png")
    ps = f"""Add-Type -AssemblyName System.Drawing,System.Windows.Forms
$b=New-Object Drawing.Bitmap 1800,160; $g=[Drawing.Graphics]::FromImage($b); $g.Clear('White')
$f=New-Object Drawing.Font('{font}',72,[Drawing.FontStyle]::Regular,[Drawing.GraphicsUnit]::Pixel)
[Windows.Forms.TextRenderer]::DrawText($g,'{what}',$f,(New-Object Drawing.Point 5,10),[Drawing.Color]::Black)
$b.Save('{f}')"""
    open("w.ps1", "w", encoding="utf-8-sig").write(ps); subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", "w.ps1"]); return Image.open(f)
for what in (KN, "Counted too", "किन्तु बौद्ध दो मानते"):
    c = crop(what)
    if c: print(what, "like Windows draws it:", round(same(c, windows(what, "Nirmala UI")), 2), " another text:", round(same(c, windows("ಬೇರೆ ಪಠ್ಯ ಇಲ್ಲಿ ಇದೆ ನೋಡಿ ಬೇರೆ", "Nirmala UI")), 2), c.size)
def art(im):
    a = ink(im).resize((170, 26)); return "\n".join("".join("#" if a.getpixel((x, y)) > 90 else "." for x in range(170)) for y in range(26))
c = crop("किन्तु बौद्ध दो मानते")
print(art(c)); print(); print(art(windows("किन्तु बौद्ध दो मानते", "Nirmala UI")))
for f in ("own", "from_word", "from_sheet", "from_slides"):
    d = p.PdfDocument(rf"build\test\{f}.pdf"); raw = set()
    for i in range(len(d)):
        for o in d[i].get_objects(filter=[p.raw.FPDF_PAGEOBJ_TEXT]):
            fo = p.raw.FPDFTextObj_GetFont(o.raw); b = (p.raw.ctypes.c_char * 200)() if hasattr(p.raw, "ctypes") else __import__("ctypes").create_string_buffer(200)
            p.raw.FPDFFont_GetBaseFontName(fo, b, 200); raw.add(bytes(b).split(b"\0")[0].decode())
    print(f, sorted(raw))
