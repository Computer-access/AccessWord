// The pages of a Word document as they go to the printer: lines, lists, tables, notes at the foot of the page,
// pictures, charts, headers and footers. The layout is Doc's own and does not use the Rich Edit.
#include "print.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

#include "chart.h"
#include "scripts.h"
#include "slidedraw.h"
#include "xml.h"

namespace {

struct Look {
    std::wstring font;
    int px = 0;
    uint8_t flags = 0;
    uint32_t color = 0;
    bool operator<(const Look& o) const { return std::tie(font, px, flags, color) < std::tie(o.font, o.px, o.flags, o.color); }
};
struct Face { HFONT f = nullptr; int asc = 0, desc = 0, lead = 0; };

struct Atom {                     // a piece of a line: a word, a space, a picture
    std::wstring t;
    int look = -1, w = 0, h = 0, up = 0, obj = -1;
    enum K { WORD, SPACE, TAB, BREAK } k = WORD;
    std::vector<int> notes;
};
struct Line {
    std::vector<Atom> a;
    int w = 0, asc = 0, desc = 0, lead = 0, before = 0, after = 0, left = 0, room = 0;
    double factor = 1;
    uint8_t align = AL_LEFT;
    bool last = false, heading = false;
    std::wstring sign;
    int signLook = -1, signX = 0;
    int Height() const { return before + (int)std::lround((asc + desc + lead) * factor) + after; }
};
struct Op {
    enum K { TEXT, RULE, BOX, OBJ } k = TEXT;
    int x = 0, y = 0, w = 0, h = 0, look = -1, obj = -1;
    std::wstring t;
};
struct Strip { uint8_t align = AL_LEFT; std::wstring t; };   // a paragraph of a header; \x01 page, \x02 pages

int Attribute(const std::string& xml, const char* element, const char* attr, int def) {
    XmlReader r(xml);
    XTok t;
    while (r.Next(t)) if (t.type == XTok::START && t.name == element) return t.Has(attr) ? ToInt(t.Attr(attr), def) : def;
    return def;
}
bool HasElement(const std::string& xml, const char* element) {
    XmlReader r(xml);
    XTok t;
    while (r.Next(t)) if (t.type == XTok::START && t.name == element) return true;
    return false;
}

class Pages {
public:
    Pages(const Document& doc, const RenderOptions& opt) : d(doc), o(opt) {}
    ~Pages() { for (auto& f : faces_) if (f.second.f) DeleteObject(f.second.f); }

    int Layout(HDC to, const Paper& paper) {
        dc = to;
        p = paper;
        nums = ComputeNumbers(d);
        // the sheet in the printer can be another one than that of the document: the margins stay
        left = p.X(d.page.left);
        top = p.Y(d.page.top);
        width = std::max(p.dx, p.w - left - p.X(d.page.right));
        bottom = p.h - p.Y(d.page.bottom);
        if (bottom < top + p.dy) bottom = p.h - top / 2;
        ReadStrips();
        New();
        bool again = false;
        for (size_t i = 0; i < d.blocks.size(); ++i) {
            const Block& b = d.blocks[i];
            if ((b.First().brBefore || again) && !Fresh()) New();
            again = false;
            if (b.isTable) PutTable(b.t);
            else {
                std::wstring sign = Sign(b.p);
                auto v = Break(b.p, width, sign, false);
                for (size_t k = 0; k < v.size(); ++k) {
                    // a heading stays with the text under it
                    int need = v[k].heading && k + 1 == v.size() && i + 1 < d.blocks.size() ? 3 * v[k].Height() : v[k].Height();
                    Need(need, v[k]);
                    Put(v[k], left, y);
                    y += v[k].Height();
                }
                again = b.p.brAfter || (!b.p.sectPr.empty() && b.p.sectNewPage);
            }
        }
        std::vector<int> ends;
        for (size_t i = 0; i < nums.note.size(); ++i) if (nums.note[i] && d.notes[i].endnote) ends.push_back((int)i);
        std::sort(ends.begin(), ends.end(), [&](int a, int b) { return nums.note[a] < nums.note[b]; });
        if (!ends.empty()) {
            if (y + p.Y(600) > bottom - foot) New();
            y += p.Y(200);
            page().push_back(Rule(left, y, width / 3));
            y += p.Y(80);
            for (int n : ends) for (auto& l : NoteLines(n)) { Need(l.Height(), l); Put(l, left, y); y += l.Height(); }
        }
        Feet();
        Heads();
        return (int)pages.size();
    }

    void Draw(HDC to, int n) {
        dc = to;
        SetTextAlign(dc, TA_BASELINE | TA_LEFT);
        for (auto& x : pages[n]) {
            if (x.k == Op::TEXT) {
                const Look& l = looks_[x.look];
                HGDIOBJ old = SelectObject(dc, face(x.look).f);
                SetTextColor(dc, RGB(l.color >> 16 & 0xFF, l.color >> 8 & 0xFF, l.color & 0xFF));
                TextOutW(dc, x.x, x.y, x.t.c_str(), (int)x.t.size());
                SelectObject(dc, old);
            } else if (x.k == Op::OBJ) Object(x);
            else {
                HPEN pen = CreatePen(PS_SOLID, std::max(1, p.dx / 144), RGB(0, 0, 0)), old = (HPEN)SelectObject(dc, pen);
                if (x.k == Op::RULE) { MoveToEx(dc, x.x, x.y, nullptr); LineTo(dc, x.x + x.w, x.y); }
                else {
                    HGDIOBJ b = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    Rectangle(dc, x.x, x.y, x.x + x.w + 1, x.y + x.h + 1);
                    SelectObject(dc, b);
                }
                SelectObject(dc, old);
                DeleteObject(pen);
            }
        }
        SetTextAlign(dc, TA_TOP | TA_LEFT);
    }

private:
    Document d;
    RenderOptions o;
    HDC dc = nullptr;
    Paper p;
    Numbers nums;
    int left = 0, top = 0, width = 0, bottom = 0, y = 0;
    int foot = 0;                 // height of the notes of this page
    std::vector<Line> notes_;
    std::set<int> noted_;
    std::vector<std::vector<Op>> pages;
    std::vector<Look> looks_;
    std::map<Look, int> lookAt_;
    std::map<int, Face> faces_;
    std::vector<Strip> head_, headFirst_, foot_, footFirst_;
    bool first_ = false;
    int number_[9] = {}, lastList_ = -1, lastNum_ = -1;

    std::vector<Op>& page() { return pages.back(); }
    bool Fresh() const { return y == top && foot == 0; }
    static Op Rule(int x, int y, int w) { Op r; r.k = Op::RULE; r.x = x; r.y = y; r.w = w; return r; }

    void New() {
        if (!pages.empty()) Feet();
        pages.emplace_back();
        y = top;
    }
    void Feet() {  // the notes, at the foot of the page
        if (notes_.empty()) return;
        int at = bottom - foot;
        page().push_back(Rule(left, at + p.Y(60), width / 3));
        at += p.Y(120);
        for (auto& l : notes_) { Put(l, left, at); at += l.Height(); }
        notes_.clear();
        foot = 0;
    }
    Face& face(int look) {
        Face& f = faces_[look];
        if (!f.f) {
            const Look& l = looks_[look];
            f.f = CreateFontW(-std::max(1, l.px), 0, 0, 0, l.flags & RF_BOLD ? FW_BOLD : FW_NORMAL, (l.flags & RF_ITALIC) != 0, (l.flags & RF_UNDERLINE) != 0, (l.flags & RF_STRIKE) != 0,
                              DEFAULT_CHARSET, OUT_TT_PRECIS, 0, PROOF_QUALITY, 0, l.font.substr(0, 31).c_str());
            HGDIOBJ old = SelectObject(dc, f.f);
            TEXTMETRICW m{};
            GetTextMetricsW(dc, &m);
            SelectObject(dc, old);
            f.asc = m.tmAscent;
            f.desc = m.tmDescent;
            f.lead = m.tmExternalLeading;
        }
        return f;
    }
    int look(const Look& l) {
        auto it = lookAt_.find(l);
        if (it != lookAt_.end()) return it->second;
        looks_.push_back(l);
        return lookAt_[l] = (int)looks_.size() - 1;
    }
    int Wide(const std::wstring& t, int lk) {
        HGDIOBJ old = SelectObject(dc, face(lk).f);
        SIZE z{0, 0};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z);
        SelectObject(dc, old);
        return z.cx;
    }
    Look Of(const Run& r, int halfPts, bool bold) {
        Look l;
        l.font = r.font >= 0 && r.font < (int)d.fonts.size() ? d.fonts[r.font] : o.font;
        double pt = (r.halfPts ? r.halfPts : halfPts) / 2.0;
        if (r.flags & (RF_SUPER | RF_SUB)) pt *= 0.65;
        l.px = (int)std::lround(pt * p.dy / 72);
        l.flags = r.flags & (RF_BOLD | RF_ITALIC | RF_UNDERLINE | RF_STRIKE);
        if (bold) l.flags |= RF_BOLD;
        l.color = r.color == kAutoColor ? 0 : r.color & 0xFFFFFF;
        if (!r.link.empty()) { l.flags |= RF_UNDERLINE; if (r.color == kAutoColor) l.color = kLinkColor; }
        return l;
    }

    std::wstring Sign(const Para& q) {  // the sign or number of a list
        if (q.list == LT_NONE) { lastList_ = -1; return L""; }
        int lv = std::min<int>(8, q.listLevel);
        if (q.list == LT_BULLET) { lastList_ = lv; return L"\x2022"; }
        bool goes = q.numId ? q.numId == lastNum_ : lastList_ >= 0;
        if (!goes) for (int& n : number_) n = 0;
        for (int i = lv + 1; i < 9; ++i) number_[i] = 0;
        int n = ++number_[lv];
        lastList_ = lv;
        lastNum_ = q.numId;
        if (lv % 3 == 1) { std::wstring s; for (int k = n; k > 0; k = (k - 1) / 26) s.insert(s.begin(), (wchar_t)(L'a' + (k - 1) % 26)); return s + L"."; }
        if (lv % 3 == 2) {
            static const struct { int v; const wchar_t* s; } r[] = {{100, L"c"}, {90, L"xc"}, {50, L"l"}, {40, L"xl"}, {10, L"x"}, {9, L"ix"}, {5, L"v"}, {4, L"iv"}, {1, L"i"}};
            std::wstring s;
            for (auto& x : r) for (; n >= x.v; n -= x.v) s += x.s;
            return s + L".";
        }
        return std::to_wstring(n) + L".";
    }

    bool ObjSize(const Obj& b, int room, int& w, int& h) {
        double cx = (double)b.cx, cy = (double)b.cy;
        if (cx <= 0 || cy <= 0) {
            XmlReader r(b.raw);
            XTok t;
            while (r.Next(t)) if (t.type == XTok::START && t.name == "wp:extent") { cx = strtod(std::string(t.Attr("cx")).c_str(), nullptr); cy = strtod(std::string(t.Attr("cy")).c_str(), nullptr); break; }
        }
        if (cx <= 0 || cy <= 0) { cx = b.kind == OK_CHART ? 5486400 : 2743200; cy = b.kind == OK_CHART ? 3200400 : 1828800; }
        double k = std::min(1.0, std::min(room / (cx / 914400 * p.dx), (bottom - top) * 0.92 / (cy / 914400 * p.dy)));
        w = std::max(1, (int)(cx / 914400 * p.dx * k));
        h = std::max(1, (int)(cy / 914400 * p.dy * k));
        return true;
    }

    std::vector<Line> Break(const Para& q, int full, const std::wstring& sign, bool tight, int size = 0, const std::wstring& label = L"") {
        std::vector<Line> out;
        int half = q.heading ? HeadingHalfPts(q.heading, o.halfPts) : size ? size : o.halfPts;
        std::vector<Atom> all;
        auto word = [&](const std::wstring& t, int lk, int up) {
            Atom a;
            a.t = t;
            a.look = lk;
            a.up = up;
            a.w = Wide(t, lk);
            all.push_back(a);
        };
        auto text = [&](const std::wstring& t, const Look& l, int up) {
            int lk = look(l);
            for (size_t i = 0; i < t.size();) {
                wchar_t c = t[i];
                if (c == L'\t' || c == L'\v' || c == L'\n' || c == L'\r') { Atom a; a.look = lk; a.k = c == L'\t' ? Atom::TAB : Atom::BREAK; if (c != L'\r') all.push_back(a); ++i; continue; }
                size_t e = i;
                while (e < t.size() && (t[e] == L' ') == (c == L' ') && t[e] != L'\t' && t[e] != L'\v' && t[e] != L'\n' && t[e] != L'\r') ++e;
                word(t.substr(i, e - i), lk, up);
                if (c == L' ') all.back().k = Atom::SPACE;
                i = e;
            }
        };
        if (!label.empty()) {
            Run r;
            r.flags = RF_SUPER;
            text(label, Of(r, half, false), (int)(half / 2.0 * p.dy / 72 * 0.35));
            text(L" ", Of(Run(), half, false), 0);
        }
        for (auto& r : q.runs) {
            if (r.kind == RK_TEXT) {
                int up = r.flags & RF_SUPER ? (int)((r.halfPts ? r.halfPts : half) / 2.0 * p.dy / 72 * 0.35) : r.flags & RF_SUB ? -(int)((r.halfPts ? r.halfPts : half) / 2.0 * p.dy / 72 * 0.14) : 0;
                text(r.text, Of(r, half, q.heading > 0), up);
            } else if (r.kind == RK_NOTE && r.ref >= 0 && r.ref < (int)d.notes.size()) {
                Run m;
                m.flags = RF_SUPER;
                word(NoteLabel(d, nums.note[r.ref], d.notes[r.ref].endnote), look(Of(m, half, q.heading > 0)), (int)(half / 2.0 * p.dy / 72 * 0.35));
                if (!d.notes[r.ref].endnote) all.back().notes.push_back(r.ref);
            } else if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)d.objs.size()) {
                const Obj& b = d.objs[r.ref];
                if (b.kind == OK_COMMENT) continue;
                if (b.kind == OK_EQUATION || b.kind == OK_TEXTBOX) { text(b.text, Of(Run(), half, false), 0); continue; }
                Atom a;
                a.obj = r.ref;
                a.look = look(Of(Run(), half, false));
                ObjSize(b, full - p.X(q.indLeft), a.w, a.h);
                all.push_back(a);
            }
        }
        int indent = p.X(q.indLeft), first = p.X(q.indFirst);
        if (!sign.empty() && q.indLeft == 0) { indent = p.X(360 * (std::min<int>(8, q.listLevel) + 1)); first = -p.X(360); }
        if (indent > full / 2) indent = full / 2;
        Line l;
        auto start = [&](bool one) {
            l = Line();
            l.align = q.align;
            l.heading = q.heading > 0;
            l.left = one && sign.empty() ? std::max(0, indent + first) : indent;
            l.room = std::max(p.dx / 4, full - l.left);
            l.factor = q.line > 0 ? q.line / 240.0 : tight ? 1 : 1.15;
            if (one && !sign.empty()) {
                Run r;
                for (auto& x : q.runs) if (x.kind == RK_TEXT) { r = x; break; }
                r.flags &= RF_BOLD;
                r.link.clear();
                l.sign = sign;
                l.signLook = look(Of(r, half, false));
                l.signX = std::max(0, indent + std::min(first, -Wide(sign, l.signLook) - p.X(60)));
            }
        };
        auto end = [&](bool last) {
            l.last = last;
            for (auto& a : l.a) {
                Face& f = face(a.look);
                l.asc = std::max(l.asc, a.obj >= 0 ? a.h : f.asc + a.up);
                l.desc = std::max(l.desc, f.desc - a.up);
                l.lead = std::max(l.lead, f.lead);
            }
            if (l.a.empty() || !l.asc) { Face& f = face(look(Of(q.runs.empty() ? Run() : q.runs[0], half, q.heading > 0))); l.asc = std::max(l.asc, f.asc); l.desc = std::max(l.desc, f.desc); }
            while (!l.a.empty() && l.a.back().k == Atom::SPACE) { l.w -= l.a.back().w; l.a.pop_back(); }
            for (auto& a : l.a) if (a.obj >= 0) l.factor = 1;
            out.push_back(l);
        };
        start(true);
        for (size_t i = 0; i < all.size();) {
            Atom& a = all[i];
            if (a.k == Atom::BREAK) { end(true); start(false); ++i; continue; }
            if (a.k == Atom::TAB) {
                int step = std::max(1, p.X(720)), at = l.left + l.w, to = (at / step + 1) * step;
                a.w = to - at;
                if (l.w + a.w > l.room && !l.a.empty()) { end(false); start(false); a.w = 0; }
                l.w += a.w;
                l.a.push_back(a);
                ++i;
                continue;
            }
            if (a.k == Atom::SPACE) { l.w += a.w; l.a.push_back(a); ++i; continue; }
            // pieces with no space between them stay together
            size_t e = i;
            int w = 0;
            while (e < all.size() && all[e].k == Atom::WORD) w += all[e++].w;
            if (l.w + w > l.room && !l.a.empty()) { end(false); start(false); }
            for (; i < e; ++i) {
                Atom x = all[i];
                while (l.w + x.w > l.room && x.obj < 0 && x.t.size() > 1) {  // longer than the line
                    std::vector<char> stops = LetterStops(x.t, 0, (long)x.t.size());
                    size_t cut = 0;
                    int cw = 0;
                    for (size_t s = 1; s < x.t.size(); ++s) {
                        if (s < stops.size() && !stops[s]) continue;
                        int k = Wide(x.t.substr(0, s), x.look);
                        if (l.w + k > l.room && (cut || !l.a.empty())) break;
                        cut = s;
                        cw = k;
                    }
                    if (cut) {
                        Atom y = x;
                        y.t = x.t.substr(0, cut);
                        y.w = cw;
                        y.notes.clear();
                        l.a.push_back(y);
                        l.w += cw;
                        x.t.erase(0, cut);
                        x.w = Wide(x.t, x.look);
                    } else if (l.a.empty()) break;
                    end(false);
                    start(false);
                }
                l.w += x.w;
                l.a.push_back(x);
            }
        }
        end(true);
        int before = q.spBefore ? q.spBefore : q.heading ? 240 : 0, after = q.spAfter ? q.spAfter : tight ? 0 : 120;
        out.front().before = p.Y(before);
        out.back().after = p.Y(after);
        return out;
    }

    std::vector<Line> NoteLines(int n) {
        std::vector<Line> v;
        const Note& x = d.notes[n];
        std::vector<Para> ps = x.paras;
        if (ps.empty()) ps.emplace_back();
        std::wstring label = NoteLabel(d, nums.note[n], x.endnote);
        for (size_t i = 0; i < ps.size(); ++i) {
            // the space after the number is part of the file
            if (!i) while (!ps[0].runs.empty() && ps[0].runs[0].kind == RK_TEXT) { size_t a = ps[0].runs[0].text.find_first_not_of(L' '); if (a == std::wstring::npos) { ps[0].runs.erase(ps[0].runs.begin()); continue; } ps[0].runs[0].text.erase(0, a); break; }
            for (auto& l : Break(ps[i], width, L"", true, 20, i ? L"" : label)) v.push_back(l);
        }
        return v;
    }
    int NotesOf(const Line& l, std::vector<Line>* add) {  // the height that new notes of this line take
        int h = 0;
        for (auto& a : l.a) for (int n : a.notes) {
            if (noted_.count(n)) continue;
            for (auto& x : NoteLines(n)) { h += x.Height(); if (add) add->push_back(x); }
            if (add) noted_.insert(n);
        }
        if (h && !foot) h += p.Y(120);
        return h;
    }
    void Need(int h, const Line& l) {
        int more = NotesOf(l, nullptr);
        if (y + h + more > bottom - foot && !Fresh()) New();
        TakeNotes(l);
    }
    void TakeNotes(const Line& l) {
        std::vector<Line> v;
        int h = NotesOf(l, &v);
        // notes that are longer than half the page would leave no room for the text
        if (foot + h > (bottom - top) * 2 / 3) h = std::max(0, (bottom - top) * 2 / 3 - foot);
        foot += h;
        notes_.insert(notes_.end(), v.begin(), v.end());
    }
    void Put(const Line& l, int x0, int y0) {
        int base = y0 + l.before + l.asc, x = x0 + l.left, gaps = 0, space = l.room - l.w;
        if (l.align == AL_CENTER) x += space / 2;
        else if (l.align == AL_RIGHT) x += space;
        bool spread = l.align == AL_JUSTIFY && !l.last && space > 0;
        size_t from = 0;
        for (size_t i = 0; i < l.a.size(); ++i) if (l.a[i].k == Atom::TAB) from = i + 1;
        if (spread) for (size_t i = from; i < l.a.size(); ++i) gaps += l.a[i].k == Atom::SPACE;
        if (!l.sign.empty()) { Op s; s.x = x0 + l.signX; s.y = base; s.look = l.signLook; s.t = l.sign; page().push_back(s); }
        for (size_t i = 0; i < l.a.size(); ++i) {
            const Atom& a = l.a[i];
            if (a.k == Atom::WORD || (a.k == Atom::SPACE && a.look >= 0 && (looks_[a.look].flags & (RF_UNDERLINE | RF_STRIKE)))) {
                Op s;
                s.x = x;
                s.look = a.look;
                if (a.obj >= 0) { s.k = Op::OBJ; s.obj = a.obj; s.w = a.w; s.h = a.h; s.y = base - a.h; }
                else {
                    s.y = base - a.up;
                    s.t = a.t;
                    // one text for words with the same look: fewer pieces, and it can be searched in a PDF
                    if (!spread && a.obj < 0) while (i + 1 < l.a.size() && l.a[i + 1].obj < 0 && l.a[i + 1].look == a.look && l.a[i + 1].up == a.up && (l.a[i + 1].k == Atom::WORD || l.a[i + 1].k == Atom::SPACE)) { ++i; s.t += l.a[i].t; x += l.a[i].w; }
                }
                page().push_back(s);
            }
            x += a.w;
            if (spread && a.k == Atom::SPACE && i >= from && gaps) { int k = space / gaps; x += k; space -= k; --gaps; }
        }
    }

    void PutTable(const Table& t) {
        lastList_ = -1;
        // the widths of its columns
        std::vector<double> grid;
        XmlReader r(t.tblGrid);
        XTok k;
        while (r.Next(k)) if (k.type == XTok::START && k.name == "w:gridCol") grid.push_back(std::max(1, ToInt(k.Attr("w:w"), 1)));
        auto span = [&](size_t i, size_t c) { return i < t.props.size() && c < t.props[i].tc.size() ? std::max(1, Attribute(t.props[i].tc[c], "w:gridSpan", "w:val", 1)) : 1; };
        size_t cols = 1;
        for (size_t i = 0; i < t.rows.size(); ++i) { size_t n = 0; for (size_t c = 0; c < t.rows[i].size(); ++c) n += span(i, c); cols = std::max(cols, n); }
        double sum = 0;
        for (double w : grid) sum += w;
        if (grid.size() != cols || sum < 200 * cols) { grid.assign(cols, 1440.0 * width / p.dx / cols); sum = 1440.0 * width / p.dx; }
        double f = std::min(1.0, 1440.0 * width / p.dx / sum);
        std::vector<int> x{left};
        for (double w : grid) x.push_back(x.back() + p.X(w * f));
        bool lines = t.tblPr.empty();
        if (HasElement(t.tblPr, "w:tblBorders")) {
            XmlReader q(t.tblPr);
            while (q.Next(k)) if (k.type == XTok::START && (k.name == "w:top" || k.name == "w:insideH" || k.name == "w:insideV" || k.name == "w:left") && k.Attr("w:val") != "none" && k.Attr("w:val") != "nil") lines = true;
        } else if (!lines) lines = t.tblPr.find("w:tblStyle ") != std::string::npos && t.tblPr.find("\"TableNormal\"") == std::string::npos;
        size_t heads = 0;
        while (heads < t.rows.size() && heads < t.props.size() && HasElement(t.props[heads].tr, "w:tblHeader")) ++heads;
        if (heads == t.rows.size()) heads = 0;
        int pad = p.X(108), gap = p.Y(20);
        if (!Fresh()) y += p.Y(60);
        for (size_t i = 0; i < t.rows.size(); ++i) Row(t, i, x, span, lines, pad, gap, heads, i >= heads);
        y += p.Y(160);
    }
    template <class S> void Row(const Table& t, size_t i, const std::vector<int>& x, S span, bool lines, int pad, int gap, size_t heads, bool mayRepeat) {
        std::vector<std::vector<Line>> cell;
        std::vector<int> a, b;
        std::vector<bool> under;
        size_t g = 0;
        int full = 0;
        for (size_t c = 0; c < t.rows[i].size(); ++c) {
            size_t to = std::min(x.size() - 1, g + span(i, c));
            a.push_back(x[std::min(g, x.size() - 1)]);
            b.push_back(x[to]);
            under.push_back(i < t.props.size() && c < t.props[i].tc.size() && HasElement(t.props[i].tc[c], "w:vMerge") && t.props[i].tc[c].find("w:val=\"restart\"") == std::string::npos);
            g = to;
            cell.emplace_back();
            int h = 0;
            if (b[c] - a[c] < 2 * pad + 4) continue;
            for (auto& q : t.rows[i][c]) for (auto& l : Break(q, b[c] - a[c] - 2 * pad, Sign(q), true)) { cell[c].push_back(l); h += l.Height(); }
            full = std::max(full, h);
        }
        full += 2 * gap;
        int notes = 0;
        for (auto& v : cell) for (auto& l : v) notes += NotesOf(l, nullptr);
        auto fresh = [&]() { New(); if (mayRepeat) for (size_t h = 0; h < heads; ++h) Row(t, h, x, span, lines, pad, gap, heads, false); };
        if (y + full + notes > bottom - foot && !Fresh()) fresh();
        std::vector<size_t> at(cell.size(), 0);
        for (int turn = 0; turn < 500; ++turn) {
            for (auto& v : cell) for (auto& l : v) if (turn == 0) TakeNotes(l);
            int room = std::max(p.dy / 4, bottom - foot - y - 2 * gap), high = 0;
            bool more = false;
            std::vector<int> used(cell.size(), 0);
            std::vector<size_t> upto = at;
            for (size_t c = 0; c < cell.size(); ++c) {
                while (upto[c] < cell[c].size() && (used[c] + cell[c][upto[c]].Height() <= room || used[c] == 0)) used[c] += cell[c][upto[c]++].Height();
                more |= upto[c] < cell[c].size();
                high = std::max(high, used[c]);
            }
            high += 2 * gap;
            for (size_t c = 0; c < cell.size(); ++c) {
                int yy = y + gap;
                for (size_t k = at[c]; k < upto[c]; ++k) { Put(cell[c][k], a[c] + pad, yy); yy += cell[c][k].Height(); }
                if (!lines) continue;
                Op q;
                if (!under[c]) q = Rule(a[c], y, b[c] - a[c]), page().push_back(q);
                bool goes = i + 1 < t.rows.size() && i + 1 < t.props.size() && c < t.props[i + 1].tc.size() && HasElement(t.props[i + 1].tc[c], "w:vMerge") && t.props[i + 1].tc[c].find("w:val=\"restart\"") == std::string::npos;
                if (!goes) page().push_back(Rule(a[c], y + high, b[c] - a[c]));
                Op s;
                s.k = Op::BOX;  // a box without width is a line down
                s.x = a[c]; s.y = y; s.w = 0; s.h = high;
                page().push_back(s);
                s.x = b[c];
                page().push_back(s);
            }
            y += high;
            at = upto;
            if (!more) break;
            fresh();
        }
    }

    // ---- headers and footers
    bool Part(const std::string& name, std::string& x) const {
        auto it = d.ownParts.find(name);
        if (it != d.ownParts.end()) { x = it->second; return true; }
        return d.pkg && d.pkg->Read(name, x);
    }
    std::vector<Strip> Strips(const std::string& part) const {
        std::vector<Strip> v;
        std::string x;
        if (!Part(part, x)) return v;
        XmlReader r(x);
        XTok t;
        Strip s;
        bool in = false, word = false, code = false, shown = false;
        std::string instr;
        auto field = [&]() {
            if (instr.find("NUMPAGES") != std::string::npos || instr.find("SECTIONPAGES") != std::string::npos) s.t += L'\x02';
            else if (instr.find("PAGE") != std::string::npos) s.t += L'\x01';
            else return false;
            return true;
        };
        int depth = 0;       // fields
        bool skip = false;   // the old result of a page field
        while (r.Next(t)) {
            if (t.type == XTok::START) {
                if (t.name == "w:p") { if (t.selfClose) v.push_back(Strip()); else { s = Strip(); in = true; } }
                else if (t.name == "w:jc" && in) { auto j = t.Attr("w:val"); s.align = j == "center" ? AL_CENTER : j == "right" || j == "end" ? AL_RIGHT : AL_LEFT; }
                else if (t.name == "w:t") word = !t.selfClose;
                else if (t.name == "w:instrText") code = !t.selfClose;
                else if (t.name == "w:tab" && in && !skip) { if (!t.Has("w:val")) s.t += L'\t'; }
                else if (t.name == "w:fldSimple") { instr = XmlUnescape(t.Attr("w:instr")); if (field()) r.SkipElement(t); instr.clear(); }
                else if (t.name == "w:fldChar") {
                    auto k = t.Attr("w:fldCharType");
                    if (k == "begin") { ++depth; instr.clear(); skip = false; }
                    else if (k == "separate") skip = field();
                    else if (k == "end") { if (!skip && !instr.empty() && !shown) field(); skip = false; instr.clear(); if (depth) --depth; }
                } else if (t.name == "mc:Fallback") r.SkipElement(t);
            } else if (t.type == XTok::END) {
                if (t.name == "w:p" && in) { v.push_back(s); in = false; }
                else if (t.name == "w:t") word = false;
                else if (t.name == "w:instrText") code = false;
            } else if (word && in && !skip) s.t += Utf8ToWide(XmlUnescape(t.text));
            else if (code) instr += XmlUnescape(t.text);
        }
        while (!v.empty() && v.back().t.empty()) v.pop_back();
        return v;
    }
    void ReadStrips() {
        XmlReader r(d.bodySectPr);
        XTok t;
        while (r.Next(t)) {
            if (t.type != XTok::START) continue;
            if (t.name == "w:titlePg") { auto v = t.Attr("w:val"); first_ = v != "0" && v != "false"; }
            bool h = t.name == "w:headerReference", f = t.name == "w:footerReference";
            if (!h && !f) continue;
            auto it = d.relTargets.find(XmlUnescape(t.Attr("r:id")));
            if (it == d.relTargets.end()) continue;
            auto kind = t.Attr("w:type");
            if (kind == "first") (h ? headFirst_ : footFirst_) = Strips(it->second);
            else if (kind != "even") (h ? head_ : foot_) = Strips(it->second);
        }
        int n = d.page.pageNumbers;  // chosen in Page Setup, not saved yet
        if (n == 5) { head_.clear(); foot_.clear(); }
        if (n >= 1 && n <= 4) { Strip s; s.t = L"\x01"; s.align = n == 1 || n == 3 ? AL_CENTER : AL_RIGHT; (n <= 2 ? foot_ : head_) = {s}; }
    }
    void Heads() {
        Look l;
        l.font = o.font;
        l.px = (int)std::lround(10.0 * p.dy / 72);
        int lk = look(l), step = (int)((face(lk).asc + face(lk).desc) * 1.1);
        int hy = p.Y(std::max(200, Attribute(d.bodySectPr, "w:pgMar", "w:header", 708))), fy = p.Y(std::max(200, Attribute(d.bodySectPr, "w:pgMar", "w:footer", 708)));
        for (size_t i = 0; i < pages.size(); ++i)
            for (int k = 0; k < 2; ++k) {
                auto& v = first_ && !i ? (k ? footFirst_ : headFirst_) : (k ? foot_ : head_);
                int at = k ? p.h - fy - step * (int)v.size() : hy;
                for (auto& s : v) {
                    std::vector<std::wstring> parts(1);
                    for (wchar_t c : s.t) {
                        if (c == L'\t') parts.emplace_back();
                        else if (c == L'\x01') parts.back() += std::to_wstring(i + 1);
                        else if (c == L'\x02') parts.back() += std::to_wstring(pages.size());
                        else parts.back() += c;
                    }
                    for (size_t j = 0; j < parts.size() && j < 3; ++j) {
                        if (parts[j].empty()) continue;
                        int w = Wide(parts[j], lk), al = parts.size() > 1 ? (int)j : s.align == AL_CENTER ? 1 : s.align == AL_RIGHT ? 2 : 0;
                        Op x;
                        x.look = lk;
                        x.t = parts[j];
                        x.y = at + face(lk).asc;
                        x.x = left + (al == 1 ? (width - w) / 2 : al == 2 ? width - w : 0);
                        pages[i].push_back(x);
                    }
                    at += step;
                }
            }
    }

    // ---- pictures and charts
    void Object(const Op& x) {
        const Obj& b = d.objs[x.obj];
        RECT q{x.x, x.y, x.x + x.w, x.y + x.h};
        if (b.kind == OK_CHART) {
            pp::ChartLook l;
            l.font = o.font;
            l.size = 9.0 * p.dy / 72;
            HPEN pen = CreatePen(PS_SOLID, 1, RGB(160, 160, 160)), old = (HPEN)SelectObject(dc, pen);
            Rectangle(dc, q.left, q.top, q.right, q.bottom);
            SelectObject(dc, old);
            DeleteObject(pen);
            InflateRect(&q, -p.dx / 16, -p.dy / 16);
            UINT al = SetTextAlign(dc, TA_TOP | TA_LEFT);
            pp::DrawChart(dc, q, b.chart, l);
            SetTextAlign(dc, al);
            return;
        }
        std::string data = b.data;
        if (data.empty()) {
            XmlReader r(b.raw);
            XTok t;
            while (r.Next(t)) {
                if (t.type != XTok::START || (t.name != "a:blip" && t.name != "v:imagedata")) continue;
                auto it = d.relTargets.find(XmlUnescape(t.name == "a:blip" ? t.Attr("r:embed") : t.Attr("r:id")));
                if (it != d.relTargets.end()) Part(it->second, data);
                break;
            }
        }
        if (!data.empty() && pp::DrawPicture(dc, q, data)) return;
        // a picture that cannot be drawn: its description in a frame
        HGDIOBJ br = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, q.left, q.top, q.right, q.bottom);
        SelectObject(dc, br);
        InflateRect(&q, -p.dx / 16, -p.dy / 16);
        HGDIOBJ old = SelectObject(dc, face(x.look).f);
        UINT al = SetTextAlign(dc, TA_TOP | TA_LEFT);
        SetTextColor(dc, 0);
        std::wstring t = b.alt.empty() ? ObjKindName(b.kind) : b.alt;
        DrawTextW(dc, t.c_str(), (int)t.size(), &q, DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
        SetTextAlign(dc, al);
        SelectObject(dc, old);
    }
};

}  // namespace

PrintJob WordJob(const Document& doc, const RenderOptions& o) {
    std::shared_ptr<Document> whole;
    if (AnyParts(doc)) { whole = std::make_shared<Document>(doc); JoinParts(*whole); }  // paper has its own pages
    const Document& d = whole ? *whole : doc;
    auto pages = std::make_shared<Pages>(d, o);
    PrintJob j;
    j.name = d.path.empty() ? L"Doc" : d.path.substr(d.path.find_last_of(L"\\/") + 1);
    j.width = d.page.width;
    j.height = d.page.height;
    j.layout = [pages, whole](HDC dc, const Paper& p) { return pages->Layout(dc, p); };
    j.draw = [pages](HDC dc, const Paper&, int n) { pages->Draw(dc, n); };
    return j;
}
