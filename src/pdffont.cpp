#include "pdffont.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace pdf {

static uint32_t Hex(const std::string& s, size_t from, size_t n) {
    uint32_t v = 0;
    for (size_t i = from; i < from + n; ++i) {
        char c = i < s.size() ? s[i] : 'x';
        int h = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (h < 0) return 0;
        v = v << 4 | (uint32_t)h;
    }
    return v;
}
uint32_t LetterOfName(const std::string& g0) {
    static const std::unordered_map<std::string, uint32_t> names = [] {
        std::unordered_map<std::string, uint32_t> m;
        for (const char* p = kGlyphNames; *p;) {
            const char* e = strchr(p, ' ');
            std::string n(p, e - p);
            uint32_t v = 0;
            for (p = e + 1; *p && *p != ' '; ++p) v = v << 4 | (uint32_t)(*p <= '9' ? *p - '0' : *p - 'a' + 10);
            if (*p) ++p;
            m[n] = v;
        }
        return m;
    }();
    if (g0.empty() || g0 == ".notdef") return 0;
    std::string g = g0.substr(0, g0.find('.', 1));
    auto it = names.find(g);
    if (it != names.end()) return it->second;
    if (g.size() >= 7 && g.compare(0, 3, "uni") == 0) return Hex(g, 3, 4);
    if (g.size() >= 5 && g.size() <= 7 && g[0] == 'u') return Hex(g, 1, g.size() - 1);
    size_t u = g.find('_');  // f_i
    if (u != std::string::npos && u > 0) return g == "f_i" ? 0xFB01 : g == "f_l" ? 0xFB02 : g == "f_f" ? 0xFB00 : g == "f_f_i" ? 0xFB03 : g == "f_f_l" ? 0xFB04 : 0;
    return 0;
}

// ---------------------------------------------------------------- code tables
static uint32_t Num(const std::string& s) { uint32_t v = 0; for (unsigned char c : s) v = v << 8 | c; return v; }

void CMap::Read(File& f, const std::string& data, int depth) {
    (void)f;
    if (depth > 5) return;
    Lexer x(data.data(), data.size());
    x.refs = false;
    std::vector<Val> st;
    for (;;) {
        Val v = x.Next();
        if (v.t == T_END) break;
        if (v.t != T_WORD) { if (st.size() < 1000) st.push_back(std::move(v)); continue; }
        if (v.s == "def" && st.size() >= 2 && st[st.size() - 2].Is("WMode")) vertical = st.back().Int() == 1;
        if (v.s == "usecmap" && !st.empty() && st.back().t == T_NAME) { if (st.back().s.compare(0, 8, "Identity") == 0) identity = true; }
        bool bfc = v.s == "beginbfchar", bfr = v.s == "beginbfrange", cs = v.s == "begincodespacerange", cc = v.s == "begincidchar", cr = v.s == "begincidrange";
        st.clear();
        if (!bfc && !bfr && !cs && !cc && !cr) continue;
        for (;;) {
            Val a = x.Next();
            if (a.t != T_STR) break;
            Val b = x.Next(), c;
            if (b.t == T_END) return;
            int bytes = (int)a.s.size();
            if (bytes > 4) continue;
            Range r{Num(a.s), Num(a.s), bytes, 0};
            if (bfc) { if (text.size() < 200000) text[r.lo] = b.t == T_STR ? Utf16Be(b.s.size() == 1 ? std::string(1, '\0') + b.s : b.s) : b.t == T_NAME ? [&] { std::wstring w; AddCp(w, LetterOfName(b.s)); return w; }() : L""; continue; }
            if (cc) { r.to = (uint32_t)b.Int(); cids.push_back(r); continue; }
            r.hi = Num(b.s);
            if (cs) { space.push_back(r); continue; }
            c = x.Next();
            if (cr) { r.to = (uint32_t)c.Int(); cids.push_back(r); continue; }
            if (r.hi < r.lo) continue;
            if (c.a) { for (size_t i = 0; i < c.a->size() && r.lo + i <= r.hi && text.size() < 200000; ++i) if ((*c.a)[i].t == T_STR) text[r.lo + (uint32_t)i] = Utf16Be((*c.a)[i].s); }
            else if (c.t == T_STR) {
                std::wstring w = Utf16Be(c.s.size() == 1 ? std::string(1, '\0') + c.s : c.s);
                if (w.empty()) continue;
                if (r.hi - r.lo < 256) for (uint32_t k = r.lo; k <= r.hi && text.size() < 200000; ++k) { std::wstring q = w; q.back() = (wchar_t)(q.back() + (k - r.lo)); text[k] = q; }
                else textRanges.push_back({r, w});
            }
        }
    }
    std::sort(cids.begin(), cids.end(), [](const Range& a, const Range& b) { return a.lo < b.lo; });
}
const std::wstring* CMap::Text(uint32_t code, std::wstring& room) const {
    auto it = text.find(code);
    if (it != text.end()) return &it->second;
    for (auto& r : textRanges) if (code >= r.first.lo && code <= r.first.hi) {
        room.assign(r.second, 0, r.second.size() - 1);
        AddCp(room, (uint32_t)r.second.back() + (code - r.first.lo));
        return &room;
    }
    return nullptr;
}
int CMap::Cid(uint32_t code) const {
    if (!cids.empty()) {
        auto it = std::upper_bound(cids.begin(), cids.end(), code, [](uint32_t c, const Range& r) { return c < r.lo; });
        for (int back = 0; it != cids.begin() && back < 4; ++back) { --it; if (code >= it->lo && code <= it->hi) return (int)(it->to + (code - it->lo)); }
    }
    return identity || cids.empty() ? (int)code : 0;
}

// ---------------------------------------------------------------- the font programs inside the file
struct Bytes {
    const std::string& s;
    uint32_t U8(size_t i) const { return i < s.size() ? (uint8_t)s[i] : 0; }
    uint32_t U16(size_t i) const { return U8(i) << 8 | U8(i + 1); }
    uint32_t U32(size_t i) const { return U16(i) << 16 | U16(i + 2); }
};
// The letters of the glyphs of a TrueType font, from its own table
static void TrueTypeLetters(const std::string& data, std::unordered_map<int, uint32_t>& out, std::unordered_map<uint32_t, int>* symbol) {
    Bytes b{data};
    int n = (int)b.U16(4);
    size_t cmap = 0;
    for (int i = 0; i < n && i < 100; ++i) if (data.compare(12 + 16 * i, 4, "cmap") == 0) cmap = b.U32(12 + 16 * i + 8);
    if (!cmap || cmap >= data.size()) return;
    for (int i = 0, m = (int)b.U16(cmap + 2); i < m && i < 50; ++i) {
        uint32_t plat = b.U16(cmap + 4 + 8 * i), enc = b.U16(cmap + 6 + 8 * i);
        size_t t = cmap + b.U32(cmap + 8 + 8 * i);
        bool uni = plat == 0 || (plat == 3 && (enc == 1 || enc == 10));
        auto add = [&](uint32_t ch, int g) {
            if (!g) return;
            if (uni) { auto& e = out[g]; if (!e || (e >= 0xE000 && e < 0xF900)) e = ch; }
            else if (symbol) (*symbol)[ch] = g;
        };
        uint32_t fmt = b.U16(t);
        if (fmt == 4) {
            uint32_t seg = b.U16(t + 6) / 2;
            size_t e = t + 14, s = e + 2 * seg + 2, d = s + 2 * seg, r = d + 2 * seg;
            for (uint32_t k = 0; k < seg && k < 20000; ++k) {
                uint32_t hi = b.U16(e + 2 * k), lo = b.U16(s + 2 * k), dl = b.U16(d + 2 * k), ro = b.U16(r + 2 * k);
                for (uint32_t c = lo; c <= hi && c < 0xFFFF; ++c) {
                    uint32_t g = ro ? b.U16(r + 2 * k + ro + 2 * (c - lo)) : c;
                    if (g) g = (g + dl) & 0xFFFF;
                    add(c, (int)g);
                }
            }
        } else if (fmt == 12) {
            uint32_t groups = std::min<uint32_t>(b.U32(t + 12), 20000), all = 0;
            for (uint32_t k = 0; k < groups; ++k) { uint32_t lo = b.U32(t + 16 + 12 * k), hi = b.U32(t + 20 + 12 * k), g = b.U32(t + 24 + 12 * k); for (uint32_t c = lo; c <= hi && ++all < 200000; ++c) add(c, (int)(g + c - lo)); }
        } else if (fmt == 6) {
            uint32_t first = b.U16(t + 6), cnt = b.U16(t + 8);
            for (uint32_t k = 0; k < cnt; ++k) add(first + k, (int)b.U16(t + 10 + 2 * k));
        } else if (fmt == 0) for (uint32_t k = 0; k < 256; ++k) add(k, (int)b.U8(t + 6 + k));
    }
}
// The letters of the codes of a simple Type 1 font, from the readable part of the font
static void Type1Letters(const std::string& data, std::vector<std::wstring>& letters) {
    size_t at = data.find("/Encoding"), end = data.find("eexec");
    if (at == std::string::npos || (end != std::string::npos && at > end)) return;
    std::string head = data.substr(at + 9, (end == std::string::npos ? data.size() : end) - at - 9);
    if (head.substr(0, 40).find("StandardEncoding") != std::string::npos) { for (int i = 0; i < 256; ++i) if (letters[i].empty()) AddCp(letters[i], kStandard[i]); return; }
    Lexer x(head.data(), head.size());
    x.refs = false;
    for (int guard = 0; guard < 5000; ++guard) {
        Val v = x.Next();
        if (v.t == T_END || (v.t == T_WORD && (v.s == "def" || v.s == "readonly") && guard > 40)) break;
        if (v.t != T_WORD || v.s != "dup") continue;
        Val n = x.Next(), g = x.Next();
        int c = n.Int(-1);
        if (g.t == T_NAME && c >= 0 && c < 256 && letters[c].empty()) AddCp(letters[c], LetterOfName(g.s));
    }
}
// The same for a CFF font (Type1C)
static void CffLetters(const std::string& data, std::vector<std::wstring>& letters) {
    Bytes b{data};
    struct Index { size_t base = 0, end = 0; int n = 0, off = 1; size_t offs = 0; };
    auto index = [&](size_t at) {
        Index x;
        x.n = (int)b.U16(at);
        if (!x.n) { x.end = at + 2; return x; }
        x.off = (int)b.U8(at + 2);
        x.offs = at + 3;
        x.base = x.offs + (size_t)(x.n + 1) * x.off - 1;
        return x;
    };
    auto off = [&](const Index& x, int i) { size_t v = 0; for (int k = 0; k < x.off; ++k) v = v << 8 | b.U8(x.offs + (size_t)i * x.off + k); return x.base + v; };
    auto close = [&](Index& x) { if (x.n) x.end = off(x, x.n); return x.end; };
    Index names = index(b.U8(2)), tops = index(close(names)), strings = index(close(tops));
    close(strings);
    if (!tops.n || strings.n > 65000) return;
    size_t p = off(tops, 0), e = std::min(data.size(), off(tops, 1)), charset = 0, enc = 0, chars = 0;
    std::vector<double> st;
    while (p < e) {
        int c = (int)b.U8(p++);
        if (c <= 21) {
            int op = c == 12 ? 1200 + (int)b.U8(p++) : c;
            if (op == 1230) return;  // glyphs by number only
            if (!st.empty()) { if (op == 15) charset = (size_t)st.back(); if (op == 16) enc = (size_t)st.back(); if (op == 17) chars = (size_t)st.back(); }
            st.clear();
        } else if (c == 28) { st.push_back((int16_t)b.U16(p)); p += 2; }
        else if (c == 29) { st.push_back((int32_t)b.U32(p)); p += 4; }
        else if (c == 30) { while (p < e) { int v = (int)b.U8(p++); if ((v & 15) == 15 || v >> 4 == 15) break; } st.push_back(0); }
        else if (c >= 32 && c <= 246) st.push_back(c - 139);
        else if (c >= 247 && c <= 250) st.push_back((c - 247) * 256 + (int)b.U8(p++) + 108);
        else if (c >= 251 && c <= 254) st.push_back(-(c - 251) * 256 - (int)b.U8(p++) - 108);
    }
    int glyphs = (int)b.U16(chars);
    if (!chars || !glyphs) return;
    static const std::vector<std::string> std391 = [] { std::vector<std::string> v; std::string s; for (const char* q = kCffNames;; ++q) { if (*q == ' ' || !*q) { v.push_back(s); s.clear(); if (!*q) break; } else s += *q; } return v; }();
    auto word = [&](int sid) -> std::string {
        if (sid < (int)std391.size()) return std391[sid];
        sid -= (int)std391.size();
        if (sid >= strings.n) return "";
        size_t a = off(strings, sid), z = off(strings, sid + 1);
        return a < z && z <= data.size() ? data.substr(a, z - a) : "";
    };
    std::vector<int> sid(glyphs, 0);
    if (charset > 2) {
        size_t q = charset;
        int f = (int)b.U8(q++), g = 1;
        if (f == 0) for (; g < glyphs; ++g, q += 2) sid[g] = (int)b.U16(q);
        else while (g < glyphs && q < data.size()) { int s = (int)b.U16(q), left = f == 1 ? (int)b.U8(q + 2) : (int)b.U16(q + 2); q += f == 1 ? 3 : 4; for (int k = 0; k <= left && g < glyphs; ++k) sid[g++] = s + k; }
    } else for (int g = 1; g < glyphs; ++g) sid[g] = g;
    auto set = [&](int code, int s) { if (code >= 0 && code < 256 && letters[code].empty()) AddCp(letters[code], LetterOfName(word(s))); };
    if (enc < 2) {
        std::unordered_map<uint32_t, int> have;
        for (int g = 1; g < glyphs; ++g) if (uint32_t u = LetterOfName(word(sid[g]))) have[u] = 1;
        for (int c = 0; c < 256; ++c) if (letters[c].empty() && kStandard[c] && have.count(kStandard[c])) AddCp(letters[c], kStandard[c]);
        return;
    }
    size_t q = enc;
    int f = (int)b.U8(q++), n = (int)b.U8(q++), g = 1;
    if ((f & 127) == 0) for (int i = 0; i < n && g < glyphs; ++i) set((int)b.U8(q++), sid[g++]);
    else for (int i = 0; i < n; ++i) { int c = (int)b.U8(q++), left = (int)b.U8(q++); for (int k = 0; k <= left && g < glyphs; ++k) set(c + k, sid[g++]); }
    if (f & 128) { n = (int)b.U8(q++); for (int i = 0; i < n; ++i, q += 3) set((int)b.U8(q), (int)b.U16(q + 1)); }
}

// ---------------------------------------------------------------- a font of the file
static bool Has(const std::string& s, const char* w) {
    std::string a = s;
    for (char& c : a) if (c >= 'A' && c <= 'Z') c += 32;
    return a.find(w) != std::string::npos;
}

std::shared_ptr<Font> LoadFont(File& f, const Val& d0) {
    auto o = std::make_shared<Font>();
    Font& t = *o;
    t.letters.assign(256, L"");
    t.widths.assign(256, -1);
    const Val d = f.R(d0);
    if (!d.HasDict()) return o;
    const std::string sub = f.Key(d, "Subtype").s;
    t.name = f.Key(d, "BaseFont").s;
    t.type0 = sub == "Type0";
    t.type3 = sub == "Type3";
    Val desc = f.Key(d, "FontDescriptor"), cid;
    if (t.type0) {
        const Val& k = f.Key(d, "DescendantFonts");
        cid = k.a && !k.a->empty() ? f.R((*k.a)[0]) : k;
        desc = f.Key(cid, "FontDescriptor");
    }
    int flags = f.Key(desc, "Flags").Int();
    t.bold = Has(t.name, "bold") || Has(t.name, "black") || (flags & (1 << 18)) || f.Key(desc, "FontWeight").Int() >= 600;
    t.italic = Has(t.name, "italic") || Has(t.name, "oblique") || (flags & 64);
    double up = f.Key(desc, "Ascent").n / 1000, down = f.Key(desc, "Descent").n / 1000;
    if (up > 0.3 && up < 2) t.up = up;
    if (down < 0 && down > -1) t.down = down;
    const Val& tu = f.Key(d, "ToUnicode");
    if (tu.t == T_STREAM) { t.toUnicode.Read(f, f.Data(tu)); t.hasToUnicode = !t.toUnicode.text.empty() || !t.toUnicode.textRanges.empty(); }

    if (t.type0) {
        const Val& e = f.Key(d, "Encoding");
        if (e.t == T_STREAM) {
            t.encoding.Read(f, f.Data(e));
            t.vertical = t.encoding.vertical || f.Key(e, "WMode").Int() == 1;
            if (f.Key(e, "UseCMap").s.compare(0, 8, "Identity") == 0) t.encoding.identity = true;
        } else {
            t.encoding.identity = e.s.compare(0, 8, "Identity") == 0;
            t.encoding.utf16 = e.s.find("UCS2") != std::string::npos || e.s.find("UTF16") != std::string::npos;
            t.vertical = !e.s.empty() && e.s.back() == 'V' && e.s.size() > 2 && e.s[e.s.size() - 2] == '-';
        }
        const Val& dw = f.Key(cid, "DW");
        t.other = dw.IsNum() ? dw.n : 1000;
        const Val& w = f.Key(cid, "W");
        if (w.a) for (size_t i = 0; i + 1 < w.a->size();) {
            int first = f.R((*w.a)[i]).Int();
            const Val& b = f.R((*w.a)[i + 1]);
            if (b.a) { for (size_t k = 0; k < b.a->size() && k < 70000; ++k) t.cidWidths[first + (int)k] = f.R((*b.a)[k]).n; i += 2; }
            else { if (i + 2 >= w.a->size()) break; double v = f.R((*w.a)[i + 2]).n; for (int k = first, last = std::min(b.Int(), first + 70000); k <= last; ++k) t.cidWidths[k] = v; i += 3; }
        }
        if (!t.hasToUnicode && !t.encoding.utf16) {
            const Val &ff = f.Key(desc, "FontFile2"), &f3 = f.Key(desc, "FontFile3");
            if (ff.t == T_STREAM) TrueTypeLetters(f.Data(ff), t.glyphLetters, nullptr);
            else if (f3.t == T_STREAM && f.Key(f3, "Subtype").Is("OpenType")) TrueTypeLetters(f.Data(f3), t.glyphLetters, nullptr);
            const Val& m = f.Key(cid, "CIDToGIDMap");
            if (m.t == T_STREAM) t.cidToGid = f.Data(m);
            t.noLetters = t.glyphLetters.empty();
        }
        return o;
    }

    const Val& w = f.Key(d, "Widths");
    int first = f.Key(d, "FirstChar").Int();
    if (w.a) for (size_t i = 0; i < w.a->size(); ++i) { int c = first + (int)i; if (c >= 0 && c < 256) t.widths[c] = f.R((*w.a)[i]).n; }
    t.other = f.Key(desc, "MissingWidth").n;
    if (t.type3) {
        t.matrix = f.Key(d, "FontMatrix");
        t.scale = t.matrix.a && !t.matrix.a->empty() ? std::fabs(f.R((*t.matrix.a)[0]).n) : 0.001;
        if (t.scale <= 0 || t.scale > 100) t.scale = 0.001;
    }

    // the letters: the file's list of names, then what the font says itself, then the usual encoding
    bool symbol = Has(t.name, "symbol"), dingbats = Has(t.name, "dingbat"), wing = Has(t.name, "wingding") || Has(t.name, "webding");
    const Val& e = f.Key(d, "Encoding");
    std::string base = e.t == T_NAME ? e.s : f.Key(e, "BaseEncoding").s;
    if (e.HasDict()) {
        const Val& df = f.Key(e, "Differences");
        int code = 0;
        if (df.a) for (auto& x0 : *df.a) {
            const Val& x = f.R(x0);
            if (x.IsNum()) code = x.Int();
            else if (x.t == T_NAME) { if (code >= 0 && code < 256) { t.letters[code].clear(); uint32_t u = LetterOfName(x.s); AddCp(t.letters[code], u); if (!u) t.letters[code] = L"\xFFFD"; } ++code; }
        }
    }
    const uint16_t* use = base == "WinAnsiEncoding" ? kWinAnsi : base == "MacRomanEncoding" ? kMacRoman : base == "StandardEncoding" ? kStandard : nullptr;
    const Val &f1 = f.Key(desc, "FontFile"), &f2 = f.Key(desc, "FontFile2"), &f3 = f.Key(desc, "FontFile3");
    if (!use && !t.hasToUnicode) {
        if (f1.t == T_STREAM) Type1Letters(f.Data(f1), t.letters);
        else if (f3.t == T_STREAM && !f.Key(f3, "Subtype").Is("OpenType")) CffLetters(f.Data(f3), t.letters);
        else if (f2.t == T_STREAM && (flags & 4)) {
            std::unordered_map<int, uint32_t> letter;
            std::unordered_map<uint32_t, int> glyph;
            TrueTypeLetters(f.Data(f2), letter, &glyph);
            for (auto& g : glyph) {
                uint32_t c = g.first >= 0xF000 && g.first < 0xF100 ? g.first - 0xF000 : g.first;
                auto it = letter.find(g.second);
                if (c < 256 && it != letter.end() && t.letters[c].empty()) AddCp(t.letters[c], it->second);
            }
        }
    }
    if (symbol) use = kSymbol;
    if (!use) use = f2.t == T_STREAM ? kWinAnsi : kStandard;
    for (int c = 0; c < 256; ++c) {
        if (!t.letters[c].empty()) { if (t.letters[c] == L"\xFFFD") t.letters[c] = t.hasToUnicode ? L" " : L""; continue; }  // a sign without any name beside named ones is an empty one
        if (dingbats) { if (c > 0x20 && c < 0x7F) AddCp(t.letters[c], 0x2700u + (uint32_t)c - 0x20); else if (c > 0xA0) AddCp(t.letters[c], 0x2760u + (uint32_t)c - 0xA0); continue; }
        if (wing) { if (c > 0x20) t.letters[c] = L"\x2022"; else t.letters[c] = L" "; continue; }
        if (t.type3 && !e.HasDict()) continue;
        AddCp(t.letters[c], use[c]);
    }
    if (!w.a) {
        const uint16_t* std = Has(t.name, "times") || Has(t.name, "serif") || Has(t.name, "roman") ? kTimes : kHelvetica;
        bool mono = Has(t.name, "courier") || (flags & 1);
        for (int c = 32; c < 256; ++c) t.widths[c] = mono ? 600 : c < 127 ? std[c - 32] : 550;
    }
    return o;
}

void Font::Read(const std::string& s, std::vector<Code>& out) const {
    out.clear();
    std::wstring room;
    if (!type0) {
        for (unsigned char c : s) {
            Code k{c, 1, L"", (widths[c] >= 0 ? widths[c] : other) * scale, true};
            const std::wstring* u = hasToUnicode ? toUnicode.Text(c, room) : nullptr;
            k.text = u ? *u : letters[c];
            k.known = !k.text.empty() || (u != nullptr);
            out.push_back(std::move(k));
        }
        return;
    }
    for (size_t i = 0; i < s.size();) {
        int bytes = 2;
        uint32_t code = 0;
        if (!encoding.space.empty()) {
            bytes = 0;
            for (int n = 1; n <= 4 && i + n <= s.size() && !bytes; ++n) {
                uint32_t v = 0;
                for (int k = 0; k < n; ++k) v = v << 8 | (uint8_t)s[i + k];
                for (auto& r : encoding.space) if (r.bytes == n) {
                    bool in = true;
                    for (int k = 0; k < n; ++k) { uint32_t q = v >> (8 * k) & 255; if (q < (r.lo >> (8 * k) & 255) || q > (r.hi >> (8 * k) & 255)) in = false; }
                    if (in) { bytes = n; break; }
                }
            }
            if (!bytes) bytes = std::max(1, encoding.space[0].bytes);
        }
        for (int k = 0; k < bytes; ++k) code = code << 8 | (i + k < s.size() ? (uint8_t)s[i + k] : 0);
        i += bytes;
        Code c{code, bytes, L"", 0, false};
        int cid = encoding.Cid(code);
        auto w = cidWidths.find(cid);
        c.width = (w != cidWidths.end() ? w->second : other) * scale;
        if (const std::wstring* u = toUnicode.Text(code, room)) { c.text = *u; c.known = true; }
        else if (encoding.utf16) { AddCp(c.text, code); c.known = true; }
        else if (!glyphLetters.empty()) {
            int g = cid;
            if (!cidToGid.empty()) g = (size_t)cid * 2 + 1 < cidToGid.size() ? (uint8_t)cidToGid[(size_t)cid * 2] << 8 | (uint8_t)cidToGid[(size_t)cid * 2 + 1] : 0;
            auto it = glyphLetters.find(g);
            if (it != glyphLetters.end()) { AddCp(c.text, it->second); c.known = true; }
        }
        out.push_back(std::move(c));
    }
}

}  // namespace pdf
