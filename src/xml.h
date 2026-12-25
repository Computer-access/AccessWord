// A small, fast XML pull tokenizer. Tokens keep byte offsets into the source, so the
// original XML of any element can be copied unchanged.
#pragma once
#include <string>
#include <string_view>
#include <vector>

struct XAttr {
    std::string_view name;
    std::string_view value;  // still escaped
};

struct XTok {
    enum Type { START, END, TEXT, END_OF_FILE } type = END_OF_FILE;
    std::string_view name;
    bool selfClose = false;
    size_t begin = 0, end = 0;  // [begin, end) of the token in the source
    std::vector<XAttr> attrs;
    std::string_view text;      // TEXT only, still escaped
    std::string_view Attr(std::string_view n) const {
        for (auto& a : attrs) if (a.name == n) return a.value;
        return {};
    }
    bool Has(std::string_view n) const {
        for (auto& a : attrs) if (a.name == n) return true;
        return false;
    }
};

class XmlReader {
public:
    XmlReader(const char* s, size_t n) : s_(s), n_(n) {}
    explicit XmlReader(const std::string& s) : s_(s.data()), n_(s.size()) {}
    bool Next(XTok& t);
    size_t Pos() const { return pos_; }
    void Seek(size_t p) { pos_ = p; }
    // Skip to the end of the element whose START token was just read; returns its end offset.
    size_t SkipElement(const XTok& start);
private:
    const char* s_;
    size_t n_;
    size_t pos_ = 0;
};

std::string XmlUnescape(std::string_view v);
std::string XmlEscape(const std::string& utf8, bool attr = false);
std::wstring Utf8ToWide(std::string_view s);
std::string WideToUtf8(const std::wstring& w);
std::string XmlEscapeW(const std::wstring& w, bool attr = false);
// Text content of all <tag> elements (for example "a:t") inside an XML fragment.
std::wstring CollectText(std::string_view xml, std::string_view tag);
int ToInt(std::string_view v, int def = 0);
