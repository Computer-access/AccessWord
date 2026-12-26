// Minimal ZIP reader/writer with its own inflate and deflate (no external libraries).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

// Where an open document came from, when that is not a usual new file.
struct Origin {
    bool old = false;                        // .doc, .xls, .ppt: saving makes a new file
    bool web = false;                        // it called itself .xls and was a web page
    std::string password;                    // UTF-8; saving locks the file with it again
    std::vector<std::wstring> lost;          // what the old file had and this program cannot take
};

namespace zipx {

uint32_t Crc32(const void* data, size_t n, uint32_t crc = 0);
bool Inflate(const uint8_t* src, size_t srcLen, std::string& out, size_t expected);
std::string Deflate(const std::string& in);

struct Entry {
    std::string name;
    uint16_t method = 0;
    uint32_t crc = 0;
    uint32_t csize = 0, usize = 0;
    uint32_t offset = 0;   // offset of the local header
};

class Reader {
public:
    bool Open(const std::wstring& path);
    bool OpenData(std::string data);         // the bytes of such a file
    const std::vector<Entry>& Entries() const { return entries_; }
    const Entry* Find(const std::string& name) const;
    bool Read(const std::string& name, std::string& out) const;
    // Compressed bytes of an entry, for copying it unchanged into a new archive.
    bool RawData(const Entry& e, const uint8_t*& p) const;
private:
    std::string data_;
    std::vector<Entry> entries_;
};

class Writer {
public:
    void Add(const std::string& name, const std::string& data);
    void AddRaw(const Entry& e, const uint8_t* compressed);
    bool Save(const std::wstring& path) const;
    std::string Bytes() const { return out_ + Tail(); }
    std::string password;                    // UTF-8; when it is set, the file is locked with it as Office does
private:
    std::string Tail() const;
    struct Cd { std::string name; uint16_t method; uint32_t crc, csize, usize, offset; };
    void Header(const std::string& name, uint16_t method, uint32_t crc, uint32_t csize, uint32_t usize);
    std::string out_;
    std::vector<Cd> cd_;
};

}  // namespace zipx
