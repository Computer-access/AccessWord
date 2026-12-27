// How text looks, in the words a screen reader user hears: headings, links, bold ... For Doc, Slide and PDF.
#pragma once
#include <windows.h>
#include <functional>
#include <string>

extern const DWORD kSaidLooks;  // the effects that have a word
struct LetterLook {
    DWORD effects = 0;  // CFE_BOLD ... as far as they are said
    bool link = false;
    bool operator==(const LetterLook& o) const { return effects == o.effects && link == o.link; }
};
std::wstring LookChange(const LetterLook& from, const LetterLook& to);  // "not bold link"
// The look of the letter at a place, and in end where the letters stop (at most at to) that look the same.
typedef std::function<LetterLook(size_t at, size_t to, size_t& end)> LookOf;
// text, which begins at the place a, with the words where its look changes; k: the look before it. any is set when there
// are some. only: what is special alone ("bold: two words. link: our web site"), for a screen reader that reads the text itself.
std::wstring TextWithLooks(const std::wstring& text, size_t a, LetterLook k, const LookOf& look, bool& any, std::wstring* only = nullptr);
// Left, Right (word: with Ctrl) came from a letter that looks like was to the place at of t, whose letter looks like now:
// "link  web" in place of NVDA's reading, or only "link" after it. Says nothing when the look is the same.
void SayPiece(const std::wstring& t, size_t at, bool word, const LetterLook& was, const LetterLook& now, void (*say)(const std::wstring&, bool));
bool NvdaReads();  // NVDA is there: a message that interrupts takes the place of its reading. In the self-test too
