#include "pdftext.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cwctype>

namespace pdf {

struct Matrix {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    Matrix Then(const Matrix& m) const { return {a * m.a + b * m.c, a * m.b + b * m.d, c * m.a + d * m.c, c * m.b + d * m.d, e * m.a + f * m.c + m.e, e * m.b + f * m.d + m.f}; }
};
static Matrix MatrixOf(File& f, const Val& v) {
    Matrix m;
    if (v.a && v.a->size() >= 6) { double* p[6] = {&m.a, &m.b, &m.c, &m.d, &m.e, &m.f}; for (int i = 0; i < 6; ++i) *p[i] = f.R((*v.a)[i]).n; }
    return m;
}

// ---------------------------------------------------------------- the letters of Indian scripts
bool IsIndic(wchar_t c) { return c >= 0x0900 && c < 0x0E00; }
static int Block(wchar_t c) { return IsIndic(c) ? (c - 0x0900) / 0x80 : -1; }  // 0 Devanagari 1 Bengali 2 Gurmukhi 3 Gujarati 4 Odia 5 Tamil 6 Telugu 7 Kannada 8 Malayalam 9 Sinhala
static int Place(wchar_t c) { return (c - 0x0900) % 0x80; }
static bool IsVirama(wchar_t c) { return Block(c) >= 0 && Block(c) < 9 ? Place(c) == 0x4D : c == 0x0DCA; }
static bool IsConsonant(wchar_t c) {
    int b = Block(c), p = b >= 0 ? Place(c) : 0;
    if (b < 0) return false;
    if (b == 9) return c >= 0x0D9A && c <= 0x0DC6;
    return (p >= 0x15 && p <= 0x39) || (p >= 0x58 && p <= 0x5F) || (b == 0 && p >= 0x78);
}
static bool IsSign(wchar_t c) {  // a dependent vowel sign
    int b = Block(c), p = b >= 0 ? Place(c) : 0;
    if (b < 0) return false;
    if (b == 9) return c >= 0x0DCF && c <= 0x0DDF;
    return (p >= 0x3E && p <= 0x4C) || p == 0x55 || p == 0x56 || p == 0x57 || (b == 0 && (p == 0x3A || p == 0x3B || p == 0x4E || p == 0x4F));
}
static bool IsTail(wchar_t c) { int b = Block(c); return b >= 0 && b < 9 ? Place(c) >= 0x01 && Place(c) <= 0x03 : c == 0x0D82 || c == 0x0D83; }  // anusvara, visarga
static bool IsNukta(wchar_t c) { int b = Block(c); return b >= 0 && b < 9 && Place(c) == 0x3C; }
static bool BeforeSign(wchar_t c) {  // drawn before its letter
    switch (c) {
    case 0x093F: case 0x094E: case 0x09BF: case 0x09C7: case 0x09C8: case 0x0A3F: case 0x0ABF: case 0x0B47: case 0x0BC6: case 0x0BC7: case 0x0BC8:
    case 0x0D46: case 0x0D47: case 0x0D48: case 0x0DD9: case 0x0DDB: return true;
    }
    return false;
}
static wchar_t Joined(wchar_t a, wchar_t b) {  // two signs that are one letter
    static const wchar_t t[][3] = {{0x0CBF, 0x0CD5, 0x0CC0}, {0x0CC6, 0x0CD5, 0x0CC7}, {0x0CC6, 0x0CD6, 0x0CC8}, {0x0CC6, 0x0CC2, 0x0CCA}, {0x0CCA, 0x0CD5, 0x0CCB}, {0x0C46, 0x0C56, 0x0C48},
                                   {0x09C7, 0x09BE, 0x09CB}, {0x09C7, 0x09D7, 0x09CC}, {0x0B47, 0x0B56, 0x0B48}, {0x0B47, 0x0B3E, 0x0B4B}, {0x0B47, 0x0B57, 0x0B4C},
                                   {0x0BC6, 0x0BBE, 0x0BCA}, {0x0BC7, 0x0BBE, 0x0BCB}, {0x0BC6, 0x0BD7, 0x0BCC}, {0x0D46, 0x0D3E, 0x0D4A}, {0x0D47, 0x0D3E, 0x0D4B}, {0x0D46, 0x0D57, 0x0D4C},
                                   {0x093E, 0x0947, 0x094B}, {0x093E, 0x0948, 0x094C}, {0x0ABE, 0x0AC7, 0x0ACB}, {0x0ABE, 0x0AC8, 0x0ACC}, {0x0CC6, 0x0CC1, 0x0CCA}};
    for (auto& x : t) if (x[0] == a && x[1] == b) return x[2];
    return 0;
}

std::wstring InOrder(const std::vector<Token>& t, bool visual) {
    bool indic = false, plain = true;
    for (auto& k : t) { if (!k.actual) plain = false; for (wchar_t c : k.u) indic |= IsIndic(c); }
    std::wstring s;
    if (!indic || plain) { for (auto& k : t) s += k.u; return s; }
    // the marks: 1 fixed (from a real text), 2 a repha, 3 a vowel sign that waits for its letter
    std::string m;
    for (auto& k : t) for (wchar_t c : k.u) { s += c; m += k.actual ? 1 : k.repha ? 2 : visual && BeforeSign(c) ? 3 : 0; }
    // signs drawn before their letter go behind its syllable
    for (size_t i = 0; i < s.size(); ++i) {
        if (m[i] != 3) continue;
        size_t j = i + 1;
        if (j >= s.size() || !IsConsonant(s[j]) || Block(s[j]) != Block(s[i])) { m[i] = 0; continue; }
        ++j;
        while (j < s.size()) {
            if (IsNukta(s[j])) ++j;
            else if (IsVirama(s[j]) && m[j] != 2 && j + 1 < s.size() && IsConsonant(s[j + 1])) j += 2;
            else break;
        }
        wchar_t c = s[i];
        s.erase(i, 1);
        s.insert(j - 1, 1, c);
        m.erase(i, 1);
        m.insert(j - 1, 1, 0);
        --i;
    }
    // a syllable: letter, letters below it, vowel signs, the rest. Fonts give the vowel sign before the letters below.
    std::wstring o;
    std::string om;
    for (size_t i = 0; i < s.size();) {
        if (m[i] == 1 || !IsConsonant(s[i])) {
            if (m[i] == 2 && !o.empty() && i + 1 < s.size() && m[i + 1] == 2) {  // the repha goes before the syllable that ends here
                size_t p = o.size();
                while (p > 0 && (IsSign(o[p - 1]) || IsTail(o[p - 1]) || IsNukta(o[p - 1]))) --p;
                if (p > 0 && IsConsonant(o[p - 1])) {
                    --p;
                    while (p > 1 && IsVirama(o[p - 1]) && IsConsonant(o[p - 2])) p -= 2;
                    o.insert(p, s, i, 2);
                    i += 2;
                    continue;
                }
            }
            o += s[i++];
            continue;
        }
        if (m[i] == 2 && !o.empty() && i + 1 < s.size() && IsVirama(s[i + 1])) {
            size_t p = o.size();
            while (p > 0 && (IsSign(o[p - 1]) || IsTail(o[p - 1]) || IsNukta(o[p - 1]))) --p;
            if (p > 0 && IsConsonant(o[p - 1])) {
                --p;
                while (p > 1 && IsVirama(o[p - 1]) && IsConsonant(o[p - 2])) p -= 2;
                o.insert(p, s, i, 2);
                i += 2;
                // a second part of the vowel sign may stand behind the repha
                continue;
            }
        }
        std::wstring base(1, s[i++]), below, signs, tail;
        while (i < s.size() && m[i] != 1) {
            if (IsNukta(s[i])) { (below.empty() ? base : below) += s[i++]; continue; }
            if (IsVirama(s[i]) && m[i] != 2 && i + 1 < s.size() && IsConsonant(s[i + 1]) && m[i + 1] != 2 && m[i + 1] != 1 && tail.empty()) { below += s[i]; below += s[i + 1]; i += 2; continue; }
            if (IsSign(s[i]) && m[i] != 3) { signs += s[i++]; continue; }
            if (IsTail(s[i])) { tail += s[i++]; continue; }
            break;
        }
        for (size_t k = 0; k + 1 < signs.size();) { wchar_t c = Joined(signs[k], signs[k + 1]); if (!c && k + 2 == signs.size()) c = Joined(signs[k + 1], signs[k]); if (c) { signs[k] = c; signs.erase(k + 1, 1); if (k) --k; } else ++k; }
        o += base + below + signs + tail;
    }
    // parts of a vowel sign that the repha stood between
    for (size_t i = 0; i + 1 < o.size(); ++i) if (IsSign(o[i])) if (wchar_t c = Joined(o[i], o[i + 1])) { o[i] = c; o.erase(i + 1, 1); }
    return o;
}

// ---------------------------------------------------------------- the content of a page
struct Reader::Run {
    struct State {
        Matrix ctm;
        std::shared_ptr<Font> font;
        double size = 0, tc = 0, tw = 0, tz = 1, tl = 0, rise = 0;
        int mode = 0;
    } g;
    std::vector<State> stack;
    struct Tag { int mcid = -1, stream = 0; char art = 0; bool actual = false, spent = false, hidden = false; std::wstring text; };
    std::vector<Tag> tags;
    std::vector<Glyph> glyphs;
    std::vector<Mc> mc;
    std::vector<Font::Code> codes;
    Matrix tm, tlm;
    int stream = 0, ops = 0, forms = 0, hidden = 0;
    double area = 0;            // of the page
    int pictures = 0;
    bool big = false;
};

bool Reader::Hidden(const Val& oc0) {
    if (off_.empty()) return false;
    if (oc0.t == T_REF && off_.count(oc0.Int())) return true;
    const Val& oc = f.R(oc0);
    if (!oc.HasDict() || !f.Key(oc, "Type").Is("OCMD")) return false;
    auto it = oc.d->find("OCGs");
    if (it == oc.d->end()) return false;
    if (it->second.t == T_REF && off_.count(it->second.Int())) return true;
    const Val& l = f.R(it->second);
    if (!l.a || l.a->empty()) return false;
    for (auto& x : *l.a) if (x.t != T_REF || !off_.count(x.Int())) return false;
    return true;
}
static bool IsOldKannada(const std::string& font) {
    std::string n;
    for (char c : font.size() > 7 && font[6] == '+' ? font.substr(7) : font) if (isalnum((unsigned char)c)) n += (char)tolower((unsigned char)c);
    return (n.compare(0, 4, "nudi") == 0 || n.compare(0, 3, "brh") == 0 || n.find("baraha") != std::string::npos) && n.find("uni") == std::string::npos;
}
std::shared_ptr<Font> Reader::FontOf(const Val& res, const std::string& name) {
    const Val& fonts = f.Key(res, "Font");
    if (!fonts.HasDict()) return nullptr;
    auto it = fonts.d->find(name);
    if (it == fonts.d->end()) return nullptr;
    int num = it->second.t == T_REF ? it->second.Int() : f.R(it->second).num ? -1 : -1;
    if (num >= 0) { auto k = fonts_.find(num); if (k != fonts_.end()) return k->second; }
    auto o = LoadFont(f, it->second);
    if (IsOldKannada(o->name)) oldFont = true;
    o->number = (int)used_.size();
    if (num >= 0) { fonts_[num] = o; used_.push_back(o); }
    else {  // written in the page itself: the same one is met again and again
        for (auto& u : used_) if (u->name == o->name && u->letters == o->letters && u->widths == o->widths && u->type0 == o->type0 && !u->type0) return u;
        used_.push_back(o);
    }
    return o;
}

void Reader::Content(Run& r, const std::string& data, const Val& res0, int depth) {
    const Val res = f.R(res0);
    Lexer x(data.data(), data.size());
    x.refs = false;
    std::vector<Val> a;
    size_t base = r.stack.size(), tagBase = r.tags.size();
    auto num = [&](size_t i) { return i < a.size() && a[i].IsNum() ? a[i].n : 0.0; };
    auto last = [&](size_t back) { return a.size() >= back ? num(a.size() - back) : 0.0; };
    auto show = [&](const std::string& s) {
        if (!r.g.font || r.glyphs.size() > 400000) return;
        const Font& ft = *r.g.font;
        ft.Read(s, r.codes);
        for (auto& c : r.codes) {
            Matrix m = Matrix{r.g.size * r.g.tz, 0, 0, r.g.size, 0, r.g.rise}.Then(r.tm).Then(r.g.ctm);
            double adv = (c.width * r.g.size + r.g.tc + (c.bytes == 1 && c.code == 32 ? r.g.tw : 0)) * r.g.tz, pure = c.width * r.g.size * r.g.tz;
            if (ft.vertical) { adv = -(1.0 * r.g.size) + -r.g.tc; pure = 0; }
            Matrix step = Matrix{1, 0, 0, 1, pure, 0}.Then(r.tm).Then(r.g.ctm);
            Glyph g;
            g.dx = m.a; g.dy = m.b;
            double len = std::hypot(m.a, m.b), high = std::hypot(m.c, m.d);
            if (ft.vertical) { g.dx = -m.c; g.dy = -m.d; high = len; }
            double len2 = std::hypot(g.dx, g.dy);
            if (len2 > 0) { g.dx /= len2; g.dy /= len2; } else { g.dx = 1; g.dy = 0; }
            Matrix at = Matrix{1, 0, 0, 1, 0, r.g.rise}.Then(r.tm).Then(r.g.ctm);
            // places along the line and across it, for the direction of this letter
            g.x0 = at.e * g.dx + at.f * g.dy;
            g.y = -at.e * g.dy + at.f * g.dx;
            double ex = step.e, ey = step.f;
            if (ft.vertical) { ex = at.e + g.dx * high; ey = at.f + g.dy * high; }
            g.x1 = ex * g.dx + ey * g.dy;
            if (g.x1 < g.x0) std::swap(g.x0, g.x1);
            g.size = ft.type3 ? high * ft.scale * 1000 / 1.0 : high;
            if (ft.type3 && (g.size < 1 || g.size > 200)) g.size = std::max(4.0, std::min(40.0, (g.x1 - g.x0) * 1.8));
            g.up = ft.up * g.size;
            g.down = ft.down * g.size;
            g.font = ft.number;
            g.code = c.code;
            g.link = -1;
            g.mc = (int)r.mc.size() - 1;
            g.actual = false;
            g.u = c.text;
            bool hide = r.hidden > 0;
            for (auto& t : r.tags) if (t.actual) { g.actual = true; if (t.spent) g.u.clear(); else { g.u = t.text; t.spent = true; } break; }
            if (!c.known && !g.actual) g.u = L"\xFFFD";
            for (wchar_t& w : g.u) {
                if (w == 0xA0 || w == L'\t' || w == L'\n' || w == L'\r' || (w >= 0x2000 && w <= 0x200A) || w == 0x202F || w == 0x3000) w = L' ';
                else if (w >= 0xF000 && w < 0xF100) w = 0x2022;  // signs of Symbol and Wingdings
            }
            g.u.erase(std::remove_if(g.u.begin(), g.u.end(), [](wchar_t w) { return w < 32 || w == 0x7F || w == 0x200B || w == 0xFEFF || (w >= 0x200E && w <= 0x200F) || (w >= 0x202A && w <= 0x202E); }), g.u.end());
            g.space = !g.u.empty() && g.u.find_first_not_of(L' ') == std::wstring::npos;
            if (!hide && std::isfinite(g.x0) && std::isfinite(g.y) && std::isfinite(g.x1) && std::fabs(g.x0) < 1e6 && std::fabs(g.y) < 1e6 && g.size > 0.1) r.glyphs.push_back(std::move(g));
            if (ft.vertical) r.tm = Matrix{1, 0, 0, 1, 0, adv}.Then(r.tm); else r.tm = Matrix{1, 0, 0, 1, adv, 0}.Then(r.tm);
        }
    };
    auto newLine = [&](double tx, double ty) { r.tlm = Matrix{1, 0, 0, 1, tx, ty}.Then(r.tlm); r.tm = r.tlm; };
    auto mark = [&] { // what the letters from here on belong to
        Mc m{-1, 0, 0, -1};
        for (auto& t : r.tags) { if (t.mcid >= 0) { m.mcid = t.mcid; m.stream = t.stream; } if (t.art) m.art = std::max(m.art, t.art); }
        r.mc.push_back(m);
    };
    auto picture = [&](const Matrix& m, bool form) {
        double w = std::hypot(m.a, m.b), h = std::hypot(m.c, m.d);
        if (r.hidden || form) return;
        if (r.area > 0 && w * h > 0.6 * r.area) { r.big = true; }
        else if (w < 40 || h < 40) return;
        ++r.pictures;
        Glyph g;
        double n = w > 0 ? w : 1;
        g.dx = m.a / n; g.dy = m.b / n;
        if (std::fabs(g.dx) < 0.99 || r.big) { return; }
        g.x0 = m.e; g.x1 = m.e + w; g.y = std::min(m.f, m.f + m.d); g.size = 10; g.up = h; g.down = 0;
        g.font = -1; g.code = 0; g.link = -1; g.mc = (int)r.mc.size() - 1; g.actual = true; g.space = false; g.u = L"\x01";  // stands for a picture
        if (r.mc.empty() || !r.mc.back().art) r.glyphs.push_back(g);
    };
    for (;;) {
        Val v = x.Next();
        if (v.t == T_END) break;
        if (v.t != T_WORD) { if (a.size() < 600) a.push_back(std::move(v)); continue; }
        if (++r.ops > 8000000 || stop) return;
        const std::string& o = v.s;
        switch (o.size() ? o[0] : 0) {
        case 'q': if (o.size() == 1 && r.stack.size() < 2000) r.stack.push_back(r.g); break;
        case 'Q': if (r.stack.size() > base) { r.g = r.stack.back(); r.stack.pop_back(); } break;
        case 'c': if (o == "cm") r.g.ctm = Matrix{num(0), num(1), num(2), num(3), num(4), num(5)}.Then(r.g.ctm); break;
        case 'g':
            if (o == "gs" && !a.empty()) {
                const Val& e = f.Key(f.Key(f.Key(res, "ExtGState"), a[0].s.c_str()), "Font");
                if (e.a && e.a->size() >= 2) {
                    auto ft = LoadFont(f, (*e.a)[0]);
                    ft->number = (int)used_.size();
                    used_.push_back(ft);
                    r.g.font = ft;
                    r.g.size = f.R((*e.a)[1]).n;
                }
            }
            break;
        case 'T':
            if (o.size() < 2) break;
            switch (o[1]) {
            case 'f': if (a.size() >= 2) { if (auto ft = FontOf(res, a[a.size() - 2].s)) r.g.font = ft; else r.g.font = nullptr; r.g.size = last(1); } break;
            case 'd': newLine(last(2), last(1)); break;
            case 'D': r.g.tl = -last(1); newLine(last(2), last(1)); break;
            case 'm': r.tlm = r.tm = Matrix{num(0), num(1), num(2), num(3), num(4), num(5)}; break;
            case '*': newLine(0, -r.g.tl); break;
            case 'c': r.g.tc = last(1); break;
            case 'w': r.g.tw = last(1); break;
            case 'z': r.g.tz = last(1) / 100; break;
            case 'L': r.g.tl = last(1); break;
            case 's': r.g.rise = last(1); break;
            case 'r': r.g.mode = (int)last(1); break;
            case 'j': if (!a.empty()) show(a.back().s); break;
            case 'J':
                if (!a.empty() && a.back().a) {
                    const Array items = *a.back().a;
                    for (auto& e : items) {
                        if (e.t == T_STR) show(e.s);
                        else if (e.IsNum()) { double by = -e.n / 1000 * r.g.size; bool vert = r.g.font && r.g.font->vertical; r.tm = Matrix{1, 0, 0, 1, vert ? 0 : by * r.g.tz, vert ? by : 0}.Then(r.tm); }
                    }
                }
                break;
            }
            break;
        case '\'': newLine(0, -r.g.tl); if (!a.empty()) show(a.back().s); break;
        case '"': if (a.size() >= 3) { r.g.tw = num(0); r.g.tc = num(1); newLine(0, -r.g.tl); show(a[2].s); } break;
        case 'B':
            if (o == "BT") { r.tm = r.tlm = Matrix(); }
            else if (o == "BMC" || o == "BDC") {
                Run::Tag t;
                t.stream = r.stream;
                const std::string role = a.empty() ? "" : a[0].s;
                Val p = a.size() > 1 ? a[1] : Val(), p0 = p;
                if (p.t == T_NAME) { const Val& all = f.Key(res, "Properties"); if (all.HasDict()) { auto it = all.d->find(p.s); if (it != all.d->end()) { p0 = it->second; p = f.R(p0); } } }
                if (p.HasDict()) {
                    const Val &id = f.Key(p, "MCID"), &at = f.Key(p, "ActualText");
                    if (id.IsNum()) t.mcid = id.Int(-1);
                    if (at.t == T_STR) { t.actual = true; t.text = f.Text(at); }
                    if (role == "Artifact") { const std::string k = f.Key(p, "Type").s, sub = f.Key(p, "Subtype").s; t.art = k == "Pagination" && sub != "Watermark" ? 2 : 1; }
                } else if (role == "Artifact") t.art = 1;
                if (role == "OC" && Hidden(p0)) { t.hidden = true; ++r.hidden; }
                r.tags.push_back(t);
                mark();
            } else if (o == "BI") {  // a picture in the content itself
                size_t at = x.Pos();
                size_t id = data.find("ID", at);
                while (id != std::string::npos && !(id > 0 && strchr(" \n\r\t>", data[id - 1]) && id + 2 < data.size() && strchr(" \n\r\t", data[id + 2]))) id = data.find("ID", id + 2);
                if (id == std::string::npos) return;
                size_t e = id + 3;
                for (;;) {
                    e = data.find("EI", e);
                    if (e == std::string::npos) return;
                    bool ok = strchr(" \n\r\t", data[e - 1]) && (e + 2 >= data.size() || strchr(" \n\r\t", data[e + 2]));
                    for (size_t k = e + 2; ok && k < data.size() && k < e + 12; ++k) if ((unsigned char)data[k] > 126 || ((unsigned char)data[k] < 32 && !strchr("\n\r\t", data[k]))) ok = false;
                    if (ok) break;
                    e += 2;
                }
                x.Seek(e + 2);
                picture(r.g.ctm, false);
            }
            break;
        case 'E': if (o == "EMC" && r.tags.size() > tagBase) { if (r.tags.back().hidden) --r.hidden; r.tags.pop_back(); mark(); } break;
        case 'D':
            if (o == "Do" && !a.empty()) {
                const Val& xo = f.Key(res, "XObject");
                if (!xo.HasDict()) break;
                auto it = xo.d->find(a.back().s);
                if (it == xo.d->end()) break;
                const Val s = f.R(it->second);
                if (s.t != T_STREAM) break;
                { auto oc = s.d->find("OC"); if (oc != s.d->end() && Hidden(oc->second)) break; }
                if (f.Key(s, "Subtype").Is("Image")) { picture(r.g.ctm, false); break; }
                if (!f.Key(s, "Subtype").Is("Form") || depth > 12 || ++r.forms > 20000) break;
                Run::State keep = r.g;
                Matrix tm = r.tm, tlm = r.tlm;
                int stream = r.stream;
                r.g.ctm = MatrixOf(f, f.Key(s, "Matrix")).Then(r.g.ctm);
                r.stream = s.num;
                const Val& own = f.Key(s, "Resources");
                std::string body = f.Data(s);
                Content(r, body, own.HasDict() ? own : res, depth + 1);
                r.stream = stream;
                r.g = keep;
                r.tm = tm;
                r.tlm = tlm;
                mark();
            }
            break;
        }
        a.clear();
    }
    while (r.stack.size() > base) { r.g = r.stack.back(); r.stack.pop_back(); }
    while (r.tags.size() > tagBase) { if (r.tags.back().hidden) --r.hidden; r.tags.pop_back(); }
}

// ---------------------------------------------------------------- lines
struct Reader::Line {
    std::vector<int> g;             // letters, from left to right
    std::vector<char> gap;          // before the letter: 1 a space, 2 a wide one (the next column of a table)
    double x0 = 0, x1 = 0, y = 0, size = 0, up = 0, down = 0;
    bool bold = false, hyphen = false, picture = false, first = false;
    double firstWord = 0;           // width of the first word
    std::wstring text;
    std::vector<Span> spans;
    int wide = 0;                   // wide gaps
};

static bool Rtl(wchar_t c) { return (c >= 0x590 && c < 0x8FF) || (c >= 0xFB1D && c < 0xFE00) || (c >= 0xFE70 && c < 0xFEFF); }

std::vector<Reader::Line> Reader::Lines(const std::vector<Glyph>& g, const std::vector<int>& in) {
    std::vector<Line> out;
    bool pending = false;
    double spaceAt = 0;
    for (int i : in) {
        const Glyph& k = g[i];
        if (k.u == L"\x01") {
            Line l;
            l.picture = true;
            l.g.push_back(i);
            l.gap.push_back(0);
            l.x0 = k.x0; l.x1 = k.x1; l.y = k.y; l.size = k.size; l.up = k.up;
            out.push_back(l);
            pending = false;
            continue;
        }
        if (k.space) { pending = true; spaceAt = k.x1; if (!out.empty() && !out.back().picture && std::fabs(k.y - out.back().y) < 0.3 * out.back().size) out.back().gap.push_back(0), out.back().gap.pop_back(); continue; }
        if (k.u.empty() && !k.actual) { if (k.x1 <= k.x0) continue; }
        Line* l = out.empty() || out.back().picture ? nullptr : &out.back();
        bool joined = false;
        if (l) {
            double s = std::max(l->size, k.size), dy = std::fabs(k.y - l->y), gap = k.x0 - l->x1;
            bool same = dy < 0.25 * s || (dy < 0.6 * s && std::min(l->size, k.size) < 0.85 * s && gap < 0.6 * s && gap > -0.3 * s);
            if (same) {
                // the same letters drawn twice, for a bold look
                bool twice = false;
                if (k.x0 < l->x1 - 0.3 * k.size) for (size_t j = l->g.size(); j-- > 0 && l->g.size() - j < 400;) { const Glyph& q = g[l->g[j]]; if (std::fabs(q.x0 - k.x0) < 0.12 * k.size && q.u == k.u) { twice = true; break; } }
                if (twice) { if (!l->bold) l->bold = true; pending = false; continue; }
                bool zero = k.x1 - k.x0 < 0.02 * k.size;  // a sign over or under the letter before it
                if (gap > -0.9 * s || zero || (gap > -3 * s && IsIndic(k.u.empty() ? 0 : k.u[0]))) {
                    double wide = std::max(1.6 * s, 14.0);
                    l->gap.push_back(gap > wide ? 2 : gap > 0.17 * k.size || (pending && spaceAt > l->x1 - 0.5 * s) ? 1 : 0);
                    if (gap > wide) ++l->wide;
                    l->g.push_back(i);
                    l->x1 = std::max(l->x1, k.x1);
                    joined = true;
                } else if (!k.u.empty() && Rtl(k.u[0]) && l->x0 - k.x1 > -0.5 * s && l->x0 - k.x1 < 3 * s) {  // from right to left
                    double back = l->x0 - k.x1;
                    if (l->gap.size()) l->gap[0] = back > 0.17 * k.size || pending ? 1 : 0;
                    l->g.insert(l->g.begin(), i);
                    l->gap.insert(l->gap.begin(), 0);
                    l->x0 = k.x0;
                    joined = true;
                }
            }
        }
        if (!joined) {
            Line n;
            n.g.push_back(i);
            n.gap.push_back(0);
            n.x0 = k.x0; n.x1 = k.x1; n.y = k.y; n.size = k.size; n.up = k.up; n.down = k.down;
            out.push_back(n);
        } else { l->up = std::max(l->up, k.up); l->down = std::min(l->down, k.down); if (k.size > l->size * 1.05 && l->g.size() < 4) { l->size = k.size; l->y = k.y; } }
        pending = false;
    }
    for (auto& l : out) {
        if (l.picture) continue;
        // most of the letters give the size and the weight
        std::map<int, int> sizes;
        int bold = 0, all = 0;
        for (int i : l.g) { sizes[(int)std::lround(g[i].size * 4)]++; ++all; if (g[i].font >= 0 && g[i].font < (int)used_.size() && used_[g[i].font]->bold) ++bold; }
        int best = 0;
        for (auto& s : sizes) if (s.second > best) { best = s.second; l.size = s.first / 4.0; }
        if (bold * 2 > all) l.bold = true;
        l.firstWord = l.x1 - l.x0;
        for (size_t j = 1; j < l.g.size(); ++j) if (l.gap[j]) { l.firstWord = g[l.g[j - 1]].x1 - l.x0; break; }
    }
    return out;
}

// When the letters come in no sensible order, the places on the page decide: columns, then from top to bottom.
void Reader::Order(std::vector<Line>& v) {
    int bad = 0, n = 0;
    for (size_t i = 0; i + 1 < v.size(); ++i) {
        const Line &a = v[i], &b = v[i + 1];
        if (a.picture || b.picture) continue;
        ++n;
        double over = std::min(a.x1, b.x1) - std::max(a.x0, b.x0);
        if (b.y > a.y + 0.6 * a.size && over > 0.3 * std::min(a.x1 - a.x0, b.x1 - b.x0)) ++bad;
        else if (std::fabs(b.y - a.y) < 0.2 * a.size && b.x1 <= a.x0 + 1) ++bad;
    }
    if (bad <= std::max(2, n / 8) || v.size() > 3000) return;
    // pieces on one height that stand next to each other are one line
    std::vector<Line> w = v;
    std::stable_sort(w.begin(), w.end(), [](const Line& a, const Line& b) { return a.y > b.y; });
    std::vector<Line> pieces;
    for (size_t i = 0; i < w.size();) {
        size_t e = i + 1;
        while (e < w.size() && std::fabs(w[e].y - w[i].y) < 0.3 * std::max(w[i].size, w[e].size)) ++e;
        std::sort(w.begin() + i, w.begin() + e, [](const Line& a, const Line& b) { return a.x0 < b.x0; });
        for (size_t k = i; k < e; ++k) {
            Line* l = k > i && !w[k].picture && !pieces.back().picture ? &pieces.back() : nullptr;
            double gap = l ? w[k].x0 - l->x1 : 0;
            if (l && gap < 1.2 * l->size && gap > -2 * l->size) {
                w[k].gap[0] = gap > 0.12 * l->size;
                l->g.insert(l->g.end(), w[k].g.begin(), w[k].g.end());
                l->gap.insert(l->gap.end(), w[k].gap.begin(), w[k].gap.end());
                l->x1 = std::max(l->x1, w[k].x1);
                l->up = std::max(l->up, w[k].up);
            } else pieces.push_back(w[k]);
        }
        i = e;
    }
    std::vector<Line> out;
    std::function<void(std::vector<Line>&, int)> cut = [&](std::vector<Line>& s, int depth) {
        auto gutter = [](const std::vector<Line>& q, size_t from) -> double {  // a place no line goes over, with text on both sides
            std::vector<std::pair<double, double>> iv;
            double size = 0;
            for (size_t i = from; i < q.size(); ++i) { iv.push_back({q[i].x0, q[i].x1}); size += q[i].size; }
            if (iv.size() < 6) return NAN;
            size /= (double)iv.size();
            std::sort(iv.begin(), iv.end());
            double right = iv[0].second;
            for (size_t i = 1; i < iv.size(); ++i) {
                if (iv[i].first > right + size && i >= 3 && iv.size() - i >= 3) {
                    double at = (right + iv[i].first) / 2, chars[2] = {0, 0};
                    int cnt[2] = {0, 0};
                    for (size_t k = from; k < q.size(); ++k) { int side = q[k].x0 > at; chars[side] += (double)q[k].g.size(); ++cnt[side]; }
                    if (chars[0] / cnt[0] > 14 && chars[1] / cnt[1] > 14) return at;
                }
                right = std::max(right, iv[i].second);
            }
            return NAN;
        };
        if (depth < 8 && s.size() < 500) for (size_t from = 0; from + 6 <= s.size() && from < 60; ++from) {
            double at = gutter(s, from);
            if (at != at) continue;
            std::vector<Line> l, r;
            for (size_t i = 0; i < s.size(); ++i) if (i < from) out.push_back(s[i]); else (s[i].x0 > at ? r : l).push_back(s[i]);
            cut(l, depth + 1);
            cut(r, depth + 1);
            return;
        }
        out.insert(out.end(), s.begin(), s.end());
    };
    cut(pieces, 0);
    v.swap(out);
}

// What the fonts do with the letters of Indian scripts, from this page on
void Reader::Learn(const std::vector<Glyph>& g, const std::vector<Line>& v) {
    for (auto& l : v) for (size_t j = 0; j < l.g.size(); ++j) {
        const Glyph& k = g[l.g[j]];
        if (k.actual || k.font < 0 || k.u.empty() || !IsIndic(k.u[0])) continue;
        auto& h = used_[k.font]->habit;
        bool first = j == 0 || l.gap[j] || (!g[l.g[j - 1]].u.empty() && !IsIndic(g[l.g[j - 1]].u.back()));
        if (k.u.size() == 1 && BeforeSign(k.u[0])) { ++h.matra; if (first) ++h.firstMatra; }
        if (k.u.size() == 2 && Place(k.u[0]) == 0x30 && IsVirama(k.u[1]) && !first) {
            bool more = j + 1 < l.g.size() && !l.gap[j + 1] && !g[l.g[j + 1]].u.empty() && IsIndic(g[l.g[j + 1]].u[0]);
            auto& r = h.ra[k.code];
            if (more || k.x1 - k.x0 < 0.05 * k.size) ++r.first; else ++r.second;
        }
    }
}

// An accent that is drawn on its own over a letter, as TeX does: "¨" and "i" are "ï"
static wchar_t Accented(wchar_t sign, wchar_t c) {
    static const wchar_t* t[] = {L"\x00B4" L"A\x00C1" L"E\x00C9I\x00CDO\x00D3U\x00DAY\x00DD" L"a\x00E1" L"e\x00E9i\x00EDo\x00F3u\x00FAy\x00FDs\x015Bn\x0144" L"c\x0107z\x017A\x0131\x00ED",
                                 L"`A\x00C0" L"E\x00C8O\x00D2U\x00D9" L"a\x00E0" L"e\x00E8i\x00ECo\x00F2u\x00F9\x0131\x00EC", L"\x00A8" L"A\x00C4O\x00D6U\x00DC" L"a\x00E4" L"e\x00EBi\x00EFo\x00F6u\x00FCy\x00FF\x0131\x00EF",
                                 L"^A\x00C2" L"E\x00CAO\x00D4" L"a\x00E2" L"e\x00EAi\x00EEo\x00F4u\x00FB\x0131\x00EE", L"\x02C6" L"a\x00E2" L"e\x00EAi\x00EEo\x00F4u\x00FB\x0131\x00EE", L"~N\x00D1" L"a\x00E3n\x00F1o\x00F5", L"\x02DCN\x00D1" L"a\x00E3n\x00F1o\x00F5",
                                 L"\x02C7S\x0160" L"C\x010CZ\x017Ds\x0161" L"c\x010D" L"e\x011Br\x0159z\x017E", L"\x00AF" L"a\x0101" L"e\x0113i\x012Bo\x014Du\x016B\x0131\x012B" L"A\x0100", L"\x00B8" L"c\x00E7" L"C\x00C7s\x015F", L"\x02DA" L"a\x00E5" L"A\x00C5u\x016F",
                                 L"\x02D9m\x1E41n\x1E45", L"\x02D8" L"a\x0103"};
    for (auto p : t) if (p[0] == sign) for (size_t i = 1; p[i]; i += 2) if (p[i] == c) return p[i + 1];
    return 0;
}

void Reader::Words(const std::vector<Glyph>& g, Line& l) {
    if (l.picture) { l.text = L"\x01"; return; }
    int rtl = 0, ltr = 0;
    for (int i : l.g) for (wchar_t c : g[i].u) { if (Rtl(c)) ++rtl; else if (iswalpha(c)) ++ltr; }
    std::vector<int> order(l.g.size());
    std::vector<char> gap = l.gap;
    for (size_t j = 0; j < order.size(); ++j) order[j] = l.g[j];
    if (rtl > ltr) {  // Arabic, Hebrew: read from the right; numbers and Latin words keep their direction
        std::reverse(order.begin(), order.end());
        std::vector<char> q(gap.size(), 0);
        for (size_t j = 1; j < gap.size(); ++j) q[j] = l.gap[gap.size() - j];
        gap = q;
        for (size_t j = 0; j < order.size();) {
            auto latin = [&](size_t k) { return !g[order[k]].u.empty() && !Rtl(g[order[k]].u[0]) && iswalnum(g[order[k]].u[0]); };
            size_t e = j;
            while (e < order.size() && latin(e) && (e == j || !gap[e])) ++e;
            if (e > j + 1) std::reverse(order.begin() + j, order.begin() + e);
            j = e > j ? e : j + 1;
        }
    }
    l.text.clear();
    l.spans.clear();
    std::vector<Token> word;
    bool visual = false;
    int link = -1;
    auto flush = [&] {
        if (word.empty()) return;
        std::wstring w = InOrder(word, visual), o;
        for (wchar_t c : w) {
            if (c >= 0xFB00 && c <= 0xFB06) { static const wchar_t* f[] = {L"ff", L"fi", L"fl", L"ffi", L"ffl", L"st", L"st"}; o += f[c - 0xFB00]; }
            else o += c;
        }
        size_t at = l.text.size();
        l.text += o;
        if (link >= 0 && !o.empty()) { if (!l.spans.empty() && l.spans.back().link == link && at - l.spans.back().to <= 1) l.spans.back().to = l.text.size(); else l.spans.push_back({at, l.text.size(), link}); }
        word.clear();
        visual = false;
        link = -1;
    };
    for (size_t j = 0; j < order.size(); ++j) {
        const Glyph& k = g[order[j]];
        if (gap[j] && j) { flush(); if (!l.text.empty() && l.text.back() != L' ' && l.text.back() != L'\t') l.text += gap[j] == 2 ? L'\t' : L' '; else if (gap[j] == 2 && !l.text.empty()) l.text.back() = L'\t'; }
        if (k.u.empty()) continue;
        Token t;
        t.u = k.u;
        if (k.u.size() == 1 && j + 1 < order.size() && g[order[j + 1]].u.size() == 1 && g[order[j + 1]].x0 < k.x1 - 0.1 * k.size) if (wchar_t a = Accented(k.u[0], g[order[j + 1]].u[0])) { t.u = a; ++j; }
        t.actual = k.actual;
        if (!k.actual && k.font >= 0) {
            auto& h = used_[k.font]->habit;
            if (h.firstMatra * 12 >= h.matra && h.firstMatra) visual = true;
            if (k.u.size() == 2 && Place(k.u[0]) == 0x30 && IsIndic(k.u[0]) && IsVirama(k.u[1])) { auto it = h.ra.find(k.code); if (it != h.ra.end()) t.repha = it->second.first > 0; }
        }
        if (k.link >= 0) link = k.link;
        size_t sp = t.u.find(L' ');
        if (sp != std::wstring::npos && t.actual) {  // several words in one
            if (sp) word.push_back({t.u.substr(0, sp), true, false});
            flush();
            size_t e = t.u.rfind(L' ');
            if (l.text.empty() || l.text.back() != L' ') l.text += L' ';
            if (e > sp) { l.text += t.u.substr(sp + 1, e - sp); }
            if (e + 1 < t.u.size()) word.push_back({t.u.substr(e + 1), true, false});
            continue;
        }
        word.push_back(t);
    }
    flush();
    // the dots that lead to a page number
    for (size_t i = 0; i < l.text.size(); ++i) {
        if (l.text[i] != L'.' && l.text[i] != 0x2026 && l.text[i] != L'_') continue;
        wchar_t c = l.text[i];
        size_t e = i;
        int dots = 0;
        while (e < l.text.size() && (l.text[e] == c || l.text[e] == L' ' || l.text[e] == L'\t')) { if (l.text[e] == c) ++dots; ++e; }
        if (dots < 5) { i = e > i ? e - 1 : i; continue; }
        while (i > 0 && l.text[i - 1] == L' ') --i;
        std::wstring put = c == L'_' ? L" ____ " : L"\t";
        l.text.replace(i, e - i, put);
        for (auto& s : l.spans) { if (s.from >= e) s.from -= e - i - put.size(); if (s.to >= e) s.to -= e - i - put.size(); else if (s.to > i) s.to = std::max(s.from, i); }
        l.wide = 0;
        i += put.size() - 1;
    }
    while (!l.text.empty() && (l.text.back() == L' ' || l.text.back() == L'\t')) l.text.pop_back();
    size_t lead = l.text.find_first_not_of(L" \t");
    if (lead != 0 && lead != std::wstring::npos) { l.text.erase(0, lead); for (auto& s : l.spans) { s.from -= std::min(s.from, lead); s.to -= std::min(s.to, lead); } }
    for (auto& s : l.spans) s.to = std::min(s.to, l.text.size());
    if (l.text.size() > 2) {
        wchar_t a = l.text.back(), b = l.text[l.text.size() - 2];
        l.hyphen = a == 0xAD || a == 0x2010 || (a == L'-' && (iswalpha(b) || IsIndic(b)));
    }
}

static bool ListSign(const std::wstring& t, bool strict = false) {
    if (t.empty()) return false;
    static const std::wstring signs = L"\x2022\x25E6\x25AA\x25CF\x25CB\x25A0\x25A1\x2023\x27A2\x2713\x2714\x25BA\x00B7\x2043";
    if (signs.find(t[0]) != std::wstring::npos) return true;
    if ((t[0] == L'-' || t[0] == 0x2013) && t.size() > 2 && t[1] == L' ') return !strict;
    size_t i = 0;
    bool open = t[0] == L'(';
    if (open) ++i;
    size_t b = i;
    while (i < t.size() && i < b + 4 && (iswdigit(t[i]) || (IsIndic(t[i]) && Place(t[i]) >= 0x66 && Place(t[i]) <= 0x6F))) ++i;
    if (i == b && i + 1 < t.size() && iswalpha(t[i]) && (t[i + 1] == L')' || (open && t[i + 1] == L')'))) ++i;
    if (i == b || i >= t.size()) return false;
    if (t[i] != L'.' && t[i] != L')') return false;
    return i + 1 >= t.size() || t[i + 1] == L' ' || t[i + 1] == L'\t' || IsIndic(t[i + 1]);
}
static wchar_t LastSign(const std::wstring& t) { return t.empty() ? 0 : t.back(); }

void Reader::Paragraphs(std::vector<Line>& v, std::vector<Para>& out, Kind kind, int level, bool together) {
    // the right edge of the lines around each one, to know a line that ended early
    size_t start = out.size();
    double block0 = 0, blockLeft = 0, step = 0;
    for (size_t i = 0; i < v.size(); ++i) {
        Line& l = v[i];
        if (l.text.empty()) continue;
        if (l.picture) { Para p; p.kind = K_PICTURE; p.text = L"\x01"; p.top = l.y + l.up; p.bottom = l.y; out.push_back(p); block0 = 0; continue; }
        bool join = false;
        const Line* q = nullptr;
        for (size_t k = i; k-- > 0;) if (!v[k].text.empty()) { q = &v[k]; break; }
        if (q && !q->picture && out.size() > start && out.back().kind != K_PICTURE) {
            double dy = q->y - l.y, s = std::max(q->size, l.size), right = std::max(q->x1, block0);
            bool below = dy > 0.3 * s && dy < 2.4 * s, col = l.x0 < q->x1 && l.x1 > q->x0, sameSize = std::fabs(l.size - q->size) < 0.12 * s;
            for (size_t k = i; k < v.size() && k < i + 6; ++k) { if (std::fabs(v[k].x0 - l.x0) > 2.5 * s || v[k].picture) break; right = std::max(right, v[k].x1); }
            bool full = q->x1 + std::min(l.firstWord, (right - q->x0) * 0.45) + 0.25 * s > right - 0.3 * s;  // the next word had no room there
            bool jump = !below && !col;  // the next column, or the next page of a tagged paragraph
            if (dy < -s && l.x0 > q->x1 - s) jump = true;
            if (together) join = full || jump || q->hyphen;
            else if (jump) join = q->hyphen || (full && sameSize && l.x0 > q->x1 - s && !q->text.empty() && !wcschr(L".!?:\x0964\x0965\x201D\"", LastSign(q->text)) && !l.wide && !q->wide && !ListSign(l.text));
            else {
                bool even = step == 0 || dy < step * 1.25 + 0.1 * s;
                bool indent = l.x0 > blockLeft + 0.9 * s, back = l.x0 < blockLeft - 0.9 * s;
                bool centre = std::fabs((l.x0 + l.x1) - (q->x0 + q->x1)) < 1.2 * s && std::fabs(l.x0 - q->x0) > 0.9 * s;
                if (out.back().breaks.empty() && back && !centre) { indent = false; back = false; }  // the first line of a paragraph stands further right
                if (out.back().breaks.empty() && indent && (out.back().kind == K_LIST || ListSign(q->text))) indent = false;  // a hanging one
                join = below && col && sameSize && q->bold == l.bold && even && !indent && !back && !l.wide && !q->wide && full && !ListSign(l.text, true) && dy < 2.1 * s;
                if (!join && below && col && sameSize && q->hyphen && !l.wide) join = true;
                if (centre && q->size > 0 && !(q->bold && l.bold)) join = join && full;
            }
            if (join && below) step = dy;
        }
        if (!join) {
            Para p;
            p.kind = kind;
            p.level = level;
            p.size = l.size;
            p.bold = l.bold;
            p.top = l.y + l.up;
            p.bottom = l.y + l.down;
            if (kind == K_PARA && l.wide) p.kind = K_ROW;
            else if (kind == K_PARA && ListSign(l.text)) p.kind = K_LIST;
            p.text = l.text;
            p.spans = l.spans;
            if (together && out.size() > start && kind != K_PARA && kind != K_LIST) {  // a heading of two lines, a cell: one paragraph with an ended line
                Para& b = out.back();
                size_t at = b.text.size() + 1;
                b.breaks.push_back(b.text.size());
                b.text += L" " + l.text;
                for (auto s : l.spans) b.spans.push_back({s.from + at, s.to + at, s.link});
                b.bottom = p.bottom;
            } else { out.push_back(p); }
            blockLeft = l.x0;
            block0 = l.x1;
            step = 0;
        } else {
            Para& p = out.back();
            size_t at;
            if (q->hyphen && !l.text.empty() && (iswlower(l.text[0]) || IsIndic(l.text[0]) || p.text.back() == 0xAD)) {  // a word that was divided
                p.text.pop_back();
                at = p.text.size();
                p.breaks.push_back(at);
                p.text += l.text;
                if (!p.spans.empty() && p.spans.back().to > at) p.spans.back().to = at;
            } else {
                p.breaks.push_back(p.text.size());
                p.text += L' ';
                at = p.text.size();
                p.text += l.text;
            }
            for (auto s : l.spans) { if (!p.spans.empty() && p.spans.back().link == s.link && p.spans.back().to + 1 >= s.from + at) p.spans.back().to = s.to + at; else p.spans.push_back({s.from + at, s.to + at, s.link}); }
            p.bottom = l.y + l.down;
            if (p.breaks.size() == 1) blockLeft = l.x0;  // the second line shows the left edge
            block0 = std::max(block0, l.x1);
        }
    }
}

// ---------------------------------------------------------------- tags
void Reader::FromTags(const std::vector<Glyph>& g, const std::vector<Mc>& mc, int pageObj, Page& out, std::vector<char>& used) {
    auto it = leaves_.find(pageObj);
    if (it == leaves_.end()) return;
    std::map<std::pair<int, int>, std::vector<int>> by;
    for (size_t i = 0; i < g.size(); ++i) if (g[i].mc >= 0 && mc[g[i].mc].mcid >= 0 && mc[g[i].mc].art == 0) by[{mc[g[i].mc].stream, mc[g[i].mc].mcid}].push_back((int)i);
    struct Group { int key, cell, row, table; Kind kind; int level; std::vector<int> g; std::wstring alt; bool isAlt = false; };
    std::vector<Group> v;
    std::map<int, int> tables;
    std::set<int> said, firstP;
    auto headLevel = [](const std::string& r) { return r == "Title" || r == "H" ? 1 : r.size() == 2 && r[0] == 'H' && r[1] >= '1' && r[1] <= '6' ? r[1] - '0' : 0; };
    for (auto& leaf : it->second) {
        auto w = by.find({leaf.stream, leaf.mcid});
        static const std::vector<int> none;
        const std::vector<int>& mine = w == by.end() ? none : w->second;
        Group k{-1, -1, -1, -1, K_PARA, 0, {}, L""};
        int li = -1, lists = 0, alt = -1, actual = -1;
        bool art = false, label = false;
        for (int e = leaf.el, guard = 0; e >= 0 && guard < 200; e = els_[e].parent, ++guard) {
            const El& x = els_[e];
            const std::string& r = x.role;
            if (r == "Artifact") art = true;
            if (x.hasActual) actual = e;
            if (!x.alt.empty() && (r == "Figure" || r == "Formula" || r == "Form")) alt = e;
            else if (r == "Figure" && mine.empty() && alt < 0) alt = e;
            if (k.table >= 0) { if (r == "L") ++lists; continue; }
            int h = headLevel(r);
            if (h && k.kind == K_PARA && k.key < 0) { k.key = e; k.kind = K_HEAD; k.level = h; }
            else if ((r == "P" || r == "Caption" || r == "TOCI" || r == "Note" || r == "FENote" || r == "Figure" || r == "Formula" || r == "Code") && k.key < 0) { k.key = e; if (r == "Note" || r == "FENote") k.kind = K_NOTE; }
            else if (r == "Lbl") label = true;
            else if (r == "LI" && li < 0) { li = e; }
            else if (r == "L") ++lists;
            else if ((r == "TD" || r == "TH") && k.cell < 0) { k.cell = e; }
            else if (r == "TR" && k.row < 0) k.row = e;
            else if (r == "Table" && k.row >= 0) { k.table = e; }
        }
        if (art) continue;
        if (k.row >= 0) { k.key = k.row; k.kind = K_ROW; k.level = 0; if (k.table < 0) k.table = k.row; }
        else if (li >= 0 && k.kind != K_HEAD) {
            k.kind = K_LIST;
            k.level = std::max(1, lists);
            if (label || k.key < 0) k.key = li;
            else if (!firstP.count(li) || k.key == li) { firstP.insert(li); first_[k.key] = li; k.key = li; }
            else { auto f1 = first_.find(k.key); if (f1 != first_.end()) k.key = f1->second; }
        }
        if (k.key < 0) k.key = 1000000 + leaf.el;
        if (alt >= 0 || actual >= 0) {
            int e = alt >= 0 ? alt : actual;
            for (int i : mine) used[i] = 1;
            if (said.count(e)) continue;
            said.insert(e);
            k.isAlt = true;
            if (alt >= 0) { std::wstring t = els_[e].alt; k.alt = els_[e].role == "Formula" ? t : L"\x01" + t; if (k.kind != K_ROW) { k.kind = els_[e].role == "Formula" ? K_PARA : K_PICTURE; k.key = 2000000 + e; } }
            else k.alt = els_[e].actual;
            for (auto& c : k.alt) if (c == L'\r' || c == L'\n') c = L' ';
            if (!mine.empty()) k.g.push_back(mine[0]);
        }
        if (leaf.mcid == -2 && k.row >= 0 && !k.isAlt) k.isAlt = true;
        if (mine.empty() && !k.isAlt) continue;
        if (!k.isAlt) { for (int i : mine) used[i] = 1; k.g = mine; }
        if (!v.empty() && !k.isAlt && !v.back().isAlt && v.back().key == k.key && v.back().cell == k.cell) v.back().g.insert(v.back().g.end(), k.g.begin(), k.g.end());
        else v.push_back(k);
    }
    std::vector<std::vector<Line>> lines(v.size());
    for (size_t i = 0; i < v.size(); ++i) if (!v[i].isAlt) { lines[i] = Lines(g, v[i].g); Learn(g, lines[i]); }
    for (size_t i = 0; i < v.size();) {
        size_t e = i + 1;
        while (e < v.size() && v[e].key == v[i].key) ++e;
        std::vector<Para> ps;
        for (size_t k = i; k < e; ++k) {
            std::vector<Para> one;
            if (v[k].isAlt) {
                Para p;
                p.kind = v[k].kind;
                p.text = v[k].alt;
                if (!v[k].g.empty()) { const Glyph& q = g[v[k].g[0]]; p.size = q.size; p.top = q.y + q.up; p.bottom = q.y + q.down; }
                one.push_back(p);
            } else {
                for (auto& l : lines[k]) { Words(g, l); l.wide = 0; if (l.picture) l.text.clear(); }
                Paragraphs(lines[k], one, v[k].kind == K_ROW ? K_PARA : v[k].kind, v[k].level, true);
            }
            bool cell = v[k].kind == K_ROW;
            if (cell) {  // all of a cell in one line, the cells divided by tabs
                Para all;
                all.kind = K_ROW;
                for (auto& p : one) { if (!all.text.empty()) all.text += L' '; for (auto s : p.spans) all.spans.push_back({s.from + all.text.size(), s.to + all.text.size(), s.link}); std::wstring t = p.text; for (auto& c : t) if (c == L'\t') c = L' '; all.text += t; if (all.top == 0 && p.top != 0) { all.top = p.top; all.size = p.size; all.bold = p.bold; } all.bottom = p.bottom; }
                bool next = !ps.empty() && v[k].cell != v[k - 1].cell;
                if (ps.empty()) ps.push_back(all);
                else {
                    Para& r = ps[0];
                    r.text += next ? L'\t' : L' ';
                    for (auto s : all.spans) r.spans.push_back({s.from + r.text.size(), s.to + r.text.size(), s.link});
                    r.text += all.text;
                    if (r.top == 0) { r.top = all.top; r.size = all.size; r.bold = all.bold; r.bottom = all.bottom; } else if (all.top != 0) r.bottom = std::min(r.bottom, all.bottom);
                }
                auto t = tables.insert({v[k].table, (int)tables.size()});
                ps[0].table = t.first->second;
            } else {
                for (auto& p : one) {
                    // the sign of a list and its text come as two pieces
                    if (!ps.empty() && (v[k].kind == K_LIST || v[k].kind == K_HEAD || k > i) && ps.back().kind != K_PICTURE && p.kind != K_PICTURE && &p == &one[0]) {
                        Para& r = ps.back();
                        bool tight = !r.text.empty() && r.text.back() == L' ';
                        if (!tight) r.text += L' ';
                        for (auto s : p.spans) r.spans.push_back({s.from + r.text.size(), s.to + r.text.size(), s.link});
                        for (size_t b : p.breaks) r.breaks.push_back(b + r.text.size());
                        r.text += p.text;
                        r.bottom = p.bottom;
                    } else ps.push_back(p);
                }
            }
        }
        for (auto& p : ps) if (p.text.find_first_not_of(L" \t") != std::wstring::npos) out.paras.push_back(std::move(p));
        i = e;
    }
}

// ---------------------------------------------------------------- a page
Link Reader::LinkOf(const Val& an, bool& ok) {
    Link l;
    ok = false;
    const Val &a = f.Key(an, "A"), &d = f.Key(an, "Dest");
    if (a.HasDict()) {
        const std::string s = f.Key(a, "S").s;
        if (s == "URI") { for (unsigned char c : f.Key(a, "URI").s) l.url += (wchar_t)c; ok = !l.url.empty(); }
        else if (s == "GoTo") ok = Dest(f.Key(a, "D"), l.page, l.y);
    } else if (d.t != T_NULL) ok = Dest(d, l.page, l.y);
    return l;
}
bool Reader::Dest(const Val& d0, int& page, double& y) {
    Val d = f.R(d0);
    if (d.t == T_NAME || d.t == T_STR) {
        if (!haveDests_) {
            haveDests_ = true;
            const Val old = f.Key(f.Root(), "Dests");
            if (old.HasDict()) for (auto& e : *old.d) dests_[e.first] = e.second;
            std::set<int> seen;
            std::function<void(const Val&, int)> walk = [&](const Val& n0, int depth) {
                const Val n = f.R(n0);
                if (depth > 30 || !n.HasDict() || (n.num && !seen.insert(n.num).second) || dests_.size() > 300000) return;
                const Val &names = f.Key(n, "Names"), &kids = f.Key(n, "Kids");
                if (names.a) for (size_t i = 0; i + 1 < names.a->size(); i += 2) dests_[f.R((*names.a)[i]).s] = (*names.a)[i + 1];
                if (kids.a) for (auto& k : *kids.a) walk(k, depth + 1);
            };
            walk(f.Key(f.Key(f.Root(), "Names"), "Dests"), 0);
        }
        auto it = dests_.find(d.s);
        if (it == dests_.end()) return false;
        d = f.R(it->second);
        if (d.HasDict()) d = f.Key(d, "D");
    }
    if (!d.a || d.a->empty()) return false;
    const Val& p = (*d.a)[0];
    if (p.t == T_REF) { auto it = pageOf_.find(p.Int()); if (it == pageOf_.end()) return false; page = it->second; }
    else if (p.IsNum()) page = p.Int();
    else return false;
    const std::string how = d.a->size() > 1 ? f.R((*d.a)[1]).s : "";
    size_t at = how == "XYZ" ? 3 : how == "FitH" || how == "FitBH" ? 2 : how == "FitR" ? 5 : 0;
    if (at && at < d.a->size() && f.R((*d.a)[at]).IsNum()) y = f.R((*d.a)[at]).n;
    return page >= 0 && page < Count();
}

// Fields of a form and comments: they are not in the content of the page
void Reader::Annotations(const PageRef& p, Page& out) {
    const Val annots = f.Key(p.dict, "Annots");
    if (!annots.a) return;
    int n = 0;
    std::vector<Para> add;
    for (auto& a0 : *annots.a) {
        if (++n > 5000) break;
        const Val a = f.R(a0);
        const std::string sub = f.Key(a, "Subtype").s;
        int flags = f.Key(a, "F").Int();
        if (flags & 2) continue;  // hidden
        const Val& rc = f.Key(a, "Rect");
        Para q;
        if (rc.a && rc.a->size() >= 4) { double y1 = f.R((*rc.a)[1]).n, y2 = f.R((*rc.a)[3]).n; q.top = std::max(y1, y2); q.bottom = std::min(y1, y2); }
        if (sub == "Widget") {
            Val type, value, name, tip;
            Val n1 = a;
            for (int up = 0; up < 10 && n1.HasDict(); ++up) {
                if (type.t == T_NULL) type = f.Key(n1, "FT");
                if (value.t == T_NULL) value = f.Key(n1, "V");
                if (name.t == T_NULL) name = f.Key(n1, "T");
                if (tip.t == T_NULL) tip = f.Key(n1, "TU");
                n1 = f.Key(n1, "Parent");
            }
            std::wstring what = f.Text(tip.t == T_STR ? tip : name), v;
            int ff = f.Key(a, "Ff").Int();
            q.kind = K_FIELD;
            if (type.Is("Tx")) { v = value.t == T_STREAM ? [&] { Val s; s.t = T_STR; s.s = f.Data(value); return f.Text(s); }() : f.Text(value); q.text = L"[Edit: " + what + (v.empty() ? L", empty" : L", " + v) + L"]"; }
            else if (type.Is("Btn")) {
                if (ff & (1 << 16)) { std::wstring c = f.Text(f.Key(f.Key(a, "MK"), "CA")); q.text = L"[Button: " + (c.empty() ? what : c) + L"]"; }
                else { const Val& as = f.Key(a, "AS"); q.text = L"[Check box: " + what + (as.t == T_NAME && !as.Is("Off") ? L", checked]" : L", not checked]"); }
            } else if (type.Is("Ch")) { if (value.a) { for (auto& x : *value.a) v += (v.empty() ? L"" : L", ") + f.Text(x); } else v = f.Text(value); q.text = L"[Choice: " + what + (v.empty() ? L"" : L", " + v) + L"]"; }
            else if (type.Is("Sig")) q.text = L"[Signature: " + what + (value.HasDict() ? L", signed]" : L", empty]");
            else continue;
        } else if (sub != "Link" && sub != "Popup" && sub != "Screen" && !sub.empty()) {
            std::wstring t = f.Text(f.Key(a, "Contents")), who = f.Text(f.Key(a, "T"));
            if (t.find_first_not_of(L" \r\n\t") == std::wstring::npos) continue;
            q.kind = K_COMMENT;
            q.text = L"[Comment" + (who.empty() ? L"" : L" by " + who) + L": " + t + L"]";
        } else continue;
        for (auto& c : q.text) if (c == L'\r' || c == L'\n' || c == L'\t') c = L' ';
        add.push_back(q);
    }
    for (auto& q : add) {  // behind the last paragraph that begins above it
        size_t at = 0;
        for (size_t i = 0; i < out.paras.size(); ++i) if (out.paras[i].top >= (q.kind == K_FIELD ? q.bottom + 1 : q.top - 1)) at = i + 1;
        out.paras.insert(out.paras.begin() + at, q);
    }
}

Page Reader::ReadPage(int i) {
    Page out;
    const PageRef p = pages_[i];
    std::string data;
    const Val c = f.Key(p.dict, "Contents");
    if (c.t == T_STREAM) data = f.Data(c);
    else if (c.a) for (auto& x : *c.a) { data += f.Data(f.R(x)); data += '\n'; if (data.size() > (300u << 20)) break; }
    Run r;
    r.area = p.w * p.h;
    r.mc.push_back({-1, 0, 0, -1});
    Content(r, data, p.resources, 0);
    out.pictures = r.pictures;
    out.big = r.big;
    std::vector<Glyph>& g = r.glyphs;

    // letters outside the page are not seen
    g.erase(std::remove_if(g.begin(), g.end(), [&](const Glyph& k) {
        double x = k.x0 * k.dx - k.y * k.dy, y = k.x0 * k.dy + k.y * k.dx, m = 3 + k.size * 0.3;
        return x < p.x - m || y < p.y - m || x > p.x + p.w + m || y > p.y + p.h + m;
    }), g.end());

    // links: the letters under their places
    const Val annots = f.Key(p.dict, "Annots");
    if (annots.a) for (size_t k = 0; k < annots.a->size() && k < 5000; ++k) {
        const Val a = f.R((*annots.a)[k]);
        if (!f.Key(a, "Subtype").Is("Link")) continue;
        const Val& rc = f.Key(a, "Rect");
        if (!rc.a || rc.a->size() < 4) continue;
        double q[4];
        for (int j = 0; j < 4; ++j) q[j] = f.R((*rc.a)[j]).n;
        if (q[0] > q[2]) std::swap(q[0], q[2]);
        if (q[1] > q[3]) std::swap(q[1], q[3]);
        bool ok;
        Link l = LinkOf(a, ok);
        if (!ok) continue;
        int id = (int)out.links.size();
        bool any = false;
        for (auto& t : g) {
            double mid = (t.x0 + t.x1) / 2, up = t.y + t.size * 0.3, x = mid * t.dx - up * t.dy, y = mid * t.dy + up * t.dx;
            if (t.link < 0 && !t.space && x >= q[0] - 0.5 && x <= q[2] + 0.5 && y >= q[1] - 1 && y <= q[3] + 1) { t.link = id; any = true; }
        }
        if (any) out.links.push_back(l);
    }
    for (auto& k : g) if (k.u != L"\x01" && !k.space && k.x1 > k.x0) { ++out.letters; if (k.u == L"\xFFFD") ++out.unknown; }

    // most letters go in one direction; the others are read after them
    std::map<int, int> ways;
    for (auto& k : g) ways[(int)std::lround(std::atan2(k.dy, k.dx) * 18 / 3.14159265358979)]++;
    std::vector<std::pair<int, int>> way;
    for (auto& w : ways) way.push_back({w.second, w.first});
    std::sort(way.rbegin(), way.rend());

    std::vector<char> used(g.size(), 0);
    bool byTags = false;
    int obj = p.dict.num;
    if (!els_.empty() && leaves_.count(obj)) {
        Page t = out;
        FromTags(g, r.mc, obj, t, used);
        int in = 0, all = 0;
        for (size_t k = 0; k < g.size(); ++k) if (!g[k].space && !g[k].u.empty() && g[k].u != L"\x01" && !r.mc[g[k].mc].art) { ++all; in += used[k]; }
        if (in >= all * 0.9 && (all == 0 || !t.paras.empty())) { byTags = true; out.paras = std::move(t.paras); out.tagged = true; }
        else std::fill(used.begin(), used.end(), 0);
    }
    for (auto& w : way) {
        for (int part = 0; part < 2; ++part) {  // the text, then what the file calls the edge of the page
            std::vector<int> in;
            for (size_t k = 0; k < g.size(); ++k) {
                if (used[k] || (int)std::lround(std::atan2(g[k].dy, g[k].dx) * 18 / 3.14159265358979) != w.second) continue;
                char art = r.mc[g[k].mc].art;
                if ((art == 2) != (part == 1)) continue;
                if (byTags && (art == 1 || g[k].u == L"\x01")) continue;
                in.push_back((int)k);
            }
            if (in.empty()) continue;
            std::vector<Line> v = Lines(g, in);
            Order(v);
            Learn(g, v);
            for (auto& l : v) Words(g, l);
            // the pieces of a row of a table on one height
            std::vector<Line> rows;
            for (auto& l : v) {
                if (l.text.empty()) continue;
                Line* b = rows.empty() ? nullptr : &rows.back();
                if (b && !b->picture && !l.picture && std::fabs(b->y - l.y) < 0.2 * std::max(b->size, l.size) && l.x0 > b->x1) {
                    size_t at = b->text.size() + 1;
                    b->text += (l.x0 - b->x1 > std::max(1.6 * b->size, 14.0) ? L"\t" : L" ") + l.text;
                    for (auto s : l.spans) b->spans.push_back({s.from + at, s.to + at, s.link});
                    b->x1 = l.x1;
                    b->wide += 1;
                    b->hyphen = l.hyphen;
                } else rows.push_back(l);
            }
            std::vector<Para> ps;
            Paragraphs(rows, ps, part ? K_EDGE : K_PARA, 0, false);
            if (part) { for (auto& q : ps) q.kind = K_EDGE; }
            // the edge at the top comes first
            for (auto& q : ps) if (part && !out.paras.empty() && q.bottom > p.y + p.h / 2) { size_t at = 0; while (at < out.paras.size() && out.paras[at].kind == K_EDGE && out.paras[at].bottom > p.y + p.h / 2) ++at; out.paras.insert(out.paras.begin() + at, q); } else out.paras.push_back(q);
        }
    }
    if (!byTags) {  // rows that follow each other are a table
        int table = 0;
        for (size_t k = 0; k < out.paras.size();) {
            size_t e = k;
            while (e < out.paras.size() && out.paras[e].kind == K_ROW) ++e;
            if (e - k >= 2) { for (size_t j = k; j < e; ++j) out.paras[j].table = table; ++table; }
            else if (e > k) out.paras[k].kind = K_PARA;
            k = std::max(e, k + 1);
        }
    }
    Annotations(p, out);
    for (auto& q : out.paras) if (!q.text.empty() && q.text[0] == L'\x01') { q.kind = q.kind == K_ROW ? K_ROW : K_PICTURE; std::wstring d = q.text.substr(1); q.text = d.empty() ? L"[Picture]" : L"[Picture: " + d + L"]"; }
        else { size_t at; while ((at = q.text.find(L'\x01')) != std::wstring::npos) { size_t e = q.text.find(L'\t', at); if (e == std::wstring::npos) e = q.text.size(); std::wstring d = q.text.substr(at + 1, e - at - 1); q.text.replace(at, e - at, d.empty() ? L"[Picture]" : L"[Picture: " + d + L"]"); } }
    return out;
}
Page Reader::Read(int i) {
    Page bad;
    bad.failed = true;
    if (i < 0 || i >= Count()) return bad;
    try { return ReadPage(i); } catch (const std::exception&) { return bad; }
}

// ---------------------------------------------------------------- the file
void Reader::Walk(const Val& n0, Val res, Val box, Val crop, Val rot, std::set<int>& seen, int depth) {
    const Val n = f.R(n0);
    if (!n.HasDict() || depth > 60 || pages_.size() > 200000) return;
    if (n.num && !seen.insert(n.num).second) return;
    if (n.d->count("Resources")) res = f.Key(n, "Resources");
    if (n.d->count("MediaBox")) box = f.Key(n, "MediaBox");
    if (n.d->count("CropBox")) crop = f.Key(n, "CropBox");
    if (n.d->count("Rotate")) rot = f.Key(n, "Rotate");
    const Val kids = f.Key(n, "Kids");
    if (kids.a && !f.Key(n, "Type").Is("Page")) { for (auto& k : *kids.a) Walk(k, res, box, crop, rot, seen, depth + 1); return; }
    PageRef p;
    p.dict = n;
    p.resources = res;
    p.rotate = rot.Int();
    const Val& b = crop.a && crop.a->size() >= 4 ? crop : box;
    if (b.a && b.a->size() >= 4) {
        double v[4];
        for (int i = 0; i < 4; ++i) v[i] = f.R((*b.a)[i]).n;
        double w = std::fabs(v[2] - v[0]), h = std::fabs(v[3] - v[1]);
        if (w > 1 && h > 1) { p.x = std::min(v[0], v[2]); p.y = std::min(v[1], v[3]); p.w = w; p.h = h; }
    }
    if (n.num) pageOf_[n.num] = (int)pages_.size();
    pages_.push_back(std::move(p));
}
void Reader::LoadTags() {
    const Val root = f.Key(f.Root(), "StructTreeRoot");
    if (!root.HasDict()) return;
    std::map<std::string, std::string> roles;
    const Val map = f.Key(root, "RoleMap");
    if (map.HasDict()) for (auto& e : *map.d) roles[e.first] = f.R(e.second).s;
    static const std::set<std::string> known = {"P", "H", "H1", "H2", "H3", "H4", "H5", "H6", "L", "LI", "Lbl", "LBody", "Table", "TR", "TH", "TD", "Figure", "Formula", "Form", "Caption", "TOC", "TOCI", "Note", "Span", "Link", "Title", "Artifact", "Code", "FENote"};
    std::set<int> seen;
    size_t count = 0;
    long found = 0;
    int lastPage = 0;
    auto leaf = [&](int page, const Leaf& l) { leaves_[page].push_back(l); lastPage = page; ++found; };
    std::function<void(const Val&, int, int, int)> walk = [&](const Val& k0, int parent, int page, int depth) {
        if (depth > 150 || ++count > 6000000 || stop) return;
        const Val k = f.R(k0);
        if (k.IsNum()) { if (parent >= 0 && page) leaf(page, {k.Int(-1), 0, parent}); return; }
        if (k.a) { for (auto& x : *k.a) walk(x, parent, page, depth + 1); return; }
        if (!k.HasDict()) return;
        auto pg = k.d->find("Pg");
        if (pg != k.d->end() && pg->second.t == T_REF) page = pg->second.Int();
        const Val& type = f.Key(k, "Type");
        if (type.Is("MCR") || (k.d->count("MCID") && !k.d->count("S"))) {
            int stream = 0;
            auto st = k.d->find("Stm");
            if (st != k.d->end() && st->second.t == T_REF) stream = st->second.Int();
            if (parent >= 0 && page) leaf(page, {f.Key(k, "MCID").Int(-1), stream, parent});
            return;
        }
        if (type.Is("OBJR")) return;
        if (k.num && !seen.insert(k.num).second) return;
        El e;
        e.role = f.Key(k, "S").s;
        for (int i = 0; i < 10 && !known.count(e.role); ++i) { auto it = roles.find(e.role); if (it == roles.end() || it->second == e.role) break; e.role = it->second; }
        e.parent = parent;
        e.alt = f.Text(f.Key(k, "Alt"));
        const Val& at = f.Key(k, "ActualText");
        e.hasActual = at.t == T_STR && e.role != "Document" && e.role != "Sect" && e.role != "Part";
        if (e.hasActual) e.actual = f.Text(at);
        int me = (int)els_.size();
        els_.push_back(e);
        auto kids = k.d->find("K");
        long before = found;
        if (kids != k.d->end()) walk(kids->second, me, page, depth + 1);
        if ((e.role == "TD" || e.role == "TH") && found == before) {  // an empty cell keeps its place in the row
            if (int at = page ? page : lastPage) leaves_[at].push_back({-2, -1, me});
        } else if (kids != k.d->end()) return;
        else if (e.role == "Figure" && !e.alt.empty() && page) leaf(page, {-1, -1, me});
    };
    auto k = root.d->find("K");
    if (k != root.d->end()) walk(k->second, -1, 0, 0);
    if (leaves_.empty()) els_.clear();
}
void Reader::LoadLabels() {
    std::map<int, Val> at;
    std::set<int> seen;
    std::function<void(const Val&, int)> walk = [&](const Val& n0, int depth) {
        const Val n = f.R(n0);
        if (depth > 20 || !n.HasDict() || (n.num && !seen.insert(n.num).second)) return;
        const Val &nums = f.Key(n, "Nums"), &kids = f.Key(n, "Kids");
        if (nums.a) for (size_t i = 0; i + 1 < nums.a->size(); i += 2) at[f.R((*nums.a)[i]).Int()] = f.R((*nums.a)[i + 1]);
        if (kids.a) for (auto& k : *kids.a) walk(k, depth + 1);
    };
    walk(f.Key(f.Root(), "PageLabels"), 0);
    if (at.empty()) return;
    labels_.resize(Count());
    for (int i = 0; i < Count(); ++i) {
        auto it = at.upper_bound(i);
        if (it == at.begin()) continue;
        --it;
        const Val& d = it->second;
        int n = i - it->first + std::max(1, f.Key(d, "St").Int(1));
        const std::string s = f.Key(d, "S").s;
        std::wstring w;
        if (s == "D") w = std::to_wstring(n);
        else if (s == "r" || s == "R") {
            static const struct { int v; const wchar_t* s; } r[] = {{1000, L"m"}, {900, L"cm"}, {500, L"d"}, {400, L"cd"}, {100, L"c"}, {90, L"xc"}, {50, L"l"}, {40, L"xl"}, {10, L"x"}, {9, L"ix"}, {5, L"v"}, {4, L"iv"}, {1, L"i"}};
            if (n < 10000) for (auto& x : r) for (; n >= x.v; n -= x.v) w += x.s;
            if (s == "R") for (auto& c : w) c = (wchar_t)towupper(c);
        } else if (s == "a" || s == "A") { int k = std::min(30, (n - 1) / 26 + 1); w.assign(k, (wchar_t)((s == "a" ? L'a' : L'A') + (n - 1) % 26)); }
        w = f.Text(f.Key(d, "P")) + w;
        if (w != std::to_wstring(i + 1)) labels_[i] = w;
    }
}
OpenResult Reader::Load() {
    std::set<int> seen;
    pages_.clear();
    pageOf_.clear();
    Walk(f.Key(f.Root(), "Pages"), Val(), Val(), Val(), Val(), seen, 0);
    if (pages_.empty()) for (int i = 1; i < f.Count() && pages_.size() < 100000; ++i) { const Val v = f.Get(i); if (f.Key(v, "Type").Is("Page")) Walk(v, Val(), Val(), Val(), Val(), seen, 0); }  // a broken tree
    if (pages_.empty()) return OPEN_BAD;
    const Val& d = f.Key(f.Key(f.Root(), "OCProperties"), "D");
    const Val& off = f.Key(d, "OFF");
    if (off.a) for (auto& x : *off.a) if (x.t == T_REF) off_.insert(x.Int());
    if (f.Key(d, "BaseState").Is("OFF")) {
        const Val& all = f.Key(f.Key(f.Root(), "OCProperties"), "OCGs");
        if (all.a) for (auto& x : *all.a) if (x.t == T_REF) off_.insert(x.Int());
        const Val& on = f.Key(d, "ON");
        if (on.a) for (auto& x : *on.a) if (x.t == T_REF) off_.erase(x.Int());
    }
    LoadTags();
    LoadLabels();
    return OPEN_OK;
}
OpenResult Reader::Open(std::string data, const std::string& password) {
    try { OpenResult r = f.Open(std::move(data), password); return r == OPEN_OK ? Load() : r; } catch (const std::exception&) { return OPEN_BAD; }
}
OpenResult Reader::Unlock(const std::string& password) {
    try { OpenResult r = f.Unlock(password); return r == OPEN_OK ? Load() : r; } catch (const std::exception&) { return OPEN_BAD; }
}
std::wstring Reader::Info(const char* key) {
    try {
        std::wstring s = f.Text(f.Key(f.Trailer().count("Info") ? f.Trailer().at("Info") : Val(), key));
        for (auto& c : s) if (c < 32) c = L' ';
        size_t a = s.find_first_not_of(L' '), b = s.find_last_not_of(L' ');
        return a == std::wstring::npos ? L"" : s.substr(a, b - a + 1);
    } catch (const std::exception&) { return L""; }
}
std::wstring Reader::Language() { return f.Text(f.Key(f.Root(), "Lang")); }
bool Reader::HasForm() { const Val& a = f.Key(f.Key(f.Root(), "AcroForm"), "Fields"); return a.a && !a.a->empty(); }

std::vector<Mark> Reader::Marks() {
    std::vector<Mark> out;
    try {
        std::set<int> seen;
        std::function<void(Val, int)> walk = [&](Val n, int level) {
            while (n.HasDict() && level < 30 && out.size() < 100000 && !stop) {
                if (n.num && !seen.insert(n.num).second) return;
                Mark m;
                m.title = f.Text(f.Key(n, "Title"));
                for (auto& c : m.title) if (c < 32) c = L' ';
                m.level = level;
                bool ok;
                Link l = LinkOf(n, ok);
                if (ok) { m.page = l.page; m.y = l.y; }
                if (!m.title.empty()) out.push_back(m);
                walk(f.Key(n, "First"), level + 1);
                n = f.Key(n, "Next");
            }
        };
        walk(f.Key(f.Key(f.Root(), "Outlines"), "First"), 1);
    } catch (const std::exception&) {}
    return out;
}

// ---------------------------------------------------------------- the document as one text
static std::wstring EdgeKey(const std::wstring& t) {  // the same on every page but for the numbers
    std::wstring o;
    for (wchar_t c : t) {
        if (iswdigit(c) || (IsIndic(c) && Place(c) >= 0x66 && Place(c) <= 0x6F)) { if (o.empty() || o.back() != L'#') o += L'#'; }
        else if (c != L' ' && c != L'\t') o += (wchar_t)towlower(c);
    }
    bool roman = !o.empty() && o.size() < 8;
    for (wchar_t c : o) if (!wcschr(L"ivxlc", c)) roman = false;
    return roman ? L"#" : o;
}
void FindEdges(Page& p, const std::vector<const Page*>& near) {
    auto ends = [](const Page& q, bool top) {
        std::vector<const Para*> v;
        for (auto& x : q.paras) if (x.kind != K_PICTURE && x.kind != K_FIELD && x.kind != K_COMMENT) v.push_back(&x);
        std::stable_sort(v.begin(), v.end(), [&](const Para* a, const Para* b) { return top ? a->top > b->top : a->bottom < b->bottom; });
        if (v.size() > 2) v.resize(2);
        return v;
    };
    if (p.tagged) return;  // the file itself says what is only decoration
    std::map<int, size_t> sizes;  // letters much larger than those of the page are a heading ("Chapter 3"), wherever they stand
    for (auto& x : p.paras) sizes[(int)std::lround(x.size * 2)] += x.text.size();
    int main = 0;
    size_t most = 0;
    for (auto& s : sizes) if (s.second > most) { most = s.second; main = s.first; }
    std::vector<Para*> found;
    for (int side = 0; side < 2; ++side) {
        auto mine = ends(p, side == 0);
        for (size_t i = 0; i < mine.size(); ++i) {
            if (mine[i]->kind == K_EDGE) continue;
            if (mine[i]->text.size() > 120 || !mine[i]->breaks.empty() || mine[i]->size * 2 > main * 1.25) break;
            std::wstring key = EdgeKey(mine[i]->text);
            bool same = false;
            for (const Page* q : near) if (q) for (const Para* x : ends(*q, side == 0)) if (std::fabs(x->top - mine[i]->top) < 4 && x->text.size() <= 140 && EdgeKey(x->text) == key) same = true;
            if (!same) break;
            found.push_back(const_cast<Para*>(mine[i]));
        }
    }
    if (found.size() >= p.paras.size()) return;  // a page with nothing else
    for (Para* x : found) x->kind = K_EDGE;
}

void AddPage(View& v, const Page& p, int number, const ViewOptions& o) {
    v.pageStart.push_back(v.text.size());
    int linkBase = (int)v.links.size();
    v.links.insert(v.links.end(), p.links.begin(), p.links.end());
    int table = -1;
    size_t tableItem = 0;
    for (auto& q : p.paras) {
        if (q.kind == K_EDGE && !o.edges) { ++v.edges; continue; }
        size_t at = v.text.size();
        std::wstring t = q.text;
        if (o.printedLines) for (size_t b = q.breaks.size(); b-- > 0;) if (q.breaks[b] < t.size()) { if (t[q.breaks[b]] == L' ') t[q.breaks[b]] = L'\r'; }
        v.text += t;
        View::Item it{at, q.kind, q.level, q.size, v.text.size(), -1, number, -1, q.bold};
        if (q.kind == K_ROW && q.table >= 0) {
            if (q.table != table) { table = q.table; tableItem = v.items.size(); it.table = ++v.tables; v.items.push_back(it); v.items.back().level = 0; }
            v.items[tableItem].end = v.text.size();
            ++v.items[tableItem].level;  // the number of its rows
        } else { table = -1; if (q.kind == K_HEAD || q.kind == K_PICTURE || q.kind == K_FIELD || q.kind == K_COMMENT) v.items.push_back(it); else if (q.kind != K_EDGE && q.text.size() < 200 && q.size > 0) { it.kind = K_PARA; it.level = 0; v.items.push_back(it); } }
        for (auto& s : q.spans) if (s.to > s.from) v.items.push_back({at + s.from, 100, 0, 0, at + s.to, linkBase + s.link, number, -1, false});
        v.text += L'\r';
    }
    if (v.text.size() == v.pageStart.back()) {
        v.text += p.failed ? L"[This page could not be read.]" : p.big || p.pictures ? L"[This page is a picture and has no text.]" : L"[Empty page]";
        v.text += L'\r';
    }
}
void FindHeadings(View& v, const std::vector<Page>& pages) {
    std::map<int, long> sizes;
    bool tagged = false;
    for (auto& p : pages) for (auto& q : p.paras) { if (q.kind == K_HEAD) tagged = true; if (q.kind != K_EDGE && q.size > 0) sizes[(int)std::lround(q.size * 2)] += (long)q.text.size(); }
    int body = 0;
    long most = 0, all = 0;
    for (auto& s : sizes) { all += s.second; if (s.second > most) { most = s.second; body = s.first; } }
    std::vector<int> big;
    for (auto& s : sizes) if (s.first >= body * 1.14 && s.first >= body + 2 && s.second < all / 5) big.push_back(s.first);
    std::sort(big.rbegin(), big.rend());
    for (auto& it : v.items) {
        if (it.kind != K_PARA) continue;
        it.level = 0;
        if (tagged || it.end - it.at < 2) continue;
        int s = (int)std::lround(it.size * 2);
        bool letters = false;
        for (size_t i = it.at; i < it.end && i < v.text.size(); ++i) if (iswalpha(v.text[i]) || IsIndic(v.text[i])) letters = true;
        if (!letters) continue;
        auto b = std::find(big.begin(), big.end(), s);
        if (b != big.end()) it.level = std::min(6, (int)(b - big.begin()) + 1);
        else if (it.bold && s >= body && it.end - it.at < 90 && v.text[it.end - 1] != L'.' && v.text[it.end - 1] != L',') it.level = std::min(6, (int)big.size() + 1);
    }
}

}  // namespace pdf
