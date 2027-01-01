// Saving a workbook as PDF: each sheet as a table, with its heading row on every page, then its charts and pictures.
#include "pdfexport.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app.h"
#include "chart.h"
#include "sheetui.h"
#include "slides.h"
#include "slidedraw.h"
#include "xdom.h"
#include "xml.h"

using pdfw::Look;
using pdfw::Piece;
using xd::Node;
using xl::VType; using xl::V_EMPTY; using xl::V_STR; using xl::V_NUM; using xl::V_BOOL; using xl::V_ERR;

namespace {
const uint32_t kNone = 0xFFFFFFFF;

uint32_t Tint(uint32_t c, double t) {
    if (t == 0) return c;
    uint32_t o = 0;
    for (int i = 16; i >= 0; i -= 8) { double v = c >> i & 255; v = t < 0 ? v * (1 + t) : v + (255 - v) * t; o |= (uint32_t)std::lround(std::max(0.0, std::min(255.0, v))) << i; }
    return o;
}
struct Looks {  // of the cells, from the styles of the file
    std::vector<uint32_t> theme, fills;
    struct Edge { int kind = 0; uint32_t color = 0; };  // 0 none, 1 thin, 2 medium, 3 thick, 4 dashed, 5 dotted
    struct Lines { Edge side[4]; };                     // left, right, top, bottom
    std::vector<Lines> borders;
    struct One { std::wstring face; uint32_t color = 0; bool strike = false; uint32_t fill = kNone; Lines lines; int vert = 2, indent = 0; bool across = false, justify = false; };
    std::map<int, One> cache;

    uint32_t Color(const Node* c, uint32_t def) const {
        static const uint32_t old[] = {0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xC0C0C0, 0x808080,
                                       0x9999FF, 0x993366, 0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF, 0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF, 0x800080, 0x800000, 0x008080, 0x0000FF,
                                       0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99, 0x3366FF, 0x33CCCC, 0x99CC00, 0xFFCC00, 0xFF9900, 0xFF6600, 0x666699, 0x969696,
                                       0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333};
        if (!c) return def;
        uint32_t v = def;
        if (c->Has("rgb")) v = (uint32_t)strtoul(std::string(c->Attr("rgb")).c_str(), nullptr, 16) & 0xFFFFFF;
        else if (c->Has("theme")) { size_t i = (size_t)c->Int("theme"); if (i < 4) i ^= 1; if (i < theme.size()) v = theme[i]; }  // the first two pairs change places
        else if (c->Has("indexed")) { int i = c->Int("indexed"); if (i >= 8) i -= 8; if (i >= 0 && i < (int)(sizeof old / sizeof *old)) v = old[i]; }
        return Tint(v, c->Num("tint"));
    }
    void Read(const xl::Workbook& b) {
        std::string t;
        if (b.PartData("xl/theme/theme1.xml", t)) if (auto n = xd::Parse(t)) xd::Look(*n, [&](const Node& x) {
            if (!x.Is("a:clrScheme")) return true;
            for (auto& k : x.kids) for (auto& c : k->kids) if (c->Is("a:srgbClr") || c->Is("a:sysClr")) theme.push_back((uint32_t)strtoul(std::string(c->Attr(c->Is("a:srgbClr") ? "val" : "lastClr")).c_str(), nullptr, 16));
            return false;
        });
        if (theme.size() < 12) theme = {0x000000, 0xFFFFFF, 0x44546A, 0xE7E6E6, 0x4472C4, 0xED7D31, 0xA5A5A5, 0xFFC000, 0x5B9BD5, 0x70AD47, 0x0563C1, 0x954F72};
        auto n = xd::Parse(b.StylesXml());
        if (!n) return;
        if (auto f = n->Kid("fills")) for (auto& k : f->kids) {
            if (!k->Is("fill")) continue;
            auto p = k->Kid("patternFill");
            auto kind = p ? p->Attr("patternType") : std::string_view();
            fills.push_back(!p || kind.empty() || kind == "none" || kind == "gray125" ? kNone : Color(p->Kid(kind == "solid" ? "fgColor" : "bgColor"), 0xFFFFFF));
        }
        if (auto f = n->Kid("borders")) for (auto& k : f->kids) {
            if (!k->Is("border")) continue;
            Lines l;
            const char* names[4][2] = {{"left", "start"}, {"right", "end"}, {"top", "top"}, {"bottom", "bottom"}};
            for (int i = 0; i < 4; ++i) {
                const Node* s = k->Kid(names[i][0]);
                if (!s) s = k->Kid(names[i][1]);
                if (!s) continue;
                auto v = s->Attr("style");
                l.side[i].kind = v.empty() || v == "none" ? 0 : v == "thick" || v == "double" ? 3 : v.substr(0, 6) == "medium" ? 2 : v == "dashed" || v == "dashDot" || v == "dashDotDot" ? 4 : v == "dotted" || v == "hair" ? 5 : 1;
                l.side[i].color = Color(s->Kid("color"), 0);
            }
            borders.push_back(l);
        }
    }
    const One& Of(const xl::Workbook& b, int style) {
        auto it = cache.find(style);
        if (it != cache.end()) return it->second;
        One o;
        if (auto n = xd::Fragment(b.Xf(style).raw)) {
            size_t f = (size_t)std::max(0, n->Int("fillId")), e = (size_t)std::max(0, n->Int("borderId"));
            if (f < fills.size()) o.fill = fills[f];
            if (e < borders.size()) o.lines = borders[e];
            if (auto a = n->Kid("alignment")) {
                auto v = a->Attr("vertical");
                o.vert = v == "top" || v == "justify" ? 0 : v == "center" || v == "distributed" ? 1 : 2;
                o.indent = a->Int("indent");
                o.across = a->Attr("horizontal") == "centerContinuous";
                o.justify = a->Attr("horizontal") == "justify";
            }
        }
        o.face = L"Calibri";
        if (auto n = xd::Fragment(b.Font(style).raw)) {
            if (auto k = n->Kid("name")) o.face = Utf8ToWide(XmlUnescape(k->Attr("val")));
            o.color = Color(n->Kid("color"), 0);
            if (auto k = n->Kid("strike")) o.strike = k->On("val", true);
        }
        return cache[style] = o;
    }
};

struct Shown {  // a cell on the page
    int c = 0, span = 1, down = 1;
    double x = 0, w = 0;
    pdfw::Para p;
    bool clip = false, head = false;
    std::map<int, int> links;
    const Looks::One* look = nullptr;
    int elem = -1;
};

class BookPdf {
public:
    BookPdf(const xl::Workbook& b, pdfw::Writer& w, LongWork& work) : b_(b), w_(w), work_(work) { looks_.Read(b); }
    void Write(const std::vector<int>& sheets);
private:
    const xl::Workbook& b_;
    pdfw::Writer& w_;
    LongWork& work_;
    Looks looks_;
    double pw_ = 595.3, ph_ = 841.9, left_ = 36, right_ = 36, top_ = 40, bottom_ = 44;
    void Sheet(int s, bool title, int part, int parts);
    void Things(int s, int sect);
    void Foot(int s, int first);
};

double RowHeight(const xl::Sheet& s, int r, bool& fixed) {
    fixed = false;
    auto it = s.rows.find(r);
    if (it == s.rows.end()) return 0;
    const std::string& t = it->second.tag;
    size_t p = t.find(" ht=\"");
    if (p == std::string::npos) return 0;
    fixed = t.find("customHeight=\"1\"") != std::string::npos;
    return strtod(t.c_str() + p + 5, nullptr);
}

void BookPdf::Sheet(int s, bool title, int part, int parts) {
    const xl::Sheet& sh = b_.sheets[s];
    int rows, cols;
    b_.Extent(s, rows, cols);
    // the page
    pw_ = 595.3; ph_ = 841.9; left_ = right_ = 36; top_ = 40; bottom_ = 44;
    bool wide = false, said = false, grid = false;
    if (auto n = xd::Parse("<x>" + sh.tail + "</x>")) {
        if (auto m = n->Kid("pageMargins")) { left_ = std::max(18.0, m->Num("left", 0.7) * 72); right_ = std::max(18.0, m->Num("right", 0.7) * 72); top_ = std::max(24.0, m->Num("top", 0.75) * 72); bottom_ = std::max(30.0, m->Num("bottom", 0.75) * 72); }
        if (auto m = n->Kid("printOptions")) grid = m->On("gridLines");
        if (auto m = n->Kid("pageSetup")) {
            int p = m->Int("paperSize", 9);
            if (p == 1) { pw_ = 612; ph_ = 792; } else if (p == 5) { pw_ = 612; ph_ = 1008; } else if (p == 8) { pw_ = 841.9; ph_ = 1190.6; } else if (p == 11) { pw_ = 419.5; ph_ = 595.3; }
            if (m->Attr("orientation") == "landscape") { wide = said = true; } else if (m->Attr("orientation") == "portrait") said = true;
        }
    }
    // columns
    std::vector<int> col;
    std::vector<double> cw;
    double sum = 0;
    for (int c = 0; c < cols; ++c) if (!b_.ColHidden(s, c)) { double w = b_.ColWidth(s, c); if (w <= 0) continue; col.push_back(c); cw.push_back((w * 7 + 5) * 0.75); sum += cw.back(); }
    if (!said && sum > pw_ - left_ - right_) wide = true;
    if (wide && pw_ < ph_) std::swap(pw_, ph_);
    double room = pw_ - left_ - right_, k = sum > room ? std::max(0.6, room / sum) : 1;
    // bands of columns that fit on a page
    std::vector<std::pair<size_t, size_t>> bands;
    for (size_t i = 0; i < col.size();) { size_t e = i; double w = 0; while (e < col.size() && (e == i || w + cw[e] * k <= room + 0.5)) w += cw[e++] * k; bands.push_back({i, e}); i = e; }
    int sect = parts > 1 ? w_.Elem("Sect", 0) : 0;
    int page = w_.AddPage(pw_, ph_), first = page;
    double y = top_;
    if (title) {
        pdfw::Para p;
        Piece q;
        q.text = sh.name;
        q.look.face = L"Nirmala UI";
        q.look.size = 14;
        q.look.bold = true;
        p.pieces.push_back(q);
        pdfw::Shape sp;
        sp.width = room;
        w_.Set(p, sp);
        int h = w_.Elem("H1", sect);
        std::map<int, int> none;
        for (auto& l : p.lines) { w_.DrawLine(page, p, l, left_, y + l.up, h, none); y += l.up + l.down; }
        y += 8;
        w_.marks.push_back({1, sh.name, page, 0});
    }
    if (!rows || col.empty()) { Things(s, sect); Foot(s, first); return; }
    // the heading row: texts over a table
    std::vector<int> shown;
    for (int r = 0; r < rows; ++r) if (!b_.RowHidden(s, r)) shown.push_back(r);
    int head = -1;
    for (size_t i = 0; i < shown.size() && i < 12 && head < 0; ++i) {
        int texts = 0, others = 0, under = 0;
        for (int c : col) { auto x = b_.At(s, shown[i], c); if (!x || x->t == V_EMPTY) continue; if (x->t == V_STR) ++texts; else ++others; }
        if (i + 1 < shown.size()) for (int c : col) { auto x = b_.At(s, shown[i + 1], c); under += x && x->t != V_EMPTY; }
        if (texts > 1 && !others && under > 1 && texts + 1 >= under) head = shown[i];
        else if (others) break;
    }
    for (auto& t : sh.tables) if (t.header && sh.tables.size() == 1 && t.a.r1 < rows) head = t.a.r1;

    for (size_t bi = 0; bi < bands.size(); ++bi) {
        size_t c1 = bands[bi].first, c2 = bands[bi].second;
        if (bi) { page = w_.AddPage(pw_, ph_); y = top_; }
        std::vector<double> x{left_};
        for (size_t i = c1; i < c2; ++i) x.push_back(x.back() + cw[i] * k);
        int table = w_.Elem("Table", sect);
        auto at = [&](int c) { return (size_t)(std::lower_bound(col.begin() + c1, col.begin() + c2, c) - col.begin() - c1); };  // place of a column in the band
        auto layout = [&](int r, std::vector<Shown>& out) {
            double need = 0;
            for (size_t i = c1; i < c2; ++i) {
                int c = col[i];
                const xl::Area* m = b_.MergeAt(s, r, c);
                int from = c;
                if (m) {
                    bool firstRow = r == m->r1 || (std::lower_bound(shown.begin(), shown.end(), m->r1) != shown.end() && *std::lower_bound(shown.begin(), shown.end(), m->r1) == r);
                    int firstCol = m->c1;
                    while (firstCol < m->c2 && b_.ColHidden(s, firstCol)) ++firstCol;
                    if (!firstRow || (c != firstCol && i != c1)) continue;
                    from = m->c1;
                }
                Shown z;
                z.c = c;
                int st = b_.StyleAt(s, m ? m->r1 : r, from);
                z.look = &looks_.Of(b_, st);
                z.x = x[i - c1];
                size_t last = i - c1 + 1;
                if (m) { last = std::min(c2 - c1, at(m->c2 + 1)); z.span = (int)std::max<size_t>(1, last - (i - c1)); for (int q = r + 1; q <= m->r2 && q < rows; ++q) z.down += !b_.RowHidden(s, q); }
                z.w = x[last] - z.x;
                const xl::XfInfo& xf = b_.Xf(st);
                const xl::FontInfo& f = b_.Font(st);
                std::wstring t = b_.Shown(s, m ? m->r1 : r, from);
                if (m && from != c && i == c1 && c != from) { /* a merged cell that began in the band before */ if (b_.ColHidden(s, from) == false) t.clear(); }
                VType vt = V_EMPTY;
                if (auto cell = b_.At(s, m ? m->r1 : r, from)) vt = cell->t;
                Piece q;
                q.text = t;
                q.look.face = z.look->face;
                q.look.size = std::max(4.0, f.size * k);
                q.look.bold = f.b;
                q.look.italic = f.i;
                q.look.underline = f.u;
                q.look.strike = z.look->strike;
                q.look.color = z.look->color;
                q.url = b_.LinkAt(s, r, c);
                if (!q.url.empty() && q.url.find(L"://") == std::wstring::npos && q.url.compare(0, 7, L"mailto:")) q.url.clear();
                z.p.pieces.push_back(q);
                pdfw::Shape sp;
                const double pad = 2.2 * k;
                sp.left = z.look->indent * 9 * k;
                sp.align = xf.align == 1 ? 0 : xf.align == 2 ? 1 : xf.align == 3 ? 2 : vt == V_NUM ? 2 : vt == V_BOOL || vt == V_ERR ? 1 : 0;
                if (z.look->across) sp.align = 1;
                bool wrap = xf.wrap || z.look->justify;
                sp.width = wrap ? std::max(6.0, z.w - pad * 2) : 1e6;
                if (!t.empty()) {
                    w_.Set(z.p, sp);
                    if (!wrap) {
                        double have = z.w - pad * 2, want = 0;
                        for (auto& l : z.p.lines) want = std::max(want, l.width + sp.left);
                        if (want > have && vt == V_NUM) {  // Excel shows #### there; a number that can be read is better
                            std::wstring n = t;
                            size_t dot = n.find(L'.');
                            if (dot != std::wstring::npos && n.find_first_not_of(L"-0123456789.") == std::wstring::npos)  // Excel leaves out decimals that do not fit
                                for (int left = (int)(n.size() - dot) - 1; left-- > 0 && want > have;) {
                                    wchar_t b[64];
                                    swprintf(b, 64, L"%.*f", left, wcstod(t.c_str(), nullptr));
                                    z.p.pieces[0].text = b;
                                    w_.Set(z.p, sp);
                                    want = z.p.lines[0].width;
                                }
                            if (want > have) { z.p.pieces[0].look.size *= std::max(0.5, have / want); w_.Set(z.p, sp); }
                        } else if (want > have && vt == V_STR && !m) {  // goes on over the empty cells next to it
                            size_t e = i + 1;
                            while (sp.align == 0 && have < want && e < c2) { auto n = b_.At(s, r, col[e]); if ((n && n->t != V_EMPTY) || b_.MergeAt(s, r, col[e])) break; have += cw[e++] * k; }
                            z.clip = have < want;
                            if (e > i + 1) z.w = x[e - c1] - z.x;
                        } else if (want > have) z.clip = true;
                        for (auto& l : z.p.lines) l.x = sp.align == 2 ? have - l.width : sp.align == 1 ? (have - l.width) / 2 : sp.left;
                        if (z.clip && sp.align != 0) for (auto& l : z.p.lines) if (l.width > have) l.x = 0;
                    }
                    if (z.down == 1) need = std::max(need, z.p.height + 1.5 * k);
                } else z.p.lines.clear();
                out.push_back(std::move(z));
            }
            return need;
        };
        auto high = [&](int r, double need) { bool fixed; double h = RowHeight(sh, r, fixed) * k; if (h <= 0) h = 15 * k; return std::max(h, need); };
        auto draw = [&](std::vector<Shown>& v, int r, double h, int tr) {
            // colors, then lines, then letters
            w_.Nothing(page);
            for (auto& z : v) {
                size_t i = at(z.c), e = i + z.span;
                double cx = x[i], w = x[e] - cx, ch = h;
                if (z.down > 1) for (int q = r + 1, n = 1; n < z.down && q < rows; ++q) if (!b_.RowHidden(s, q)) { bool f; double rh = RowHeight(sh, q, f) * k; ch += rh > 0 ? rh : 15 * k; ++n; }
                if (z.look->fill != kNone) w_.Box(page, cx, y, w, ch, z.look->fill);
                if (grid) { w_.Rule(page, cx, y, cx + w, y, 0.3, 0xBFBFBF); w_.Rule(page, cx, y, cx, y + ch, 0.3, 0xBFBFBF); w_.Rule(page, cx + w, y, cx + w, y + ch, 0.3, 0xBFBFBF); w_.Rule(page, cx, y + ch, cx + w, y + ch, 0.3, 0xBFBFBF); }
                Looks::Lines l = z.look->lines;
                if (z.span > 1 || z.down > 1) if (auto m = b_.MergeAt(s, r, z.c)) { l.side[1] = looks_.Of(b_, b_.StyleAt(s, m->r1, m->c2)).lines.side[1]; l.side[3] = looks_.Of(b_, b_.StyleAt(s, m->r2, m->c1)).lines.side[3]; }
                double at4[4][4] = {{cx, y, cx, y + ch}, {cx + w, y, cx + w, y + ch}, {cx, y, cx + w, y}, {cx, y + ch, cx + w, y + ch}};
                static const double thick[] = {0, 0.5, 1.2, 2, 0.5, 0.5};
                for (int q = 0; q < 4; ++q) if (l.side[q].kind) w_.Rule(page, at4[q][0], at4[q][1], at4[q][2], at4[q][3], thick[l.side[q].kind], l.side[q].color, l.side[q].kind == 4 ? 1 : l.side[q].kind == 5 ? 2 : 0);
                z.p.height += 0;
            }
            w_.End(page);
            for (auto& z : v) {
                if (tr >= 0) {
                    z.elem = w_.Elem(z.head ? "TH" : "TD", tr);
                    std::string a;
                    if (z.head) a += "/Scope/Column";
                    if (z.span > 1) a += "/ColSpan " + std::to_string(z.span);
                    if (z.down > 1) a += "/RowSpan " + std::to_string(z.down);
                    if (!a.empty()) w_.Attr(z.elem, "/O/Table" + a);
                }
                if (z.p.lines.empty()) continue;
                double ch = h;
                if (z.down > 1) for (int q = r + 1, n = 1; n < z.down && q < rows; ++q) if (!b_.RowHidden(s, q)) { bool f; double rh = RowHeight(sh, q, f) * k; ch += rh > 0 ? rh : 15 * k; ++n; }
                double ty = y + (z.look->vert == 0 ? 0.5 : z.look->vert == 1 ? (ch - z.p.height) / 2 : ch - z.p.height - 0.5);
                if (z.clip) w_.On(page) += "q " + pdfw::Num(z.x) + " 0 " + pdfw::Num(z.w) + " " + pdfw::Num(ph_) + " re W n\n";
                for (auto& l : z.p.lines) { w_.DrawLine(page, z.p, l, z.x + 2.2 * k, ty + l.up, z.elem, z.links); ty += l.up + l.down; }
                if (z.clip) w_.On(page) += "Q\n";
                if (tr >= 0) { std::wstring g = LanguageOf(z.p.text); if (!g.empty() && g != w_.language) w_.Lang(z.elem, g); }
            }
            y += h;
        };
        for (size_t i = 0; i < shown.size(); ++i) {
            int r = shown[i];
            std::vector<Shown> v;
            double h = high(r, layout(r, v));
            h = std::min(h, ph_ - top_ - bottom_);
            if (y + h > ph_ - bottom_ + 0.5 && y > top_ + 1) {
                page = w_.AddPage(pw_, ph_);
                y = top_;
                if (head >= 0 && r > head) { std::vector<Shown> t; double hh = high(head, layout(head, t)); if (hh < (ph_ - top_ - bottom_) / 3) draw(t, head, hh, -1); }
            }
            for (auto& z : v) z.head = r == head;
            draw(v, r, h, w_.Elem("TR", table));
            if (i % 8 == 0 && !work_.Go((int)((part * 1000.0 + 1000.0 * (bi * shown.size() + i) / (bands.size() * shown.size())) / parts), 1000)) return;
        }
    }
    Things(s, sect);
    Foot(s, first);
}
// Charts and pictures, one under the other after the cells
void BookPdf::Things(int s, int sect) {
    auto rels = [&](const std::string& part) {
        std::map<std::string, std::string> m;
        size_t sl = part.find_last_of('/');
        std::string dir = part.substr(0, sl + 1), x;
        if (b_.PartData(dir + "_rels/" + part.substr(sl + 1) + ".rels", x)) if (auto n = xd::Parse(x)) for (auto& k : n->kids) {
            std::string t = XmlUnescape(k->Attr("Target")), d = dir;
            if (!t.empty() && t[0] == '/') t = t.substr(1);
            else { while (t.compare(0, 3, "../") == 0) { t = t.substr(3); size_t e = d.size() > 1 ? d.find_last_of('/', d.size() - 2) : std::string::npos; d = e == std::string::npos ? "" : d.substr(0, e + 1); } t = d + t; }
            m[std::string(k->Attr("Id"))] = t;
        }
        return m;
    };
    int page = -1;
    double y = 0;
    for (auto& r : rels(b_.sheets[s].part)) {
        if (r.second.find("drawings/drawing") == std::string::npos) continue;
        std::string xml;
        if (!b_.PartData(r.second, xml)) continue;
        auto to = rels(r.second);
        auto root = xd::Parse(xml);
        if (!root) continue;
        for (auto& a : root->kids) {
            std::string chart, pic;
            std::wstring alt;
            double w = 0, h = 0;
            xd::Look(*a, [&](const Node& n) {
                if (n.Is("mc:Fallback")) return false;
                if (n.Is("c:chart")) chart = std::string(n.Attr("r:id"));
                if (n.Is("a:blip") && pic.empty()) pic = std::string(n.Attr("r:embed"));
                if (n.Is("xdr:cNvPr") && alt.empty()) alt = Utf8ToWide(XmlUnescape(n.Attr("descr")));
                if (n.Is("a:ext") || n.Is("xdr:ext")) if (n.Num("cx") > 0) { w = n.Num("cx") / 12700; h = n.Num("cy") / 12700; }
                return true;
            });
            if (auto f = a->Kid("xdr:from")) if (auto t = a->Kid("xdr:to")) {  // from cell to cell
                auto v = [](const Node* n, const char* k) { auto x = n->Kid(k); return x ? atof(x->Text().c_str()) : 0; };
                double ww = (v(t, "xdr:colOff") - v(f, "xdr:colOff")) / 12700, hh = (v(t, "xdr:rowOff") - v(f, "xdr:rowOff")) / 12700;
                for (int c = (int)v(f, "xdr:col"); c < (int)v(t, "xdr:col") && c < 16384; ++c) ww += (b_.ColWidth(s, c) * 7 + 5) * 0.75;
                for (int q = (int)v(f, "xdr:row"); q < (int)v(t, "xdr:row") && q < 1048576; ++q) { bool fx; double rh = RowHeight(b_.sheets[s], q, fx); hh += rh > 0 ? rh : 15; }
                if (ww > 5 && hh > 5) { w = ww; h = hh; }
            }
            int im = -1;
            const double roomW = pw_ - left_ - right_, roomH = ph_ - top_ - bottom_;
            if (w < 10 || h < 10) { w = 360; h = 216; }
            if (!chart.empty() && to.count(chart)) {
                std::string x;
                Chart c;
                if (!b_.PartData(to[chart], x) || !ParseChartXml(x, c) || c.cats.empty() || c.series.empty()) continue;
                alt = alt.empty() ? ChartSummary(c) : alt + L". " + ChartSummary(c);
                int px = std::min(2000, std::max(200, (int)(w * 200 / 72))), py = std::max(50, (int)(px * h / w));
                BITMAPINFO bi{};
                bi.bmiHeader = {sizeof(BITMAPINFOHEADER), px, -py, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
                void* bits = nullptr;
                HDC dc = CreateCompatibleDC(nullptr);
                HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
                if (bm) { HGDIOBJ old = SelectObject(dc, bm); RECT rc{0, 0, px, py}; FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH)); pp::ChartLook look; look.size = py / 21.0; pp::DrawChart(dc, rc, c, look); GdiFlush(); im = w_.Image((const uint8_t*)bits, px, py, px * 4, false); SelectObject(dc, old); DeleteObject(bm); }
                DeleteDC(dc);
            } else if (!pic.empty() && to.count(pic)) { std::string d; if (b_.PartData(to[pic], d)) im = w_.Image(d, w, h); if (alt.empty()) alt = L"Picture"; }
            if (im < 0) continue;
            double f = std::min(1.0, std::min(roomW / w, roomH / h));
            w *= f;
            h *= f;
            if (page < 0 || y + h > ph_ - bottom_) { page = w_.AddPage(pw_, ph_); y = top_; }
            int e = w_.Elem("Figure", sect);
            w_.Alt(e, alt);
            w_.Begin(page, e);
            w_.Picture(page, im, left_, y, w, h);
            w_.End(page);
            y += h + 14;
        }
    }
}
void BookPdf::Foot(int s, int first) {  // "Sheet 1, page 2 of 5"
    for (int p = first; p < w_.Pages(); ++p) {
        pdfw::Para a;
        Piece q;
        q.look.face = L"Nirmala UI";
        q.look.size = 8;
        q.look.color = 0x595959;
        q.text = b_.sheets[s].name + L", page " + std::to_wstring(p - first + 1) + L" of " + std::to_wstring(w_.Pages() - first);
        a.pieces.push_back(q);
        pdfw::Shape sp;
        sp.width = pw_ - left_ - right_;
        sp.align = 1;
        w_.Set(a, sp);
        std::map<int, int> none;
        w_.Nothing(p);
        w_.DrawLine(p, a, a.lines[0], left_, ph_ - bottom_ / 2 + 3, -1, none);
        w_.End(p);
    }
}
void BookPdf::Write(const std::vector<int>& sheets) {
    std::wstring sample;
    for (int s : sheets) { int rows, cols; b_.Extent(s, rows, cols); sample += b_.sheets[s].name; for (int r = 0; r < std::min(rows, 200); ++r) for (int c = 0; c < std::min(cols, 40); ++c) if (auto x = b_.At(s, r, c)) if (x->t == V_STR) sample += b_.Shown(s, r, c); }
    w_.language = LanguageOf(sample);
    if (w_.language.empty()) w_.language = L"en-IN";
    for (size_t i = 0; i < sheets.size() && !work_.stopped; ++i) Sheet(sheets[i], true, (int)i, (int)sheets.size());
}
}  // namespace

std::wstring CellLookWords(const xl::Workbook& b, int style) {
    Looks l;
    l.Read(b);
    const Looks::One& o = l.Of(b, style);
    auto name = [](uint32_t c) { char h[8]; snprintf(h, sizeof h, "%06X", c & 0xFFFFFF); std::wstring w = Utf8ToWide(pp::Deck::ColorName(h)); if (!w.empty()) w[0] = (wchar_t)towlower(w[0]); return w; };
    std::wstring w;
    if (o.color) w += name(o.color) + L" text";
    if (o.fill != kNone) w += (w.empty() ? L"" : L", ") + name(o.fill) + L" cell";
    static const wchar_t* sides[] = {L"left", L"right", L"top", L"bottom"};
    std::wstring at;
    int n = 0;
    for (int i = 0; i < 4; ++i) if (o.lines.side[i].kind) { at += (at.empty() ? L"" : L" and ") + std::wstring(sides[i]); ++n; }
    if (n) w += (w.empty() ? L"" : L", ") + (n == 4 ? std::wstring(L"borders on all sides") : L"border at the " + at);
    return w;
}

std::wstring SaveWorkbookAsPdf(const std::wstring* to, bool all) {
    std::wstring path, said;
    std::vector<int> sheets;
    for (size_t i = 0; i < g_wb.sheets.size(); ++i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) sheets.push_back((int)i);
    if (!to) {
        if (sheets.size() > 1) {
            int r = Msg(L"Put all " + std::to_wstring(sheets.size()) + L" sheets in the PDF file? With No, only this sheet.", MB_YESNOCANCEL | MB_ICONQUESTION, g_book);
            if (r == IDCANCEL) return L"";
            all = r == IDYES;
        }
        if (!AskPdfName(g_book, g_wb.path, path)) return L"";
    } else path = *to;
    if (!all) sheets.assign(1, SheetNow());
    SendSpeech(L"Saving as PDF...", true);
    LongWork work(g_book, L"Saving as PDF");
    pdfw::Writer w;
    BookPdf(g_wb, w, work).Write(sheets);
    std::wstring name = g_wb.path.empty() ? path : g_wb.path;
    size_t s = name.find_last_of(L"\\/"), d = name.find_last_of(L'.');
    w.title = name.substr(s == std::wstring::npos ? 0 : s + 1, d == std::wstring::npos ? d : d - (s == std::wstring::npos ? 0 : s + 1));
    FinishPdf(w, work, g_book, path, said);
    return said;
}
