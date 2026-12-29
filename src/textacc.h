// The text of Doc, Slide and PDF for a screen reader that asks how it looks. An edit box of Windows can tell its text and
// where the cursor is, but not what is a heading or a link, so a screen reader cannot follow the user's own settings for
// them. Here a text box answers through UI Automation, Windows' interface for this: letters (whole ones, also of Indian
// scripts), words, lines, paragraphs, and of each piece its heading level, link, bold, italic, font, color and so on.
// The screen reader reads the text, and its own settings decide what it says of all this.
//
// NVDA uses the interface that it knows for a window by the name of the window's class, and for an edit box and a Rich
// Edit that is the old one. So the box gets a class with a name of its own (TextClass) when NVDA is running. For other
// screen readers everything stays as it was.
#pragma once
#include <windows.h>
#include <string>
#include <utility>
#include <vector>

struct TextFace {  // how letters look
    DWORD effects = 0;  // CFE_BOLD, CFE_ITALIC ...
    bool link = false;
    LONG color = -1;    // -1: the usual one
    std::wstring font;
    double size = 0;    // points
    int heading = 0;    // 1 to 9
    int align = 0;      // 0 left, 1 center, 2 right, 3 justified
    bool operator==(const TextFace& o) const { return effects == o.effects && link == o.link && color == o.color && font == o.font && size == o.size && heading == o.heading && align == o.align; }
};

// What the box shows. Every place is a character of Text(); a paragraph ends with \r or \n.
struct TextSource {
    virtual ~TextSource() {}
    virtual const std::wstring& Text() = 0;
    virtual void Selection(size_t& a, size_t& b) = 0;
    virtual void Select(size_t a, size_t b) = 0;
    virtual void Line(size_t at, size_t& a, size_t& b) = 0;                  // the line with this place; b: after its end
    virtual TextFace Face(size_t at, size_t to, size_t& end) = 0;           // end: where letters stop that look the same, at most to
    virtual std::vector<std::pair<size_t, size_t>> Links(size_t a, size_t b);  // those that touch [a, b]
    virtual std::wstring Mark(size_t paragraph) { return L""; }             // "• " or "3. " before the paragraph that begins here
    virtual bool ReadOnly() { return false; }
    virtual std::wstring Name() { return L""; }
    virtual POINT Where(size_t at) = 0;                                      // of the letter, in the window
    virtual size_t At(POINT p) = 0;
    virtual void Shown(size_t& a, size_t& b) { a = 0; b = Text().size(); }    // what is in the window; Text() can have more
};

const wchar_t* TextClass(const wchar_t* base);  // the class for a new box: base, or a copy of it with a name of its own
bool WantsTextClass(HWND box);                  // NVDA was started after the box was made: make it again
void SetTextSource(HWND box, TextSource* source);  // source stays the caller's
bool TextMessage(HWND box, UINT m, WPARAM w, LPARAM l, LRESULT& r);     // the box's messages come here first; true: answered
void TextSelectionMoved(HWND box);
void TextWasChanged(HWND box);

bool ReadsLooks(HWND box);  // the screen reader reads this box in the way above
bool WillReadLooks(HWND box);  // and will, once the box has the focus
// What it says of it: it asks only for what the user wants to hear. For the few places that the program reads itself
// (a cell of a table, a new page). Before it has read anything: what NVDA says when nothing was set.
void LooksKey(HWND box);  // before a key that makes it read
struct SaidLooks { bool letters, headings; };
SaidLooks LooksWanted(HWND box);

struct IRawElementProviderSimple;
IRawElementProviderSimple* TextElement(HWND box);  // for the self-test; the caller releases it
