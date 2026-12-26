// The older kind of Office files (.doc, .xls, .ppt of Office 97 to 2003). Each is turned into the parts of
// the newer kind in memory, and the editors open those. The old file itself is never changed.
// Nothing here uses Windows.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace old {

// The container around them: a small file system in one file (OLE compound file).
class Store {
public:
    bool Open(std::string data);                                     // false: not such a file, or damaged
    bool Read(const std::string& path, std::string& out) const;      // "WordDocument", "ObjectPool/_123/\1Ole"
    bool Has(const std::string& path) const;
    std::vector<std::string> Names(const std::string& folder = "") const;  // what stands in a folder
private:
    struct Item { std::string name; int type = 0; uint32_t start = 0; uint64_t size = 0; uint32_t left = ~0u, right = ~0u, child = ~0u; };
    std::string Chain(uint32_t start, uint64_t size, bool mini) const;
    void Walk(uint32_t id, const std::string& folder, int depth);
    std::string data_, mini_;
    std::vector<uint32_t> fat_, miniFat_;
    std::vector<Item> items_;
    std::map<std::string, uint32_t> paths_;                          // small letters
    int shift_ = 9, miniShift_ = 6;
    uint32_t cutoff_ = 4096;
    std::vector<char> seen_;
};

// What came out: the parts of a .docx, .xlsx or .pptx, and what could not come along, in words for the user.
struct Result {
    std::vector<std::pair<std::string, std::string>> parts;
    std::vector<std::string> lost;       // "2 embedded sound files"
    std::string error;                   // "" when it went well
    bool password = false;               // it is locked with one, or the given one is wrong
    void Add(const std::string& name, std::string data) { parts.push_back({name, std::move(data)}); }
    void Lose(const std::string& what) { for (auto& l : lost) if (l == what) return; lost.push_back(what); }
};
bool FromXls(const Store& f, const std::string& password, Result& r);  // xlsfile.cpp
bool FromDoc(const Store& f, const std::string& password, Result& r);  // docfile.cpp
bool FromPpt(const Store& f, const std::string& password, Result& r);  // pptfile.cpp

// The key of the older encryptions (RC4), from the block with the salt and the check value. "" when the password is wrong.
class Lock {
public:
    bool Set(const std::string& info, const std::string& password);  // info: the bytes after the version, or the whole header
    bool known = false;                                              // a kind of lock this program can open
    std::string Block(uint32_t n) const;                             // the key of block n
    static void Rc4(const std::string& key, char* p, size_t n);
private:
    bool capi_ = false;
    int bits_ = 40;
    std::string base_;
};

// A new Office file with a password (.docx, .xlsx, .pptx): inside is the usual file. wrong: the password is not right.
bool OpenLocked(const Store& f, const std::string& password, std::string& file, bool& wrong);
std::string Seal(const std::string& file, const std::string& password);  // the way back: the file locked with a password (AES-256)
std::string Sha1(const std::string& s);
std::string To16(const std::string& utf8);                            // UTF-16, as passwords are counted

// Reading little-endian numbers without ever leaving the data.
struct Bytes {
    const std::string* s;
    size_t from = 0, end = 0;
    Bytes(const std::string& d) : s(&d), end(d.size()) {}
    Bytes(const std::string& d, size_t a, size_t n) : s(&d), from(a < d.size() ? a : d.size()), end(a < d.size() ? (n < d.size() - a ? a + n : d.size()) : d.size()) {}
    size_t size() const { return end - from; }
    uint8_t U8(size_t i) const { return i < size() ? (uint8_t)(*s)[from + i] : 0; }
    uint16_t U16(size_t i) const { return (uint16_t)(U8(i) | U8(i + 1) << 8); }
    uint32_t U32(size_t i) const { return U16(i) | (uint32_t)U16(i + 2) << 16; }
    int16_t I16(size_t i) const { return (int16_t)U16(i); }
    int32_t I32(size_t i) const { return (int32_t)U32(i); }
    double F64(size_t i) const;
    std::string Str(size_t i, size_t n) const { return i < size() ? s->substr(from + i, n < size() - i ? n : size() - i) : std::string(); }
    Bytes Part(size_t i, size_t n) const { return Bytes(*s, i < size() ? from + i : end, i < size() ? (n < size() - i ? n : size() - i) : 0); }
};

void Utf8(std::string& o, uint32_t c);                                // adds one character; half pairs become U+FFFD
std::string From16(const Bytes& b, size_t at, size_t chars);          // UTF-16 to UTF-8, bad pairs replaced
std::string FromCode(const std::string& s, int codepage);             // text of an older code page; 1252 when it is not known
std::string Clean(const std::string& utf8);                           // without the signs XML does not allow
std::string Esc(const std::string& utf8);                             // for text and attributes, cleaned
std::string N(long long v);
std::string Real(double v);
std::string Hex6(uint32_t rgb);                                       // red first
uint32_t SignOf(const std::string& font, uint32_t c);                  // a letter of Symbol or Wingdings as the sign it shows; 0 when not known
std::string CoreOf(const Store& f);                                   // docProps/core.xml: title and writer; "" when there are none
bool FromWeb(const std::string& data, Result& r);                     // webfile.cpp: a web page or an XML file that calls itself .xls
std::string WebText(const std::string& data);                         // the words of a web page, a line for each paragraph; UTF-8

// Pictures and shapes of Office files (OfficeArt).
struct Picture { std::string ext, type, data; int w = 0, h = 0; };    // "png", "image/png"; the size in points when it is known
struct ArtRec { int ver = 0, inst = 0, type = 0; size_t at = 0, len = 0; };  // at: where its data begin
bool NextArt(const Bytes& b, size_t& pos, ArtRec& r);                 // reads one header and steps over the record
bool ReadBlip(const Bytes& b, Picture& p);                            // a picture record with its header
bool ReadBse(const Bytes& b, const std::string& delay, Picture& p);   // an entry of the picture table; its picture may stand elsewhere
struct Props {                                                        // of a shape
    std::map<int, uint32_t> v;
    std::map<int, std::string> data;
    void Read(const Bytes& b, int count);
    bool Has(int id) const { return v.count(id) > 0; }
    uint32_t Get(int id, uint32_t def = 0) const { auto i = v.find(id); return i == v.end() ? def : i->second; }
    std::string Text(int id) const { auto i = data.find(id); return i == data.end() ? std::string() : From16(Bytes(i->second), 0, i->second.size() / 2); }
    bool Flag(int group, int bit, bool def) const;                    // the yes-no properties at the end of a group
};
const char* ShapeName(int type);                                      // "rect", "ellipse" ... for a:prstGeom

}  // namespace old
