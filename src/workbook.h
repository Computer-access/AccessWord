// An Excel workbook (.xlsx, .xlsm). Everything Sheet does not know stays in the file byte
// for byte: other parts are copied, and in a changed sheet only the changed cells are written again.
#pragma once
#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "formula.h"
#include "chart.h"
#include "zip.h"

namespace xl {

struct Area {
    int r1 = 0, c1 = 0, r2 = 0, c2 = 0;
    bool Has(int r, int c) const { return r >= r1 && r <= r2 && c >= c1 && c <= c2; }
    bool Meets(const Area& o) const { return r1 <= o.r2 && o.r1 <= r2 && c1 <= o.c2 && o.c1 <= c2; }
    bool Inside(const Area& o) const { return r1 >= o.r1 && r2 <= o.r2 && c1 >= o.c1 && c2 <= o.c2; }
    bool One() const { return r1 == r2 && c1 == c2; }
};

enum FKind : uint8_t { F_NORMAL = 0, F_SHARED, F_ARRAY, F_TABLE };
struct CellFormula {           // never changed after it is made, so undo can keep it
    std::wstring text;         // as in the file, without "="
    FKind kind = F_NORMAL;
    int si = -1;               // shared formula number
    Area area;                 // of an array formula
    std::string raw;           // the <f> element for the file, "" for a new formula
    std::string attrs;         // cm="1" and the like
};

struct Cell {
    VType t = V_EMPTY;
    bool changed = false;      // value or formula is written again
    bool retag = false;        // only its place or format is written again
    bool stale = false;        // the formula could not be calculated after a change
    bool rich = false;         // several formats inside the text
    int style = 0;
    int str = -1;              // text in the workbook's pool; of a number: how a .csv file had it, when that is not its usual form
    int sst = -1;              // its number in the file's shared strings
    double n = 0;
    size_t rawB = 0, rawE = 0; // in the sheet's XML
    std::shared_ptr<const CellFormula> f;
};

struct Row {
    std::string tag;           // start tag of the file without r and spans, "" for a new row
    std::string extra;         // anything after the cells
    int style = -1;            // row format, -1 none
    bool hidden = false;
    std::vector<std::pair<int, Cell>> cells;  // by column
};

struct ColInfo { int min, max; double width; int style; bool hidden, custom; std::string rest; };
struct Link { Area a; std::wstring target; };
void TidyRules(std::string& xml);  // counts of the lists after the cells, and lists that are empty
// What may be written in cells. type and op as in the file ("whole", "greaterThan"); the formulas are written for the first cell of on.
struct Validation {
    std::vector<Area> on;
    std::wstring type, op, f1, f2, title, prompt, errorTitle, error;
    bool list = false, stop = true, note = false, shown = true, blank = false, tells = false;  // stop: nothing else is taken; note: it is only said; else one is asked
};
enum FilterOp { FO_IS, FO_NOT, FO_HAS, FO_MORE, FO_LESS, FO_EMPTY, FO_FILLED };
struct FilterCond { int table, c; FilterOp op; std::wstring value; double num; };  // set here; the file has them as XML
struct TableInfo { std::string part; std::wstring name; Area a; bool totals = false, header = true; };

struct Sheet {
    std::wstring name;
    std::string part, id, rid;     // xl/worksheets/sheet1.xml, sheetId, r:id
    bool grid = true;              // false: a chart sheet, kept but not shown
    int hidden = 0;                // 1 hidden, 2 very hidden
    std::shared_ptr<const std::string> xml;
    std::string pre;               // namespace prefix with ":"
    std::string head, tail;        // XML before <sheetData> and after </sheetData>
    std::map<int, Row> rows;
    std::vector<ColInfo> cols;
    std::vector<Area> merges, arrays, pivotAreas;
    std::vector<Link> links;
    std::vector<Validation> checks;
    std::vector<TableInfo> tables;
    std::map<std::pair<int, int>, std::wstring> comments;
    std::vector<std::string> rels; // parts this sheet uses
    bool isProtected = false, filtered = false;
    std::vector<FilterCond> filters;
    bool dirty = false, colsChanged = false;
    int usedR = 0, usedC = 0;      // never too small
    int charts = 0, pictures = 0, pivots = 0;
    double defWidth = 8.43;
};

struct XfInfo { int numFmt = 0, font = 0; int align = 0; bool wrap = false, locked = true, quote = false; std::string raw; };
struct FontInfo { bool b = false, i = false, u = false; double size = 11; std::string raw; };
struct NameInfo { std::wstring name, text; int sheet = -1; std::string tag; bool hidden = false; };

enum StyleWhat { ST_BOLD, ST_ITALIC, ST_UNDERLINE, ST_ALIGN, ST_FORMAT, ST_WRAP, ST_SIZE, ST_COLOR, ST_FILL, ST_BORDER };  // size: tenths of a point; colors: RGB, -1 none
std::vector<Area> Areas(const std::wstring& sqref);  // "A1:B2 D4"

class Workbook : public CellSource {
public:
    std::vector<Sheet> sheets;
    std::wstring path;
    Origin origin;           // an old file, or one with a password
    bool modified = false;
    bool macros = false, structureLocked = false, isSigned = false;
    int firstSheet = 0;

    void New();
    bool Load(const std::wstring& path, std::wstring& err);
    bool Save(const std::wstring& path, std::wstring& err, bool copy = false);  // copy: the open file stays the one it was

    // reading
    const Cell* At(int s, int r, int c) const;
    Value ValueOf(int s, int r, int c) const;
    std::wstring Shown(int s, int r, int c) const;      // as Excel shows it
    std::wstring EditText(int s, int r, int c) const;   // as Excel's formula bar has it
    int StyleAt(int s, int r, int c) const;             // also of an empty cell
    std::wstring FormatCode(int style) const;
    const XfInfo& Xf(int style) const;
    const FontInfo& Font(int style) const;
    const Area* MergeAt(int s, int r, int c) const;
    const Area* ArrayAt(int s, int r, int c) const;
    const Validation* CheckAt(int s, int r, int c) const;
    std::wstring RuleText(int s, int r, int c) const;              // what may be typed: "a whole number from 1 to 10"
    std::wstring RuleBroken(int s, int r, int c, bool& stop, bool typed = false) const;  // "" when the cell keeps its rule. stop: Excel does not take the value
    std::vector<std::wstring> Choices(int s, int r, int c) const;  // of a list validation
    std::wstring LinkAt(int s, int r, int c) const;
    std::wstring CommentAt(int s, int r, int c) const;
    bool RowHidden(int s, int r) const;
    bool ColHidden(int s, int c) const;
    double ColWidth(int s, int c) const;
    void Extent(int s, int& rows, int& cols) const;     // exactly, up to the last filled cell
    int StaleCount() const;
    std::wstring CannotAt(int s, int r, int c) const;   // why its formula is not calculated
    std::wstring NotShown() const;                      // "2 charts and 1 picture", "" when there is nothing

    // changing. Each gives "" or the reason why it was not done.
    std::wstring MayChange(int s, const Area& a) const;
    std::wstring Enter(int s, int r, int c, const std::wstring& typed, std::wstring& note);
    std::wstring Clear(int s, const Area& a);
    std::wstring SetStyle(int s, const Area& a, StyleWhat what, int value, const std::wstring& code = L"");
    std::wstring Put(int s, int r, int c, const Cell& from, int fromR, int fromC, bool moveRefs);  // a copied cell
    std::wstring MoveCells(int s, const Area& a, int r, int c);      // cut and paste: references follow
    std::wstring InsertDelete(int s, bool rows, int at, int count);  // count < 0 deletes
    std::wstring Merge(int s, const Area& a);
    std::wstring Unmerge(int s, const Area& a);
    std::wstring SetColWidth(int s, int c1, int c2, double width);   // 0: fit the text
    std::wstring AddSheet(const std::wstring& name);
    // bookmore.cpp
    std::wstring SetBorders(int s, const Area& a, int kind);         // 0 none, 1 around every cell, 2 around the area
    std::wstring SetLink(int s, int r, int c, const std::wstring& target);        // #Sheet2!A1 is a place in the workbook, "" takes it away
    std::wstring SetRule(int s, const std::vector<Area>& on, const Validation* v, int r, int c);  // v: for the cell r, c; nullptr takes the rules away
    std::wstring CopyRules(int from, const Area& a, int to, int r, int c);  // the rules of a also hold for the cells from r, c on
    void SpreadRules(int s, const Area& from, const Area& to);  // of one row to the rows under it, or of one column to those beside it
    bool HasRules(int s, const Area& a) const { for (auto& v : sheets[s].checks) for (auto& x : v.on) if (x.Meets(a)) return true; return false; }
    std::wstring Hide(int s, bool rows, int from, int to, bool hide);
    std::wstring HideSheet(int s, bool hide);
    std::wstring MoveSheet(int s, int to);
    std::wstring CopySheet(int s, const std::wstring& name, std::wstring& left);  // left: "2 charts", what the copy does not have
    std::wstring Series(int s, const Area& a, bool down, int& filled);
    std::wstring RenameSheet(int s, const std::wstring& name);
    std::wstring DeleteSheet(int s);
    std::wstring NewSheetName() const;
    void MarkChanged(int s, int r, int c);              // a cell of a copy range was set
    void Recalculate(bool all = false);                 // after the changes of a step
    int Text(const std::wstring& t);                    // number in the pool
    const std::wstring& Text(int i) const { return pool_[i]; }

    // comments, and the charts of a sheet (bookextra.cpp)
    bool ThreadAt(int s, int r, int c) const;           // a conversation of newer Excels
    std::wstring SetComment(int s, int r, int c, const std::wstring& text);  // "" deletes it
    struct ChartOf { std::string part, drawing, rid; std::wstring name; Area place; Chart data; };  // data: as the cells are now
    std::vector<ChartOf> Charts(int s) const;
    static bool ChartRange(const Workbook& w, int s, const Area& a, Chart& c, ChartRefs& refs);  // what a chart of these cells shows
    std::wstring AddChart(int s, const Area& a, int type, const std::wstring& title);
    std::wstring DeleteChart(int s, const std::string& part);
    // the values of a sheet as text, one row to a line
    bool LoadCsv(const std::wstring& path, std::wstring& err);
    bool SaveCsv(int s, const std::wstring& path, std::wstring& err) const;
    std::wstring CsvText(const Cell& x, int style) const;  // a number as a .csv file has it
    bool OnlyValues(int s) const;                       // nothing is lost when it is saved as .csv

    // undo: Begin, the changes, End
    void Begin(const std::wstring& what, bool everything = false);
    void End();
    void Cancel();                                      // puts back what was changed since Begin
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    bool Undo(std::wstring& what, int& s, Area& where);
    bool Redo(std::wstring& what, int& s, Area& where);
    void TakeBack() { std::wstring w; int s; Area a; if (Undo(w, s, a)) redo_.pop_back(); }  // the last step was not wanted
    void NoteWhere(int s, const Area& a) { stepSheet_ = s; stepArea_ = a; }
    void NoteAfter(int s) { if (!undo_.empty()) undo_.back().after = s; }  // the sheet to be on when the last change is done again

    // Filter and sort. where: the heading row and the rows under it.
    Area Region(int s, int r, int c) const;
    bool FilterAt(int s, int r, int c, Area& a, int& table) const;
    std::wstring Filter(int s, const Area& where, int c, FilterOp op, const std::wstring& value, int& shown);
    std::wstring ShowAllRows(int s, int& back);
    std::wstring Sort(int s, const Area& a, int c, bool down, const std::function<int(const std::wstring&, const std::wstring&)>& compare);

    std::string StylesXml() const;                      // with the formats made here: for the file, and for colors and lines in a PDF
    bool PartData(const std::string& name, std::string& out) const { return ReadPart(name, out); }

    // CellSource
    CV Get(int sheet, int r, int c) const override;
    void Each(const Ref& a, const std::function<void(int, int, const CV&)>& f) const override;
    void Used(int sheet, int& rows, int& cols) const override;
    int SheetIndex(const std::wstring& name) const override;
    bool NameText(const std::wstring& name, int sheet, std::wstring& refersTo) const override;
    bool SkipInSubtotal(int sheet, int r, int c, bool skipHidden) const override;
    std::shared_ptr<Compiled> CompiledAt(int s, int r, int c) const;

    double fixedNow = 0;  // self-test

private:
    struct Change { int s, r, c; bool had; Cell cell; };
    struct State {
        std::vector<Sheet> sheets;
        std::vector<NameInfo> names;
        std::map<std::string, std::string> parts;
        std::set<std::string> removed;
        bool wbChanged = false, sheetsChanged = false;
    };
    int year_ = 2026;            // the year of dates without one in a .csv file
    struct Step {
        std::wstring what;
        std::vector<Change> cells;
        std::map<std::string, std::pair<bool, std::string>> parts;  // a table's part before its heading changed
        std::shared_ptr<State> all;
        int sheet = 0, after = -1;
        Area area;
        bool modified = false;
    };
    struct FNode { int s, r, c; std::shared_ptr<const CellFormula> f; std::shared_ptr<Compiled> code; int in = 0; bool mark = false, stale = false, cellStale = false; };

    Cell* Find(int s, int r, int c);
    Row& MakeRow(int s, int r);
    void SetCell(int s, int r, int c, Cell cell);       // keeps the old one for undo
    void Remember(int s, int r, int c);
    void Swap(Step& st);
    bool ReadPart(const std::string& name, std::string& out) const;
    void SetPart(const std::string& name, std::string data);
    std::map<std::string, std::pair<std::string, std::string>> Rels(const std::string& part) const;  // id -> type, target
    bool LoadSheet(Sheet& s, std::wstring& err);
    void LoadTail(Sheet& s);
    void LoadStyles();
    void LoadStrings();
    void BreakShared(int s, int si);
    void BreakAllShared(int s);
    std::string CellXml(const Sheet& s, int r, int c, const Cell& x, std::map<int, int>& newSst, std::vector<int>& added) const;
    std::string SheetXml(const Sheet& s, std::map<int, int>& newSst, std::vector<int>& added) const;
    int AddXf(XfInfo x);
    int StyleWith(int style, StyleWhat what, int value, const std::wstring& code);
    void RewriteFormulas(const std::function<std::wstring(const std::wstring&, int sheet)>& change);
    void BuildGraph();
    void HideRow(int s, int r, bool hide);
    void WriteFilter(int s, int table, const Area& a, int colId, const std::string& el, bool all);
    void TouchSubtotals();
    Value RuleValue(const Validation& v, const std::wstring& f, int s, int r, int c) const;
    std::shared_ptr<Compiled> CodeOf(const std::shared_ptr<const CellFormula>& f, int s) const;
    std::wstring TableHeading(int s, int r, int c, const std::wstring* text);
    void DropUnreachable(const std::set<std::string>& before);
    void RefreshArrays(int s);
    bool LoadAll(std::wstring& err);
    void EditCols(int s, int c1, int c2, const std::function<void(ColInfo&)>& f);
    std::vector<std::string> PartNames() const;
    void AddContentType(const std::string& part, const std::string& type);
    std::wstring ShiftParts(int s, bool rows, int at, int count);
    void RebaseRules(int s, bool rows, int at, int n);
    void WriteMerges(int s);
    int XfWithFormat(int style, const std::wstring& code) { return StyleWith(style, ST_FORMAT, 0, code); }
    std::set<std::string> Reachable() const;
    std::string FreePart(const std::string& before, const std::string& after) const;  // xl/charts/chart, .xml
    std::string AddRel(const std::string& part, const std::string& type, const std::string& target, bool outside = false);  // its id
    static std::vector<std::string> StyleParts(const std::string& xml, const char* list, const char* one);
    int PartNumber(std::vector<std::string>& all, const std::string& raw);
    int FontWith(const FontInfo& font, StyleWhat what, int value);
    int FillWith(int value);
    int BorderWith(int border, int value);
    void PutTail(Sheet& sh, const std::string& name, const std::string& el);
    void CutRules(Sheet& sh, const std::vector<Area>& a);
    std::vector<Validation> RulesOf(int s, const Area& a) const;  // the parts of the rules that lie in a
    void AddRule(Sheet& sh, const Validation& v);
    std::string GetTail(const Sheet& sh, const std::string& name) const;
    void DropRel(const std::string& part, const std::string& target);
    void AddDefaultType(const std::string& ext, const std::string& type);
    void TailElement(Sheet& sh, const std::string& name, const std::string& rid);  // <drawing r:id="..."/>
    bool Strict() const;

    zipx::Reader zip_;
    bool haveZip_ = false;
    std::map<std::string, std::string> parts_;          // changed and new parts
    std::set<std::string> removed_;
    std::string wbPart_ = "xl/workbook.xml", wbXml_, stylesPart_, sstPart_;
    bool wbChanged_ = false, sheetsChanged_ = false, stylesChanged_ = false;
    bool fullCalc_ = false;
    std::vector<NameInfo> names_;
    std::deque<std::wstring> pool_;
    std::unordered_map<std::wstring, int> poolIndex_;
    int sstCount_ = 0;                                  // strings of the file
    std::vector<int> sstText_;                          // file string -> pool
    std::vector<char> sstRich_;
    std::vector<XfInfo> xfs_;
    std::vector<FontInfo> fonts_;
    std::map<int, std::wstring> numFmts_;
    size_t oldXfs_ = 0, oldFonts_ = 0;
    std::set<int> newFmts_;
    std::string stylesXml_;
    std::vector<std::string> fills_, borders_;          // of the file and new ones; empty until one is needed

    std::vector<Step> undo_, redo_;
    bool open_ = false;
    Step step_;
    std::set<long long> seen_;
    int stepSheet_ = 0;
    Area stepArea_;

    std::vector<FNode> nodes_;
    std::unordered_map<long long, int> nodeAt_;
    struct Watch { Ref a; std::vector<int> who; };
    std::vector<Watch> watch_;
    std::unordered_map<long long, std::vector<int>> tiles_;
    std::vector<int> big_;                              // watches too large for tiles
    bool graphOld_ = true;
    std::set<long long> touched_;
    mutable std::unordered_map<const CellFormula*, std::pair<std::shared_ptr<const CellFormula>, std::shared_ptr<Compiled>>> code_;
};

}  // namespace xl
