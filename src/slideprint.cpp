// A presentation on paper: whole slides, slides with their notes, several on a page, or only the text.
#include "print.h"

#include <algorithm>

#include "slidedraw.h"
#include "slides.h"
#include "xml.h"

namespace {

struct DeckPages {
    pp::Deck d;
    int kind = HO_SLIDES;
    std::vector<int> slides;
    std::wstring font;
    struct Page { std::vector<int> s; std::vector<std::wstring> text; bool more = false; };
    std::vector<Page> pages;

    HFONT Font(const Paper& p, double pt) const { return CreateFontW(-std::max(1, (int)(pt * p.dy / 72)), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_TT_PRECIS, 0, PROOF_QUALITY, 0, font.substr(0, 31).c_str()); }

    int Layout(HDC dc, const Paper& p) {
        pages.clear();
        if (kind == HO_SLIDES) { for (int s : slides) { pages.emplace_back(); pages.back().s = {s}; } return (int)pages.size(); }
        if (kind != HO_NOTES) {
            size_t n = kind == HO_TWO ? 2 : 6;
            for (size_t i = 0; i < slides.size(); ++i) { if (i % n == 0) pages.emplace_back(); pages.back().s.push_back(slides[i]); }
            return (int)pages.size();
        }
        HFONT f = Font(p, 12);
        HGDIOBJ old = SelectObject(dc, f);
        TEXTMETRICW m{};
        GetTextMetricsW(dc, &m);
        int step = m.tmHeight + m.tmExternalLeading, w = p.w - 2 * p.X(1300);
        for (int s : slides) {
            std::vector<std::wstring> v;
            std::wstring t = d.Notes(s);
            if (!t.empty()) v = WrapText(dc, t, w);
            size_t at = 0;
            for (bool first = true; first || at < v.size(); first = false) {
                Page g;
                g.more = !first;
                g.s = {s};
                int room = first ? p.h / 2 - p.Y(1300) : p.h - 2 * p.Y(1300);
                size_t n = std::max(1, room / std::max(1, step));
                for (; n && at < v.size(); --n) g.text.push_back(v[at++]);
                pages.push_back(g);
            }
        }
        SelectObject(dc, old);
        DeleteObject(f);
        return (int)pages.size();
    }
    void Slide(HDC dc, const Paper& p, RECT r, int s) const {
        double w, h;
        d.Size(w, h);
        double k = std::min((r.right - r.left) / w * 1.0, (r.bottom - r.top) / h);
        int cw = (int)(w * k), ch = (int)(h * k), x = r.left + (r.right - r.left - cw) / 2, y = r.top + (r.bottom - r.top - ch) / 2;
        RECT q{x, y, x + cw, y + ch};
        pp::DrawSlide(dc, q, d, s);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, p.dx / 144), RGB(128, 128, 128)), op = (HPEN)SelectObject(dc, pen);
        HGDIOBJ b = SelectObject(dc, GetStockObject(NULL_BRUSH));
        if (kind != HO_SLIDES) Rectangle(dc, q.left, q.top, q.right, q.bottom);
        SelectObject(dc, b);
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    void Draw(HDC dc, const Paper& p, int n) const {
        const Page& g = pages[n];
        SetTextAlign(dc, TA_TOP | TA_LEFT);
        if (kind == HO_SLIDES) { Slide(dc, p, {p.X(400), p.Y(400), p.w - p.X(400), p.h - p.Y(400)}, g.s[0]); return; }
        HFONT f = Font(p, kind == HO_NOTES ? 12 : 9);
        HGDIOBJ old = SelectObject(dc, f);
        SetBkMode(dc, TRANSPARENT);
        TEXTMETRICW m{};
        GetTextMetricsW(dc, &m);
        auto number = [&](const std::wstring& t, int y) { SetTextColor(dc, 0); SIZE z{0, 0}; GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z); TextOutW(dc, (p.w - z.cx) / 2, y, t.c_str(), (int)t.size()); };
        if (kind == HO_NOTES) {
            int y = p.Y(1000);
            if (!g.more) { Slide(dc, p, {p.X(1300), p.Y(900), p.w - p.X(1300), p.h / 2 - p.Y(300)}, g.s[0]); SelectObject(dc, f); y = p.h / 2; }
            SetTextColor(dc, 0);
            for (auto& l : g.text) { TextOutW(dc, p.X(1300), y, l.c_str(), (int)l.size()); y += m.tmHeight + m.tmExternalLeading; }
            number(L"Slide " + std::to_wstring(g.s[0] + 1), p.h - p.Y(800));
        } else {
            int cols = kind == HO_TWO ? 1 : 2, rows = kind == HO_TWO ? 2 : 3, w = (p.w - 2 * p.X(900)) / cols, h = (p.h - 2 * p.Y(1000)) / rows;
            for (size_t i = 0; i < g.s.size(); ++i) {
                int x = p.X(900) + (int)(i % cols) * w, y = p.Y(1000) + (int)(i / cols) * h;
                Slide(dc, p, {x + p.X(100), y + p.Y(100), x + w - p.X(100), y + h - p.Y(400)}, g.s[i]);
                SelectObject(dc, f);
                SetTextColor(dc, 0);
                std::wstring t = L"Slide " + std::to_wstring(g.s[i] + 1);
                SIZE z{0, 0};
                GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z);
                TextOutW(dc, x + (w - z.cx) / 2, y + h - p.Y(360), t.c_str(), (int)t.size());
            }
        }
        SelectObject(dc, old);
        DeleteObject(f);
    }
};

}  // namespace

PrintJob DeckJob(const pp::Deck& deck, int kind, bool hidden, const RenderOptions& o) {
    std::vector<int> slides;
    for (int i = 0; i < deck.Count(); ++i) if (hidden || !deck.Hidden(i)) slides.push_back(i);
    std::wstring name = deck.path.empty() ? L"Access Slides" : deck.path.substr(deck.path.find_last_of(L"\\/") + 1);
    if (kind == HO_OUTLINE) {  // as a document: each title a heading, the texts under it
        Document d;
        d.displayFont = o.font;
        NewDocument(d);
        d.blocks.clear();
        for (int s : slides) {
            Block h;
            Run r;
            r.text = std::to_wstring(s + 1) + L". " + (deck.Title(s).empty() ? L"Slide without a title" : deck.Title(s));
            for (auto& c : r.text) if (c == L'\n') c = L' ';
            h.p.heading = 2;
            h.p.runs.push_back(r);
            d.blocks.push_back(h);
            auto objs = deck.Objects(s);
            for (size_t i = 0; i < objs.size(); ++i) {
                if (objs[i].IsTitle() || objs[i].IsFooter()) continue;
                std::wstring t;
                pp::TextAt a;
                a.slide = s;
                a.obj = (int)i;
                if (objs[i].kind == pp::OB_TEXT) { t = deck.Text(a); if (t.find(L'\xFFFC') != std::wstring::npos) t = pp::SpokenText(objs[i].node->Kid("p:txBody")); }
                else if (objs[i].kind != pp::OB_GROUP && !deck.Decorative(objs[i])) t = deck.ObjWords(s, objs[i], true);
                std::vector<pp::ParaLook> looks;
                if (objs[i].kind == pp::OB_TEXT) looks = deck.ParaLooks(a);
                size_t k = 0, n = 0;
                while (k < t.size()) {
                    size_t e = t.find(L'\n', k);
                    if (e == std::wstring::npos) e = t.size();
                    Block b;
                    Run q;
                    q.text = t.substr(k, e - k);
                    if (!q.text.empty()) {
                        b.p.runs.push_back(q);
                        if (n < looks.size() && looks[n].bullet) { b.p.list = looks[n].bullet == 2 ? LT_NUMBER : LT_BULLET; b.p.listLevel = (uint8_t)std::min(8, looks[n].level); }
                        b.p.spAfter = 60;
                        d.blocks.push_back(b);
                    }
                    k = e + 1;
                    ++n;
                }
            }
        }
        if (d.blocks.empty()) d.blocks.emplace_back();
        d.page.pageNumbers = 1;
        Paginate(d, false);
        PrintJob j = WordJob(d, o);
        j.name = name;
        return j;
    }
    auto g = std::make_shared<DeckPages>();
    g->d = deck;
    g->kind = kind;
    g->slides = slides;
    g->font = o.font;
    PrintJob j;
    j.name = name;
    j.width = kind == HO_SLIDES ? 16838 : 11906;
    j.height = kind == HO_SLIDES ? 11906 : 16838;
    j.layout = [g](HDC dc, const Paper& p) { return g->Layout(dc, p); };
    j.draw = [g](HDC dc, const Paper& p, int n) { g->Draw(dc, p, n); };
    return j;
}
