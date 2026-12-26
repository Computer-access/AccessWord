// A PDF file as its objects: finding them (also in a damaged file), unpacking and decrypting them. It uses nothing of
// Windows, so what Windows changes does not touch the reading of PDF files, and it can be tested on any computer.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace pdf {

enum Type : uint8_t { T_NULL, T_BOOL, T_INT, T_REAL, T_STR, T_NAME, T_ARRAY, T_DICT, T_STREAM, T_REF, T_WORD, T_END };

struct Val;
typedef std::vector<Val> Array;
typedef std::map<std::string, Val> Dict;

struct Val {
    Type t = T_NULL;
    double n = 0;                    // number, 0/1, object number of a reference
    int gen = 0;
    std::string s;                   // string, name without "/", operator
    std::shared_ptr<Array> a;
    std::shared_ptr<Dict> d;         // also of a stream
    size_t at = 0, len = 0;          // the bytes of a stream in the file
    int num = 0, ngen = 0;           // the object it is, for decrypting
    std::shared_ptr<std::string> own;  // bytes of a stream that are not in the file

    bool IsNum() const { return t == T_INT || t == T_REAL; }
    bool Is(const char* name) const { return t == T_NAME && s == name; }
    bool HasDict() const { return (t == T_DICT || t == T_STREAM) && d; }
    int Int(int def = 0) const;
};

class Lexer {
public:
    Lexer(const char* p, size_t n, size_t at = 0) : p_(p), n_(n), i(at) {}
    Val Next(int depth = 0);         // a whole object, an operator (T_WORD) or T_END
    void Space();
    size_t Pos() const { return i; }
    void Seek(size_t at) { i = at; }
    bool refs = true;                // "3 0 R" is a reference (not in the content of a page)
private:
    Val Number();
    void String(Val& v);
    void Hex(Val& v);
    void Name(std::string& s);
    const char* p_;
    size_t n_;
    size_t i;
};

enum OpenResult { OPEN_OK, OPEN_BAD, OPEN_PASSWORD, OPEN_UNKNOWN_LOCK };

class File {
public:
    OpenResult Open(std::string data, const std::string& password = "");   // the password in UTF-8
    OpenResult Unlock(const std::string& password);
    const Val& Get(int num);                      // an object by its number
    const Val& R(const Val& v);                   // v, or what it refers to
    const Val& Key(const Val& dict, const char* name);  // the resolved entry, or null
    std::string Data(const Val& stream, bool* whole = nullptr);  // unpacked. Images stay packed: ""
    std::wstring Text(const Val& str);            // a text string (title, bookmark, description)
    const Dict& Trailer() const { return trailer_; }
    const Val& Root();
    bool locked = false;                          // it is encrypted
    bool owner = false;                           // opened with the owner's password
    bool MayCopy() const { return !locked || owner || (perms_ & 16); }
    bool repaired = false;
    size_t Size() const { return data_.size(); }
    int Count() const { return max_ + 1; }
    std::string version;

private:
    struct Where { char kind = 0; size_t at = 0; int gen = 0; };  // kind 1: in the file, 2: in object stream "at", number gen
    bool ReadXref(size_t at, std::vector<size_t>& seen);
    void Rebuild();
    Val Load(int num, const Where& w);
    Val ObjectAt(size_t at, int num, int* found);
    void Decrypt(Val& v, int num, int gen, int depth = 0);
    std::string DecryptBytes(const std::string& s, int num, int gen, bool stream);
    bool TryPassword(const std::string& pw);

    std::string data_;
    std::unordered_map<int, Where> where_;
    std::unordered_map<int, Val> cache_;
    std::vector<std::unordered_map<int, Val>> before_;   // of the time before a repair: somebody may still look at them
    void Forget() { before_.push_back(std::move(cache_)); cache_.clear(); packs_.clear(); }
    std::unordered_map<int, char> busy_;
    struct Pack { std::string data; std::vector<std::pair<int, size_t>> at; };
    std::map<int, std::shared_ptr<Pack>> packs_;
    Dict trailer_;
    int max_ = 0;
    bool rebuilt_ = false;
    // encryption
    std::string key_;
    int V_ = 0, rev_ = 0;
    int perms_ = -1;
    enum Method { M_NONE, M_RC4, M_AES128, M_AES256 } strM_ = M_RC4, stmM_ = M_RC4;
    int encNum_ = 0;
    bool plainMeta_ = false;
};

void AddCp(std::wstring& s, uint32_t cp);          // one code point, as wchar_t needs it
std::wstring Utf16Be(const std::string& s, size_t from = 0);
bool InflateSome(const char* p, size_t n, std::string& out, size_t limit);  // zlib data, also when it is cut off
std::string Md5(const std::string& s);
// the ways of locking files; also for Office files with a password (oldlock.cpp)
std::string Rc4(const std::string& key, std::string v);
std::string AesCbc(const std::string& key, const std::string& iv, const std::string& in, size_t from = 0);
std::string AesCbcEncrypt(const std::string& key, const std::string& iv, const std::string& in);
std::string Sha256(const std::string& s);
std::string Sha384(const std::string& s);
std::string Sha512(const std::string& s);
extern const uint16_t kPdfDoc[32 + 16 + 17];       // PDFDocEncoding, where it is not Latin-1

}  // namespace pdf
