// Minimal ZIP support for .docx files: inflate (table driven), deflate (LZ77 + fixed Huffman).
#include "zip.h"

#include <windows.h>
#include <algorithm>
#include <cstring>

namespace zipx {

// ---------------------------------------------------------------- CRC-32
uint32_t Crc32(const void* data, size_t n, uint32_t crc) {
    static uint32_t table[256];
    static bool ready = false;
    if (!ready) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        ready = true;
    }
    const uint8_t* p = static_cast<const uint8_t*>(data);
    crc = ~crc;
    for (size_t i = 0; i < n; ++i) crc = table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

namespace {

const uint16_t kLenBase[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
                               35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
const uint8_t kLenExtra[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
                               3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
const uint16_t kDistBase[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
                                257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                8193, 12289, 16385, 24577};
const uint8_t kDistExtra[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
                                7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};

// ---------------------------------------------------------------- inflate
struct Bits {
    const uint8_t* p;
    const uint8_t* end;
    uint64_t buf = 0;
    int cnt = 0;
    size_t over = 0;  // bytes "read" past the end (zeros)
    void Fill() {
        while (cnt <= 56) {
            uint64_t b = 0;
            if (p < end) b = *p++; else ++over;
            buf |= b << cnt;
            cnt += 8;
        }
    }
    uint32_t Peek(int n) { if (cnt < n) Fill(); return (uint32_t)(buf & ((1ull << n) - 1)); }
    void Drop(int n) { buf >>= n; cnt -= n; }
    uint32_t Get(int n) { if (n == 0) return 0; uint32_t v = Peek(n); Drop(n); return v; }
    void Align() { Drop(cnt & 7); }
};

struct Huff {
    static const int kFast = 10;
    uint16_t fast[1 << kFast];
    uint16_t count[16];
    uint16_t sym[320];

    bool Build(const uint8_t* lens, int n) {
        memset(count, 0, sizeof(count));
        memset(fast, 0, sizeof(fast));
        for (int i = 0; i < n; ++i) count[lens[i]]++;
        count[0] = 0;
        uint16_t offs[16];
        offs[1] = 0;
        for (int l = 1; l < 15; ++l) offs[l + 1] = offs[l] + count[l];
        for (int i = 0; i < n; ++i)
            if (lens[i]) sym[offs[lens[i]]++] = (uint16_t)i;
        // fast table from canonical codes
        int code = 0, idx = 0;
        for (int len = 1; len <= 15; ++len) {
            for (int k = 0; k < count[len]; ++k, ++idx, ++code) {
                if (len > kFast) continue;
                int r = 0;
                for (int b = 0; b < len; ++b) if (code & (1 << b)) r |= 1 << (len - 1 - b);
                for (int f = r; f < (1 << kFast); f += 1 << len)
                    fast[f] = (uint16_t)((len << 9) | sym[idx]);
            }
            code <<= 1;
        }
        return true;
    }

    int Decode(Bits& b) const {
        uint32_t v = b.Peek(kFast);
        uint16_t e = fast[v];
        if (e) { b.Drop(e >> 9); return e & 511; }
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            code |= (int)b.Get(1);
            int c = count[len];
            if (code - c < first) return sym[index + (code - first)];
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

}  // namespace

bool Inflate(const uint8_t* src, size_t srcLen, std::string& out, size_t expected) {
    Bits b{src, src + srcLen};
    out.assign(expected ? expected : srcLen * 4 + 1024, '\0');
    size_t pos = 0;
    auto ensure = [&](size_t n) {
        if (pos + n > out.size()) out.resize(std::max(out.size() * 2, pos + n + 4096));
    };
    static Huff fixedLit, fixedDist;
    static bool fixedReady = false;
    if (!fixedReady) {
        uint8_t l[288];
        for (int i = 0; i < 144; ++i) l[i] = 8;
        for (int i = 144; i < 256; ++i) l[i] = 9;
        for (int i = 256; i < 280; ++i) l[i] = 7;
        for (int i = 280; i < 288; ++i) l[i] = 8;
        fixedLit.Build(l, 288);
        uint8_t d[30];
        for (int i = 0; i < 30; ++i) d[i] = 5;
        fixedDist.Build(d, 30);
        fixedReady = true;
    }
    Huff dynLit, dynDist;
    bool final = false;
    while (!final) {
        final = b.Get(1) != 0;
        int type = (int)b.Get(2);
        if (type == 0) {
            b.Align();
            uint32_t len = b.Get(16);
            uint32_t nlen = b.Get(16);
            if ((len ^ 0xFFFF) != nlen) return false;
            ensure(len);
            for (uint32_t i = 0; i < len; ++i) out[pos++] = (char)b.Get(8);
            continue;
        }
        const Huff* lit;
        const Huff* dist;
        if (type == 1) {
            lit = &fixedLit;
            dist = &fixedDist;
        } else if (type == 2) {
            int hlit = (int)b.Get(5) + 257, hdist = (int)b.Get(5) + 1, hclen = (int)b.Get(4) + 4;
            static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
            uint8_t cl[19] = {0};
            for (int i = 0; i < hclen; ++i) cl[order[i]] = (uint8_t)b.Get(3);
            Huff clh;
            clh.Build(cl, 19);
            uint8_t lens[320] = {0};
            int n = 0;
            while (n < hlit + hdist) {
                int s = clh.Decode(b);
                if (s < 0) return false;
                if (s < 16) lens[n++] = (uint8_t)s;
                else {
                    int rep = 0;
                    uint8_t val = 0;
                    if (s == 16) { if (n == 0) return false; val = lens[n - 1]; rep = 3 + (int)b.Get(2); }
                    else if (s == 17) rep = 3 + (int)b.Get(3);
                    else rep = 11 + (int)b.Get(7);
                    if (n + rep > hlit + hdist) return false;
                    while (rep--) lens[n++] = val;
                }
            }
            dynLit.Build(lens, hlit);
            dynDist.Build(lens + hlit, hdist);
            lit = &dynLit;
            dist = &dynDist;
        } else {
            return false;
        }
        for (;;) {
            int s = lit->Decode(b);
            if (s < 0) return false;
            if (s < 256) { ensure(1); out[pos++] = (char)s; continue; }
            if (s == 256) break;
            s -= 257;
            if (s >= 29) return false;
            size_t len = kLenBase[s] + b.Get(kLenExtra[s]);
            int ds = dist->Decode(b);
            if (ds < 0 || ds >= 30) return false;
            size_t d = kDistBase[ds] + b.Get(kDistExtra[ds]);
            if (d > pos) return false;
            ensure(len);
            char* o = &out[0];
            size_t from = pos - d;
            for (size_t i = 0; i < len; ++i) o[pos + i] = o[from + i];
            pos += len;
        }
        if (b.over > 8) return false;
    }
    out.resize(pos);
    return true;
}

// ---------------------------------------------------------------- deflate
namespace {
struct BitWriter {
    std::string out;
    uint64_t buf = 0;
    int cnt = 0;
    void Put(uint32_t v, int n) {
        buf |= (uint64_t)v << cnt;
        cnt += n;
        while (cnt >= 8) { out.push_back((char)(buf & 0xFF)); buf >>= 8; cnt -= 8; }
    }
    void Flush() { if (cnt > 0) { out.push_back((char)(buf & 0xFF)); buf = 0; cnt = 0; } }
};

uint32_t Reverse(uint32_t code, int len) {
    uint32_t r = 0;
    for (int i = 0; i < len; ++i) if (code & (1u << i)) r |= 1u << (len - 1 - i);
    return r;
}
}  // namespace

std::string Deflate(const std::string& in) {
    static uint16_t litCode[288];
    static uint8_t litLen[288];
    static uint8_t lenCode[259];
    static bool ready = false;
    if (!ready) {
        for (int i = 0; i < 288; ++i) {
            int len, base, first;
            if (i < 144) { len = 8; base = 0x30; first = 0; }
            else if (i < 256) { len = 9; base = 0x190; first = 144; }
            else if (i < 280) { len = 7; base = 0; first = 256; }
            else { len = 8; base = 0xC0; first = 280; }
            litLen[i] = (uint8_t)len;
            litCode[i] = (uint16_t)Reverse((uint32_t)(base + i - first), len);
        }
        for (int l = 3; l <= 258; ++l) {
            int c = 0;
            while (c < 28 && kLenBase[c + 1] <= l) ++c;
            lenCode[l] = (uint8_t)c;
        }
        ready = true;
    }
    const size_t n = in.size();
    const uint8_t* s = reinterpret_cast<const uint8_t*>(in.data());
    BitWriter bw;
    bw.out.reserve(n / 3 + 64);
    bw.Put(1, 1);  // final block
    bw.Put(1, 2);  // fixed Huffman
    const int kHashBits = 15, kWin = 32768, kMaxChain = 24;
    std::vector<int32_t> head(1 << kHashBits, -1), prev(kWin, -1);
    auto hash = [&](size_t i) {
        return (uint32_t)(((s[i] << 10) ^ (s[i + 1] << 5) ^ s[i + 2]) & ((1 << kHashBits) - 1));
    };
    auto insert = [&](size_t i) {
        if (i + 2 >= n) return;
        uint32_t h = hash(i);
        prev[i & (kWin - 1)] = head[h];
        head[h] = (int32_t)i;
    };
    auto emitLit = [&](int c) { bw.Put(litCode[c], litLen[c]); };
    size_t i = 0;
    while (i < n) {
        size_t bestLen = 0, bestDist = 0;
        if (i + 2 < n) {
            int32_t j = head[hash(i)];
            int chain = kMaxChain;
            size_t maxLen = std::min<size_t>(258, n - i);
            while (j >= 0 && (size_t)j < i && i - (size_t)j <= (size_t)kWin && chain-- > 0) {
                if (s[j + bestLen] == s[i + bestLen] && s[j] == s[i]) {
                    size_t l = 0;
                    while (l < maxLen && s[j + l] == s[i + l]) ++l;
                    if (l > bestLen) { bestLen = l; bestDist = i - (size_t)j; if (l == maxLen) break; }
                }
                int32_t nj = prev[j & (kWin - 1)];
                if (nj >= j) break;
                j = nj;
            }
        }
        if (bestLen >= 3) {
            int lc = lenCode[bestLen];
            emitLit(257 + lc);
            bw.Put((uint32_t)(bestLen - kLenBase[lc]), kLenExtra[lc]);
            int dc = (int)(std::upper_bound(kDistBase, kDistBase + 30, (uint16_t)bestDist) - kDistBase) - 1;
            bw.Put(Reverse((uint32_t)dc, 5), 5);
            bw.Put((uint32_t)(bestDist - kDistBase[dc]), kDistExtra[dc]);
            for (size_t k = 0; k < bestLen; ++k) insert(i + k);
            i += bestLen;
        } else {
            emitLit(s[i]);
            insert(i);
            ++i;
        }
    }
    emitLit(256);
    bw.Flush();
    return bw.out;
}

// ---------------------------------------------------------------- reader
static uint16_t U16(const std::string& d, size_t p) {
    return (uint16_t)((uint8_t)d[p] | ((uint8_t)d[p + 1] << 8));
}
static uint32_t U32(const std::string& d, size_t p) {
    return (uint32_t)U16(d, p) | ((uint32_t)U16(d, p + 2) << 16);
}

bool Reader::Open(const std::wstring& path) {
    data_.clear();
    entries_.clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size;
    if (!GetFileSizeEx(h, &size) || size.QuadPart > 0x7FFFFFFF) { CloseHandle(h); return false; }
    data_.resize((size_t)size.QuadPart);
    DWORD got = 0;
    size_t done = 0;
    while (done < data_.size()) {
        DWORD want = (DWORD)std::min<size_t>(data_.size() - done, 1 << 24);
        if (!ReadFile(h, &data_[done], want, &got, nullptr) || got == 0) break;
        done += got;
    }
    CloseHandle(h);
    if (done != data_.size() || data_.size() < 22) return false;
    // end of central directory
    size_t eocd = std::string::npos;
    size_t stop = data_.size() > 65557 ? data_.size() - 65557 : 0;
    for (size_t p = data_.size() - 22 + 1; p-- > stop;) {
        if (U32(data_, p) == 0x06054b50) { eocd = p; break; }
    }
    if (eocd == std::string::npos) return false;
    uint16_t count = U16(data_, eocd + 10);
    size_t p = U32(data_, eocd + 16);
    for (uint16_t i = 0; i < count; ++i) {
        if (p + 46 > data_.size() || U32(data_, p) != 0x02014b50) return false;
        Entry e;
        e.method = U16(data_, p + 10);
        e.crc = U32(data_, p + 16);
        e.csize = U32(data_, p + 20);
        e.usize = U32(data_, p + 24);
        uint16_t nl = U16(data_, p + 28), xl = U16(data_, p + 30), cl = U16(data_, p + 32);
        e.offset = U32(data_, p + 42);
        if (p + 46 + nl > data_.size()) return false;
        e.name = data_.substr(p + 46, nl);
        entries_.push_back(e);
        p += 46 + nl + xl + cl;
    }
    return true;
}

const Entry* Reader::Find(const std::string& name) const {
    for (auto& e : entries_) if (e.name == name) return &e;
    for (auto& e : entries_) if (_stricmp(e.name.c_str(), name.c_str()) == 0) return &e;
    return nullptr;
}

bool Reader::RawData(const Entry& e, const uint8_t*& p) const {
    size_t o = e.offset;
    if (o + 30 > data_.size() || U32(data_, o) != 0x04034b50) return false;
    size_t start = o + 30 + U16(data_, o + 26) + U16(data_, o + 28);
    if (start + e.csize > data_.size()) return false;
    p = reinterpret_cast<const uint8_t*>(data_.data()) + start;
    return true;
}

bool Reader::Read(const std::string& name, std::string& out) const {
    const Entry* e = Find(name);
    if (!e) return false;
    const uint8_t* p;
    if (!RawData(*e, p)) return false;
    if (e->method == 0) { out.assign(reinterpret_cast<const char*>(p), e->csize); return true; }
    if (e->method == 8) return Inflate(p, e->csize, out, e->usize);
    return false;
}

// ---------------------------------------------------------------- writer
static void Put16(std::string& o, uint16_t v) { o.push_back((char)(v & 0xFF)); o.push_back((char)(v >> 8)); }
static void Put32(std::string& o, uint32_t v) { Put16(o, (uint16_t)(v & 0xFFFF)); Put16(o, (uint16_t)(v >> 16)); }

static void DosTime(uint16_t& t, uint16_t& d) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    t = (uint16_t)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond / 2));
    d = (uint16_t)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
}

void Writer::Header(const std::string& name, uint16_t method, uint32_t crc, uint32_t csize, uint32_t usize) {
    uint16_t t, d;
    DosTime(t, d);
    cd_.push_back({name, method, crc, csize, usize, (uint32_t)out_.size()});
    Put32(out_, 0x04034b50);
    Put16(out_, 20);
    Put16(out_, 0x0800);  // names are UTF-8
    Put16(out_, method);
    Put16(out_, t);
    Put16(out_, d);
    Put32(out_, crc);
    Put32(out_, csize);
    Put32(out_, usize);
    Put16(out_, (uint16_t)name.size());
    Put16(out_, 0);
    out_ += name;
}

void Writer::Add(const std::string& name, const std::string& data) {
    uint32_t crc = Crc32(data.data(), data.size());
    if (data.size() < 64) {
        Header(name, 0, crc, (uint32_t)data.size(), (uint32_t)data.size());
        out_ += data;
        return;
    }
    std::string c = Deflate(data);
    Header(name, 8, crc, (uint32_t)c.size(), (uint32_t)data.size());
    out_ += c;
}

void Writer::AddRaw(const Entry& e, const uint8_t* compressed) {
    Header(e.name, e.method, e.crc, e.csize, e.usize);
    out_.append(reinterpret_cast<const char*>(compressed), e.csize);
}

bool Writer::Save(const std::wstring& path) const {
    std::string tail;
    uint16_t t, d;
    DosTime(t, d);
    for (auto& c : cd_) {
        Put32(tail, 0x02014b50);
        Put16(tail, 20);
        Put16(tail, 20);
        Put16(tail, 0x0800);
        Put16(tail, c.method);
        Put16(tail, t);
        Put16(tail, d);
        Put32(tail, c.crc);
        Put32(tail, c.csize);
        Put32(tail, c.usize);
        Put16(tail, (uint16_t)c.name.size());
        Put16(tail, 0);
        Put16(tail, 0);
        Put16(tail, 0);
        Put16(tail, 0);
        Put32(tail, 0);
        Put32(tail, c.offset);
        tail += c.name;
    }
    Put32(tail, 0x06054b50);
    Put16(tail, 0);
    Put16(tail, 0);
    Put16(tail, (uint16_t)cd_.size());
    Put16(tail, (uint16_t)cd_.size());
    Put32(tail, (uint32_t)(tail.size() - 4));  // fixed below
    Put32(tail, (uint32_t)out_.size());
    Put16(tail, 0);
    // central directory size = everything before the EOCD record
    uint32_t cdSize = (uint32_t)(tail.size() - 22);
    size_t at = tail.size() - 22 + 12;
    tail[at] = (char)(cdSize & 0xFF);
    tail[at + 1] = (char)((cdSize >> 8) & 0xFF);
    tail[at + 2] = (char)((cdSize >> 16) & 0xFF);
    tail[at + 3] = (char)(cdSize >> 24);

    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    const std::string* parts[2] = {&out_, &tail};
    for (const std::string* part : parts) {
        size_t done = 0;
        while (ok && done < part->size()) {
            DWORD w = 0;
            DWORD want = (DWORD)std::min<size_t>(part->size() - done, 1 << 24);
            ok = WriteFile(h, part->data() + done, want, &w, nullptr) && w == want;
            done += w;
        }
    }
    CloseHandle(h);
    return ok;
}

}  // namespace zipx
