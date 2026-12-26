// See pdfwrite.h, and HANDOFF.md, "PDF files".
#include "pdfwrite.h"

#include <objidl.h>
#include <usp10.h>
#undef min
#undef max
#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <queue>
using std::max;
using std::min;
#include <gdiplus.h>

namespace pdfw {
namespace G = Gdiplus;

// Uniscribe is asked for when it is needed, so that the program starts without it.
static struct Usp {
    decltype(&::ScriptItemize) itemize = nullptr;
    decltype(&::ScriptBreak) breaks = nullptr;
    decltype(&::ScriptShape) shape = nullptr;
    decltype(&::ScriptPlace) place = nullptr;
    decltype(&::ScriptLayout) layout = nullptr;
    decltype(&::ScriptFreeCache) freeCache = nullptr;
    bool ok = false;
    Usp() {
        HMODULE m = LoadLibraryW(L"usp10.dll");
        if (!m) return;
        itemize = (decltype(itemize))(void*)GetProcAddress(m, "ScriptItemize");
        breaks = (decltype(breaks))(void*)GetProcAddress(m, "ScriptBreak");
        shape = (decltype(shape))(void*)GetProcAddress(m, "ScriptShape");
        place = (decltype(place))(void*)GetProcAddress(m, "ScriptPlace");
        layout = (decltype(layout))(void*)GetProcAddress(m, "ScriptLayout");
        freeCache = (decltype(freeCache))(void*)GetProcAddress(m, "ScriptFreeCache");
        ok = itemize && breaks && shape && place && layout && freeCache;
    }
} * g_usp;

// ---------------------------------------------------------------- small things
std::string Num(double v) {
    if (!(std::fabs(v) < 1e9)) return "0";
    char b[40];
    snprintf(b, sizeof b, "%.3f", v);
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s == "-0" ? "0" : s;
}
static std::string Hex4(unsigned v) { char b[8]; snprintf(b, sizeof b, "%04X", v & 0xFFFF); return b; }
std::string PdfText(const std::wstring& s) {
    bool plain = true;
    for (wchar_t c : s) plain &= c >= 32 && c < 127;
    std::string o;
    if (plain) {
        o = "(";
        for (wchar_t c : s) { if (c == '(' || c == ')' || c == '\\') o += '\\'; o += (char)c; }
        return o + ")";
    }
    o = "<FEFF";
    for (wchar_t c : s) o += Hex4(c);
    return o + ">";
}
static std::string Rgb(uint32_t c, const char* op) {
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    if (r == g && g == b) return Num(r / 255.0) + (op[0] == 'r' ? " g\n" : " G\n");
    return Num(r / 255.0) + " " + Num(g / 255.0) + " " + Num(b / 255.0) + " " + op + "\n";
}
bool operator==(const Look& a, const Look& b) {
    return a.size == b.size && a.bold == b.bold && a.italic == b.italic && a.underline == b.underline && a.strike == b.strike && a.color == b.color && a.rise == b.rise && a.face == b.face;
}

// ---------------------------------------------------------------- packing (zlib: LZ77 and Huffman codes made for the data)
namespace {
struct Bits {
    std::string out;
    uint64_t acc = 0;
    int n = 0;
    void Put(uint32_t v, int bits) { acc |= (uint64_t)v << n; n += bits; while (n >= 8) { out += (char)acc; acc >>= 8; n -= 8; } }
    void Flush() { if (n) { out += (char)acc; acc = 0; n = 0; } }
};
void Lengths(const std::vector<uint32_t>& freq, int maxLen, std::vector<uint8_t>& len) {
    size_t n = freq.size();
    len.assign(n, 0);
    std::vector<uint32_t> f = freq;
    for (;;) {
        struct Node { uint64_t w; int a, b; };
        std::vector<Node> t;
        typedef std::pair<uint64_t, int> Q;
        std::priority_queue<Q, std::vector<Q>, std::greater<Q>> q;
        std::vector<int> sym;
        for (size_t i = 0; i < n; ++i) if (f[i]) { q.push({f[i], (int)t.size()}); t.push_back({f[i], -1, (int)i}); }
        if (t.empty()) return;
        if (t.size() == 1) { len[t[0].b] = 1; return; }
        while (q.size() > 1) { Q a = q.top(); q.pop(); Q b = q.top(); q.pop(); q.push({a.first + b.first, (int)t.size()}); t.push_back({a.first + b.first, a.second, b.second}); }
        int most = 0;
        std::vector<std::pair<int, int>> st{{(int)t.size() - 1, 0}};
        while (!st.empty()) { auto [i, d] = st.back(); st.pop_back(); if (t[i].a < 0) { len[t[i].b] = (uint8_t)std::min(d, 255); most = std::max(most, d); } else { st.push_back({t[i].a, d + 1}); st.push_back({t[i].b, d + 1}); } }
        if (most <= maxLen) return;
        for (auto& x : f) if (x) x = x / 2 + 1;  // flatter, until the codes are short enough
    }
}
void Codes(const std::vector<uint8_t>& len, std::vector<uint16_t>& code) {
    int count[17] = {0};
    for (auto l : len) ++count[l];
    count[0] = 0;
    uint32_t next[17] = {0}, c = 0;
    for (int i = 1; i <= 16; ++i) { c = (c + count[i - 1]) << 1; next[i] = c; }
    code.assign(len.size(), 0);
    for (size_t i = 0; i < len.size(); ++i) if (len[i]) { uint32_t v = next[len[i]]++, r = 0; for (int k = 0; k < len[i]; ++k) r |= (v >> k & 1) << (len[i] - 1 - k); code[i] = (uint16_t)r; }
}
const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenBits[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
const uint8_t kDistBits[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
struct Sym { uint16_t len, dist; };  // dist 0: the letter len
void WriteBlock(Bits& b, const std::vector<Sym>& s, bool last) {
    static uint8_t lenOf[259], distOf[512];
    static bool made;
    if (!made) {
        for (int i = 0; i < 29; ++i) for (int l = kLenBase[i]; l < 259; ++l) lenOf[l] = (uint8_t)i;
        lenOf[258] = 28;
        for (int i = 0; i < 30; ++i) for (int d = kDistBase[i]; d <= 32768; ++d) { if (d <= 256) distOf[d - 1] = (uint8_t)i; else if ((d - 1) % 128 == 0) distOf[256 + ((d - 1) >> 7)] = (uint8_t)i; }
        made = true;
    }
    auto distCode = [&](int d) { return d <= 256 ? distOf[d - 1] : distOf[256 + ((d - 1) >> 7)]; };
    std::vector<uint32_t> fl(286), fd(30);
    fl[256] = 1;
    for (auto& x : s) if (x.dist) { ++fl[257 + lenOf[x.len]]; ++fd[distCode(x.dist)]; } else ++fl[x.len];
    std::vector<uint8_t> ll, dl;
    Lengths(fl, 15, ll);
    Lengths(fd, 15, dl);
    bool none = true;
    for (auto l : dl) none &= !l;
    if (none) dl[0] = 1;
    int nl = 286, nd = 30;
    while (nl > 257 && !ll[nl - 1]) --nl;
    while (nd > 1 && !dl[nd - 1]) --nd;
    std::vector<uint8_t> all(ll.begin(), ll.begin() + nl);
    all.insert(all.end(), dl.begin(), dl.begin() + nd);
    std::vector<std::pair<uint8_t, uint8_t>> rle;
    std::vector<uint32_t> fc(19);
    for (size_t i = 0; i < all.size();) {
        size_t e = i;
        while (e < all.size() && all[e] == all[i]) ++e;
        size_t n = e - i;
        if (!all[i]) {
            while (n >= 3) { size_t k = std::min<size_t>(n, 138); if (k >= 11) rle.push_back({18, (uint8_t)(k - 11)}); else rle.push_back({17, (uint8_t)(k - 3)}); n -= k; }
            while (n--) rle.push_back({0, 0});
        } else {
            rle.push_back({all[i], 0});
            --n;
            while (n >= 3) { size_t k = std::min<size_t>(n, 6); rle.push_back({16, (uint8_t)(k - 3)}); n -= k; }
            while (n--) rle.push_back({all[i], 0});
        }
        i = e;
    }
    for (auto& r : rle) ++fc[r.first];
    std::vector<uint8_t> cl;
    Lengths(fc, 7, cl);
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    int nc = 19;
    while (nc > 4 && !cl[order[nc - 1]]) --nc;
    std::vector<uint16_t> lc, dc, cc;
    Codes(ll, lc);
    Codes(dl, dc);
    Codes(cl, cc);
    b.Put(last, 1);
    b.Put(2, 2);
    b.Put(nl - 257, 5);
    b.Put(nd - 1, 5);
    b.Put(nc - 4, 4);
    for (int i = 0; i < nc; ++i) b.Put(cl[order[i]], 3);
    for (auto& r : rle) { b.Put(cc[r.first], cl[r.first]); if (r.first == 16) b.Put(r.second, 2); else if (r.first == 17) b.Put(r.second, 3); else if (r.first == 18) b.Put(r.second, 7); }
    for (auto& x : s) {
        if (!x.dist) { b.Put(lc[x.len], ll[x.len]); continue; }
        int l = lenOf[x.len], d = distCode(x.dist);
        b.Put(lc[257 + l], ll[257 + l]);
        b.Put(x.len - kLenBase[l], kLenBits[l]);
        b.Put(dc[d], dl[d]);
        b.Put(x.dist - kDistBase[d], kDistBits[d]);
    }
    b.Put(lc[256], ll[256]);
}
}  // namespace
std::string Pack(const std::string& in) {
    Bits b;
    b.out = "\x78\x9C";
    const uint8_t* p = (const uint8_t*)in.data();
    const size_t n = in.size();
    std::vector<int32_t> head(1 << 15, -1), prev(32768, -1);
    std::vector<Sym> s;
    s.reserve(33000);
    auto hash = [&](size_t i) { return (uint32_t)((p[i] | p[i + 1] << 8 | (uint32_t)p[i + 2] << 16) * 2654435761u) >> 17; };
    auto add = [&](size_t i) { if (i + 2 < n) { uint32_t h = hash(i); prev[i & 32767] = head[h]; head[h] = (int32_t)i; } };
    auto best = [&](size_t i, int& dist) {
        int most = 0, tries = 48;
        const int limit = (int)std::min<size_t>(258, n - i);
        if (limit < 3) return 0;
        for (int32_t c = head[hash(i)]; c >= 0 && i - c <= 32768 && tries--; c = prev[c & 32767]) {
            if ((size_t)c >= i || p[c + most] != p[i + most]) { if ((size_t)c >= i) break; continue; }
            int l = 0;
            while (l < limit && p[c + l] == p[i + l]) ++l;
            if (l > most) { most = l; dist = (int)(i - c); if (l == limit) break; }
        }
        return most >= 3 && !(most == 3 && dist > 4096) ? most : 0;
    };
    size_t i = 0;
    int dist = 0, len = n ? best(0, dist) : 0;
    while (i < n) {
        int nd = 0, nl = 0;
        add(i);
        if (len && len < 64 && i + 1 < n) nl = best(i + 1, nd);
        if (len && nl <= len) {
            s.push_back({(uint16_t)len, (uint16_t)dist});
            for (int k = 1; k < len; ++k) add(i + k);
            i += len;
            len = i < n ? best(i, dist) : 0;
        } else {
            s.push_back({p[i], 0});
            ++i;
            if (len) { len = nl; dist = nd; } else len = i < n ? best(i, dist) : 0;
        }
        if (s.size() >= 32768) { WriteBlock(b, s, false); s.clear(); }
    }
    WriteBlock(b, s, true);
    b.Flush();
    uint32_t a1 = 1, a2 = 0;
    for (size_t k = 0; k < n;) { size_t e = std::min(n, k + 5000); for (; k < e; ++k) { a1 += p[k]; a2 += a1; } a1 %= 65521; a2 %= 65521; }
    uint32_t ad = a2 << 16 | a1;
    for (int k = 24; k >= 0; k -= 8) b.out += (char)(ad >> k);
    return b.out;
}

// ---------------------------------------------------------------- fonts
static uint32_t U16(const std::string& s, size_t i) { return i + 2 <= s.size() ? (uint32_t)((uint8_t)s[i] << 8 | (uint8_t)s[i + 1]) : 0; }
static uint32_t U32(const std::string& s, size_t i) { return U16(s, i) << 16 | U16(s, i + 2); }
static void P16(std::string& s, uint32_t v) { s += (char)(v >> 8); s += (char)v; }
static void P32(std::string& s, uint32_t v) { P16(s, v >> 16); P16(s, v); }
static void Set16(std::string& s, size_t i, uint32_t v) { if (i + 2 <= s.size()) { s[i] = (char)(v >> 8); s[i + 1] = (char)v; } }

Writer::Writer() {
    if (!g_usp) g_usp = new Usp;
    dc_ = CreateCompatibleDC(nullptr);
    elems_.push_back({"Document", -1, {}, L"", L"", ""});
}
Writer::~Writer() {
    SelectObject(dc_, GetStockObject(SYSTEM_FONT));
    for (auto& f : fonts_) { if (f.cache && g_usp->ok) { SCRIPT_CACHE c = f.cache; g_usp->freeCache(&c); } if (f.h) DeleteObject(f.h); }
    DeleteDC(dc_);
}
std::string Writer::Table(const Font& f, const char* tag) {
    SelectObject(dc_, f.h);
    DWORD t;
    memcpy(&t, tag, 4);
    DWORD n = GetFontData(dc_, t, 0, nullptr, 0);
    if (n == GDI_ERROR || !n) return "";
    std::string s(n, 0);
    if (GetFontData(dc_, t, 0, &s[0], n) != n) return "";
    return s;
}
bool Writer::Font::Has(uint32_t c) const {
    auto it = std::upper_bound(starts.begin(), starts.end(), c);
    return it != starts.begin() && c <= ends[it - starts.begin() - 1];
}
static void ReadLetters(const std::string& t, std::vector<uint32_t>& starts, std::vector<uint32_t>& ends) {
    size_t best = 0;
    int rank = -1;
    bool symbol = false;
    for (uint32_t i = 0, n = U16(t, 2); i < n; ++i) {
        uint32_t pid = U16(t, 4 + i * 8), eid = U16(t, 6 + i * 8), off = U32(t, 8 + i * 8), fmt = U16(t, off);
        int r = fmt == 12 ? 4 : fmt != 4 ? -1 : pid == 3 && eid == 1 ? 3 : pid == 0 ? 2 : pid == 3 && eid == 0 ? 1 : -1;
        if (r > rank) { rank = r; best = off; symbol = r == 1; }
    }
    std::vector<std::pair<uint32_t, uint32_t>> v;
    if (rank == 4) {
        for (uint32_t i = 0, n = std::min<uint32_t>(U32(t, best + 12), 200000); i < n; ++i) v.push_back({U32(t, best + 16 + i * 12), U32(t, best + 20 + i * 12)});
    } else if (rank > 0) {
        uint32_t segs = U16(t, best + 6) / 2;
        size_t end = best + 14, start = end + segs * 2 + 2, delta = start + segs * 2, range = delta + segs * 2;
        for (uint32_t i = 0; i < segs; ++i) {
            uint32_t a = U16(t, start + i * 2), b = U16(t, end + i * 2), d = U16(t, delta + i * 2), o = U16(t, range + i * 2);
            for (uint32_t c = a; c <= b && c < 0xFFFF; ++c) {
                uint32_t g = o ? U16(t, range + i * 2 + o + (c - a) * 2) : c;
                if (g) g = (g + d) & 0xFFFF;
                if (!g) continue;
                uint32_t u = symbol && c >= 0xF000 ? c : c;
                if (!v.empty() && v.back().second + 1 == u) v.back().second = u; else v.push_back({u, u});
                if (symbol && c >= 0xF020 && c <= 0xF0FF) v.push_back({c - 0xF000, c - 0xF000});
            }
        }
    }
    std::sort(v.begin(), v.end());
    for (auto& x : v) { starts.push_back(x.first); ends.push_back(x.second); }
}
int Writer::FontFor(const std::wstring& face, bool bold, bool italic) {
    std::wstring key = face + (bold ? L"|b" : L"|") + (italic ? L"i" : L"");
    CharLowerBuffW(&key[0], (DWORD)key.size());
    auto it = fontOf_.find(key);
    if (it != fontOf_.end()) return it->second;
    auto make = [&](int height) { return CreateFontW(-height, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, italic, 0, 0, DEFAULT_CHARSET, OUT_TT_ONLY_PRECIS, 0, ANTIALIASED_QUALITY, 0, face.substr(0, 31).c_str()); };
    Font f;
    f.face = face;
    f.bold = bold;
    f.italic = italic;
    f.h = make(1000);
    std::string head = Table(f, "head");
    wchar_t real[LF_FACESIZE] = L"";
    GetTextFaceW(dc_, LF_FACESIZE, real);
    if (_wcsicmp(real, face.substr(0, 31).c_str())) f.may = false;  // Windows took another one: the caller's list decides which
    std::string os = Table(f, "OS/2"), cmap = Table(f, "cmap");
    f.em = (int)U16(head, 18);
    std::string cff = Table(f, "CFF ");
    f.cff = !cff.empty();
    if (f.cff) {  // a CFF font whose glyphs have numbers of another kind is left alone
        auto index = [&](size_t at, size_t& a, size_t& b) { uint32_t n = U16(cff, at), z = at + 2 < cff.size() ? (uint8_t)cff[at + 2] : 0; if (!n || z < 1 || z > 4) return a = b = at + 2; auto off = [&](uint32_t i) { uint32_t v = 0; for (uint32_t k = 0; k < z; ++k) v = v << 8 | (at + 3 + i * z + k < cff.size() ? (uint8_t)cff[at + 3 + i * z + k] : 0); return (size_t)v; }; size_t base = at + 2 + (n + 1) * z; a = base + off(0); b = base + off(1); return base + off(n); };
        size_t a, b, top = index((uint8_t)cff[2], a, b);
        index(top, a, b);
        if (b <= cff.size() && a < b && cff.substr(a, std::min<size_t>(b - a, 40)).find("\x0C\x1E") != std::string::npos) f.may = false;
    }
    if (head.size() < 54 || f.em < 16 || cmap.empty() || (!f.cff && Table(f, "glyf").empty())) f.may = false;
    uint32_t type = U16(os, 8);
    if ((type & 0xF) == 2 || (type & 0x200)) f.may = false;  // its maker does not allow it in files
    f.whole = (type & 0x100) != 0;
    if (f.may) {
        DeleteObject(f.h);
        f.h = make(f.em);
        SelectObject(dc_, f.h);
        TEXTMETRICW tm{};
        GetTextMetricsW(dc_, &tm);
        f.up = (double)tm.tmAscent / f.em;
        f.down = (double)tm.tmDescent / f.em;
        f.lead = (double)tm.tmExternalLeading / f.em;
        uint32_t style = U16(head, 44);
        f.fakeBold = bold && !(style & 1) && U16(os, 4) < 600;
        std::string post = Table(f, "post");
        f.fakeItalic = italic && !(style & 2) && !U32(post, 4);
        ReadLetters(cmap, f.starts, f.ends);
    }
    fonts_.push_back(std::move(f));
    return fontOf_[key] = (int)fonts_.size() - 1;
}
// The font for a letter: the one asked for, else one of Windows that has it.
int Writer::Pick(const Look& k, uint32_t c, int now) {
    static const wchar_t* others[] = {L"Nirmala UI", L"Segoe UI", L"Segoe UI Symbol", L"Segoe UI Emoji", L"Microsoft YaHei", L"Yu Gothic", L"Malgun Gothic", L"Arial Unicode MS", L"Tunga", L"Mangal",
                                      L"Arial", L"Tahoma", L"Times New Roman", L"Noto Sans Kannada", L"Noto Sans Devanagari", L"Noto Sans", L"DejaVu Sans", L"Symbol"};
    int f = FontFor(k.face, k.bold, k.italic);
    if (fonts_[f].may && fonts_[f].Has(c)) return f;
    if (now >= 0 && fonts_[now].bold == k.bold && fonts_[now].italic == k.italic && fonts_[now].Has(c)) return now;
    int any = fonts_[f].may ? f : -1;
    for (auto n : others) { int o = FontFor(n, k.bold, k.italic); if (!fonts_[o].may) continue; if (fonts_[o].Has(c)) return o; if (any < 0) any = o; }
    return any;
}
double Writer::LineHeight(const Look& k, double* up) {
    int f = Pick(k, 'x', -1);
    if (f < 0) { if (up) *up = k.size * 0.9; return k.size * 1.2; }
    if (up) *up = fonts_[f].up * k.size;
    return (fonts_[f].up + fonts_[f].down + fonts_[f].lead) * k.size;
}
int Writer::Code(int font, uint16_t gid, const std::wstring& text, double w) {
    Font& f = fonts_[font];
    std::pair<uint16_t, std::wstring> key(gid, f.cff ? L"" : text);  // in a CFF font a glyph has one number only
    auto it = f.codes.find(key);
    if (it != f.codes.end()) { if (f.cff && f.list[it->second].text.empty()) f.list[it->second].text = text; return f.cff ? gid : it->second + 1; }
    if (f.list.size() > 65000) return 0;
    f.codes[key] = (int)f.list.size();
    f.list.push_back({gid, text, w});
    return f.cff ? gid : (int)f.list.size();
}

// ---------------------------------------------------------------- setting text in lines
static uint32_t CharAt(const std::wstring& s, size_t i, size_t* len) {
    uint32_t c = s[i];
    *len = 1;
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.size() && s[i + 1] >= 0xDC00 && s[i + 1] < 0xE000) { *len = 2; return 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00); }
    return c;
}
static bool Joins(uint32_t c) {  // stays in the font of the letter before it
    if (c == 0x200C || c == 0x200D || (c >= 0xFE00 && c < 0xFE10) || (c >= 0x300 && c < 0x370) || c == 0x964 || c == 0x965) return true;
    if (c >= 0x900 && c < 0xD80) { uint32_t k = (c - 0x900) % 0x80; return k < 4 || (k >= 0x3A && k <= 0x57 && k != 0x3D && k != 0x50) || k == 0x62 || k == 0x63; }
    return false;
}
void Writer::Shaped(const Para& p, const Look& k, int font, size_t a, size_t b, const void* analysis, std::vector<Part>& out) {
    Part t;
    t.font = font;
    t.from = a;
    t.to = b;
    if (font < 0) { t.cluster.assign(b - a, 0); out.push_back(t); return; }
    Font& f = fonts_[font];
    SelectObject(dc_, f.h);
    SCRIPT_ANALYSIS sa = *(const SCRIPT_ANALYSIS*)analysis;
    sa.fLogicalOrder = TRUE;
    t.rtl = sa.fRTL;
    int n = (int)(b - a), made = 0;
    std::vector<WORD> g((size_t)n * 3 / 2 + 32), cl(n);
    std::vector<SCRIPT_VISATTR> va(g.size());
    HRESULT hr;
    SCRIPT_CACHE cache = f.cache;
    for (;;) {
        hr = g_usp->shape(dc_, &cache, p.text.data() + a, n, (int)g.size(), &sa, g.data(), cl.data(), va.data(), &made);
        if (hr == E_OUTOFMEMORY && g.size() < 100000) { g.resize(g.size() * 2); va.resize(g.size()); continue; }
        if (FAILED(hr) && sa.eScript != SCRIPT_UNDEFINED) { sa.eScript = SCRIPT_UNDEFINED; continue; }
        break;
    }
    std::vector<int> adv(std::max(1, made));
    std::vector<GOFFSET> off(std::max(1, made));
    ABC abc;
    if (SUCCEEDED(hr)) hr = g_usp->place(dc_, &cache, g.data(), made, va.data(), &sa, adv.data(), off.data(), &abc);
    f.cache = cache;
    if (FAILED(hr)) { made = 0; }
    for (int i = 0; i < made; ++i) t.glyphs.push_back({g[i], (double)adv[i] / f.em, (double)(t.rtl ? -off[i].du : off[i].du) / f.em, (double)off[i].dv / f.em});
    for (int i = 0; i < n; ++i) t.cluster.push_back(made ? cl[i] : 0);
    double w = 0;
    for (auto& x : t.glyphs) w += x.adv;
    t.w = w * k.size;
    out.push_back(std::move(t));
}
void Writer::Set(Para& p, const Shape& s) {
    p.text.clear();
    p.lines.clear();
    p.height = 0;
    std::vector<int> of;  // piece of each character
    for (size_t i = 0; i < p.pieces.size(); ++i) {
        Piece& q = p.pieces[i];
        if (q.image >= 0) q.text = L"\xFFFC";
        for (auto& c : q.text) if (c == L'\n' || c == L'\r' || c == L'\f' || c == 0x2028) c = L'\v'; else if (c < 32 && c != L'\t' && c != L'\v') c = L' ';
        p.text += q.text;
        of.resize(p.text.size(), (int)i);
    }
    const size_t n = p.text.size();
    std::vector<Part> parts;     // in the order of the text
    std::vector<uint8_t> soft(n + 1), space(n + 1), stop(n + 1, 1), level(n + 1);
    if (n && g_usp->ok) {
        std::vector<SCRIPT_ITEM> items(n + 2);
        int count = 0;
        SCRIPT_CONTROL sc{};
        SCRIPT_STATE ss{};
        if (FAILED(g_usp->itemize(p.text.data(), (int)n, (int)n + 1, &sc, &ss, items.data(), &count))) count = 0;
        for (int i = 0; i < count; ++i) {
            size_t a = (size_t)items[i].iCharPos, b = (size_t)items[i + 1].iCharPos;
            std::vector<SCRIPT_LOGATTR> la(b - a);
            if (SUCCEEDED(g_usp->breaks(p.text.data() + a, (int)(b - a), &items[i].a, la.data())))
                for (size_t c = a; c < b; ++c) { soft[c] = la[c - a].fSoftBreak; stop[c] = la[c - a].fCharStop; }
            for (size_t c = a; c < b; ++c) level[c] = (uint8_t)items[i].a.s.uBidiLevel;
            for (size_t c = a; c < b;) {
                const Look& k = p.pieces[of[c]].look;
                wchar_t ch = p.text[c];
                if (ch == L'\t' || ch == L'\v' || p.pieces[of[c]].image >= 0) { Part t; t.piece = of[c]; t.from = c; t.to = c + 1; t.cluster = {0}; parts.push_back(t); ++c; continue; }
                size_t len, e = c;
                int font = Pick(k, CharAt(p.text, c, &len), -1);
                e = c + len;
                while (e < b && of[e] < (int)p.pieces.size()) {
                    wchar_t d = p.text[e];
                    if (d == L'\t' || d == L'\v' || p.pieces[of[e]].image >= 0) break;
                    const Piece &x = p.pieces[of[c]], &y = p.pieces[of[e]];
                    if (of[e] != of[c] && (!(x.look == y.look) || x.url != y.url || x.note != y.note)) break;
                    uint32_t u = CharAt(p.text, e, &len);
                    if (!Joins(u) && u != ' ' && Pick(k, u, font) != font) break;
                    e += len;
                }
                e = std::min(e, b);
                size_t was = parts.size();
                Shaped(p, k, font, c, e, &items[i].a, parts);
                for (; was < parts.size(); ++was) parts[was].piece = of[c];
                c = e;
            }
        }
    }
    for (size_t c = 0; c < n; ++c) {
        wchar_t ch = p.text[c];
        space[c] = ch == L' ' || ch == 0x3000 || ch == 0x200B || (ch >= 0x2000 && ch <= 0x200A && ch != 0x2007);
        if (c && (p.text[c - 1] == L'\t' || p.text[c - 1] == L'-' || p.text[c - 1] == 0x200B || p.text[c - 1] == 0x2013 || p.text[c - 1] == 0x2014) && !iswdigit(ch) && !space[c]) soft[c] = 1;
        if (c && space[c - 1] && !space[c] && ch != 0x964 && ch != 0x965) soft[c] = 1;
        if (space[c]) soft[c] = 0;
        if (c && (p.text[c - 1] == 0xFFFC || ch == 0xFFFC)) soft[c] = 1;
    }
    // width of the characters: that of a cluster belongs to its first one
    std::vector<double> cw(n);
    std::vector<uint32_t> partOf(n);
    for (size_t t = 0; t < parts.size(); ++t) {
        Part& q = parts[t];
        const Piece& pc = p.pieces[q.piece];
        for (size_t c = q.from; c < q.to; ++c) partOf[c] = (uint32_t)t;
        if (q.font < 0) { cw[q.from] = pc.image >= 0 ? pc.w : 0; continue; }
        for (size_t c = q.from; c < q.to;) {
            size_t e = c + 1;
            while (e < q.to && q.cluster[e - q.from] == q.cluster[c - q.from]) { stop[e] = 0; ++e; }
            size_t g2 = e < q.to ? q.cluster[e - q.from] : q.glyphs.size();
            for (size_t g = q.cluster[c - q.from]; g < g2; ++g) cw[c] += q.glyphs[g].adv * pc.look.size;
            c = e;
        }
    }
    size_t at = 0;
    bool firstLine = true;
    do {
        double left = s.left + (firstLine ? s.first : 0), room = std::max(10.0, s.width - s.right - left), w = 0, solid = 0;
        size_t e = at, good = at;
        bool hard = false;
        double goodSolid = 0;
        std::vector<std::pair<size_t, double>> tabs;
        for (; e < n; ++e) {
            wchar_t ch = p.text[e];
            if (ch == L'\v') { hard = true; break; }
            if (soft[e] && e > at) { good = e; goodSolid = solid; }
            double add = cw[e];
            if (ch == L'\t') {
                double x = left + w, to = (std::floor(x / s.tab + 0.001) + 1) * s.tab;
                if (firstLine && s.first < 0 && x < s.left - 0.5) to = std::min(to, s.left);
                add = to - x;
                tabs.push_back({e, add});
            }
            if (!space[e] && w + add > room + 0.01 && e > at && ch != L'\t') {
                if (good > at) { e = good; solid = goodSolid; break; }
                while (e > at + 1 && !stop[e]) --e;  // a word longer than the line
                solid = 0;
                for (size_t c = at; c < e; ++c) solid += cw[c];
                break;
            }
            w += add;
            if (!space[e]) solid = w;
        }
        Line l;
        l.from = at;
        l.to = e;
        l.last = hard || e >= n;
        l.width = solid;
        // the parts of this line
        std::vector<Part> in;
        std::vector<BYTE> lev;
        for (size_t c = at; c < e;) {
            const Part& q = parts[partOf[c]];
            Part t;
            t.piece = q.piece;
            t.font = q.font;
            t.rtl = q.rtl;
            t.from = c;
            t.to = std::min(q.to, e);
            const Piece& pc = p.pieces[q.piece];
            if (q.font >= 0) {
                size_t g1 = q.cluster[c - q.from], g2 = t.to < q.to ? q.cluster[t.to - q.from] : q.glyphs.size();
                t.glyphs.assign(q.glyphs.begin() + g1, q.glyphs.begin() + std::max(g1, g2));
                for (size_t k = c; k < t.to; ++k) t.cluster.push_back(q.cluster[k - q.from] - (uint32_t)g1);
                for (auto& g : t.glyphs) t.w += g.adv * pc.look.size;
            } else if (pc.image >= 0) t.w = pc.w;
            else for (auto& tb : tabs) if (tb.first == c) t.w = tb.second;
            lev.push_back(level[c]);
            if (q.font >= 0) {
                const Font& f = fonts_[q.font];
                l.up = std::max(l.up, (f.up + f.lead / 2) * pc.look.size + pc.look.rise);
                l.down = std::max(l.down, (f.down + f.lead / 2) * pc.look.size - pc.look.rise);
            } else if (pc.image >= 0) l.up = std::max(l.up, pc.h);
            if (pc.note >= 0 && (l.notes.empty() || l.notes.back() != pc.note)) l.notes.push_back(pc.note);
            c = t.to;
            in.push_back(std::move(t));
        }
        if (l.up + l.down <= 0) {  // an empty line is as high as its letters would be
            double up, h = LineHeight(p.pieces.empty() ? Look() : p.pieces[n ? of[std::min(at, n - 1)] : 0].look, &up);
            l.up = up;
            l.down = h - up;
        }
        if (in.size() > 1) {
            std::vector<int> order(in.size());
            if (g_usp->ok && SUCCEEDED(g_usp->layout((int)in.size(), lev.data(), order.data(), nullptr))) for (int i : order) l.parts.push_back(std::move(in[i]));
            else l.parts = std::move(in);
        } else l.parts = std::move(in);
        double x = 0;
        for (auto& t : l.parts) { t.x = x; x += t.w; }
        double free = room - solid;
        l.x = left + (s.align == 1 ? free / 2 : s.align == 2 ? free : 0);
        if (s.align == 3 && !l.last && free > 0 && free < room * 0.5) {  // wider spaces
            size_t end = l.to, spaces = 0;
            while (end > l.from && space[end - 1]) --end;
            bool plain = true;
            for (auto& t : l.parts) plain &= !t.rtl;
            for (size_t c = l.from; c < end; ++c) spaces += p.text[c] == L' ';
            if (spaces && plain) {
                double each = free / spaces, shift = 0;
                for (auto& t : l.parts) {
                    t.x += shift;
                    double size = p.pieces[t.piece].look.size, more = 0;
                    if (t.font >= 0) for (size_t c = t.from; c < t.to && c < end; ++c) if (p.text[c] == L' ' && t.cluster[c - t.from] < t.glyphs.size()) { t.glyphs[t.cluster[c - t.from]].adv += each / size; more += each; }
                    t.w += more;
                    shift += more;
                }
                l.width = room;
            }
        }
        p.height += l.up + l.down;
        p.lines.push_back(std::move(l));
        at = hard ? e + 1 : e;
        firstLine = false;
        if (hard && at >= n) {  // a new line at the end: an empty line
            Line x;
            x.from = x.to = n;
            x.last = true;
            x.up = p.lines.back().up;
            x.down = p.lines.back().down;
            x.x = s.left;
            p.height += x.up + x.down;
            p.lines.push_back(x);
            break;
        }
    } while (at < n);
}

// ---------------------------------------------------------------- pages and structure
int Writer::AddPage(double w, double h) { Page p; p.w = w; p.h = h; pages_.push_back(std::move(p)); return (int)pages_.size() - 1; }
int Writer::Elem(const char* type, int parent) {
    elems_.push_back({type, parent, {}, L"", L"", ""});
    int e = (int)elems_.size() - 1;
    Kid k;
    k.elem = e;
    elems_[parent].kids.push_back(k);
    return e;
}
void Writer::Begin(int page, int elem) {
    End(page);
    Page& p = pages_[page];
    int m = (int)p.owners.size();
    p.owners.push_back(elem);
    Kid k;
    k.page = page;
    k.mcid = m;
    elems_[elem].kids.push_back(k);
    p.content += "/" + elems_[elem].type + "<</MCID " + std::to_string(m) + ">>BDC\n";
    p.open = true;
}
void Writer::Nothing(int page) { End(page); pages_[page].content += "/Artifact BMC\n"; pages_[page].open = true; }
void Writer::End(int page) { if (pages_[page].open) { pages_[page].content += "EMC\n"; pages_[page].open = false; } }

void Writer::Box(int page, double x, double y, double w, double h, uint32_t color) {
    Page& p = pages_[page];
    p.content += Rgb(color, "rg") + Num(x) + " " + Num(p.h - y - h) + " " + Num(w) + " " + Num(h) + " re f\n";
}
void Writer::Rule(int page, double x1, double y1, double x2, double y2, double width, uint32_t color, int dash) {
    Page& p = pages_[page];
    p.content += "q " + Rgb(color, "RG") + Num(width) + " w " + (dash == 1 ? "[3 2] 0 d " : dash == 2 ? "[1 1] 0 d " : "") + Num(x1) + " " + Num(p.h - y1) + " m " + Num(x2) + " " + Num(p.h - y2) + " l S Q\n";
}
void Writer::Picture(int page, int image, double x, double y, double w, double h) {
    Page& p = pages_[page];
    p.images[image] = 1;
    p.content += "q " + Num(w) + " 0 0 " + Num(h) + " " + Num(x) + " " + Num(p.h - y - h) + " cm /I" + std::to_string(image) + " Do Q\n";
}
void Writer::Link(int page, double x, double y, double w, double h, const std::wstring& url, int elem) {
    if (url.empty()) return;
    Kid k;
    k.annot = (int)annots_.size();
    annots_.push_back({page, x, y, w, h, url, elem});
    if (elem >= 0) elems_[elem].kids.push_back(k);
}

// ---------------------------------------------------------------- showing text
static bool Hard(const std::wstring& s) {  // letters that are drawn in another way or order than they are written
    for (wchar_t c : s) if ((c >= 0x300 && c < 0x370) || (c >= 0x590 && c < 0x1100) || (c >= 0x1780 && c < 0x1800) || c == 0x200C || c == 0x200D || (c >= 0xD800 && c < 0xE000)) return true;
    return false;
}
void Writer::ShowText(int page, const Para& p, const Part& t, double x, double base, double) {
    Page& pg = pages_[page];
    const Look& k = p.pieces[t.piece].look;
    Font& f = fonts_[t.font];
    if (t.glyphs.empty()) return;
    pg.fonts[t.font] = 1;
    std::string& o = pg.content;
    const double y = pg.h - base + k.rise;
    o += "BT /F" + std::to_string(t.font) + " " + Num(k.size) + " Tf " + Rgb(k.color, "rg");
    if (f.fakeBold) o += "2 Tr " + Num(k.size / 30) + " w " + Rgb(k.color, "RG");
    // words: the spaces between them are by themselves
    struct Word { size_t a, b; };
    std::vector<Word> words;
    for (size_t c = t.from; c < t.to;) {
        size_t e = c + 1;
        bool sp = p.text[c] == L' ';
        while (e < t.to && ((p.text[e] == L' ') == sp || t.cluster[e - t.from] == t.cluster[c - t.from])) ++e;
        words.push_back({c, e});
        c = e;
    }
    auto firstGlyph = [&](size_t c) { return c < t.to ? (size_t)t.cluster[c - t.from] : t.glyphs.size(); };
    double pen = t.rtl ? x + t.w : x;
    if (t.rtl) std::reverse(words.begin(), words.end()), pen = x;
    double shown = -1e9;  // where the reader's pen is, in points
    bool open = false;
    auto close = [&] { if (open) { o += "]TJ\n"; open = false; } };
    double lastRise = 0;
    auto glyph = [&](const Glyph& g, const std::wstring& text) {
        double gx = pen + g.dx * k.size, gy = g.dy * k.size;
        double own = g.adv * 1000;
        int code = Code(t.font, g.id, text, own);
        const Font::Code& c = f.cff ? f.list[f.codes[{g.id, L""}]] : f.list[code ? code - 1 : 0];
        double gap = gx - shown;
        if (std::fabs(gap) > 200 || gy != lastRise || !open) {
            close();
            o += "1 0 " + std::string(f.fakeItalic ? "0.21" : "0") + " 1 " + Num(gx) + " " + Num(y + gy) + " Tm [";
            open = true;
            lastRise = gy;
            shown = gx;
        } else if (std::fabs(gap) > 0.004 * k.size) { o += Num(-gap * 1000 / k.size); shown = gx; }
        o += "<" + Hex4((unsigned)code) + ">";
        shown += std::round(c.w) / 1000 * k.size;
        pen += g.adv * k.size;
    };
    for (auto& w : words) {
        std::wstring word = p.text.substr(w.a, w.b - w.a);
        bool hard = Hard(word), odd = false;
        // the text of each glyph: the letters of a cluster are dealt out over its glyphs
        size_t g1 = firstGlyph(w.a), g2 = firstGlyph(w.b);
        std::vector<std::wstring> of(g2 > g1 ? g2 - g1 : 0);
        for (size_t c = w.a; c < w.b;) {
            size_t e = c + 1;
            while (e < w.b && t.cluster[e - t.from] == t.cluster[c - t.from]) ++e;
            size_t a = firstGlyph(c), b = std::min(g2, firstGlyph(e)), k2 = c;
            for (size_t g = a; g < b; ++g) {
                if (k2 >= e) { odd = true; continue; }
                size_t take = g + 1 == b ? e - k2 : 1;
                if (take == 1 && k2 + 1 < e && p.text[k2] >= 0xD800 && p.text[k2] < 0xDC00) take = 2;
                of[g - g1] = p.text.substr(k2, take);
                k2 += take;
            }
            c = e;
        }
        if (hard || odd) { close(); o += "/Span<</ActualText " + PdfText(word) + ">>BDC\n"; }
        if (t.rtl) for (size_t g = g2; g-- > g1;) glyph(t.glyphs[g], of[g - g1]);
        else for (size_t g = g1; g < g2; ++g) glyph(t.glyphs[g], of[g - g1]);
        if (hard || odd) { close(); o += "EMC\n"; }
    }
    close();
    if (f.fakeBold) o += "0 Tr ";
    o += "ET\n";
    if (k.underline || k.strike) {
        double th = std::max(0.4, k.size / 18);
        if (k.underline) Box(page, x, base - k.rise + k.size * 0.11, t.w, th, k.color);
        if (k.strike) Box(page, x, base - k.rise - k.size * 0.27, t.w, th, k.color);
    }
}
void Writer::DrawLine(int page, const Para& p, const Line& l, double x, double base, int elem, std::map<int, int>& links) {
    int now = -2;  // element that is open; -1: decoration
    size_t end = l.to;
    while (end > l.from && p.text[end - 1] == L' ') --end;
    for (auto& t : l.parts) {
        const Piece& q = p.pieces[t.piece];
        int want = elem;
        if (elem >= 0 && !q.url.empty()) {
            int first = t.piece;  // pieces of one link belong together
            while (first > 0 && p.pieces[first - 1].url == q.url) --first;
            auto it = links.find(first);
            if (it == links.end()) it = links.insert({first, Elem("Link", elem)}).first;
            want = it->second;
        }
        if (q.image >= 0 && elem >= 0) {
            int fig = Elem("Figure", want);
            Alt(fig, q.alt.empty() ? L"Picture" : q.alt);
            Begin(page, fig);
            now = -2;
            Picture(page, q.image, x + l.x + t.x, base - q.h, q.w, q.h);
            End(page);
        } else if (t.font >= 0) {
            if (now != want) { if (want >= 0) Begin(page, want); else Nothing(page); now = want; }
            ShowText(page, p, t, x + l.x + t.x, base, 0);
        } else if (q.image >= 0) Picture(page, q.image, x + l.x + t.x, base - q.h, q.w, q.h);
        if (!q.url.empty() && (t.font >= 0 || q.image >= 0)) {
            double h = q.image >= 0 ? q.h : q.look.size * 1.2;
            Link(page, x + l.x + t.x, base - (q.image >= 0 ? q.h : q.look.size * 0.95), t.w, h, q.url, elem >= 0 ? want : -1);
        }
    }
    End(page);
}

// ---------------------------------------------------------------- pictures
static bool Encoder(const wchar_t* mime, CLSID& id) {
    UINT n = 0, z = 0;
    G::GetImageEncodersSize(&n, &z);
    if (!z) return false;
    std::vector<char> b(z);
    auto* c = (G::ImageCodecInfo*)b.data();
    G::GetImageEncoders(n, z, c);
    for (UINT i = 0; i < n; ++i) if (!wcscmp(c[i].MimeType, mime)) { id = c[i].Clsid; return true; }
    return false;
}
static void StartGdi() {
    static ULONG_PTR token;
    if (token) return;
    G::GdiplusStartupInput in;
    G::GdiplusStartup(&token, &in, nullptr);
}
static std::string Predicted(const std::vector<uint8_t>& px, int w, int h, int n) {  // rows as PNG has them
    std::string out;
    out.reserve((size_t)(w * n + 1) * h);
    size_t row = (size_t)w * n;
    std::vector<uint8_t> zero(row), t[3];
    for (auto& v : t) v.resize(row);
    for (int y = 0; y < h; ++y) {
        const uint8_t *c = &px[y * row], *u = y ? c - row : zero.data();
        long sum[3] = {0, 0, 0};
        for (size_t i = 0; i < row; ++i) {
            int a = i >= (size_t)n ? c[i - n] : 0, b = u[i], d = i >= (size_t)n ? u[i - n] : 0, e = a + b - d, pa = std::abs(e - a), pb = std::abs(e - b), pd = std::abs(e - d);
            t[0][i] = (uint8_t)(c[i] - a);
            t[1][i] = (uint8_t)(c[i] - b);
            t[2][i] = (uint8_t)(c[i] - (pa <= pb && pa <= pd ? a : pb <= pd ? b : d));
            for (int k = 0; k < 3; ++k) sum[k] += std::abs((int)(int8_t)t[k][i]);
        }
        int best = sum[1] <= sum[0] && sum[1] <= sum[2] ? 1 : sum[2] < sum[0] ? 2 : 0;
        static const char type[3] = {1, 2, 4};
        out += type[best];
        out.append((const char*)t[best].data(), row);
    }
    return out;
}
int Writer::AddImage(Img&& im) {
    im.key = std::hash<std::string>()(im.data) ^ std::hash<std::string>()(im.mask) * 3;
    for (size_t i = 0; i < images_.size(); ++i) if (images_[i].key == im.key && images_[i].data == im.data && images_[i].mask == im.mask) return (int)i;
    images_.push_back(std::move(im));
    return (int)images_.size() - 1;
}
int Writer::Image(const uint8_t* bgra, int w, int h, int stride, bool alpha) {
    if (w <= 0 || h <= 0) return -1;
    std::vector<uint8_t> px((size_t)w * h * 3), a((size_t)w * h);
    bool grey = true, clear = false;
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = bgra + (ptrdiff_t)y * stride;
        uint8_t *d = &px[(size_t)y * w * 3], *m = &a[(size_t)y * w];
        for (int x = 0; x < w; ++x, s += 4, d += 3) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; m[x] = alpha ? s[3] : 255; clear |= m[x] != 255; grey &= d[0] == d[1] && d[1] == d[2]; }
    }
    int n = 3;
    if (grey) { for (size_t i = 0; i < (size_t)w * h; ++i) px[i] = px[i * 3]; px.resize((size_t)w * h); n = 1; }
    Img im;
    im.w = w;
    im.h = h;
    std::string cs = n == 1 ? "/ColorSpace/DeviceGray" : "/ColorSpace/DeviceRGB";
    im.data = Pack(Predicted(px, w, h, n));
    im.dict = cs + "/BitsPerComponent 8/Filter/FlateDecode/DecodeParms<</Predictor 15/Colors " + std::to_string(n) + "/BitsPerComponent 8/Columns " + std::to_string(w) + ">>";
    if (clear) im.mask = Pack(Predicted(a, w, h, 1));
    if (im.data.size() > 100000) {  // a photo is much smaller as JPEG
        StartGdi();
        G::Bitmap b(w, h, w * 4, PixelFormat32bppRGB, nullptr);
        std::vector<uint8_t> flat((size_t)w * h * 4);
        for (int y = 0; y < h; ++y) memcpy(&flat[(size_t)y * w * 4], bgra + (ptrdiff_t)y * stride, (size_t)w * 4);
        G::Bitmap src(w, h, w * 4, PixelFormat32bppRGB, flat.data());
        IStream* st = nullptr;
        CLSID id;
        ULONG q = 88;
        G::EncoderParameters ep;
        ep.Count = 1;
        ep.Parameter[0].Guid = G::EncoderQuality;
        ep.Parameter[0].Type = G::EncoderParameterValueTypeLong;
        ep.Parameter[0].NumberOfValues = 1;
        ep.Parameter[0].Value = &q;
        if (Encoder(L"image/jpeg", id) && CreateStreamOnHGlobal(nullptr, TRUE, &st) == S_OK) {
            if (src.Save(st, &id, &ep) == G::Ok) {
                HGLOBAL g = nullptr;
                GetHGlobalFromStream(st, &g);
                STATSTG ss{};
                st->Stat(&ss, STATFLAG_NONAME);
                size_t z = (size_t)ss.cbSize.QuadPart;
                if (z && z * 3 < im.data.size()) if (void* v = GlobalLock(g)) { im.data.assign((char*)v, z); im.dict = "/ColorSpace/DeviceRGB/BitsPerComponent 8/Filter/DCTDecode"; GlobalUnlock(g); }
            }
            st->Release();
        }
    }
    return AddImage(std::move(im));
}
int Writer::Image(const std::string& d, double wpt, double hpt, const double* cut) {
    const uint8_t* p = (const uint8_t*)d.data();
    if (!cut && d.size() > 4 && p[0] == 0xFF && p[1] == 0xD8) {  // JPEG goes in as it is
        for (size_t i = 2; i + 9 < d.size();) {
            if (p[i] != 0xFF) { ++i; continue; }
            int m = p[i + 1];
            if (m == 0xFF) { ++i; continue; }
            if (m == 0xD8 || m == 1 || (m >= 0xD0 && m <= 0xD7)) { i += 2; continue; }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                int h = p[i + 5] << 8 | p[i + 6], w = p[i + 7] << 8 | p[i + 8], n = p[i + 9];
                if (w && h && p[i + 4] == 8 && (n == 1 || n == 3) && m <= 0xC2) {
                    Img im;
                    im.w = w;
                    im.h = h;
                    im.data = d;
                    im.dict = std::string(n == 1 ? "/ColorSpace/DeviceGray" : "/ColorSpace/DeviceRGB") + "/BitsPerComponent 8/Filter/DCTDecode";
                    return AddImage(std::move(im));
                }
                break;
            }
            i += 2 + (p[i + 2] << 8 | p[i + 3]);
        }
    }
    if (!cut && d.size() > 57 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8) && !p[28]) {  // a PNG without see-through parts too
        int w = (int)U32(d, 16), h = (int)U32(d, 20), bits = p[24], type = p[25];
        std::string pal, z;
        bool clear = type != 0 && type != 2 && type != 3;
        for (size_t i = 8; i + 12 <= d.size();) {
            size_t len = U32(d, i);
            if (len > d.size() - i - 12) { clear = true; break; }
            std::string t = d.substr(i + 4, 4);
            if (t == "PLTE") pal = d.substr(i + 8, len);
            else if (t == "tRNS") clear = true;
            else if (t == "IDAT") z.append(d, i + 8, len);
            else if (t == "IEND") break;
            i += len + 12;
        }
        if (!clear && w > 0 && h > 0 && !z.empty() && (type != 3 || !pal.empty())) {
            Img im;
            im.w = w;
            im.h = h;
            im.data = z;
            std::string cs = type == 0 ? "/DeviceGray" : "/DeviceRGB";
            if (type == 3) { cs = "[/Indexed/DeviceRGB " + std::to_string(pal.size() / 3 - 1) + "<"; for (unsigned char c : pal) { char b[4]; snprintf(b, sizeof b, "%02X", c); cs += b; } cs += ">]"; }
            im.dict = "/ColorSpace" + cs + "/BitsPerComponent " + std::to_string(bits) + "/Filter/FlateDecode/DecodeParms<</Predictor 15/Colors " + (type == 2 ? "3" : "1") + "/BitsPerComponent " + std::to_string(bits) + "/Columns " + std::to_string(w) + ">>";
            return AddImage(std::move(im));
        }
    }
    StartGdi();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, d.size() + 1);
    if (!g) return -1;
    if (void* v = GlobalLock(g)) { memcpy(v, d.data(), d.size()); GlobalUnlock(g); }
    IStream* st = nullptr;
    int made = -1;
    if (CreateStreamOnHGlobal(g, TRUE, &st) != S_OK) { GlobalFree(g); return -1; }
    {
        std::unique_ptr<G::Image> im(G::Image::FromStream(st));
        if (im && im->GetLastStatus() == G::Ok && im->GetWidth() && im->GetHeight()) {
            double w = im->GetWidth(), h = im->GetHeight();
            if (im->GetType() == G::ImageTypeMetafile) {  // a drawing: enough points for print
                if (wpt > 0 && hpt > 0) { w = wpt / 72 * 220; h = hpt / 72 * 220; }
                double k = std::max(w, h);
                if (k > 2400) { w *= 2400 / k; h *= 2400 / k; }
            } else if (w * h > 24e6) { double k = std::sqrt(24e6 / (w * h)); w *= k; h *= k; }
            double c[4] = {0, 0, 0, 0};
            if (cut) for (int i = 0; i < 4; ++i) c[i] = std::max(-1.0, std::min(0.95, cut[i]));
            if (c[0] + c[2] > 0.98 || c[1] + c[3] > 0.98) c[0] = c[1] = c[2] = c[3] = 0;
            const double fw = w, fh = h;
            w *= 1 - c[0] - c[2];
            h *= 1 - c[1] - c[3];
            int iw = std::max(1, (int)std::lround(w)), ih = std::max(1, (int)std::lround(h));
            G::Bitmap b(iw, ih, PixelFormat32bppARGB);
            { G::Graphics gr(&b); gr.Clear(G::Color(0, 255, 255, 255)); gr.SetInterpolationMode(G::InterpolationModeHighQualityBicubic); gr.SetSmoothingMode(G::SmoothingModeAntiAlias); gr.DrawImage(im.get(), G::RectF((G::REAL)(-c[0] * fw), (G::REAL)(-c[1] * fh), (G::REAL)fw, (G::REAL)fh)); }
            G::BitmapData bd;
            G::Rect r(0, 0, iw, ih);
            if (b.LockBits(&r, G::ImageLockModeRead, PixelFormat32bppARGB, &bd) == G::Ok) { made = Image((const uint8_t*)bd.Scan0, iw, ih, bd.Stride, true); b.UnlockBits(&bd); }
        }
    }
    st->Release();
    return made;
}

// ---------------------------------------------------------------- fonts in the file
int Writer::NewObj(const std::string& body) { objs_.push_back({body, false}); return (int)objs_.size(); }
int Writer::NewStream(const std::string& dict, const std::string& data, bool pack) {
    std::string z = pack ? Pack(data) : data;
    objs_.push_back({"<<" + dict + (pack ? "/Filter/FlateDecode" : "") + "/Length " + std::to_string(z.size()) + ">>stream\n" + z + "\nendstream", true});
    return (int)objs_.size();
}
static std::string FontFile(const std::vector<std::pair<std::string, std::string>>& tables, uint32_t version) {
    std::string out, body;
    int n = (int)tables.size(), k = 1, e = 0;
    while (k * 2 <= n) { k *= 2; ++e; }
    P32(out, version);
    P16(out, n);
    P16(out, k * 16);
    P16(out, e);
    P16(out, n * 16 - k * 16);
    for (auto& t : tables) {
        std::string d = t.second;
        while (d.size() % 4) d += '\0';
        uint32_t sum = 0;
        for (size_t i = 0; i < d.size(); i += 4) sum += U32(d, i);
        out += t.first;
        P32(out, sum);
        P32(out, (uint32_t)(12 + n * 16 + body.size()));
        P32(out, (uint32_t)t.second.size());
        body += d;
    }
    return out + body;
}
// Only the glyphs that were used, with new numbers. map: code -> new number
std::string Writer::TrueType(Font& f, std::string& map) {
    std::string glyf = Table(f, "glyf"), loca = Table(f, "loca"), head = Table(f, "head"), hhea = Table(f, "hhea"), hmtx = Table(f, "hmtx"), maxp = Table(f, "maxp");
    bool lng = U16(head, 50) != 0;
    uint32_t all = U16(maxp, 4), nh = std::max<uint32_t>(1, U16(hhea, 34));
    auto at = [&](uint32_t g) { return lng ? U32(loca, g * 4) : U16(loca, g * 2) * 2; };
    std::vector<uint32_t> old{0};
    std::map<uint32_t, uint32_t> now{{0, 0}};
    auto add = [&](uint32_t g) { if (g >= all) g = 0; auto it = now.find(g); if (it != now.end()) return it->second; now[g] = (uint32_t)old.size(); old.push_back(g); return (uint32_t)old.size() - 1; };
    map.assign(2, 0);
    if (f.whole) for (uint32_t g = 0; g < all; ++g) add(g);
    for (auto& c : f.list) P16(map, add(c.gid));
    std::string ng, nl, nm;
    for (size_t i = 0; i < old.size(); ++i) {  // parts of composed glyphs are added on the way
        P32(nl, (uint32_t)ng.size());
        uint32_t g = old[i], a = at(g), b = at(g + 1);
        P16(nm, U16(hmtx, std::min(g, nh - 1) * 4));
        P16(nm, g < nh ? U16(hmtx, g * 4 + 2) : U16(hmtx, nh * 4 + (g - nh) * 2));
        if (b <= a || b > glyf.size()) continue;
        std::string d = glyf.substr(a, b - a);
        if ((int16_t)U16(d, 0) < 0) {
            for (size_t q = 10; q + 4 <= d.size();) {
                uint32_t fl = U16(d, q);
                Set16(d, q + 2, add(U16(d, q + 2)));
                q += 4 + (fl & 1 ? 4 : 2) + (fl & 8 ? 2 : fl & 0x40 ? 4 : fl & 0x80 ? 8 : 0);
                if (!(fl & 0x20)) break;
            }
        }
        while (d.size() % 4) d += '\0';
        ng += d;
    }
    P32(nl, (uint32_t)ng.size());
    Set16(head, 50, 1);
    Set16(head, 8, 0);
    Set16(head, 10, 0);
    Set16(maxp, 4, (uint32_t)old.size());
    Set16(hhea, 34, (uint32_t)old.size());
    std::vector<std::pair<std::string, std::string>> t;
    for (const char* n : {"cvt ", "fpgm"}) { std::string x = Table(f, n); if (!x.empty()) t.push_back({n, x}); }
    t.push_back({"glyf", ng});
    t.push_back({"head", head});
    t.push_back({"hhea", hhea});
    t.push_back({"hmtx", nm});
    t.push_back({"loca", nl});
    t.push_back({"maxp", maxp});
    std::string prep = Table(f, "prep");
    if (!prep.empty()) t.push_back({"prep", prep});
    return FontFile(t, 0x00010000);
}
void Writer::WriteFont(Font& f) {
    std::string name;
    for (wchar_t c : f.face) if (c < 127 && iswalnum(c)) name += (char)c;
    if (name.empty()) name = "Font";
    if (f.bold || f.italic) name += std::string("-") + (f.bold ? "Bold" : "") + (f.italic ? "Italic" : "");
    size_t me = &f - &fonts_[0];
    std::string tag;
    for (int i = 0; i < 6; ++i) tag += (char)('A' + (me * 7 + i * 5 + (i ? me >> i : 0)) % 26);
    name = tag + "+" + name;
    std::string head = Table(f, "head"), map;
    double k = 1000.0 / f.em;
    int file;
    if (f.cff) {
        std::vector<std::pair<std::string, std::string>> t;
        for (const char* n : {"CFF ", "OS/2", "cmap", "head", "hhea", "hmtx", "maxp", "name", "post"}) { std::string x = Table(f, n); if (!x.empty()) t.push_back({n, x}); }
        file = NewStream("/Subtype/OpenType", FontFile(t, 0x4F54544F));
    } else { std::string d = TrueType(f, map); file = NewStream("/Length1 " + std::to_string(d.size()), d); }
    std::string box = "[";
    for (int i = 0; i < 4; ++i) box += Num(std::round((int16_t)U16(head, 36 + i * 2) * k)) + (i < 3 ? " " : "]");
    std::string desc = "<</Type/FontDescriptor/FontName/" + name + "/Flags 4/FontBBox" + box + "/ItalicAngle " + (f.italic ? "-12" : "0") + "/Ascent " + Num(std::round(f.up * 1000)) + "/Descent " + Num(-std::round(f.down * 1000)) +
                       "/CapHeight " + Num(std::round(f.up * 750)) + "/StemV " + (f.bold ? "140" : "80") + (f.cff ? "/FontFile3 " : "/FontFile2 ") + std::to_string(file) + " 0 R>>";
    int d = NewObj(desc);
    std::string w;
    std::vector<std::pair<int, double>> ws;
    for (size_t i = 0; i < f.list.size(); ++i) ws.push_back({f.cff ? f.list[i].gid : (int)i + 1, std::round(f.list[i].w)});
    std::sort(ws.begin(), ws.end());
    for (size_t i = 0; i < ws.size();) { size_t e = i; w += std::to_string(ws[i].first) + "["; for (; e < ws.size() && ws[e].first == ws[i].first + (int)(e - i); ++e) w += (e > i ? " " : "") + Num(ws[e].second); w += "]"; i = e; }
    std::string cid = "<</Type/Font/Subtype/" + std::string(f.cff ? "CIDFontType0" : "CIDFontType2") + "/BaseFont/" + name + "/CIDSystemInfo<</Registry(Adobe)/Ordering(Identity)/Supplement 0>>/FontDescriptor " + std::to_string(d) + " 0 R/DW 0/W[" + w + "]";
    if (!f.cff) cid += "/CIDToGIDMap " + std::to_string(NewStream("", map)) + " 0 R";
    int c = NewObj(cid + ">>");
    std::string u = "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo<</Registry(Adobe)/Ordering(UCS)/Supplement 0>>def\n/CMapName/Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000><FFFF>\nendcodespacerange\n";
    std::vector<std::pair<int, const std::wstring*>> um;
    for (size_t i = 0; i < f.list.size(); ++i) if (!f.list[i].text.empty()) um.push_back({f.cff ? f.list[i].gid : (int)i + 1, &f.list[i].text});
    std::sort(um.begin(), um.end());
    for (size_t i = 0; i < um.size(); i += 100) {
        size_t e = std::min(um.size(), i + 100);
        u += std::to_string(e - i) + " beginbfchar\n";
        for (size_t j = i; j < e; ++j) { u += "<" + Hex4((unsigned)um[j].first) + "><"; for (wchar_t ch : *um[j].second) u += Hex4(ch); u += ">\n"; }
        u += "endbfchar\n";
    }
    u += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    int tu = NewStream("", u);
    f.obj = NewObj("<</Type/Font/Subtype/Type0/BaseFont/" + name + "/Encoding/Identity-H/DescendantFonts[" + std::to_string(c) + " 0 R]/ToUnicode " + std::to_string(tu) + " 0 R>>");
}

// ---------------------------------------------------------------- the file
std::string Writer::Make() {
    objs_.clear();
    int catalog = NewObj(), pagesObj = NewObj(), rootElem = NewObj();
    auto ref = [](int n) { return std::to_string(n) + " 0 R"; };
    for (size_t i = 0; i < pages_.size(); ++i) End((int)i);
    for (size_t i = 0; i < fonts_.size(); ++i) if (!fonts_[i].list.empty()) WriteFont(fonts_[i]);
    std::vector<int> imageObj;
    for (auto& im : images_) {
        std::string dict = "/Type/XObject/Subtype/Image/Width " + std::to_string(im.w) + "/Height " + std::to_string(im.h) + im.dict;
        if (!im.mask.empty()) dict += "/SMask " + ref(NewStream("/Type/XObject/Subtype/Image/Width " + std::to_string(im.w) + "/Height " + std::to_string(im.h) + "/ColorSpace/DeviceGray/BitsPerComponent 8/Filter/FlateDecode/DecodeParms<</Predictor 15/Colors 1/BitsPerComponent 8/Columns " + std::to_string(im.w) + ">>", im.mask, false));
        imageObj.push_back(NewStream(dict, im.data, false));
    }
    std::vector<int> pageObj, elemObj;
    for (size_t i = 0; i < pages_.size(); ++i) pageObj.push_back(NewObj());
    // elements with nothing in them are left out
    std::vector<char> used(elems_.size());
    for (size_t i = elems_.size(); i-- > 0;) for (auto& k : elems_[i].kids) if (k.elem < 0 || used[k.elem]) used[i] = 1;
    // an empty cell of a table keeps its place
    for (size_t i = 0; i < elems_.size(); ++i) if (!used[i] && (elems_[i].type == "TD" || elems_[i].type == "TH")) { int p = (int)i; while (p >= 0 && !used[p]) { used[p] = 1; p = elems_[p].parent; } }
    used[0] = 1;
    for (size_t i = 0; i < elems_.size(); ++i) elemObj.push_back(used[i] ? NewObj() : 0);
    std::vector<int> annotObj;
    std::vector<std::vector<int>> onPage(pages_.size());
    int next = (int)pages_.size();
    std::string annotNums;
    auto dest = [&](int page, double y) { return "[" + ref(pageObj[page]) + "/XYZ 0 " + Num(pages_[page].h - y) + " 0]"; };
    for (auto& a : annots_) {
        std::string act;
        if (a.url[0] == L'#') {
            auto it = places_.find(a.url.substr(1));
            if (it != places_.end()) act = "/Dest" + dest(it->second.first, it->second.second);
        } else {
            std::string u;
            int n = WideCharToMultiByte(CP_UTF8, 0, a.url.data(), (int)a.url.size(), nullptr, 0, nullptr, nullptr);
            std::string b(n, 0);
            if (n) WideCharToMultiByte(CP_UTF8, 0, a.url.data(), (int)a.url.size(), &b[0], n, nullptr, nullptr);
            for (unsigned char c : b) { char h[8]; if (c == '(' || c == ')') { u += '\\'; u += (char)c; } else if (c <= 32 || c >= 127 || c == '\\') { snprintf(h, sizeof h, "%%%02X", c); u += h; } else u += (char)c; }
            act = "/A<</S/URI/URI(" + u + ")>>";
        }
        const Page& p = pages_[a.page];
        std::string s = "<</Type/Annot/Subtype/Link/Rect[" + Num(a.x) + " " + Num(p.h - a.y - a.h) + " " + Num(a.x + a.w) + " " + Num(p.h - a.y) + "]/Border[0 0 0]/F 4" + act + "/P " + ref(pageObj[a.page]);
        if (a.elem >= 0) { s += "/StructParent " + std::to_string(next); annotNums += std::to_string(next) + " " + ref(elemObj[a.elem]) + " "; ++next; std::wstring t = a.url[0] == L'#' ? L"" : a.url; if (!t.empty()) s += "/Contents" + PdfText(t); }
        annotObj.push_back(NewObj(s + ">>"));
        onPage[a.page].push_back(annotObj.back());
    }
    std::string nums, kids;
    for (size_t i = 0; i < pages_.size(); ++i) {
        Page& p = pages_[i];
        int c = NewStream("", p.content);
        std::string s = "<</Type/Page/Parent " + ref(pagesObj) + "/MediaBox[0 0 " + Num(p.w) + " " + Num(p.h) + "]/Contents " + ref(c) + "/Resources<<";
        if (!p.fonts.empty()) { s += "/Font<<"; for (auto& f : p.fonts) s += "/F" + std::to_string(f.first) + " " + ref(fonts_[f.first].obj); s += ">>"; }
        if (!p.images.empty()) { s += "/XObject<<"; for (auto& f : p.images) s += "/I" + std::to_string(f.first) + " " + ref(imageObj[f.first]); s += ">>"; }
        s += ">>/Tabs/S/StructParents " + std::to_string(i);
        if (!onPage[i].empty()) { s += "/Annots["; for (int a : onPage[i]) s += ref(a) + " "; s += "]"; }
        objs_[pageObj[i] - 1].body = s + ">>";
        kids += ref(pageObj[i]) + " ";
        std::string arr = "[";
        for (int e : p.owners) arr += ref(elemObj[e]) + " ";
        nums += std::to_string(i) + " " + ref(NewObj(arr + "]")) + " ";
    }
    objs_[pagesObj - 1].body = "<</Type/Pages/Count " + std::to_string(pages_.size()) + "/Kids[" + kids + "]>>";
    int parentTree = NewObj("<</Nums[" + nums + annotNums + "]>>");
    for (size_t i = 0; i < elems_.size(); ++i) {
        if (!used[i]) continue;
        const ElemInfo& e = elems_[i];
        int pg = -1;
        for (auto& k : e.kids) if (k.page >= 0) { pg = k.page; break; }
        std::string s = "<</Type/StructElem/S/" + e.type + "/P " + ref(i ? elemObj[e.parent] : rootElem);
        if (pg >= 0) s += "/Pg " + ref(pageObj[pg]);
        if (!e.alt.empty()) s += "/Alt" + PdfText(e.alt);
        if (!e.lang.empty()) s += "/Lang" + PdfText(e.lang);
        if (!e.attr.empty()) s += "/A<<" + e.attr + ">>";
        s += "/K[";
        for (auto& k : e.kids) {
            if (k.elem >= 0) { if (used[k.elem]) s += ref(elemObj[k.elem]) + " "; }
            else if (k.annot >= 0) s += "<</Type/OBJR/Obj " + ref(annotObj[k.annot]) + "/Pg " + ref(pageObj[annots_[k.annot].page]) + ">>";
            else if (k.page == pg) s += std::to_string(k.mcid) + " ";
            else s += "<</Type/MCR/Pg " + ref(pageObj[k.page]) + "/MCID " + std::to_string(k.mcid) + ">>";
        }
        objs_[elemObj[i] - 1].body = s + "]>>";
    }
    objs_[rootElem - 1].body = "<</Type/StructTreeRoot/K " + ref(elemObj[0]) + "/ParentTree " + ref(parentTree) + "/ParentTreeNextKey " + std::to_string(next) + ">>";
    // bookmarks
    int outlines = 0;
    if (!marks.empty()) {
        outlines = NewObj();
        struct Node { int obj, parent, first = 0, last = 0, prev = 0, next = 0, count = 0; };
        std::vector<Node> v;
        std::vector<int> open;  // the last one of each level
        Node top{outlines, -1};
        for (auto& m : marks) {
            while (!open.empty() && marks[open.back()].level >= m.level) open.pop_back();
            int parent = open.empty() ? -1 : open.back(), me = (int)v.size();
            v.push_back({NewObj(), parent});
            Node& p = parent < 0 ? top : v[parent];
            if (p.last) { for (int i = me - 1; i >= 0; --i) if (v[i].obj == p.last) { v[i].next = v[me].obj; break; } v[me].prev = p.last; } else p.first = v[me].obj;
            p.last = v[me].obj;
            ++p.count;
            open.push_back(me);
        }
        for (size_t i = 0; i < v.size(); ++i) {
            const Node& n = v[i];
            std::string s = "<</Title" + PdfText(marks[i].title) + "/Parent " + ref(n.parent < 0 ? outlines : v[n.parent].obj) + "/Dest" + dest(marks[i].page, marks[i].y);
            if (n.prev) s += "/Prev " + ref(n.prev);
            if (n.next) s += "/Next " + ref(n.next);
            if (n.first) s += "/First " + ref(n.first) + "/Last " + ref(n.last) + "/Count -" + std::to_string(n.count);
            objs_[n.obj - 1].body = s + ">>";
        }
        objs_[outlines - 1].body = "<</Type/Outlines/First " + ref(top.first) + "/Last " + ref(top.last) + "/Count " + std::to_string(top.count) + ">>";
    }
    objs_[catalog - 1].body = "<</Type/Catalog/Pages " + ref(pagesObj) + "/StructTreeRoot " + ref(rootElem) + "/MarkInfo<</Marked true>>/ViewerPreferences<</DisplayDocTitle true>>" +
                              (language.empty() ? "" : "/Lang" + PdfText(language)) + (outlines ? "/Outlines " + ref(outlines) + "/PageMode/UseOutlines" : "") + ">>";
    SYSTEMTIME t;
    GetSystemTime(&t);
    char when[40];
    snprintf(when, sizeof when, "(D:%04d%02d%02d%02d%02d%02dZ)", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    int info = NewObj("<</Title" + PdfText(title) + "/Producer(Accessible Office)/CreationDate" + when + ">>");

    // small objects are packed together
    std::string out = "%PDF-1.7\n%\xE2\xE3\xCF\xD3\n";
    size_t n = objs_.size();
    struct Where { int type; size_t a; int b; };
    std::vector<Where> where(n + 1, {0, 0, 0});
    std::vector<size_t> small;
    for (size_t i = 0; i < n; ++i) {
        if (!objs_[i].stream) { small.push_back(i + 1); continue; }
        where[i + 1] = {1, out.size(), 0};
        out += std::to_string(i + 1) + " 0 obj\n" + objs_[i].body + "\nendobj\n";
        objs_[i].body.clear();
    }
    for (size_t i = 0; i < small.size(); i += 200) {
        std::string idx, body;
        size_t e = std::min(small.size(), i + 200), num = where.size();
        for (size_t k = i; k < e; ++k) { idx += std::to_string(small[k]) + " " + std::to_string(body.size()) + " "; body += objs_[small[k] - 1].body + "\n"; where[small[k]] = {2, num, (int)(k - i)}; }
        std::string z = Pack(idx + body);
        where.push_back({1, out.size(), 0});
        out += std::to_string(num) + " 0 obj\n<</Type/ObjStm/N " + std::to_string(e - i) + "/First " + std::to_string(idx.size()) + "/Filter/FlateDecode/Length " + std::to_string(z.size()) + ">>stream\n" + z + "\nendstream\nendobj\n";
    }
    size_t start = out.size(), me = where.size();
    where.push_back({1, start, 0});
    std::string x;
    for (size_t i = 0; i < where.size(); ++i) { const Where& w = where[i]; x += (char)w.type; P32(x, (uint32_t)w.a); P16(x, i ? w.b : 0xFFFF); }
    std::string z = Pack(x), id;
    uint64_t h = std::hash<std::string>()(out);
    char hex[40];
    snprintf(hex, sizeof hex, "%016llX%016llX", (unsigned long long)h, (unsigned long long)(h * 0x9E3779B97F4A7C15ull));
    out += std::to_string(me) + " 0 obj\n<</Type/XRef/Size " + std::to_string(where.size()) + "/W[1 4 2]/Root " + ref(catalog) + "/Info " + ref(info) + "/ID[<" + hex + "><" + hex + ">]/Filter/FlateDecode/Length " + std::to_string(z.size()) + ">>stream\n" + z +
           "\nendstream\nendobj\nstartxref\n" + std::to_string(start) + "\n%%EOF\n";
    objs_.clear();
    return out;
}
bool Writer::Save(const std::wstring& path, std::wstring& err) {
    std::string d = Make();
    std::wstring tmp = path + L".awtmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { err = L"The file could not be written there."; return false; }
    bool ok = true;
    for (size_t at = 0; ok && at < d.size();) { DWORD w = 0, want = (DWORD)std::min<size_t>(d.size() - at, 1 << 24); ok = WriteFile(h, d.data() + at, want, &w, nullptr) && w == want; at += w; }
    ok = ok && FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); err = L"The file could not be written. The disk may be full."; return false; }
    for (int i = 0; i < 10; ++i) { if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true; Sleep(200); }
    DeleteFileW(tmp.c_str());
    err = L"The old file could not be replaced. It may be open in another program.";
    return false;
}

}  // namespace pdfw
