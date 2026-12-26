#include "sort.h"
#include "scripts.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <utility>
#include <vector>

std::wstring SortLocale(const std::wstring& sample) {
    for (wchar_t c : sample) {
        if (c < 0x0900 || c > 0x0D7F) {
            if (iswalpha(c)) return L"";
            continue;
        }
        switch ((c - 0x0900) / 0x80) {
        case 0: return L"hi-IN";   // Devanagari: Hindi, Sanskrit, Marathi
        case 1: return L"bn-IN";
        case 2: return L"pa-IN";
        case 3: return L"gu-IN";
        case 4: return L"or-IN";
        case 5: return L"ta-IN";
        case 6: return L"te-IN";
        case 7: return L"kn-IN";
        case 8: return L"ml-IN";
        }
    }
    return L"";
}

// An Indian alphabet is the program's own (scripts.cpp), the same on every Windows. For other texts the
// order of the user's own language in Windows is the right one.
int CompareWords(const std::wstring& a, const std::wstring& b, const std::wstring& locale) {
    if (!locale.empty()) {
        int o = CompareAlphabet(a, b);
        return o ? o : a < b ? -1 : a > b ? 1 : 0;
    }
    const DWORD flags = LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS;
    const wchar_t* name = LOCALE_NAME_USER_DEFAULT;
    int r = CompareStringEx(name, flags, a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), nullptr, nullptr, 0);
    if (r == 0) r = CompareStringEx(name, LINGUISTIC_IGNORECASE, a.c_str(), (int)a.size(), b.c_str(), (int)b.size(),
                                    nullptr, nullptr, 0);
    if (r == 0) return a < b ? -1 : a > b ? 1 : 0;
    return r - CSTR_EQUAL;
}

static std::wstring Key(const Para& p) {
    std::wstring t = p.Text();
    size_t s = 0;
    while (s < t.size() && (iswspace(t[s]) || t[s] == L'\t' || t[s] == L'\v')) ++s;
    return t.substr(s);
}

SortResult SortParagraphs(Document& d, int b0, int b1, bool descending) {
    SortResult res;
    b0 = std::max(0, b0);
    b1 = std::min((int)d.blocks.size(), b1);
    // the alphabet comes from the first paragraphs with letters
    std::wstring sample;
    for (int i = b0; i < b1 && sample.size() < 400; ++i)
        if (!d.blocks[i].isTable && !d.blocks[i].p.heading) sample += Key(d.blocks[i].p) + L" ";
    res.locale = SortLocale(sample);

    int i = b0;
    while (i < b1) {
        // one part: paragraphs up to the next heading or table
        std::vector<int> slots;
        while (i < b1 && !d.blocks[i].isTable && !d.blocks[i].p.heading) {
            if (!Key(d.blocks[i].p).empty()) slots.push_back(i);
            ++i;
        }
        ++i;  // the heading or table itself stays
        if (slots.size() < 2) { res.sorted += (int)slots.size(); continue; }
        std::vector<std::pair<std::wstring, int>> keys;
        for (int s : slots) keys.push_back({Key(d.blocks[s].p), s});
        std::stable_sort(keys.begin(), keys.end(), [&](const std::pair<std::wstring, int>& x, const std::pair<std::wstring, int>& y) {
            int c = CompareWords(x.first, y.first, res.locale);
            return descending ? c > 0 : c < 0;
        });
        // page and section breaks belong to the place, not to the text
        struct Place {
            bool brBefore, brAfter, sectNewPage, rbAtStart;
            int rbInside;
            std::string sectPr;
        };
        std::vector<Place> places;
        for (int s : slots) {
            const Para& p = d.blocks[s].p;
            places.push_back({p.brBefore, p.brAfter, p.sectNewPage, p.rbAtStart, p.rbInside, p.sectPr});
        }
        std::vector<Block> moved;
        moved.reserve(slots.size());
        for (auto& k : keys) moved.push_back(std::move(d.blocks[k.second]));
        for (size_t k = 0; k < slots.size(); ++k) {
            Block& b = d.blocks[slots[k]];
            b = std::move(moved[k]);
            if (keys[k].second == slots[k]) continue;
            ++res.moved;
            const Place& pl = places[k];
            Para& p = b.p;
            if (p.brBefore != pl.brBefore || p.brAfter != pl.brAfter || p.sectNewPage != pl.sectNewPage ||
                p.sectPr != pl.sectPr || p.rbAtStart != pl.rbAtStart || p.rbInside != pl.rbInside) {
                p.brBefore = pl.brBefore;
                p.brAfter = pl.brAfter;
                p.sectNewPage = pl.sectNewPage;
                p.sectPr = pl.sectPr;
                p.rbAtStart = pl.rbAtStart;
                p.rbInside = pl.rbInside;
                b.dirty = true;  // its saved XML had the old place's breaks
            }
        }
        res.sorted += (int)slots.size();
    }
    if (res.moved) d.modified = true;
    return res;
}
