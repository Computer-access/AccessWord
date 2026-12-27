#include "looks.h"

#include <richedit.h>

#include <algorithm>
#include <vector>

#include "app.h"
#include "scripts.h"

static const struct { DWORD effect; const wchar_t *on, *off; } kLookWords[] = {
    {CFE_BOLD, L"bold", L"not bold"}, {CFE_ITALIC, L"italic", L"not italic"}, {CFE_UNDERLINE, L"underlined", L"not underlined"},
    {CFE_STRIKEOUT, L"struck through", L"not struck through"}, {CFE_SUPERSCRIPT, L"superscript", L"not superscript"}, {CFE_SUBSCRIPT, L"subscript", L"not subscript"}};

const DWORD kSaidLooks = CFE_BOLD | CFE_ITALIC | CFE_UNDERLINE | CFE_STRIKEOUT | CFE_SUPERSCRIPT | CFE_SUBSCRIPT;

std::wstring LookChange(const LetterLook& from, const LetterLook& to) {
    std::wstring s;
    auto say = [&](const wchar_t* w) { s += s.empty() ? L"" : L" "; s += w; };
    for (auto& w : kLookWords) if ((from.effects & w.effect) && !(to.effects & w.effect)) say(w.off);
    if (from.link && !to.link) say(L"out of link");
    if (!from.link && to.link) say(L"link");
    for (auto& w : kLookWords) if (!(from.effects & w.effect) && (to.effects & w.effect)) say(w.on);
    return s;
}

std::wstring TextWithLooks(const std::wstring& t, size_t a, LetterLook k, const LookOf& look, bool& any, std::wstring* only) {
    std::wstring s;
    size_t b = a + t.size();
    for (size_t i = a; i < b;) {
        size_t e = b;
        LetterLook n = look(i, b, e);
        if (e <= i) e = i + 1;
        std::wstring x = t.substr(i - a, e - i);
        for (auto& c : x) if (c == 0x0007 || c == 0xFFF9 || c == 0xFFFB || c == L'\v' || c == L'\r' || c == L'\n') c = L' ';
        // a space alone does not end or begin anything that is worth a word
        if (x.find_first_not_of(L" \t") != std::wstring::npos && !(n == k)) {
            std::wstring w = LookChange(k, n);
            if (!s.empty() && s.back() != L' ') s += L' ';
            s += w + L"  ";
            any = true;
            x.erase(0, x.find_first_not_of(L" \t"));
            if (only && (n.link || n.effects)) *only += (only->empty() ? L"" : L". ") + LookChange(LetterLook(), n) + L": " + x;
            k = n;
        }
        s += x;
        i = e;
    }
    if (k.link && any) s += L" out of link";
    return s;
}

void SayPiece(const std::wstring& t, size_t at, bool word, const LetterLook& was, const LetterLook& now, void (*say)(const std::wstring&, bool)) {
    std::wstring s = LookChange(was, now);
    if (s.empty() || at >= t.size() || t[at] == L'\n' || t[at] == L'\r') return;
    // a sign or a space has a name that only the screen reader knows
    if (!NvdaReads() || (!g_autoTest && !iswalnum(t[at]) && t[at] < 0x250)) { say(s, false); return; }
    size_t e = at + 1;
    if (word) while (e < t.size() && t[e] > L' ') ++e;
    else {
        long a = (long)(at > 40 ? at - 40 : 0), b = (long)std::min(t.size(), at + 80);
        std::vector<char> st = LetterStops(t, a, b);
        while ((long)e < b && !st[e - a]) ++e;
    }
    say(s + L"  " + t.substr(at, e - at), true);
}

extern bool g_nvdaAnswers;  // main.cpp
bool NvdaReads() { return g_autoTest || g_nvdaAnswers || FindWindowW(L"wxWindowClassNR", L"NVDA"); }
