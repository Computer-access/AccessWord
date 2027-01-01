// Dialogs of the workbook window: choosing a formula and filling it in, sort, filter.
#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

#include "fnlist.h"
#include "workbook.h"

const xl::FnHelp* PickFormula(HWND owner, const xl::FnHelp* now);
enum FillEnd { FILL_OK, FILL_BACK, FILL_CANCEL };
// first: goes into the first box. place: the cell for the result, nullptr when a formula is being typed.
FillEnd FillFormula(HWND owner, const xl::FnHelp& f, int sheet, int r, int c, const std::wstring& first, std::wstring* place, std::wstring& formula);
std::wstring FormulaPart(const std::wstring& typed, int sheet);  // Ravi -> "Ravi", 25-12-2026 -> DATE(2026,12,25), B2:B9 stays
std::wstring MakeFormula(const xl::FnHelp& f, const std::vector<std::wstring>& typed, int sheet);

struct SortChoice2 { int col = 0; bool down = false, head = true; };
bool SortDialog(HWND owner, const std::function<std::vector<std::wstring>(bool head)>& cols, SortChoice2& s);
struct FilterChoice { int col = 0; int op = 0; std::wstring value; };  // op: xl::FilterOp
bool FilterDialog(HWND owner, const std::vector<std::wstring>& cols, const std::function<std::vector<std::wstring>(int col)>& values, FilterChoice& f);

struct RuleChoice {
    xl::Validation v;      // the formulas for the cell r, c
    int sheet = 0, r = 0, c = 0;
    std::wstring cells;    // for the title
    std::wstring others;   // all cells that have the same rule, when they are more
    bool all = false, clear = false;
};
bool RuleDialog(HWND owner, RuleChoice& d);
