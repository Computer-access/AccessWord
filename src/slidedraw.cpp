#include "slidedraw.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <objidl.h>
using std::max;
using std::min;
#include <gdiplus.h>

#include "chart.h"
#include "xml.h"

namespace pp {

namespace G = Gdiplus;

static void Start() {
    static ULONG_PTR token;
    if (token) return;
    G::GdiplusStartupInput in;
    G::GdiplusStartup(&token, &in, nullptr);
}
static int Hex(const std::string& c, int i) { return c.size() == 6 ? (int)strtol(c.substr(i, 2).c_str(), nullptr, 16) : 0; }
static COLORREF Rgb(const std::string& c) { return RGB(Hex(c, 0), Hex(c, 2), Hex(c, 4)); }
static G::Color Argb(const std::string& c, double a = 1) { return G::Color((BYTE)std::lround(255 * a), (BYTE)Hex(c, 0), (BYTE)Hex(c, 2), (BYTE)Hex(c, 4)); }

// ---------------------------------------------------------------- text
struct Piece { std::wstring text; CharLook look; double w = 0; };
struct TextLine { std::vector<Piece> bits; double w = 0, up = 0, down = 0, x = 0, step = 0; int para = 0; std::wstring sign; double signX = 0; CharLook signLook; int align = 0; bool last = false; };

static HFONT Font(const CharLook& c, double px) {
    return CreateFontW(-std::max(1, (int)std::lround(px)), 0, 0, 0, c.b ? FW_BOLD : FW_NORMAL, c.i, c.u, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, 0, g_smoothText ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY, 0, c.font.substr(0, 31).c_str());
}
static bool SameLook(const CharLook& a, const CharLook& b) { return a.b == b.b && a.i == b.i && a.u == b.u && a.size == b.size && a.font == b.font && a.color == b.color && a.baseline == b.baseline; }

static std::wstring NumberSign(const std::string& type, int n) {
    std::wstring d = std::to_wstring(n);
    bool alpha = type.compare(0, 5, "alpha") == 0, roman = type.compare(0, 5, "roman") == 0, upper = type.find("Uc") != std::string::npos;
    if (alpha) { d.clear(); for (int k = n; k > 0; k = (k - 1) / 26) d.insert(d.begin(), (wchar_t)((upper ? L'A' : L'a') + (k - 1) % 26)); }
    if (roman) {
        static const struct { int v; const wchar_t* s; } r[] = {{1000, L"m"}, {900, L"cm"}, {500, L"d"}, {400, L"cd"}, {100, L"c"}, {90, L"xc"}, {50, L"l"}, {40, L"xl"}, {10, L"x"}, {9, L"ix"}, {5, L"v"}, {4, L"iv"}, {1, L"i"}};
        d.clear();
        for (auto& x : r) for (; n >= x.v; n -= x.v) d += x.s;
        if (upper) for (auto& c : d) c = (wchar_t)towupper(c);
    }
    if (type.find("ParenBoth") != std::string::npos) return L"(" + d + L")";
    if (type.find("ParenR") != std::string::npos) return d + L")";
    if (type.find("Plain") != std::string::npos) return d;
    return d + L".";
}

// Breaks a text into lines. k: pixels in an EMU.
static std::vector<TextLine> Lines(HDC dc, const Deck& d, int s, const Obj* o, const Node* tx, const BodyLook& f, double width, double k, double& height) {
    std::vector<TextLine> out;
    height = 0;
    if (!tx) return out;
    auto looks = d.Looks(s, o, tx);
    size_t n = 0;
    int number[9] = {0}, lastLevel = -1;
    std::string numType[9];
    double y = 0;
    for (auto& p : tx->kids) {
        if (!p->Is("a:p") || n >= looks.size()) continue;
        const ParaLook& q = looks[n];
        std::vector<Piece> bits;
        CharLook endLook = d.RunLook(q, s, p->Kid("a:endParaRPr"));
        for (auto& r : p->kids) {
            Piece b;
            b.look = d.RunLook(q, s, r->Kid("a:rPr"));
            if (r->Is("a:r") || r->Is("a:fld")) for (auto& t : r->kids) if (t->Is("a:t")) b.text += Utf8ToWide(t->Text());
            if (r->Is("a:fld") && r->Attr("type") == "slidenum") b.text = std::to_wstring(s + 1);
            if (r->Is("a:br")) b.text = L"\n";
            if (!b.text.empty()) bits.push_back(b);
        }
        std::wstring sign;
        bool any = !bits.empty();
        if (q.bullet == 2 && any) {
            int& c = number[q.level];
            if (numType[q.level] != q.numType || c == 0) c = q.numStart; else ++c;
            numType[q.level] = q.numType;
            sign = NumberSign(q.numType, c);
        } else if (any && q.level <= std::max(0, lastLevel)) number[q.level] = 0;
        if (any) { for (int i = q.level + 1; i < 9; ++i) number[i] = 0; lastLevel = q.level; }
        if ((q.bullet == 1 || q.bullet == 3) && any) sign = q.bullet == 1 && !q.sign.empty() && q.sign[0] < 0xF000 ? q.sign : L"\x2022";
        TextLine line;
        double left = q.marL * k, first = (q.marL + q.indent) * k;
        auto fresh = [&](bool start) {
            line = TextLine();
            line.para = (int)n;
            line.align = q.align;
            line.x = start && sign.empty() ? std::max(0.0, first) : left;
            if (start && !sign.empty()) { line.sign = sign; line.signX = std::max(0.0, first); line.signLook = bits[0].look; line.signLook.u = false; line.x = std::max(left, line.signX); }
        };
        auto metric = [&](const CharLook& c, double& up, double& down) {
            HFONT h = Font(c, c.size * f.scale * kPt * k), old = (HFONT)SelectObject(dc, h);
            TEXTMETRICW m;
            GetTextMetricsW(dc, &m);
            up = m.tmAscent;
            down = m.tmDescent;
            SelectObject(dc, old);
            DeleteObject(h);
        };
        auto finish = [&](bool last, const CharLook& c) {
            if (line.bits.empty()) metric(c, line.up, line.down);
            double h = line.up + line.down;
            line.last = last;
            line.step = q.linePts > 0 ? q.linePts * f.scale * kPt * k : h * std::max(0.3, q.linePct - f.lineCut);
            y += line.step;
            out.push_back(line);
        };
        double size = (bits.empty() ? endLook.size : bits[0].look.size) * f.scale * kPt * k * 1.2;
        double before = q.before * f.scale * kPt * k + q.beforePct * size, after = q.after * f.scale * kPt * k + q.afterPct * size;
        if (!out.empty()) { y += before; out.back().step += before; }
        fresh(true);
        double room = std::max(8.0, width - line.x);
        for (auto& b : bits) {
            HFONT h = Font(b.look, b.look.size * f.scale * kPt * k * (b.look.baseline ? 0.67 : 1)), old = (HFONT)SelectObject(dc, h);
            TEXTMETRICW m;
            GetTextMetricsW(dc, &m);
            auto put = [&](const std::wstring& t, double w) {
                if (!line.bits.empty() && SameLook(line.bits.back().look, b.look)) { line.bits.back().text += t; line.bits.back().w += w; }
                else { Piece x; x.text = t; x.look = b.look; x.w = w; line.bits.push_back(x); }
                line.w += w;
                line.up = std::max(line.up, (double)m.tmAscent);
                line.down = std::max(line.down, (double)m.tmDescent);
            };
            auto wide = [&](const std::wstring& t) { SIZE z{0, 0}; GetTextExtentPoint32W(dc, t.c_str(), (int)t.size(), &z); return (double)z.cx; };
            for (size_t i = 0; i < b.text.size();) {
                if (b.text[i] == L'\n') { finish(false, b.look); fresh(false); room = std::max(8.0, width - line.x); ++i; continue; }
                size_t e = i;
                while (e < b.text.size() && b.text[e] != L' ' && b.text[e] != L'\n' && b.text[e] != L'\t') ++e;
                size_t sp = e;
                while (sp < b.text.size() && (b.text[sp] == L' ' || b.text[sp] == L'\t')) ++sp;
                std::wstring word = b.text.substr(i, e - i), all = b.text.substr(i, sp - i);
                for (auto& c : all) if (c == L'\t') c = L' ';
                double w = wide(word);
                if (f.wrap && line.w + w > room + 0.5 && !line.bits.empty()) { finish(false, b.look); fresh(false); room = std::max(8.0, width - line.x); }
                while (f.wrap && w > room + 0.5 && word.size() > 1) {  // a word longer than the line
                    int fit = 1;
                    SIZE z;
                    GetTextExtentExPointW(dc, word.c_str(), (int)word.size(), (int)room, &fit, nullptr, &z);
                    fit = std::max(1, std::min(fit, (int)word.size() - 1));
                    std::wstring a = word.substr(0, fit);
                    put(a, wide(a));
                    finish(false, b.look);
                    fresh(false);
                    room = std::max(8.0, width - line.x);
                    word.erase(0, fit);
                    all.erase(0, fit);
                    w = wide(word);
                }
                put(all, wide(all));
                i = sp;
            }
            SelectObject(dc, old);
            DeleteObject(h);
        }
        finish(true, endLook);
        y += after;
        if (!out.empty()) out.back().step += after;
        ++n;
    }
    height = y;
    return out;
}

thread_local TextSink* g_textSink;
thread_local bool g_smoothText;
static void DrawText2(HDC dc, const Deck& d, int s, const Obj* o, const Node* tx, BodyLook f, RECT box, double k, const char* color = nullptr, bool bold = false, const std::set<int>* skip = nullptr) {
    double w = box.right - box.left - (f.l + f.r) * k, h = 0;
    auto lines = Lines(dc, d, s, o, tx, f, w, k, h);
    double y = box.top + f.t * k, room = box.bottom - box.top - (f.t + f.b) * k;
    if (f.anchor == 1) y += (room - h) / 2; else if (f.anchor == 2) y += room - h;
    SetBkMode(dc, TRANSPARENT);
    SetTextAlign(dc, TA_BASELINE | TA_LEFT);
    auto draw = [&](double x, double at, const std::wstring& t, CharLook c, double wide, int para, int line, bool sign) {
        if (color) c.color = color;
        if (bold) c.b = true;
        if (g_textSink) { g_textSink->Text(o, tx, para, line, sign, x, at - c.baseline / 100000.0 * c.size * f.scale * kPt * k, wide, t, c, c.size * f.scale * kPt * k * (c.baseline ? 0.67 : 1)); return; }
        HFONT font = Font(c, c.size * f.scale * kPt * k * (c.baseline ? 0.67 : 1)), old = (HFONT)SelectObject(dc, font);
        SetTextColor(dc, Rgb(c.color));
        at -= c.baseline / 100000.0 * c.size * f.scale * kPt * k;
        TextOutW(dc, (int)std::lround(x), (int)std::lround(at), t.c_str(), (int)t.size());
        SelectObject(dc, old);
        DeleteObject(font);
    };
    for (auto& l : lines) {
        if (skip && skip->count(l.para)) { y += l.step; continue; }
        double x = box.left + f.l * k, space = w - l.x - l.w, dx = l.align == 1 ? space / 2 : l.align == 2 ? space : 0;
        if (!f.wrap && l.align == 0 && f.anchor == 1) dx = 0;
        double base = y + l.up;
        int line = (int)(&l - &lines[0]);
        if (!l.sign.empty()) draw(x + l.signX + dx, base, l.sign, l.signLook, 0, l.para, line, true);
        double at = x + l.x + dx;
        for (auto& b : l.bits) { draw(at, base, b.text, b.look, b.w, l.para, line, false); at += b.w; }
        y += l.step;
    }
    SetTextAlign(dc, TA_TOP | TA_LEFT);
}

static HDC MeasureDC() { static thread_local HDC dc = CreateCompatibleDC(nullptr); return dc; }
static const double kMeasure = 4.0 / 9525;  // four pixels for each of the screen, so that rounding does not count

double TextHeight(const Deck& d, const TextAt& a, double scale, double lineCut, bool full) {
    auto v = d.Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return 0;
    Box b = d.Place(a.slide, v[a.obj]);
    BodyLook f = d.Frame(a);
    f.scale = scale;
    f.lineCut = lineCut;
    double w = b.w, h;
    if (a.r >= 0) { Table t = d.TableOf(v[a.obj]); w = 0; for (int c = a.c; c < std::min(t.cols, a.c + t.cells[a.r][a.c].span); ++c) w += t.width[c]; }
    Lines(MeasureDC(), d, a.slide, &v[a.obj], d.Body(a), f, (w - f.l - f.r) * kMeasure, kMeasure, h);
    return h / kMeasure + (full ? f.t + f.b : 0);
}
void Fit(Deck& d, const TextAt& a) {
    if (a.obj == kNotes || a.r >= 0) return;
    auto v = d.Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size() || v[a.obj].kind != OB_TEXT || v[a.obj].IsFooter()) return;
    BodyLook f = d.Frame(a);
    if (!f.upright) return;
    Box b = d.Place(a.slide, v[a.obj]);
    if (!b.ok || b.h <= 0) return;
    if (f.grow) { d.SetHeight(a, TextHeight(d, a)); return; }
    if (!f.shrink) return;
    static const double steps[][2] = {{1, 0}, {1, 0.1}, {0.925, 0.1}, {0.925, 0.2}, {0.85, 0.2}, {0.775, 0.2}, {0.7, 0.2}, {0.625, 0.2}, {0.55, 0.2}, {0.475, 0.2}, {0.4, 0.2}, {0.325, 0.2}, {0.25, 0.2}};
    for (auto& s : steps) if (TextHeight(d, a, s[0], s[1]) <= b.h + 3000 || &s == &steps[12]) { d.SetFit(a, s[0], s[1]); return; }
}

// ---------------------------------------------------------------- shapes
// ---------------------------------------------------------------- charts
void DrawChart(HDC dc, const RECT& to, const Chart& c, const ChartLook& l) {
    Start();
    G::RectF r((float)to.left, (float)to.top, (float)(to.right - to.left), (float)(to.bottom - to.top));
    const std::string& ink = l.ink;
    double fs = l.size;
    auto small = [&](const std::wstring& t, const G::RectF& r, double size, const std::string& color, UINT how) {
        CharLook c;
        c.font = l.font;
        HFONT f = Font(c, size), old = (HFONT)SelectObject(dc, f);
        SetTextColor(dc, Rgb(color));
        SetBkMode(dc, TRANSPARENT);
        RECT q{(LONG)r.X, (LONG)r.Y, (LONG)(r.X + r.Width), (LONG)(r.Y + r.Height)};
        DrawTextW(dc, t.c_str(), (int)t.size(), &q, how | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
        DeleteObject(f);
    };
    if (c.cats.empty() || c.series.empty()) { small(L"Chart", r, fs, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE); return; }
    G::RectF a = r;
    if (!c.title.empty()) { small(c.title, G::RectF(a.X, a.Y, a.Width, (float)fs * 2), fs * 1.3, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE); a.Y += (float)fs * 2; a.Height -= (float)fs * 2; }
    auto col = [&](size_t i) { return l.accent[i % 6]; };
    bool pie = c.type == CT_PIE || c.type == CT_DOUGHNUT;
    size_t keys = pie ? std::min<size_t>(c.cats.size(), 12) : c.series.size() > 1 ? std::min<size_t>(c.series.size(), 8) : 0;
    if (keys) {
        float w = a.Width * 0.25f, y = a.Y + fs * 0.5;
        G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
        for (size_t i = 0; i < keys; ++i, y += (float)fs * 1.5f) {
            G::SolidBrush b(Argb(col(i)));
            g.FillRectangle(&b, G::RectF(a.X + a.Width - w, y + (float)fs * 0.3f, (float)fs * 0.8f, (float)fs * 0.8f));
            small(pie ? c.cats[i] : c.series[i].name, G::RectF(a.X + a.Width - w + (float)fs * 1.2f, y, w - (float)fs * 1.2f, (float)fs * 1.5f), fs, ink, DT_SINGLELINE | DT_VCENTER);
        }
        a.Width -= w + (float)fs;
    }
    G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
    g.SetSmoothingMode(G::SmoothingModeAntiAlias);
    if (pie) {
        double sum = 0, at = -90;
        for (double v : c.series[0].vals) sum += std::fabs(v);
        float q = std::min(a.Width, a.Height) * 0.92f;
        G::RectF e(a.X + (a.Width - q) / 2, a.Y + (a.Height - q) / 2, q, q);
        for (size_t i = 0; i < c.series[0].vals.size() && sum > 0; ++i) { double w = std::fabs(c.series[0].vals[i]) / sum * 360; G::SolidBrush b(Argb(col(i))); g.FillPie(&b, e, (float)at, (float)w); at += w; }
        if (c.type == CT_DOUGHNUT) { G::SolidBrush b(Argb(l.paper)); e.Inflate(-q * 0.25f, -q * 0.25f); g.FillEllipse(&b, e); }
        return;
    }
    double hi = 0, lo = 0;
    for (auto& e : c.series) for (double v : e.vals) { hi = std::max(hi, v); lo = std::min(lo, v); }
    if (hi == lo) hi = lo + 1;
    bool bar = c.type == CT_BAR, line = c.type == CT_LINE || c.type == CT_SCATTER || c.type == CT_RADAR || c.type == CT_AREA;
    float side = (float)fs * (bar ? 6.f : 3.5f), foot = (float)fs * 1.6f;
    a.X += side; a.Width -= side; a.Height -= foot;
    G::Pen axis(Argb(ink, 0.5), 1);
    size_t n = c.cats.size(), m = c.series.size();
    auto pos = [&](double v) { return (v - lo) / (hi - lo); };
    g.DrawLine(&axis, a.X, a.Y, a.X, a.Y + a.Height);
    g.DrawLine(&axis, a.X, a.Y + a.Height, a.X + a.Width, a.Y + a.Height);
    for (size_t i = 0; i < n; ++i) {
        float w = (bar ? a.Height : a.Width) / n;
        if (bar) small(c.cats[i], G::RectF(a.X - side, a.Y + a.Height - w * (i + 1), side - 4, w), fs, ink, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
        else small(c.cats[i], G::RectF(a.X + w * i, a.Y + a.Height, w, foot), fs, ink, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        if (line) continue;
        for (size_t j = 0; j < m; ++j) {
            G::SolidBrush b(Argb(col(j)));
            float bw = w * 0.7f / m, at = w * i + w * 0.15f + bw * j, z = (float)pos(0), v = (float)pos(c.series[j].vals[i]), l = std::min(z, v), h = std::fabs(v - z);
            if (bar) g.FillRectangle(&b, a.X + a.Width * l, a.Y + a.Height - at - bw, a.Width * h, bw);
            else g.FillRectangle(&b, a.X + at, a.Y + a.Height * (1 - l - h), bw, a.Height * h);
        }
    }
    if (line) for (size_t j = 0; j < m; ++j) {
        std::vector<G::PointF> v;
        for (size_t i = 0; i < n; ++i) v.push_back(G::PointF(a.X + a.Width * (i + 0.5f) / n, a.Y + a.Height * (float)(1 - pos(c.series[j].vals[i]))));
        G::Pen p(Argb(col(j)), (float)std::max(2.0, fs * 0.16));
        if (v.size() > 1) g.DrawLines(&p, v.data(), (int)v.size());
        G::SolidBrush b(Argb(col(j)));
        for (auto& q : v) { float e = std::max(4.f, (float)fs * 0.25f); g.FillEllipse(&b, q.X - e, q.Y - e, 2 * e, 2 * e); }
    }
    small(FormatNumber(hi), G::RectF(bar ? a.X + a.Width - side : a.X - side, bar ? a.Y + a.Height : a.Y, side - 4, foot), fs, ink, DT_RIGHT | DT_SINGLELINE);
}

struct Map { double x = 0, y = 0, fx = 1, fy = 1; };  // slide places to pixels

static std::shared_ptr<G::Image> Read(const std::string& bytes) {
    const std::string* data = &bytes;
    std::shared_ptr<G::Image> img;
    if (HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, data->size())) {
        memcpy(GlobalLock(m), data->data(), data->size());
        GlobalUnlock(m);
        IStream* st = nullptr;
        if (CreateStreamOnHGlobal(m, TRUE, &st) == S_OK) {
            img.reset(G::Image::FromStream(st));
            st->Release();
            if (img && img->GetLastStatus() != G::Ok) img.reset();
        }
    }
    return img;
}
bool DrawPicture(HDC dc, const RECT& to, const std::string& data) {
    Start();
    auto img = Read(data);
    if (!img) return false;
    G::Graphics g(dc);
    g.SetPageUnit(G::UnitPixel);
    g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
    return g.DrawImage(img.get(), G::Rect(to.left, to.top, to.right - to.left, to.bottom - to.top)) == G::Ok;
}
static G::Image* Picture(const Deck& d, const std::string& part) {
    static thread_local std::map<const std::string*, std::shared_ptr<G::Image>> cache;
    const std::string* data = part.empty() ? nullptr : d.Data(part);
    if (!data || data->empty()) return nullptr;
    auto it = cache.find(data);
    if (it != cache.end()) return it->second.get();
    if (cache.size() > 40) cache.clear();
    std::shared_ptr<G::Image> img = Read(*data);
    cache[data] = img;
    return img.get();
}
static std::string BlipPart(const Deck& d, const std::string& part, const Node* fill) {
    const Node* b = fill ? fill->Kid("a:blip") : nullptr;
    return b ? d.Target(part, XmlUnescape(b->Attr("r:embed"))) : "";
}
static void DrawBlip(G::Graphics& g, const Deck& d, const std::string& part, const Node* fill, const G::RectF& r) {
    G::Image* img = Picture(d, BlipPart(d, part, fill));
    if (!img) {
        G::SolidBrush b(G::Color(255, 225, 225, 225));
        g.FillRectangle(&b, r);
        return;
    }
    float w = (float)img->GetWidth(), h = (float)img->GetHeight(), l = 0, t = 0, rr = 0, bb = 0;
    if (const Node* c = fill->Kid("a:srcRect")) { l = (float)(c->Num("l") / 100000); t = (float)(c->Num("t") / 100000); rr = (float)(c->Num("r") / 100000); bb = (float)(c->Num("b") / 100000); }
    g.SetInterpolationMode(G::InterpolationModeHighQualityBilinear);
    g.DrawImage(img, r, w * l, h * t, w * (1 - l - rr), h * (1 - t - bb), G::UnitPixel);
}

static void Points(G::GraphicsPath& p, const G::RectF& r, std::initializer_list<std::pair<double, double>> v) {
    std::vector<G::PointF> q;
    for (auto& x : v) q.push_back(G::PointF(r.X + r.Width * (float)x.first, r.Y + r.Height * (float)x.second));
    p.AddPolygon(q.data(), (int)q.size());
}
static void Outline(G::GraphicsPath& p, const Node* pr, const G::RectF& r) {
    const Node* g = pr ? pr->Kid("a:prstGeom") : nullptr;
    std::string k = g ? std::string(g->Attr("prst")) : "rect";
    if (const Node* c = pr ? pr->Kid("a:custGeom") : nullptr) if (const Node* l = c->Kid("a:pathLst")) {
        for (auto& q : l->kids) {
            if (!q->Is("a:path")) continue;
            double w = q->Num("w"), h = q->Num("h");
            G::PointF at(r.X, r.Y);
            bool good = true;
            auto pt = [&](const Node& n) { double x = n.Num("x", NAN), y = n.Num("y", NAN); if (x != x || y != y) { good = false; return at; } return G::PointF(r.X + (float)(w > 0 ? x / w * r.Width : x / 9525), r.Y + (float)(h > 0 ? y / h * r.Height : y / 9525)); };
            for (auto& m : q->kids) {
                std::vector<G::PointF> v{at};
                for (auto& z : m->kids) if (z->Is("a:pt")) v.push_back(pt(*z));
                if (m->Is("a:close")) { p.CloseFigure(); continue; }
                if (v.size() < 2) continue;
                if (m->Is("a:moveTo")) p.StartFigure();
                else if (m->Is("a:cubicBezTo") && v.size() == 4) p.AddBezier(v[0], v[1], v[2], v[3]);
                else if (m->Is("a:quadBezTo") && v.size() == 3) p.AddBezier(v[0], G::PointF(v[0].X + (v[1].X - v[0].X) * 2 / 3, v[0].Y + (v[1].Y - v[0].Y) * 2 / 3), G::PointF(v[2].X + (v[1].X - v[2].X) * 2 / 3, v[2].Y + (v[1].Y - v[2].Y) * 2 / 3), v[2]);
                else p.AddLine(v[0], v.back());
                at = v.back();
            }
            if (!good) { p.Reset(); p.AddRectangle(r); return; }
        }
        return;
    }
    if (k == "ellipse" || k == "flowChartConnector") p.AddEllipse(r);
    else if (k == "roundRect" || k == "wedgeRoundRectCallout" || k == "flowChartAlternateProcess") {
        double a = 0.16667;
        if (const Node* v = g->Kid("a:avLst")) if (const Node* x = v->Kid("a:gd")) { std::string f(x->Attr("fmla")); if (f.compare(0, 4, "val ") == 0 && k == "roundRect") a = atof(f.c_str() + 4) / 100000; }
        float q = (float)(2 * std::min(0.5, std::max(0.001, a)) * std::min(r.Width, r.Height));
        if (q < 1) { p.AddRectangle(r); return; }
        p.AddArc(r.X, r.Y, q, q, 180, 90);
        p.AddArc(r.X + r.Width - q, r.Y, q, q, 270, 90);
        p.AddArc(r.X + r.Width - q, r.Y + r.Height - q, q, q, 0, 90);
        p.AddArc(r.X, r.Y + r.Height - q, q, q, 90, 90);
        p.CloseFigure();
    }
    else if (k == "triangle") Points(p, r, {{0.5, 0}, {1, 1}, {0, 1}});
    else if (k == "rtTriangle") Points(p, r, {{0, 0}, {1, 1}, {0, 1}});
    else if (k == "diamond" || k == "flowChartDecision") Points(p, r, {{0.5, 0}, {1, 0.5}, {0.5, 1}, {0, 0.5}});
    else if (k == "rightArrow") Points(p, r, {{0, 0.25}, {0.65, 0.25}, {0.65, 0}, {1, 0.5}, {0.65, 1}, {0.65, 0.75}, {0, 0.75}});
    else if (k == "leftArrow") Points(p, r, {{1, 0.25}, {0.35, 0.25}, {0.35, 0}, {0, 0.5}, {0.35, 1}, {0.35, 0.75}, {1, 0.75}});
    else if (k == "downArrow") Points(p, r, {{0.25, 0}, {0.25, 0.65}, {0, 0.65}, {0.5, 1}, {1, 0.65}, {0.75, 0.65}, {0.75, 0}});
    else if (k == "upArrow") Points(p, r, {{0.25, 1}, {0.25, 0.35}, {0, 0.35}, {0.5, 0}, {1, 0.35}, {0.75, 0.35}, {0.75, 1}});
    else if (k == "hexagon") Points(p, r, {{0.22, 0}, {0.78, 0}, {1, 0.5}, {0.78, 1}, {0.22, 1}, {0, 0.5}});
    else if (k == "parallelogram") Points(p, r, {{0.25, 0}, {1, 0}, {0.75, 1}, {0, 1}});
    else if (k == "chevron") Points(p, r, {{0, 0}, {0.7, 0}, {1, 0.5}, {0.7, 1}, {0, 1}, {0.3, 0.5}});
    else if (k == "homePlate") Points(p, r, {{0, 0}, {0.75, 0}, {1, 0.5}, {0.75, 1}, {0, 1}});
    else if (k == "star5") { std::vector<G::PointF> v; for (int i = 0; i < 10; ++i) { double t = -1.5707963 + i * 0.6283185, q = i % 2 ? 0.2 : 0.5; v.push_back(G::PointF(r.X + r.Width * (float)(0.5 + q * std::cos(t)), r.Y + r.Height * (float)(0.52 + q * std::sin(t)))); } p.AddPolygon(v.data(), 10); }
    else p.AddRectangle(r);
}

struct Painter {
    HDC dc;
    const Deck& d;
    int s;
    double k;      // pixels in an EMU
    int mark;
    std::vector<Obj> objs;
    const Unseen* hide = nullptr;

    G::RectF Px(const Box& b, const Map& m) const { return G::RectF((float)(m.x + b.x * m.fx), (float)(m.y + b.y * m.fy), (float)(b.w * m.fx), (float)(b.h * m.fy)); }

    // false: nothing to fill with
    bool Fill(G::Graphics& g, const std::string& part, const Node* pr, const Node* style, G::GraphicsPath& path, const G::RectF& r) {
        const Node* f = nullptr;
        if (pr) for (auto n : {"a:noFill", "a:solidFill", "a:gradFill", "a:blipFill", "a:pattFill", "a:grpFill"}) if (const Node* x = pr->Kid(n)) { f = x; break; }
        double a = 1;
        if (!f) {
            const Node* ref = style ? style->Kid("a:fillRef") : nullptr;
            if (!ref || ref->Int("idx") == 0) return false;
            G::SolidBrush b(Argb(d.Color(s, ref, "FFFFFF", &a), a));
            g.FillPath(&b, &path);
            return true;
        }
        if (f->Is("a:noFill") || f->Is("a:grpFill")) return false;
        if (f->Is("a:blipFill")) {
            G::GraphicsState st = g.Save();
            g.SetClip(&path, G::CombineModeIntersect);
            DrawBlip(g, d, part, f, r);
            g.Restore(st);
            return true;
        }
        if (f->Is("a:gradFill")) {
            std::vector<std::pair<double, G::Color>> v;
            if (const Node* l = f->Kid("a:gsLst")) for (auto& x : l->kids) if (x->Is("a:gs")) { a = 1; std::string c = d.Color(s, x.get(), "FFFFFF", &a); v.push_back({x->Num("pos") / 100000, Argb(c, a)}); }
            std::sort(v.begin(), v.end(), [](auto& p, auto& q) { return p.first < q.first; });
            if (v.empty()) return false;
            if (v.size() > 1 && r.Width >= 1 && r.Height >= 1) {
                const Node* l = f->Kid("a:lin");
                G::LinearGradientBrush b(G::RectF(r.X - 1, r.Y - 1, r.Width + 2, r.Height + 2), v[0].second, v.back().second, (float)(l ? l->Num("ang") / 60000 : 90.0), TRUE);
                std::vector<G::Color> c;
                std::vector<float> q;
                if (v[0].first > 0) { c.push_back(v[0].second); q.push_back(0); }
                for (auto& x : v) { c.push_back(x.second); q.push_back((float)x.first); }
                if (q.back() < 1) { c.push_back(v.back().second); q.push_back(1); }
                b.SetInterpolationColors(c.data(), q.data(), (int)c.size());
                g.FillPath(&b, &path);
                return true;
            }
            G::SolidBrush b(v[0].second);
            g.FillPath(&b, &path);
            return true;
        }
        const Node* c = f->Is("a:pattFill") ? f->Kid("a:fgClr") : f;
        std::string col = d.Color(s, c, "FFFFFF", &a);
        G::SolidBrush b(Argb(col, a));
        g.FillPath(&b, &path);
        return true;
    }
    void Line(G::Graphics& g, const Node* pr, const Node* style, G::GraphicsPath& path) {
        const Node* l = pr ? pr->Kid("a:ln") : nullptr;
        const Node* ref = style ? style->Kid("a:lnRef") : nullptr;
        if (l && l->Kid("a:noFill")) return;
        if (!(l && (l->Kid("a:solidFill") || l->Kid("a:gradFill"))) && !(ref && ref->Int("idx") > 0)) return;
        std::string c = "000000";
        double a = 1, w = ref ? 6350.0 * std::max(1, ref->Int("idx")) : 9525;
        if (ref) c = d.Color(s, ref, c, &a);
        if (l) { if (const Node* f = l->Kid("a:solidFill")) c = d.Color(s, f, c, &a); if (l->Has("w")) w = l->Num("w"); }
        G::Pen pen(Argb(c, a), (float)std::max(1.0, w * k));
        if (l) {
            const Node* t = l->Kid("a:prstDash");
            if (t && t->Attr("val") != "solid") pen.SetDashStyle(t->Attr("val").find("ot") != std::string_view::npos && t->Attr("val").find("ash") == std::string_view::npos ? G::DashStyleDot : G::DashStyleDash);
            auto end = [&](const char* n) { const Node* e = l->Kid(n); return e && e->Has("type") && e->Attr("type") != "none"; };
            if (end("a:headEnd")) pen.SetStartCap(G::LineCapArrowAnchor);
            if (end("a:tailEnd")) pen.SetEndCap(G::LineCapArrowAnchor);
        }
        g.DrawPath(&pen, &path);
    }
    void Turn(G::Graphics& g, const Box& b, const G::RectF& r, bool text) {  // for turned and mirrored objects
        if (b.rot == 0 && !b.flipH && !b.flipV) return;
        G::PointF c(r.X + r.Width / 2, r.Y + r.Height / 2);
        G::Matrix m;
        m.Translate(c.X, c.Y);
        m.Rotate((float)b.rot);
        if (!text) m.Scale(b.flipH ? -1.f : 1.f, b.flipV ? -1.f : 1.f);
        m.Translate(-c.X, -c.Y);
        g.MultiplyTransform(&m);
    }
    void Words(const Obj* o, const Node* tx, const BodyLook& f, const G::RectF& r, double rot, const char* color = nullptr, bool bold = false) {
        if (!tx) return;
        RECT q{(LONG)std::lround(r.X), (LONG)std::lround(r.Y), (LONG)std::lround(r.X + r.Width), (LONG)std::lround(r.Y + r.Height)};
        XFORM was;
        bool turn = rot != 0;
        if (turn) {
            SetGraphicsMode(dc, GM_ADVANCED);
            GetWorldTransform(dc, &was);
            double t = rot * 3.14159265358979 / 180, c = std::cos(t), n = std::sin(t), cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
            XFORM m{(float)c, (float)n, (float)-n, (float)c, (float)(cx - cx * c + cy * n), (float)(cy - cx * n - cy * c)};
            ModifyWorldTransform(dc, &m, MWT_LEFTMULTIPLY);
        }
        const std::set<int>* skip = nullptr;
        if (hide && o) { auto it = hide->paras.find(o->id); if (it != hide->paras.end()) skip = &it->second; }
        DrawText2(dc, d, s, o, tx, f, q, k, color, bold, skip);
        if (turn) { SetWorldTransform(dc, &was); SetGraphicsMode(dc, GM_COMPATIBLE); }
    }

    void TableAt(const Obj& o, const G::RectF& r) {
        Table t = d.TableOf(o);
        const Node* pr = o.node->Way({"a:graphic", "a:graphicData", "a:tbl", "a:tblPr"});
        std::string id;
        if (pr) if (const Node* x = pr->Kid("a:tableStyleId")) id = x->Text();
        bool plain = id.empty() || id == "{2D5ABB26-0587-4C30-8999-92F81FD0307C}" || id == "{5940675A-B579-460E-94D1-54222C63F5DA}", band = pr && pr->On("bandRow") && !plain;
        double all = 0;
        for (double w : t.width) all += w;
        double f = all > 0 ? r.Width / (all * k) : 1;
        std::vector<double> x{(double)r.X}, y{(double)r.Y};
        for (double w : t.width) x.push_back(x.back() + w * k * f);
        for (int i = 0; i < t.rows; ++i) {
            double h = t.height[i] * k;
            for (int c = 0; c < t.cols; ++c) {
                const Cell& e = t.cells[i][c];
                if (!e.node || e.merged || e.down > 1) continue;
                BodyLook b = d.FrameOf(s, &o, e.node->Kid("a:txBody"), e.node->Kid("a:tcPr"));
                double th;
                Lines(dc, d, s, &o, e.node->Kid("a:txBody"), b, x[std::min(t.cols, c + e.span)] - x[c] - (b.l + b.r) * k, k, th);
                h = std::max(h, th + (b.t + b.b) * k);
            }
            y.push_back(y.back() + h);
        }
        G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
        for (int i = 0; i < t.rows; ++i) for (int c = 0; c < t.cols; ++c) {
            const Cell& e = t.cells[i][c];
            if (!e.node || e.merged) continue;
            G::RectF q((float)x[c], (float)y[i], (float)(x[std::min(t.cols, c + e.span)] - x[c]), (float)(y[std::min(t.rows, i + e.down)] - y[i]));
            const Node* tc = e.node->Kid("a:tcPr");
            bool head = t.head && i == 0;
            G::GraphicsPath p;
            p.AddRectangle(q);
            if (!(tc && (tc->Kid("a:noFill") || Fill(g, d.SlidePart(s), tc, nullptr, p, q))) && !plain) {
                std::string a = d.SchemeColor(s, "accent1");
                G::SolidBrush b(head ? Argb(a) : Argb(a, band && (i - t.head) % 2 == 0 ? 0.25 : 0.12));
                g.FillRectangle(&b, q);
            }
            G::Pen pen(plain ? Argb(d.SchemeColor(s, "tx1")) : Argb(d.SchemeColor(s, "bg1")), (float)std::max(1.0, 12700 * k));
            if (id != "{2D5ABB26-0587-4C30-8999-92F81FD0307C}" ) g.DrawRectangle(&pen, q);
        }
        std::string light = d.SchemeColor(s, "bg1");
        for (int i = 0; i < t.rows; ++i) for (int c = 0; c < t.cols; ++c) {
            const Cell& e = t.cells[i][c];
            if (!e.node || e.merged) continue;
            G::RectF q((float)x[c], (float)y[i], (float)(x[std::min(t.cols, c + e.span)] - x[c]), (float)(y[std::min(t.rows, i + e.down)] - y[i]));
            const Node* tx = e.node->Kid("a:txBody");
            bool head = t.head && i == 0 && !plain;
            Words(&o, tx, d.FrameOf(s, &o, tx, e.node->Kid("a:tcPr")), q, 0, head ? light.c_str() : nullptr, head);
        }
    }

    void Small(const std::wstring& t, const G::RectF& r, double size, const std::string& color, UINT how) {
        CharLook c;
        c.font = d.ThemeFont(s, "+mn-lt");
        HFONT f = Font(c, size), old = (HFONT)SelectObject(dc, f);
        SetTextColor(dc, Rgb(color));
        SetBkMode(dc, TRANSPARENT);
        RECT q{(LONG)r.X, (LONG)r.Y, (LONG)(r.X + r.Width), (LONG)(r.Y + r.Height)};
        DrawTextW(dc, t.c_str(), (int)t.size(), &q, how | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, old);
        DeleteObject(f);
    }
    void ChartAt(const Obj& o, const G::RectF& r) {
        std::string rid;
        xd::Look(*o.node, [&](const Node& n) { if (n.Is("c:chart")) rid = XmlUnescape(n.Attr("r:id")); return true; });
        const std::string* x = rid.empty() ? nullptr : d.Data(d.Target(d.SlidePart(s), rid));
        Chart c;
        ChartLook l;
        l.ink = d.SchemeColor(s, "tx1");
        l.paper = d.SchemeColor(s, "bg1");
        for (int i = 0; i < 6; ++i) l.accent[i] = d.SchemeColor(s, "accent" + std::to_string(i + 1));
        l.font = d.ThemeFont(s, "+mn-lt");
        l.size = std::max(7.0, 14 * kPt * k);
        if (!x || !ParseChartXml(*x, c)) c.cats.clear();
        DrawChart(dc, RECT{(LONG)r.X, (LONG)r.Y, (LONG)(r.X + r.Width), (LONG)(r.Y + r.Height)}, c, l);
    }

    void Shape(const std::string& part, const Node& n, const Obj* o, const Box& b, const Map& m) {
        G::RectF r = Px(b, m);
        const Node *pr = n.Kid("p:spPr"), *st = n.Kid("p:style");
        if (n.Is("p:graphicFrame")) {
            if (!o) return;
            if (o->kind == OB_TABLE) TableAt(*o, r);
            else if (o->kind == OB_CHART) ChartAt(*o, r);
            else if (o->kind == OB_DIAGRAM) Diagram(*o, r);
            else if (const Node* p = [&]() -> const Node* { const Node* f = nullptr; xd::Look(n, [&](const Node& x) { if (x.Is("p:pic")) f = &x; return !f; }); return f; }()) { G::Graphics g(dc); g.SetPageUnit(G::UnitPixel); DrawBlip(g, d, part, p->Kid("p:blipFill"), r); }
            return;
        }
        const Node *use = pr, *more = nullptr;
        Obj fake;
        const Node* l = nullptr;
        if (o && o->isPh) { const Node* ms = nullptr; l = d.LayoutShape(s, *o, &ms); more = l ? l->Kid("p:spPr") : ms ? ms->Kid("p:spPr") : nullptr; }
        G::GraphicsPath path;
        bool conn = n.Is("p:cxnSp") || (pr && pr->Kid("a:prstGeom") && pr->Kid("a:prstGeom")->Attr("prst") == "line");
        const Node* geo = pr && (pr->Kid("a:prstGeom") || pr->Kid("a:custGeom")) ? pr : more;
        if (conn) path.AddLine(r.X, r.Y, r.X + r.Width, r.Y + r.Height); else Outline(path, geo, r);
        {
            G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
            g.SetSmoothingMode(G::SmoothingModeAntiAlias);
            Turn(g, b, r, false);
            if (n.Is("p:pic")) {
                G::GraphicsState q = g.Save();
                g.SetClip(&path, G::CombineModeIntersect);
                DrawBlip(g, d, part, n.Kid("p:blipFill"), r);
                g.Restore(q);
            } else if (!conn) { if (!Fill(g, part, use, st, path, r) && more && !(pr && pr->Kid("a:noFill"))) Fill(g, d.LayoutPart(s), more, nullptr, path, r); }
            Line(g, use, st, path);
        }
        const Node* tx = n.Kid("p:txBody");
        if (!tx) return;
        if (!o) { fake.node = &n; fake.kind = OB_TEXT; o = &fake; }
        Words(o, tx, d.FrameOf(s, o, tx), r, b.rot);
    }
    void Diagram(const Obj& o, const G::RectF& r) {  // PowerPoint keeps a drawing of it in a part of its own
        for (auto& x : d.Rels(d.SlidePart(s))) {
            if (x.type != "diagramDrawing") continue;
            const Node* n = d.Dom(x.target);
            const Node* t = n ? n->Kid("dsp:spTree") : nullptr;
            if (!t) continue;
            P c = xd::Clone(*t);
            xd::Walk(*c, [](Node& k) { if (k.name.compare(0, 4, "dsp:") == 0) k.name = "p:" + k.name.substr(4); return true; });
            Box b = d.Place(s, o);
            Map m{r.X, r.Y, b.w > 0 ? r.Width / b.w : k, b.h > 0 ? r.Height / b.h : k};
            Tree(x.target, *c, m, false);
            return;
        }
        Small(d.DiagramText(s, o), r, std::max(7.0, 16 * kPt * k), d.SchemeColor(s, "tx1"), DT_WORDBREAK | DT_CENTER);
    }
    void Tree(const std::string& part, const Node& t, const Map& m, bool slide) {
        for (auto& kid : t.kids) {
            const Node* n = kid.get();
            if (n->Is("mc:AlternateContent")) { const Node* q = n->Kid("mc:Choice"); if (!q) q = n->Kid("mc:Fallback"); if (q) Tree(part, *q, m, slide); continue; }
            bool group = n->Is("p:grpSp");
            if (!group && !n->Is("p:sp") && !n->Is("p:pic") && !n->Is("p:cxnSp") && !n->Is("p:graphicFrame")) continue;
            const Node *nv = nullptr, *x = nullptr;
            for (auto q : {"p:nvSpPr", "p:nvPicPr", "p:nvGraphicFramePr", "p:nvGrpSpPr", "p:nvCxnSpPr"}) if (n->Kid(q)) nv = n->Kid(q);
            if (nv) { if (const Node* c = nv->Kid("p:cNvPr")) if (c->On("hidden") || (hide && slide && hide->objs.count(c->Int("id")))) continue; if (!slide && nv->Way({"p:nvPr", "p:ph"})) continue; }
            x = n->Is("p:graphicFrame") ? n->Kid("p:xfrm") : n->Way({group ? "p:grpSpPr" : "p:spPr", "a:xfrm"});
            Box b;
            if (x) {
                const Node *f = x->Kid("a:off"), *e = x->Kid("a:ext");
                if (f && e) { b.x = f->Num("x"); b.y = f->Num("y"); b.w = e->Num("cx"); b.h = e->Num("cy"); b.ok = true; }
                b.rot = x->Num("rot") / 60000;
                b.flipH = x->On("flipH");
                b.flipV = x->On("flipV");
            }
            const Obj* o = nullptr;
            if (slide) for (auto& q : objs) if (q.node == n) o = &q;
            if (!b.ok && o) { b = d.Place(s, *o); }
            if (group) {
                const Node *co = x ? x->Kid("a:chOff") : nullptr, *ce = x ? x->Kid("a:chExt") : nullptr;
                Map q = m;
                if (co && ce && b.ok && ce->Num("cx") > 0 && ce->Num("cy") > 0) {
                    q.fx = m.fx * b.w / ce->Num("cx");
                    q.fy = m.fy * b.h / ce->Num("cy");
                    q.x = m.x + b.x * m.fx - co->Num("x") * q.fx;
                    q.y = m.y + b.y * m.fy - co->Num("y") * q.fy;
                }
                Tree(part, *n, q, slide);
                continue;
            }
            if (!b.ok) continue;
            Shape(part, *n, o, b, m);
        }
    }
};

void DrawSlide(HDC dc, const RECT& to, const Deck& d, int s, int mark, const Unseen* hide) {
    Start();
    if (s < 0 || s >= d.Count()) return;
    double w, h;
    d.Size(w, h);
    double k = std::min((to.right - to.left) / w, (to.bottom - to.top) / h);
    if (k <= 0) return;
    Map m{to.left + ((to.right - to.left) - w * k) / 2, to.top + ((to.bottom - to.top) - h * k) / 2, k, k};
    int saved = SaveDC(dc);
    IntersectClipRect(dc, (int)m.x, (int)m.y, (int)std::ceil(m.x + w * k), (int)std::ceil(m.y + h * k));
    Painter p{dc, d, s, k, mark, d.Objects(s), hide};
    const Node *sl = d.SlideDom(s), *la = d.Dom(d.LayoutPart(s)), *ma = d.Dom(d.MasterPart(s));
    G::RectF all((float)m.x, (float)m.y, (float)(w * k), (float)(h * k));
    {
        G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
        G::SolidBrush paper(Argb(d.SchemeColor(s, "bg1")));
        g.FillRectangle(&paper, all);
        std::pair<const Node*, std::string> v[] = {{sl, d.SlidePart(s)}, {la, d.LayoutPart(s)}, {ma, d.MasterPart(s)}};
        for (auto& x : v) {
            const Node* bg = x.first ? x.first->Way({"p:cSld", "p:bg"}) : nullptr;
            if (!bg) continue;
            G::GraphicsPath path;
            path.AddRectangle(all);
            if (const Node* q = bg->Kid("p:bgPr")) p.Fill(g, x.second, q, nullptr, path, all);
            else if (const Node* q = bg->Kid("p:bgRef")) { G::SolidBrush b(Argb(d.Color(s, q, d.SchemeColor(s, "bg1")))); g.FillRectangle(&b, all); }
            break;
        }
    }
    bool own = !sl->Has("showMasterSp") || sl->On("showMasterSp");
    if (own && ma && (!la || !la->Has("showMasterSp") || la->On("showMasterSp"))) if (const Node* t = ma->Way({"p:cSld", "p:spTree"})) p.Tree(d.MasterPart(s), *t, m, false);
    if (own && la) if (const Node* t = la->Way({"p:cSld", "p:spTree"})) p.Tree(d.LayoutPart(s), *t, m, false);
    p.Tree(d.SlidePart(s), *sl->Way({"p:cSld", "p:spTree"}), m, true);
    if (mark >= 0 && mark < (int)p.objs.size()) {
        Box b = d.Place(s, p.objs[mark]);
        if (b.ok) {
            G::Graphics g(dc); g.SetPageUnit(G::UnitPixel);
            G::RectF r = p.Px(b, m);
            G::Pen a(G::Color(255, 255, 255, 255), 4), e(G::Color(255, 16, 110, 70), 2);
            p.Turn(g, b, r, false);
            g.DrawRectangle(&a, r);
            g.DrawRectangle(&e, r);
        }
    }
    RestoreDC(dc, saved);
}

// ---------------------------------------------------------------- what a person who sees would notice
static double Light(const std::string& c) {
    double v[3];
    for (int i = 0; i < 3; ++i) { double x = Hex(c, 2 * i) / 255.0; v[i] = x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); }
    return 0.2126 * v[0] + 0.7152 * v[1] + 0.0722 * v[2];
}
std::vector<Finding> CheckSlides(const Deck& d) {
    std::vector<Finding> v;
    double w, h;
    d.Size(w, h);
    std::map<std::wstring, int> titles;
    for (int s = 0; s < d.Count(); ++s) {
        auto o = d.Objects(s);
        std::wstring t = d.Title(s);
        if (t.empty()) v.push_back({s, -1, L"The slide has no title."});
        else if (titles.count(t)) v.push_back({s, -1, L"The title is the same as on slide " + std::to_wstring(titles[t] + 1) + L"."});
        else titles[t] = s;
        std::string paper;  // when the background is one colour
        for (const Node* n : {d.SlideDom(s), d.Dom(d.LayoutPart(s)), d.Dom(d.MasterPart(s))}) {
            const Node* bg = n ? n->Way({"p:cSld", "p:bg"}) : nullptr;
            if (!bg) continue;
            if (const Node* r = bg->Kid("p:bgRef")) paper = d.Color(s, r, "");
            else if (const Node* r = bg->Way({"p:bgPr", "a:solidFill"})) paper = d.Color(s, r, "");
            break;
        }
        std::vector<Box> boxes(o.size()), whole(o.size());
        for (size_t i = 0; i < o.size(); ++i) {
            boxes[i] = d.Place(s, o[i]);
            whole[i] = boxes[i];
            if (o[i].kind != OB_TEXT || o[i].IsFooter() || !boxes[i].ok || boxes[i].rot != 0) continue;
            BodyLook f = d.Frame({s, (int)i});  // only the part of the box that has words
            double need = f.upright ? TextHeight(d, {s, (int)i}, f.scale, f.lineCut) : boxes[i].h;
            if (need >= boxes[i].h) continue;
            boxes[i].y += (boxes[i].h - need) * (f.anchor == 0 ? 0 : f.anchor == 1 ? 0.5 : 1);
            boxes[i].h = need;
        }
        for (size_t i = 0; i < o.size(); ++i) {
            const Obj& x = o[i];
            const Box& b = whole[i];
            std::wstring kind = d.KindName(x);
            TextAt a{s, (int)i};
            std::wstring text = x.kind == OB_TEXT ? d.Text(a) : L"";
            bool empty = text.find_first_not_of(L" \n\v\t") == std::wstring::npos;
            if (x.kind == OB_TEXT && empty && x.isPh && !x.IsFooter() && !x.IsTitle()) { v.push_back({s, (int)i, kind + L": empty. It is not seen in the slide show."}); continue; }
            if ((x.kind == OB_PICTURE || x.kind == OB_CHART || x.kind == OB_DIAGRAM || x.kind == OB_VIDEO) && d.Alt(x).empty() && !d.Decorative(x)) v.push_back({s, (int)i, kind + L" without a description for blind readers."});
            if (!b.ok) continue;
            if (!x.depth && b.rot == 0 && !(x.kind == OB_TEXT && empty)) {
                double tol = 40000;
                if (b.x > w || b.y > h || b.x + b.w < 0 || b.y + b.h < 0) v.push_back({s, (int)i, kind + L" is outside the slide."});
                else if (b.x < -tol || b.y < -tol || b.x + b.w > w + tol || b.y + b.h > h + tol) { if (x.kind != OB_PICTURE && x.kind != OB_LINE) v.push_back({s, (int)i, kind + L" goes over the edge of the slide."}); }
            }
            if (x.kind == OB_TEXT && !empty && b.rot == 0) {
                BodyLook f = d.Frame(a);
                double need = f.upright ? TextHeight(d, a, f.scale, f.lineCut) : 0;
                if (need > b.h * 1.06 + 60000 && !f.grow) v.push_back({s, (int)i, kind + L": the text is too long for its place, by about " + std::to_wstring(std::max(1, (int)std::lround((need - b.h) / b.h * 100))) + L" percent."});
                else {
                    double small = 1000;
                    size_t at = 0;
                    for (size_t p = 0; p <= text.size(); ++p) if (p == text.size() || text[p] == L'\n') { if (p > at) small = std::min(small, d.LookAt(a, p).size * f.scale); at = p + 1; }
                    if (small < 13.9 && !x.IsFooter()) { wchar_t n[32]; swprintf(n, 32, L"%.0f", small); v.push_back({s, (int)i, kind + L": small letters, " + n + L" points. From the back of a room they are hard to read."}); }
                }
                if (!paper.empty() && !x.IsFooter()) {
                    const Node* pr = x.node->Kid("p:spPr");
                    bool filled = x.node->Kid("p:style") || (pr && (pr->Kid("a:solidFill") || pr->Kid("a:gradFill") || pr->Kid("a:blipFill") || pr->Kid("a:pattFill")));
                    std::string back = pr && pr->Kid("a:solidFill") ? d.Color(s, pr->Kid("a:solidFill"), paper) : filled ? "" : paper;
                    if (!back.empty()) {
                        double l1 = Light(d.LookAt(a, 1).color), l2 = Light(back), c = (std::max(l1, l2) + 0.05) / (std::min(l1, l2) + 0.05);
                        if (c < 2.5) v.push_back({s, (int)i, kind + L": the letters (" + Utf8ToWide(Deck::ColorName(d.LookAt(a, 1).color)) + L") are hard to see on their background (" + Utf8ToWide(Deck::ColorName(back)) + L")."});
                    }
                }
            }
            if (x.kind == OB_TABLE) {
                double all = 0;
                Table t2 = d.TableOf(x);
                for (int r = 0; r < t2.rows; ++r) { double one = t2.height[r]; for (int c = 0; c < t2.cols; ++c) if (t2.cells[r][c].node && !t2.cells[r][c].merged && t2.cells[r][c].down == 1) one = std::max(one, TextHeight(d, {s, (int)i, r, c})); all += one; }
                if (b.y + all > h + 60000) v.push_back({s, (int)i, L"Table: it is longer than the slide, " + std::to_wstring(t2.rows) + L" rows."});
            }
            // two things that lie on each other
            bool seen = x.kind == OB_TABLE || x.kind == OB_CHART || x.kind == OB_PICTURE || x.kind == OB_DIAGRAM;
            if (((x.kind == OB_TEXT && !empty) || (seen && !d.Decorative(x))) && b.rot == 0 && !x.depth && !x.IsFooter()) for (size_t j = 0; j < o.size(); ++j) {
                const Obj& y = o[j];
                if (j == i || y.depth || !boxes[j].ok || y.IsFooter() || boxes[j].rot != 0 || d.Decorative(y)) continue;
                bool words = y.kind == OB_TEXT && d.Text({s, (int)j}).find_first_not_of(L" \n\v\t") != std::wstring::npos;
                bool shown = y.kind == OB_TABLE || y.kind == OB_CHART || y.kind == OB_PICTURE || y.kind == OB_DIAGRAM;
                if ((!words && !shown) || j < i) continue;
                const Box &p = boxes[i], &q = boxes[j];
                double ow = std::min(p.x + p.w, q.x + q.w) - std::max(p.x, q.x), oh = std::min(p.y + p.h, q.y + q.h) - std::max(p.y, q.y);
                if (ow > 0 && oh > 0 && ow * oh > 0.2 * std::min(p.w * p.h, q.w * q.h)) v.push_back({s, (int)i, kind + L" and " + d.KindName(y) + L" lie on top of each other."});
            }
        }
    }
    return v;
}

}  // namespace pp
