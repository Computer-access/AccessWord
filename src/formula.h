// Excel formulas: reading, calculating, and moving their references when cells move.
// Formulas are kept as they are in the file (new functions with Excel's _xlfn. prefix).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "numfmt.h"

namespace xl {

const int kMaxRow = 1048576, kMaxCol = 16384;

std::wstring ColName(int c);                       // 0 -> A
std::wstring Addr(int r, int c);                   // 0,0 -> A1
std::wstring RangeName(int r1, int c1, int r2, int c2);
bool ParseAddr(const std::wstring& s, int& r, int& c);
bool ParseRange(const std::wstring& s, int& r1, int& c1, int& r2, int& c2);  // also A:B and 1:3

struct Ref {
    int sheet = -1;                 // index in the workbook
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
    bool One() const { return r1 == r2 && c1 == c2; }
};

// A light view of a cell's value; s stays valid until the workbook changes.
struct CV {
    VType t = V_EMPTY;
    double n = 0;
    const std::wstring* s = nullptr;
};

class CellSource {
public:
    virtual ~CellSource() {}
    virtual CV Get(int sheet, int r, int c) const = 0;
    virtual void Each(const Ref& a, const std::function<void(int, int, const CV&)>& f) const = 0;  // cells with a value
    virtual void Used(int sheet, int& rows, int& cols) const = 0;
    virtual int SheetIndex(const std::wstring& name) const = 0;
    virtual bool NameText(const std::wstring& name, int sheet, std::wstring& refersTo) const = 0;
    virtual bool SkipInSubtotal(int sheet, int r, int c, bool skipHidden) const = 0;
    bool date1904 = false;
    double now = 0;
};

struct Node;
struct Compiled {
    std::shared_ptr<Node> root;
    std::vector<Ref> refs;     // everything it reads
    std::wstring problem;      // syntax error; root is empty
    std::wstring cannot;       // what Sheet cannot calculate, "" when it can
    bool isVolatile = false;   // TODAY, NOW, RAND ...
    bool dynamic = false;      // OFFSET, INDIRECT, A1:INDEX(...): what it reads is only known when it is calculated
    bool random = false;       // RAND, RANDBETWEEN
    bool hasSubtotal = false;
    bool unknownName = false;  // "cannot" is a function or name that Excel does not have either
};

std::vector<std::wstring> FunctionNames();                             // the ones that can be calculated
bool FunctionTakes(const std::wstring& name, int lo, int hi);          // hi -1: any number

// text is without the leading "=". sheet is the sheet the formula stands in.
std::shared_ptr<Compiled> Compile(const std::wstring& text, int sheet, const CellSource& src);

class LookupCache;
struct EvalContext {
    const CellSource* src;
    int sheet, r, c;
    bool array = false;         // an array formula (Ctrl+Shift+Enter)
    LookupCache* cache = nullptr;
};
// The number format Excel gives a new formula's cell: that of the cells it adds up, a date for TODAY ...
std::wstring ResultFormat(const Compiled& f, const std::function<std::wstring(int sheet, int r, int c)>& formatOf);
Value Evaluate(const Compiled& f, const EvalContext& cx);
bool EvaluateCells(const Compiled& f, const EvalContext& cx, Ref& out);  // the cells it stands for, as OFFSET, INDIRECT or IF give them; false: a value
std::shared_ptr<LookupCache> NewLookupCache();

std::wstring ShownFormula(const std::wstring& fileText);  // without _xlfn.
std::wstring FileFormula(const std::wstring& typed);      // with _xlfn., function names and references in capitals
bool GivesSeveralCells(const std::wstring& typed);        // FILTER, SORT, UNIQUE ...

// The same formula for another cell: relative references move by dr, dc.
std::wstring MoveFormula(const std::wstring& text, int dr, int dc);
// References to a sheet after rows or columns were inserted (count > 0) or deleted (count < 0) at `at`.
// ownSheet: references without a sheet name belong to the changed sheet.
std::wstring ShiftFormula(const std::wstring& text, bool ownSheet, const std::wstring& sheetName, bool rows, int at, int count);
// References to cells of a range that was moved by dr, dc.
std::wstring FollowMove(const std::wstring& text, bool ownSheet, const std::wstring& sheetName, int r1, int c1, int r2, int c2, int dr, int dc);
bool ShiftSpan(int& a, int& b, int at, int count, int limit);  // false: the whole span was deleted
std::wstring RenameSheetIn(const std::wstring& text, const std::wstring& from, const std::wstring& to);  // to empty: #REF!
std::wstring QuoteSheet(const std::wstring& name);
bool SameText(const std::wstring& a, const std::wstring& b);  // without case

}  // namespace xl
