// Word 97 to 2003 documents (.doc) as the parts of a .docx. Of Word 6 and 95 files the text is taken.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <set>

#include "oldfile.h"

namespace old {
namespace {

const char* kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
const char* kSpaces =
    " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
    " xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\""
    " xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\" xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\""
    " xmlns:wps=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\"";
const std::string kRel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
const int kNone = -100000;

std::string Path(int icol) {  // the 16 colors
    static const char* c[17] = {"auto", "000000", "0000FF", "00FFFF", "00FF00", "FF00FF", "FF0000", "FFFF00", "FFFFFF", "000080", "008080", "008000", "800080", "800000", "808000", "808080", "C0C0C0"};
    return c[icol >= 0 && icol < 17 ? icol : 0];
}
std::string ColorOf(uint32_t cv) { return cv >> 24 ? "auto" : Hex6((cv & 255) << 16 | (cv & 0xFF00) | (cv >> 16 & 255)); }
const char* NumberKind(int nfc) {
    static const char* k[] = {"decimal", "upperRoman", "lowerRoman", "upperLetter", "lowerLetter", "ordinal", "cardinalText", "ordinalText", "hex", "chicago"};
    if (nfc >= 0 && nfc < 10) return k[nfc];
    switch (nfc) {
    case 0x16: return "decimalZero";
    case 0x17: return "bullet";
    case 0x2D: return "hindiVowels";
    case 0x2E: return "hindiConsonants";
    case 0x2F: return "hindiNumbers";
    case 0x30: return "hindiCounting";
    case 0xFF: return "none";
    default: return "decimal";
    }
}
std::string When(uint32_t d) {  // the date of a change
    if (!d) return "";
    char b[40];
    int mo = d >> 16 & 15, da = d >> 11 & 31;
    if (mo < 1 || mo > 12 || da < 1) return "";
    snprintf(b, sizeof(b), "%04d-%02d-%02dT%02d:%02d:00Z", 1900 + (int)(d >> 20 & 511), mo, da, std::min(23, (int)(d >> 6 & 31)), std::min(59, (int)(d & 63)));
    return b;
}

struct Look {  // of letters; kNone: not said here
    int style = kNone, bold = kNone, italic = kNone, strike = kNone, dstrike = kNone, caps = kNone, small = kNone, hide = kNone, outline = kNone, shadow = kNone, emboss = kNone, imprint = kNone;
    int under = kNone, size = kNone, pos = kNone, space = kNone, scale = kNone, kern = kNone, high = kNone, sup = kNone, rtl = kNone, boldBi = kNone, italicBi = kNone, sizeBi = kNone;
    int f0 = kNone, f1 = kNone, f2 = kNone, fBi = kNone;
    std::string color, underColor, shade;
    bool ins = false, del = false, spec = false, data = false, ole = false, obj = false, sym = false;
    int insWho = 0, delWho = 0, symFont = 0, symChar = 0;
    uint32_t insWhen = 0, delWhen = 0;
    int64_t pic = -1;
};
struct Tab { int pos, how; };
struct Edge { int width = 0, kind = -1, space = 0; std::string color = "auto"; };  // kind -1: not said, 0: none
struct Cell { int merge = 0, vert = 0, align = 0, flow = 0; Edge e[4]; std::string shade; };  // merge 1 first, 2 joined to the left; vert 1 joined, 3 first
struct RowLook {
    std::vector<int> x;
    std::vector<Cell> c;
    Edge t[6];
    bool head = false, whole = false, bidi = false, any = false;
    int height = 0, jc = 0;
};
struct PLook {
    int style = kNone, jc = kNone, keep = kNone, next = kNone, brk = kNone, lvl = kNone, lfo = kNone, left = kNone, right = kNone, first = kNone, before = kNone, after = kNone, line = kNone, rule = 0, widow = kNone, outline = kNone, bidi = kNone, context = kNone, autoB = kNone, autoA = kNone;
    bool phys = false;
    std::vector<Tab> tabs;
    std::string shade;
    Edge e[4];
    bool inTable = false, ttp = false, cellEnd = false, innerTtp = false;
    int depth = 0;
    int frame = 0;
    RowLook row;
};
struct Piece { uint32_t cp, end, fc; bool one; int prm; };
struct Spread { uint32_t from, to; size_t at; int len; };        // letters with one look: file places, and where the changes stand
struct Style { int kind = 0, base = 0xFFF, next = 0, sti = 0xFFF; std::string name, id; std::string px, cx; PLook p; Look c; bool used = false, hidden = false; int flags = 0; int bold = 0, italic = 0, caps = 0, small = 0, strike = 0, hide = 0; bool done = false; };
struct Level { int start = 1, nfc = 0, jc = 0, follow = 0; std::string text; std::string px, cx; bool any = false; };
struct List { int id = 0; bool simple = false; Level l[9]; };
struct Over { int id = 0; int start[9]; bool has[9]; Level l[9]; };
struct Shape { int id = 0, type = 0; Props p; int x = 0, y = 0, w = 0, h = 0; bool child = false; };
struct Part { std::string name, rels; int n = 0; std::map<std::string, std::string> have; };

class Doc {
public:
    Doc(const Store& f, Result& r) : file_(f), out_(r) {}
    bool Go(const std::string& password);

private:
    const Store& file_;
    Result& out_;
    std::string w_, t_, d_;
    std::vector<Piece> pieces_;
    std::vector<std::string> prc_;
    std::vector<Spread> letters_, paras_;
    std::vector<Style> styles_;
    std::vector<std::string> fonts_, authors_, owners_;
    std::vector<List> lists_;
    std::vector<Over> overs_;
    std::vector<uint32_t> sect_;
    std::vector<std::string> sepx_;
    std::map<uint32_t, int> foot_, end_, notes_;
    std::map<uint32_t, bool> footAuto_;
    std::map<uint32_t, std::vector<std::string>> marks_;
    std::map<uint32_t, int> drawn_;                       // letter place: shape number
    std::map<int, int> txbx_[2];
    std::map<int, Shape> shapes_;
    std::vector<std::string> blips_;                      // the entries of the picture table
    std::vector<uint32_t> boxText_[2];
    std::map<uint32_t, std::array<int, 5>> spa_;
    std::map<uint32_t, uint32_t> fieldEnd_;
    int ccp_[8] = {0};
    int ftc_[3] = {0, 0, 0}, pictures_ = 0, ids_ = 0, changes_ = 0, deep_ = 0;
    std::string types_;
    std::map<std::string, std::string> picPart_;          // content to part name
    Part body_, ftnPart_, endPart_, cmtPart_;

    Bytes Table(int i) const { return Bytes(t_, Bytes(w_).U32(0x9A + 8 * i), Bytes(w_).U32(0x9A + 8 * i + 4)); }
    bool Unlock(const std::string& password);
    bool Pieces();
    void Runs(int which, std::vector<Spread>& v);
    void Styles();
    void Fonts();
    void Lists();
    void Marks();
    void Drawings();
    std::vector<std::string> Strings(const Bytes& b, std::vector<std::string>* extra = nullptr) const;
    uint32_t PlaceOf(uint32_t cp, const Piece** p = nullptr) const;
    uint32_t CharAt(uint32_t cp) const;
    static const Spread* Find(const std::vector<Spread>& v, uint32_t fc);
    void Letter(const Bytes& b, Look& l) const;
    void Para(const Bytes& b, PLook& l, int deep = 0) const;
    void Row(int op, const Bytes& v, RowLook& r) const;
    static int Size(const Bytes& b, size_t at);
    template <class F> static void Each(const Bytes& b, F f);
    const Piece* PieceOf(uint32_t cp) const;
    Look LookAt(uint32_t cp, uint32_t& until, int pstyle) const;
    std::string RPr(const Look& l, bool inStyle, int pstyle) const;
    std::string PPr(const PLook& l, bool inStyle) const;
    std::string EdgeXml(const char* n, const Edge& e, bool table) const;
    std::string StyleId(int i) const { return i >= 0 && i < (int)styles_.size() ? styles_[i].id : ""; }
    void Resolve(int i, int deep = 0);

    struct P { uint32_t from, to; PLook l; int depth; bool cell, ttp, sect; uint32_t mark; };   // to: behind its mark
    std::vector<P> Split(uint32_t from, uint32_t to) const;
    std::string Story(uint32_t from, uint32_t to, Part& part, int note = 0);
    std::string Block(std::vector<P>& p, size_t a, size_t b, int depth, Part& part, int& note);
    std::string TableXml(std::vector<P>& p, size_t a, size_t b, int depth, Part& part, int& note);
    std::string ParaXml(const P& p, Part& part, int& note);
    std::string Letters(uint32_t from, uint32_t to, Part& part, int pstyle, int& note, int depth = 0);
    std::string Sect(size_t i);
    std::string RelId(Part& part, const std::string& type, const std::string& target, bool outside);
    std::string PicturePart(const Picture& p);
    std::string PictureXml(Part& part, const Picture& pic, int64_t cx, int64_t cy, const std::string& alt, const int* at);
    std::string Inline(Part& part, size_t fc);
    std::string Drawn(Part& part, uint32_t cp);
    std::string Form(uint32_t from, uint32_t to, bool& known) const;
    std::string ShapeXml(Part& part, const Shape& s, const int* at);
    void Save(Part& part, const std::string& root, const std::string& xml, const std::string& type, const std::string& relType);
    bool OldText();
    std::string DocRels_;
    std::vector<std::array<std::string, 6>> heads_;
    std::string headXmlFor_;
    std::map<std::string, bool> refs_;
    std::map<int, std::vector<Shape>> kids;               // the shapes of a group
    std::map<uint32_t, int> flags_;
    std::vector<int> fields_;                              // open fields: 0 in the code, 1 in the result
    int code_ = 0;
    int area_ = 0;                                         // 0 main text, 1 headers
    uint32_t start_[9] = {0};
};

// ---------------------------------------------------------------- the changes (sprm)
int Doc::Size(const Bytes& b, size_t at) {  // of the value
    int op = b.U16(at);
    switch (op >> 13) {
    case 0: case 1: return 1;
    case 2: case 4: case 5: return 2;
    case 3: return 4;
    case 7: return 3;
    default:
        if (op == 0xD608) return std::max(2, b.U16(at + 2) + 1);
        if (op == 0xC615 && b.U8(at + 2) == 255) { int del = b.U8(at + 3), add = b.U8(at + 4 + 4 * del); return 1 + 1 + 4 * del + 1 + 3 * add; }
        return 1 + b.U8(at + 2);
    }
}
template <class F> void Doc::Each(const Bytes& b, F f) {
    for (size_t p = 0; p + 2 < b.size() + 0;) {
        int n = Size(b, p);
        f((int)b.U16(p), b.Part(p + 2, n));
        p += 2 + n;
    }
}
void Doc::Letter(const Bytes& b, Look& l) const {
    Each(b, [&](int op, const Bytes& v) {
        int x = v.U8(0);
        switch (op) {
        case 0x0800: l.del = x & 1; break;
        case 0x0801: l.ins = x & 1; break;
        case 0x6A03: l.pic = v.U32(0); l.spec = true; break;
        case 0x4804: l.insWho = v.U16(0); break;
        case 0x6805: l.insWhen = v.U32(0); break;
        case 0x4863: l.delWho = v.U16(0); break;
        case 0x6864: l.delWhen = v.U32(0); break;
        case 0x0806: l.data = x & 1; break;
        case 0x6A09: l.sym = true; l.symFont = v.U16(0); l.symChar = v.U16(2); break;
        case 0x080A: l.ole = x & 1; break;
        case 0x2A0C: l.high = x; break;
        case 0x4A30: l.style = v.U16(0); break;
        case 0x2A33: { Look n; n.style = l.style; n.spec = l.spec; n.pic = l.pic; n.ins = l.ins; n.del = l.del; n.insWho = l.insWho; n.delWho = l.delWho; n.insWhen = l.insWhen; n.delWhen = l.delWhen; l = n; break; }
        case 0x0835: l.bold = x; break;
        case 0x0836: l.italic = x; break;
        case 0x0837: l.strike = x; break;
        case 0x0838: l.outline = x; break;
        case 0x0839: l.shadow = x; break;
        case 0x083A: l.small = x; break;
        case 0x083B: l.caps = x; break;
        case 0x083C: l.hide = x; break;
        case 0x2A3E: l.under = x; break;
        case 0x8840: l.space = v.I16(0); break;
        case 0x2A42: l.color = Path(x); break;
        case 0x6870: l.color = ColorOf(v.U32(0)); break;
        case 0x6877: l.underColor = ColorOf(v.U32(0)); break;
        case 0x4A43: l.size = v.U16(0); break;
        case 0x4845: l.pos = v.I16(0); break;
        case 0x2A48: l.sup = x; break;
        case 0x484B: l.kern = v.U16(0); break;
        case 0x4A4F: l.f0 = v.U16(0); break;
        case 0x4A50: l.f1 = v.U16(0); break;
        case 0x4A51: l.f2 = v.U16(0); break;
        case 0x4A5E: l.fBi = v.U16(0); break;
        case 0x4852: l.scale = v.U16(0); break;
        case 0x2A53: l.dstrike = x; break;
        case 0x0854: l.imprint = x; break;
        case 0x0855: l.spec = x & 1; break;
        case 0x0856: l.obj = x & 1; break;
        case 0x0858: l.emboss = x; break;
        case 0x085A: l.rtl = x & 1; break;
        case 0x085C: l.boldBi = x; break;
        case 0x085D: l.italicBi = x; break;
        case 0x4A61: l.sizeBi = v.U16(0); break;
        case 0x4866: { int s = v.U16(0); if (s != 0xFFFF && ((s >> 5 & 31) || s >> 10)) l.shade = Path(s >> 10 == 1 ? s & 31 : s >> 5 & 31); break; }
        case 0xCA71: if (v.size() >= 11) l.shade = v.U16(9) == 1 ? ColorOf(v.U32(1)) : ColorOf(v.U32(5)); break;
        }
    });
}
static Edge Old80(const Bytes& v, size_t at) {
    Edge e;
    if (v.U32(at) == 0xFFFFFFFF) { e.kind = 0; return e; }
    e.width = v.U8(at); e.kind = v.U8(at + 1); e.color = Path(v.U8(at + 2)); e.space = v.U8(at + 3) & 31;
    return e;
}
static Edge New(const Bytes& v, size_t at) {
    Edge e;
    e.color = ColorOf(v.U32(at)); e.width = v.U8(at + 4); e.kind = v.U8(at + 5); e.space = v.U8(at + 6) & 31;
    if (e.kind == 255) e.kind = 0;
    return e;
}
static std::string Shade80(int s) { return s == 0xFFFF || !((s >> 5 & 31) || s >> 10) ? "" : Path(s >> 10 == 1 ? s & 31 : s >> 5 & 31); }
static std::string ShadeNew(const Bytes& v, size_t at) { std::string c = v.U16(at + 8) == 1 ? ColorOf(v.U32(at)) : ColorOf(v.U32(at + 4)); return c == "auto" ? "" : c; }

void Doc::Row(int op, const Bytes& v, RowLook& r) const {
    r.any = true;
    switch (op) {
    case 0xD608: {
        int n = v.U8(2);
        if (n > 63) return;
        r.x.clear();
        r.c.assign(n, Cell());
        for (int i = 0; i <= n; ++i) r.x.push_back(v.I16(3 + 2 * i));
        size_t p = 3 + 2 * (n + 1);
        for (int i = 0; i < n && p + 20 <= v.size() + 1; ++i, p += 20) {
            int f = v.U16(p);
            Cell& c = r.c[i];
            c.merge = f & 2 ? 2 : f & 1 ? 1 : 0;
            c.flow = f >> 2 & 7;
            c.vert = f & 0x40 ? 3 : f & 0x20 ? 1 : 0;
            c.align = f >> 7 & 3;
            for (int k = 0; k < 4; ++k) c.e[k] = Old80(v, p + 4 + 4 * k);
            for (int k = 0; k < 4; ++k) if (!v.U32(p + 4 + 4 * k)) c.e[k].kind = -1;
        }
        break;
    }
    case 0x5400: case 0x548A: r.jc = v.U16(0); break;
    case 0x3403: case 0x3466: r.whole = v.U8(0) & 1; break;
    case 0x3404: r.head = v.U8(0) & 1; break;
    case 0x9407: r.height = v.I16(0); break;
    case 0x560B: r.bidi = v.U16(0) & 1; break;
    case 0xD605: for (int i = 0; i < 6; ++i) r.t[i] = Old80(v, 1 + 4 * i); break;
    case 0xD613: for (int i = 0; i < 6; ++i) r.t[i] = New(v, 1 + 8 * i); break;
    case 0xD62B: { size_t i = v.U8(1); if (i < r.c.size()) r.c[i].vert = v.U8(2) & 3; break; }
    case 0xD62C: for (size_t i = v.U8(1); i < v.U8(2) && i < r.c.size(); ++i) r.c[i].align = v.U8(3); break;
    case 0x5624: for (size_t i = v.U8(0); i < v.U8(1) && i < r.c.size(); ++i) r.c[i].merge = i == v.U8(0) ? 1 : 2; break;
    case 0x5625: for (size_t i = v.U8(0); i < v.U8(1) && i < r.c.size(); ++i) r.c[i].merge = 0; break;
    case 0xD609: for (size_t i = 0; 1 + 2 * i + 2 <= v.size() && i < r.c.size(); ++i) r.c[i].shade = Shade80(v.U16(1 + 2 * i)); break;
    case 0xD612: case 0xD616: case 0xD60C: { size_t s = op == 0xD612 ? 0 : op == 0xD616 ? 22 : 44; for (size_t i = 0; 1 + 10 * i + 10 <= v.size() && s + i < r.c.size(); ++i) r.c[s + i].shade = ShadeNew(v, 1 + 10 * i); break; }
    case 0xD61A: case 0xD61B: case 0xD61C: case 0xD61D: { int k = op - 0xD61A; for (size_t i = 0; 1 + 4 * i + 4 <= v.size() && i < r.c.size(); ++i) { uint32_t cv = v.U32(1 + 4 * i); if (r.c[i].e[k].kind > 0) r.c[i].e[k].color = ColorOf(cv); } break; }
    case 0xD62F: {
        int which = v.U8(3);
        for (size_t i = v.U8(1); i < v.U8(2) && i < r.c.size(); ++i) for (int k = 0; k < 4; ++k) if (which & 1 << k) r.c[i].e[k] = New(v, 4);
        break;
    }
    case 0xD620: {
        int which = v.U8(3);
        for (size_t i = v.U8(1); i < v.U8(2) && i < r.c.size(); ++i) for (int k = 0; k < 4; ++k) if (which & 1 << k) r.c[i].e[k] = Old80(v, 4);
        break;
    }
    }
}
void Doc::Para(const Bytes& b, PLook& l, int deep) const {
    Each(b, [&](int op, const Bytes& v) {
        int x = v.U8(0);
        switch (op) {
        case 0x4600: l.style = v.U16(0); break;
        case 0x2403: l.jc = x; l.phys = true; break;
        case 0x2461: l.jc = x; l.phys = false; break;
        case 0x2405: l.keep = x & 1; break;
        case 0x2406: l.next = x & 1; break;
        case 0x2407: l.brk = x & 1; break;
        case 0x260A: l.lvl = std::min(8, x); break;
        case 0x460B: l.lfo = v.I16(0); break;
        case 0xC60D: case 0xC615: {
            size_t p = 1;
            int del = v.U8(p++);
            for (int i = 0; i < del; ++i) { int at = v.I16(p + 2 * i); l.tabs.erase(std::remove_if(l.tabs.begin(), l.tabs.end(), [&](const Tab& t) { return t.pos == at; }), l.tabs.end()); l.tabs.push_back({at, -1}); }
            p += (op == 0xC615 ? 4 : 2) * (size_t)del;
            int add = v.U8(p++);
            for (int i = 0; i < add && i < 64; ++i) { int at = v.I16(p + 2 * i); l.tabs.erase(std::remove_if(l.tabs.begin(), l.tabs.end(), [&](const Tab& t) { return t.pos == at; }), l.tabs.end()); l.tabs.push_back({at, v.U8(p + 2 * add + i)}); }
            break;
        }
        case 0x840E: case 0x845D: l.right = v.I16(0); break;
        case 0x840F: case 0x845E: l.left = v.I16(0); break;
        case 0x8411: case 0x8460: l.first = v.I16(0); break;
        case 0x6412: l.line = v.I16(0); l.rule = v.I16(2); break;
        case 0xA413: l.before = v.U16(0); break;
        case 0xA414: l.after = v.U16(0); break;
        case 0x245B: l.autoB = x & 1; break;
        case 0x245C: l.autoA = x & 1; break;
        case 0x2416: l.inTable = x & 1; if (l.inTable && !l.depth) l.depth = 1; break;
        case 0x2417: l.ttp = x & 1; break;
        case 0x6649: l.depth = std::max(0, std::min(20, (int)v.I32(0))); break;
        case 0x664A: l.depth = std::max(0, std::min(20, l.depth + v.I32(0))); break;
        case 0x244B: l.cellEnd = x & 1; break;
        case 0x244C: l.innerTtp = x & 1; break;
        case 0x2431: l.widow = x & 1; break;
        case 0x2640: l.outline = x; break;
        case 0x2441: l.bidi = x & 1; break;
        case 0x246D: l.context = x & 1; break;
        case 0x261B: l.frame |= 1; break;
        case 0x442D: l.shade = Shade80(v.U16(0)); break;
        case 0xC64D: l.shade = ShadeNew(v, 1); break;
        case 0x6424: case 0x6425: case 0x6426: case 0x6427: l.e[op - 0x6424] = Old80(v, 0); break;
        case 0xC64E: case 0xC64F: case 0xC650: case 0xC651: l.e[op - 0xC64E] = New(v, 1); break;
        case 0x6645: case 0x6646: {
            if (deep) break;
            Bytes d(d_);
            size_t at = v.U32(0);
            Para(d.Part(at + 2, d.U16(at)), l, 1);
            break;
        }
        default: if ((op >> 10 & 7) == 5) Row(op, v, l.row);
        }
    });
}

// ---------------------------------------------------------------- finding things
bool Doc::Unlock(const std::string& password) {
    Bytes b(w_);
    if (!(b.U16(0x0A) & 0x100)) return true;
    out_.password = true;
    if (b.U16(0x0A) & 0x8000) { out_.error = "It is locked with a password in a way of very old Word versions, which cannot be opened here."; return false; }
    size_t head = b.U32(0x0E);
    Lock k;
    if (!k.Set(t_.substr(0, head), password)) {
        if (!k.known) out_.error = "It is locked with a password in a way that cannot be opened here.";
        return false;
    }
    out_.password = false;
    auto open = [&](std::string& s, size_t clear) {
        std::string keep = s.substr(0, clear);
        for (size_t p = 0, n = 0; p < s.size(); p += 512, ++n) Lock::Rc4(k.Block((uint32_t)n), &s[p], std::min<size_t>(512, s.size() - p));
        s.replace(0, keep.size(), keep);
    };
    open(w_, 68);
    open(t_, head);
    open(d_, 0);
    return true;
}
bool Doc::Pieces() {
    Bytes c = Table(33);
    size_t p = 0;
    while (p < c.size() && c.U8(p) == 1) { prc_.push_back(c.Str(p + 3, c.U16(p + 1))); p += 3 + c.U16(p + 1); }
    if (c.U8(p) != 2) return false;
    Bytes t = c.Part(p + 5, c.U32(p + 1));
    if (t.size() < 16) return false;
    size_t n = (t.size() - 4) / 12;
    uint32_t last = 0;
    for (size_t i = 0; i < n; ++i) {
        Piece q;
        q.cp = t.U32(4 * i);
        q.end = t.U32(4 * i + 4);
        uint32_t fc = t.U32(4 * (n + 1) + 8 * i + 2);
        q.prm = t.U16(4 * (n + 1) + 8 * i + 6);
        q.one = fc & 0x40000000;
        q.fc = q.one ? (fc & 0x3FFFFFFF) / 2 : fc & 0x3FFFFFFF;
        if (q.cp != last || q.end < q.cp) break;
        size_t room = q.fc < w_.size() ? (w_.size() - q.fc) / (q.one ? 1 : 2) : 0;
        if (q.end - q.cp > room) q.end = q.cp + (uint32_t)room;
        last = q.end;
        if (q.end > q.cp) pieces_.push_back(q);
        if (q.end != t.U32(4 * i + 4)) break;
    }
    return !pieces_.empty();
}
const Piece* Doc::PieceOf(uint32_t cp) const {
    size_t a = 0, b = pieces_.size();
    while (a < b) { size_t m = (a + b) / 2; if (pieces_[m].end <= cp) a = m + 1; else b = m; }
    return a < pieces_.size() && pieces_[a].cp <= cp ? &pieces_[a] : nullptr;
}
uint32_t Doc::PlaceOf(uint32_t cp, const Piece** out) const {
    const Piece* p = PieceOf(cp);
    if (out) *out = p;
    return p ? p->fc + (cp - p->cp) * (p->one ? 1 : 2) : 0;
}
uint32_t Doc::CharAt(uint32_t cp) const {
    const Piece* p = PieceOf(cp);
    if (!p) return 0;
    Bytes b(w_);
    return p->one ? b.U8(p->fc + (cp - p->cp)) : b.U16(p->fc + 2 * (cp - p->cp));
}
void Doc::Runs(int which, std::vector<Spread>& v) {
    Bytes t = Table(which), w(w_);
    if (t.size() < 12) return;
    size_t n = (t.size() - 4) / 8;
    bool para = which == 13;
    for (size_t i = 0; i < n; ++i) {
        size_t page = (size_t)(t.U32(4 * (n + 1) + 4 * i) & 0x3FFFFF) * 512;
        if (page + 512 > w_.size()) continue;
        int k = w.U8(page + 511);
        if (k * (para ? 17 : 5) + 4 > 511) continue;
        for (int j = 0; j < k; ++j) {
            Spread s;
            s.from = w.U32(page + 4 * j);
            s.to = w.U32(page + 4 * j + 4);
            int off = w.U8(page + 4 * (k + 1) + (para ? 13 : 1) * j) * 2;
            s.at = 0; s.len = 0;
            if (off) {
                size_t q = page + off;
                int cb = w.U8(q);
                if (para) { if (cb) { s.at = q + 1; s.len = 2 * cb - 1; } else { s.at = q + 2; s.len = 2 * w.U8(q + 1); } }
                else { s.at = q + 1; s.len = cb; }
                if (s.at + s.len > page + 511) s.len = std::max(0, (int)(page + 511 - s.at));
            }
            if (s.to > s.from) v.push_back(s);
        }
    }
    std::stable_sort(v.begin(), v.end(), [](const Spread& a, const Spread& b) { return a.from < b.from; });
}
const Spread* Doc::Find(const std::vector<Spread>& v, uint32_t fc) {
    size_t a = 0, b = v.size();
    while (a < b) { size_t m = (a + b) / 2; if (v[m].from <= fc) a = m + 1; else b = m; }
    return a && fc < v[a - 1].to ? &v[a - 1] : nullptr;
}
std::vector<std::string> Doc::Strings(const Bytes& b, std::vector<std::string>* extra) const {
    std::vector<std::string> o;
    bool wide = b.U16(0) == 0xFFFF;
    size_t p = wide ? 2 : 0;
    int n = b.U16(p), more = b.U16(p + 2);
    p += 4;
    for (int i = 0; i < n && p < b.size(); ++i) {
        int len = wide ? b.U16(p) : b.U8(p);
        p += wide ? 2 : 1;
        if (wide) { o.push_back(From16(b, p, len)); p += 2 * (size_t)len; } else { o.push_back(FromCode(b.Str(p, len), 1252)); p += len; }
        if (extra) extra->push_back(b.Str(p, more));
        p += more;
    }
    return o;
}
void Doc::Fonts() {
    Bytes b = Table(15);
    int n = b.U16(0);
    size_t p = 4;
    for (int i = 0; i < n && p < b.size(); ++i) {
        size_t len = b.U8(p) + 1;
        Bytes f = b.Part(p, len);
        std::string s;
        size_t k = 40;
        while (k + 1 < f.size() && f.U16(k)) k += 2;
        s = From16(f, 40, (k - 40) / 2);
        fonts_.push_back(s);
        p += len;
    }
}
void Doc::Styles() {
    Bytes b = Table(1);
    size_t head = b.U16(0);
    Bytes h = b.Part(2, head);
    int n = h.U16(0), base = h.U16(2);
    for (int i = 0; i < 3; ++i) ftc_[i] = h.U16(12 + 2 * i);
    if (n > 4095 || base < 10) return;
    static const struct { int sti; const char* name; } known[] = {{0, "Normal"}, {29, "footnote text"}, {30, "annotation text"}, {31, "header"}, {32, "footer"}, {34, "caption"}, {38, "footnote reference"}, {39, "annotation reference"}, {41, "page number"}, {42, "endnote reference"}, {43, "endnote text"}, {47, "List"}, {48, "List Bullet"}, {49, "List Number"}, {62, "Title"}, {65, "Default Paragraph Font"}, {66, "Body Text"}, {67, "Body Text Indent"}, {74, "Subtitle"}, {85, "Hyperlink"}, {86, "FollowedHyperlink"}, {87, "Strong"}, {88, "Emphasis"}, {105, "Normal Table"}, {107, "No List"}, {154, "Table Grid"}};
    std::set<std::string> ids, names;
    size_t p = 2 + head;
    for (int i = 0; i < n && p < b.size(); ++i) {
        size_t len = b.U16(p);
        Bytes s = b.Part(p + 2, len);
        p += 2 + len + (len & 1);
        styles_.emplace_back();
        Style& y = styles_.back();
        if (!len) continue;
        y.sti = s.U16(0) & 0xFFF;
        y.kind = s.U16(2) & 15;
        y.base = s.U16(2) >> 4;
        int cupx = s.U16(4) & 15;
        y.next = s.U16(4) >> 4;
        y.flags = s.U16(8);
        size_t q = base;
        int cch = s.U16(q);
        y.name = Clean(From16(s, q + 2, cch));
        q += 2 + 2 * (size_t)cch + 2;
        if (y.sti >= 1 && y.sti <= 9) y.name = "heading " + N(y.sti);
        else if (y.sti >= 19 && y.sti <= 27) y.name = "toc " + N(y.sti - 18);
        else for (auto& k : known) if (k.sti == y.sti) y.name = k.name;
        size_t comma = y.name.find(',');
        if (comma != std::string::npos && comma) y.name.resize(comma);  // further names stand behind it
        if (y.name.empty()) y.name = "Style " + N(i);
        while (names.count(y.name)) y.name += " " + N(i);
        names.insert(y.name);
        for (char c : y.name) if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) y.id += c;
        if (y.id.empty()) y.id = "Style" + N(i);
        y.id[0] = (char)(y.id[0] >= 'a' && y.id[0] <= 'z' ? y.id[0] - 32 : y.id[0]);
        while (!ids.insert(y.id).second) y.id += N(i);
        std::vector<Bytes> u;
        for (int k = 0; k < cupx && q < s.size(); ++k) { size_t l = s.U16(q); u.push_back(s.Part(q + 2, l)); q += 2 + l + (l & 1); }
        if (y.kind == 1) { if (u.size() > 0) y.px = u[0].Str(2, u[0].size()); if (u.size() > 1) y.cx = u[1].Str(0, u[1].size()); }
        else if (y.kind == 2) { if (u.size() > 0) y.cx = u[0].Str(0, u[0].size()); }
        Para(Bytes(y.px), y.p);
        Letter(Bytes(y.cx), y.c);
    }
    for (int i = 0; i < (int)styles_.size(); ++i) Resolve(i);
}
void Doc::Resolve(int i, int deep) {  // what is on in a style with all below it
    if (i < 0 || i >= (int)styles_.size() || styles_[i].done || deep > 20) return;
    Style& s = styles_[i];
    s.done = true;
    Style b;
    if (s.base < (int)styles_.size() && s.base != i) { Resolve(s.base, deep + 1); b = styles_[s.base]; }
    auto on = [](int v, int below) { return v == kNone || v == 0x80 ? below : v == 0x81 ? !below : v & 1; };
    s.bold = on(s.c.bold, b.bold); s.italic = on(s.c.italic, b.italic); s.caps = on(s.c.caps, b.caps); s.small = on(s.c.small, b.small); s.strike = on(s.c.strike, b.strike); s.hide = on(s.c.hide, b.hide);
}

void Doc::Lists() {
    Bytes w(w_);
    uint32_t at = w.U32(0x9A + 8 * 73), len = w.U32(0x9A + 8 * 73 + 4);
    if (!len || at >= t_.size()) return;
    Bytes b(t_, at, t_.size());
    int n = b.U16(0);
    size_t p = 2 + 28 * (size_t)n;
    auto level = [&](const Bytes& b, size_t& p) {
        Level l;
        l.any = true;
        l.start = b.I32(p); l.nfc = b.U8(p + 4); l.jc = b.U8(p + 5) & 3; l.follow = b.U8(p + 15);
        int cx = b.U8(p + 24), px = b.U8(p + 25);
        p += 28;
        l.px = b.Str(p, px); p += px;
        l.cx = b.Str(p, cx); p += cx;
        int c = b.U16(p);
        for (int i = 0; i < c && i < 200; ++i) {
            int ch = b.U16(p + 2 + 2 * i);
            if (ch < 9) l.text += "%" + N(ch + 1);
            else if (l.nfc == 23 && ch >= 0xF000 && ch <= 0xF0FF) Utf8(l.text, ch);
            else { std::string one = From16(b, p + 2 + 2 * i, ch >= 0xD800 && ch < 0xDC00 ? 2 : 1); l.text += one; if (ch >= 0xD800 && ch < 0xDC00) ++i; }
        }
        p += 2 + 2 * (size_t)c;
        return l;
    };
    for (int i = 0; i < n && 2 + 28 * (size_t)i < b.size(); ++i) {
        List l;
        l.id = b.I32(2 + 28 * i);
        l.simple = b.U8(2 + 28 * i + 26) & 1;
        int m = l.simple ? 1 : 9;
        for (int k = 0; k < m && p < b.size(); ++k) l.l[k] = level(b, p);
        lists_.push_back(std::move(l));
    }
    Bytes o = Table(74);
    int k = o.I32(0);
    if (k < 0 || k > 4000) return;
    size_t q = 4 + 16 * (size_t)k;
    for (int i = 0; i < k && 4 + 16 * (size_t)i < o.size(); ++i) {
        Over v;
        v.id = o.I32(4 + 16 * i);
        for (int j = 0; j < 9; ++j) { v.start[j] = -1; v.has[j] = false; }
        int c = o.U8(4 + 16 * i + 12);
        q += 4;
        for (int j = 0; j < c && q < o.size(); ++j) {
            int start = o.I32(q), f = o.I32(q + 4), lv = f & 15;
            q += 8;
            Level l;
            if (f & 0x20) l = level(o, q);
            if (lv < 9) { if (f & 0x10) v.start[lv] = start; if (f & 0x20) { v.has[lv] = true; v.l[lv] = l; } }
        }
        overs_.push_back(std::move(v));
    }
}

void Doc::Marks() {
    auto refs = [&](int which, int each, std::map<uint32_t, int>& m) {
        Bytes b = Table(which);
        if (b.size() < 4) return;
        size_t n = (b.size() - 4) / (4 + each);
        for (size_t i = 0; i < n; ++i) { m[b.U32(4 * i)] = (int)i; if (each == 2) footAuto_[b.U32(4 * i)] = b.U16(4 * (n + 1) + 2 * i) != 0; }
    };
    refs(2, 2, foot_);
    refs(46, 2, end_);
    refs(4, 30, notes_);
    authors_ = Strings(Table(51));
    Bytes g = Table(36);
    for (size_t p = 0; p + 1 < g.size();) { int n = g.U16(p); owners_.push_back(From16(g, p + 2, n)); p += 2 + 2 * (size_t)n; }
    // bookmarks
    std::vector<std::string> names = Strings(Table(21));
    Bytes f = Table(22), l = Table(23);
    if (f.size() >= 4) {
        size_t n = (f.size() - 4) / 8;
        for (size_t i = 0; i < n && i < names.size(); ++i) {
            uint32_t a = f.U32(4 * i);
            size_t e = f.U16(4 * (n + 1) + 4 * i);
            if (names[i].empty() || 4 * e + 4 > l.size()) continue;
            std::string id = N(1000 + (int)i);
            marks_[a].push_back("<w:bookmarkStart w:id=\"" + id + "\" w:name=\"" + Esc(names[i]) + "\"/>");
            marks_[std::max(a, l.U32(4 * e))].push_back("<w:bookmarkEnd w:id=\"" + id + "\"/>");
        }
    }
    // the words that comments are about
    std::vector<std::string> extra;
    Strings(Table(37), &extra);
    Bytes cf = Table(42), cl = Table(43), cr = Table(4);
    if (cf.size() >= 4 && cr.size() >= 4) {
        size_t n = (cf.size() - 4) / 8, m = (cr.size() - 4) / 34;
        for (size_t i = 0; i < n && i < extra.size(); ++i) {
            int tag = Bytes(extra[i]).I32(2);
            for (size_t k = 0; k < m; ++k) if (cr.I32(4 * (m + 1) + 30 * k + 26) == tag && tag != -1) {
                size_t e = cf.U16(4 * (n + 1) + 4 * i);
                if (4 * e + 4 > cl.size()) break;
                uint32_t a = cf.U32(4 * i), z = std::max(a, cl.U32(4 * e));
                marks_[a].push_back("<w:commentRangeStart w:id=\"" + N(k) + "\"/>");
                marks_[z].insert(marks_[z].begin(), "<w:commentRangeEnd w:id=\"" + N(k) + "\"/>");
                break;
            }
        }
    }
}

void Doc::Drawings() {
    for (int a = 0; a < 2; ++a) {
        Bytes b = Table(a ? 41 : 40);
        if (b.size() >= 4) {
            size_t n = (b.size() - 4) / 30;
            for (size_t i = 0; i < n; ++i) {
                size_t q = 4 * (n + 1) + 26 * i;
                spa_[b.U32(4 * i) + (a ? start_[2] : 0)] = {b.I32(q), b.I32(q + 4), b.I32(q + 8), b.I32(q + 12), b.I32(q + 16)};
                drawn_[b.U32(4 * i) + (a ? start_[2] : 0)] = b.I32(q);
            }
        }
        Bytes t = Table(a ? 58 : 56);
        if (t.size() >= 4) { size_t n = (t.size() - 4) / 26; for (size_t i = 0; i <= n; ++i) boxText_[a].push_back(t.U32(4 * i)); }
    }
    Bytes g = Table(50);
    size_t p = 0;
    ArtRec r;
    if (!NextArt(g, p, r) || r.type != 0xF000) return;
    {
        Bytes in = g.Part(r.at, r.len);
        size_t q = 0;
        ArtRec k;
        while (NextArt(in, q, k)) if (k.type == 0xF001) {
            Bytes st = in.Part(k.at, k.len);
            size_t z = 0, from = 0;
            ArtRec e;
            for (; NextArt(st, z, e); from = z) blips_.push_back(st.Str(from, z - from));
        }
    }
    // the shapes; those of a group take the place of the group
    struct Walk { Doc& d; void Go(const Bytes& b, int deep, const double* map) {
        size_t p = 0;
        ArtRec r;
        bool first = true;
        double inner[4];
        bool have = false;
        while (NextArt(b, p, r)) {
            Bytes in = b.Part(r.at, r.len);
            if (deep > 12) return;
            if (r.type == 0xF003) { Go(in, deep + 1, have ? inner : map); continue; }
            if (r.type != 0xF004) { if (r.type == 0xF002) Go(in, deep + 1, map); continue; }
            Shape s;
            size_t q = 0;
            ArtRec k;
            double own[4] = {0, 0, 0, 0};
            bool grp = false;
            int fl = 0;
            while (NextArt(in, q, k)) {
                Bytes v = in.Part(k.at, k.len);
                if (k.type == 0xF00A) { s.id = v.I32(0); s.type = k.inst; fl = v.I32(4); }
                if (k.type == 0xF00B || k.type == 0xF121 || k.type == 0xF122) s.p.Read(v, k.inst);
                if (k.type == 0xF009) { for (int i = 0; i < 4; ++i) own[i] = v.I32(4 * i); grp = true; }
                if (k.type == 0xF00F) { s.child = true; s.x = v.I32(0); s.y = v.I32(4); s.w = v.I32(8) - s.x; s.h = v.I32(12) - s.y; }
            }
            (void)fl; (void)own; (void)first;
            if (grp) { if (s.id) d.shapes_[s.id] = s; d.shapes_[s.id].type = -1; group = s.id; first = false; have = false; continue; }
            if (s.child && group) d.kids[group].push_back(s);
            if (s.id) d.shapes_[s.id] = s;
            first = false;
        }
    } int group = 0; };
    while (p < g.size()) {
        ++p;  // which text the drawing belongs to
        if (!NextArt(g, p, r)) break;
        Walk w{*this};
        w.Go(g.Part(r.at, r.len), 0, nullptr);
    }
}

// ---------------------------------------------------------------- writing the looks
Look Doc::LookAt(uint32_t cp, uint32_t& until, int) const {
    Look l;
    const Piece* p = nullptr;
    uint32_t fc = PlaceOf(cp, &p);
    until = cp + 1;
    if (!p) return l;
    until = p->end;
    int each = p->one ? 1 : 2;
    const Spread* s = Find(letters_, fc);
    if (s) { until = std::min(until, cp + std::max<uint32_t>(1, (s->to - fc + each - 1) / each)); if (s->len) Letter(Bytes(w_, s->at, s->len), l); }
    if (p->prm) {
        if (p->prm & 1) { size_t i = p->prm >> 1; if (i < prc_.size()) Letter(Bytes(prc_[i]), l); }
        else {
            int k = p->prm >> 1 & 127, v = p->prm >> 8;
            static const std::map<int, int> one = {{0x41, 0x0800}, {0x42, 0x0801}, {0x55, 0x0835}, {0x56, 0x0836}, {0x57, 0x0837}, {0x58, 0x0838}, {0x59, 0x0839}, {0x5A, 0x083A}, {0x5B, 0x083B}, {0x5C, 0x083C}, {0x5E, 0x2A3E}, {0x62, 0x2A42}, {0x68, 0x2A48}, {0x73, 0x2A53}};
            auto i = one.find(k);
            if (i != one.end()) { std::string x; x += (char)i->second; x += (char)(i->second >> 8); x += (char)v; Letter(Bytes(x), l); }
        }
    }
    return l;
}
std::string Doc::RPr(const Look& l, bool inStyle, int pstyle) const {
    std::string x;
    static const Style none;
    const Style& ps = pstyle >= 0 && pstyle < (int)styles_.size() ? styles_[pstyle] : none;
    const Style& cs = l.style >= 0 && l.style < (int)styles_.size() ? styles_[l.style] : none;
    if (!inStyle && l.style != kNone && l.style != 10 && !StyleId(l.style).empty() && cs.kind == 2 && cs.sti != 65) x += "<w:rStyle w:val=\"" + StyleId(l.style) + "\"/>";
    auto font = [&](int i) { return i >= 0 && i < (int)fonts_.size() ? Esc(fonts_[i]) : std::string(); };
    std::string f;
    if (!font(l.f0).empty()) f += " w:ascii=\"" + font(l.f0) + "\"";
    if (!font(l.f1).empty()) f += " w:eastAsia=\"" + font(l.f1) + "\"";
    if (!font(l.f2).empty()) f += " w:hAnsi=\"" + font(l.f2) + "\"";
    if (!font(l.fBi).empty()) f += " w:cs=\"" + font(l.fBi) + "\"";
    if (!f.empty()) x += "<w:rFonts" + f + "/>";
    auto flag = [&](const char* n, int v, int below) {
        if (v == kNone || (v == 0x80 && !inStyle)) return;
        int on = v == 0x81 ? !below : v == 0x80 ? below : v & 1;
        x += std::string("<w:") + n + (on ? "/>" : " w:val=\"0\"/>");
    };
    int up = inStyle && pstyle >= 0 && pstyle < (int)styles_.size() ? styles_[pstyle].base : -1;
    const Style& bs = inStyle ? (up >= 0 && up < (int)styles_.size() ? styles_[up] : none) : ps;
    flag("b", l.bold, bs.bold ^ (inStyle ? 0 : cs.bold)); if (l.boldBi != kNone && l.boldBi < 2) flag("bCs", l.boldBi, 0);
    flag("i", l.italic, bs.italic ^ (inStyle ? 0 : cs.italic)); if (l.italicBi != kNone && l.italicBi < 2) flag("iCs", l.italicBi, 0);
    flag("caps", l.caps, bs.caps); flag("smallCaps", l.small, bs.small); flag("strike", l.strike, bs.strike); flag("dstrike", l.dstrike, 0);
    flag("outline", l.outline, 0); flag("shadow", l.shadow, 0); flag("emboss", l.emboss, 0); flag("imprint", l.imprint, 0); flag("vanish", l.hide, bs.hide);
    if (!l.color.empty()) x += "<w:color w:val=\"" + l.color + "\"/>";
    if (l.space != kNone) x += "<w:spacing w:val=\"" + N(std::max(-1584, std::min(1584, l.space))) + "\"/>";
    if (l.scale != kNone && l.scale > 0 && l.scale <= 600) x += "<w:w w:val=\"" + N(l.scale) + "\"/>";
    if (l.kern != kNone && l.kern <= 3276) x += "<w:kern w:val=\"" + N(l.kern) + "\"/>";
    if (l.pos != kNone && std::abs(l.pos) <= 3168) x += "<w:position w:val=\"" + N(l.pos) + "\"/>";
    if (l.size != kNone && l.size >= 2 && l.size <= 3276) x += "<w:sz w:val=\"" + N(l.size) + "\"/>";
    if (l.sizeBi != kNone && l.sizeBi >= 2 && l.sizeBi <= 3276) x += "<w:szCs w:val=\"" + N(l.sizeBi) + "\"/>";
    static const char* hi[17] = {"none", "black", "blue", "cyan", "green", "magenta", "red", "yellow", "white", "darkBlue", "darkCyan", "darkGreen", "darkMagenta", "darkRed", "darkYellow", "darkGray", "lightGray"};
    if (l.high >= 0 && l.high < 17) x += std::string("<w:highlight w:val=\"") + hi[l.high] + "\"/>";
    if (l.under != kNone) {
        static const std::map<int, const char*> u = {{0, "none"}, {1, "single"}, {2, "words"}, {3, "double"}, {4, "dotted"}, {6, "thick"}, {7, "dash"}, {9, "dotDash"}, {10, "dotDotDash"}, {11, "wave"}, {20, "dottedHeavy"}, {23, "dashedHeavy"}, {25, "dashDotHeavy"}, {26, "dashDotDotHeavy"}, {27, "wavyHeavy"}, {39, "dashLong"}, {43, "wavyDouble"}, {55, "dashLongHeavy"}};
        auto i = u.find(l.under);
        x += std::string("<w:u w:val=\"") + (i == u.end() ? "single" : i->second) + "\"" + (l.underColor.empty() || !l.under ? "" : " w:color=\"" + l.underColor + "\"") + "/>";
    }
    if (!l.shade.empty() && l.shade != "auto") x += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + l.shade + "\"/>";
    if (l.sup != kNone) x += std::string("<w:vertAlign w:val=\"") + (l.sup == 1 ? "superscript" : l.sup == 2 ? "subscript" : "baseline") + "\"/>";
    if (l.rtl != kNone) x += l.rtl ? "<w:rtl/>" : "<w:rtl w:val=\"0\"/>";
    return x;
}
std::string Doc::EdgeXml(const char* n, const Edge& e, bool) const {
    if (e.kind < 0) return "";
    static const char* k[28] = {"nil", "single", "thick", "double", "single", "single", "dotted", "dashed", "dotDash", "dotDotDash", "triple", "thinThickSmallGap", "thickThinSmallGap", "thinThickThinSmallGap", "thinThickMediumGap", "thickThinMediumGap", "thinThickThinMediumGap", "thinThickLargeGap", "thickThinLargeGap", "thinThickThinLargeGap", "wave", "doubleWave", "dashSmallGap", "dashDotStroked", "threeDEmboss", "threeDEngrave", "outset", "inset"};
    if (!e.kind) return std::string("<w:") + n + " w:val=\"nil\"/>";
    return std::string("<w:") + n + " w:val=\"" + (e.kind < 28 ? k[e.kind] : "single") + "\" w:sz=\"" + N(std::max(2, std::min(96, e.width))) + "\" w:space=\"" + N(e.space) + "\" w:color=\"" + e.color + "\"/>";
}
std::string Doc::PPr(const PLook& l, bool inStyle) const {
    std::string x;
    if (!inStyle && l.style != kNone && !StyleId(l.style).empty() && l.style != 0 && styles_[l.style].kind == 1) x += "<w:pStyle w:val=\"" + StyleId(l.style) + "\"/>";
    auto flag = [&](const char* n, int v) { if (v != kNone) x += std::string("<w:") + n + (v ? "/>" : " w:val=\"0\"/>"); };
    flag("keepNext", l.next); flag("keepLines", l.keep); flag("pageBreakBefore", l.brk); flag("widowControl", l.widow);
    int lfo = l.lfo;
    if (lfo != kNone) {
        bool good = lfo > 0 && lfo <= (int)overs_.size();
        if (good || !inStyle) x += "<w:numPr><w:ilvl w:val=\"" + N(l.lvl == kNone || !good ? 0 : l.lvl) + "\"/><w:numId w:val=\"" + N(good ? lfo : 0) + "\"/></w:numPr>";
    } else if (l.lvl != kNone && !inStyle && l.style != kNone && l.lvl > 0) x += "<w:numPr><w:ilvl w:val=\"" + N(l.lvl) + "\"/></w:numPr>";
    std::string b;
    static const char* side[4] = {"top", "left", "bottom", "right"};
    for (int i = 0; i < 4; ++i) b += EdgeXml(side[i], l.e[i], false);
    if (!b.empty()) x += "<w:pBdr>" + b + "</w:pBdr>";
    if (!l.shade.empty() && l.shade != "auto") x += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + l.shade + "\"/>";
    if (!l.tabs.empty()) {
        std::vector<Tab> t = l.tabs;
        std::sort(t.begin(), t.end(), [](const Tab& a, const Tab& b) { return a.pos < b.pos; });
        static const char* how[8] = {"left", "center", "right", "decimal", "bar", "left", "num", "left"};
        static const char* lead[8] = {"", "dot", "hyphen", "underscore", "heavy", "middleDot", "", ""};
        x += "<w:tabs>";
        for (auto& q : t) x += q.how < 0 ? "<w:tab w:val=\"clear\" w:pos=\"" + N(q.pos) + "\"/>" : std::string("<w:tab w:val=\"") + how[q.how & 7] + "\"" + (*lead[q.how >> 3 & 7] ? std::string(" w:leader=\"") + lead[q.how >> 3 & 7] + "\"" : "") + " w:pos=\"" + N(q.pos) + "\"/>";
        x += "</w:tabs>";
    }
    flag("bidi", l.bidi);
    std::string s;
    if (l.before != kNone) s += " w:before=\"" + N(std::min(31680, l.before)) + "\"";
    if (l.autoB != kNone) s += " w:beforeAutospacing=\"" + N(l.autoB) + "\"";
    if (l.after != kNone) s += " w:after=\"" + N(std::min(31680, l.after)) + "\"";
    if (l.autoA != kNone) s += " w:afterAutospacing=\"" + N(l.autoA) + "\"";
    if (l.line != kNone && l.line) s += " w:line=\"" + N(std::abs(l.line)) + "\" w:lineRule=\"" + (l.rule == 1 ? "auto" : l.line < 0 ? "exact" : "atLeast") + "\"";
    if (!s.empty()) x += "<w:spacing" + s + "/>";
    s.clear();
    if (l.left != kNone) s += " w:left=\"" + N(l.left) + "\"";
    if (l.right != kNone) s += " w:right=\"" + N(l.right) + "\"";
    if (l.first != kNone) s += l.first < 0 ? " w:hanging=\"" + N(-l.first) + "\"" : " w:firstLine=\"" + N(l.first) + "\"";
    if (!s.empty()) x += "<w:ind" + s + "/>";
    flag("contextualSpacing", l.context);
    if (l.jc != kNone) {
        int j = l.jc;
        if (l.phys && l.bidi == 1 && (j == 0 || j == 2)) j = 2 - j;
        x += std::string("<w:jc w:val=\"") + (j == 1 ? "center" : j == 2 ? "right" : j == 3 ? "both" : j == 4 ? "distribute" : "left") + "\"/>";
    }
    if (l.outline != kNone && l.outline <= 9) x += "<w:outlineLvl w:val=\"" + N(l.outline) + "\"/>";
    return x;
}

// ---------------------------------------------------------------- pictures and shapes
std::string Doc::RelId(Part& part, const std::string& type, const std::string& target, bool outside) {
    std::string& id = part.have[type + "\n" + target];
    if (id.empty()) {
        id = "rId" + N(++part.n + 20);
        part.rels += "<Relationship Id=\"" + id + "\" Type=\"" + kRel + type + "\" Target=\"" + Esc(target) + "\"" + (outside ? " TargetMode=\"External\"" : "") + "/>";
    }
    return id;
}
std::string Doc::PicturePart(const Picture& p) {
    std::string& n = picPart_[p.data];
    if (n.empty()) {
        n = "media/image" + N(++pictures_) + "." + p.ext;
        out_.Add("word/" + n, p.data);
        if (types_.find("\"" + p.ext + "\"") == std::string::npos) types_ += "<Default Extension=\"" + p.ext + "\" ContentType=\"" + p.type + "\"/>";
    }
    return n;
}
// at: null inside the line, or x, y in points of the drawing on the page and what they are counted from
std::string Doc::PictureXml(Part& part, const Picture& pic, int64_t cx, int64_t cy, const std::string& alt, const int* at) {
    std::string id = RelId(part, "image", PicturePart(pic), false), n = N(++ids_);
    cx = std::max<int64_t>(1, std::min<int64_t>(cx, 20000000)); cy = std::max<int64_t>(1, std::min<int64_t>(cy, 20000000));
    std::string ext = " cx=\"" + N(cx) + "\" cy=\"" + N(cy) + "\"/>", pr = "<wp:docPr id=\"" + n + "\" name=\"Picture " + n + "\"" + (alt.empty() ? "" : " descr=\"" + Esc(alt) + "\"") + "/>";
    std::string g = "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic><pic:nvPicPr><pic:cNvPr id=\"" + n + "\" name=\"Picture " + n + "\"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed=\"" + id +
        "\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext" + ext + "</a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic>";
    if (!at) return "<w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent" + ext + pr + g + "</wp:inline></w:drawing>";
    static const char* hx[4] = {"margin", "page", "column", "column"};
    static const char* vy[4] = {"margin", "page", "paragraph", "paragraph"};
    return "<w:drawing><wp:anchor distT=\"0\" distB=\"0\" distL=\"114300\" distR=\"114300\" simplePos=\"0\" relativeHeight=\"" + n + "\" behindDoc=\"" + (at[4] ? "1" : "0") + "\" locked=\"0\" layoutInCell=\"1\" allowOverlap=\"1\"><wp:simplePos x=\"0\" y=\"0\"/><wp:positionH relativeFrom=\"" + hx[at[2] & 3] + "\"><wp:posOffset>" + N(at[0] * 635LL) +
        "</wp:posOffset></wp:positionH><wp:positionV relativeFrom=\"" + vy[at[3] & 3] + "\"><wp:posOffset>" + N(at[1] * 635LL) + "</wp:posOffset></wp:positionV><wp:extent" + ext + (at[5] == 3 ? "<wp:wrapNone/>" : at[5] == 1 ? "<wp:wrapTopAndBottom/>" : "<wp:wrapSquare wrapText=\"bothSides\"/>") + pr + g + "</wp:anchor></w:drawing>";
}
std::string Doc::Inline(Part& part, size_t fc) {
    Bytes d(d_);
    if (fc + 68 > d_.size()) return "";
    size_t len = d.U32(fc), head = d.U16(fc + 4);
    int mm = d.I16(fc + 6), w = d.U16(fc + 28), h = d.U16(fc + 30), mx = d.U16(fc + 32), my = d.U16(fc + 34);
    Bytes b = d.Part(fc + head, len > head ? len - head : 0);
    if (mx > 0 && mx < 60000) w = (int)((int64_t)w * mx / 1000);
    if (my > 0 && my < 60000) h = (int)((int64_t)h * my / 1000);
    size_t p = 0;
    if (mm == 0x66) p = 1 + b.U8(0);
    Picture pic;
    std::string alt;
    bool have = false;
    Shape art;
    if (mm == 0x64 || mm == 0x66) {
        ArtRec r;
        for (size_t from = p; NextArt(b, p, r); from = p) {
            if (r.type == 0xF004) {
                Bytes in = b.Part(r.at, r.len);
                size_t q = 0;
                ArtRec k;
                while (NextArt(in, q, k)) if (k.type == 0xF00B) { Props s; s.Read(in.Part(k.at, k.len), k.inst); if (s.Has(897)) alt = s.Text(897); if (s.Has(0xC0)) { art.id = 1; art.type = 136; art.p = s; } }
            } else if (r.type == 0xF007) have = have || ReadBse(b.Part(from, p - from), "", pic);
            else if (r.type >= 0xF018 && r.type <= 0xF117) have = have || ReadBlip(b.Part(from, p - from), pic);
        }
    } else if (mm == 8 && b.size() > 18) {  // a drawing of Windows (WMF) without its head
        pic.ext = "wmf"; pic.type = "image/x-wmf";
        std::string s("\xD7\xCD\xC6\x9A\0\0", 6);
        auto put = [&](int v) { s += (char)v; s += (char)(v >> 8); };
        put(0); put(0); put(std::min(32000, std::max(1, w))); put(std::min(32000, std::max(1, h))); put(1440); put(0); put(0);
        int sum = 0;
        for (int i = 0; i < 20; i += 2) sum ^= (uint8_t)s[i] | (uint8_t)s[i + 1] << 8;
        put(sum);
        pic.data = s + b.Str(0, b.size());
        have = true;
    }
    while (!alt.empty() && !alt.back()) alt.pop_back();
    if (!have && art.id) {                                // WordArt that stands in the line like a letter
        art.w = w ? w : 4320; art.h = h ? h : 720;
        const int at[6] = {0, 0, 2, 2, 0, 1};
        return ShapeXml(part, art, at);
    }
    if (!have || pic.data.empty()) { out_.Lose("some pictures that could not be read"); return ""; }
    if (!w || !h) { w = pic.w ? pic.w * 20 : 2880; h = pic.h ? pic.h * 20 : 2160; }
    return PictureXml(part, pic, w * 635LL, h * 635LL, alt, nullptr);
}
std::string Doc::ShapeXml(Part& part, const Shape& s, const int* at) {
    std::string alt = s.p.Text(897);
    while (!alt.empty() && !alt.back()) alt.pop_back();
    int64_t w = s.w * 635LL, h = s.h * 635LL;
    size_t pib = s.p.Get(0x104);
    if (pib && pib <= blips_.size()) {
        Picture pic;
        if (ReadBse(Bytes(blips_[pib - 1]), w_, pic) && !pic.data.empty()) return PictureXml(part, pic, w, h, alt, at);
        out_.Lose("some pictures that could not be read");
        return "";
    }
    // the words of a text box, WordArt or a plain shape
    std::string words, art = s.p.Text(0xC0);
    while (!art.empty() && !art.back()) art.pop_back();
    size_t t = s.p.Get(0x80) >> 16;
    std::vector<uint32_t>& cps = boxText_[area_];
    if (s.p.Has(0x80) && t && t < cps.size() + 0 && deep_ < 3) {
        ++deep_;
        uint32_t base = start_[area_ ? 7 : 6];
        uint32_t a = base + cps[t - 1], z = base + cps[t];
        if (z > a && CharAt(z - 1) == 13 && z - a > 1) --z;  // the last mark only closes the box
        words = Story(a, z, part);
        --deep_;
    } else if (!art.empty()) words = "<w:p><w:r><w:t xml:space=\"preserve\">" + Esc(art) + "</w:t></w:r></w:p>";
    std::string n = N(++ids_), size = " cx=\"" + N(std::max<int64_t>(1, std::min<int64_t>(w, 20000000))) + "\" cy=\"" + N(std::max<int64_t>(1, std::min<int64_t>(h, 20000000))) + "\"/>";
    auto color = [&](int id, uint32_t def) { uint32_t c = s.p.Get(id, def); return c >> 24 ? std::string("FFFFFF") : ColorOf(c); };
    std::string fill = s.p.Flag(0x1BF, 4, s.type != 20 && s.type != 32) && s.type != 202 + 100000 ? "<a:solidFill><a:srgbClr val=\"" + color(0x181, 0xFFFFFF) + "\"/></a:solidFill>" : "<a:noFill/>";
    std::string line = s.p.Flag(0x1FF, 3, true) ? "<a:ln w=\"" + N(std::min<uint32_t>(s.p.Get(0x1CB, 9525), 20116800)) + "\"><a:solidFill><a:srgbClr val=\"" + (s.p.Get(0x1C0) >> 24 ? "000000" : ColorOf(s.p.Get(0x1C0))) + "\"/></a:solidFill></a:ln>" : "<a:ln><a:noFill/></a:ln>";
    static const char* hx[4] = {"margin", "page", "column", "column"};
    static const char* vy[4] = {"margin", "page", "paragraph", "paragraph"};
    std::string g = "<a:graphic><a:graphicData uri=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\"><wps:wsp><wps:cNvSpPr" + std::string(words.empty() ? "" : " txBox=\"1\"") + "/><wps:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext" + size + "</a:xfrm><a:prstGeom prst=\"" + (s.type == 202 || (s.type >= 24 && s.type <= 175 && !art.empty()) ? "rect" : ShapeName(s.type)) + "\"><a:avLst/></a:prstGeom>" + fill + line + "</wps:spPr>" +
        (words.empty() ? "" : "<wps:txbx><w:txbxContent>" + words + "</w:txbxContent></wps:txbx>") + "<wps:bodyPr/></wps:wsp></a:graphicData></a:graphic>";
    return "<mc:AlternateContent><mc:Choice Requires=\"wps\"><w:drawing><wp:anchor distT=\"0\" distB=\"0\" distL=\"114300\" distR=\"114300\" simplePos=\"0\" relativeHeight=\"" + n + "\" behindDoc=\"" + (at[4] ? "1" : "0") + "\" locked=\"0\" layoutInCell=\"1\" allowOverlap=\"1\"><wp:simplePos x=\"0\" y=\"0\"/><wp:positionH relativeFrom=\"" + hx[at[2] & 3] + "\"><wp:posOffset>" + N(at[0] * 635LL) +
        "</wp:posOffset></wp:positionH><wp:positionV relativeFrom=\"" + vy[at[3] & 3] + "\"><wp:posOffset>" + N(at[1] * 635LL) + "</wp:posOffset></wp:positionV><wp:extent" + size + (at[5] == 3 ? "<wp:wrapNone/>" : at[5] == 1 ? "<wp:wrapTopAndBottom/>" : "<wp:wrapSquare wrapText=\"bothSides\"/>") + "<wp:docPr id=\"" + n + "\" name=\"Shape " + n + "\"" + (alt.empty() ? "" : " descr=\"" + Esc(alt) + "\"") + "/>" + g + "</wp:anchor></w:drawing></mc:Choice></mc:AlternateContent>";
}
std::string Doc::Drawn(Part& part, uint32_t cp) {
    auto i = spa_.find(cp);
    if (i == spa_.end()) return "";
    auto s = shapes_.find(i->second[0]);
    if (s == shapes_.end()) return "";
    const auto& v = i->second;
    const Piece* pc = nullptr;
    (void)pc;
    int fl = flags_[cp];
    int at[6] = {v[1], v[2], fl >> 1 & 3, fl >> 3 & 3, fl >> 14 & 1, fl >> 5 & 15};
    std::string x;
    if (s->second.type != -1) {
        Shape k = s->second;
        k.w = v[3] - v[1]; k.h = v[4] - v[2];
        return ShapeXml(part, k, at);
    }
    // a group: its shapes one by one, each at its place
    auto g = kids.find(s->first);
    if (g == kids.end() || deep_ > 2) return "";
    int64_t x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
    for (auto& k : g->second) { x0 = std::min<int64_t>(x0, k.x); y0 = std::min<int64_t>(y0, k.y); x1 = std::max<int64_t>(x1, (int64_t)k.x + k.w); y1 = std::max<int64_t>(y1, (int64_t)k.y + k.h); }
    double fx = x1 > x0 ? (double)(v[3] - v[1]) / (double)(x1 - x0) : 1, fy = y1 > y0 ? (double)(v[4] - v[2]) / (double)(y1 - y0) : 1;
    if (g->second.size() > 1) out_.Lose("the grouping of drawings (each part of them stays)");
    size_t n = 0;
    for (auto& k : g->second) {
        if (++n > 500) break;
        Shape q = k;
        q.w = (int)std::max(1.0, k.w * fx); q.h = (int)std::max(1.0, k.h * fy);
        int a[6] = {(int)(v[1] + (k.x - x0) * fx), (int)(v[2] + (k.y - y0) * fy), at[2], at[3], at[4], 3};
        std::string one = ShapeXml(part, q, a);
        if (!one.empty()) x += (x.empty() ? "" : "</w:r><w:r>") + one;
    }
    return x;
}

std::string Doc::Form(uint32_t from, uint32_t to, bool& known) const {  // what a check box or a list of a form shows
    for (uint32_t c = from; c < to; ++c) {
        if (CharAt(c) != 1) continue;
        uint32_t u;
        Look l = LookAt(c, u, 0);
        if (l.pic < 0) continue;
        Bytes d(d_), b = d.Part((size_t)l.pic + d.U16((size_t)l.pic + 4), d.U32((size_t)l.pic));
        if (b.U32(0) != 0xFFFFFFFF) continue;
        int bits = b.U16(4), type = bits & 3, res = bits >> 2 & 31;
        if (type != 1 && type != 2) continue;
        size_t p = 10;
        auto skip = [&]() { p += 2 + 2 * (size_t)b.U16(p) + 2; };
        skip();
        int def = b.U16(p);
        p += 2;
        if (res == 25) res = def;
        known = true;
        if (type == 1) return res ? "\xE2\x98\x92" : "\xE2\x98\x90";
        for (int i = 0; i < 5; ++i) skip();
        std::vector<std::string> v = Strings(b.Part(p, b.size()));
        return res < (int)v.size() ? v[res] : "";
    }
    return "";
}

// ---------------------------------------------------------------- the text
std::vector<Doc::P> Doc::Split(uint32_t from, uint32_t to) const {
    std::vector<P> v;
    std::set<uint32_t> sect(sect_.begin(), sect_.end());
    uint32_t a = from;
    Bytes w(w_);
    for (uint32_t cp = from; cp < to;) {
        const Piece* p = PieceOf(cp);
        if (!p) break;
        uint32_t lim = std::min(to, p->end);
        const char* s = w_.data() + p->fc;
        uint32_t c = cp;
        int ch = 0;
        if (p->one) { for (; c < lim; ++c) { ch = (uint8_t)s[c - p->cp]; if (ch == 13 || ch == 7 || ch == 12) break; } }
        else for (; c < lim; ++c) { size_t o = 2 * (size_t)(c - p->cp); ch = (uint8_t)s[o] | (uint8_t)s[o + 1] << 8; if (ch == 13 || ch == 7 || ch == 12) break; }
        if (c >= lim) { cp = lim; if (cp < to) continue; if (a == to) break; c = to - 1; ch = -1; }
        uint32_t fc = PlaceOf(c);
        const Spread* sp = Find(paras_, fc);
        bool isSect = ch == 12 && sect.count(c + 1) && from == 0;
        if (ch == 12 && !isSect && !(sp && sp->to == fc + (p->one ? 1 : 2))) { cp = c + 1; if (cp < to) continue; c = to - 1; }
        P q;
        q.from = a; q.to = c + 1; q.mark = ch;
        q.sect = isSect;
        if (sp && sp->len >= 2) {
            Bytes x(w_, sp->at, sp->len);
            q.l.style = x.U16(0);
            Para(x.Part(2, x.size()), q.l);
        } else q.l.style = 0;
        const Piece* pp = PieceOf(c);
        if (pp && pp->prm & 1) { size_t i = pp->prm >> 1; if (i < prc_.size()) Para(Bytes(prc_[i]), q.l); }
        q.depth = q.l.inTable || q.l.depth ? std::max(1, q.l.depth) : 0;
        q.ttp = q.depth > 1 ? q.l.innerTtp : q.l.ttp;
        if (q.depth == 1 && q.l.ttp) q.ttp = true;
        q.cell = q.depth > 1 ? q.l.cellEnd && !q.ttp : ch == 7 && !q.ttp;
        if (!q.depth && ch == 7) q.depth = 1, q.cell = true;
        v.push_back(std::move(q));
        a = cp = c + 1;
    }
    return v;
}
std::string Doc::Letters(uint32_t from, uint32_t to, Part& part, int pstyle, int& note, int depth) {
    std::string x;
    // fields: where each begins, its middle and its end inside this stretch
    auto close = [&](uint32_t c, uint32_t& mid) {
        int n = 0;
        mid = 0;
        for (uint32_t k = c; k < to; ++k) {
            uint32_t h = CharAt(k);
            if (h == 0x13) ++n;
            else if (h == 0x14) { if (n == 1 && !mid) mid = k; }
            else if (h == 0x15 && --n == 0) return k;
        }
        return to;
    };
    for (uint32_t cp = from; cp < to;) {
        uint32_t until = cp + 1;
        Look l = LookAt(cp, until, pstyle);
        until = std::min(until, to);
        auto nm = marks_.lower_bound(cp);
        if (nm != marks_.end() && nm->first == cp) { for (auto& m : nm->second) x += m; marks_.erase(nm); nm = marks_.lower_bound(cp + 1); }
        if (nm != marks_.end()) until = std::min(until, nm->first);
        std::string pr = RPr(l, false, pstyle), open = "<w:r>" + (pr.empty() ? "" : "<w:rPr>" + pr + "</w:rPr>"), run, text;
        bool code = code_ > 0;
        std::string before, after;
        if (l.del || l.ins) {
            size_t i = l.del ? l.delWho : l.insWho;
            std::string when = When(l.del ? l.delWhen : l.insWhen);
            before = std::string(l.del ? "<w:del" : "<w:ins") + " w:id=\"" + N(5000 + ++changes_) + "\" w:author=\"" + Esc(i < authors_.size() && !authors_[i].empty() ? authors_[i] : "Unknown") + "\"" + (when.empty() ? "" : " w:date=\"" + when + "\"") + ">";
            after = l.del ? "</w:del>" : "</w:ins>";
        }
        auto flush = [&]() {
            if (text.empty()) return;
            const char* t = code ? (l.del ? "w:delInstrText" : "w:instrText") : l.del ? "w:delText" : "w:t";
            run += std::string("<") + t + " xml:space=\"preserve\">" + Esc(text) + "</" + t + ">";
            text.clear();
        };
        auto done = [&]() { flush(); if (!run.empty()) x += before + open + run + "</w:r>" + after; run.clear(); };
        const Piece* p = PieceOf(cp);
        if (!p) break;
        for (; cp < until; ++cp) {
            uint32_t c = CharAt(cp);
            if (c >= 0x20 && !l.spec && !l.sym) {
                if (p->one) { if (c < 0x80) text += (char)c; else text += FromCode(std::string(1, (char)c), 1252); }
                else if (c >= 0xD800 && c < 0xDC00) { uint32_t d = CharAt(cp + 1); if (d >= 0xDC00 && d < 0xE000) { Utf8(text, 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00)); ++cp; } else Utf8(text, 0xFFFD); }
                else Utf8(text, c);
                continue;
            }
            if (l.sym && c == 0x28) { uint32_t u = l.symFont < (int)fonts_.size() ? SignOf(fonts_[l.symFont], l.symChar) : 0; if (u) { Utf8(text, u); continue; } flush(); char h[8]; snprintf(h, sizeof(h), "%04X", (unsigned)(l.symChar & 0xFFFF)); run += "<w:sym w:font=\"" + (l.symFont < (int)fonts_.size() ? Esc(fonts_[l.symFont]) : std::string("Symbol")) + "\" w:char=\"" + h + "\"/>"; continue; }
            switch (c) {
            case 0x09: flush(); if (code) text += ' '; else run += "<w:tab/>"; break;
            case 0x0B: flush(); run += "<w:br/>"; break;
            case 0x0C: flush(); run += "<w:br w:type=\"page\"/>"; break;
            case 0x0E: flush(); run += "<w:br w:type=\"column\"/>"; break;
            case 0x1E: flush(); run += "<w:noBreakHyphen/>"; break;
            case 0x1F: flush(); run += "<w:softHyphen/>"; break;
            case 0x01: if (l.spec && !l.data && l.pic >= 0 && !code) { done(); std::string g = Inline(part, (size_t)l.pic); if (!g.empty()) x += before + open + g + "</w:r>" + after; if (l.ole || l.obj) out_.Lose("the inside of embedded objects, such as equations and sheets (their pictures stay)"); } break;
            case 0x08: if (l.spec) { done(); std::string g = Drawn(part, cp); if (!g.empty()) x += before + open + g + "</w:r>" + after; } break;
            case 0x02: {
                flush();
                auto f = foot_.find(cp), e = end_.find(cp);
                if (f != foot_.end()) run += "<w:footnoteReference w:id=\"" + N(f->second + 1) + "\"/>";
                else if (e != end_.end()) run += "<w:endnoteReference w:id=\"" + N(e->second + 1) + "\"/>";
                else if (note == 1) { run += "<w:footnoteRef/>"; note = 0; }
                else if (note == 2) { run += "<w:endnoteRef/>"; note = 0; }
                break;
            }
            case 0x05: { flush(); auto f = notes_.find(cp); if (f != notes_.end()) { done(); x += "<w:r>" + std::string("<w:commentReference w:id=\"") + N(f->second) + "\"/></w:r>"; } break; }
            case 0x13: {
                uint32_t mid, end = close(cp, mid);
                std::string how;
                for (uint32_t k = cp + 1; k < end && k != mid && how.size() < 4000; ++k) { uint32_t h = CharAt(k); if (h >= 0x20) { const Piece* q = PieceOf(k); if (q && q->one && h >= 0x80) how += FromCode(std::string(1, (char)h), 1252); else Utf8(how, h); } }
                size_t s = how.find_first_not_of(' ');
                if (!code && depth < 8 && mid && end < to && s != std::string::npos && how.compare(s, 9, "HYPERLINK") == 0) {
                    std::string url, anchor;
                    bool local = false;
                    for (size_t q = s + 9; q < how.size();) {
                        if (how[q] == '"') { size_t e = how.find('"', q + 1); if (e == std::string::npos) e = how.size(); (local ? anchor : url) = how.substr(q + 1, e - q - 1); local = false; q = e + 1; }
                        else if (how[q] == '\\' && q + 1 < how.size()) { char c2 = how[q + 1]; q += 2; if (c2 == 'l') local = true; else if (c2 == 'o' || c2 == 't') { size_t a = how.find('"', q); if (a == std::string::npos) break; size_t e = how.find('"', a + 1); q = e == std::string::npos ? how.size() : e + 1; } }
                        else ++q;
                    }
                    if (!url.empty() || !anchor.empty()) {
                        done();
                        std::string at;
                        if (!url.empty()) { std::string t; for (char c2 : url) { if (c2 == ' ') t += "%20"; else if (c2 == '\\' && url.find("://") == std::string::npos) t += url.compare(0, 7, "mailto:") ? '/' : '\\'; else if (c2 != '\r' && c2 != '\n') t += c2; } at += " r:id=\"" + RelId(part, "hyperlink", t, true) + "\""; }
                        if (!anchor.empty()) at += " w:anchor=\"" + Esc(anchor) + "\"";
                        int keep = code_;
                        code_ = 0;
                        std::string in = Letters(mid + 1, end, part, pstyle, note, depth + 1);
                        code_ = keep;
                        // marks inside the code of the field stand before the link
                        for (auto m = marks_.lower_bound(cp); m != marks_.end() && m->first <= mid;) { for (auto& t : m->second) x += t; m = marks_.erase(m); }
                        x += "<w:hyperlink" + at + " w:history=\"1\">" + in + "</w:hyperlink>";
                        cp = end + 1;
                        goto next;
                    }
                }
                if (!code && !mid && end < to && s != std::string::npos) {  // fields that show something without a result
                    std::string shown;
                    bool known = false;
                    if (how.compare(s, 11, "MACROBUTTON") == 0 || how.compare(s, 10, "GOTOBUTTON") == 0) {
                        size_t a = how.find_first_not_of(' ', how.find(' ', s)), e = a == std::string::npos ? a : how.find(' ', a);
                        if (e != std::string::npos) shown = how.substr(e + 1);
                        known = true;
                    } else if (how.compare(s, 4, "FORM") == 0) { shown = Form(cp, end, known); if (known) out_.Lose("form fields (what stands in them stays as text)"); }
                    if (known) { text += shown; flush(); done(); cp = end + 1; goto next; }
                }
                if (end == to && !code && !mid) { flush(); break; }
                flush();
                fields_.push_back(0);
                run += "<w:fldChar w:fldCharType=\"begin\"/>";
                done();
                ++code_;
                code = true;
                if (how.find("EMBED") != std::string::npos) out_.Lose("the inside of embedded objects, such as equations and sheets (their pictures stay)");
                break;
            }
            case 0x14: if (!fields_.empty() && !fields_.back()) { flush(); fields_.back() = 1; code_ = std::max(0, code_ - 1); run += "<w:fldChar w:fldCharType=\"separate\"/>"; done(); code = code_ > 0; } break;
            case 0x15: if (!fields_.empty()) { flush(); if (!fields_.back()) code_ = std::max(0, code_ - 1); fields_.pop_back(); run += "<w:fldChar w:fldCharType=\"end\"/>"; done(); code = code_ > 0; } break;
            case 0x0D: case 0x07: flush(); if (cp + 1 < to) run += "<w:br/>"; break;
            default: if (c >= 0x20 && !l.sym && !(l.spec && c == 0x28)) { if (p->one) text += FromCode(std::string(1, (char)c), 1252); else Utf8(text, c); }
            }
        }
        done();
    next:;
    }
    return x;
}
std::string Doc::ParaXml(const P& p, Part& part, int& note) {
    uint32_t end = p.to - (p.mark == 13 || p.mark == 7 || (p.mark == 12) ? 1 : 0);
    std::string pp = PPr(p.l, false), in = Letters(p.from, end, part, p.l.style, note);
    for (auto m = marks_.lower_bound(end); m != marks_.end() && m->first < p.to;) { for (auto& t : m->second) in += t; m = marks_.erase(m); }
    uint32_t u;
    Look l = LookAt(p.to - 1, u, p.l.style);
    std::string mark = p.mark == 13 || p.mark == 7 ? RPr(l, false, p.l.style) : "";
    l.style = kNone;
    if (!mark.empty()) pp += "<w:rPr>" + mark + "</w:rPr>";
    if (p.mark == 12 && !p.sect) in += "<w:r><w:br w:type=\"page\"/></w:r>";
    if (p.sect) for (size_t i = 0; i + 1 < sect_.size(); ++i) if (sect_[i] == p.to) { pp += Sect(i); break; }
    return "<w:p>" + (pp.empty() ? "" : "<w:pPr>" + pp + "</w:pPr>") + in + "</w:p>";
}
std::string Doc::Block(std::vector<P>& p, size_t a, size_t b, int depth, Part& part, int& note) {
    std::string x;
    bool last = true;                                      // the last thing was a table, or nothing
    for (size_t i = a; i < b;) {
        if (p[i].depth > depth && depth < 20) {
            size_t e = i;
            while (e < b && p[e].depth > depth) ++e;
            x += TableXml(p, i, e, depth + 1, part, note);
            last = true;
            i = e;
            continue;
        }
        if (p[i].depth == depth && p[i].ttp) { ++i; continue; }
        x += ParaXml(p[i], part, note);
        last = false;
        ++i;
    }
    if (last) x += "<w:p/>";
    return x;
}
std::string Doc::TableXml(std::vector<P>& p, size_t a, size_t b, int depth, Part& part, int& note) {
    struct R { std::vector<std::pair<size_t, size_t>> c; RowLook l; };
    std::vector<R> rows;
    R r;
    size_t from = a;
    for (size_t i = a; i < b; ++i) {
        if (p[i].depth != depth) continue;
        if (p[i].ttp) {
            if (from < i) r.c.push_back({from, i});
            r.l = p[i].l.row;
            if (!r.c.empty()) rows.push_back(std::move(r));
            r = R();
            from = i + 1;
        } else if (p[i].cell) { r.c.push_back({from, i + 1}); from = i + 1; }
    }
    if (from < b) r.c.push_back({from, b});
    if (!r.c.empty()) { if (!rows.empty()) r.l = rows.back().l; rows.push_back(std::move(r)); }
    if (rows.empty()) return "";
    // the edges of all rows make the columns; edges very near each other are one
    std::vector<int> all;
    for (auto& q : rows) {
        size_t n = q.c.size();
        if (q.l.x.size() < n + 1 || q.l.c.size() < n) { q.l.x.clear(); for (size_t i = 0; i <= n; ++i) q.l.x.push_back((int)(9000 * i / n)); q.l.c.resize(n); }
        q.l.x.resize(q.l.c.size() + 1);
        for (size_t i = 1; i < q.l.x.size(); ++i) q.l.x[i] = std::max(q.l.x[i], q.l.x[i - 1]);
        for (int v : q.l.x) all.push_back(v);
    }
    std::sort(all.begin(), all.end());
    std::vector<int> edge;
    for (int v : all) if (edge.empty() || v - edge.back() > 20) edge.push_back(v);
    if (edge.size() < 2) edge.push_back(edge[0] + 100);
    auto col = [&](int v) { size_t i = std::lower_bound(edge.begin(), edge.end(), v - 20) - edge.begin(); if (i + 1 < edge.size() && std::abs(edge[i + 1] - v) < std::abs(edge[i] - v)) ++i; return (int)std::min(i, edge.size() - 1); };
    const RowLook& f = rows[0].l;
    std::string x = "<w:tbl><w:tblPr>";
    if (f.bidi) x += "<w:bidiVisual/>";
    x += "<w:tblW w:w=\"0\" w:type=\"auto\"/>";
    if (f.jc == 1 || f.jc == 2) x += std::string("<w:jc w:val=\"") + (f.jc == 1 ? "center" : "right") + "\"/>";
    if (!f.jc && edge[0]) x += "<w:tblInd w:w=\"" + N(edge[0]) + "\" w:type=\"dxa\"/>";
    std::string e;
    static const char* side[6] = {"top", "left", "bottom", "right", "insideH", "insideV"};
    for (int i = 0; i < 6; ++i) e += EdgeXml(side[i], f.t[i], true);
    if (!e.empty()) x += "<w:tblBorders>" + e + "</w:tblBorders>";
    x += "<w:tblLayout w:type=\"fixed\"/></w:tblPr><w:tblGrid>";
    for (size_t i = 0; i + 1 < edge.size(); ++i) x += "<w:gridCol w:w=\"" + N(std::max(1, edge[i + 1] - edge[i])) + "\"/>";
    x += "</w:tblGrid>";
    for (auto& q : rows) {
        x += "<w:tr>";
        std::string t;
        int at = col(q.l.x[0]);
        if (at > 0) t += "<w:gridBefore w:val=\"" + N(at) + "\"/>";
        std::string cells;
        for (size_t i = 0; i < q.c.size() && i < q.l.c.size(); ++i) {
            const Cell& c = q.l.c[i];
            size_t j = i + 1;
            while (c.merge == 1 && j < q.c.size() && j < q.l.c.size() && q.l.c[j].merge == 2) ++j;
            int to = std::max(at + 1, col(q.l.x[j]));
            std::string tc = "<w:tcW w:w=\"" + N(std::max(0, q.l.x[j] - q.l.x[i])) + "\" w:type=\"dxa\"/>";
            if (to - at > 1) tc += "<w:gridSpan w:val=\"" + N(to - at) + "\"/>";
            if (c.vert) tc += c.vert == 3 || c.vert == 2 ? "<w:vMerge w:val=\"restart\"/>" : "<w:vMerge/>";
            std::string b4;
            for (int k = 0; k < 4; ++k) b4 += EdgeXml(side[k], k == 3 ? q.l.c[j - 1].e[k] : c.e[k], true);
            if (!b4.empty()) tc += "<w:tcBorders>" + b4 + "</w:tcBorders>";
            if (!c.shade.empty()) tc += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + c.shade + "\"/>";
            if (c.flow == 1 || c.flow == 5) tc += "<w:textDirection w:val=\"tbRl\"/>";
            if (c.flow == 3) tc += "<w:textDirection w:val=\"btLr\"/>";
            if (c.align == 1 || c.align == 2) tc += std::string("<w:vAlign w:val=\"") + (c.align == 1 ? "center" : "bottom") + "\"/>";
            std::string in;
            for (size_t k = i; k < j; ++k) {
                bool empty = k > i && q.c[k].second == q.c[k].first + 1 && p[q.c[k].first].to - p[q.c[k].first].from <= 1;
                if (!empty) in += Block(p, q.c[k].first, q.c[k].second, depth, part, note);
            }
            if (in.empty()) in = "<w:p/>";
            cells += "<w:tc><w:tcPr>" + tc + "</w:tcPr>" + in + "</w:tc>";
            at = to;
            i = j - 1;
        }
        for (size_t i = q.l.c.size(); i < q.c.size(); ++i) cells += "<w:tc><w:tcPr><w:tcW w:w=\"0\" w:type=\"auto\"/></w:tcPr>" + Block(p, q.c[i].first, q.c[i].second, depth, part, note) + "</w:tc>";
        if (at + 1 < (int)edge.size()) t += "<w:gridAfter w:val=\"" + N((int)edge.size() - 1 - at) + "\"/>";
        if (q.l.whole) t += "<w:cantSplit/>";
        if (q.l.height) t += "<w:trHeight w:val=\"" + N(std::abs(q.l.height)) + "\"" + (q.l.height < 0 ? " w:hRule=\"exact\"" : " w:hRule=\"atLeast\"") + "/>";
        if (q.l.head) t += "<w:tblHeader/>";
        x += (t.empty() ? "" : "<w:trPr>" + t + "</w:trPr>") + cells + "</w:tr>";
    }
    return x + "</w:tbl>";
}
std::string Doc::Story(uint32_t from, uint32_t to, Part& part, int note) {
    auto keepF = fields_;
    int keep = code_;
    fields_.clear();
    code_ = 0;
    std::vector<P> p = Split(from, to);
    std::string x = Block(p, 0, p.size(), 0, part, note);
    fields_ = keepF;
    code_ = keep;
    return x;
}
std::string Doc::Sect(size_t i) {
    int kind = 2, title = 0, cols = 1, gap = 720, line = 0, land = 1, w = 12240, h = 15840, l = 1800, r = 1800, t = 1440, b = 1440, ht = 720, hb = 720, gut = 0, nfc = 0, again = 0, start = 1, bidi = 0;
    if (i < sepx_.size()) Each(Bytes(sepx_[i]), [&](int op, const Bytes& v) {
        int x = v.U8(0);
        switch (op) {
        case 0x3009: kind = x; break;
        case 0x300A: title = x; break;
        case 0x500B: cols = v.U16(0) + 1; break;
        case 0x900C: gap = v.U16(0); break;
        case 0x3019: line = x; break;
        case 0x301D: land = x; break;
        case 0xB01F: w = v.U16(0); break;
        case 0xB020: h = v.U16(0); break;
        case 0xB021: l = v.U16(0); break;
        case 0xB022: r = v.U16(0); break;
        case 0x9023: t = v.I16(0); break;
        case 0x9024: b = v.I16(0); break;
        case 0xB017: ht = v.U16(0); break;
        case 0xB018: hb = v.U16(0); break;
        case 0xB025: gut = v.U16(0); break;
        case 0x300E: nfc = x; break;
        case 0x3011: again = x; break;
        case 0x501C: start = v.U16(0); break;
        case 0x7044: start = (int)v.U32(0); break;
        case 0x3228: bidi = x; break;
        }
    });
    std::string x = "<w:sectPr>";
    if (i < heads_.size()) {
        static const char* type[6] = {"even", "default", "even", "default", "first", "first"};
        static const int order[6] = {0, 1, 4, 2, 3, 5};
        for (int k : order) if (!heads_[i][k].empty()) x += std::string("<w:") + (k == 0 || k == 1 || k == 4 ? "header" : "footer") + "Reference w:type=\"" + type[k] + "\" r:id=\"" + heads_[i][k] + "\"/>";
    }
    static const char* kinds[5] = {"continuous", "nextColumn", "nextPage", "evenPage", "oddPage"};
    x += std::string("<w:type w:val=\"") + kinds[kind >= 0 && kind < 5 ? kind : 2] + "\"/><w:pgSz w:w=\"" + N(std::max(144, std::min(31680, w))) + "\" w:h=\"" + N(std::max(144, std::min(31680, h))) + "\"" + (land == 2 ? " w:orient=\"landscape\"" : "") + "/><w:pgMar w:top=\"" + N(t) + "\" w:right=\"" + N(r) + "\" w:bottom=\"" + N(b) + "\" w:left=\"" + N(l) + "\" w:header=\"" + N(ht) + "\" w:footer=\"" + N(hb) + "\" w:gutter=\"" + N(gut) + "\"/>";
    if (nfc || again) x += "<w:pgNumType" + (nfc ? std::string(" w:fmt=\"") + NumberKind(nfc) + "\"" : "") + (again ? " w:start=\"" + N(std::max(0, start)) + "\"" : "") + "/>";
    x += "<w:cols" + (cols > 1 ? " w:num=\"" + N(std::min(45, cols)) + "\"" : std::string()) + (line ? " w:sep=\"1\"" : "") + " w:space=\"" + N(std::min(31680, gap)) + "\"/>";
    if (title) x += "<w:titlePg/>";
    if (bidi) x += "<w:bidi/>";
    return x + "</w:sectPr>";
}
void Doc::Save(Part& part, const std::string& root, const std::string& xml, const std::string& type, const std::string& relType) {
    out_.Add("word/" + part.name, std::string(kHead) + "<w:" + root + kSpaces + ">" + xml + "</w:" + root + ">");
    if (!part.rels.empty()) out_.Add("word/_rels/" + part.name + ".rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + part.rels + "</Relationships>");
    types_ += "<Override PartName=\"/word/" + part.name + "\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml." + type + "+xml\"/>";
    if (!relType.empty()) RelId(body_, relType, part.name, false);
}

// ---------------------------------------------------------------- the whole
static void PackHead(Result& out, const std::string& types, const std::string& docRels, const std::string& core) {
    std::vector<std::string> def, over;
    std::string d, o;
    for (size_t p = 0; p < types.size();) { size_t e = types.find("/>", p); if (e == std::string::npos) break; e += 2; (types.compare(p, 8, "<Default") == 0 ? d : o) += types.substr(p, e - p); p = e; }
    out.Add("[Content_Types].xml", std::string(kHead) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>" + d + o + (core.empty() ? "" : "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>") + "</Types>");
    out.Add("_rels/.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + kRel + "officeDocument\" Target=\"word/document.xml\"/>" + (core.empty() ? "" : "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>") + "</Relationships>");
    out.Add("word/_rels/document.xml.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + docRels + "</Relationships>");
    if (!core.empty()) out.Add("docProps/core.xml", core);
}
}  // namespace

std::string CoreOf(const Store& f) {  // title and writer of any old file
    std::string s;
    if (!f.Read("\5SummaryInformation", s)) return "";
    Bytes b(s);
    size_t at = b.U32(44);
    int n = b.U32(at + 4) < 100 ? (int)b.U32(at + 4) : 0, cp = 1252;
    std::map<int, std::string> v;
    for (int pass = 0; pass < 2; ++pass) for (int i = 0; i < n; ++i) {
        int id = b.I32(at + 8 + 8 * i);
        size_t p = at + b.U32(at + 12 + 8 * i);
        if (id == 1 && !pass) cp = b.U16(p + 4);
        if (pass && (id == 2 || id == 3 || id == 4 || id == 5) && b.U32(p) == 30) {
            std::string t = b.Str(p + 8, std::min<uint32_t>(b.U32(p + 4), 2000));
            if (cp == 1200) t = From16(Bytes(t), 0, t.size() / 2); else { size_t z = t.find('\0'); if (z != std::string::npos) t.resize(z); t = FromCode(t, cp); }
            size_t z = t.find('\0');
            if (z != std::string::npos) t.resize(z);
            v[id] = t;
        }
    }
    std::string x;
    if (!v[2].empty()) x += "<dc:title>" + Esc(v[2]) + "</dc:title>";
    if (!v[3].empty()) x += "<dc:subject>" + Esc(v[3]) + "</dc:subject>";
    if (!v[4].empty()) x += "<dc:creator>" + Esc(v[4]) + "</dc:creator>";
    if (!v[5].empty()) x += "<cp:keywords>" + Esc(v[5]) + "</cp:keywords>";
    if (x.empty()) return "";
    return "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\">" + x + "</cp:coreProperties>";
}
namespace {
bool Doc::OldText() {  // Word 6 and 95: only the words
    Bytes b(w_);
    uint32_t from = b.U32(0x18), n = b.U32(0x34);
    if (b.U16(0x0A) & 0x100) { out_.password = true; out_.error = "It is locked with a password in a way of very old Word versions, which cannot be opened here."; return false; }
    std::string text;
    int lang = b.U16(6) & 1023, cp = lang == 0x19 || lang == 0x22 || lang == 0x23 || lang == 0x02 ? 1251 : 1252;  // Russian, Ukrainian, Belarusian, Bulgarian
    uint32_t clx = b.U32(0x160), len = b.U32(0x164);
    Bytes c = b.Part(clx, len);
    size_t p = 0;
    while (p < c.size() && c.U8(p) == 1) p += 3 + c.U16(p + 1);
    if (len && c.U8(p) == 2) {
        Bytes t = c.Part(p + 5, c.U32(p + 1));
        size_t k = t.size() >= 4 ? (t.size() - 4) / 12 : 0;
        for (size_t i = 0; i < k && text.size() < n; ++i) { uint32_t a = t.U32(4 * i), z = t.U32(4 * i + 4); if (z > a) text += b.Str(t.U32(4 * (k + 1) + 8 * i + 2), z - a); }
        if (text.size() > n) text.resize(n);
    } else text = b.Str(from, n);
    if (text.empty()) { out_.error = "No text could be found in it. It may be damaged."; return false; }
    size_t high = 0, low = 0;
    for (unsigned char ch : text) { high += ch >= 0xC0; low += (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'); }
    Bytes ff = b.Part(b.U32(0xD0), b.U32(0xD4));
    for (size_t q = 2; q + 6 < ff.size() && high > low / 2; q += ff.U8(q) + 1) if (ff.U8(q + 4) == 204) cp = 1251;  // a Cyrillic font
    std::string x, line;
    int code = 0;
    auto put = [&]() { std::string t = Esc(FromCode(line, cp)), r; for (size_t i = 0, k; i <= t.size(); i = k + 1) { k = t.find('\t', i); if (k == std::string::npos) k = t.size(); if (k > i) r += "<w:t xml:space=\"preserve\">" + t.substr(i, k - i) + "</w:t>"; if (k < t.size()) r += "<w:tab/>"; } x += "<w:p>" + (r.empty() ? "" : "<w:r>" + r + "</w:r>") + "</w:p>"; line.clear(); };
    for (unsigned char ch : text) {
        if (ch == 0x13) ++code; else if (ch == 0x14 || ch == 0x15) { if (code) --code; if (ch == 0x15) code = 0; }
        else if (code) continue;
        else if (ch == 13 || ch == 12) put();
        else if (ch == 7) line += '\t';
        else if (ch == 11) line += ' ';
        else if (ch == 9 || ch >= 0x20) line += (char)ch;
    }
    if (!line.empty()) put();
    out_.Lose("the look of the text, tables, pictures and notes: it was made by Word 6 or Word 95, of which only the words are read (the cells of a table stand side by side)");
    out_.Add("word/document.xml", std::string(kHead) + "<w:document" + kSpaces + "><w:body>" + x + "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1440\" w:right=\"1440\" w:bottom=\"1440\" w:left=\"1440\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr></w:body></w:document>");
    PackHead(out_, "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>", "", CoreOf(file_));
    return true;
}
bool Doc::Go(const std::string& password) {
    if (!file_.Read("WordDocument", w_)) { out_.error = "It is not a Word document, or it is damaged."; return false; }
    Bytes b(w_);
    int magic = b.U16(0), ver = b.U16(2);
    if (magic != 0xA5EC && magic != 0xA5DC) { out_.error = "It is not a Word document that can be read here."; return false; }
    if (ver < 0xC1 - 0 && ver <= 0x69) return OldText();
    file_.Read(b.U16(0x0A) & 0x200 ? "1Table" : "0Table", t_);
    file_.Read("Data", d_);
    if (t_.empty()) { out_.error = "A part of it is missing. It may be damaged."; return false; }
    if (!Unlock(password)) return false;
    static const int at[8] = {0x4C, 0x50, 0x54, 0x58, 0x5C, 0x60, 0x64, 0x68};
    for (int i = 0; i < 8; ++i) { ccp_[i] = std::max(0, Bytes(w_).I32(at[i])); start_[i + 1] = start_[i] + (uint32_t)ccp_[i]; }
    if (!Pieces()) { out_.error = "Its text could not be found. It may be damaged."; return false; }
    Runs(12, letters_);
    Runs(13, paras_);
    Fonts();
    Styles();
    Lists();
    Marks();
    Drawings();
    for (int a = 0; a < 2; ++a) { Bytes s = Table(a ? 41 : 40); if (s.size() >= 4) { size_t n = (s.size() - 4) / 30; for (size_t i = 0; i < n; ++i) flags_[s.U32(4 * i) + (a ? start_[2] : 0)] = s.U16(4 * (n + 1) + 26 * i + 20); } }
    // sections and what stands above and below their pages
    Bytes sd = Table(6), w(w_);
    if (sd.size() >= 4) {
        size_t n = (sd.size() - 4) / 16;
        for (size_t i = 0; i < n; ++i) {
            sect_.push_back(sd.U32(4 * (i + 1)));
            uint32_t fc = sd.U32(4 * (n + 1) + 12 * i + 2);
            sepx_.push_back(fc == 0xFFFFFFFF ? std::string() : w.Str(fc + 2, w.U16(fc)));
        }
    }
    if (sect_.empty()) { sect_.push_back((uint32_t)ccp_[0]); sepx_.push_back(""); }
    body_.name = "document.xml";
    RelId(body_, "styles", "styles.xml", false);
    Bytes hd = Table(11);
    int made = 0;
    bool even = Table(31).U8(0) & 1;
    if (ccp_[2] && hd.size() >= 4) {
        area_ = 1;
        size_t n = hd.size() / 4;
        for (size_t i = 0; i < sect_.size() && 6 + 6 * i < n; ++i) {
            heads_.emplace_back();
            for (size_t k = 0; k < 6 && 6 + 6 * i + k + 1 < n; ++k) {
                uint32_t a = start_[2] + hd.U32(4 * (6 + 6 * i + k)), z = start_[2] + hd.U32(4 * (7 + 6 * i + k));
                if (z <= a + 1 || z > start_[3] + 1) continue;
                Part part;
                bool foot = k == 2 || k == 3 || k == 5;
                part.name = std::string(foot ? "footer" : "header") + N(++made) + ".xml";
                std::string x = Story(a, z - 1, part);
                Save(part, foot ? "ftr" : "hdr", x, foot ? "footer" : "header", "");
                heads_[i][k] = RelId(body_, foot ? "footer" : "header", part.name, false);
            }
        }
        area_ = 0;
    }
    std::string body = Story(0, std::min<uint32_t>(start_[1], pieces_.back().end), body_);
    body += Sect(sect_.size() - 1);
    // notes and comments
    auto notes = [&](int which, uint32_t base, uint32_t len, Part& part, const char* one, int kind, size_t count, auto open) {
        Bytes t = Table(which);
        size_t n = t.size() / 4;
        std::string x;
        for (size_t i = 0; i < count && i + 1 < n; ++i) {
            uint32_t a = base + t.U32(4 * i), z = base + t.U32(4 * i + 4);
            if (z < a || z > base + len) z = std::max(a, base + len);
            x += open(i) + (z > a ? Story(a, z, part, kind) : std::string("<w:p/>")) + "</w:" + one + ">";
        }
        return x;
    };
    auto special = [](const char* n) { return std::string("<w:") + n + " w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:" + n + "><w:" + n + " w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:" + n + ">"; };
    std::string settings;
    if (!foot_.empty()) {
        ftnPart_.name = "footnotes.xml";
        std::string x = notes(3, start_[1], ccp_[1], ftnPart_, "footnote", 1, foot_.size(), [](size_t i) { return "<w:footnote w:id=\"" + N(i + 1) + "\">"; });
        Save(ftnPart_, "footnotes", special("footnote") + x, "footnotes", "footnotes");
        settings += "<w:footnotePr><w:footnote w:id=\"-1\"/><w:footnote w:id=\"0\"/></w:footnotePr>";
    }
    if (!end_.empty()) {
        endPart_.name = "endnotes.xml";
        std::string x = notes(47, start_[5], ccp_[5], endPart_, "endnote", 2, end_.size(), [](size_t i) { return "<w:endnote w:id=\"" + N(i + 1) + "\">"; });
        Save(endPart_, "endnotes", special("endnote") + x, "endnotes", "endnotes");
        settings += "<w:endnotePr><w:endnote w:id=\"-1\"/><w:endnote w:id=\"0\"/></w:endnotePr>";
    }
    if (!notes_.empty()) {
        cmtPart_.name = "comments.xml";
        Bytes r = Table(4);
        size_t n = (r.size() - 4) / 34;
        std::string x = notes(5, start_[4], ccp_[4], cmtPart_, "comment", 0, notes_.size(), [&](size_t i) {
            size_t q = 4 * (n + 1) + 30 * i, o = r.U16(q + 20);
            std::string in = From16(r, q + 2, std::min<int>(9, r.U16(q)));
            return "<w:comment w:id=\"" + N(i) + "\" w:author=\"" + Esc(o < owners_.size() ? owners_[o] : in) + "\" w:initials=\"" + Esc(in) + "\">";
        });
        Save(cmtPart_, "comments", x, "comments", "comments");
    }
    // styles
    auto font = [&](int i) { return i >= 0 && i < (int)fonts_.size() && !fonts_[i].empty() ? Esc(fonts_[i]) : std::string("Times New Roman"); };
    std::string st = "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"" + font(ftc_[0]) + "\" w:eastAsia=\"" + font(ftc_[1]) + "\" w:hAnsi=\"" + font(ftc_[2]) + "\" w:cs=\"Times New Roman\"/></w:rPr></w:rPrDefault><w:pPrDefault/></w:docDefaults>";
    bool para = false, table = false;
    for (size_t i = 0; i < styles_.size(); ++i) {
        const Style& s = styles_[i];
        if (s.id.empty() || (s.kind != 1 && s.kind != 2)) continue;
        if (s.kind == 1 && i == 0) para = true;
        st += std::string("<w:style w:type=\"") + (s.kind == 1 ? "paragraph" : "character") + "\"" + (i == 0 || s.sti == 65 ? " w:default=\"1\"" : "") + (s.sti >= 0xFFE ? " w:customStyle=\"1\"" : "") + " w:styleId=\"" + s.id + "\"><w:name w:val=\"" + Esc(s.name) + "\"/>";
        if (s.base < (int)styles_.size() && s.base != (int)i && !StyleId(s.base).empty() && styles_[s.base].kind == s.kind) st += "<w:basedOn w:val=\"" + StyleId(s.base) + "\"/>";
        if (s.kind == 1 && s.next < (int)styles_.size() && s.next != (int)i && !StyleId(s.next).empty()) st += "<w:next w:val=\"" + StyleId(s.next) + "\"/>";
        if (s.sti <= 9 || s.sti == 62) st += "<w:qFormat/>";
        PLook pl = s.p;
        if (pl.lfo != kNone && pl.lvl == kNone && s.sti >= 1 && s.sti <= 9) pl.lvl = s.sti - 1;
        std::string p = s.kind == 1 ? PPr(pl, true) : "", c = RPr(s.c, true, (int)i);
        if (s.kind == 1 && s.sti >= 1 && s.sti <= 9 && p.find("<w:outlineLvl") == std::string::npos) p += "<w:outlineLvl w:val=\"" + N(s.sti - 1) + "\"/>";
        if (!p.empty()) st += "<w:pPr>" + p + "</w:pPr>";
        if (!c.empty()) st += "<w:rPr>" + c + "</w:rPr>";
        st += "</w:style>";
    }
    if (!para) st += "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal0\"><w:name w:val=\"Normal\"/></w:style>";
    (void)table;
    st += "<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal0\"><w:name w:val=\"Normal Table\"/><w:tblPr><w:tblInd w:w=\"0\" w:type=\"dxa\"/><w:tblCellMar><w:top w:w=\"0\" w:type=\"dxa\"/><w:left w:w=\"108\" w:type=\"dxa\"/><w:bottom w:w=\"0\" w:type=\"dxa\"/><w:right w:w=\"108\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr></w:style>";
    out_.Add("word/styles.xml", std::string(kHead) + "<w:styles" + kSpaces + ">" + st + "</w:styles>");
    types_ += "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>";
    // lists
    if (!overs_.empty()) {
        auto level = [&](const Level& l, int i, int start) {
            PLook p;
            Para(Bytes(l.px), p);
            Look c;
            Letter(Bytes(l.cx), c);
            std::string pp = PPr(p, true), cp = RPr(c, true, -1);
            return "<w:lvl w:ilvl=\"" + N(i) + "\"><w:start w:val=\"" + N(std::max(0, start >= 0 ? start : l.start)) + "\"/><w:numFmt w:val=\"" + NumberKind(l.nfc) + "\"/>" + (l.follow == 1 ? "<w:suff w:val=\"space\"/>" : l.follow == 2 ? "<w:suff w:val=\"nothing\"/>" : "") + "<w:lvlText w:val=\"" + Esc(l.text) + "\"/><w:lvlJc w:val=\"" + (l.jc == 1 ? "center" : l.jc == 2 ? "right" : "left") + "\"/>" + (pp.empty() ? "" : "<w:pPr>" + pp + "</w:pPr>") + (cp.empty() ? "" : "<w:rPr>" + cp + "</w:rPr>") + "</w:lvl>";
        };
        std::string a, n;
        for (size_t i = 0; i < lists_.size(); ++i) {
            a += "<w:abstractNum w:abstractNumId=\"" + N(i) + "\"><w:multiLevelType w:val=\"" + (lists_[i].simple ? "singleLevel" : "multilevel") + "\"/>";
            for (int k = 0; k < 9; ++k) if (lists_[i].l[k].any) a += level(lists_[i].l[k], k, -1);
            a += "</w:abstractNum>";
        }
        if (lists_.empty()) a = "<w:abstractNum w:abstractNumId=\"0\"><w:multiLevelType w:val=\"singleLevel\"/><w:lvl w:ilvl=\"0\"><w:start w:val=\"1\"/><w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"%1.\"/><w:lvlJc w:val=\"left\"/></w:lvl></w:abstractNum>";
        for (size_t i = 0; i < overs_.size(); ++i) {
            size_t k = 0;
            for (size_t j = 0; j < lists_.size(); ++j) if (lists_[j].id == overs_[i].id) k = j;
            n += "<w:num w:numId=\"" + N(i + 1) + "\"><w:abstractNumId w:val=\"" + N(k) + "\"/>";
            for (int j = 0; j < 9; ++j) {
                if (overs_[i].has[j]) n += "<w:lvlOverride w:ilvl=\"" + N(j) + "\">" + level(overs_[i].l[j], j, overs_[i].start[j]) + "</w:lvlOverride>";
                else if (overs_[i].start[j] >= 0) n += "<w:lvlOverride w:ilvl=\"" + N(j) + "\"><w:startOverride w:val=\"" + N(overs_[i].start[j]) + "\"/></w:lvlOverride>";
            }
            n += "</w:num>";
        }
        out_.Add("word/numbering.xml", std::string(kHead) + "<w:numbering" + kSpaces + ">" + a + n + "</w:numbering>");
        types_ += "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>";
        RelId(body_, "numbering", "numbering.xml", false);
    }
    out_.Add("word/settings.xml", std::string(kHead) + "<w:settings" + kSpaces + "><w:defaultTabStop w:val=\"720\"/>" + (even ? "<w:evenAndOddHeaders/>" : "") + settings + "<w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat></w:settings>");
    types_ += "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/><Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>";
    RelId(body_, "settings", "settings.xml", false);
    out_.Add("word/document.xml", std::string(kHead) + "<w:document" + kSpaces + "><w:body>" + body + "</w:body></w:document>");
    PackHead(out_, types_, body_.rels, CoreOf(file_));
    for (auto& n : file_.Names()) if (n == "Macros") out_.Lose("macros");
    return true;
}
}  // namespace

bool FromDoc(const Store& f, const std::string& password, Result& r) { return Doc(f, r).Go(password); }

}  // namespace old
