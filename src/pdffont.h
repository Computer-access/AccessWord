// The fonts of a PDF file: which letters a code means, and how wide it is.
#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#include "pdffile.h"

namespace pdf {

// A table from codes to letters, or to the numbers of glyphs (CIDs)
struct CMap {
    struct Range { uint32_t lo, hi; int bytes; uint32_t to; };
    std::vector<Range> space, cids;
    std::unordered_map<uint32_t, std::wstring> text;
    std::vector<std::pair<Range, std::wstring>> textRanges;
    bool identity = false, utf16 = false, vertical = false;
    void Read(File& f, const std::string& data, int depth = 0);
    const std::wstring* Text(uint32_t code, std::wstring& room) const;
    int Cid(uint32_t code) const;
};

struct Font {
    int number = 0;
    std::string name;
    bool type0 = false, type3 = false, bold = false, italic = false, vertical = false, noLetters = false;
    double scale = 0.001;           // of a width
    double up = 0.8, down = -0.2;
    std::vector<double> widths;     // of simple fonts, by code
    std::unordered_map<int, double> cidWidths;
    double other = 0;               // width of the rest
    std::vector<std::wstring> letters;  // of simple fonts
    bool hasToUnicode = false;
    CMap toUnicode, encoding;
    std::unordered_map<int, uint32_t> glyphLetters;  // glyph number to letter, from the font itself
    std::string cidToGid;
    Val procs, matrix, resources;

    struct Code { uint32_t code; int bytes; std::wstring text; double width; bool known; };
    // the codes of a string of the page
    void Read(const std::string& s, std::vector<Code>& out) const;

    // How this font gives Indian letters: in the order they are written on the page, or in the order of the language
    struct Habit { int firstMatra = 0, matra = 0; std::unordered_map<uint32_t, std::pair<int, int>> ra; } habit;
};

std::shared_ptr<Font> LoadFont(File& f, const Val& dict);
uint32_t LetterOfName(const std::string& glyph);   // "eacute", "uni0C95"; 0 when it is not known

extern const char kGlyphNames[];
extern const char kCffNames[];
extern const uint16_t kStandard[256], kMacRoman[256], kWinAnsi[256], kSymbol[256], kHelvetica[95], kTimes[95];

}  // namespace pdf
