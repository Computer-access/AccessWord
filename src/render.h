// Showing a page in the Rich Edit control (as RTF) and reading the edited page back.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

#include "model.h"

struct Marker {
    std::wstring text;
    RunKind kind;
    int ref;
};

struct LinkInfo {
    std::wstring text, url;
    uint8_t flags;
    uint32_t color;
};

struct RenderMap {
    std::vector<Marker> markers;
    std::vector<LinkInfo> links;
    bool endsWithTable = false;
};

struct RenderOptions {
    std::wstring font = L"Nirmala UI";
    int halfPts = 24;
    bool exportMode = false;  // real RTF footnotes, no protected markers
    bool noteMarks = false;   // export: notes as marks like [1], for pasting in Doc
    bool onlyHardBreaks = false;  // export: page breaks only where the author put them (for the clipboard)
};

const uint32_t kLinkColor = 0x0563C1;  // RGB

int HeadingHalfPts(int level, int normal);
std::string RenderRtf(const Document& d, int b0, int b1, const Numbers& nums, const RenderOptions& o, RenderMap& map);
std::vector<Block> ReadBack(HWND rich, Document& d, const RenderMap& map, const RenderOptions& o);
bool SameBlock(const Block& a, const Block& b, int normalHalfPts);
bool SameCell(const std::vector<Para>& a, const std::vector<Para>& b, int normalHalfPts);
void StreamInRtf(HWND rich, const std::string& rtf, bool selection);
std::string StreamOutRtf(HWND rich);
std::wstring RawText(HWND rich);  // text with table marks (U+FFF9, U+0007, U+FFFB)
// Around a message that can change the text or the look of the editor. While it runs, and until the next one, nothing old is used.
struct TextMayChange { explicit TextMayChange(HWND box); ~TextMayChange(); };
unsigned long TextVersion();  // the same number: nothing has changed. 0: something is being changed
std::wstring PlainBlockText(const Document& d, const Block& b, const Numbers& n);
