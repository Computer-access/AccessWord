#include "oldfile.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "zip.h"

namespace old {

double Bytes::F64(size_t i) const {
    double d = 0;
    if (i + 8 <= size()) memcpy(&d, s->data() + from + i, 8);
    return d;
}

// ---------------------------------------------------------------- text
void Utf8(std::string& o, uint32_t c) {
    if (c >= 0xD800 && c < 0xE000) c = 0xFFFD;
    if (c < 0x80) o += (char)c;
    else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    else if (c < 0x110000) { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
}
std::string From16(const Bytes& b, size_t at, size_t chars) {
    std::string o;
    chars = std::min(chars, at < b.size() ? (b.size() - at) / 2 : 0);
    o.reserve(chars);
    for (size_t i = 0; i < chars; ++i) {
        uint32_t c = b.U16(at + 2 * i);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < chars) {
            uint32_t d = b.U16(at + 2 * i + 2);
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); ++i; }
        }
        Utf8(o, c);
    }
    return o;
}
static const uint16_t k1252[32] = {0x20AC, 0x81, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x8D, 0x017D, 0x8F,
                                   0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x9D, 0x017E, 0x0178};
static const uint16_t k1251[64] = {0x0402, 0x0403, 0x201A, 0x0453, 0x201E, 0x2026, 0x2020, 0x2021, 0x20AC, 0x2030, 0x0409, 0x2039, 0x040A, 0x040C, 0x040B, 0x040F,
                                   0x0452, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x98, 0x2122, 0x0459, 0x203A, 0x045A, 0x045C, 0x045B, 0x045F,
                                   0xA0, 0x040E, 0x045E, 0x0408, 0xA4, 0x0490, 0xA6, 0xA7, 0x0401, 0xA9, 0x0404, 0xAB, 0xAC, 0xAD, 0xAE, 0x0407,
                                   0xB0, 0xB1, 0x0406, 0x0456, 0x0491, 0xB5, 0xB6, 0xB7, 0x0451, 0x2116, 0x0454, 0xBB, 0x0458, 0x0405, 0x0455, 0x0457};
std::string FromCode(const std::string& s, int cp) {
    if (cp == 65001) return s;
    std::string o;
    o.reserve(s.size() + s.size() / 4);
    for (unsigned char c : s) {
        if (c < 0x80) o += (char)c;
        else if (cp == 1251) Utf8(o, c < 0xC0 ? k1251[c - 0x80] : 0x0410 + (c - 0xC0));
        else Utf8(o, c < 0xA0 ? k1252[c - 0x80] : c);
    }
    return o;
}
std::string Clean(const std::string& t) {
    std::string o;
    o.reserve(t.size());
    for (size_t i = 0; i < t.size(); ++i) {
        unsigned char c = t[i];
        if (c < 32 && c != '\t' && c != '\n' && c != '\r') continue;
        if (c == 0xEF && i + 2 < t.size() && (unsigned char)t[i + 1] == 0xBF && (unsigned char)t[i + 2] >= 0xBE) { i += 2; continue; }  // U+FFFE, U+FFFF
        o += (char)c;
    }
    return o;
}
std::string Esc(const std::string& t) {
    std::string o;
    for (char c : Clean(t)) {
        if (c == '&') o += "&amp;";
        else if (c == '<') o += "&lt;";
        else if (c == '>') o += "&gt;";
        else if (c == '"') o += "&quot;";
        else o += c;
    }
    return o;
}
std::string N(long long v) { return std::to_string(v); }
std::string Real(double v) {
    if (!std::isfinite(v)) return "0";
    char b[40];
    snprintf(b, sizeof(b), "%.17g", v);
    for (int p = 1; p < 17; ++p) { char t[40]; snprintf(t, sizeof(t), "%.*g", p, v); if (strtod(t, nullptr) == v) return t; }
    return b;
}
std::string Hex6(uint32_t rgb) { char b[8]; snprintf(b, sizeof(b), "%06X", (unsigned)(rgb & 0xFFFFFF)); return b; }

// ---------------------------------------------------------------- the container
static std::string Small(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }

bool Store::Open(std::string data) {
    *this = Store();
    data_ = std::move(data);
    Bytes b(data_);
    if (b.size() < 1536 || b.U32(0) != 0xE011CFD0u) return false;
    shift_ = b.U16(30);
    miniShift_ = b.U16(32);
    if (shift_ < 7 || shift_ > 16 || miniShift_ < 4 || miniShift_ >= shift_) return false;
    cutoff_ = b.U32(56);
    size_t sector = (size_t)1 << shift_, sectors = (data_.size() + sector - 1) / sector;
    auto at = [&](uint32_t n) { return ((size_t)n + 1) << shift_; };
    // the table that says where the parts of the big table are
    std::vector<uint32_t> tables;
    for (int i = 0; i < 109; ++i) { uint32_t v = b.U32(76 + 4 * i); if (v < sectors) tables.push_back(v); }
    uint32_t next = b.U32(68);
    for (size_t n = 0; next < sectors && n < sectors; ++n) {
        size_t p = at(next);
        for (size_t i = 0; i + 4 < sector; i += 4) { uint32_t v = b.U32(p + i); if (v < sectors) tables.push_back(v); }
        next = b.U32(p + sector - 4);
        if (tables.size() > sectors + 1) break;
    }
    for (uint32_t t : tables) { if (fat_.size() > sectors + sector) break; for (size_t i = 0; i < sector; i += 4) fat_.push_back(b.U32(at(t) + i)); }
    if (fat_.empty()) return false;
    std::string dir = Chain(b.U32(48), ~0ull, false);
    Bytes d(dir);
    for (size_t p = 0; p + 128 <= dir.size() && items_.size() < 100000; p += 128) {
        Item it;
        int n = std::min<int>(64, d.U16(p + 64));
        it.name = From16(d, p, n >= 2 ? n / 2 - 1 : 0);
        it.type = d.U8(p + 66);
        it.left = d.U32(p + 68);
        it.right = d.U32(p + 72);
        it.child = d.U32(p + 76);
        it.start = d.U32(p + 116);
        it.size = d.U32(p + 120) | (shift_ > 9 ? (uint64_t)d.U32(p + 124) << 32 : 0);
        items_.push_back(it);
    }
    if (items_.empty()) return false;
    std::string mf = Chain(b.U32(60), ~0ull, false);
    Bytes m(mf);
    for (size_t i = 0; i + 4 <= mf.size(); i += 4) miniFat_.push_back(m.U32(i));
    mini_ = Chain(items_[0].start, items_[0].size, false);
    seen_.assign(items_.size(), 0);
    Walk(items_[0].child, "", 0);
    return true;
}
std::string Store::Chain(uint32_t start, uint64_t size, bool mini) const {
    const std::vector<uint32_t>& fat = mini ? miniFat_ : fat_;
    const std::string& from = mini ? mini_ : data_;
    size_t unit = (size_t)1 << (mini ? miniShift_ : shift_);
    std::string o;
    size_t steps = 0;
    for (uint32_t n = start; n < fat.size() && steps <= fat.size() && o.size() < size; n = fat[n], ++steps) {
        size_t p = mini ? (size_t)n * unit : ((size_t)n + 1) * unit;
        if (p >= from.size()) break;
        o.append(from, p, unit);
    }
    if (o.size() > size) o.resize((size_t)size);
    return o;
}
void Store::Walk(uint32_t id, const std::string& folder, int depth) {
    // the entries of a folder are a tree; a damaged one may have rings in it
    std::vector<uint32_t> todo{id};
    while (!todo.empty()) {
        uint32_t i = todo.back();
        todo.pop_back();
        if (i >= items_.size() || seen_[i]) continue;
        seen_[i] = 1;
        const Item& it = items_[i];
        todo.push_back(it.left);
        todo.push_back(it.right);
        paths_[Small(folder + it.name)] = i;
        if (it.type == 1 && depth < 8) Walk(it.child, folder + it.name + "/", depth + 1);
    }
}
bool Store::Has(const std::string& path) const { return paths_.count(Small(path)) > 0; }
bool Store::Read(const std::string& path, std::string& out) const {
    auto i = paths_.find(Small(path));
    if (i == paths_.end() || items_[i->second].type != 2) return false;
    const Item& it = items_[i->second];
    out = Chain(it.start, it.size, it.size < cutoff_);
    return true;
}
std::vector<std::string> Store::Names(const std::string& folder) const {
    std::vector<std::string> v;
    std::string f = Small(folder);
    if (!f.empty()) f += '/';
    for (auto& p : paths_) if (p.first.compare(0, f.size(), f) == 0 && p.first.find('/', f.size()) == std::string::npos) v.push_back(items_[p.second].name);
    return v;
}

// ---------------------------------------------------------------- pictures and shapes
bool NextArt(const Bytes& b, size_t& pos, ArtRec& r) {
    if (pos + 8 > b.size()) return false;
    int v = b.U16(pos);
    r.ver = v & 15;
    r.inst = v >> 4;
    r.type = b.U16(pos + 2);
    size_t len = b.U32(pos + 4);
    r.at = pos + 8;
    r.len = std::min(len, b.size() - r.at);
    pos = r.at + r.len;
    return true;
}
static std::string Unzip(const std::string& z, size_t size) {  // zlib around the metafiles
    std::string o;
    if (z.size() < 6 || size > 200u * 1024 * 1024) return o;
    if (!zipx::Inflate((const uint8_t*)z.data() + 2, z.size() - 2, o, size)) o.clear();
    return o;
}
bool ReadBlip(const Bytes& b, Picture& p) {
    size_t pos = 0;
    ArtRec r;
    if (!NextArt(b, pos, r)) return false;
    Bytes d = b.Part(r.at, r.len);
    bool two = false;
    switch (r.type) {
    case 0xF01A: p.ext = "emf"; p.type = "image/x-emf"; two = r.inst == 0x3D5; break;
    case 0xF01B: p.ext = "wmf"; p.type = "image/x-wmf"; two = r.inst == 0x217; break;
    case 0xF01C: p.ext = "pict"; p.type = "image/pict"; two = r.inst == 0x543; break;
    case 0xF01D: case 0xF02A: p.ext = "jpeg"; p.type = "image/jpeg"; two = r.inst == 0x46B || r.inst == 0x6E3; break;
    case 0xF01E: p.ext = "png"; p.type = "image/png"; two = r.inst == 0x6E1; break;
    case 0xF01F: p.ext = "bmp"; p.type = "image/bmp"; two = r.inst == 0x7A9; break;
    case 0xF029: p.ext = "tiff"; p.type = "image/tiff"; two = r.inst == 0x6E5; break;
    default: return false;
    }
    size_t at = two ? 32 : 16;
    if (r.type <= 0xF01C) {
        size_t size = d.U32(at);
        p.w = d.I32(at + 20) / 12700;
        p.h = d.I32(at + 24) / 12700;
        size_t saved = d.U32(at + 28);
        int how = d.U8(at + 32);
        p.data = d.Str(at + 34, saved);
        if (how == 0) p.data = Unzip(p.data, size);
        if (r.type == 0xF01C && !p.data.empty()) p.data.insert(0, 512, '\0');  // a PICT file has an empty head
        if (r.type == 0xF01B && !p.data.empty()) {  // a WMF file of its own has a head with its size
            std::string h("\xD7\xCD\xC6\x9A\0\0", 6);
            int w = std::max(1, std::min(32000, p.w * 20)), t = std::max(1, std::min(32000, p.h * 20));
            auto put = [&](int v) { h += (char)v; h += (char)(v >> 8); };
            put(0); put(0); put(w); put(t); put(1440); put(0); put(0);
            int sum = 0;
            for (int i = 0; i < 20; i += 2) sum ^= (uint8_t)h[i] | (uint8_t)h[i + 1] << 8;
            put(sum);
            p.data = h + p.data;
        }
    } else {
        p.data = d.Str(at + 1, d.size());
        if (r.type == 0xF01F && p.data.size() > 40) {  // the head of a .bmp file is not in it
            Bytes q(p.data);
            uint32_t head = q.U32(0), bits = q.U16(14), used = q.U32(32), comp = q.U32(16);
            uint32_t colors = bits <= 8 ? (used ? std::min(used, 256u) : 1u << bits) : 0, off = 14 + head + colors * 4 + (comp == 3 && head == 40 ? 12 : 0), all = (uint32_t)p.data.size() + 14;
            std::string h = "BM";
            for (uint32_t v : {all, 0u, off}) for (int i = 0; i < 4; ++i) h += (char)(v >> (8 * i));
            p.data = h + p.data;
        }
    }
    return !p.data.empty();
}
bool ReadBse(const Bytes& b, const std::string& delay, Picture& p) {
    size_t pos = 0;
    ArtRec r;
    if (!NextArt(b, pos, r)) return false;
    if (r.type != 0xF007) return ReadBlip(b, p);
    Bytes d = b.Part(r.at, r.len);
    size_t name = d.U8(33), at = 36 + name;
    if (at + 8 < d.size() && ReadBlip(d.Part(at, d.size()), p)) return true;
    uint32_t size = d.U32(20), off = d.U32(28);
    return size && off < delay.size() && ReadBlip(Bytes(delay, off, (size_t)size + 8), p);
}
void Props::Read(const Bytes& b, int count) {
    size_t more = (size_t)count * 6;
    for (int i = 0; i < count && (size_t)i * 6 + 6 <= b.size(); ++i) {
        int id = b.U16(i * 6);
        uint32_t val = b.U32(i * 6 + 2);
        v[id & 0x3FFF] = val;
        if (id & 0x8000) {
            std::string s = b.Str(more, val);
            more += val;
            if (id & 0x3FFF) data[id & 0x3FFF] = s;
        }
    }
}
bool Props::Flag(int group, int bit, bool def) const {
    auto i = v.find(group);
    if (i == v.end() || !(i->second >> (16 + bit) & 1)) return def;
    return i->second >> bit & 1;
}
const char* ShapeName(int t) {
    switch (t) {
    case 2: return "roundRect"; case 3: return "ellipse"; case 4: return "diamond"; case 5: return "triangle"; case 6: return "rtTriangle";
    case 7: return "parallelogram"; case 8: return "trapezoid"; case 9: return "hexagon"; case 10: return "octagon"; case 11: return "plus";
    case 12: return "star5"; case 13: return "rightArrow"; case 15: return "homePlate"; case 16: return "cube"; case 19: return "arc"; case 20: return "line";
    case 21: return "plaque"; case 22: return "can"; case 23: return "donut"; case 32: return "straightConnector1"; case 33: return "bentConnector2";
    case 34: return "bentConnector3"; case 35: return "bentConnector4"; case 36: return "bentConnector5"; case 37: return "curvedConnector2"; case 38: return "curvedConnector3";
    case 39: return "curvedConnector4"; case 40: return "curvedConnector5"; case 53: return "ribbon"; case 54: return "ribbon2"; case 55: return "chevron"; case 56: return "pentagon";
    case 57: return "noSmoking"; case 58: return "star8"; case 59: return "star16"; case 60: return "star32"; case 61: return "wedgeRectCallout"; case 62: return "wedgeRoundRectCallout";
    case 63: return "wedgeEllipseCallout"; case 64: return "wave"; case 65: return "foldedCorner"; case 66: return "leftArrow"; case 67: return "downArrow"; case 68: return "upArrow";
    case 69: return "leftRightArrow"; case 70: return "upDownArrow"; case 71: return "irregularSeal1"; case 72: return "irregularSeal2"; case 73: return "lightningBolt"; case 74: return "heart";
    case 76: return "quadArrow"; case 85: return "leftBracket"; case 86: return "rightBracket"; case 87: return "leftBrace"; case 88: return "rightBrace"; case 92: return "star24";
    case 95: return "blockArc"; case 96: return "smileyFace"; case 97: return "verticalScroll"; case 98: return "horizontalScroll"; case 106: return "cloudCallout";
    case 109: return "flowChartProcess"; case 110: return "flowChartDecision"; case 111: return "flowChartInputOutput"; case 112: return "flowChartPredefinedProcess"; case 114: return "flowChartDocument";
    case 116: return "flowChartTerminator"; case 117: return "flowChartPreparation"; case 118: return "flowChartManualInput"; case 120: return "flowChartConnector"; case 132: return "flowChartMagneticDisk";
    case 176: return "flowChartAlternateProcess"; case 183: return "sun"; case 184: return "moon"; case 185: return "bracketPair"; case 186: return "bracePair"; case 187: return "star4"; case 188: return "doubleWave";
    }
    return "rect";
}

// Letters of the picture fonts as the signs they show, so that a screen reader says them.
uint32_t SignOf(const std::string& font, uint32_t c) {
    static const uint16_t symbol[224] = {0x20, 0x21, 0x2200, 0x23, 0x2203, 0x25, 0x26, 0x220b, 0x28, 0x29, 0x2217, 0x2b, 0x2c, 0x2212, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x2245, 0x391, 0x392, 0x3a7, 0x394, 0x395, 0x3a6, 0x393, 0x397, 0x399, 0x3d1, 0x39a, 0x39b, 0x39c, 0x39d, 0x39f, 0x3a0, 0x398, 0x3a1, 0x3a3, 0x3a4, 0x3a5, 0x3c2, 0x3a9, 0x39e, 0x3a8, 0x396, 0x5b, 0x2234, 0x5d, 0x22a5, 0x5f, 0x203e, 0x3b1, 0x3b2, 0x3c7, 0x3b4, 0x3b5, 0x3c6, 0x3b3, 0x3b7, 0x3b9, 0x3d5, 0x3ba, 0x3bb, 0x3bc, 0x3bd, 0x3bf, 0x3c0, 0x3b8, 0x3c1, 0x3c3, 0x3c4, 0x3c5, 0x3d6, 0x3c9, 0x3be, 0x3c8, 0x3b6, 0x7b, 0x7c, 0x7d, 0x223c, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0x20ac, 0x3d2, 0x2032, 0x2264, 0x2044, 0x221e, 0x192, 0x2663, 0x2666, 0x2665, 0x2660, 0x2194, 0x2190, 0x2191, 0x2192, 0x2193, 0xb0, 0xb1, 0x2033, 0x2265, 0xd7, 0x221d, 0x2202, 0x2022, 0xf7, 0x2260, 0x2261, 0x2248, 0x2026, 0x23d0, 0x23af, 0x21b5, 0x2135, 0x2111, 0x211c, 0x2118, 0x2297, 0x2295, 0x2205, 0x2229, 0x222a, 0x2283, 0x2287, 0x2284, 0x2282, 0x2286, 0x2208, 0x2209, 0x2220, 0x2207, 0xae, 0xa9, 0x2122, 0x220f, 0x221a, 0x22c5, 0xac, 0x2227, 0x2228, 0x21d4, 0x21d0, 0x21d1, 0x21d2, 0x21d3, 0x25ca, 0x2329, 0xae, 0xa9, 0x2122, 0x2211, 0x239b, 0x239c, 0x239d, 0x23a1, 0x23a2, 0x23a3, 0x23a7, 0x23a8, 0x23a9, 0x23aa, 0x0, 0x232a, 0x222b, 0x2320, 0x23ae, 0x2321, 0x239e, 0x239f, 0x23a0, 0x23a4, 0x23a5, 0x23a6, 0x23ab, 0x23ac, 0x23ad, 0xff};
    static const struct { uint8_t c; uint16_t u; } wing[] = {{0x28, 0x260E}, {0x2A, 0x2709}, {0x46, 0x261E}, {0x4A, 0x263A}, {0x4C, 0x2639}, {0x6C, 0x25CF}, {0x6E, 0x25A0}, {0x6F, 0x25A1}, {0x71, 0x2751}, {0x75, 0x25C6}, {0x76, 0x2756}, {0x77, 0x2B25}, {0x9F, 0x2022}, {0xA7, 0x25AA}, {0xA8, 0x25FB}, {0xAB, 0x2605}, {0xD8, 0x27A2}, {0xDF, 0x2190}, {0xE0, 0x2192}, {0xE1, 0x2191}, {0xE2, 0x2193}, {0xE8, 0x2794}, {0xEF, 0x21E6}, {0xF0, 0x21E8}, {0xF1, 0x21E7}, {0xF2, 0x21E9}, {0xF3, 0x2B04}, {0xFB, 0x2717}, {0xFC, 0x2713}, {0xFD, 0x2612}, {0xFE, 0x2611}};
    if (c >= 0xF000 && c <= 0xF0FF) c -= 0xF000;
    if (c < 0x20 || c > 0xFF) return 0;
    if (font == "Symbol") return symbol[c - 0x20];
    if (font == "Wingdings") for (auto& w : wing) if (w.c == c) return w.u;
    return 0;
}

}  // namespace old
