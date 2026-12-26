# Makes src/pdftables.cpp: glyph names, encodings and widths for reading PDF files.
# Needs: pip install fonttools reportlab. Only to be run again when a table has to change.
import os
from fontTools import agl
from fontTools.cffLib import cffStandardStrings
from fontTools.encodings.MacRoman import MacRoman
from fontTools.encodings.StandardEncoding import StandardEncoding
from reportlab.pdfbase._fontdata import encodings, widthsByFontGlyph

keep = {}
for n, u in {**agl.LEGACY_AGL2UV, **agl.AGL2UV}.items():
    us = tuple(u) if isinstance(u, (tuple, list)) else (u,)
    if len(us) != 1 or len(n) > 22:
        continue
    c = us[0]
    if (0x20 <= c < 0x250 or 0x2B0 <= c < 0x530 or 0x1E00 <= c < 0x2700 or 0xFB00 <= c <= 0xFB06 or 0x900 <= c < 0x980):
        keep[n] = c
# names of TeX fonts
keep.update(dict(nbspace=0xA0, ff=0xFB00, ffi=0xFB03, ffl=0xFB04, fi=0xFB01, fl=0xFB02, dotlessj=0x237, visiblespace=0x20, negationslash=0x338,
                 epsilon1=0x3F5, phi1=0x3D5, theta1=0x3D1, rho1=0x3F1, sigma1=0x3C2, omega1=0x3D6, lessorequalslant=0x2A7D, greaterorequalslant=0x2A7E,
                 mapsto=0x21A6, floorleft=0x230A, floorright=0x230B, ceilingleft=0x2308, ceilingright=0x2309, angbracketleft=0x27E8, angbracketright=0x27E9,
                 bardbl=0x2016, owner=0x220B, turnstileleft=0x22A2, follows=0x227B, precedes=0x227A, latticetop=0x22A4, nabla=0x2207, square=0x25A1, star=0x22C6))
blob = " ".join("%s %x" % x for x in sorted(keep.items()))


def lit(s, w=150):
    return "\n".join('    "%s"' % s[i:i + w] for i in range(0, len(s), w))


def uni(name):
    v = agl.toUnicode(name) if name and name != ".notdef" else ""
    return keep.get(name) or (ord(v[0]) if v else 0)


def arr(a):
    return ",\n    ".join(", ".join("0x%X" % x if x > 9 else str(x) for x in a[i:i + 24]) for i in range(0, len(a), 24))


def win(i):
    try:
        return ord(bytes([i]).decode("cp1252"))
    except UnicodeDecodeError:
        return 0x2022


def widths(f):
    return [widthsByFontGlyph[f].get(StandardEncoding[i], 0) for i in range(32, 127)]


out = f'''// Tables for reading the letters of PDF files: Adobe's glyph names (from the Adobe Glyph List, BSD licence), the encodings of
// simple fonts and the widths of fonts a file need not bring. Made by tools/make_pdf_tables.py.
#include "pdffont.h"

namespace pdf {{

// name and letter (hexadecimal), in the order of the names
const char kGlyphNames[] =
{lit(blob)};

const char kCffNames[] =  // the standard strings of CFF fonts, by number
{lit(" ".join(cffStandardStrings))};

const uint16_t kStandard[256] = {{
    {arr([uni(x) for x in StandardEncoding])}}};
const uint16_t kMacRoman[256] = {{
    {arr([uni(x) for x in MacRoman])}}};
const uint16_t kWinAnsi[256] = {{
    {arr([win(i) for i in range(256)])}}};
const uint16_t kSymbol[256] = {{
    {arr([uni(x) for x in encodings["SymbolEncoding"]])}}};

// letters 32 to 126 of Helvetica and Times
const uint16_t kHelvetica[95] = {{
    {arr(widths("Helvetica"))}}};
const uint16_t kTimes[95] = {{
    {arr(widths("Times-Roman"))}}};

}}  // namespace pdf
'''
open(os.path.join(os.path.dirname(__file__), "..", "src", "pdftables.cpp"), "w", encoding="utf-8", newline="\n").write(out)
print(len(keep), "names,", len(out), "bytes")
