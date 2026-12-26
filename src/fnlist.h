// The formulas of the Choose a Formula dialog, with what they do and what they need.
#pragma once
#include <string>
#include <vector>

namespace xl {

struct FnHelp {
    const wchar_t* name;
    int group;                // index into kFnGroups
    const wchar_t* what;      // English
    const wchar_t* kannada;
    const wchar_t* needs;     // "Cells to add+": parts divided by ";", ? may be left empty, + may be repeated
};
extern const wchar_t* const kFnGroups[];  // the first one is "Most used"
extern const int kFnGroupCount;
const std::vector<FnHelp>& FnList();
bool FnMostUsed(const std::wstring& name);
const wchar_t* FnWords(const std::wstring& name);   // other words people look for it by, or ""
const wchar_t* FnSameAs(const std::wstring& name);  // an older name of a listed function, or nullptr

struct FnNeed { std::wstring text; bool optional = false; };
std::vector<FnNeed> FnNeeds(const FnHelp& f, size_t most);  // repeated ones written out, at most `most`
std::wstring FnPattern(const FnHelp& f);                    // SUM(cells to add, ...)

}  // namespace xl
