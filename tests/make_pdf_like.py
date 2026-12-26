# Makes PDF files the way other programs write them, for the self-test: text in two columns without tags, headers and
# footers, page labels, bookmarks, a link, a form field and a comment; a file with a password; one that may not be
# copied from; a scanned page; a damaged file; an old Nudi font.
# Usage: python make_pdf_like.py <folder>
import hashlib, re, sys, zlib
from pathlib import Path

out = Path(sys.argv[1])
PAD = bytes.fromhex("28BF4E5E4E758A4164004E56FFFA01082E2E00B6D0683E802F0CA9FE6453697A")


def rc4(key, data):
    s, j = list(range(256)), 0
    for i in range(256):
        j = (j + s[i] + key[i % len(key)]) % 256
        s[i], s[j] = s[j], s[i]
    i = j = 0
    o = bytearray()
    for b in data:
        i = (i + 1) % 256
        j = (j + s[i]) % 256
        s[i], s[j] = s[j], s[i]
        o.append(b ^ s[(s[i] + s[j]) % 256])
    return bytes(o)


class Pdf:
    def __init__(self):
        self.objs = [None]

    def add(self, body, stream=None):
        self.objs.append((body, stream))
        return len(self.objs) - 1

    def write(self, root, info=None, password=None, owner="owner", rights=-4):
        key, extra = None, ""
        fid = hashlib.md5(b"accessword").digest()
        if password is not None:
            def pad(p): return (p.encode("latin-1") + PAD)[:32]
            k = hashlib.md5(pad(owner)).digest()
            for _ in range(50): k = hashlib.md5(k).digest()
            o = pad(password)
            for i in range(20): o = rc4(bytes(x ^ i for x in k), o)
            k = hashlib.md5(pad(password) + o + (rights & 0xFFFFFFFF).to_bytes(4, "little") + fid).digest()
            for _ in range(50): k = hashlib.md5(k).digest()
            key = k
            u = rc4(k, hashlib.md5(PAD + fid).digest())
            for i in range(1, 20): u = rc4(bytes(x ^ i for x in k), u)
            extra = f"/Encrypt<</Filter/Standard/V 2/R 3/Length 128/P {rights}/O<{o.hex()}>/U<{(u + bytes(16)).hex()}>>>"
        d, at = bytearray(b"%PDF-1.4\n%\xe2\xe3\xcf\xd3\n"), []
        for n, (body, stream) in enumerate(self.objs[1:], 1):
            at.append(len(d))
            d += f"{n} 0 obj\n".encode()
            if key:  # texts are locked too
                own = hashlib.md5(key + n.to_bytes(3, "little") + b"\0\0").digest()
                body = re.sub(r"\(([^()]*)\)", lambda m: "<" + rc4(own, m.group(1).encode("latin-1")).hex() + ">", body)
            if stream is None:
                d += body.encode("latin-1")
            else:
                if key: stream = rc4(hashlib.md5(key + n.to_bytes(3, "little") + b"\0\0").digest(), stream)
                d += body.replace("LEN", str(len(stream))).encode("latin-1") + b"stream\r\n" + stream + b"\nendstream"
            d += b"\nendobj\n"
        x = len(d)
        d += f"xref\n0 {len(self.objs)}\n0000000000 65535 f \n".encode() + b"".join(b"%010d 00000 n \n" % a for a in at)
        d += f"trailer\n<</Size {len(self.objs)}/Root {root} 0 R{extra}/ID[<{fid.hex()}><{fid.hex()}>]{f'/Info {info} 0 R' if info else ''}>>\nstartxref\n{x}\n%%EOF\n".encode()
        return bytes(d)


def esc(t): return t.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def text(x, y, size, t, font="F1"): return f"BT /{font} {size} Tf {x} {y} Td ({esc(t)}) Tj ET\n"


COL = ["Knowledge is of four kinds in this school, and each",
       "has its own instrument. The first is percep-",
       "tion, which comes from the contact of a sense with",
       "its object. The second is inference, which rests on",
       "the memory of a relation that never fails."]


def journal():
    p = Pdf()
    pages = p.add("")
    font = p.add("<</Type/Font/Subtype/Type1/BaseFont/Helvetica/Encoding/WinAnsiEncoding>>")
    bold = p.add("<</Type/Font/Subtype/Type1/BaseFont/Helvetica-Bold/Encoding/WinAnsiEncoding>>")
    res = f"/Resources<</Font<</F1 {font} 0 R/F2 {bold} 0 R>>>>"
    kids = []
    for n in range(6):
        c = text(200, 800, 9, "The Journal of Reasoning") + text(290, 30, 9, ["i", "ii", "1", "2", "3", "4"][n])
        y = 740
        if n == 0:
            c += text(72, 740, 20, "On the Means of Knowing", "F2") + text(72, 700, 14, "1. Four kinds", "F2")
            y = 670
        if n == 3: c += text(72, 740, 14, "2. Inference", "F2"); y = 710
        for col in range(2):
            for part in range(3):
                for i, line in enumerate(COL):
                    if i == 0: line = f"Page {n + 1}, column {col + 1}, part {part + 1}. " + line[:22]
                    c += text(72 + 240 * col + (12 if i == 0 else 0), y - part * 90 - i * 13, 9, line)
        if n == 1: c += text(72, 300, 10, "See www.example.org for more.")
        if n == 2:
            for r, row in enumerate([("Name", "Marks", "Place"), ("Ravi", "71", "Mysuru"), ("Sita", "88", "Udupi")]):
                for k, cell in enumerate(row): c += text(80 + k * 120, 330 - r * 20, 10, cell)
            for r in range(4): c += f"72 {344 - r * 20} m 432 {344 - r * 20} l S\n"
            for k in range(4): c += f"{72 + k * 120} 344 m {72 + k * 120} 284 l S\n"
        s = p.add("<</Filter/FlateDecode/Length LEN>>", zlib.compress(c.encode("cp1252")))
        more = ""
        if n == 1: more = "/Annots[<</Type/Annot/Subtype/Link/Rect[90 296 175 312]/A<</S/URI/URI(https://www.example.org/)>>>>]"
        if n == 3: more = "/Annots[<</Type/Annot/Subtype/Widget/FT/Tx/T(name)/TU(Your name)/V(Ravi)/Rect[72 200 300 220]>><</Type/Annot/Subtype/Text/Contents(Check this source)/Rect[500 700 520 720]>>]"
        kids.append(p.add(f"<</Type/Page/Parent {pages} 0 R/MediaBox[0 0 595 842]{res}/Contents {s} 0 R{more}>>"))
    p.objs[pages] = (f"<</Type/Pages/Count {len(kids)}/Kids[{' '.join(f'{k} 0 R' for k in kids)}]>>", None)
    a, b, o = p.add(""), p.add(""), p.add("")
    p.objs[a] = (f"<</Title(Four kinds)/Parent {o} 0 R/Next {b} 0 R/Dest[{kids[0]} 0 R/XYZ 0 720 0]>>", None)
    p.objs[b] = (f"<</Title(Inference)/Parent {o} 0 R/Prev {a} 0 R/Dest[{kids[3]} 0 R/XYZ 0 760 0]>>", None)
    p.objs[o] = (f"<</First {a} 0 R/Last {b} 0 R/Count 2>>", None)
    root = p.add(f"<</Type/Catalog/Pages {pages} 0 R/Outlines {o} 0 R/PageLabels<</Nums[0<</S/r>>2<</S/D>>]>>>>")
    return p, root, p.add("<</Title(Means of Knowing)/Author(A Teacher)>>")


p, root, info = journal()
plain = p.write(root, info)
(out / "pdf_journal.pdf").write_bytes(plain)
(out / "pdf_damaged.pdf").write_bytes(plain[:plain.rindex(b"xref\n0")].replace(b"startxref", b""))
p, root, info = journal()
(out / "pdf_locked.pdf").write_bytes(p.write(root, None, password="nyaya"))
p, root, info = journal()
(out / "pdf_nocopy.pdf").write_bytes(p.write(root, None, password="", rights=-4 & ~16 & ~512))

p = Pdf()
pages = p.add("")
img = p.add("<</Type/XObject/Subtype/Image/Width 8/Height 8/ColorSpace/DeviceGray/BitsPerComponent 8/Length LEN>>", bytes(range(64)))
s = p.add("<</Length LEN>>", b"q 595 0 0 842 0 0 cm /I Do Q")
kids = [p.add(f"<</Type/Page/Parent {pages} 0 R/MediaBox[0 0 595 842]/Resources<</XObject<</I {img} 0 R>>>>/Contents {s} 0 R>>") for _ in range(2)]
p.objs[pages] = (f"<</Type/Pages/Count 2/Kids[{kids[0]} 0 R {kids[1]} 0 R]>>", None)
(out / "pdf_scan.pdf").write_bytes(p.write(p.add(f"<</Type/Catalog/Pages {pages} 0 R>>")))

p = Pdf()
pages = p.add("")
f = p.add("<</Type/Font/Subtype/TrueType/BaseFont/Nudi01e/Encoding/WinAnsiEncoding/FirstChar 32/LastChar 32/Widths[250]>>")
s = p.add("<</Length LEN>>", text(72, 700, 12, "PÀ£ÀßqÀ £ÁqÀÄ ªÀÄvÀÄÛ £ÀÄr").encode("latin-1"))
k = p.add(f"<</Type/Page/Parent {pages} 0 R/MediaBox[0 0 595 842]/Resources<</Font<</F1 {f} 0 R>>>>/Contents {s} 0 R>>")
p.objs[pages] = (f"<</Type/Pages/Count 1/Kids[{k} 0 R]>>", None)
(out / "pdf_oldfont.pdf").write_bytes(p.write(p.add(f"<</Type/Catalog/Pages {pages} 0 R>>")))
print("pdf_*.pdf")
