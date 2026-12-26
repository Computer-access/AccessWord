#include "pdffile.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace pdf {

static const Val kNull;
static const int kDeep = 60;                 // arrays in arrays
static const size_t kMost = 400u << 20;      // the most one stream may unpack to

int Val::Int(int def) const { return (!IsNum() && t != T_REF) || std::fabs(n) > 2e9 ? def : (int)n; }

static bool IsSpace(unsigned char c) { return c == 32 || c == 10 || c == 13 || c == 9 || c == 12 || c == 0; }
static bool IsDelim(unsigned char c) { return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{' || c == '}' || c == '/' || c == '%'; }
static int HexOf(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

void AddCp(std::wstring& s, uint32_t cp) {
    if (cp == 0 || cp > 0x10FFFF) return;
    if (sizeof(wchar_t) == 2 && cp > 0xFFFF) {
        s += (wchar_t)(0xD800 + ((cp - 0x10000) >> 10));
        s += (wchar_t)(0xDC00 + ((cp - 0x10000) & 0x3FF));
    } else s += (wchar_t)cp;
}
std::wstring Utf16Be(const std::string& s, size_t from) {
    std::wstring o;
    for (size_t i = from; i + 1 < s.size(); i += 2) {
        uint32_t c = (uint8_t)s[i] << 8 | (uint8_t)s[i + 1];
        if (c >= 0xD800 && c < 0xDC00 && i + 3 < s.size()) {
            uint32_t d = (uint8_t)s[i + 2] << 8 | (uint8_t)s[i + 3];
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); i += 2; }
        }
        AddCp(o, c);
    }
    return o;
}

// ---------------------------------------------------------------- words of the file
void Lexer::Space() {
    while (i < n_) {
        unsigned char c = (unsigned char)p_[i];
        if (IsSpace(c)) ++i;
        else if (c == '%') { while (i < n_ && p_[i] != '\n' && p_[i] != '\r') ++i; }
        else break;
    }
}
Val Lexer::Number() {
    Val v;
    size_t b = i;
    bool neg = false, real = false;
    while (i < n_ && (p_[i] == '+' || p_[i] == '-')) { if (p_[i] == '-') neg = true; ++i; }
    double x = 0, f = 1;
    size_t digits = 0;
    while (i < n_) {
        char c = p_[i];
        if (c >= '0' && c <= '9') { ++digits; if (real) { f /= 10; x += (c - '0') * f; } else x = x * 10 + (c - '0'); }
        else if (c == '.' && !real) real = true;
        else if (c == '-') { while (i < n_ && !IsSpace((unsigned char)p_[i]) && !IsDelim((unsigned char)p_[i])) ++i; break; }  // 12-34: some programs write so
        else break;
        ++i;
    }
    if (!digits && !real) { v.t = T_WORD; if (i == b) ++i; v.s.assign(p_ + b, i - b); return v; }
    v.t = real ? T_REAL : T_INT;
    v.n = neg ? -x : x;
    return v;
}
void Lexer::String(Val& v) {
    int depth = 1;
    ++i;
    while (i < n_) {
        char c = p_[i++];
        if (c == '(') { ++depth; v.s += c; }
        else if (c == ')') { if (--depth == 0) return; v.s += c; }
        else if (c == '\\' && i < n_) {
            c = p_[i++];
            switch (c) {
            case 'n': v.s += '\n'; break;
            case 'r': v.s += '\r'; break;
            case 't': v.s += '\t'; break;
            case 'b': v.s += '\b'; break;
            case 'f': v.s += '\f'; break;
            case '\r': if (i < n_ && p_[i] == '\n') ++i; break;
            case '\n': break;
            default:
                if (c >= '0' && c <= '7') {
                    int o = c - '0';
                    for (int k = 0; k < 2 && i < n_ && p_[i] >= '0' && p_[i] <= '7'; ++k) o = o * 8 + (p_[i++] - '0');
                    v.s += (char)o;
                } else v.s += c;
            }
        } else if (c == '\r') { if (i < n_ && p_[i] == '\n') ++i; v.s += '\n'; }
        else v.s += c;
    }
}
void Lexer::Hex(Val& v) {
    ++i;
    int hi = -1;
    while (i < n_) {
        char c = p_[i++];
        if (c == '>') break;
        int h = HexOf(c);
        if (h < 0) continue;
        if (hi < 0) hi = h; else { v.s += (char)(hi << 4 | h); hi = -1; }
    }
    if (hi >= 0) v.s += (char)(hi << 4);
}
void Lexer::Name(std::string& s) {
    ++i;
    while (i < n_ && !IsSpace((unsigned char)p_[i]) && !IsDelim((unsigned char)p_[i])) {
        if (p_[i] == '#' && i + 2 < n_ && HexOf(p_[i + 1]) >= 0 && HexOf(p_[i + 2]) >= 0) { s += (char)(HexOf(p_[i + 1]) << 4 | HexOf(p_[i + 2])); i += 3; }
        else s += p_[i++];
    }
}
Val Lexer::Next(int depth) {
    Val v;
    Space();
    if (i >= n_) { v.t = T_END; return v; }
    char c = p_[i];
    if (c == '/') { v.t = T_NAME; Name(v.s); return v; }
    if (c == '(') { v.t = T_STR; String(v); return v; }
    if (c == '<' && i + 1 < n_ && p_[i + 1] == '<') {
        i += 2;
        v.t = T_DICT;
        v.d = std::make_shared<Dict>();
        if (depth > kDeep) { v.t = T_END; return v; }
        for (;;) {
            Space();
            if (i >= n_) break;
            if (p_[i] == '>') { i += i + 1 < n_ && p_[i + 1] == '>' ? 2 : 1; break; }
            size_t was = i;
            Val k = Next(depth + 1);
            if (k.t == T_WORD && (k.s == "endobj" || k.s == "stream" || k.s == "endstream")) { i = was; break; }  // a dictionary without its end
            if (k.t != T_NAME) { if (k.t == T_END) break; continue; }
            Space();
            if (i < n_ && p_[i] == '>') break;
            was = i;
            Val x = Next(depth + 1);
            if (x.t == T_WORD) { if (x.s == "endobj" || x.s == "stream") { i = was; break; } continue; }
            if (x.t == T_END) break;
            (*v.d)[k.s] = std::move(x);
        }
        return v;
    }
    if (c == '<') { v.t = T_STR; Hex(v); return v; }
    if (c == '[') {
        ++i;
        v.t = T_ARRAY;
        v.a = std::make_shared<Array>();
        if (depth > kDeep) { v.t = T_END; return v; }
        for (;;) {
            Space();
            if (i >= n_) break;
            if (p_[i] == ']') { ++i; break; }
            size_t was = i;
            Val x = Next(depth + 1);
            if (x.t == T_WORD && (x.s == "endobj" || x.s == "endstream")) { i = was; break; }
            if (x.t == T_END) break;
            if (x.t != T_WORD || x.s == "]") v.a->push_back(std::move(x));
        }
        return v;
    }
    if ((c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') {
        v = Number();
        if (refs && v.t == T_INT && v.n >= 0) {  // 12 0 R
            size_t j = i;
            while (j < n_ && IsSpace((unsigned char)p_[j])) ++j;
            size_t g = j;
            int gen = 0;
            while (j < n_ && p_[j] >= '0' && p_[j] <= '9' && j - g < 6) gen = gen * 10 + (p_[j++] - '0');
            if (j > g && j < n_ && IsSpace((unsigned char)p_[j])) {
                while (j < n_ && IsSpace((unsigned char)p_[j])) ++j;
                if (j < n_ && p_[j] == 'R' && (j + 1 >= n_ || IsSpace((unsigned char)p_[j + 1]) || IsDelim((unsigned char)p_[j + 1]))) { v.t = T_REF; v.gen = gen; i = j + 1; }
            }
        }
        return v;
    }
    if (c == ')' || c == '>' || c == ']' || c == '{' || c == '}') { ++i; v.t = T_WORD; v.s = c; return v; }
    size_t b = i;
    while (i < n_ && !IsSpace((unsigned char)p_[i]) && !IsDelim((unsigned char)p_[i])) ++i;
    v.s.assign(p_ + b, i - b);
    if (v.s == "true" || v.s == "false") { v.t = T_BOOL; v.n = v.s == "true"; v.s.clear(); }
    else if (v.s == "null") { v.t = T_NULL; v.s.clear(); }
    else v.t = T_WORD;
    return v;
}

// ---------------------------------------------------------------- packing
namespace {
struct Bits {
    const uint8_t *p, *e;
    uint64_t buf = 0;
    int cnt = 0;
    size_t over = 0;
    void Fill() { while (cnt <= 56) { uint64_t b = 0; if (p < e) b = *p++; else ++over; buf |= b << cnt; cnt += 8; } }
    uint32_t Get(int n) { if (!n) return 0; if (cnt < n) Fill(); uint32_t v = (uint32_t)(buf & ((1ull << n) - 1)); buf >>= n; cnt -= n; return v; }
    bool Out() const { return over > 8; }
};
struct Huff {
    uint16_t fast[1024], count[16], sym[320];
    void Build(const uint8_t* len, int n) {
        memset(count, 0, sizeof count);
        memset(fast, 0, sizeof fast);
        memset(sym, 0, sizeof sym);
        for (int k = 0; k < n; ++k) ++count[len[k]];
        count[0] = 0;
        uint16_t off[17] = {0};
        for (int l = 1; l < 16; ++l) off[l + 1] = (uint16_t)(off[l] + count[l]);
        for (int k = 0; k < n; ++k) if (len[k]) sym[off[len[k]]++] = (uint16_t)k;
        int code = 0, at = 0;
        for (int l = 1; l <= 10; ++l, code <<= 1) for (int k = 0; k < count[l]; ++k, ++at, ++code) {
            int r = 0;
            for (int b = 0; b < l; ++b) if (code & (1 << b)) r |= 1 << (l - 1 - b);
            for (; r < 1024; r += 1 << l) fast[r] = (uint16_t)(l << 9 | sym[at]);
        }
    }
    int Read(Bits& b) const {
        if (b.cnt < 16) b.Fill();
        uint16_t e = fast[b.buf & 1023];
        if (e) { b.buf >>= e >> 9; b.cnt -= e >> 9; return e & 511; }
        int code = 0, first = 0, at = 0;
        for (int l = 1; l < 16; ++l) {
            code |= (int)b.Get(1);
            int c = count[l];
            if (code - c < first) return sym[at + (code - first)];
            at += c;
            first = (first + c) << 1;
            code <<= 1;
        }
        return -1;
    }
};
}  // namespace

bool InflateSome(const char* src, size_t n, std::string& out, size_t limit) {
    static const uint16_t lb[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t lx[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t db[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static const uint8_t dx[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    const uint8_t* p = (const uint8_t*)src;
    out.clear();
    if (n >= 2 && (p[0] & 15) == 8 && (p[0] * 256 + p[1]) % 31 == 0) { p += 2; n -= 2; }
    else if (n >= 2 && (p[0] & 15) == 8) { p += 2; n -= 2; }  // a wrong check sum of the head
    Bits b{p, p + n};
    auto H = std::make_unique<Huff[]>(3);
    Huff &lit = H[0], &dist = H[1], &cl = H[2];
    out.reserve(std::min(limit, n * 4));
    for (bool last = false; !last;) {
        last = b.Get(1);
        int type = (int)b.Get(2);
        if (b.Out() || type == 3) return false;
        if (type == 0) {
            b.Get(b.cnt & 7);
            uint32_t len = b.Get(16);
            if ((len ^ 0xFFFF) != b.Get(16)) return false;
            while (len--) { if (b.Out() || out.size() >= limit) return false; out += (char)b.Get(8); }
            continue;
        }
        uint8_t ln[330] = {0};
        if (type == 1) {
            for (int k = 0; k < 288; ++k) ln[k] = k < 144 ? 8 : k < 256 ? 9 : k < 280 ? 7 : 8;
            lit.Build(ln, 288);
            for (int k = 0; k < 30; ++k) ln[k] = 5;
            dist.Build(ln, 30);
        } else {
            static const uint8_t ord[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            int hl = (int)b.Get(5) + 257, hd = (int)b.Get(5) + 1, hc = (int)b.Get(4) + 4;
            uint8_t c[19] = {0};
            for (int k = 0; k < hc; ++k) c[ord[k]] = (uint8_t)b.Get(3);
            cl.Build(c, 19);
            for (int k = 0; k < hl + hd;) {
                int s = cl.Read(b), rep = 1, v = s;
                if (s < 0 || b.Out()) return false;
                if (s == 16) { if (!k) return false; v = ln[k - 1]; rep = 3 + (int)b.Get(2); }
                else if (s == 17) { v = 0; rep = 3 + (int)b.Get(3); }
                else if (s == 18) { v = 0; rep = 11 + (int)b.Get(7); }
                if (k + rep > hl + hd) return false;
                while (rep--) ln[k++] = (uint8_t)v;
            }
            lit.Build(ln, hl);
            dist.Build(ln + hl, hd);
        }
        for (;;) {
            int s = lit.Read(b);
            if (s < 0 || b.Out() || out.size() >= limit) return false;
            if (s < 256) { out += (char)s; continue; }
            if (s == 256) break;
            if ((s -= 257) >= 29) return false;
            size_t len = lb[s] + b.Get(lx[s]);
            int d = dist.Read(b);
            if (d < 0 || d >= 30) return false;
            size_t back = db[d] + b.Get(dx[d]);
            if (back > out.size()) return false;
            for (size_t from = out.size() - back; len--; ++from) out += out[from];
        }
    }
    return true;
}

static std::string Lzw(const std::string& in, bool early) {
    std::string out;
    struct E { int prev; char c; int len; };
    std::vector<E> t(4097);
    int next = 258, bits = 9, prev = -1;
    uint32_t buf = 0;
    int cnt = 0;
    std::string word;
    auto get = [&](int code) { word.clear(); for (int k = code; k >= 0 && word.size() < 5000; k = k < 256 ? -1 : t[k].prev) word += k < 256 ? (char)k : t[k].c; std::reverse(word.begin(), word.end()); };
    for (unsigned char ch : in) {
        buf = buf << 8 | ch;
        cnt += 8;
        while (cnt >= bits) {
            int code = (int)(buf >> (cnt - bits)) & ((1 << bits) - 1);
            cnt -= bits;
            if (code == 257) return out;
            if (code == 256) { next = 258; bits = 9; prev = -1; continue; }
            if (prev < 0) { if (code > 255) return out; out += (char)code; prev = code; continue; }
            if (code < next) get(code);
            else if (code == next) { get(prev); word += word.empty() ? 0 : word[0]; }
            else return out;
            if (word.empty() || out.size() > kMost) return out;
            out += word;
            if (next < 4096) { t[next].prev = prev; t[next].c = word[0]; ++next; }
            int lim = next + (early ? 1 : 0);
            bits = lim >= 2048 ? 12 : lim >= 1024 ? 11 : lim >= 512 ? 10 : 9;
            prev = code;
        }
    }
    return out;
}
static std::string A85(const std::string& in) {
    std::string out;
    uint32_t v = 0;
    int k = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        unsigned char c = (unsigned char)in[i];
        if (IsSpace(c)) continue;
        if (c == '~') break;
        if (c == 'z' && k == 0) { out.append(4, '\0'); continue; }
        if (c < '!' || c > 'u') continue;
        v = v * 85 + (c - '!');
        if (++k == 5) { for (int j = 3; j >= 0; --j) out += (char)(v >> (8 * j)); v = 0; k = 0; }
    }
    if (k > 1) { for (int j = k; j < 5; ++j) v = v * 85 + 84; for (int j = 0; j < k - 1; ++j) out += (char)(v >> (24 - 8 * j)); }
    return out;
}
static std::string RunLength(const std::string& in) {
    std::string out;
    for (size_t i = 0; i < in.size();) {
        int c = (unsigned char)in[i++];
        if (c == 128) break;
        if (c < 128) { size_t n = std::min<size_t>(c + 1, in.size() - i); out.append(in, i, n); i += n; }
        else if (i < in.size()) out.append(257 - c, in[i++]);
        if (out.size() > kMost) break;
    }
    return out;
}
static std::string Unpredict(std::string in, int pred, int colors, int bpc, int columns) {
    if (pred < 2 || colors < 1 || colors > 64 || bpc < 1 || bpc > 32 || columns < 1 || columns > (1 << 26)) return in;
    size_t bpp = std::max(1, colors * bpc / 8), row = ((size_t)colors * bpc * columns + 7) / 8;
    if (pred == 2) {
        if (bpc == 8) for (size_t r = 0; r + row <= in.size(); r += row) for (size_t k = bpp; k < row; ++k) in[r + k] = (char)(in[r + k] + in[r + k - bpp]);
        return in;
    }
    std::string out, last(row, '\0'), cur;
    out.reserve(in.size());
    for (size_t r = 0; r < in.size(); r += row + 1) {
        int f = in[r];
        cur = in.substr(r + 1, row);
        cur.resize(row, '\0');
        for (size_t k = 0; k < row; ++k) {
            int a = k >= bpp ? (uint8_t)cur[k - bpp] : 0, b = (uint8_t)last[k], c = k >= bpp ? (uint8_t)last[k - bpp] : 0, add = 0;
            if (f == 1) add = a;
            else if (f == 2) add = b;
            else if (f == 3) add = (a + b) / 2;
            else if (f == 4) { int p = a + b - c, pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c); add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c; }
            cur[k] = (char)(cur[k] + add);
        }
        out += cur;
        last.swap(cur);
    }
    return out;
}

// ---------------------------------------------------------------- encryption
static uint32_t Rol(uint32_t x, int n) { return x << n | x >> (32 - n); }
std::string Md5(const std::string& in) {
    static const int s[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
                              4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476};
    std::string m = in + '\x80';
    while (m.size() % 64 != 56) m += '\0';
    uint64_t bits = (uint64_t)in.size() * 8;
    for (int i = 0; i < 8; ++i) m += (char)(bits >> (8 * i));
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 16; ++i) w[i] = (uint8_t)m[o + i * 4] | (uint8_t)m[o + i * 4 + 1] << 8 | (uint8_t)m[o + i * 4 + 2] << 16 | (uint32_t)(uint8_t)m[o + i * 4 + 3] << 24;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            uint32_t t = d;
            d = c;
            c = b;
            b += Rol(a + f + (uint32_t)(std::fabs(std::sin((double)i + 1)) * 4294967296.0) + w[g], s[i]);
            a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    }
    std::string r;
    for (uint32_t x : h) for (int i = 0; i < 4; ++i) r += (char)(x >> (8 * i));
    return r;
}
static std::string Rc4(const std::string& key, std::string v) {
    if (key.empty()) return v;
    uint8_t s[256];
    for (int i = 0; i < 256; ++i) s[i] = (uint8_t)i;
    for (int i = 0, j = 0; i < 256; ++i) { j = (j + s[i] + (uint8_t)key[i % key.size()]) & 255; std::swap(s[i], s[j]); }
    int i = 0, j = 0;
    for (char& c : v) { i = (i + 1) & 255; j = (j + s[i]) & 255; std::swap(s[i], s[j]); c = (char)(c ^ s[(s[i] + s[j]) & 255]); }
    return v;
}
namespace {
struct Aes {
    uint8_t rk[240];
    int rounds = 0;
    static uint8_t S[256], I[256];
    static uint8_t X(uint8_t a) { return (uint8_t)(a << 1 ^ (a & 128 ? 0x1b : 0)); }
    static uint8_t Mul(uint8_t a, int b) { uint8_t r = 0; for (; b; b >>= 1, a = X(a)) if (b & 1) r ^= a; return r; }
    static void Tables() {
        static bool done = [] {
            uint8_t p = 1, q = 1;
            do {
                p = (uint8_t)(p ^ X(p));
                q ^= (uint8_t)(q << 1); q ^= (uint8_t)(q << 2); q ^= (uint8_t)(q << 4);
                if (q & 128) q ^= 9;
                auto rot = [&](int n) { return (uint8_t)(q << n | q >> (8 - n)); };
                S[p] = (uint8_t)(q ^ rot(1) ^ rot(2) ^ rot(3) ^ rot(4) ^ 0x63);
            } while (p != 1);
            S[0] = 0x63;
            for (int i = 0; i < 256; ++i) I[S[i]] = (uint8_t)i;
            return true;
        }();
        (void)done;
    }
    explicit Aes(const std::string& key) {
        Tables();
        int nk = (int)key.size() / 4;
        rounds = nk + 6;
        memcpy(rk, key.data(), key.size());
        uint8_t rc = 1;
        for (int i = nk; i < 4 * (rounds + 1); ++i) {
            uint8_t t[4];
            memcpy(t, rk + 4 * (i - 1), 4);
            if (i % nk == 0) { uint8_t x = t[0]; t[0] = (uint8_t)(S[t[1]] ^ rc); t[1] = S[t[2]]; t[2] = S[t[3]]; t[3] = S[x]; rc = X(rc); }
            else if (nk > 6 && i % nk == 4) for (auto& x : t) x = S[x];
            for (int k = 0; k < 4; ++k) rk[4 * i + k] = rk[4 * (i - nk) + k] ^ t[k];
        }
    }
    void Add(uint8_t* b, int r) const { for (int i = 0; i < 16; ++i) b[i] ^= rk[16 * r + i]; }
    void Decrypt(uint8_t* b) const {
        Add(b, rounds);
        for (int r = rounds - 1; r >= 0; --r) {
            uint8_t t[16];
            for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) t[4 * ((c + k) & 3) + k] = I[b[4 * c + k]];
            memcpy(b, t, 16);
            Add(b, r);
            if (!r) break;
            for (int c = 0; c < 4; ++c) {
                uint8_t* q = b + 4 * c;
                uint8_t a[4] = {q[0], q[1], q[2], q[3]};
                for (int k = 0; k < 4; ++k) q[k] = (uint8_t)(Mul(a[k], 14) ^ Mul(a[(k + 1) & 3], 11) ^ Mul(a[(k + 2) & 3], 13) ^ Mul(a[(k + 3) & 3], 9));
            }
        }
    }
    void Encrypt(uint8_t* b) const {
        Add(b, 0);
        for (int r = 1; r <= rounds; ++r) {
            uint8_t t[16];
            for (int c = 0; c < 4; ++c) for (int k = 0; k < 4; ++k) t[4 * c + k] = S[b[4 * ((c + k) & 3) + k]];
            memcpy(b, t, 16);
            if (r < rounds) for (int c = 0; c < 4; ++c) {
                uint8_t* q = b + 4 * c;
                uint8_t a[4] = {q[0], q[1], q[2], q[3]}, all = (uint8_t)(a[0] ^ a[1] ^ a[2] ^ a[3]);
                for (int k = 0; k < 4; ++k) q[k] = (uint8_t)(a[k] ^ all ^ X((uint8_t)(a[k] ^ a[(k + 1) & 3])));
            }
            Add(b, r);
        }
    }
};
uint8_t Aes::S[256], Aes::I[256];
}  // namespace
static std::string AesCbc(const std::string& key, const std::string& iv, const std::string& in, size_t from = 0) {
    Aes a(key);
    std::string out;
    uint8_t last[16], cur[16], b[16];
    memcpy(last, iv.data(), 16);
    for (size_t i = from; i + 16 <= in.size(); i += 16) {
        memcpy(cur, in.data() + i, 16);
        memcpy(b, cur, 16);
        a.Decrypt(b);
        for (int k = 0; k < 16; ++k) b[k] ^= last[k];
        out.append((char*)b, 16);
        memcpy(last, cur, 16);
    }
    return out;
}
static std::string AesCbcEncrypt(const std::string& key, const std::string& iv, const std::string& in) {
    Aes a(key);
    std::string out;
    uint8_t b[16];
    memcpy(b, iv.data(), 16);
    for (size_t i = 0; i + 16 <= in.size(); i += 16) {
        for (int k = 0; k < 16; ++k) b[k] ^= (uint8_t)in[i + k];
        a.Encrypt(b);
        out.append((char*)b, 16);
    }
    return out;
}
// SHA-256 with 32-bit words, SHA-384 and SHA-512 with 64-bit words. The constants are the first bits of the cube roots of the primes.
template <class W> static std::string Sha(const std::string& in, const W* start, int rounds, int outBytes) {
    static const uint64_t K[80] = {
        0x428a2f98d728ae22, 0x7137449123ef65cd, 0xb5c0fbcfec4d3b2f, 0xe9b5dba58189dbbc, 0x3956c25bf348b538, 0x59f111f1b605d019, 0x923f82a4af194f9b, 0xab1c5ed5da6d8118,
        0xd807aa98a3030242, 0x12835b0145706fbe, 0x243185be4ee4b28c, 0x550c7dc3d5ffb4e2, 0x72be5d74f27b896f, 0x80deb1fe3b1696b1, 0x9bdc06a725c71235, 0xc19bf174cf692694,
        0xe49b69c19ef14ad2, 0xefbe4786384f25e3, 0x0fc19dc68b8cd5b5, 0x240ca1cc77ac9c65, 0x2de92c6f592b0275, 0x4a7484aa6ea6e483, 0x5cb0a9dcbd41fbd4, 0x76f988da831153b5,
        0x983e5152ee66dfab, 0xa831c66d2db43210, 0xb00327c898fb213f, 0xbf597fc7beef0ee4, 0xc6e00bf33da88fc2, 0xd5a79147930aa725, 0x06ca6351e003826f, 0x142929670a0e6e70,
        0x27b70a8546d22ffc, 0x2e1b21385c26c926, 0x4d2c6dfc5ac42aed, 0x53380d139d95b3df, 0x650a73548baf63de, 0x766a0abb3c77b2a8, 0x81c2c92e47edaee6, 0x92722c851482353b,
        0xa2bfe8a14cf10364, 0xa81a664bbc423001, 0xc24b8b70d0f89791, 0xc76c51a30654be30, 0xd192e819d6ef5218, 0xd69906245565a910, 0xf40e35855771202a, 0x106aa07032bbd1b8,
        0x19a4c116b8d2d0c8, 0x1e376c085141ab53, 0x2748774cdf8eeb99, 0x34b0bcb5e19b48a8, 0x391c0cb3c5c95a63, 0x4ed8aa4ae3418acb, 0x5b9cca4f7763e373, 0x682e6ff3d6b2b8a3,
        0x748f82ee5defb2fc, 0x78a5636f43172f60, 0x84c87814a1f0ab72, 0x8cc702081a6439ec, 0x90befffa23631e28, 0xa4506cebde82bde9, 0xbef9a3f7b2c67915, 0xc67178f2e372532b,
        0xca273eceea26619c, 0xd186b8c721c0c207, 0xeada7dd6cde0eb1e, 0xf57d4f7fee6ed178, 0x06f067aa72176fba, 0x0a637dc5a2c898a6, 0x113f9804bef90dae, 0x1b710b35131c471b,
        0x28db77f523047d84, 0x32caab7b40c72493, 0x3c9ebe0a15c9bebc, 0x431d67c49c100d4c, 0x4cc5d4becb3e42b6, 0x597f299cfc657e2a, 0x5fcb6fab3ad6faec, 0x6c44198c4a475817};
    const int bits = sizeof(W) * 8, block = (int)sizeof(W) * 16;
    const bool big = bits == 64;
    auto ror = [&](W x, int n) { return (W)(x >> n | x << (bits - n)); };
    W h[8];
    for (int i = 0; i < 8; ++i) h[i] = start[i];
    std::string m = in + '\x80';
    while ((int)(m.size() % block) != block - (int)sizeof(W) * 2) m += '\0';
    m.append(big ? 8 : 0, '\0');
    uint64_t len = (uint64_t)in.size() * 8;
    for (int i = 7; i >= 0; --i) m += (char)(len >> (8 * i));
    for (size_t o = 0; o < m.size(); o += block) {
        W w[80];
        for (int i = 0; i < 16; ++i) { w[i] = 0; for (size_t k = 0; k < sizeof(W); ++k) w[i] = (W)(w[i] << 8 | (uint8_t)m[o + i * sizeof(W) + k]); }
        for (int i = 16; i < rounds; ++i) {
            W a = w[i - 15], b = w[i - 2];
            W s0 = big ? ror(a, 1) ^ ror(a, 8) ^ a >> 7 : ror(a, 7) ^ ror(a, 18) ^ a >> 3, s1 = big ? ror(b, 19) ^ ror(b, 61) ^ b >> 6 : ror(b, 17) ^ ror(b, 19) ^ b >> 10;
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        W v[8];
        memcpy(v, h, sizeof v);
        for (int i = 0; i < rounds; ++i) {
            W e = v[4], a = v[0];
            W s1 = big ? ror(e, 14) ^ ror(e, 18) ^ ror(e, 41) : ror(e, 6) ^ ror(e, 11) ^ ror(e, 25), s0 = big ? ror(a, 28) ^ ror(a, 34) ^ ror(a, 39) : ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
            W t1 = v[7] + s1 + ((e & v[5]) ^ (~e & v[6])) + (W)(big ? K[i] : K[i] >> 32) + w[i], t2 = s0 + ((a & v[1]) ^ (a & v[2]) ^ (v[1] & v[2]));
            for (int k = 7; k > 0; --k) v[k] = v[k - 1];
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    }
    std::string r;
    for (W x : h) for (int i = (int)sizeof(W) - 1; i >= 0; --i) r += (char)(x >> (8 * i));
    r.resize(outBytes);
    return r;
}
static std::string Sha256(const std::string& s) {
    static const uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    return Sha<uint32_t>(s, h, 64, 32);
}
static std::string Sha384(const std::string& s) {
    static const uint64_t h[8] = {0xcbbb9d5dc1059ed8, 0x629a292a367cd507, 0x9159015a3070dd17, 0x152fecd8f70e5939, 0x67332667ffc00b31, 0x8eb44a8768581511, 0xdb0c2e0d64f98fa7, 0x47b5481dbefa4fa4};
    return Sha<uint64_t>(s, h, 80, 48);
}
static std::string Sha512(const std::string& s) {
    static const uint64_t h[8] = {0x6a09e667f3bcc908, 0xbb67ae8584caa73b, 0x3c6ef372fe94f82b, 0xa54ff53a5f1d36f1, 0x510e527fade682d1, 0x9b05688c2b3e6c1f, 0x1f83d9abfb41bd6b, 0x5be0cd19137e2179};
    return Sha<uint64_t>(s, h, 80, 64);
}
// The hash of revision 6
static std::string Hash6(const std::string& pw, const std::string& salt, const std::string& u) {
    std::string k = Sha256(pw + salt + u);
    for (int i = 0;; ++i) {
        std::string one = pw + k + u, k1;
        for (int j = 0; j < 64; ++j) k1 += one;
        std::string e = AesCbcEncrypt(k.substr(0, 16), k.substr(16, 16), k1);
        int mod = 0;
        for (int j = 0; j < 16; ++j) mod += (uint8_t)e[j];
        k = mod % 3 == 0 ? Sha256(e) : mod % 3 == 1 ? Sha384(e) : Sha512(e);
        if (i >= 63 && (uint8_t)e.back() <= i - 31) break;
    }
    return k.substr(0, 32);
}

const uint16_t kPdfDoc[65] = {
    0x02D8, 0x02C7, 0x02C6, 0x02D9, 0x02DD, 0x02DB, 0x02DA, 0x02DC,  // 0x18
    0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x0192, 0x2044, 0x2039, 0x203A, 0x2212, 0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02,
    0x0141, 0x0152, 0x0160, 0x0178, 0x017D, 0x0131, 0x0142, 0x0153, 0x0161, 0x017E, 0, 0x20AC};  // 0x80 to 0xA0

std::wstring File::Text(const Val& v0) {
    const Val& v = R(v0);
    std::wstring o;
    if (v.t != T_STR) return o;
    const std::string& s = v.s;
    if (s.size() >= 2 && (uint8_t)s[0] == 0xFE && (uint8_t)s[1] == 0xFF) o = Utf16Be(s, 2);
    else if (s.size() >= 2 && (uint8_t)s[0] == 0xFF && (uint8_t)s[1] == 0xFE) { std::string t = s; for (size_t i = 0; i + 1 < t.size(); i += 2) std::swap(t[i], t[i + 1]); o = Utf16Be(t, 2); }
    else if (s.size() >= 3 && (uint8_t)s[0] == 0xEF && (uint8_t)s[1] == 0xBB && (uint8_t)s[2] == 0xBF) {
        for (size_t i = 3; i < s.size();) {
            uint32_t c = (uint8_t)s[i++];
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            if (more) c &= 0x3F >> more;
            while (more-- && i < s.size()) c = c << 6 | (s[i++] & 0x3F);
            AddCp(o, c);
        }
    } else for (unsigned char c : s) AddCp(o, c >= 0x18 && c < 0x20 ? kPdfDoc[c - 0x18] : c >= 0x80 && c <= 0xA0 ? kPdfDoc[c - 0x80 + 8] : c);
    // a language mark (escape, letters, escape) is not text
    for (size_t a; (a = o.find(L'\x1b')) != std::wstring::npos;) { size_t b = o.find(L'\x1b', a + 1); o.erase(a, b == std::wstring::npos ? 1 : b - a + 1); }
    return o;
}

static const char kPad[33] = "\x28\xBF\x4E\x5E\x4E\x75\x8A\x41\x64\x00\x4E\x56\xFF\xFA\x01\x08\x2E\x2E\x00\xB6\xD0\x68\x3E\x80\x2F\x0C\xA9\xFE\x64\x53\x69\x7A";

bool File::TryPassword(const std::string& pw0) {
    const Val e = R(trailer_["Encrypt"]);
    if (!e.HasDict()) return false;
    std::string O = Key(e, "O").s, U = Key(e, "U").s, pw = pw0;
    if (rev_ >= 5) {
        if (O.size() < 48 || U.size() < 48) return false;
        if (pw.size() > 127) pw.resize(127);
        auto hash = [&](const std::string& salt, const std::string& u) { return rev_ == 5 ? Sha256(pw + salt + u) : Hash6(pw, salt, u); };
        std::string u48 = U.substr(0, 48), wrapped, k;
        if (hash(O.substr(32, 8), u48) == O.substr(0, 32)) { owner = true; k = hash(O.substr(40, 8), u48); wrapped = Key(e, "OE").s; }
        else if (hash(U.substr(32, 8), "") == U.substr(0, 32)) { k = hash(U.substr(40, 8), ""); wrapped = Key(e, "UE").s; }
        else return false;
        if (wrapped.size() < 32) return false;
        key_ = AesCbc(k, std::string(16, '\0'), wrapped.substr(0, 32));
        return true;
    }
    std::string pad(kPad, 32), id;
    { const Val& ids = R(trailer_["ID"]); if (ids.a && !ids.a->empty()) id = R((*ids.a)[0]).s; }
    // the letters of these passwords are single bytes
    std::string narrow;
    for (size_t i = 0; i < pw.size(); ++i) { unsigned char c = (unsigned char)pw[i]; if (c >= 0xC2 && c <= 0xC3 && i + 1 < pw.size()) narrow += (char)((c & 3) << 6 | (pw[++i] & 0x3F)); else narrow += (char)c; }
    int bytes = std::min(16, std::max(5, V_ == 1 ? 5 : V_ == 4 ? 16 : Key(e, "Length").Int(40) / 8));
    auto fileKey = [&](const std::string& p) {
        std::string s = (p + pad).substr(0, 32) + O.substr(0, 32);
        for (int i = 0; i < 4; ++i) s += (char)((uint32_t)perms_ >> (8 * i));
        s += id;
        if (rev_ >= 4 && plainMeta_) s += "\xFF\xFF\xFF\xFF";
        std::string k = Md5(s);
        if (rev_ >= 3) for (int i = 0; i < 50; ++i) k = Md5(k.substr(0, bytes));
        return k.substr(0, bytes);
    };
    auto good = [&](const std::string& p) {
        std::string k = fileKey(p), t;
        if (rev_ == 2) { if (Rc4(k, pad) != U.substr(0, 32)) return false; }
        else {
            t = Rc4(k, Md5(pad + id));
            for (int i = 1; i < 20; ++i) { std::string x = k; for (char& c : x) c = (char)(c ^ i); t = Rc4(x, t); }
            if (t != U.substr(0, 16)) return false;
        }
        key_ = k;
        return true;
    };
    if (good(narrow)) return true;
    std::string k = Md5((narrow + pad).substr(0, 32));  // the owner's password hides the other one
    if (rev_ >= 3) for (int i = 0; i < 50; ++i) k = Md5(k);
    k.resize(bytes);
    std::string u = O.substr(0, 32);
    if (rev_ == 2) u = Rc4(k, u);
    else for (int i = 19; i >= 0; --i) { std::string x = k; for (char& c : x) c = (char)(c ^ i); u = Rc4(x, u); }
    if (good(u)) { owner = true; return true; }
    return false;
}

std::string File::DecryptBytes(const std::string& s, int num, int gen, bool stream) {
    Method m = stream ? stmM_ : strM_;
    if (m == M_NONE || key_.empty()) return s;
    std::string k = key_;
    if (m != M_AES256) {
        k += (char)num; k += (char)(num >> 8); k += (char)(num >> 16); k += (char)gen; k += (char)(gen >> 8);
        if (m == M_AES128) k += "sAlT";
        k = Md5(k).substr(0, std::min<size_t>(16, key_.size() + 5));
    }
    if (m == M_RC4) return Rc4(k, s);
    if (s.size() < 32) return "";
    std::string o = AesCbc(k, s.substr(0, 16), s, 16);
    if (!o.empty()) { int n = (uint8_t)o.back(); if (n >= 1 && n <= 16) o.resize(o.size() - n); }
    return o;
}
void File::Decrypt(Val& v, int num, int gen, int depth) {
    if (depth > kDeep) return;
    if (v.t == T_STR) v.s = DecryptBytes(v.s, num, gen, false);
    if (v.a) for (auto& x : *v.a) Decrypt(x, num, gen, depth + 1);
    if (v.d) for (auto& x : *v.d) Decrypt(x.second, num, gen, depth + 1);
}

// ---------------------------------------------------------------- finding the objects
Val File::ObjectAt(size_t at, int num, int* found) {
    if (found) *found = -1;
    if (at >= data_.size()) return Val();
    Lexer x(data_.data(), data_.size(), at);
    x.refs = false;
    Val a = x.Next(), g = x.Next(), w = x.Next();
    if (a.t != T_INT || g.t != T_INT || w.t != T_WORD || w.s != "obj") return Val();
    if (found) *found = a.Int(-1);
    if (num >= 0 && a.Int(-1) != num) return Val();
    x.refs = true;
    Val v = x.Next();
    if (v.t == T_WORD || v.t == T_END) return Val();
    v.num = a.Int();
    v.ngen = g.Int();
    if (v.t == T_DICT) {
        x.Space();
        size_t p = x.Pos();
        if (data_.compare(p, 6, "stream") == 0) {
            p += 6;
            while (p < data_.size() && data_[p] == ' ') ++p;
            if (p < data_.size() && data_[p] == '\r') ++p;
            if (p < data_.size() && data_[p] == '\n') ++p;
            v.t = T_STREAM;
            v.at = p;
            const Val& l = (*v.d)["Length"];
            double want = l.IsNum() ? l.n : l.t == T_REF && l.Int() != v.num ? Get(l.Int()).n : -1;
            size_t len = 0;
            bool ok = false;
            if (want >= 0 && want <= (double)(data_.size() - p)) {
                len = (size_t)want;
                size_t q = p + len;
                while (q < data_.size() && IsSpace((unsigned char)data_[q])) ++q;
                ok = data_.compare(q, 9, "endstream") == 0;
            }
            if (!ok) {  // the length is wrong: up to its end
                size_t q = data_.find("endstream", p), o = data_.find("endobj", p);
                if (q == std::string::npos || (o != std::string::npos && o < q)) q = o;
                if (q == std::string::npos) q = data_.size();
                len = q - p;
                if (len && data_[p + len - 1] == '\n') --len;
                if (len && data_[p + len - 1] == '\r') --len;
            }
            v.len = len;
        }
    }
    return v;
}
Val File::Load(int num, const Where& w) {
    if (w.kind == 1) {
        int found = 0;
        Val v = ObjectAt(w.at, num, &found);
        if (found != num) {
            if (!rebuilt_) { Rebuild(); auto it = where_.find(num); if (it != where_.end()) { Where q = it->second; return Load(num, q); } }
            return Val();
        }
        if (locked && !key_.empty() && num != encNum_ && !(v.HasDict() && v.d->count("Type") && (*v.d)["Type"].Is("XRef"))) Decrypt(v, num, v.ngen);
        return v;
    }
    int pack = (int)w.at;
    auto& p = packs_[pack];
    if (!p) {
        p = std::make_shared<Pack>();
        auto keep = p;
        Val s = Get(pack);
        if (s.t != T_STREAM) return Val();
        keep->data = Data(s);
        int n = Key(s, "N").Int(), first = Key(s, "First").Int();
        Lexer x(keep->data.data(), std::min(keep->data.size(), (size_t)std::max(0, first)));
        x.refs = false;
        for (int i = 0; i < n; ++i) {
            Val a = x.Next(), b = x.Next();
            if (a.t != T_INT || b.t != T_INT) break;
            keep->at.push_back({a.Int(), (size_t)(first + b.Int())});
        }
        p = keep;
    }
    auto keep = p;
    for (auto& e : keep->at) if (e.first == num) {
        if (e.second >= keep->data.size()) return Val();
        Lexer x(keep->data.data(), keep->data.size(), e.second);
        Val v = x.Next();
        if (v.t == T_WORD || v.t == T_END) return Val();
        v.num = num;
        return v;
    }
    return Val();
}
const Val& File::Get(int num) {
    auto c = cache_.find(num);
    if (c != cache_.end()) return c->second;
    auto it = where_.find(num);
    if (it == where_.end() || busy_[num]) return kNull;
    busy_[num] = 1;
    Where w = it->second;
    Val v = Load(num, w);
    busy_[num] = 0;
    return cache_[num] = std::move(v);
}
const Val& File::R(const Val& v) {
    const Val* p = &v;
    for (int i = 0; i < 20 && p->t == T_REF; ++i) p = &Get(p->Int(-1));
    return p->t == T_REF ? kNull : *p;
}
const Val& File::Key(const Val& v0, const char* name) {
    const Val& v = R(v0);
    if (!v.HasDict()) return kNull;
    auto it = v.d->find(name);
    return it == v.d->end() ? kNull : R(it->second);
}
const Val& File::Root() { auto it = trailer_.find("Root"); return it == trailer_.end() ? kNull : R(it->second); }

bool File::ReadXref(size_t at, std::vector<size_t>& seen) {
    if (at >= data_.size() || std::find(seen.begin(), seen.end(), at) != seen.end() || seen.size() > 5000) return false;
    seen.push_back(at);
    Lexer x(data_.data(), data_.size(), at);
    x.refs = false;
    Val w = x.Next();
    Dict tr;
    if (w.t == T_WORD && w.s == "xref") {
        for (;;) {
            Val a = x.Next();
            if (a.t == T_WORD && a.s == "trailer") break;
            Val b = x.Next();
            if (a.t != T_INT || b.t != T_INT) return false;
            for (int i = 0, n = b.Int(); i < n; ++i) {
                Val o = x.Next(), g = x.Next(), k = x.Next();
                if (o.t != T_INT || k.t != T_WORD) return false;
                int num = a.Int() + i;
                if (k.s == "n" && !where_.count(num)) { Where q; q.kind = 1; q.at = (size_t)o.n; where_[num] = q; }
                else if (k.s == "f" && !where_.count(num)) where_[num] = Where();
                max_ = std::max(max_, num);
            }
        }
        x.refs = true;
        Val t = x.Next();
        if (t.t != T_DICT) return false;
        tr = *t.d;
        if (tr.count("XRefStm") && tr["XRefStm"].IsNum()) ReadXref((size_t)tr["XRefStm"].n, seen);
    } else {
        Val s = ObjectAt(at, -1, nullptr);
        if (s.t != T_STREAM) return false;
        tr = *s.d;
        std::string d = Data(s);
        const Val& W = tr["W"];
        if (!W.a || W.a->size() < 3) return false;
        int wd[3];
        for (int i = 0; i < 3; ++i) { wd[i] = (*W.a)[i].Int(); if (wd[i] < 0 || wd[i] > 8) return false; }
        size_t row = wd[0] + wd[1] + wd[2], p = 0;
        if (!row) return false;
        Array idx;
        if (tr.count("Index") && tr["Index"].a) idx = *tr["Index"].a;
        else { Val a; a.t = T_INT; idx.push_back(a); idx.push_back(tr["Size"]); }
        for (size_t k = 0; k + 1 < idx.size(); k += 2) for (int i = 0, n = idx[k + 1].Int(); i < n && p + row <= d.size(); ++i) {
            uint64_t f[3] = {1, 0, 0};
            for (int j = 0; j < 3; ++j) { if (wd[j]) f[j] = 0; for (int q = 0; q < wd[j]; ++q) f[j] = f[j] << 8 | (uint8_t)d[p++]; }
            int num = idx[k].Int() + i;
            max_ = std::max(max_, num);
            if (where_.count(num)) continue;
            Where q;
            q.kind = f[0] == 1 ? 1 : f[0] == 2 ? 2 : 0;
            q.at = (size_t)f[1];
            q.gen = (int)f[2];
            where_[num] = q;
        }
    }
    for (auto& e : tr) if (!trailer_.count(e.first)) trailer_[e.first] = e.second;
    if (tr.count("Prev") && tr["Prev"].IsNum() && tr["Prev"].n > 0) ReadXref((size_t)tr["Prev"].n, seen);
    return true;
}
// Looks through the whole file for its objects, when its own list is missing or wrong
void File::Rebuild() {
    rebuilt_ = repaired = true;
    where_.clear();
    Forget();
    std::vector<int> packs;
    const char* p = data_.data();
    size_t n = data_.size();
    for (size_t i = 0; i + 4 < n; ++i) {
        if (p[i] == 'o' && p[i + 1] == 'b' && p[i + 2] == 'j' && i > 3 && p[i - 1] != 'd') {
            size_t j = i;
            while (j > 0 && IsSpace((unsigned char)p[j - 1])) --j;
            size_t g = j;
            while (j > 0 && p[j - 1] >= '0' && p[j - 1] <= '9') --j;
            if (j == g || j == 0 || !IsSpace((unsigned char)p[j - 1])) continue;
            while (j > 0 && IsSpace((unsigned char)p[j - 1])) --j;
            size_t e = j;
            while (j > 0 && p[j - 1] >= '0' && p[j - 1] <= '9' && e - j < 9) --j;
            if (j == e) continue;
            int num = atoi(std::string(p + j, e - j).c_str());
            Where w;
            w.kind = 1;
            w.at = j;
            where_[num] = w;
            max_ = std::max(max_, num);
            // the start of its dictionary tells whether it holds other objects
            size_t k = std::min(n, i + 400);
            std::string head(p + i, k - i);
            size_t end = head.find("stream");
            if (end != std::string::npos) head.resize(end);
            if (head.find("/ObjStm") != std::string::npos) packs.push_back(num);
            if (head.find("/XRef") != std::string::npos && head.find("/Root") != std::string::npos) { Val v = ObjectAt(j, num, nullptr); if (v.d) for (auto& t : *v.d) if (t.first == "Root" || t.first == "Info" || t.first == "Encrypt" || t.first == "ID") trailer_[t.first] = t.second; }
        } else if (p[i] == 't' && n - i > 7 && memcmp(p + i, "trailer", 7) == 0) {
            Lexer x(p, n, i + 7);
            Val t = x.Next();
            if (t.t == T_DICT) for (auto& e : *t.d) if (e.first == "Root" || e.first == "Info" || e.first == "Encrypt" || e.first == "ID") trailer_[e.first] = e.second;
        }
    }
    for (int num : packs) {
        Val s = Get(num);
        if (s.t != T_STREAM) continue;
        std::string d = Data(s);
        int cnt = Key(s, "N").Int();
        Lexer x(d.data(), std::min(d.size(), (size_t)std::max(0, Key(s, "First").Int())));
        x.refs = false;
        for (int i = 0; i < cnt; ++i) {
            Val a = x.Next(), b = x.Next();
            if (a.t != T_INT || b.t != T_INT) break;
            auto it = where_.find(a.Int());
            if (it != where_.end() && it->second.kind == 1) continue;
            Where w;
            w.kind = 2;
            w.at = num;
            where_[a.Int()] = w;
            max_ = std::max(max_, a.Int());
        }
    }
    const Val& root = Root();
    if (!root.HasDict() || !root.d->count("Pages")) {
        std::vector<int> all;
        for (auto& w : where_) all.push_back(w.first);
        std::sort(all.begin(), all.end());
        for (int num : all) { const Val& v = Get(num); if (Key(v, "Type").Is("Catalog")) { Val r; r.t = T_REF; r.n = num; trailer_["Root"] = r; } }
    }
}

OpenResult File::Open(std::string data, const std::string& password) {
    size_t head = data.substr(0, 4096).find("%PDF-");
    if (head == std::string::npos) return OPEN_BAD;
    if (head) data.erase(0, head);  // places are counted from there
    data_ = std::move(data);
    version = data_.substr(5, 3);
    size_t tail = data_.size() > 2048 ? data_.size() - 2048 : 0, at = data_.rfind("startxref");
    bool ok = false;
    if (at != std::string::npos && at >= tail) {
        Lexer x(data_.data(), data_.size(), at + 9);
        Val v = x.Next();
        std::vector<size_t> seen;
        if (v.t == T_INT) ok = ReadXref((size_t)v.n, seen);
    }
    if (trailer_.count("Encrypt") && trailer_["Encrypt"].t == T_REF) encNum_ = trailer_["Encrypt"].Int();
    if (!ok || !Key(Root(), "Pages").HasDict()) {
        if (!(ok && trailer_.count("Encrypt"))) Rebuild();  // the objects of a locked file may be in a packed stream that cannot be read yet
        if (trailer_.count("Encrypt") && trailer_["Encrypt"].t == T_REF) encNum_ = trailer_["Encrypt"].Int();
    }
    if (trailer_.count("Encrypt")) {
        const Val e = R(trailer_["Encrypt"]);
        if (e.HasDict()) {
            locked = true;
            if (!Key(e, "Filter").Is("Standard")) return OPEN_UNKNOWN_LOCK;
            V_ = Key(e, "V").Int();
            rev_ = Key(e, "R").Int();
            perms_ = (int)(uint32_t)(int64_t)Key(e, "P").n;
            if (V_ < 1 || V_ == 3 || V_ > 5 || rev_ < 2 || rev_ > 6) return OPEN_UNKNOWN_LOCK;
            plainMeta_ = Key(e, "EncryptMetadata").t == T_BOOL && Key(e, "EncryptMetadata").n == 0;
            if (V_ >= 4) {
                auto method = [&](const char* which) {
                    const Val f = Key(e, which);
                    if (f.t != T_NAME || f.s == "Identity") return M_NONE;
                    const Val m = Key(Key(Key(e, "CF"), f.s.c_str()), "CFM");
                    return m.Is("AESV2") ? M_AES128 : m.Is("AESV3") ? M_AES256 : m.Is("V2") ? M_RC4 : M_NONE;
                };
                strM_ = method("StrF");
                stmM_ = method("StmF");
            }
            return Unlock(password);
        }
    }
    return Key(Root(), "Pages").HasDict() ? OPEN_OK : OPEN_BAD;
}
OpenResult File::Unlock(const std::string& password) {
    if (!TryPassword(password)) return OPEN_PASSWORD;
    Forget();
    if (!Key(Root(), "Pages").HasDict() && !rebuilt_) Rebuild();
    return Key(Root(), "Pages").HasDict() ? OPEN_OK : OPEN_BAD;
}

std::string File::Data(const Val& v, bool* whole) {
    if (whole) *whole = true;
    if (v.t != T_STREAM || !v.d) return "";
    std::string s = v.own ? *v.own : v.at <= data_.size() ? data_.substr(v.at, v.len) : "";
    Array filters, parms;
    const Val &f = Key(v, v.d->count("Filter") ? "Filter" : "F"), &p = Key(v, v.d->count("DecodeParms") ? "DecodeParms" : "DP");
    if (f.t == T_NAME) filters.push_back(f); else if (f.a) filters = *f.a;
    if (p.HasDict()) parms.push_back(p); else if (p.a) parms = *p.a;
    bool crypt = locked && !key_.empty() && v.num > 0 && !v.own && !Key(v, "Type").Is("XRef") && !(plainMeta_ && Key(v, "Type").Is("Metadata"));
    for (auto& x : filters) if (R(x).Is("Crypt")) crypt = false;
    if (crypt) s = DecryptBytes(s, v.num, v.ngen, true);
    for (size_t i = 0; i < filters.size() && i < 10; ++i) {
        const std::string n = R(filters[i]).s;
        const Val parm = i < parms.size() ? R(parms[i]) : Val();
        if (n == "FlateDecode" || n == "Fl") {
            std::string o;
            bool good = InflateSome(s.data(), s.size(), o, kMost);
            if (!good && whole) *whole = false;
            s.swap(o);
        } else if (n == "LZWDecode" || n == "LZW") { const Val& e = Key(parm, "EarlyChange"); s = Lzw(s, !e.IsNum() || e.n != 0); }
        else if (n == "ASCII85Decode" || n == "A85") s = A85(s);
        else if (n == "ASCIIHexDecode" || n == "AHx") { Lexer x(s.data(), s.size()); std::string t = "<" + s + ">"; Lexer y(t.data(), t.size()); s = y.Next().s; }
        else if (n == "RunLengthDecode" || n == "RL") s = RunLength(s);
        else if (n == "Crypt") continue;
        else return "";  // a picture
        if (parm.HasDict() && (n[0] == 'F' || n[0] == 'L')) {
            const Val &c = Key(parm, "Colors"), &b = Key(parm, "BitsPerComponent"), &w = Key(parm, "Columns");
            s = Unpredict(std::move(s), Key(parm, "Predictor").Int(1), c.Int(1), b.Int(8), w.Int(1));
        }
    }
    return s;
}

}  // namespace pdf
