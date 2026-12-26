// The Indian scripts, known by the program itself: where a letter begins (for the arrow keys and
// Backspace) and the order of the alphabet (for sorting). Windows has both too, but its tables change
// between versions, and a dictionary sorted on one computer should come out the same on another.
#pragma once
#include <string>
#include <vector>

// Letter starts in t[a, b): element i is 1 when a letter starts at a + i; one more for the end.
std::vector<char> LetterStops(const std::wstring& t, long a, long b);

// <0, 0, >0 as a comes before, with or after b: Latin letters first, then each script in its own
// alphabet; case and the accents of Latin letters only decide between words that are else the same;
// digits as numbers.
int CompareAlphabet(const std::wstring& a, const std::wstring& b);
