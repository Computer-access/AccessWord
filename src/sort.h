// Sorting paragraphs in alphabetical order, for dictionaries and word lists.
#pragma once
#include <string>

#include "model.h"

// Windows locale whose alphabet fits the text (kn-IN for Kannada, hi-IN for
// Devanagari ...), or an empty string for the user's own locale.
std::wstring SortLocale(const std::wstring& sample);

// <0, 0, >0 as a comes before, with or after b in that alphabet (case ignored,
// numbers as numbers: 2 before 10).
int CompareWords(const std::wstring& a, const std::wstring& b, const std::wstring& locale);

struct SortResult {
    int sorted = 0;   // paragraphs that took part
    int moved = 0;    // paragraphs that changed place
    std::wstring locale;
};

// Sorts the paragraphs of blocks [b0, b1). Headings and tables stay where they
// are and divide the range into parts sorted on their own; empty paragraphs stay
// in place. Page breaks and section breaks stay at their places too, only the
// text moves.
SortResult SortParagraphs(Document& d, int b0, int b1, bool descending);
