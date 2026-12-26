// Saving a presentation as PDF: each slide a page. What is not text is a picture; the texts lie over it as real
// text, in the reading order, with their headings, lists and tables.
#include "pdfexport.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app.h"
#include "slidedraw.h"
#include "slideui.h"

using pdfw::Piece;

namespace {
struct Bit { const pp::Node* body; int para, line; bool sign; double x, base, w; std::wstring text; pp::CharLook look; double px; XFORM m; };
struct Sink : pp::TextSink {
    HDC dc = nullptr;
    std::vector<Bit> bits;
    void Text(const pp::Obj*, const pp::Node* body, int para, int line, bool sign, double x, double base, double w, const std::wstring& t, const pp::CharLook& c, double px) override {
        Bit b{body, para, line, sign, x, base, w, t, c, px, {1, 0, 0, 1, 0, 0}};
        if (GetGraphicsMode(dc) == GM_ADVANCED) GetWorldTransform(dc, &b.m);
        bits.push_back(b);
    }
};

class DeckPdf {
public:
    DeckPdf(const pp::Deck& d, pdfw::Writer& w, LongWork& work) : d_(d), w_(w), work_(work) {}
    int hidden = 0;
    void Write(bool notes);
private:
    const pp::Deck& d_;
    pdfw::Writer& w_;
    LongWork& work_;
    std::vector<Bit> bits_;
    double pt_ = 1, h_ = 540;   // points in a pixel of the picture
    int page_ = 0;
    void Put(const Bit& b, int elem);
    bool Body(const pp::Node* body, const std::vector<pp::ParaLook>& looks, int parent, const char* type);
    void Slide(int s, int doc);
    void NotesPage(int s, int sect);
};
void DeckPdf::Put(const Bit& b, int elem) {
    pdfw::Para p;
    Piece q;
    q.text = b.text;
    for (auto& c : q.text) if (c == L'\t') c = L' ';
    q.look.face = b.look.font;
    q.look.size = b.px * pt_;
    q.look.bold = b.look.b;
    q.look.italic = b.look.i;
    q.look.underline = b.look.u;
    q.look.color = (uint32_t)strtoul(b.look.color.c_str(), nullptr, 16);
    p.pieces.push_back(q);
    pdfw::Shape s;
    s.width = 1e6;
    w_.Set(p, s);
    if (p.lines.empty()) return;
    double own = 0;
    for (auto& t : p.lines[0].parts) own += t.w;
    double k = b.w > 0 && own > 0 ? b.w * pt_ / own : 1;  // as wide as in the picture
    if (k < 0.8 || k > 1.25) k = 1;
    double X = b.m.eM11 * b.x + b.m.eM21 * b.base + b.m.eDx, Y = b.m.eM12 * b.x + b.m.eM22 * b.base + b.m.eDy;
    w_.On(page_) += "q " + pdfw::Num(b.m.eM11 * k) + " " + pdfw::Num(-b.m.eM12 * k) + " " + pdfw::Num(-b.m.eM21) + " " + pdfw::Num(b.m.eM22) + " " + pdfw::Num(X * pt_) + " " + pdfw::Num(h_ - Y * pt_) + " cm\n";
    std::map<int, int> none;
    if (elem < 0) w_.Nothing(page_);
    w_.DrawLine(page_, p, p.lines[0], 0, h_, elem, none);
    w_.End(page_);
    w_.On(page_) += "Q\n";
}
// The paragraphs of a text. type: of a paragraph that is not in a list
bool DeckPdf::Body(const pp::Node* body, const std::vector<pp::ParaLook>& looks, int parent, const char* type) {
    std::map<int, std::vector<const Bit*>> paras;
    for (auto& b : bits_) if (b.body == body) paras[b.para].push_back(&b);
    std::vector<int> lists;
    for (auto& p : paras) {
        bool bullet = false;
        std::wstring all;
        for (auto b : p.second) { bullet |= b->sign; if (!b->sign) all += b->text; }
        if (all.find_first_not_of(L" \t") == std::wstring::npos) continue;
        int e;
        if (bullet) {
            int level = p.first < (int)looks.size() ? looks[p.first].level : 0;
            while ((int)lists.size() > level + 1) lists.pop_back();
            while ((int)lists.size() < level + 1) lists.push_back(w_.Elem("L", lists.empty() ? parent : lists.back()));
            int li = w_.Elem("LI", lists.back()), lbl = w_.Elem("Lbl", li);
            for (auto b : p.second) if (b->sign) Put(*b, lbl);
            e = w_.Elem("LBody", li);
        } else { lists.clear(); e = w_.Elem(type, parent); }
        std::wstring g = LanguageOf(all);
        if (!g.empty() && g != w_.language) w_.Lang(e, g);
        for (auto b : p.second) if (!b->sign) Put(*b, e);
    }
    return !paras.empty();
}
void DeckPdf::Slide(int s, int doc) {
    double ew, eh;
    d_.Size(ew, eh);
    double pw = ew / 12700;
    h_ = eh / 12700;
    page_ = w_.AddPage(pw, h_);
    int px = (int)std::lround(std::min(2000.0, std::max(1000.0, pw * 2))), py = (int)std::lround(px * eh / ew);
    pt_ = pw / px;
    // the picture, and the texts on their way into it
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), px, -py, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    Sink sink;
    if (bm) {
        HGDIOBJ old = SelectObject(dc, bm);
        RECT r{0, 0, px, py};
        sink.dc = dc;
        pp::g_textSink = &sink;
        pp::DrawSlide(dc, r, d_, s);
        pp::g_textSink = nullptr;
        GdiFlush();
        const uint32_t* v = (const uint32_t*)bits;
        bool plain = true;
        for (size_t i = 1; plain && i < (size_t)px * py; ++i) plain = ((v[i] ^ v[0]) & 0xFFFFFF) == 0;
        w_.Nothing(page_);
        if (plain) w_.Box(page_, 0, 0, pw, h_, v[0] & 0xFFFFFF);
        else w_.Picture(page_, w_.Image((const uint8_t*)bits, px, py, px * 4, false), 0, 0, pw, h_);
        w_.End(page_);
        SelectObject(dc, old);
        DeleteObject(bm);
    }
    DeleteDC(dc);
    bits_ = std::move(sink.bits);
    int sect = w_.Elem("Sect", doc);
    std::wstring title = d_.Title(s);
    for (auto& c : title) if (c < 32) c = L' ';
    w_.marks.push_back({1, title.empty() ? L"Slide " + std::to_wstring(s + 1) : title, page_, 0});
    if (w_.title.empty()) w_.title = title;
    std::set<const pp::Node*> done;
    auto objs = d_.Objects(s);
    for (auto& o : objs) {
        if (o.kind == pp::OB_GROUP && d_.Alt(o).empty()) continue;
        if (o.kind == pp::OB_TABLE) {
            pp::Table t = d_.TableOf(o);
            int table = w_.Elem("Table", sect);
            for (int r = 0; r < t.rows; ++r) {
                int tr = w_.Elem("TR", table);
                for (int c = 0; c < t.cols; ++c) {
                    auto& x = t.cells[r][c];
                    if (!x.node || x.merged) continue;
                    bool th = t.head && r == 0;
                    int td = w_.Elem(th ? "TH" : "TD", tr);
                    std::string a = th ? "/Scope/Column" : "";
                    if (x.span > 1) a += "/ColSpan " + std::to_string(x.span);
                    if (x.down > 1) a += "/RowSpan " + std::to_string(x.down);
                    if (!a.empty()) w_.Attr(td, "/O/Table" + a);
                    const pp::Node* b = x.node->Kid("a:txBody");
                    if (b) { Body(b, d_.Looks(s, &o, b), td, "P"); done.insert(b); }
                }
            }
            continue;
        }
        const pp::Node* b = o.node ? o.node->Kid("p:txBody") : nullptr;
        bool any = false;
        if (b) { done.insert(b); any = Body(b, d_.Looks(s, &o, b), sect, o.IsTitle() ? "H1" : "P"); }
        bool pic = o.kind != pp::OB_TEXT && o.kind != pp::OB_LINE && o.kind != pp::OB_GROUP;
        std::wstring alt = d_.Alt(o);
        if (d_.Decorative(o) || (!pic && (alt.empty() || any))) continue;
        std::wstring words = o.kind == pp::OB_CHART ? d_.ChartWords(s, o) : o.kind == pp::OB_DIAGRAM ? d_.DiagramText(s, o) : L"";
        if (alt.empty()) alt = d_.KindName(o) + (o.kind == pp::OB_PICTURE ? L" without a description" : L"");
        if (!words.empty()) alt += L". " + words;
        for (auto& c : alt) if (c < 32) c = L' ';
        int f = w_.Elem("Figure", sect);
        w_.Alt(f, alt);
        pp::Box p = d_.Place(s, o);
        double x = p.x / 12700, y = p.y / 12700, w = std::max(1.0, p.w / 12700), h = std::max(1.0, p.h / 12700);
        std::string place = pdfw::Num(x) + " " + pdfw::Num(h_ - y - h) + " ";
        w_.Attr(f, "/O/Layout/BBox[" + place + pdfw::Num(x + w) + " " + pdfw::Num(h_ - y) + "]");
        w_.Begin(page_, f);  // it is in the picture of the slide: here is only its place
        w_.On(page_) += place + pdfw::Num(w) + " " + pdfw::Num(h) + " re n\n";
        w_.End(page_);
    }
    // texts of diagrams were said with the picture; those of the design are only decoration
    std::set<const pp::Node*> rest;
    for (auto& b : bits_) if (!done.count(b.body)) Put(b, -1);
}
void DeckPdf::NotesPage(int s, int sect) {
    std::wstring t = d_.Notes(s);
    if (t.find_first_not_of(L" \n\v\t") == std::wstring::npos) return;
    double ew, eh;
    d_.Size(ew, eh);
    double pw = ew / 12700, m = 40, y = m;
    page_ = w_.AddPage(pw, h_);
    auto para = [&](const std::wstring& x, double size, bool head) {
        pdfw::Para p;
        Piece q;
        q.text = x;
        q.look.size = size;
        q.look.bold = head;
        p.pieces.push_back(q);
        pdfw::Shape sp;
        sp.width = pw - m * 2;
        w_.Set(p, sp);
        int e = w_.Elem(head ? "H2" : "P", sect);
        std::wstring g = LanguageOf(x);
        if (!g.empty() && g != w_.language) w_.Lang(e, g);
        std::map<int, int> none;
        for (auto& l : p.lines) { double h = l.up + l.down; if (y + h > h_ - m && y > m) { page_ = w_.AddPage(pw, h_); y = m; } w_.DrawLine(page_, p, l, m, y + l.up, e, none); y += h; }
        y += 6;
    };
    para(L"Notes of slide " + std::to_wstring(s + 1), 16, true);
    for (size_t a = 0; a <= t.size();) { size_t e = std::min(t.size(), t.find(L'\n', a)); if (e > a) para(t.substr(a, e - a), 14, false); a = e + 1; }
}
void DeckPdf::Write(bool notes) {
    std::wstring sample;
    for (int s = 0; s < d_.Count(); ++s) for (auto& o : d_.Objects(s)) if (o.node) if (auto b = o.node->Kid("p:txBody")) sample += pp::PlainText(b);
    w_.language = LanguageOf(sample);
    if (w_.language.empty()) w_.language = L"en-IN";
    for (int s = 0; s < d_.Count(); ++s) {
        if (d_.Hidden(s)) { ++hidden; continue; }
        if (!work_.Go(s, d_.Count())) return;
        Slide(s, 0);
        if (notes) NotesPage(s, 0);
    }
    if (!w_.Pages()) w_.AddPage(720, 540);
}
}  // namespace

std::wstring SaveDeckAsPdf(const std::wstring* to, bool notes) {
    std::wstring path, said;
    if (!to) {
        bool any = false;
        for (int s = 0; s < g_deck.Count(); ++s) any |= !g_deck.Hidden(s) && g_deck.Notes(s).find_first_not_of(L" \n\v\t") != std::wstring::npos;
        if (any) {
            int r = Msg(L"Put the speaker notes in the PDF file too? They come after each slide, on pages of their own.", MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON2, g_slideWin);
            if (r == IDCANCEL) return L"";
            notes = r == IDYES;
        }
        if (!AskPdfName(g_slideWin, g_deck.path, path)) return L"";
    } else path = *to;
    SendSpeech(L"Saving as PDF...", true);
    LongWork work(g_slideWin, L"Saving as PDF");
    pdfw::Writer w;
    DeckPdf d(g_deck, w, work);
    d.Write(notes);
    if (w.title.empty()) { size_t s = path.find_last_of(L"\\/"); w.title = path.substr(s == std::wstring::npos ? 0 : s + 1); w.title.resize(w.title.size() - std::min<size_t>(w.title.size(), 4)); }
    if (FinishPdf(w, work, g_slideWin, path, said) && d.hidden) said += L" " + std::to_wstring(d.hidden) + (d.hidden == 1 ? L" hidden slide is" : L" hidden slides are") + L" left out.";
    return said;
}
