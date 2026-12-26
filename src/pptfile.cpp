// PowerPoint 97 to 2003 presentations (.ppt) as the parts of a .pptx.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>

#include "oldfile.h"

namespace old {
namespace {

const char* kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
const char* kSpaces = " xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
const std::string kRel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
const char* kScheme[8] = {"bg1", "tx1", "bg2", "tx2", "accent1", "accent2", "hlink", "folHlink"};

int64_t Emu(int v) { return (int64_t)(v * 1587.5); }  // from 1/576 inch
std::string Rgb(uint32_t c) { return Hex6((c & 255) << 16 | (c & 0xFF00) | (c >> 16 & 255)); }

struct PF { uint32_t m = 0; int flags = 0, ch = 0, font = 0, size = 0, align = 0, line = 0, before = 0, after = 0, left = 0, indent = 0, rtl = 0; uint32_t color = 0; std::vector<std::pair<int, int>> tabs; };
struct CF { uint32_t m = 0; int style = 0, font = 0, ea = 0, sym = 0, size = 0, pos = 0; uint32_t color = 0; };
struct Level { PF p; CF c; };
struct Styles { Level l[5]; bool any = false; };

size_t ReadPF(const Bytes& b, size_t p, PF& f, bool ruler = false) {
    (void)ruler;
    f.m = b.U32(p); p += 4;
    uint32_t m = f.m;
    if (m & 0xF) { f.flags = b.U16(p); p += 2; }
    if (m & 0x80) { f.ch = b.U16(p); p += 2; }
    if (m & 0x10) { f.font = b.U16(p); p += 2; }
    if (m & 0x40) { f.size = b.I16(p); p += 2; }
    if (m & 0x20) { f.color = b.U32(p); p += 4; }
    if (m & 0x800) { f.align = b.U16(p); p += 2; }
    if (m & 0x1000) { f.line = b.I16(p); p += 2; }
    if (m & 0x2000) { f.before = b.I16(p); p += 2; }
    if (m & 0x4000) { f.after = b.I16(p); p += 2; }
    if (m & 0x100) { f.left = b.I16(p); p += 2; }
    if (m & 0x400) { f.indent = b.I16(p); p += 2; }
    if (m & 0x8000) p += 2;
    if (m & 0x100000) { int n = b.U16(p); p += 2; for (int i = 0; i < n && p < b.size(); ++i, p += 4) f.tabs.push_back({b.I16(p), b.U16(p + 2)}); }
    if (m & 0x10000) p += 2;
    if (m & 0xE0000) p += 2;
    if (m & 0x200000) { f.rtl = b.U16(p); p += 2; }
    return p;
}
size_t ReadCF(const Bytes& b, size_t p, CF& f) {
    f.m = b.U32(p); p += 4;
    uint32_t m = f.m;
    if (m & 0xFFFF) { f.style = b.U16(p); p += 2; }
    if (m & 0x10000) { f.font = b.U16(p); p += 2; }
    if (m & 0x200000) { f.ea = b.U16(p); p += 2; }
    if (m & 0x400000) p += 2;
    if (m & 0x800000) { f.sym = b.U16(p); p += 2; }
    if (m & 0x20000) { f.size = b.U16(p); p += 2; }
    if (m & 0x40000) { f.color = b.U32(p); p += 4; }
    if (m & 0x80000) { f.pos = b.I16(p); p += 2; }
    return p;
}
void Under(PF& a, const PF& b) {  // what a does not say comes from b
    uint32_t n = b.m & ~a.m;
    a.flags = (a.flags & (int)(a.m & 15)) | (b.flags & (int)(n & 15));
    if (n & 0x80) a.ch = b.ch;
    if (n & 0x10) a.font = b.font;
    if (n & 0x40) a.size = b.size;
    if (n & 0x20) a.color = b.color;
    if (n & 0x800) a.align = b.align;
    if (n & 0x1000) a.line = b.line;
    if (n & 0x2000) a.before = b.before;
    if (n & 0x4000) a.after = b.after;
    if (n & 0x100) a.left = b.left;
    if (n & 0x400) a.indent = b.indent;
    if (n & 0x100000) a.tabs = b.tabs;
    if (n & 0x200000) a.rtl = b.rtl;
    a.m |= n;
}
void Under(CF& a, const CF& b) {
    uint32_t n = b.m & ~a.m;
    a.style = (a.style & (int)(a.m & 0xFFFF)) | (b.style & (int)(n & 0xFFFF));
    if (n & 0x10000) a.font = b.font;
    if (n & 0x200000) a.ea = b.ea;
    if (n & 0x800000) a.sym = b.sym;
    if (n & 0x20000) a.size = b.size;
    if (n & 0x40000) a.color = b.color;
    if (n & 0x80000) a.pos = b.pos;
    a.m |= n;
}

struct Num9 { int scheme = -1, start = 1; };
struct Text {
    int type = 4;
    std::vector<uint16_t> s;
    struct PR { size_t n; int level; PF f; };
    struct CR { size_t n; CF f; };
    std::vector<PR> p;
    std::vector<CR> c;
    struct Link { size_t a, b; int id, action, jump, kind; };
    std::vector<Link> links;
    std::map<size_t, int> fields;                          // place: 1 number, 2 date, 3 header, 4 footer
    std::vector<Num9> nums;
    PF ruler[5];
    bool has = false;
};
struct Hf { bool any = false, date = false, now = false, num = false, foot = false; std::string when, footer; };
struct Scheme { std::array<uint32_t, 8> c; bool any = false; };
struct Shape {
    int id = 0, type = 0, flags = 0, ph = 0, phSize = 0, outline = -1, obj = -1;
    double x = 0, y = 0, w = 0, h = 0;                     // in 1/576 inch, or in the units of its group
    bool placed = false, group = false, anim = false;
    double in[4] = {0, 0, 0, 0};
    Props p, more;
    Text text;
    Text::Link link{0, 0, -1, 0, 0, 0};
    std::vector<Shape> kids;
};
struct Page {                                              // a slide, a master or a page of notes
    uint32_t persist = 0, id = 0, master = 0, notes = 0;
    int geom = 0, flags = 7;
    std::vector<Shape> s;
    Shape back;
    bool hasBack = false;
    Scheme scheme;
    Hf hf;
    std::vector<Text> outline;
    int effect = -1, dir = 0, speed = 0, sinfo = 0, wait = 0;
    std::string part, rels, layout;
    int relCount = 0;
    std::map<std::string, std::string> have;
    struct Say { std::string who, ini, text, when; int x, y; };
    std::vector<Say> says;
};
struct Master : Page { Styles t[9]; bool title = false; int number = 0; };

class Show {
public:
    Show(const Store& f, Result& r) : file_(f), out_(r) {}
    bool Go(const std::string& password);

private:
    const Store& file_;
    Result& out_;
    std::string s_, pics_;
    std::map<uint32_t, uint32_t> at_;
    std::vector<std::string> fonts_, blips_;
    std::map<std::string, std::string> picPart_;
    std::map<int, std::pair<std::string, std::string>> links_;  // address, place
    std::vector<Master> masters_;
    std::vector<Page> slides_, notes_;
    std::map<uint32_t, std::vector<std::pair<int, std::vector<Num9>>>> nums_;
    Styles other_;
    PF pdef_;
    CF cdef_;
    Hf hf_, notesHf_;
    int w_ = 5760, h_ = 4320, nw_ = 4320, nh_ = 5760, first_ = 1, ids_ = 1, pictures_ = 0;
    bool titleOff_ = false, own_ = false, full_ = false;
    const Master* m_ = nullptr;                            // of the page that is written
    Page* page_ = nullptr;
    const Props* cur_ = nullptr;                           // of the shape whose colors are asked for
    Scheme none_;
    int what_ = 0;                                         // 0 slide, 1 master, 2 layout, 3 notes
    std::string types_;

    bool Persist(const std::string& password);
    Bytes At(uint32_t id, ArtRec& r) const;
    void Document(const Bytes& b);
    void ReadPage(const Bytes& b, Page& p);
    void ReadStyles(const Bytes& b, int inst, Styles& s);
    Text ReadText(const Bytes& b, size_t from, size_t to);
    void ReadNums(const Bytes& b, std::vector<Num9>& v);
    void Shapes(const Bytes& b, std::vector<Shape>& v, Page& p, int deep);
    bool ReadShape(const Bytes& b, Shape& s, Page& p);
    void ReadHf(const Bytes& b, Hf& h);
    Level Eff(const Master* m, int type, int level) const;
    std::string Color(uint32_t c, bool art) const;
    std::string Fill(const Props& p, bool def, bool back);
    std::string Line(const Props& p, bool def);
    std::string Geometry(const Shape& s) const;
    std::string Body(const Text& t, const Shape& s, bool cell);
    std::string PProps(const PF& f, const CF& c, int level, const std::string& tag, const Num9* num, const Level* base, bool style);
    std::string CProps(const CF& f, const std::string& tag, const std::string& link, const Level* base, bool full);
    std::string LinkXml(const Text::Link& l);
    std::string RelId(Page& p, const std::string& type, const std::string& target, bool outside);
    std::string Place(const Shape& s, const char* tag, bool inside) const;
    std::string Sp(Shape& s, bool inside, int& bodies);
    std::string TableXml(Shape& s);
    std::string Whole(const Text& t, const Shape& s) { full_ = true; std::string x = Body(t, s, true); full_ = false; return x; }  // cells of new tables have no master
    std::string PicturePart(const Picture& p);
    std::string Tree(Page& p, bool layout);
    std::string Back(Page& p);
    std::string StylesXml(const Master& m) const;
    std::string FontName(int i) const { return i >= 0 && i < (int)fonts_.size() ? fonts_[i] : ""; }
    void Save(Page& p, const std::string& xml, const std::string& type);
    void MasterParts(Master& m, int index);
    void Theme(const std::string& name, const Scheme& s, const std::string& major, const std::string& minor);
    Shape* Find(Page& p, std::initializer_list<int> kinds) const { for (auto& s : p.s) for (int k : kinds) if (s.ph == k) return &s; return nullptr; }
};

// ---------------------------------------------------------------- reading
static std::string Today() { time_t t = time(nullptr); char b[40] = ""; struct tm* l = localtime(&t); if (l) strftime(b, sizeof(b), "%d %B %Y", l); return b; }
static bool OpenRecord(std::string& s, size_t at, size_t len, const std::string& key) { if (at >= s.size()) return false; Lock::Rc4(key, &s[at], std::min(len, s.size() - at)); return true; }

bool Show::Persist(const std::string& password) {
    std::string cu;
    size_t edit = 0;
    if (file_.Read("Current User", cu)) edit = Bytes(cu).U32(16);
    Bytes b(s_);
    ArtRec r;
    size_t p = edit;
    if (!edit || !NextArt(b, p, r) || r.type != 0x0FF5) {  // the last one in the file
        edit = 0;
        for (p = 0; p + 8 <= s_.size();) { size_t from = p; if (!NextArt(b, p, r)) break; if (r.type == 0x0FF5) edit = from; }
    }
    uint32_t doc = 0, lock = 0;
    std::set<size_t> seen;
    bool any = false;
    while (seen.insert(edit).second) {
        p = edit;
        if (!NextArt(b, p, r) || r.type != 0x0FF5) break;
        Bytes u = b.Part(r.at, r.len);
        if (!any) { doc = u.U32(16); if (r.len >= 32) lock = u.U32(28); }
        any = true;
        size_t q = u.U32(12);
        ArtRec d;
        if (NextArt(b, q, d) && d.type == 0x1772) {
            Bytes t = b.Part(d.at, d.len);
            for (size_t k = 0; k + 4 <= t.size();) {
                uint32_t v = t.U32(k), id = v & 0xFFFFF, n = v >> 20;
                k += 4;
                for (uint32_t i = 0; i < n && k + 4 <= t.size(); ++i, k += 4) at_.insert({id + i, t.U32(k)});
            }
        }
        if (!u.U32(8)) break;
        edit = u.U32(8);
    }
    if (!any || !at_.count(doc)) { out_.error = "Its slides could not be found. It may be damaged, or made by a very old PowerPoint."; return false; }
    if (lock && at_.count(lock)) {
        size_t q = at_[lock];
        if (!NextArt(b, q, r) || r.type != 0x2F14) { out_.error = "It is locked with a password in a way that cannot be opened here."; out_.password = true; return false; }
        Lock k;
        std::string info = s_.substr(r.at, r.len);
        if (!k.Set(info, password) && !k.Set(info, "VelvetSweatshop")) { out_.password = true; if (!k.known) out_.error = "It is locked with a password in a way that cannot be opened here."; return false; }
        std::set<uint32_t> done;
        for (auto& i : at_) {
            if (i.first == lock || !done.insert(i.second).second || i.second + 8 > s_.size()) continue;
            std::string key = k.Block(i.first), head = s_.substr(i.second, 8);
            Lock::Rc4(key, &head[0], 8);
            OpenRecord(s_, i.second, 8 + (size_t)Bytes(head).U32(4), key);
        }
        if (!pics_.empty()) {  // each picture has its own beginning of the key; its parts stand one after the other
            std::string key = k.Block(0);
            for (size_t at = 0; at + 8 < pics_.size();) {
                std::string head = pics_.substr(at, 8);
                Lock::Rc4(key, &head[0], 8);
                size_t len = Bytes(head).U32(4);
                int type = Bytes(head).U16(2);
                if (type < 0xF018 || type > 0xF117 || at + 8 + len > pics_.size()) break;
                OpenRecord(pics_, at, 8 + len, key);
                at += 8 + len;
            }
        }
    }
    else {  // a damaged file may have lost the way to its older lists
        std::vector<size_t> dirs;
        for (p = 0; p + 8 <= s_.size();) { size_t from = p; if (!NextArt(b, p, r)) break; if (r.type == 0x1772) dirs.push_back(from); }
        for (size_t i = dirs.size(); i-- > 0;) {
            size_t q = dirs[i];
            if (!NextArt(b, q, r)) continue;
            Bytes t = b.Part(r.at, r.len);
            for (size_t k = 0; k + 4 <= t.size();) { uint32_t v = t.U32(k), id = v & 0xFFFFF, n = v >> 20; k += 4; for (uint32_t j = 0; j < n && k + 4 <= t.size(); ++j, k += 4) at_.insert({id + j, t.U32(k)}); }
        }
    }
    at_[0xFFFFFFFF] = at_[doc];
    return true;
}
Bytes Show::At(uint32_t id, ArtRec& r) const {
    auto i = at_.find(id);
    Bytes b(s_);
    size_t p = i == at_.end() ? s_.size() : i->second;
    if (!NextArt(b, p, r)) { r = ArtRec(); return b.Part(0, 0); }
    return b.Part(r.at, r.len);
}
void Show::ReadStyles(const Bytes& b, int inst, Styles& s) {
    int n = std::min<int>(5, b.U16(0));
    size_t p = 2;
    for (int i = 0; i < n && p < b.size(); ++i) {
        if (inst >= 5) p += 2;
        p = ReadPF(b, p, s.l[i].p);
        p = ReadCF(b, p, s.l[i].c);
        s.any = true;
    }
}
void Show::ReadNums(const Bytes& b, std::vector<Num9>& v) {
    for (size_t p = 0; p + 4 <= b.size() && v.size() < 64;) {
        Num9 n;
        uint32_t m = b.U32(p); p += 4;
        bool on = false;
        if (m & 0x800000) p += 2;
        if (m & 0x2000000) { on = b.U16(p) != 0; p += 2; }
        if (m & 0x1000000) { if (on) { n.scheme = b.U16(p); n.start = b.U16(p + 2); } p += 4; } else if (on) n.scheme = 3;
        m = b.U32(p); p += 4;
        if (m & 0x100000) p += 4;
        if (m & 0x1000000) p += 2;
        if (m & 0x2000000) p += 2;
        if (m & 0x4000000) p += 4;
        m = b.U32(p); p += 4;
        if (m & 1) p += 2;
        if (m & 2) p += 2;
        if (m & 4) p += 2;
        if (m & 0x20) p += 4;
        if (m & 0x40) p += 2;
        if (m & 0x200) { uint32_t c = b.U32(p); p += 4 + 4 * (size_t)std::min<uint32_t>(c, 1000); }
        v.push_back(n);
    }
}
Text Show::ReadText(const Bytes& b, size_t from, size_t to) {
    Text t;
    t.has = true;
    ArtRec r;
    Text::Link last{0, 0, -1, 0, 0, 0};
    bool open = false;
    for (size_t p = from; p < to && NextArt(b, p, r);) {
        Bytes v = b.Part(r.at, r.len);
        switch (r.type) {
        case 0x0F9F: t.type = (int)std::min<uint32_t>(8, v.U32(0)); break;
        case 0x0FA0: for (size_t i = 0; i + 1 < v.size(); i += 2) t.s.push_back(v.U16(i)); break;
        case 0x0FA8: for (size_t i = 0; i < v.size(); ++i) t.s.push_back(v.U8(i)); break;
        case 0x0FA1: {
            size_t q = 0, n = 0, all = t.s.size() + 1;
            while (n < all && q + 10 <= v.size()) { Text::PR x; x.n = v.U32(q); x.level = std::min<int>(4, v.U16(q + 4)); q = ReadPF(v, q + 6, x.f); n += x.n; if (!x.n || x.n > all) break; t.p.push_back(x); }
            n = 0;
            while (n < all && q + 8 <= v.size()) { Text::CR x; x.n = v.U32(q); q = ReadCF(v, q + 4, x.f); n += x.n; if (!x.n || x.n > all) break; t.c.push_back(x); }
            break;
        }
        case 0x0FA6: {
            uint32_t f = v.U32(0);
            size_t q = 4;
            if (f & 2) q += 2;
            if (f & 1) q += 2;
            if (f & 4) { int n = v.U16(q); q += 2 + 4 * (size_t)n; }
            for (int i = 0; i < 5; ++i) {
                if (f & 8u << i) { t.ruler[i].m |= 0x100; t.ruler[i].left = v.I16(q); q += 2; }
                if (f & 0x100u << i) { t.ruler[i].m |= 0x400; t.ruler[i].indent = v.I16(q); q += 2; }
            }
            break;
        }
        case 0x0FD8: t.fields[v.U32(0)] = 1; break;
        case 0x0FF7: case 0x0FF8: case 0x1015: t.fields[v.U32(0)] = 2; break;
        case 0x0FF9: t.fields[v.U32(0)] = 3; break;
        case 0x0FFA: t.fields[v.U32(0)] = 4; break;
        case 0x0FF2: if (r.inst == 0) { size_t q = 0; ArtRec k; while (NextArt(v, q, k)) if (k.type == 0x0FF3) { Bytes x = v.Part(k.at, k.len); last = {0, 0, x.I32(4), x.U8(8), x.U8(10), x.U8(12)}; open = true; } } break;
        case 0x0FDF: if (r.inst == 0 && open) { last.a = v.U32(0); last.b = v.U32(4); t.links.push_back(last); open = false; } break;
        }
    }
    return t;
}
void Show::ReadHf(const Bytes& b, Hf& h) {
    size_t p = 0;
    ArtRec r;
    h.any = true;
    while (NextArt(b, p, r)) {
        Bytes v = b.Part(r.at, r.len);
        if (r.type == 0x0FDA) { int f = v.U16(2); h.date = f & 1; h.now = f & 2; h.num = f & 8; h.foot = f & 0x20; }
        if (r.type == 0x0FBA) { std::string t = From16(v, 0, v.size() / 2); if (r.inst == 0) h.when = t; if (r.inst == 2) h.footer = t; }
    }
}
bool Show::ReadShape(const Bytes& b, Shape& s, Page& page) {
    size_t p = 0;
    ArtRec r;
    auto tags = [&](const Bytes& v) {                      // numbered lists stand in a newer place
        size_t q = 0;
        ArtRec k;
        while (NextArt(v, q, k)) if (k.type == 0x138A) {
            Bytes in = v.Part(k.at, k.len);
            size_t z = 0;
            ArtRec m;
            while (NextArt(in, z, m)) if (m.type == 0x138B) {
                Bytes x = in.Part(m.at, m.len);
                size_t y = 0;
                ArtRec n;
                while (NextArt(x, y, n)) if (n.type == 0x0FAC) ReadNums(x.Part(n.at, n.len), s.text.nums);
            }
        }
    };
    std::vector<Num9> nums;
    while (NextArt(b, p, r)) {
        Bytes v = b.Part(r.at, r.len);
        switch (r.type) {
        case 0xF009: for (int i = 0; i < 4; ++i) s.in[i] = v.I32(4 * i); s.group = true; break;
        case 0xF00A: s.type = r.inst; s.id = v.I32(0); s.flags = v.I32(4); break;
        case 0xF00B: s.p.Read(v, r.inst); break;
        case 0xF121: case 0xF122: s.more.Read(v, r.inst); break;
        case 0xF00F: s.x = v.I32(0); s.y = v.I32(4); s.w = v.I32(8) - s.x; s.h = v.I32(12) - s.y; s.placed = true; break;
        case 0xF010:
            if (v.size() >= 16) { s.y = v.I32(0); s.x = v.I32(4); s.w = v.I32(8) - s.x; s.h = v.I32(12) - s.y; }
            else { s.y = v.I16(0); s.x = v.I16(2); s.w = v.I16(4) - s.x; s.h = v.I16(6) - s.y; }
            s.placed = true;
            break;
        case 0xF011: {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) {
                Bytes x = v.Part(k.at, k.len);
                if (k.type == 0x0BC3) { s.ph = x.U8(4); s.phSize = x.U8(5); }
                else if (k.type == 0x0BC1) s.obj = x.I32(0);
                else if (k.type == 0x1014) s.anim = true;
                else if (k.type == 0x0FF2 && k.inst == 0) { size_t z = 0; ArtRec m; while (NextArt(x, z, m)) if (m.type == 0x0FF3) { Bytes y = x.Part(m.at, m.len); s.link = {0, 1, y.I32(4), y.U8(8), y.U8(10), y.U8(12)}; } }
                else if (k.type == 0x1388) { tags(x); nums = s.text.nums; }
            }
            break;
        }
        case 0xF00D: {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) if (k.type == 0x0F9E) s.outline = v.Part(k.at, k.len).I32(0);
            s.text = ReadText(v, 0, v.size());
            break;
        }
        }
    }
    if (s.outline >= 0) {
        if (s.outline < (int)page.outline.size()) { auto links = s.text.links; s.text = page.outline[s.outline]; for (auto& l : links) s.text.links.push_back(l); }
        else s.text = Text();
    }
    if (s.text.nums.empty()) s.text.nums = nums;
    double turn = s.p.Has(4) ? std::fmod((int32_t)s.p.Get(4) / 65536.0, 360.0) : 0;
    if (turn < 0) turn += 360;
    if (!s.group && ((turn >= 45 && turn < 135) || (turn >= 225 && turn < 315))) { double cx = s.x + s.w / 2, cy = s.y + s.h / 2; std::swap(s.w, s.h); s.x = cx - s.w / 2; s.y = cy - s.h / 2; }  // the place is given as it looks after turning
    return true;
}
void Show::Shapes(const Bytes& b, std::vector<Shape>& v, Page& page, int deep) {
    size_t p = 0;
    ArtRec r;
    if (deep > 12) return;
    while (NextArt(b, p, r)) {
        if (r.type == 0xF004) {
            Shape s;
            ReadShape(b.Part(r.at, r.len), s, page);
            if (s.flags & 0x400) { page.back = s; page.hasBack = true; continue; }
            if (s.flags & 0x8 || (s.flags & 4)) { if (deep == 1 && s.group && v.empty()) continue; if (s.flags & 8) continue; }
            v.push_back(std::move(s));
        } else if (r.type == 0xF003) {
            if (deep == 0) { Shapes(b.Part(r.at, r.len), v, page, 1); continue; }
            Shape g;
            Bytes in = b.Part(r.at, r.len);
            size_t q = 0;
            ArtRec k;
            if (NextArt(in, q, k) && k.type == 0xF004) ReadShape(in.Part(k.at, k.len), g, page);
            g.group = true;
            Shapes(in.Part(q, in.size()), g.kids, page, deep + 1);
            v.push_back(std::move(g));
        }
    }
}
void Show::ReadPage(const Bytes& b, Page& g) {
    size_t p = 0;
    ArtRec r;
    while (NextArt(b, p, r)) {
        Bytes v = b.Part(r.at, r.len);
        switch (r.type) {
        case 0x03EF: g.geom = v.I32(0); g.master = v.U32(12); g.notes = v.U32(16); g.flags = v.U16(20); break;
        case 0x03F9: g.wait = v.I32(0); g.dir = v.U8(8); g.effect = v.U8(9); g.sinfo = v.U16(10); g.speed = v.U8(12); break;
        case 0x07F0: if (r.inst == 1) { for (int i = 0; i < 8; ++i) g.scheme.c[i] = v.U32(4 * i) & 0xFFFFFF; g.scheme.any = true; } break;
        case 0x0FD9: ReadHf(v, g.hf); break;
        case 0x040C: { size_t q = 0; ArtRec k; while (NextArt(v, q, k)) if (k.type == 0xF002) Shapes(v.Part(k.at, k.len), g.s, g, 0); break; }
        case 0x1388: {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) if (k.type == 0x138A) {
                Bytes in = v.Part(k.at, k.len);
                size_t z = 0;
                ArtRec m;
                while (NextArt(in, z, m)) if (m.type == 0x138B) {
                    Bytes x = in.Part(m.at, m.len);
                    size_t y = 0;
                    ArtRec n;
                    while (NextArt(x, y, n)) {
                        if (n.type == 0xF144) for (auto& s : g.s) s.anim = true;
                        if (n.type != 0x2EE0) continue;
                        Page::Say one{"", "", "", "", 0, 0};
                        Bytes c = x.Part(n.at, n.len);
                        size_t w = 0;
                        ArtRec e;
                        while (NextArt(c, w, e)) {
                            Bytes t = c.Part(e.at, e.len);
                            if (e.type == 0x0FBA) (e.inst == 0 ? one.who : e.inst == 1 ? one.text : one.ini) = From16(t, 0, t.size() / 2);
                            if (e.type == 0x2EE1) { char d[40]; snprintf(d, sizeof(d), "%04d-%02d-%02dT%02d:%02d:%02d.000", t.U16(4) % 10000, std::max(1, t.U16(6) % 13), std::max(1, t.U16(10) % 32), t.U16(12) % 24, t.U16(14) % 60, t.U16(16) % 60); one.when = d; one.x = t.I32(20); one.y = t.I32(24); }
                        }
                        g.says.push_back(one);
                    }
                }
            }
            break;
        }
        }
    }
}
void Show::Document(const Bytes& b) {
    size_t p = 0;
    ArtRec r;
    std::map<uint32_t, size_t> noteOf;
    // first what the slides need
    while (NextArt(b, p, r)) {
        Bytes v = b.Part(r.at, r.len);
        if (r.type == 0x03E9) { w_ = std::max(1, v.I32(0)); h_ = std::max(1, v.I32(4)); nw_ = std::max(1, v.I32(8)); nh_ = std::max(1, v.I32(12)); first_ = v.U16(32); titleOff_ = v.U8(38) & 1; }
        else if (r.type == 0x03F2) {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) {
                Bytes x = v.Part(k.at, k.len);
                if (k.type == 0x07D5) {
                    size_t z = 0;
                    ArtRec m;
                    while (NextArt(x, z, m)) if (m.type == 0x0FB7) { size_t n = 0; Bytes f = x.Part(m.at, m.len); while (n < 32 && f.U16(2 * n)) ++n; if (m.inst < 4096) { if ((int)fonts_.size() <= m.inst) fonts_.resize(m.inst + 1); fonts_[m.inst] = From16(f, 0, n); } }
                } else if (k.type == 0x0FA3 && k.inst == 4) ReadStyles(x, 4, other_);
                else if (k.type == 0x0FA5) ReadPF(x, 0, pdef_);
                else if (k.type == 0x0FA4) ReadCF(x, 0, cdef_);
            }
        } else if (r.type == 0x0409) {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) {
                if (k.type == 0x0FD7) {
                    Bytes x = v.Part(k.at, k.len);
                    size_t z = 0;
                    ArtRec m;
                    int id = -1;
                    std::string to, loc, friendly;
                    while (NextArt(x, z, m)) { Bytes y = x.Part(m.at, m.len); if (m.type == 0x0FD3) id = y.I32(0); if (m.type == 0x0FBA) { std::string t = From16(y, 0, y.size() / 2); if (m.inst == 0) friendly = t; if (m.inst == 1) to = t; if (m.inst == 3) loc = t; } }
                    if (to.empty() && loc.empty()) to = friendly;
                    links_[id] = {to, loc};
                } else if (k.type == 0x0FEE || k.type == 0x1006 || k.type == 0x1007 || k.type == 0x100D || k.type == 0x100E || k.type == 0x100F || k.type == 0x1010) out_.Lose("the links to sounds and films");
            }
        } else if (r.type == 0x040B) {
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) if (k.type == 0xF000) {
                Bytes x = v.Part(k.at, k.len);
                size_t z = 0;
                ArtRec m;
                while (NextArt(x, z, m)) {
                    if (m.type == 0xF001) { Bytes st = x.Part(m.at, m.len); size_t w = 0, from = 0; ArtRec e; for (; NextArt(st, w, e); from = w) blips_.push_back(st.Str(from, w - from)); }
                }
            }
        } else if (r.type == 0x0FD9) ReadHf(v, r.inst == 4 ? notesHf_ : hf_);
        else if (r.type == 0x07D0) {                       // the list of tags of the whole file
            size_t q = 0;
            ArtRec k;
            while (NextArt(v, q, k)) if (k.type == 0x1388) {
                Bytes x = v.Part(k.at, k.len);
                size_t z = 0;
                ArtRec m;
                while (NextArt(x, z, m)) if (m.type == 0x138A) {
                    Bytes y = x.Part(m.at, m.len);
                    size_t w = 0;
                    ArtRec n;
                    while (NextArt(y, w, n)) if (n.type == 0x138B) {
                        Bytes c = y.Part(n.at, n.len);
                        size_t u = 0;
                        ArtRec e;
                        while (NextArt(c, u, e)) if (e.type == 0x0FAE) {
                            Bytes f = c.Part(e.at, e.len);
                            size_t g = 0;
                            ArtRec h;
                            uint32_t id = 0;
                            int type = 0;
                            while (NextArt(f, g, h)) {
                                Bytes i = f.Part(h.at, h.len);
                                if (h.type == 0x0FAF) { id = i.U32(0); type = (int)i.U32(4); }
                                if (h.type == 0x0FAC) { std::vector<Num9> l; ReadNums(i, l); nums_[id].push_back({type, l}); }
                            }
                        }
                    }
                }
            }
        }
    }
    p = 0;
    std::vector<Page> lists[3];
    while (NextArt(b, p, r)) {
        if (r.type != 0x0FF0 || r.inst > 2) continue;
        Bytes v = b.Part(r.at, r.len);
        size_t q = 0, from = 0;
        ArtRec k;
        std::vector<Page>& l = lists[r.inst];
        bool open = false;
        auto close = [&](size_t to) { if (open && !l.empty()) l.back().outline.push_back(ReadText(v, from, to)); open = false; };
        for (size_t before = 0; NextArt(v, q, k); before = q) {
            if (k.type == 0x03F3) { close(before); Page g; Bytes x = v.Part(k.at, k.len); g.persist = x.U32(0); g.id = x.U32(12); l.push_back(std::move(g)); }
            else if (k.type == 0x0F9F) { close(before); from = before; open = true; }
        }
        close(q);
    }
    auto numbers = [&](Page& g) {
        auto i = nums_.find(g.id);
        if (i == nums_.end()) return;
        size_t n = 0;
        for (auto& e : i->second) { while (n < g.outline.size() && g.outline[n].type != e.first) ++n; if (n < g.outline.size()) g.outline[n++].nums = e.second; }
    };
    for (auto& g : lists[1]) {
        Master m;
        static_cast<Page&>(m) = std::move(g);
        ArtRec k;
        Bytes x = At(m.persist, k);
        if (k.type != 0x03F8 && k.type != 0x03EE) continue;
        numbers(m);
        ReadPage(x, m);
        m.title = k.type == 0x03EE;
        size_t q = 0;
        while (NextArt(x, q, k)) if (k.type == 0x0FA3 && k.inst < 9) ReadStyles(x.Part(k.at, k.len), k.inst, m.t[k.inst]);
        masters_.push_back(std::move(m));
    }
    for (auto& g : lists[0]) {
        ArtRec k;
        Bytes x = At(g.persist, k);
        if (k.type != 0x03EE) continue;
        numbers(g);
        ReadPage(x, g);
        slides_.push_back(std::move(g));
    }
    for (auto& g : lists[2]) {
        ArtRec k;
        Bytes x = At(g.persist, k);
        if (k.type != 0x03F0) continue;
        ReadPage(x, g);
        notes_.push_back(std::move(g));
    }
}
Level Show::Eff(const Master* m, int type, int level) const {
    Level r;
    auto from = [&](const Styles& s) { if (s.any) for (int i = level; i >= 0; --i) { Under(r.p, s.l[i].p); Under(r.c, s.l[i].c); } };
    int base = type == 6 ? 0 : type == 5 || type == 7 || type == 8 ? 1 : type;
    if (m) { if (type != base) from(m->t[type]); from(m->t[base]); }
    if (base > 1) from(other_);
    Under(r.p, pdef_);
    Under(r.c, cdef_);
    return r;
}

// ---------------------------------------------------------------- colors, lines, letters
std::string Show::Color(uint32_t c, bool art) const {
    int top = c >> 24, index = -1;
    if (art) { if (top & 8) index = c & 255; else if (top & 0x10) {  // made from another color of the shape: darker or lighter
        int from = c & 255, how = c >> 8 & 15, by = c >> 16 & 255;
        uint32_t o = !cur_ ? 0x808080 : from == 0xF1 || from == 0xF2 ? cur_->Get(448, 0) : from == 0xF5 || from == 0xF6 ? cur_->Get(387, 0xFFFFFF) : from == 0xF3 ? cur_->Get(513, 0x808080) : cur_->Get(385, 0xFFFFFF);
        if (o >> 24 & 8) { const Scheme& s = page_ && page_->scheme.any && own_ ? page_->scheme : m_ && m_->scheme.any ? m_->scheme : page_ ? page_->scheme : none_; o = s.any && (o & 255) < 8 ? s.c[o & 255] : 0x808080; }
        else if (o >> 24) o = 0x808080;
        uint32_t x = 0;
        for (int i = 0; i < 24; i += 8) { int v = o >> i & 255; v = how == 1 ? v * by / 255 : how == 2 ? 255 - (255 - v) * by / 255 : v; x |= (uint32_t)v << i; }
        return "<a:srgbClr val=\"" + Rgb(x) + "\"/>";
    } }
    else if (top < 8) index = top;
    if (index >= 0 && index < 8) {
        if (own_ && page_ && page_->scheme.any) return "<a:srgbClr val=\"" + Rgb(page_->scheme.c[index]) + "\"/>";
        return std::string("<a:schemeClr val=\"") + kScheme[index] + "\"/>";
    }
    return "<a:srgbClr val=\"" + Rgb(c & 0xFFFFFF) + "\"/>";
}
std::string Show::PicturePart(const Picture& p) {
    std::string& n = picPart_[p.data];
    if (n.empty()) {
        n = "image" + N(++pictures_) + "." + p.ext;
        out_.Add("ppt/media/" + n, p.data);
        if (types_.find("\"" + p.ext + "\"") == std::string::npos) types_ += "<Default Extension=\"" + p.ext + "\" ContentType=\"" + p.type + "\"/>";
    }
    return "../media/" + n;
}
std::string Show::RelId(Page& p, const std::string& type, const std::string& target, bool outside) {
    std::string& id = p.have[type + "\n" + target];
    if (id.empty()) {
        id = "rId" + N(++p.relCount);
        p.rels += "<Relationship Id=\"" + id + "\" Type=\"" + kRel + type + "\" Target=\"" + Esc(target) + "\"" + (outside ? " TargetMode=\"External\"" : "") + "/>";
    }
    return id;
}
std::string Show::Fill(const Props& p, bool def, bool back) {
    cur_ = &p;
    if (!back && !p.Flag(447, 4, def)) return "<a:noFill/>";
    int type = p.Get(384, 0);
    auto color = [&](int id, int clear, uint32_t d) {
        std::string c = Color(p.Get(id, d), true);
        uint32_t a = p.Get(clear, 65536);
        if (a < 65536) { size_t e = c.find("/>"); size_t s = c.find(' '); c = c.substr(0, e) + "><a:alpha val=\"" + N((long long)a * 100000 / 65536) + "\"/></" + c.substr(1, s - 1) + ">"; }
        return c;
    };
    if (type >= 4 && type <= 7) {
        int angle = (int32_t)p.Get(395, 0) / 65536, focus = (int32_t)p.Get(396, 0);
        std::string a = color(385, 386, 0xFFFFFF), b = color(387, 388, 0xFFFFFF), g;
        if (focus < 0) focus = -focus, std::swap(a, b);
        if (type == 7) std::swap(a, b);
        if (focus > 0 && focus < 100) g = "<a:gs pos=\"0\">" + b + "</a:gs><a:gs pos=\"" + N(focus * 1000) + "\">" + a + "</a:gs><a:gs pos=\"100000\">" + b + "</a:gs>";
        else { if (focus) std::swap(a, b); g = "<a:gs pos=\"0\">" + b + "</a:gs><a:gs pos=\"100000\">" + a + "</a:gs>"; }
        int turn = ((90 - angle) % 360 + 360) % 360;
        return "<a:gradFill rotWithShape=\"1\"><a:gsLst>" + g + "</a:gsLst>" + (type == 7 || type == 4 ? "<a:lin ang=\"" + N(turn * 60000) + "\" scaled=\"1\"/>" : std::string("<a:path path=\"") + (type == 6 ? "shape" : "rect") + "\"><a:fillToRect l=\"50000\" t=\"50000\" r=\"50000\" b=\"50000\"/></a:path>") + "</a:gradFill>";
    }
    if (type == 2 || type == 3) {
        size_t n = p.Get(390);
        Picture pic;
        if (n && n <= blips_.size() && ReadBse(Bytes(blips_[n - 1]), pics_, pic) && !pic.data.empty())
            return "<a:blipFill dpi=\"0\" rotWithShape=\"1\"><a:blip r:embed=\"" + RelId(*page_, "image", PicturePart(pic), false) + "\"/>" + (type == 2 ? "<a:tile tx=\"0\" ty=\"0\" sx=\"100000\" sy=\"100000\" flip=\"none\" algn=\"tl\"/>" : "<a:stretch><a:fillRect/></a:stretch>") + "</a:blipFill>";
    }
    return "<a:solidFill>" + color(385, 386, 0xFFFFFF) + "</a:solidFill>";
}
std::string Show::Line(const Props& p, bool def) {
    cur_ = &p;
    if (!p.Flag(511, 3, def)) return "<a:ln><a:noFill/></a:ln>";
    static const char* dash[11] = {"solid", "sysDash", "sysDot", "sysDashDot", "sysDashDotDot", "dot", "dash", "lgDash", "dashDot", "lgDashDot", "lgDashDotDot"};
    static const char* end[6] = {"none", "triangle", "stealth", "diamond", "oval", "arrow"};
    std::string x = "<a:ln w=\"" + N(std::min<uint32_t>(p.Get(459, 9525), 20116800)) + "\"><a:solidFill>" + Color(p.Get(448, 0), true) + "</a:solidFill>";
    uint32_t d = p.Get(462), a = p.Get(464), b = p.Get(465);
    if (d && d < 11) x += std::string("<a:prstDash val=\"") + dash[d] + "\"/>";
    if (a && a < 6) x += std::string("<a:headEnd type=\"") + end[a] + "\"/>";
    if (b && b < 6) x += std::string("<a:tailEnd type=\"") + end[b] + "\"/>";
    return x + "</a:ln>";
}
std::string Show::Geometry(const Shape& s) const {
    auto vi = s.p.data.find(325);
    if ((s.type == 0 || s.type == 100) && vi != s.p.data.end()) {  // drawn by hand
        Bytes v(vi->second);
        int n = v.U16(0), each = v.U16(4);
        bool shorts = each == 0xFFF0 || each == 4;
        double l = (int32_t)s.p.Get(320, 0), t = (int32_t)s.p.Get(321, 0), w = (int32_t)s.p.Get(322, 21600) - l, h = (int32_t)s.p.Get(323, 21600) - t;
        std::vector<std::pair<long long, long long>> q;
        bool odd = false;
        for (int i = 0; i < n && 6 + (size_t)i * (shorts ? 4 : 8) < v.size(); ++i) {
            long long x = shorts ? (int)v.I16(6 + 4 * i) : v.I32(6 + 8 * i), y = shorts ? (int)v.I16(8 + 4 * i) : v.I32(10 + 8 * i);
            if (!shorts && ((uint32_t)x >> 28 == 8 || (uint32_t)y >> 28 == 8)) odd = true;
            q.push_back({(long long)(x - l), (long long)(y - t)});
        }
        if (w > 0 && h > 0 && q.size() > 1 && !odd) {
            std::string x;
            size_t at = 0;
            auto pt = [&]() { std::string o = "<a:pt x=\"" + N(q[at].first) + "\" y=\"" + N(q[at].second) + "\"/>"; ++at; return o; };
            auto si = s.p.data.find(326);
            bool begun = false;
            if (si != s.p.data.end()) {
                Bytes g(si->second);
                int k = g.U16(0);
                for (int i = 0; i < k && 6 + 2 * (size_t)i < g.size(); ++i) {
                    int c = g.U16(6 + 2 * i), kind = c >> 13, cnt = c & 0x1FFF;
                    if (kind == 2 && at < q.size()) { x += "<a:moveTo>" + pt() + "</a:moveTo>"; begun = true; }
                    else if (kind == 0 && begun) for (int j = 0; j < std::max(1, cnt) && at < q.size(); ++j) x += "<a:lnTo>" + pt() + "</a:lnTo>";
                    else if (kind == 1 && begun) for (int j = 0; j < std::max(1, cnt) && at + 2 < q.size(); ++j) { x += "<a:cubicBezTo>"; x += pt(); x += pt(); x += pt(); x += "</a:cubicBezTo>"; }
                    else if (kind == 3 && begun) x += "<a:close/>";
                }
            } else { x += "<a:moveTo>" + pt() + "</a:moveTo>"; while (at < q.size()) x += "<a:lnTo>" + pt() + "</a:lnTo>"; begun = true; }
            if (begun) return "<a:custGeom><a:avLst/><a:gdLst/><a:ahLst/><a:cxnLst/><a:rect l=\"0\" t=\"0\" r=\"r\" b=\"b\"/><a:pathLst><a:path w=\"" + N((long long)w) + "\" h=\"" + N((long long)h) + "\">" + x + "</a:path></a:pathLst></a:custGeom>";
        }
    }
    return std::string("<a:prstGeom prst=\"") + (s.type == 202 || s.type == 75 ? "rect" : ShapeName(s.type)) + "\">" + (s.type >= 61 && s.type <= 63 && s.p.Has(327) ? "<a:avLst><a:gd name=\"adj1\" fmla=\"val " + N(((int32_t)s.p.Get(327) - 10800LL) * 100000 / 21600) + "\"/><a:gd name=\"adj2\" fmla=\"val " + N(((int32_t)s.p.Get(328, 10800) - 10800LL) * 100000 / 21600) + "\"/>" + (s.type == 62 ? "<a:gd name=\"adj3\" fmla=\"val 16667\"/>" : "") + "</a:avLst>" : std::string("<a:avLst/>")) + "</a:prstGeom>";
}
std::string Show::CProps(const CF& f, const std::string& tag, const std::string& link, const Level* base, bool full) {
    std::string a, x;
    if (f.m & 0x20000 && f.size > 0 && f.size <= 4000) a += " sz=\"" + N(f.size * 100) + "\"";
    if (f.m & 1) a += f.style & 1 ? " b=\"1\"" : " b=\"0\"";
    if (f.m & 2) a += f.style & 2 ? " i=\"1\"" : " i=\"0\"";
    if (f.m & 4) a += f.style & 4 ? " u=\"sng\"" : " u=\"none\"";
    if (f.m & 0x80000) a += " baseline=\"" + N(std::max(-100, std::min(100, f.pos)) * 1000) + "\"";
    uint32_t color = f.color;
    bool say = f.m & 0x40000 && (f.color >> 24) != 0xFF;
    if (!say && own_ && base && base->c.m & 0x40000 && base->c.color >> 24 < 8) { say = true; color = base->c.color; }
    if (say) x += "<a:solidFill>" + Color(color, false) + "</a:solidFill>";
    std::string font = f.m & 0x10000 ? FontName(f.font) : "", ea = f.m & 0x200000 ? FontName(f.ea) : "", sym = f.m & 0x800000 ? FontName(f.sym) : "";
    if (!font.empty()) x += "<a:latin typeface=\"" + Esc(font) + "\"/>";
    if (!ea.empty() && (full || ea != font)) x += "<a:ea typeface=\"" + Esc(ea) + "\"/>";
    if (!font.empty() && full) x += "<a:cs typeface=\"" + Esc(font) + "\"/>";
    if (!sym.empty()) x += "<a:sym typeface=\"" + Esc(sym) + "\"/>";
    x += link;
    if (a.empty() && x.empty()) return "";
    return "<" + tag + a + (x.empty() ? "/>" : ">" + x + "</" + tag + ">");
}
std::string Show::PProps(const PF& f, const CF& c, int level, const std::string& tag, const Num9* num, const Level* base, bool style) {
    std::string a, x;
    if (!style && level) a += " lvl=\"" + N(level) + "\"";
    int left = f.m & 0x100 ? f.left : base ? base->p.left : 0, ind = f.m & 0x400 ? f.indent : base ? base->p.indent : 0;
    if (f.m & 0x500) { a += " marL=\"" + N(std::max<int64_t>(0, std::min<int64_t>(51206400, Emu(left)))) + "\" indent=\"" + N(std::max<int64_t>(-51206400, std::min<int64_t>(51206400, Emu(ind - left)))) + "\""; }
    if (f.m & 0x800) { static const char* al[7] = {"l", "ctr", "r", "just", "dist", "thaiDist", "justLow"}; a += std::string(" algn=\"") + al[f.align >= 0 && f.align < 7 ? f.align : 0] + "\""; }
    if (f.m & 0x200000) a += f.rtl == 1 ? " rtl=\"1\"" : " rtl=\"0\"";
    auto gap = [&](const char* n, int v) { return std::string("<a:") + n + ">" + (v >= 0 ? "<a:spcPct val=\"" + N(std::min(v, 13200) * 1000) + "\"/>" : "<a:spcPts val=\"" + N(std::min(158400, (int)std::lround(-v * 12.5))) + "\"/>") + "</a:" + n + ">"; };
    if (f.m & 0x1000 && f.line) x += gap("lnSpc", f.line);
    if (f.m & 0x2000) x += gap("spcBef", f.before);
    if (f.m & 0x4000) x += gap("spcAft", f.after);
    bool on = f.m & 1 ? f.flags & 1 : base && base->p.m & 1 ? base->p.flags & 1 : false;
    if (f.m & 4 && f.flags & 4 && f.m & 0x20 && f.color >> 24 != 0xFF) x += "<a:buClr>" + Color(f.color, false) + "</a:buClr>";
    if (f.m & 8 && f.flags & 8 && f.m & 0x40) { if (f.size >= 25 && f.size <= 400) x += "<a:buSzPct val=\"" + N(f.size * 1000) + "\"/>"; else if (f.size < 0) x += "<a:buSzPts val=\"" + N(std::min(4000, -f.size) * 100) + "\"/>"; }
    if (f.m & 2 && f.flags & 2 && f.m & 0x10 && !FontName(f.font).empty()) x += "<a:buFont typeface=\"" + Esc(FontName(f.font)) + "\"/>";
    static const char* kinds[] = {"alphaLcPeriod", "alphaUcPeriod", "arabicParenR", "arabicPeriod", "romanLcParenBoth", "romanLcParenR", "romanLcPeriod", "romanUcPeriod", "alphaLcParenBoth", "alphaLcParenR", "alphaUcParenBoth", "alphaUcParenR", "arabicParenBoth", "arabicPlain", "romanUcParenBoth", "romanUcParenR"};
    if (num && num->scheme >= 0 && on) x += std::string("<a:buAutoNum type=\"") + kinds[num->scheme < 16 ? num->scheme : 3] + "\"" + (num->start > 1 ? " startAt=\"" + N(num->start) + "\"" : "") + "/>";
    else if (f.m & 1 && !(f.flags & 1)) x += "<a:buNone/>";
    else if ((f.m & 0x80 || (style && f.m & 1) || full_) && on) { int ch = f.m & 0x80 ? f.ch : base ? base->p.ch : 0x2022; std::string t; Utf8(t, ch >= 0x20 && (ch < 0xD800 || ch >= 0xE000) ? ch : 0x2022); x += "<a:buChar char=\"" + Esc(t) + "\"/>"; }
    if (!f.tabs.empty()) { x += "<a:tabLst>"; static const char* al[4] = {"l", "ctr", "r", "dec"}; for (size_t i = 0; i < f.tabs.size() && i < 32; ++i) x += "<a:tab pos=\"" + N(Emu(f.tabs[i].first)) + "\" algn=\"" + al[f.tabs[i].second & 3] + "\"/>"; x += "</a:tabLst>"; }
    if (style) x += CProps(c, "a:defRPr", "", nullptr, true);
    if (a.empty() && x.empty()) return "";
    return "<" + tag + a + (x.empty() ? "/>" : ">" + x + "</" + tag + ">");
}
std::string Show::LinkXml(const Text::Link& l) {
    if (what_ == 2 && page_ == nullptr) return "";
    if (l.action == 3 || (l.action == 4 && l.kind <= 3)) {
        int j = l.action == 3 ? l.jump : l.kind == 0 ? 1 : l.kind == 1 ? 2 : l.kind == 2 ? 3 : 4;
        static const char* to[7] = {"", "nextslide", "previousslide", "firstslide", "lastslide", "lastslideviewed", "endshow"};
        if (j > 0 && j < 7) return std::string("<a:hlinkClick r:id=\"\" action=\"ppaction://hlinkshowjump?jump=") + to[j] + "\"/>";
        return "";
    }
    if (l.action == 1 || l.action == 2) { out_.Lose(l.action == 1 ? "the macros that a click started" : "the programs that a click started"); return ""; }
    auto i = links_.find(l.id);
    if (l.action != 4 || i == links_.end()) return "";
    std::string to = i->second.first, loc = i->second.second;
    if (l.kind == 7 || (to.empty() && !loc.empty())) {
        uint32_t id = (uint32_t)strtoul(loc.c_str(), nullptr, 10);
        for (size_t k = 0; k < slides_.size(); ++k) if (slides_[k].id == id) return "<a:hlinkClick r:id=\"" + RelId(*page_, "slide", (what_ == 0 ? "slide" : "../slides/slide") + N(k + 1) + ".xml", false) + "\" action=\"ppaction://hlinksldjump\"/>";
        return "";
    }
    if (to.empty()) return "";
    std::string t;
    for (char c : to) { if (c == ' ') t += "%20"; else if (c == '\\' && to.compare(0, 7, "mailto:")) t += '/'; else if (c != '\r' && c != '\n') t += c; }
    if (!loc.empty() && t.find('#') == std::string::npos) t += "#" + loc;
    return "<a:hlinkClick r:id=\"" + RelId(*page_, "hyperlink", t, true) + "\"/>";
}

std::string Show::Body(const Text& t, const Shape& s, bool cell) {
    std::string x;
    size_t n = t.s.size(), pi = 0, ci = 0, pe = t.p.empty() ? (size_t)-1 : t.p[0].n, ce = t.c.empty() ? (size_t)-1 : t.c[0].n;
    static const PF noP;
    static const CF noC;
    (void)s; (void)cell;
    for (size_t a = 0; a <= n;) {
        size_t e = a;
        while (e < n && t.s[e] != 0x0D) ++e;
        while (a >= pe && pi + 1 < t.p.size()) pe += t.p[++pi].n;
        bool hasP = pi < t.p.size() && a < pe;
        int level = hasP ? t.p[pi].level : 0;
        PF f = hasP ? t.p[pi].f : noP;
        Under(f, t.ruler[level]);
        Level base = Eff(m_, t.type, level);
        if (full_) Under(f, base.p);                       // a text of a title or a list that is no placeholder says all by itself
        std::string runs;
        CF last;
        const Num9* num = nullptr;
        bool first = true;
        for (size_t k = a; k <= e;) {
            while (k >= ce && ci + 1 < t.c.size()) ce += t.c[++ci].n;
            const CF& c = ci < t.c.size() && k < ce ? t.c[ci].f : noC;
            CF whole = c;
            if (full_) Under(whole, base.c);
            last = whole;
            if (first) { size_t r = c.style >> 10 & 15; if (r < t.nums.size() && t.nums[r].scheme >= 0) num = &t.nums[r]; first = false; }
            if (k == e) break;
            size_t to = std::min(e, std::max(k + 1, ce == (size_t)-1 || ci >= t.c.size() || k >= ce ? e : ce));
            std::string link;
            for (auto& l : t.links) { if (l.a <= k && k < l.b) { to = std::min(to, l.b); link = LinkXml(l); } else if (l.a > k) to = std::min(to, l.a); }
            for (auto& q : t.fields) { if (q.first == k) to = k + 1; else if (q.first > k) to = std::min(to, q.first); }
            if (t.s[k] == 0x0B) to = k + 1; else for (size_t q = k; q < to; ++q) if (t.s[q] == 0x0B) { to = q; break; }
            // letters of the Symbol font become the signs themselves, in a usual font
            bool odd = t.s[k] >= 0xF000 && t.s[k] <= 0xF0FF;
            std::string face = c.m & 0x800000 ? FontName(c.sym) : "";
            if (face != "Symbol" && face != "Wingdings") face = c.m & 0x10000 ? FontName(c.font) : "";
            CF cc = whole;
            if (odd && SignOf(face, t.s[k])) { cc.m &= ~0x800000u; if (c.m & 0x10000 && FontName(c.font) == face) cc.m &= ~0x10000u; }
            std::string pr = CProps(cc, "a:rPr", link, &base, false);
            auto fi = t.fields.find(k);
            if (t.s[k] == 0x0B) runs += "<a:br>" + pr + "</a:br>";
            else if (fi != t.fields.end() && fi->second <= 2) runs += std::string("<a:fld id=\"{0B1D9C7E-5B0B-4E0A-9C53-") + (fi->second == 1 ? "6A2F1D3C4B5A" : "6A2F1D3C4B5B") + "}\" type=\"" + (fi->second == 1 ? "slidenum" : "datetime1") + "\">" + pr + "<a:t>" + (fi->second == 1 ? N((page_ && !slides_.empty() && page_ >= &slides_[0] && page_ <= &slides_.back() ? (int)(page_ - &slides_[0]) : 0) + first_) : Today()) + "</a:t></a:fld>";
            else {
                std::string w;
                if (fi != t.fields.end()) { const Hf& h = page_ && page_->hf.any ? page_->hf : hf_; w = fi->second != 4 ? "" : h.footer.empty() ? hf_.footer : h.footer; }
                else for (size_t q = k; q < to; ++q) {
                    uint32_t ch = t.s[q];
                    if (ch >= 0xD800 && ch < 0xDC00 && q + 1 < to && t.s[q + 1] >= 0xDC00 && t.s[q + 1] < 0xE000) { ch = 0x10000 + ((ch - 0xD800) << 10) + (t.s[++q] - 0xDC00); }
                    uint32_t sign = ch >= 0xF000 && ch <= 0xF0FF ? SignOf(face, ch) : 0;
                    if (sign) Utf8(w, sign); else if (ch >= 0x20 || ch == 9) Utf8(w, ch);
                }
                if (!w.empty()) runs += "<a:r>" + pr + "<a:t>" + Esc(w) + "</a:t></a:r>";
            }
            k = to;
        }
        if (num && num->scheme >= 0 && !(f.m & 1) && !(base.p.flags & 1)) num = nullptr;
        x += "<a:p>" + PProps(f, noC, level, "a:pPr", num, &base, false) + runs + CProps(last, "a:endParaRPr", "", nullptr, false) + "</a:p>";
        if (e >= n) break;
        a = e + 1;
    }
    return x;
}

// ---------------------------------------------------------------- shapes
std::string Show::Place(const Shape& s, const char* tag, bool inside) const {
    auto u = [&](double v) { return N(inside ? (long long)v : (long long)Emu((int)v)); };
    int32_t turn = s.p.Has(4) ? (int32_t)s.p.Get(4) : 0;
    double deg = std::fmod(turn / 65536.0, 360.0);
    if (deg < 0) deg += 360;
    std::string x = std::string("<") + tag + (deg > 0.01 ? " rot=\"" + N((long long)(deg * 60000)) + "\"" : "") + (s.flags & 0x40 ? " flipH=\"1\"" : "") + (s.flags & 0x80 ? " flipV=\"1\"" : "") + "><a:off x=\"" + u(s.x) + "\" y=\"" + u(s.y) + "\"/><a:ext cx=\"" + u(std::max(0.0, s.w)) + "\" cy=\"" + u(std::max(0.0, s.h)) + "\"/>";
    if (s.group) x += "<a:chOff x=\"" + N((long long)s.in[0]) + "\" y=\"" + N((long long)s.in[1]) + "\"/><a:chExt cx=\"" + N((long long)std::max(1.0, s.in[2] - s.in[0])) + "\" cy=\"" + N((long long)std::max(1.0, s.in[3] - s.in[1])) + "\"/>";
    return x + "</" + tag + ">";
}
std::string Show::TableXml(Shape& s) {
    std::vector<double> xs, ys;
    std::vector<Shape*> cells;
    double fx = (s.in[2] - s.in[0]) ? s.w / (s.in[2] - s.in[0]) : 1, fy = (s.in[3] - s.in[1]) ? s.h / (s.in[3] - s.in[1]) : 1;
    for (auto& k : s.kids) if (k.type != 20 && !k.group) { cells.push_back(&k); xs.push_back(k.x); xs.push_back(k.x + k.w); ys.push_back(k.y); ys.push_back(k.y + k.h); }
    if (cells.empty()) return "";
    auto tidy = [](std::vector<double>& v) { std::sort(v.begin(), v.end()); std::vector<double> o; for (double d : v) if (o.empty() || d - o.back() > 3) o.push_back(d); v = o; };
    tidy(xs); tidy(ys);
    if (xs.size() < 2 || ys.size() < 2 || xs.size() > 200 || ys.size() > 500) return "";
    auto at = [](const std::vector<double>& v, double d) { size_t b = 0; for (size_t i = 0; i < v.size(); ++i) if (std::fabs(v[i] - d) < std::fabs(v[b] - d)) b = i; return b; };
    size_t C = xs.size() - 1, R = ys.size() - 1;
    std::vector<Shape*> g(C * R, nullptr);
    std::map<Shape*, std::array<size_t, 4>> span;
    for (auto* k : cells) {
        size_t c0 = std::min(C - 1, at(xs, k->x)), c1 = std::max(c0 + 1, at(xs, k->x + k->w)), r0 = std::min(R - 1, at(ys, k->y)), r1 = std::max(r0 + 1, at(ys, k->y + k->h));
        bool free = true;
        for (size_t r = r0; r < r1; ++r) for (size_t c = c0; c < c1; ++c) free = free && !g[r * C + c];
        if (!free) continue;
        for (size_t r = r0; r < r1; ++r) for (size_t c = c0; c < c1; ++c) g[r * C + c] = k;
        span[k] = {r0, c0, r1 - r0, c1 - c0};
    }
    ++ids_;
    std::string x = "<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr id=\"" + N(ids_) + "\" name=\"Table " + N(ids_) + "\"/><p:cNvGraphicFramePr><a:graphicFrameLocks noGrp=\"1\"/></p:cNvGraphicFramePr><p:nvPr/></p:nvGraphicFramePr>";
    bool grp = s.group;
    s.group = false;
    x += Place(s, "p:xfrm", false);
    s.group = grp;
    x += "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/table\"><a:tbl><a:tblPr firstRow=\"1\"/><a:tblGrid>";
    for (size_t c = 0; c < C; ++c) x += "<a:gridCol w=\"" + N(Emu((int)((xs[c + 1] - xs[c]) * fx))) + "\"/>";
    x += "</a:tblGrid>";
    for (size_t r = 0; r < R; ++r) {
        x += "<a:tr h=\"" + N(Emu((int)((ys[r + 1] - ys[r]) * fy))) + "\">";
        for (size_t c = 0; c < C; ++c) {
            Shape* k = g[r * C + c];
            if (!k) { x += "<a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p/></a:txBody><a:tcPr/></a:tc>"; continue; }
            auto& q = span[k];
            bool head = q[0] == r && q[1] == c;
            std::string a;
            if (head && q[2] > 1) a += " rowSpan=\"" + N(q[2]) + "\"";
            if (head && q[3] > 1) a += " gridSpan=\"" + N(q[3]) + "\"";
            if (c > q[1]) a += " hMerge=\"1\"";
            if (r > q[0]) a += " vMerge=\"1\"";
            Props p = k->p;
            std::string edge;
            for (auto& l : s.kids) if (l.type == 20 && head) {  // the lines round it
                static const char* nm[4] = {"a:lnL", "a:lnR", "a:lnT", "a:lnB"};
                (void)nm;
            }
            int an = k->p.Get(135, 0);
            x += "<a:tc" + a + "><a:txBody><a:bodyPr/><a:lstStyle/>" + (head ? Whole(k->text, *k) : std::string("<a:p/>")) + "</a:txBody><a:tcPr" + (an == 1 || an == 4 ? " anchor=\"ctr\"" : an == 2 || an == 5 ? " anchor=\"b\"" : "") + ">";
            // edges as the lines of the group draw them
            static const char* nm[4] = {"a:lnL", "a:lnR", "a:lnT", "a:lnB"};
            double X[4] = {k->x, k->x + k->w, k->x, k->x}, Y[4] = {k->y, k->y, k->y, k->y + k->h};
            for (int side = 0; side < 4; ++side) for (auto& l : s.kids) {
                if (l.type != 20) continue;
                bool up = l.w <= 3, flat = l.h <= 3;
                bool hit = side < 2 ? up && std::fabs(l.x - X[side]) <= 3 && l.y <= Y[side] + 3 && l.y + l.h >= k->y + k->h - 3 : flat && std::fabs(l.y - Y[side]) <= 3 && l.x <= X[side] + 3 && l.x + l.w >= k->x + k->w - 3;
                if (!hit) continue;
                std::string ln = Line(l.p, true);
                size_t e = ln.rfind("</a:ln>");
                edge += std::string("<") + nm[side] + ln.substr(5, e - 5) + "</" + nm[side] + ">";
                break;
            }
            x += edge + Fill(p, false, false) + "</a:tcPr></a:tc>";
        }
        x += "</a:tr>";
    }
    return x + "</a:tbl></a:graphicData></a:graphic></p:graphicFrame>";
}
std::string Show::Sp(Shape& s, bool inside, int& bodies) {
    std::string alt = s.p.Text(897), name = s.p.Text(896);
    while (!alt.empty() && !alt.back()) alt.pop_back();
    while (!name.empty() && !name.back()) name.pop_back();
    if (s.anim && what_ == 0) out_.Lose("the animations (everything on the slides stays)");
    if (s.p.Flag(959, 1, false)) return "";                // hidden
    auto head = [&](const char* kind) { ++ids_; std::string l = s.link.b ? LinkXml(s.link) : ""; return "<p:cNvPr id=\"" + N(ids_) + "\" name=\"" + (name.empty() ? std::string(kind) + " " + N(ids_) : Esc(name)) + "\"" + (alt.empty() ? "" : " descr=\"" + Esc(alt) + "\"") + (l.empty() ? "/>" : ">" + l + "</p:cNvPr>"); };
    if (s.group || !s.kids.empty()) {
        if (s.more.Get(927) & 1 && !inside) { std::string t = TableXml(s); if (!t.empty()) return t; }
        std::string x = "<p:grpSp><p:nvGrpSpPr>" + head("Group") + "<p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr>" + Place(s, "a:xfrm", inside) + "</p:grpSpPr>";
        for (auto& k : s.kids) x += Sp(k, true, bodies);
        return x + "</p:grpSp>";
    }
    Props p = s.p;
    size_t pib = s.p.Get(260);
    int ph = s.ph;
    if (pib) {
        Picture pic;
        if (pib <= blips_.size() && ReadBse(Bytes(blips_[pib - 1]), pics_, pic) && !pic.data.empty()) {
            if (s.obj >= 0) out_.Lose("the inside of embedded objects, such as charts, equations and sheets (their pictures stay)");
            std::string crop;
            static const int ids[4] = {258, 256, 259, 257};
            static const char* side[4] = {"l", "t", "r", "b"};
            for (int i = 0; i < 4; ++i) { int v = (int32_t)s.p.Get(ids[i], 0); if (v) crop += std::string(" ") + side[i] + "=\"" + N((long long)v * 100000 / 65536) + "\""; }
            std::string nv = head("Picture");
            Props q = s.p;
            return "<p:pic><p:nvPicPr>" + nv + "<p:cNvPicPr><a:picLocks noChangeAspect=\"1\"/></p:cNvPicPr><p:nvPr/></p:nvPicPr><p:blipFill><a:blip r:embed=\"" + RelId(*page_, "image", PicturePart(pic), false) + "\"" + (s.p.Has(263) && s.p.Get(263) < 0x1000000 ? "><a:clrChange><a:clrFrom><a:srgbClr val=\"" + Rgb(s.p.Get(263)) + "\"/></a:clrFrom><a:clrTo><a:srgbClr val=\"" + Rgb(s.p.Get(263)) + "\"><a:alpha val=\"0\"/></a:srgbClr></a:clrTo></a:clrChange></a:blip>" : std::string("/>")) + (crop.empty() ? "" : "<a:srcRect" + crop + "/>") + "<a:stretch><a:fillRect/></a:stretch></p:blipFill><p:spPr>" + Place(s, "a:xfrm", inside) + "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom>" + (s.p.Flag(511, 3, false) ? Line(q, false) : "") + "</p:spPr></p:pic>";
        }
        out_.Lose("some pictures that could not be read");
    }
    if (s.type == 20 || (s.type >= 32 && s.type <= 40)) {
        std::string nv = head("Line");
        return "<p:cxnSp><p:nvCxnSpPr>" + nv + "<p:cNvCxnSpPr/><p:nvPr/></p:nvCxnSpPr><p:spPr>" + Place(s, "a:xfrm", inside) + Geometry(s) + Line(p, true) + "</p:spPr></p:cxnSp>";
    }
    // placeholders
    std::string mark;
    int type = s.text.type;
    bool drawn = true;                                     // its own fill and line are written
    if (ph && !inside) {
        switch (ph) {
        case 1: case 13: case 17: mark = ph == 17 ? "type=\"title\" orient=\"vert\"" : "type=\"title\""; type = 0; break;
        case 3: case 15: mark = "type=\"ctrTitle\""; type = 6; break;
        case 4: case 16: mark = "type=\"subTitle\" idx=\"1\""; type = 5; break;
        case 5: case 11: mark = what_ == 3 ? "type=\"sldImg\"" : ""; break;
        case 6: case 12: mark = what_ == 3 ? "type=\"body\" idx=\"1\"" : ""; type = 2; break;
        case 7: mark = "type=\"dt\" sz=\"quarter\" idx=\"10\""; break;
        case 9: mark = "type=\"ftr\" sz=\"quarter\" idx=\"11\""; break;
        case 8: mark = "type=\"sldNum\" sz=\"quarter\" idx=\"12\""; break;
        case 10: mark = ""; break;
        case 2: case 14: case 18: case 19: case 20: case 21: case 22: case 23: case 24: case 25: case 26:
            ++bodies;
            if (what_ == 1) mark = "type=\"body\" idx=\"1\"";
            else if (bodies <= 2) mark = (ph == 14 && page_ && page_->layout == "obj" ? std::string("idx=\"") : std::string("idx=\"")) + N(bodies) + "\"" + (ph == 18 ? " orient=\"vert\"" : "");
            break;
        default: mark = "";
        }
        if (what_ == 2 && (ph == 1 || ph == 2)) mark = ph == 1 ? "type=\"title\"" : mark;
        drawn = what_ == 1;
    }
    Text t = s.text;
    std::string art = s.p.Text(192);
    while (!art.empty() && !art.back()) art.pop_back();
    if (t.s.empty() && !art.empty()) { t = Text(); t.type = 4; t.has = true; std::string u = To16(art); for (size_t i = 0; i + 1 < u.size(); i += 2) t.s.push_back((uint16_t)((uint8_t)u[i] | (uint8_t)u[i + 1] << 8)); for (auto& c : t.s) if (c == 10) c = 13; }
    std::string nv = head(ph == 13 || ph == 15 || ph == 1 || ph == 3 ? "Title" : ph ? "Placeholder" : s.type == 202 ? "TextBox" : "Shape"), x;
    x = "<p:sp><p:nvSpPr>" + nv + "<p:cNvSpPr" + (s.type == 202 && mark.empty() ? " txBox=\"1\"" : "") + (mark.empty() ? "/>" : "><a:spLocks noGrp=\"1\"/></p:cNvSpPr>") + (mark.empty() ? "<p:nvPr/>" : "<p:nvPr><p:ph " + mark + "/></p:nvPr>") + "</p:nvSpPr><p:spPr>";
    if (s.placed) x += Place(s, "a:xfrm", inside);
    x += mark.empty() || s.type != 1 ? Geometry(s) : what_ == 1 ? "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom>" : "";
    bool isArt = s.type >= 136 && s.type <= 175 && !art.empty();
    if (mark.empty() || drawn) { Props q = p; x += isArt ? "<a:noFill/><a:ln><a:noFill/></a:ln>" : Fill(q, mark.empty() && s.type != 202, false) + Line(q, mark.empty() && s.type != 202); }
    else { if (s.p.Has(447) && s.p.Get(447) >> 20 & 1) x += Fill(s.p, false, false); if (s.p.Has(511) && s.p.Get(511) >> 19 & 1) x += Line(s.p, false); }
    x += "</p:spPr>";
    if (mark.find("sldImg") != std::string::npos) return x + "</p:sp>";
    // text
    std::string b = "<a:bodyPr";
    static const int margin[4] = {129, 130, 131, 132};
    static const char* mn[4] = {"lIns", "tIns", "rIns", "bIns"};
    for (int i = 0; i < 4; ++i) if (s.p.Has(margin[i])) b += std::string(" ") + mn[i] + "=\"" + N(std::max(0, std::min(51206400, (int32_t)s.p.Get(margin[i])))) + "\"";
    if (s.p.Has(133)) b += s.p.Get(133) == 2 ? " wrap=\"none\"" : " wrap=\"square\"";
    int flow = s.p.Get(136, 0);
    if (flow == 1 || flow == 3 || flow == 5) b += " vert=\"vert\""; else if (flow == 2) b += " vert=\"vert270\"";
    int an = s.p.Get(135, 0);
    if (s.p.Has(135) || mark.empty()) b += std::string(" anchor=\"") + (an == 1 || an == 4 ? "ctr" : an == 2 || an == 5 ? "b" : "t") + "\"" + (an >= 3 && an <= 5 ? " anchorCtr=\"1\"" : "");
    b += s.p.Flag(191, 1, false) && s.type == 202 ? "><a:spAutoFit/></a:bodyPr>" : "/>";
    if (what_ == 1 && ph >= 7 && ph <= 9) {}
    std::string list;
    if (what_ == 2) for (int l = 0; l < 5; ++l) {          // what the title slide says otherwise than the master
        if ((type != 5 && type != 6) || !m_->t[type].any || (type == 6 && l)) break;
        Level e = Eff(m_, type, l);
        list += PProps(e.p, e.c, l, "a:lvl" + N(l + 1) + "pPr", nullptr, nullptr, true);
    }
    if (t.type == 4 && mark.empty() && t.has) {            // plain text follows the "other" style of its master
        Level l = Eff(m_, 4, 0);
        (void)l;
    }
    t.type = type;
    full_ = mark.empty() && what_ != 3;
    // the texts of a master are only examples, but they show the levels
    x += "<p:txBody>" + b + (list.empty() ? "<a:lstStyle/>" : "<a:lstStyle>" + list + "</a:lstStyle>");
    if (what_ == 2 && t.s.empty()) x += "<a:p/>";
    else x += Body(t, s, false);
    full_ = false;
    return x + "</p:txBody></p:sp>";
}
std::string Show::Back(Page& p) {
    if (!p.hasBack) return "";
    std::string f = Fill(p.back.p, true, true);
    return "<p:bg><p:bgPr>" + f + "<a:effectLst/></p:bgPr></p:bg>";
}
std::string Show::Tree(Page& p, bool) {
    page_ = &p;
    ids_ = 1;
    int bodies = 0;
    std::string x = "<p:cSld>" + (what_ == 0 && p.flags & 4 ? std::string() : Back(p)) + "<p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>";
    bool foot[3] = {false, false, false};
    for (auto& s : p.s) { if (s.ph >= 7 && s.ph <= 9) foot[s.ph - 7] = true; x += Sp(s, false, bodies); }
    if (what_ == 0) {                                      // date, number and footer that the master draws
        Hf h = p.hf.any ? p.hf : hf_;
        if (h.footer.empty()) h.footer = hf_.footer;
        if (h.when.empty()) h.when = hf_.when;
        bool hide = titleOff_ && p.layout == "title" && !p.hf.any;
        auto add = [&](int kind, const std::string& body) {
            Shape* m = nullptr;
            for (auto& q : masters_) if (m_ == &q) m = Find(const_cast<Master&>(q), {kind});
            if (!m || foot[kind - 7] || hide) return;
            static const char* mark[3] = {"type=\"dt\" sz=\"quarter\" idx=\"10\"", "type=\"sldNum\" sz=\"quarter\" idx=\"12\"", "type=\"ftr\" sz=\"quarter\" idx=\"11\""};
            ++ids_;
            x += "<p:sp><p:nvSpPr><p:cNvPr id=\"" + N(ids_) + "\" name=\"Placeholder " + N(ids_) + "\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph " + mark[kind - 7] + "/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/><a:p>" + body + "</a:p></p:txBody></p:sp>";
        };
        if (h.date) add(7, h.now ? std::string("<a:fld id=\"{0B1D9C7E-5B0B-4E0A-9C53-6A2F1D3C4B5B}\" type=\"datetime1\"><a:rPr/><a:t>" + Today() + "</a:t></a:fld>") : h.when.empty() ? std::string() : "<a:r><a:rPr/><a:t>" + Esc(h.when) + "</a:t></a:r>");
        if (h.num) add(8, "<a:fld id=\"{0B1D9C7E-5B0B-4E0A-9C53-6A2F1D3C4B5A}\" type=\"slidenum\"><a:rPr/><a:t>" + N((int)(&p - &slides_[0]) + first_) + "</a:t></a:fld>");
        if (h.foot && !h.footer.empty()) add(9, "<a:r><a:rPr/><a:t>" + Esc(h.footer) + "</a:t></a:r>");
    }
    return x + "</p:spTree></p:cSld>";
}
void Show::Save(Page& p, const std::string& xml, const std::string& type) {
    out_.Add("ppt/" + p.part, std::string(kHead) + xml);
    size_t s = p.part.rfind('/');
    out_.Add("ppt/" + p.part.substr(0, s) + "/_rels" + p.part.substr(s) + ".rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + p.rels + "</Relationships>");
    types_ += "<Override PartName=\"/ppt/" + p.part + "\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml." + type + "+xml\"/>";
}
std::string Show::StylesXml(const Master& m) const {
    auto one = [&](const char* tag, int type) {
        std::string x = std::string("<p:") + tag + ">";
        for (int i = 0; i < (type == 0 ? 1 : 5); ++i) { Level l = Eff(&m, type, i); x += const_cast<Show*>(this)->PProps(l.p, l.c, i, "a:lvl" + N(i + 1) + "pPr", nullptr, nullptr, true); }
        return x + "</p:" + tag + ">";
    };
    return "<p:txStyles>" + one("titleStyle", 0) + one("bodyStyle", 1) + one("otherStyle", 4) + "</p:txStyles>";
}
void Show::Theme(const std::string& name, const Scheme& s, const std::string& major, const std::string& minor) {
    static const uint32_t plain[8] = {0xFFFFFF, 0, 0x808080, 0, 0xE3E0BB, 0x993333, 0x999900, 0x00CC99};
    auto c = [&](int i) { return "<a:srgbClr val=\"" + Rgb(s.any ? s.c[i] : plain[i]) + "\"/>"; };
    auto font = [&](const char* t, const std::string& f) { return std::string("<a:") + t + "><a:latin typeface=\"" + Esc(f.empty() ? "Arial" : f) + "\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/></a:" + t + ">"; };
    std::string ln = "<a:ln w=\"9525\"><a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill></a:ln>", ef = "<a:effectStyle><a:effectLst/></a:effectStyle>", fl = "<a:solidFill><a:schemeClr val=\"phClr\"/></a:solidFill>";
    out_.Add("ppt/theme/" + name, std::string(kHead) + "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"Design\"><a:themeElements><a:clrScheme name=\"Colors\"><a:dk1>" + c(1) + "</a:dk1><a:lt1>" + c(0) + "</a:lt1><a:dk2>" + c(3) + "</a:dk2><a:lt2>" + c(2) + "</a:lt2><a:accent1>" + c(4) + "</a:accent1><a:accent2>" + c(5) + "</a:accent2><a:accent3>" + c(0) + "</a:accent3><a:accent4>" + c(1) + "</a:accent4><a:accent5>" + c(4) + "</a:accent5><a:accent6>" + c(5) + "</a:accent6><a:hlink>" + c(6) + "</a:hlink><a:folHlink>" + c(7) + "</a:folHlink></a:clrScheme><a:fontScheme name=\"Fonts\">" + font("majorFont", major) + font("minorFont", minor) + "</a:fontScheme><a:fmtScheme name=\"Formats\"><a:fillStyleLst>" + fl + fl + fl + "</a:fillStyleLst><a:lnStyleLst>" + ln + ln + ln + "</a:lnStyleLst><a:effectStyleLst>" + ef + ef + ef + "</a:effectStyleLst><a:bgFillStyleLst>" + fl + fl + fl + "</a:bgFillStyleLst></a:fmtScheme></a:themeElements></a:theme>");
    types_ += "<Override PartName=\"/ppt/theme/" + name + "\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>";
}
const char* kMap = "<p:clrMap bg1=\"lt1\" tx1=\"dk1\" bg2=\"lt2\" tx2=\"dk2\" accent1=\"accent1\" accent2=\"accent2\" accent3=\"accent3\" accent4=\"accent4\" accent5=\"accent5\" accent6=\"accent6\" hlink=\"hlink\" folHlink=\"folHlink\"/>";

void Show::MasterParts(Master& m, int index) {
    static const struct { const char *type, *name; } kinds[6] = {{"title", "Title Slide"}, {"obj", "Title and Content"}, {"twoObj", "Two Content"}, {"titleOnly", "Title Only"}, {"blank", "Blank"}, {"objOnly", "Content Only"}};
    m.number = index;
    m.part = "slideMasters/slideMaster" + N(index + 1) + ".xml";
    m_ = &m;
    own_ = false;
    what_ = 1;
    Theme("theme" + N(index + 1) + ".xml", m.scheme, FontName(Eff(&m, 0, 0).c.font), FontName(Eff(&m, 1, 0).c.font));
    std::string tree = Tree(m, false), ids;
    Shape title, body;
    title.x = w_ * 0.075; title.y = h_ * 0.09; title.w = w_ * 0.85; title.h = h_ * 0.16; title.placed = true;
    body.x = w_ * 0.075; body.y = h_ * 0.29; body.w = w_ * 0.85; body.h = h_ * 0.6; body.placed = true;
    if (Shape* t = Find(m, {1})) if (t->placed) { title.x = t->x; title.y = t->y; title.w = t->w; title.h = t->h; }
    if (Shape* t = Find(m, {2})) if (t->placed) { body.x = t->x; body.y = t->y; body.w = t->w; body.h = t->h; }
    title.ph = 1; body.ph = 14; title.type = body.type = 1; title.text.type = 0; body.text.type = 1;
    Master* cover = nullptr;
    for (auto& q : masters_) if (q.title && q.master == m.id) cover = &q;
    for (int k = 0; k < 6; ++k) {
        Page g;
        what_ = 2;
        g.part = "slideLayouts/slideLayout" + N(index * 6 + k + 1) + ".xml";
        g.layout = kinds[k].type;
        g.scheme = m.scheme;
        bool hide = false;
        if (k == 0 && cover) {
            g.s = cover->s; g.back = cover->back; g.hasBack = cover->hasBack && !(cover->flags & 4);
            hide = !(cover->flags & 1);
            if (!(cover->flags & 2)) { own_ = true; g.scheme = cover->scheme; }
            for (auto& s : g.s) { if (s.ph == 1) s.ph = 15; if (s.ph == 2) s.ph = 16; if (s.ph == 3) s.ph = 15; if (s.ph == 4) s.ph = 16; }
        } else if (k == 0) {
            Shape a = title, b = body;
            a.ph = 15; b.ph = 16; a.y = h_ * 0.31; a.h = h_ * 0.2; b.y = h_ * 0.57; b.h = h_ * 0.25;
            g.s = {a, b};
        } else if (k == 1) g.s = {title, body};
        else if (k == 2) { Shape a = body, b = body; a.w = body.w * 0.49; b.w = a.w; b.x = body.x + body.w - b.w; g.s = {title, a, b}; }
        else if (k == 3) g.s = {title};
        else if (k == 5) g.s = {body};
        std::string x = "<p:sldLayout" + std::string(kSpaces) + " type=\"" + kinds[k].type + "\" preserve=\"1\"" + (hide ? " showMasterSp=\"0\"" : "") + ">";
        std::string t = Tree(g, true);
        t.replace(0, 7, std::string("<p:cSld name=\"") + kinds[k].name + "\">");
        own_ = false;
        RelId(g, "slideMaster", "../" + m.part, false);
        Save(g, x + t + "<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sldLayout>", "slideLayout");
        ids += "<p:sldLayoutId id=\"" + N(2147483649LL + index * 7 + k + 1) + "\" r:id=\"" + RelId(m, "slideLayout", "../" + g.part, false) + "\"/>";
    }
    RelId(m, "theme", "../theme/theme" + N(index + 1) + ".xml", false);
    Save(m, "<p:sldMaster" + std::string(kSpaces) + ">" + tree + kMap + "<p:sldLayoutIdLst>" + ids + "</p:sldLayoutIdLst>" + StylesXml(m) + "</p:sldMaster>", "slideMaster");
}
static std::string Turn(const Page& p) {  // the change from the slide before
    static const std::map<int, const char*> k = {{0, "cut"}, {1, "random"}, {2, "blinds"}, {3, "checker"}, {4, "cover"}, {5, "dissolve"}, {6, "fade"}, {7, "pull"}, {8, "randomBar"}, {9, "strips"}, {10, "wipe"}, {11, "zoom"}, {13, "split"}, {17, "diamond"}, {18, "plus"}, {19, "wedge"}, {20, "push"}, {21, "comb"}, {22, "newsflash"}, {23, "fade"}, {26, "wheel"}, {27, "circle"}};
    if (p.effect < 0) return "";
    auto i = k.find(p.effect);
    bool alone = p.sinfo & 0x400;
    if ((i == k.end() || (p.effect == 0 && !p.dir)) && !alone) return "";
    static const char* sp[3] = {"slow", "med", "fast"};
    std::string x = std::string("<p:transition spd=\"") + sp[p.speed < 3 ? p.speed : 2] + "\"" + (p.sinfo & 1 ? "" : " advClick=\"0\"") + (alone ? " advTm=\"" + N(std::max(0, p.wait)) + "\"" : "");
    return x + (i == k.end() || p.effect == 0 ? "/>" : std::string("><p:") + i->second + "/></p:transition>");
}

// ---------------------------------------------------------------- the whole
bool Show::Go(const std::string& password) {
    if (!file_.Read("PowerPoint Document", s_)) { out_.error = file_.Has("PP40") || file_.Has("PP95") ? "It was made by a PowerPoint older than PowerPoint 97. Open it in PowerPoint and save it as a PowerPoint Presentation (.pptx)." : "It is not a PowerPoint presentation, or it is damaged."; return false; }
    file_.Read("Pictures", pics_);
    if (!Persist(password)) return false;
    ArtRec r;
    Bytes d = At(0xFFFFFFFF, r);
    if (r.type != 0x03E8) { out_.error = "Its slides could not be found. It may be damaged."; return false; }
    Document(d);
    if (masters_.empty() || std::all_of(masters_.begin(), masters_.end(), [](const Master& m) { return m.title; })) masters_.insert(masters_.begin(), Master());
    int index = 0;
    std::string ids, slideIds, notesPart, rels;
    Page pres;
    for (auto& m : masters_) if (!m.title) { MasterParts(m, index); ids += "<p:sldMasterId id=\"" + N(2147483648LL + 100000 + index) + "\" r:id=\"" + RelId(pres, "slideMaster", m.part, false) + "\"/>"; ++index; }
    // the numbers of masters and layouts may not meet
    int themes = index;
    std::map<uint32_t, Page*> noteAt;
    for (auto& g : notes_) noteAt[g.id] = &g;
    bool notes = false;
    std::vector<std::pair<std::string, std::string>> who;
    std::map<std::string, int> count;
    for (size_t i = 0; i < slides_.size(); ++i) {
        Page& g = slides_[i];
        const Master *m = nullptr, *t = nullptr;
        for (auto& q : masters_) if (q.id == g.master) { if (q.title) t = &q; else m = &q; }
        if (t) for (auto& q : masters_) if (!q.title && q.id == t->master) m = &q;
        if (!m) for (auto& q : masters_) if (!q.title) { m = &q; break; }
        int bodies = 0, titles = 0;
        bool cover = t != nullptr;
        for (auto& s : g.s) { if (s.ph == 13 || s.ph == 17) ++titles; if (s.ph == 15) { ++titles; cover = true; } if (s.ph == 14 || (s.ph >= 18 && s.ph <= 26)) ++bodies; if (s.ph == 16) cover = true; }
        int k = cover ? 0 : bodies > 1 ? 2 : bodies ? titles ? 1 : 5 : titles ? 3 : 4;
        static const char* kind[6] = {"title", "obj", "twoObj", "titleOnly", "blank", "objOnly"};
        g.layout = kind[k];
        if (k == 0) for (auto& s : g.s) if (s.ph == 13) s.ph = 15;
        g.part = "slides/slide" + N(i + 1) + ".xml";
        m_ = m;
        what_ = 0;
        const Scheme& ms = t ? t->scheme : m->scheme;
        own_ = g.scheme.any && !(g.flags & 2) && (!ms.any || ms.c != g.scheme.c);
        RelId(g, "slideLayout", "../slideLayouts/slideLayout" + N(m->number * 6 + k + 1) + ".xml", false);
        std::string x = "<p:sld" + std::string(kSpaces) + (g.sinfo & 4 ? " show=\"0\"" : "") + (g.flags & 1 ? "" : " showMasterSp=\"0\"") + ">" + Tree(g, false) + "<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr>" + Turn(g) + "</p:sld>";
        own_ = false;
        auto n = noteAt.find(g.notes);
        if (g.notes && n != noteAt.end()) {
            Page& q = *n->second;
            bool any = false;
            for (auto& s : q.s) any = any || !s.text.s.empty() || s.p.Get(260);
            if (any && q.part.empty()) {
                notes = true;
                q.part = "notesSlides/notesSlide" + N(i + 1) + ".xml";
                RelId(g, "notesSlide", "../" + q.part, false);
                what_ = 3;
                RelId(q, "notesMaster", "../notesMasters/notesMaster1.xml", false);
                RelId(q, "slide", "../" + g.part, false);
                std::string y = "<p:notes" + std::string(kSpaces) + ">" + Tree(q, false) + "<p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>";
                Save(q, y, "notesSlide");
            }
        }
        if (!g.says.empty()) {
            std::string c;
            for (auto& s : g.says) {
                size_t a = 0;
                while (a < who.size() && who[a].first != s.who) ++a;
                if (a == who.size()) who.push_back({s.who, s.ini});
                c += "<p:cm authorId=\"" + N(a) + "\" dt=\"" + s.when + "\" idx=\"" + N(++count[s.who]) + "\"><p:pos x=\"" + N(s.x) + "\" y=\"" + N(s.y) + "\"/><p:text>" + Esc(s.text) + "</p:text></p:cm>";
            }
            std::string name = "comments/comment" + N(i + 1) + ".xml";
            out_.Add("ppt/" + name, std::string(kHead) + "<p:cmLst" + kSpaces + ">" + c + "</p:cmLst>");
            types_ += "<Override PartName=\"/ppt/" + name + "\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.comments+xml\"/>";
            RelId(g, "comments", "../" + name, false);
        }
        Save(g, x, "slide");
        slideIds += "<p:sldId id=\"" + N(256 + i) + "\" r:id=\"" + RelId(pres, "slide", g.part, false) + "\"/>";
    }
    if (notes) {
        std::string t = "theme" + N(themes + 1) + ".xml";
        Theme(t, Scheme(), "", "");
        Page q;
        q.part = "notesMasters/notesMaster1.xml";
        RelId(q, "theme", "../theme/" + t, false);
        long long W = Emu(nw_), H = Emu(nh_), iw = W * 2 / 3, ih = iw * h_ / w_;
        auto sp = [&](int id, const char* name, const char* ph, long long x, long long y, long long w, long long h, bool text) { return "<p:sp><p:nvSpPr><p:cNvPr id=\"" + N(id) + "\" name=\"" + name + "\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph " + ph + "/></p:nvPr></p:nvSpPr><p:spPr><a:xfrm><a:off x=\"" + N(x) + "\" y=\"" + N(y) + "\"/><a:ext cx=\"" + N(w) + "\" cy=\"" + N(h) + "\"/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr>" + (text ? "<p:txBody><a:bodyPr/><a:lstStyle/><a:p/></p:txBody>" : "") + "</p:sp>"; };
        Save(q, "<p:notesMaster" + std::string(kSpaces) + "><p:cSld><p:bg><p:bgPr><a:solidFill><a:srgbClr val=\"FFFFFF\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr/>" + sp(2, "Slide Image", "type=\"sldImg\" idx=\"2\"", (W - iw) / 2, H / 13, iw, ih, false) + sp(3, "Notes", "type=\"body\" sz=\"quarter\" idx=\"1\"", W / 10, H / 2, W * 4 / 5, H * 9 / 20, true) + "</p:spTree></p:cSld>" + kMap + "<p:notesStyle><a:lvl1pPr><a:defRPr sz=\"1200\"><a:solidFill><a:schemeClr val=\"tx1\"/></a:solidFill><a:latin typeface=\"+mn-lt\"/></a:defRPr></a:lvl1pPr></p:notesStyle></p:notesMaster>", "notesMaster");
        notesPart = "<p:notesMasterIdLst><p:notesMasterId r:id=\"" + RelId(pres, "notesMaster", q.part, false) + "\"/></p:notesMasterIdLst>";
    }
    if (!who.empty()) {
        std::string a;
        for (size_t i = 0; i < who.size(); ++i) a += "<p:cmAuthor id=\"" + N(i) + "\" name=\"" + Esc(who[i].first) + "\" initials=\"" + Esc(who[i].second) + "\" lastIdx=\"" + N(count[who[i].first]) + "\" clrIdx=\"" + N(i) + "\"/>";
        out_.Add("ppt/commentAuthors.xml", std::string(kHead) + "<p:cmAuthorLst" + kSpaces + ">" + a + "</p:cmAuthorLst>");
        types_ += "<Override PartName=\"/ppt/commentAuthors.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.commentAuthors+xml\"/>";
        RelId(pres, "commentAuthors", "commentAuthors.xml", false);
    }
    std::string def = "<p:defaultTextStyle>";
    { Level l; Under(l.p, pdef_); Under(l.c, cdef_); m_ = nullptr; def += PProps(l.p, l.c, 0, "a:lvl1pPr", nullptr, nullptr, true); }
    def += "</p:defaultTextStyle>";
    out_.Add("ppt/presentation.xml", std::string(kHead) + "<p:presentation" + kSpaces + (first_ != 1 ? " firstSlideNum=\"" + N(first_) + "\"" : "") + (titleOff_ ? " showSpecialPlsOnTitleSld=\"0\"" : "") + "><p:sldMasterIdLst>" + ids + "</p:sldMasterIdLst>" + notesPart + (slideIds.empty() ? "" : "<p:sldIdLst>" + slideIds + "</p:sldIdLst>") + "<p:sldSz cx=\"" + N(std::max<int64_t>(914400, std::min<int64_t>(51206400, Emu(w_)))) + "\" cy=\"" + N(std::max<int64_t>(914400, std::min<int64_t>(51206400, Emu(h_)))) + "\"/><p:notesSz cx=\"" + N(Emu(nw_)) + "\" cy=\"" + N(Emu(nh_)) + "\"/>" + def + "</p:presentation>");
    out_.Add("ppt/_rels/presentation.xml.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + pres.rels + "</Relationships>");
    std::string core = CoreOf(file_), a, b;
    types_ += "<Override PartName=\"/ppt/presentation.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.presentationml.presentation.main+xml\"/>";
    for (size_t p = 0; p < types_.size();) { size_t e = types_.find("/>", p); if (e == std::string::npos) break; e += 2; (types_.compare(p, 8, "<Default") == 0 ? a : b) += types_.substr(p, e - p); p = e; }
    out_.Add("[Content_Types].xml", std::string(kHead) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>" + a + b + (core.empty() ? "" : "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>") + "</Types>");
    out_.Add("_rels/.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + kRel + "officeDocument\" Target=\"ppt/presentation.xml\"/>" + (core.empty() ? "" : "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/>") + "</Relationships>");
    if (!core.empty()) out_.Add("docProps/core.xml", core);
    size_t p = 0;
    while (NextArt(d, p, r)) if (r.type == 0x07D0) { size_t q = 0; ArtRec k; Bytes v = d.Part(r.at, r.len); while (NextArt(v, q, k)) if (k.type == 0x03FF && v.Part(k.at, k.len).U32(8 + 4)) out_.Lose("macros"); }
    return true;
}
}  // namespace

bool FromPpt(const Store& f, const std::string& password, Result& r) { return Show(f, r).Go(password); }

}  // namespace old
