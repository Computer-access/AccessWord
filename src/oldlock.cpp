// Office files with a password: the older ways (RC4) and the way of .docx, .xlsx and .pptx (AES).
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <random>

#include "oldfile.h"
#include "pdffile.h"
#include "xml.h"

namespace old {

std::string To16(const std::string& t) {
    std::string o;
    auto put = [&](uint32_t c) { o += (char)c; o += (char)(c >> 8); };
    for (size_t i = 0; i < t.size();) {
        unsigned char c = t[i];
        int n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        uint32_t v = n == 0 ? c : c & (0x3F >> n);
        for (++i; n && i < t.size(); --n, ++i) v = v << 6 | (t[i] & 0x3F);
        if (v >= 0x10000) { v -= 0x10000; put(0xD800 + (v >> 10)); put(0xDC00 + (v & 1023)); } else put(v);
    }
    return o;
}
static uint32_t Rol(uint32_t x, int n) { return x << n | x >> (32 - n); }
std::string Sha1(const std::string& in) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
    std::string m = in + '\x80';
    while (m.size() % 64 != 56) m += '\0';
    uint64_t bits = (uint64_t)in.size() * 8;
    for (int i = 7; i >= 0; --i) m += (char)(bits >> (8 * i));
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t w[80], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 16; ++i) w[i] = (uint32_t)(uint8_t)m[o + i * 4] << 24 | (uint8_t)m[o + i * 4 + 1] << 16 | (uint8_t)m[o + i * 4 + 2] << 8 | (uint8_t)m[o + i * 4 + 3];
        for (int i = 16; i < 80; ++i) w[i] = Rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        for (int i = 0; i < 80; ++i) {
            uint32_t f = i < 20 ? (b & c) | (~b & d) : i < 40 ? b ^ c ^ d : i < 60 ? (b & c) | (b & d) | (c & d) : b ^ c ^ d;
            uint32_t k = i < 20 ? 0x5A827999 : i < 40 ? 0x6ED9EBA1 : i < 60 ? 0x8F1BBCDC : 0xCA62C1D6;
            uint32_t t = Rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = Rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string r;
    for (uint32_t x : h) for (int i = 3; i >= 0; --i) r += (char)(x >> (8 * i));
    return r;
}
static std::string Num(uint32_t n) { std::string s; for (int i = 0; i < 4; ++i) s += (char)(n >> (8 * i)); return s; }

// ---------------------------------------------------------------- the older ways
void Lock::Rc4(const std::string& key, char* p, size_t n) {
    std::string o = pdf::Rc4(key, std::string(p, n));
    memcpy(p, o.data(), n);
}
std::string Lock::Block(uint32_t n) const {
    if (capi_) {
        std::string k = Sha1(base_ + Num(n)).substr(0, bits_ / 8);
        if (bits_ == 40) k.resize(16, '\0');
        return k;
    }
    return pdf::Md5(base_ + Num(n));
}
bool Lock::Set(const std::string& info, const std::string& password) {
    Bytes b(info);
    known = false;
    int major = b.U16(0), minor = b.U16(2);
    std::string pw = To16(password), salt, check, hash;
    if (major == 1 && minor == 1) {
        known = true;
        capi_ = false;
        salt = b.Str(4, 16);
        check = b.Str(20, 16);
        hash = b.Str(36, 16);
        std::string five = pdf::Md5(pw).substr(0, 5), all;
        for (int i = 0; i < 16; ++i) all += five + salt;
        base_ = pdf::Md5(all).substr(0, 5);
    } else if ((major == 2 || major == 3 || major == 4) && minor == 2) {
        size_t n = b.U32(8);
        Bytes h = b.Part(12, n), v = b.Part(12 + n, b.size());
        if (h.U32(8) != 0x6801) return false;
        known = true;
        capi_ = true;
        bits_ = h.U32(16) ? (int)h.U32(16) : 40;
        if (bits_ < 40 || bits_ > 128) { known = false; return false; }
        salt = v.Str(4, 16);
        check = v.Str(20, 16);
        hash = v.Str(40, 20);
        base_ = Sha1(salt + pw);
    } else return false;
    std::string both = check + hash;
    if (both.size() < 32) return false;
    Rc4(Block(0), &both[0], both.size());
    std::string is = capi_ ? Sha1(both.substr(0, 16)) : pdf::Md5(both.substr(0, 16));
    return both.substr(16) == is;
}

// ---------------------------------------------------------------- .docx, .xlsx, .pptx
static std::string From64(std::string_view s) {
    std::string o;
    uint32_t v = 0;
    int n = 0;
    for (char c : s) {
        int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '+' ? 62 : c == '/' ? 63 : -1;
        if (d < 0) continue;
        v = v << 6 | (uint32_t)d;
        if (++n == 4) { o += (char)(v >> 16); o += (char)(v >> 8); o += (char)v; n = 0; v = 0; }
    }
    if (n == 3) { o += (char)(v >> 10); o += (char)(v >> 2); }
    if (n == 2) o += (char)(v >> 4);
    return o;
}
static std::string Hash(std::string_view name, const std::string& s) { return name == "SHA512" ? pdf::Sha512(s) : name == "SHA384" ? pdf::Sha384(s) : name == "SHA256" ? pdf::Sha256(s) : Sha1(s); }

bool OpenLocked(const Store& f, const std::string& password, std::string& file, bool& wrong) {
    wrong = false;
    std::string info, pack;
    if (!f.Read("EncryptionInfo", info) || !f.Read("EncryptedPackage", pack) || pack.size() < 8) return false;
    Bytes b(info);
    size_t size = Bytes(pack).U32(0);
    std::string pw = To16(password);
    int major = b.U16(0), minor = b.U16(2);
    if (major == 4 && minor == 4) {
        std::string x = info.substr(8), dataSalt, keySalt, verIn, verHash, keyValue;
        std::string dataAlg, keyAlg, chain;
        int spin = 0, dataBits = 0, keyBits = 0, dataHash = 0;
        XmlReader r(x);
        XTok t;
        while (r.Next(t)) {
            if (t.type != XTok::START) continue;
            size_t c = t.name.find(':');
            std::string_view n = c == std::string_view::npos ? t.name : t.name.substr(c + 1);
            if (n == "keyData") { dataSalt = From64(t.Attr("saltValue")); dataAlg = std::string(t.Attr("hashAlgorithm")); dataBits = ToInt(t.Attr("keyBits")); dataHash = ToInt(t.Attr("hashSize")); chain = std::string(t.Attr("cipherChaining")); if (t.Attr("cipherAlgorithm") != "AES") return false; }
            if (n == "encryptedKey" && t.Has("spinCount")) {
                spin = ToInt(t.Attr("spinCount"));
                keySalt = From64(t.Attr("saltValue"));
                keyAlg = std::string(t.Attr("hashAlgorithm"));
                keyBits = ToInt(t.Attr("keyBits"));
                verIn = From64(t.Attr("encryptedVerifierHashInput"));
                verHash = From64(t.Attr("encryptedVerifierHashValue"));
                keyValue = From64(t.Attr("encryptedKeyValue"));
            }
        }
        (void)dataHash;
        if (chain != "ChainingModeCBC" || dataSalt.size() < 16 || keySalt.size() < 16 || spin < 0 || spin > 10000000 || (keyBits != 128 && keyBits != 192 && keyBits != 256) || (dataBits != 128 && dataBits != 192 && dataBits != 256)) return false;
        std::string h = Hash(keyAlg, keySalt + pw);
        for (int i = 0; i < spin; ++i) h = Hash(keyAlg, Num((uint32_t)i) + h);
        auto key = [&](const char* block) { std::string k = Hash(keyAlg, h + std::string(block, 8)); k.resize(keyBits / 8, '\x36'); return k; };
        std::string iv = keySalt.substr(0, 16);
        std::string in = pdf::AesCbc(key("\xfe\xa7\xd2\x76\x3b\x4b\x9e\x79"), iv, verIn), is = pdf::AesCbc(key("\xd7\xaa\x0f\x6d\x30\x61\x34\x4e"), iv, verHash);
        in.resize(std::min(in.size(), keySalt.size()));
        std::string want = Hash(keyAlg, in);
        if (is.size() < want.size() || is.compare(0, want.size(), want) != 0) { wrong = true; return false; }
        std::string secret = pdf::AesCbc(key("\x14\x6e\x0b\xe7\xab\xac\xd0\xd6"), iv, keyValue);
        if (secret.size() < (size_t)dataBits / 8) return false;
        secret.resize(dataBits / 8);
        file.clear();
        file.reserve(pack.size());
        for (size_t p = 8, n = 0; p < pack.size(); p += 4096, ++n) {
            std::string v = Hash(dataAlg, dataSalt + Num((uint32_t)n));
            v.resize(16, '\x36');
            file += pdf::AesCbc(secret, v, pack.substr(p, 4096));
        }
    } else if (minor == 2 && major >= 2 && major <= 4) {
        size_t n = b.U32(8);
        Bytes h = b.Part(12, n), v = b.Part(12 + n, b.size());
        int alg = (int)h.U32(8), bits = (int)h.U32(16);
        if (alg != 0x660E && alg != 0x660F && alg != 0x6610) return false;
        if (bits != 128 && bits != 192 && bits != 256) return false;
        std::string k = Sha1(v.Str(4, 16) + pw);
        for (uint32_t i = 0; i < 50000; ++i) k = Sha1(Num(i) + k);
        k = Sha1(k + Num(0));
        std::string a(64, '\x36'), c(64, '\x5c');
        for (size_t i = 0; i < k.size(); ++i) { a[i] = (char)(a[i] ^ k[i]); c[i] = (char)(c[i] ^ k[i]); }
        std::string secret = (Sha1(a) + Sha1(c)).substr(0, bits / 8);
        auto plain = [&](const std::string& s) {  // each block by itself: the chain is taken off again
            std::string o = pdf::AesCbc(secret, std::string(16, '\0'), s);
            for (size_t i = 16; i < o.size(); ++i) o[i] = (char)(o[i] ^ s[i - 16]);
            return o;
        };
        if (Sha1(plain(v.Str(20, 16))) != plain(v.Str(40, 32)).substr(0, 20)) { wrong = true; return false; }
        file = plain(pack.substr(8));
    } else return false;
    if (file.size() > size) file.resize(size);
    return file.compare(0, 2, "PK") == 0;
}


// ---------------------------------------------------------------- locking
static std::string To64(const std::string& s) {
    static const char* k = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string o;
    for (size_t i = 0; i < s.size(); i += 3) {
        uint32_t v = (uint32_t)(uint8_t)s[i] << 16 | (i + 1 < s.size() ? (uint32_t)(uint8_t)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (uint8_t)s[i + 2] : 0);
        o += k[v >> 18]; o += k[v >> 12 & 63]; o += i + 1 < s.size() ? k[v >> 6 & 63] : '='; o += i + 2 < s.size() ? k[v & 63] : '=';
    }
    return o;
}
static std::string Dice(size_t n) { std::random_device d; std::string s; while (s.size() < n) s += Num(d()); s.resize(n); return s; }

namespace {
struct Node { std::string name, data; bool folder = false; std::vector<Node> kids; };
struct Item { std::string name, data; int type = 2; uint32_t left = ~0u, right = ~0u, child = ~0u, start = 0xFFFFFFFE; };
uint32_t Lay(std::vector<Item>& v, const std::vector<Node>& kids) {  // the things of a folder, as a balanced tree
    std::vector<uint32_t> ids;
    for (auto& k : kids) { ids.push_back((uint32_t)v.size()); Item i; i.name = To16(k.name); i.data = k.data; i.type = k.folder ? 1 : 2; v.push_back(i); if (k.folder) { uint32_t c = Lay(v, k.kids); v[ids.back()].child = c; } }
    auto up = [](std::string s) { for (size_t i = 0; i < s.size(); i += 2) if (!s[i + 1] && s[i] >= 'a' && s[i] <= 'z') s[i] = (char)(s[i] - 32); return s; };
    std::sort(ids.begin(), ids.end(), [&](uint32_t a, uint32_t b) { std::string x = up(v[a].name), y = up(v[b].name); return x.size() != y.size() ? x.size() < y.size() : x < y; });
    struct T { static uint32_t Go(std::vector<Item>& v, const std::vector<uint32_t>& ids, size_t a, size_t b) { if (a >= b) return ~0u; size_t m = (a + b) / 2; uint32_t l = Go(v, ids, a, m), r = Go(v, ids, m + 1, b); v[ids[m]].left = l; v[ids[m]].right = r; return ids[m]; } };
    return T::Go(v, ids, 0, ids.size());
}
}  // namespace
static std::string Pack(const std::vector<Node>& top) {  // the container (OLE compound file)
    std::vector<Item> v(1);
    v[0].name = To16("Root Entry");
    v[0].type = 5;
    uint32_t first = Lay(v, top);
    v[0].child = first;
    std::string mini, body;
    std::vector<uint32_t> miniFat, fat;
    auto place = [&](const std::string& d) {
        if (d.empty()) return 0xFFFFFFFEu;
        uint32_t at = (uint32_t)fat.size(), n = (uint32_t)((d.size() + 511) / 512);
        for (uint32_t i = 0; i < n; ++i) fat.push_back(i + 1 < n ? at + i + 1 : 0xFFFFFFFE);
        body += d;
        body.resize((body.size() + 511) / 512 * 512, '\0');
        return at;
    };
    for (auto& i : v) {
        if (i.type != 2 || i.data.empty()) continue;
        if (i.data.size() >= 4096) { i.start = place(i.data); continue; }
        i.start = (uint32_t)miniFat.size();
        uint32_t n = (uint32_t)((i.data.size() + 63) / 64);
        for (uint32_t k = 0; k < n; ++k) miniFat.push_back(k + 1 < n ? i.start + k + 1 : 0xFFFFFFFE);
        mini += i.data;
        mini.resize((mini.size() + 63) / 64 * 64, '\0');
    }
    v[0].data = mini;
    v[0].start = place(mini);
    std::string mf;
    for (uint32_t x : miniFat) mf += Num(x);
    while (mf.size() % 512) mf += '\xFF';
    uint32_t miniAt = place(mf), miniCount = (uint32_t)(mf.size() / 512);
    std::string dir;
    for (auto& i : v) {
        std::string e = i.name.substr(0, 62);
        size_t len = e.size() + 2;
        e.resize(64, '\0');
        e += (char)len; e += '\0'; e += (char)i.type; e += '\1';
        e += Num(i.left) + Num(i.right) + Num(i.child) + std::string(16 + 4 + 16, '\0') + Num(i.type == 1 ? 0 : i.start) + Num((uint32_t)i.data.size()) + Num(0);
        dir += e;
    }
    while (dir.size() % 512) { std::string e(64, '\0'); e += std::string(4, '\0'); e += Num(~0u) + Num(~0u) + Num(~0u); e.resize(128, '\0'); dir += e; }
    uint32_t dirAt = place(dir);
    // the table of sectors holds itself, and beyond 109 sectors its own list
    uint32_t n = 0, x = 0;
    for (;;) { uint32_t all = (uint32_t)fat.size() + n + x, need = (all + 127) / 128, more = need > 109 ? (need - 109 + 126) / 127 : 0; if (need == n && more == x) break; n = need; x = more; }
    uint32_t fatAt = (uint32_t)fat.size(), listAt = fatAt + n;
    for (uint32_t i = 0; i < n; ++i) fat.push_back(0xFFFFFFFD);
    for (uint32_t i = 0; i < x; ++i) fat.push_back(0xFFFFFFFC);
    while (fat.size() < (size_t)n * 128) fat.push_back(0xFFFFFFFF);
    std::string h("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1", 8);
    h += std::string(16, '\0') + std::string("\x3E\0\x03\0\xFE\xFF\x09\0\x06\0", 10) + std::string(6 + 4, '\0');
    h += Num(n) + Num(dirAt) + Num(0) + Num(4096) + Num(miniCount ? miniAt : 0xFFFFFFFE) + Num(miniCount) + Num(x ? listAt : 0xFFFFFFFE) + Num(x);
    for (uint32_t i = 0; i < 109; ++i) h += Num(i < n ? fatAt + i : 0xFFFFFFFF);
    std::string out = h + body;
    for (uint32_t s : fat) out += Num(s);
    for (uint32_t i = 0; i < x; ++i) { for (uint32_t k = 0; k < 127; ++k) { uint32_t q = 109 + i * 127 + k; out += Num(q < n ? fatAt + q : 0xFFFFFFFF); } out += Num(i + 1 < x ? listAt + i + 1 : 0xFFFFFFFE); }
    return out;
}
std::string Seal(const std::string& file, const std::string& password) {
    if (file.size() > 0x7FF00000) return "";
    const int spin = 100000;
    std::string pw = To16(password), dataSalt = Dice(16), keySalt = Dice(16), secret = Dice(32), check = Dice(16);
    std::string h = pdf::Sha512(keySalt + pw);
    for (int i = 0; i < spin; ++i) h = pdf::Sha512(Num((uint32_t)i) + h);
    auto key = [&](const char* block) { return pdf::Sha512(h + std::string(block, 8)).substr(0, 32); };
    std::string verIn = pdf::AesCbcEncrypt(key("\xfe\xa7\xd2\x76\x3b\x4b\x9e\x79"), keySalt, check);
    std::string verHash = pdf::AesCbcEncrypt(key("\xd7\xaa\x0f\x6d\x30\x61\x34\x4e"), keySalt, pdf::Sha512(check));
    std::string keyValue = pdf::AesCbcEncrypt(key("\x14\x6e\x0b\xe7\xab\xac\xd0\xd6"), keySalt, secret);
    std::string pack = Num((uint32_t)file.size()) + Num(0);
    pack.reserve(file.size() + 64);
    for (size_t p = 0, n = 0; p < file.size(); p += 4096, ++n) {
        std::string part = file.substr(p, 4096);
        part.resize((part.size() + 15) / 16 * 16, '\0');
        pack += pdf::AesCbcEncrypt(secret, pdf::Sha512(dataSalt + Num((uint32_t)n)).substr(0, 16), part);
    }
    // so that Office sees when somebody changed the file
    std::string hk = Dice(64), a(128, '\x36'), c(128, '\x5c');
    for (size_t i = 0; i < 64; ++i) { a[i] = (char)(a[i] ^ hk[i]); c[i] = (char)(c[i] ^ hk[i]); }
    std::string mac = pdf::Sha512(c + pdf::Sha512(a + pack));
    auto iv = [&](const char* block) { return pdf::Sha512(dataSalt + std::string(block, 8)).substr(0, 16); };
    std::string macKey = pdf::AesCbcEncrypt(secret, iv("\x5f\xb2\xad\x01\x0c\xb9\xe1\xf6"), hk), macVal = pdf::AesCbcEncrypt(secret, iv("\xa0\x67\x7f\x02\xb2\x2c\x84\x33"), mac);
    const std::string kind = "saltSize=\"16\" blockSize=\"16\" keyBits=\"256\" hashSize=\"64\" cipherAlgorithm=\"AES\" cipherChaining=\"ChainingModeCBC\" hashAlgorithm=\"SHA512\" saltValue=\"";
    std::string xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<encryption xmlns=\"http://schemas.microsoft.com/office/2006/encryption\" xmlns:p=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\"><keyData " + kind + To64(dataSalt) + "\"/><dataIntegrity encryptedHmacKey=\"" + To64(macKey) + "\" encryptedHmacValue=\"" + To64(macVal) +
        "\"/><keyEncryptors><keyEncryptor uri=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\"><p:encryptedKey spinCount=\"" + N(spin) + "\" " + kind + To64(keySalt) + "\" encryptedVerifierHashInput=\"" + To64(verIn) + "\" encryptedVerifierHashValue=\"" + To64(verHash) + "\" encryptedKeyValue=\"" + To64(keyValue) + "\"/></keyEncryptor></keyEncryptors></encryption>";
    std::string info = std::string("\4\0\4\0\x40\0\0\0", 8) + xml;
    auto text = [](const std::string& t) { std::string u = To16(t), o = Num((uint32_t)u.size()) + u; while (o.size() % 4) o += '\0'; return o; };
    std::string one = std::string("\1\0\0\0", 4), id = text("{FF9A3F03-56EF-4613-BDD5-5A41C1D07246}");
    std::string entry = Num(1) + Num(0) + text("EncryptedPackage") + text("StrongEncryptionDataSpace");
    Node spaces{"\6DataSpaces", "", true, {
        {"Version", text("Microsoft.Container.DataSpaces") + one + one + one, false, {}},
        {"DataSpaceMap", Num(8) + Num(1) + Num((uint32_t)entry.size() + 4) + entry, false, {}},
        {"DataSpaceInfo", "", true, {{"StrongEncryptionDataSpace", Num(8) + Num(1) + text("StrongEncryptionTransform"), false, {}}}},
        {"TransformInfo", "", true, {{"StrongEncryptionTransform", "", true, {{"\6Primary", Num(8 + (uint32_t)id.size()) + Num(1) + id + text("Microsoft.Container.EncryptionTransform") + one + one + one + Num(0) + Num(0) + Num(0) + Num(4), false, {}}}}}},
    }};
    return Pack({{"EncryptionInfo", info, false, {}}, {"EncryptedPackage", pack, false, {}}, spaces});
}

}  // namespace old
