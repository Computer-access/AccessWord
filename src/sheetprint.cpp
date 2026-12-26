// A sheet, or the selected cells, on paper: a table with lines around the cells. A wide sheet is printed
// across the paper and made smaller; what still does not fit goes to more pages, each with the headings.
#include "print.h"

#include <algorithm>
#include <cmath>
#include <map>

#include "workbook.h"

using namespace xl;

namespace {

struct Box { std::wstring t; int r, c, r2, c2; int font; int align; bool wrap; };  // align: 1 left, 2 center, 3 right

struct SheetPages {
    std::vector<Box> boxes;
    std::vector<double> colW;            // in characters; 0: hidden
    std::vector<int> rows;               // numbers of the rows that are printed
    std::vector<FontInfo> fonts;
    std::wstring name;
    int cols = 0;
    bool head = false;
    double wide = 0;                     // of all columns, in inches

    // laid out for a printer
    double k = 1;
    std::vector<int> x, h;               // width of each column, height of each printed row
    struct Page { int r1, r2, c1, c2; };
    std::vector<Page> pages;
    std::map<int, HFONT> made;
    int left = 0, top = 0;

    ~SheetPages() { for (auto& f : made) DeleteObject(f.second); }

    HFONT Font(int f, const Paper& p) {
        HFONT& h = made[f];
        if (!h) h = CreateFontW(-std::max(1, (int)std::lround((f < 0 ? 9 : fonts[f].size) * (f < 0 ? 1 : k) * p.dy / 72)), 0, 0, 0, f >= 0 && fonts[f].b ? FW_BOLD : FW_NORMAL, f >= 0 && fonts[f].i, f >= 0 && fonts[f].u, FALSE,
                                DEFAULT_CHARSET, OUT_TT_PRECIS, 0, PROOF_QUALITY, 0, L"Nirmala UI");
        return h;
    }
    int Layout(HDC dc, const Paper& p) {
        left = p.X(1000);
        top = p.Y(1000);
        int roomX = p.w - 2 * left, roomY = p.h - 2 * top - p.Y(300);
        k = std::max(0.5, std::min(1.0, roomX / (wide * p.dx)));
        x.clear();
        for (double w : colW) x.push_back(std::min(roomX, (int)(w > 0 ? (w * 7 + 5) / 96 * p.dx * k : 0)));
        int pad = p.X(60);
        // a number is never cut
        HGDIOBJ old = SelectObject(dc, Font(-1, p));
        for (auto& b : boxes) {
            if (b.c != b.c2) continue;
            if (b.wrap || b.align != 3) {  // and a word only when it is very long
                SelectObject(dc, Font(b.font, p));
                for (size_t i = 0; i < b.t.size();) {
                    size_t e = b.t.find_first_of(L" \n", i);
                    if (e == std::wstring::npos) e = b.t.size();
                    SIZE z{0, 0};
                    GetTextExtentPoint32W(dc, b.t.c_str() + i, (int)(e - i), &z);
                    if (x[b.c] && z.cx + 2 * pad + 2 < roomX / 4) x[b.c] = std::max(x[b.c], (int)z.cx + 2 * pad + 2);
                    i = e + 1;
                }
                continue;
            }
            SelectObject(dc, Font(b.font, p));
            SIZE z{0, 0};
            GetTextExtentPoint32W(dc, b.t.c_str(), (int)b.t.size(), &z);
            x[b.c] = std::min(roomX, std::max(x[b.c], (int)z.cx + 2 * pad + 2));
        }
        h.assign(rows.size(), std::max(1, (int)(20.0 / 96 * p.dy * k)));
        for (auto& b : boxes) {
            if (b.r != b.r2) continue;
            SelectObject(dc, Font(b.font, p));
            TEXTMETRICW m{};
            GetTextMetricsW(dc, &m);
            int lines = 1, w = -2 * pad;
            for (int c = b.c; c <= b.c2; ++c) w += x[c];
            if (b.wrap) lines = (int)WrapText(dc, b.t, std::max(1, w)).size();
            h[b.r] = std::min(roomY / 2, std::max(h[b.r], lines * (int)m.tmHeight + p.Y(40)));
        }
        SelectObject(dc, old);
        std::vector<std::pair<int, int>> cs, rs;
        for (int c = 0; c < cols;) { int e = c, w = 0; while (e < cols && (e == c || w + x[e] <= roomX)) w += x[e++]; cs.push_back({c, e - 1}); c = e; }
        for (int r = 0; r < (int)rows.size();) {
            int e = r, y = head && r > 0 ? h[0] : 0;
            while (e < (int)rows.size() && (e == r || y + h[e] <= roomY)) y += h[e++];
            rs.push_back({r, e - 1});
            r = e;
        }
        pages.clear();
        for (auto& c : cs) for (auto& r : rs) pages.push_back({r.first, r.second, c.first, c.second});
        return (int)pages.size();
    }
    void Cells(HDC dc, const Paper& p, const Page& g, int r1, int r2, int y0) {
        int pad = p.X(60);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, p.dx / 200), RGB(120, 120, 120)), op = (HPEN)SelectObject(dc, pen);
        std::vector<int> ys{y0}, xs{left};
        for (int r = r1; r <= r2; ++r) ys.push_back(ys.back() + h[r]);
        for (int c = g.c1; c <= g.c2; ++c) xs.push_back(xs.back() + x[c]);
        for (int v : ys) { MoveToEx(dc, xs[0], v, nullptr); LineTo(dc, xs.back(), v); }
        for (size_t i = 0; i < xs.size(); ++i) if (!i || xs[i] != xs[i - 1]) { MoveToEx(dc, xs[i], ys[0], nullptr); LineTo(dc, xs[i], ys.back()); }
        SelectObject(dc, op);
        DeleteObject(pen);
        SetTextColor(dc, 0);
        for (auto& b : boxes) {
            if (b.r2 < r1 || b.r > r2 || b.c2 < g.c1 || b.c > g.c2) continue;
            RECT q{xs[std::max(b.c, g.c1) - g.c1], ys[std::max(b.r, r1) - r1], xs[std::min(b.c2, g.c2) - g.c1 + 1], ys[std::min(b.r2, r2) - r1 + 1]};
            if (b.c != b.c2 || b.r != b.r2) {  // merged: no lines inside
                RECT in{q.left + std::max(1, p.dx / 200), q.top + std::max(1, p.dy / 200), q.right - std::max(1, p.dx / 400), q.bottom - std::max(1, p.dy / 400)};
                FillRect(dc, &in, (HBRUSH)GetStockObject(WHITE_BRUSH));
            }
            HGDIOBJ old = SelectObject(dc, Font(b.font, p));
            TEXTMETRICW m{};
            GetTextMetricsW(dc, &m);
            auto lines = b.wrap ? WrapText(dc, b.t, std::max(1, (int)(q.right - q.left) - 2 * pad)) : std::vector<std::wstring>{b.t};
            int saved = SaveDC(dc);
            IntersectClipRect(dc, q.left, q.top, q.right, q.bottom);
            int y = std::max((int)q.top + p.Y(20), (int)(q.top + q.bottom - (int)lines.size() * m.tmHeight) / 2);
            for (auto& l : lines) {
                SIZE z{0, 0};
                GetTextExtentPoint32W(dc, l.c_str(), (int)l.size(), &z);
                int at = b.align == 3 ? q.right - pad - z.cx : b.align == 2 ? (q.left + q.right - z.cx) / 2 : q.left + pad;
                TextOutW(dc, at, y, l.c_str(), (int)l.size());
                y += m.tmHeight;
            }
            RestoreDC(dc, saved);
            SelectObject(dc, old);
        }
    }
    void Draw(HDC dc, const Paper& p, int n) {
        const Page& g = pages[n];
        int y = top;
        SetTextAlign(dc, TA_TOP | TA_LEFT);
        if (head && g.r1 > 0) { Cells(dc, p, g, 0, 0, y); y += h[0]; }
        Cells(dc, p, g, g.r1, g.r2, y);
        HGDIOBJ old = SelectObject(dc, Font(-1, p));
        std::wstring t = name + L"   Page " + std::to_wstring(n + 1) + L" of " + std::to_wstring(pages.size());
        SIZE z{0, 0};
        GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z);
        TextOutW(dc, (p.w - z.cx) / 2, p.h - top, t.c_str(), (int)t.size());
        SelectObject(dc, old);
    }
};

}  // namespace

PrintJob SheetJob(const Workbook& w, int s, const Area& a) {
    auto g = std::make_shared<SheetPages>();
    g->name = w.sheets[s].name;
    g->cols = a.c2 - a.c1 + 1;
    for (int c = a.c1; c <= a.c2; ++c) { double v = w.ColHidden(s, c) ? 0 : w.ColWidth(s, c); g->colW.push_back(v); g->wide += v > 0 ? (v * 7 + 5) / 96 : 0; }
    std::map<int, int> at;
    for (int r = a.r1; r <= a.r2; ++r) if (!w.RowHidden(s, r)) { at[r] = (int)g->rows.size(); g->rows.push_back(r); }
    std::map<int, int> font;
    int texts = 0, first = 0;
    for (auto it = w.sheets[s].rows.lower_bound(a.r1); it != w.sheets[s].rows.end() && it->first <= a.r2; ++it) {
        if (!at.count(it->first)) continue;
        for (auto& c : it->second.cells) {
            if (c.first < a.c1 || c.first > a.c2 || c.second.t == V_EMPTY) continue;
            Box b;
            b.t = w.Shown(s, it->first, c.first);
            if (b.t.empty()) continue;
            b.r = b.r2 = at[it->first];
            b.c = b.c2 = c.first - a.c1;
            const XfInfo& x = w.Xf(c.second.style);
            auto f = font.find(x.font);
            if (f == font.end()) { f = font.emplace(x.font, (int)g->fonts.size()).first; g->fonts.push_back(w.Font(c.second.style)); }
            b.font = f->second;
            b.align = x.align ? x.align : c.second.t == V_NUM ? 3 : c.second.t == V_STR ? 1 : 2;
            b.wrap = x.wrap || (c.second.t == V_STR && b.t.find(L'\n') != std::wstring::npos);
            if (const Area* m = w.MergeAt(s, it->first, c.first)) {
                b.c2 = std::min(m->c2, a.c2) - a.c1;
                for (int r = m->r1; r <= std::min(m->r2, a.r2); ++r) if (at.count(r)) b.r2 = at[r];
            } else if (c.second.t == V_STR && !b.wrap) b.wrap = true;  // a long text goes on under itself; nothing is cut
            if (!b.r) { ++first; texts += c.second.t == V_STR; }
            g->boxes.push_back(b);
        }
    }
    g->head = g->rows.size() > 1 && first > 1 && texts == first;
    PrintJob j;
    j.name = (w.path.empty() ? L"Access Sheet" : w.path.substr(w.path.find_last_of(L"\\/") + 1)) + L" - " + g->name;
    bool across = g->wide > 6.9;
    j.width = across ? 16838 : 11906;
    j.height = across ? 11906 : 16838;
    j.layout = [g](HDC dc, const Paper& p) { return g->Layout(dc, p); };
    j.draw = [g](HDC dc, const Paper& p, int n) { g->Draw(dc, p, n); };
    return j;
}
