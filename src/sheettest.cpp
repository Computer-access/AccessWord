// Self-test of Excel workbooks: opens the sample, works in the real window, saves and opens again.

#include "sheetui.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "app.h"
#include "pdfexport.h"
#include "sheetdlg.h"
#include "sheetres.h"
#include "xml.h"
#include "zip.h"

using namespace xl;

static void (*Check)(bool, const std::wstring&);

static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) {
    Check(got == want, what + (got == want ? L": " + got : L": expected \"" + want + L"\", got \"" + got + L"\""));
}
static void Keys(bool ctrl, bool shift) {
    BYTE k[256] = {};
    if (ctrl) k[VK_CONTROL] = 0x80;
    if (shift) k[VK_SHIFT] = 0x80;
    SetKeyboardState(k);
}
static void Key(int vk, bool ctrl = false, bool shift = false) {
    Keys(ctrl, shift);
    SendMessageW(SheetEditing() ? SheetEditBox() : g_grid, WM_KEYDOWN, vk, 0);
    Keys(false, false);
}
static void Type(const std::wstring& s) {
    for (wchar_t c : s) SendMessageW(SheetEditing() ? SheetEditBox() : g_grid, WM_CHAR, c, 0);
}
static void Go(const std::wstring& cell) {
    g_testInputs = {cell};
    SheetCommand(IDX_GOTO);
}
static void Put(const std::wstring& cell, const std::wstring& text) {
    Go(cell);
    Type(text);
    Key(VK_RETURN);
}
static std::wstring At(int s, const wchar_t* cell) {
    int r = 0, c = 0;
    ParseAddr(cell, r, c);
    return g_wb.Shown(s, r, c);
}
static std::wstring Heard(int id) { SheetCommand(id); return g_lastSpoken; }

static void TestFormulas() {
    static const struct { const wchar_t *f, *want; } t[] = {
        {L"=2+3*4^2", L"50"}, {L"=-2^2", L"4"}, {L"=10%*50", L"5"}, {L"=\"a\"&1+1", L"a2"}, {L"=0.1+0.2", L"0.3"},
        {L"=SUM(A1:A5)", L"15"}, {L"=AVERAGE(A1:A5)", L"3"}, {L"=COUNTIF(A1:A5,\">2\")", L"3"}, {L"=SUMIFS(A1:A5,B1:B5,\"x\")", L"9"},
        {L"=VLOOKUP(4,A1:B5,2,FALSE)", L"y"}, {L"=INDEX(B1:B5,MATCH(3,A1:A5,0))", L"x"}, {L"=IF(A1>0,\"yes\",\"no\")", L"yes"},
        {L"=IFERROR(1/0,\"none\")", L"none"}, {L"=1/0", L"#DIV/0!"}, {L"=ROUND(2.345,2)", L"2.35"}, {L"=PROPER(\"RAMA krishna\")", L"Rama Krishna"},
        {L"=TEXT(1234567.891,\"#,##0.00\")", L"1,234,567.89"}, {L"=ROUND(PMT(0.01,12,-1000),2)", L"88.85"}, {L"=LEN(\"ಕನ್ನಡ\")", L"5"}, {L"=DAY(DATE(2026,2,31))", L"3"}};
    g_wb.New();
    std::wstring note;
    for (int i = 0; i < 5; ++i) {
        g_wb.Begin(L"");
        g_wb.Enter(0, i, 0, std::to_wstring(i + 1), note);
        g_wb.Enter(0, i, 1, i % 2 ? L"y" : L"x", note);
        g_wb.End();
    }
    for (auto& x : t) {
        g_wb.Begin(L"");
        std::wstring no = g_wb.Enter(0, 0, 4, x.f, note);
        g_wb.End();
        Is(no.empty() ? g_wb.Shown(0, 0, 4) : no, x.want, x.f);
    }
    // a formula is counted again when a cell it uses changes, also through other formulas
    g_wb.Begin(L"");
    g_wb.Enter(0, 0, 4, L"=A1*2", note);
    g_wb.Enter(0, 0, 5, L"=E1+1", note);
    g_wb.Enter(0, 0, 0, L"10", note);
    g_wb.End();
    Is(g_wb.Shown(0, 0, 5), L"21", L"a change goes through two formulas");
}

static void TestTyping() {
    static const struct { const wchar_t *typed, *shows, *code; } t[] = {
        {L"12.5", L"12.5", L"General"}, {L"12,34,567", L"1,234,567", L"#,##0"}, {L"15%", L"15%", L"0%"}, {L"25-12-2026", L"25-12-2026", nullptr},
        {L"00123", L"00123", nullptr}, {L"'00123", L"00123", nullptr}, {L"ಶೃಂಗೇರಿ", L"ಶೃಂಗೇರಿ", L"General"}, {L"true", L"TRUE", L"General"}, {L"1:30 PM", L"1:30 PM", nullptr}};
    g_wb.New();
    for (auto& x : t) {
        std::wstring note;
        g_wb.Begin(L"");
        g_wb.SetStyle(0, {0, 0, 0, 0}, ST_FORMAT, 0, L"General");
        std::wstring no = g_wb.Enter(0, 0, 0, x.typed, note);
        g_wb.End();
        Is(no.empty() ? g_wb.Shown(0, 0, 0) : no, x.shows, std::wstring(L"typing ") + x.typed);
        if (x.code) Is(g_wb.FormatCode(g_wb.StyleAt(0, 0, 0)), x.code, std::wstring(L"  its format"));
    }
}

static void TestKeys() {
    HACCEL a = LoadAcceleratorsW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_SHEETACCEL));
    ACCEL k[200];
    int n = CopyAcceleratorTableW(a, k, 200);
    Check(n > 40, L"the workbook window has its shortcuts");
    bool clash = false, twice = false;
    for (int i = 0; i < n; ++i) {
        if ((k[i].fVirt & FCONTROL) && (k[i].fVirt & FALT)) clash = true;
        for (int j = 0; j < i; ++j) if (k[i].key == k[j].key && (k[i].fVirt & 0x1C) == (k[j].fVirt & 0x1C)) twice = true;
    }
    Check(!clash, L"no Ctrl+Alt shortcut, NVDA uses those");
    Check(!twice, L"no workbook shortcut is there twice");
}

static void TestSample(const std::wstring& dir) {
    std::wstring in = dir + L"\\excel_sample.xlsx", out = dir + L"\\excel_saved.xlsx";
    if (GetFileAttributesW(in.c_str()) == INVALID_FILE_ATTRIBUTES) { Check(false, L"excel_sample.xlsx is not in the work folder; run tests/make_excel_like.py"); return; }
    Check(OpenPath(in, false) && WorkbookOpen(), L"the sample opens in the workbook window");
    Check(g_lastSpoken.find(L"Accounts, sheet 1 of 2") != std::wstring::npos, L"opening says the sheet: " + g_lastSpoken);
    Check(g_lastSpoken.find(L"chart") != std::wstring::npos && g_lastSpoken.find(L"Alt+Shift+C") != std::wstring::npos, L"opening says that there is a chart");

    Go(L"D2");
    Is(g_lastSpoken, L"₹ 625.00  D2, formula", L"a cell reads its value, name and that it is a formula");
    Key(VK_LEFT);
    Is(g_lastSpoken, L"₹ 62.50  C2", L"Left arrow");
    Key(VK_DOWN);
    Key(VK_DOWN);
    Is(g_lastSpoken, L"₹ 44.00  C4, has comment", L"a comment is told");
    Go(L"A8");
    Is(g_lastSpoken, L"blank  A8", L"an empty cell");
    Key(VK_LEFT);
    Is(g_lastSpoken, L"First column", L"the edge of the sheet");
    Go(L"A7");
    Is(g_lastSpoken, L"Total  A7, link", L"a link is told");
    Go(L"B11");
    Is(g_lastSpoken, L"ಖಾತೆ ಪುಸ್ತಕ  A11 to C11, merged", L"merged cells are one cell");
    Key(VK_RIGHT);
    Is(g_lastSpoken, L"blank  D11", L"an arrow leaves merged cells as a whole");
    Go(L"A1");
    Key(VK_DOWN, true);
    Is(g_lastSpoken, L"Total  A7, link", L"Ctrl+Down goes to the last filled cell");
    Key(VK_END, true);
    Is(g_lastSpoken, L"blank  F11", L"Ctrl+End");
    Go(L"B3");
    std::wstring w = Heard(IDX_WHERE);
    Check(w.find(L"Column heading: Qty.") != std::wstring::npos && w.find(L"Row heading: ಬೇಳೆ.") != std::wstring::npos, L"where am I tells the headings: " + w);
    Go(L"B2");
    for (int i = 0; i < 4; ++i) Key(VK_DOWN, false, true);
    Is(g_lastSpoken, L"30  B6. B2 to B6 selected", L"selecting with Shift");
    w = Heard(IDX_WHERE);
    Check(w.find(L"Sum 51.5, average 10.3, 5 numbers") != std::wstring::npos, L"the sum of the selection: " + w);
    Go(L"C4");
    w = Heard(IDX_DETAILS);
    Check(w.find(L"Comment: Rate: ask the shop") != std::wstring::npos, L"F8 reads the comment");
    Go(L"GrandTotal");
    w = Heard(IDX_DETAILS);
    Check(w.find(L"Formula: =SUM(D2:D6)") != std::wstring::npos && w.find(L"bold") != std::wstring::npos, L"F8 tells the formula and the look; a name leads to its cell");

    // typing
    Go(L"B2");
    Type(L"20");
    Check(SheetEditing(), L"typing opens the edit line");
    Key(VK_RETURN);
    Check(!SheetEditing(), L"Enter takes it");
    Is(g_lastSpoken, L"4  B3", L"Enter goes down and reads the next cell");
    Is(At(0, L"D2"), L"₹ 1,250.00", L"the formula follows");
    Is(At(0, L"D9"), L"Rs 3232", L"and the one that uses it");
    Go(L"B3");
    SheetCommand(IDX_EDITCELL);
    Check(SheetEditing(), L"F2 opens the cell");
    Type(L"9");
    Key(VK_ESCAPE);
    Is(g_lastSpoken, L"Cancelled. 4  B3", L"Escape leaves the cell as it was");
    Key(VK_RIGHT);
    Type(L"150");
    Key(VK_TAB);
    Is(g_lastSpoken, L"₹ 600.00  D3, formula", L"Tab takes it and goes right");
    SheetCommand(IDX_UNDO);
    Is(g_lastSpoken, L"Undone: typing in C3. ₹ 140.00  C3", L"undo tells what and where");
    SheetCommand(IDX_REDO);
    Is(At(0, L"D3"), L"₹ 600.00", L"redo");
    SheetCommand(IDX_UNDO);
    Go(L"F2");
    Is(g_lastSpoken, L"No  F2, list", L"a list of values is told");
    g_testInputs = {L"Yes"};
    SheetCommand(IDX_CHOICES);
    Is(At(0, L"F2"), L"Yes", L"choosing from the list");
    Type(L"Maybe");
    Key(VK_RETURN);
    Check(SheetEditing() && At(0, L"F2") == L"Yes", L"a value that is not allowed is refused, and what was typed stays: " + g_lastSpoken);
    Key(VK_ESCAPE);
    Put(L"H1", L"=SUMM(1,2)");
    Check(SheetEditing(), L"an unknown function is refused: " + g_lastSpoken);
    Key(VK_ESCAPE);
    Put(L"H1", L"=OFFSET(A1,1,0)");
    if (SheetEditing()) Key(VK_ESCAPE);

    // sum, fill, copy, cut
    Go(L"B7");
    SheetCommand(IDX_SUM);
    Key(VK_RETURN);
    Is(At(0, L"B7"), L"61.5", L"Alt+= sums the numbers above");
    Go(L"H2");
    Type(L"=B2*2");
    Key(VK_RETURN);
    Go(L"H2");
    for (int i = 0; i < 4; ++i) Key(VK_DOWN, false, true);
    SheetCommand(IDX_FILLDOWN);
    Is(At(0, L"H6"), L"60", L"fill down moves the references");
    Go(L"D2");
    SheetCommand(IDX_COPY);
    Go(L"I2");
    SheetCommand(IDX_PASTE);
    w = g_wb.EditText(0, 1, 8);
    Is(w, L"=G2*H2", L"a copied formula follows its place");
    Go(L"D2");
    SheetCommand(IDX_COPY);
    Go(L"J2");
    SheetCommand(IDX_PASTEVALUES);
    Is(g_wb.EditText(0, 1, 9), L"1250", L"paste only the value");
    Go(L"A9");
    SheetCommand(IDX_CUT);
    Go(L"H9");
    SheetCommand(IDX_PASTE);
    Check(At(0, L"H9") == L"Only this is bold" && At(0, L"A9").empty(), L"cut and paste moves a cell");
    SheetCommand(IDX_UNDO);
    Check(At(0, L"A9") == L"Only this is bold" && At(0, L"H9").empty(), L"undo moves it back");

    // rows, look, sheets
    Go(L"A4");
    SheetCommand(IDX_ROWABOVE);
    Is(g_lastSpoken, L"1 row inserted. blank  A4", L"a row above");
    Is(g_wb.EditText(0, 7, 3), L"=SUM(D2:D7)", L"the total takes the new row in");
    Check(!g_wb.CommentAt(0, 4, 2).empty(), L"the comment moved down with its cell");
    Go(L"A1");
    Is(Heard(IDX_BOLD), L"A1 is not bold.", L"Ctrl+B tells the change");
    Is(Heard(IDX_BOLD), L"A1 is bold.", L"Ctrl+B again");
    Go(L"B2:C3");
    g_testInputs = {L"0.00"};
    SheetCommand(IDX_NUMFMT);
    Is(At(0, L"B2"), L"20.00", L"number format");
    Go(L"K1:L1");
    SheetCommand(IDX_MERGE);
    Is(g_lastSpoken, L"Merged. blank  K1 to L1, merged", L"merging cells");
    SheetCommand(IDX_NEXTSHEET);
    Is(g_lastSpoken, L"ಅಂಕಗಳು, sheet 2 of 2. Name  A1", L"the next sheet");
    Is(At(1, L"B6"), L"94.33333333", L"a formula that uses another sheet followed");
    g_testInputs = {L"New one"};
    SheetCommand(IDX_NEWSHEET);
    Is(g_lastSpoken, L"Added. New one, sheet 3 of 3. blank  A1", L"a new sheet");
    Put(L"A1", L"=Accounts!B2+1");
    Is(At(2, L"A1"), L"21.00", L"a formula on the new sheet");
    g_testInputs = {L"Bills"};
    Go(L"Accounts!A1");
    g_testInputs = {L"Bills"};
    SheetCommand(IDX_RENAMESHEET);
    Is(g_wb.EditText(2, 0, 0), L"=Bills!B2+1", L"formulas follow the new name of a sheet");
    g_testInputs = {L"ಹಾಲು"};
    SheetCommand(IDX_FIND);
    Is(g_lastSpoken, L"ಹಾಲು  A7", L"find");

    // saving
    std::vector<std::wstring> before;
    for (size_t s = 0; s < g_wb.sheets.size(); ++s) for (auto& r : g_wb.sheets[s].rows) for (auto& c : r.second.cells) before.push_back(Addr(r.first, c.first) + L" " + g_wb.Shown((int)s, r.first, c.first) + L" " + g_wb.EditText((int)s, r.first, c.first));
    Check(SaveWorkbookTo(out) && !g_wb.modified, L"saving");
    Check(OpenPath(out, true), L"the saved workbook opens");
    std::vector<std::wstring> after;
    for (size_t s = 0; s < g_wb.sheets.size(); ++s) for (auto& r : g_wb.sheets[s].rows) for (auto& c : r.second.cells) after.push_back(Addr(r.first, c.first) + L" " + g_wb.Shown((int)s, r.first, c.first) + L" " + g_wb.EditText((int)s, r.first, c.first));
    size_t diff = 0;
    while (diff < before.size() && diff < after.size() && before[diff] == after[diff]) ++diff;
    Check(before == after, L"every cell is the same after opening again" + (before == after ? L"" : L": " + (diff < before.size() ? before[diff] : L"-") + L" / " + (diff < after.size() ? after[diff] : L"-")));
    zipx::Reader a, b;
    std::string x, y;
    a.Open(in);
    b.Open(out);
    for (const char* p : {"xl/drawings/drawing1.xml", "xl/comments1.xml", "xl/tables/table1.xml"}) {
        bool ok = b.Read(p, y) && !y.empty();
        Check(ok, std::wstring(L"still in the file: ") + Utf8ToWide(p));
    }
    Check(b.Read("xl/charts/chart1.xml", y) && y.find("Bills!$D$2:$D$7") != std::string::npos, L"the chart follows its cells and the new name of the sheet");

    // nothing changed: every part stays as it was
    Check(OpenPath(in, true) && SaveWorkbookTo(dir + L"\\excel_same.xlsx"), L"saving without a change");
    zipx::Reader c;
    c.Open(dir + L"\\excel_same.xlsx");
    int other = 0, all = 0;
    for (auto& e : a.Entries()) { ++all; if (!a.Read(e.name, x) || !c.Read(e.name, y) || x != y) ++other; }
    Check(all > 10 && other == 0, L"every one of " + std::to_wstring(all) + L" parts is byte for byte the same");
}

static void TestBig(const std::wstring& dir) {
    NewWorkbook();
    std::wstring note;
    ULONGLONG t = GetTickCount64();
    g_wb.Begin(L"");
    for (int r = 0; r < 20000; ++r) {
        g_wb.Enter(0, r, 0, std::to_wstring(r + 1), note);
        g_wb.Enter(0, r, 1, L"ಹೆಸರು " + std::to_wstring(r), note);
        g_wb.Enter(0, r, 2, L"=A" + std::to_wstring(r + 1) + L"*2", note);
    }
    g_wb.Enter(0, 20000, 2, L"=SUM(C1:C20000)", note);
    g_wb.End();
    Is(g_wb.Shown(0, 20000, 2), L"400020000", L"20000 rows with formulas");
    std::wstring made = std::to_wstring(GetTickCount64() - t);
    t = GetTickCount64();
    Check(SaveWorkbookTo(dir + L"\\excel_big.xlsx"), L"saving 20000 rows");
    std::wstring saved = std::to_wstring(GetTickCount64() - t);
    t = GetTickCount64();
    Check(OpenPath(dir + L"\\excel_big.xlsx", true), L"opening 20000 rows");
    std::wstring opened = std::to_wstring(GetTickCount64() - t);
    t = GetTickCount64();
    Put(L"A1", L"5");
    ULONGLONG one = GetTickCount64() - t;
    Is(g_wb.Shown(0, 20000, 2), L"400020008", L"one change in the big workbook");
    t = GetTickCount64();
    for (int i = 0; i < 100; ++i) Key(VK_DOWN);
    ULONGLONG moves = GetTickCount64() - t;
    Check(one < 300 && moves < 3000, L"fast enough: made " + made + L", saved " + saved + L", opened " + opened + L", one change " + std::to_wstring(one) + L", 100 arrows " + std::to_wstring(moves) + L" ms");
}

// Choosing formulas, sorting and filtering
static void TestLists(const std::wstring& dir) {
    std::wstring missing, wrong;
    for (auto& n : FunctionNames()) {
        bool listed = FnSameAs(n) != nullptr;
        for (auto& f : FnList()) listed |= n == f.name;
        if (!listed) missing += L" " + n;
    }
    for (auto& f : FnList()) {
        int need = 0, all = 0;
        std::wstring s = f.needs;
        bool any = s.find(L'+') != std::wstring::npos;
        for (size_t b = 0; b < s.size();) { size_t e = std::min(s.find(L';', b), s.size()); ++all; if (s.substr(b, e - b).find(L'?') == std::wstring::npos) ++need; b = e + 1; }
        if (!FunctionTakes(f.name, need, any ? -1 : all) && !(any && FunctionTakes(f.name, need, all))) wrong += L" " + std::wstring(f.name);
    }
    Check(missing.empty(), L"every formula that is calculated is in the list (" + std::to_wstring(FnList().size()) + L")" + missing);
    Check(wrong.empty(), L"every formula in the list takes what the list says" + wrong);

    CloseWorkbookWindow();
    NewWorkbook();
    static const wchar_t* rows[][3] = {{L"ಹೆಸರು", L"Marks", L"Date"}, {L"ರಮೇಶ", L"80", L"5-3-2026"}, {L"ಅನಿತಾ", L"95", L"1-3-2026"}, {L"ಗೀತಾ", L"60", L"9-3-2026"}, {L"ಕಮಲ", L"72", L"2-3-2026"}};
    for (int r = 0; r < 5; ++r) for (int c = 0; c < 3; ++c) Put(Addr(r, c), rows[r][c]);
    // the formula goes under the selected cells
    Go(L"B2:B5");
    g_testInputs = {L"SUM", L"", L"B7"};
    SheetCommand(IDX_FUNCTION);
    Check(g_wb.EditText(0, 6, 1) == L"=SUM(B2:B5)" && At(0, L"B7") == L"307", L"a chosen formula is put in with the selected cells: " + g_wb.EditText(0, 6, 1));
    Is(g_lastSpoken, L"Formula inserted. 307  B7, formula", L"and its result is told");
    SheetCommand(IDX_UNDO);
    Check(At(0, L"B7").empty(), L"undo takes the formula out");
    Go(L"E2");
    g_testInputs = {L"IF", L"B2>=75|Pass|Fail", L""};
    SheetCommand(IDX_FUNCTION);
    Is(g_wb.EditText(0, 1, 4), L"=IF(B2>=75,\"Pass\",\"Fail\")", L"words get their quotes");
    Go(L"E3");
    g_testInputs = {L"ಒಟ್ಟು", L"B2:B5", L""};
    SheetCommand(IDX_FUNCTION);
    Is(g_wb.EditText(0, 2, 4), L"=SUM(B2:B5)", L"a formula is found by a Kannada word");
    Go(L"E4");
    g_testInputs = {L"COUNTIF", L"B2:B5|>70", L""};
    SheetCommand(IDX_FUNCTION);
    Check(g_wb.EditText(0, 3, 4) == L"=COUNTIF(B2:B5,\">70\")" && At(0, L"E4") == L"3", L"a condition gets its quotes: " + g_wb.EditText(0, 3, 4));
    Is(FormulaPart(L"25-12-2026", 0) + FormulaPart(L" 1,500 ", 0) + FormulaPart(L"=A1", 0) + FormulaPart(L"10%", 0) + FormulaPart(L"Ravi Kumar", 0), L"DATE(2026,12,25)1500A110%\"Ravi Kumar\"", L"dates, numbers, cells and words in a box");
    Is(FormulaPart(L"B2:B5, C2", 0), L"B2:B5,C2", L"several ranges in one box");
    Go(L"F2");
    Type(L"=2*");
    g_testInputs = {L"MAX", L"B2:B5"};
    SheetCommand(IDX_FUNCTION);
    Check(SheetEditing(), L"choosing a formula while typing");
    Key(VK_RETURN);
    Is(At(0, L"F2"), L"190", L"it goes where the caret is");
    SheetCommand(IDX_UNDO);

    // sorting: whole rows, Kannada order, the headings stay
    Go(L"A3");
    g_testInputs = {L"0"};
    SheetCommand(IDX_SORT);
    Check(g_lastSpoken.find(L"Column") == std::wstring::npos && At(0, L"A1") == L"ಹೆಸರು" && At(0, L"A2") == L"ಅನಿತಾ" && At(0, L"B2") == L"95" && At(0, L"A3") == L"ಕಮಲ" && At(0, L"A4") == L"ಗೀತಾ" && At(0, L"A5") == L"ರಮೇಶ" && At(0, L"B5") == L"80", L"sorting by a Kannada name keeps the rows together: " + g_lastSpoken);
    SheetCommand(IDX_UNDO);
    Is(At(0, L"A2"), L"ರಮೇಶ", L"undo of sorting");
    Go(L"B3");
    g_testInputs = {L"1 down"};
    SheetCommand(IDX_SORT);
    Check(At(0, L"B2") == L"95" && At(0, L"B5") == L"60" && At(0, L"A5") == L"ಗೀತಾ", L"largest first");
    Go(L"C3");
    g_testInputs = {L"2"};
    SheetCommand(IDX_SORT);
    Check(At(0, L"A2") == L"ಅನಿತಾ" && At(0, L"A5") == L"ಗೀತಾ", L"by date");
    Go(L"B2:B5");
    g_testInputs = {L"rows", L"1 all"};
    SheetCommand(IDX_SORT);
    Check(At(0, L"B2") == L"60" && At(0, L"A2") == L"ಗೀತಾ" && At(0, L"A5") == L"ಅನಿತಾ", L"with only one column selected the rows can stay together");
    SheetCommand(IDX_UNDO);

    // filter
    Put(L"B9", L"=SUBTOTAL(9,B2:B5)");
    Go(L"B3");
    g_testInputs = {L"1370"};
    SheetCommand(IDX_FILTER);
    Check(g_lastSpoken.find(L"3 rows shown of 4") == 0, L"filter: " + g_lastSpoken);
    Is(At(0, L"B9"), L"247", L"SUBTOTAL counts only the rows that are shown");
    Go(L"B4");
    Key(VK_DOWN);
    Is(g_lastSpoken.substr(0, 9), L"blank  B6", L"arrows pass over hidden rows");
    std::wstring w = Heard(IDX_WHERE);
    Check(w.find(L"1 row hidden") != std::wstring::npos, L"where am I tells of hidden rows: " + w);
    // hidden rows are not touched
    Go(L"B2:B5");
    Check(Heard(IDX_WHERE).find(L"Sum 247") != std::wstring::npos, L"the sum of the selection is of the rows that are shown: " + g_lastSpoken);
    SheetCommand(IDX_COPY);
    Go(L"H1");
    SheetCommand(IDX_PASTE);
    Check(At(0, L"H1") + At(0, L"H2") + At(0, L"H3") + At(0, L"H4") == L"957280", L"only the shown rows are copied: " + At(0, L"H1") + At(0, L"H2") + At(0, L"H3") + At(0, L"H4"));
    SheetCommand(IDX_UNDO);
    Go(L"B2:B5");
    SheetCommand(IDX_CLEAR);
    Check(At(0, L"B2").empty() && At(0, L"B5") == L"60" && g_lastSpoken.find(L"1 hidden row stays as it is") != std::wstring::npos, L"clearing leaves hidden rows: " + g_lastSpoken);
    SheetCommand(IDX_UNDO);
    std::wstring file = dir + L"\\excel_filter.xlsx";
    Check(SaveWorkbookTo(file) && OpenPath(file, true), L"saving with a filter");
    Check(g_wb.RowHidden(0, 4) && At(0, L"B9") == L"247", L"the filter is in the file");
    Go(L"J20");
    SheetCommand(IDX_SHOWALL);
    Check(g_lastSpoken.find(L"All rows shown, 1 came back") == 0 && !g_wb.RowHidden(0, 4) && At(0, L"B9") == L"307", L"all rows again: " + g_lastSpoken);
    Is(Heard(IDX_SHOWALL), L"No rows are hidden.", L"nothing to show");
    SheetCommand(IDX_UNDO);
    Check(g_wb.RowHidden(0, 4), L"undo of showing all rows");
    // deleting rows leaves the hidden one between them
    Go(L"A4:A6");
    SheetCommand(IDX_DELROWS);
    Check(At(0, L"B4") == L"60" && g_wb.RowHidden(0, 3) && g_lastSpoken.find(L"2 rows deleted. 1 hidden row stays as it is") == 0, L"deleting rows leaves hidden rows: " + g_lastSpoken);
    SheetCommand(IDX_UNDO);

    // in the sample: a table, and a list that cannot be sorted here
    if (!OpenPath(dir + L"\\excel_sample.xlsx", true)) return;
    Go(L"A2");
    g_testInputs = {L"0"};
    SheetCommand(IDX_SORT);
    Check(g_lastSpoken.find(L"C4 has a comment") == 0 && !g_wb.modified, L"rows with a comment are not sorted: " + g_lastSpoken);
    SheetCommand(IDX_NEXTSHEET);
    std::wstring first = At(1, L"A2");
    Go(L"A2");
    g_testInputs = {L"00" + first};
    SheetCommand(IDX_FILTER);
    Check(g_lastSpoken.find(L"1 row shown of ") == 0, L"filter in a table: " + g_lastSpoken);
    Check(SaveWorkbookTo(dir + L"\\excel_table.xlsx"), L"saving a filtered table");
}

static void TestLooks(const std::wstring& dir) {
    CloseWorkbookWindow();
    NewWorkbook();
    // the arrows choose cells while a formula is written
    for (int i = 1; i <= 4; ++i) Put(L"B" + std::to_wstring(i), std::to_wstring(i * 10));
    Go(L"B5");
    Type(L"=SUM(");
    Key(VK_UP);
    Is(g_lastSpoken, L"40  B4", L"an arrow while a formula is written tells the cell");
    for (int i = 0; i < 3; ++i) Key(VK_UP, false, true);
    Is(g_lastSpoken, L"10  B1. B1 to B4", L"Shift chooses more cells");
    Key(VK_RETURN);
    Check(g_wb.EditText(0, 4, 1) == L"=SUM(B1:B4)" && At(0, L"B5") == L"100", L"the cells are in the formula, and its bracket is closed: " + g_wb.EditText(0, 4, 1));
    Go(L"C1");
    Type(L"=");
    Key(VK_LEFT);
    Type(L"*");
    Key(VK_LEFT);
    Key(VK_DOWN, true);
    Key(VK_F4);
    Type(L"+1");
    Key(VK_RETURN);
    Check(g_wb.EditText(0, 0, 2) == L"=B1*$B$5+1" && At(0, L"C1") == L"1001", L"cells between signs, F4 keeps one: " + g_wb.EditText(0, 0, 2));
    Put(L"C2", L"=IF(SUM(B1:B2)>10,\"(\",\"no\"");
    Is(At(0, L"C2"), L"(", L"a bracket inside words is not counted");
    Go(L"E1");
    Type(L"text");
    Key(VK_DOWN);
    Is(At(0, L"E1"), L"text", L"in a text the arrow still finishes the cell");
    // Tab, Tab, Enter
    Go(L"H1");
    Type(L"a"); Key(VK_TAB); Type(L"b"); Key(VK_TAB); Type(L"c"); Key(VK_RETURN);
    Is(g_lastSpoken, L"blank  H2", L"Enter after Tab goes to the beginning of the next row");
    Type(L"d"); Key(VK_TAB); Type(L"e"); Key(VK_RETURN); Type(L"f"); Key(VK_RETURN);
    Check(At(0, L"I2") == L"e" && At(0, L"H3") == L"f" && g_lastSpoken == L"blank  H4", L"and again in the next row");
    // in order
    static const wchar_t* series[][3] = {{L"1", L"", L"5"}, {L"5", L"10", L"25"}, {L"31-1-2026", L"", L"04-02-2026"}, {L"ಸೋಮವಾರ", L"", L"ಶುಕ್ರವಾರ"}, {L"ಪಾಠ ೯", L"", L"ಪಾಠ ೧೩"}, {L"Item 008", L"", L"Item 012"}, {L"Jan", L"Mar", L"Sep"}};
    for (size_t i = 0; i < sizeof(series) / sizeof(series[0]); ++i) {
        std::wstring col = ColName(10 + (int)i);
        Put(col + L"1", series[i][0]);
        if (*series[i][1]) Put(col + L"2", series[i][1]);
        Go(col + L"1:" + col + L"5");
        SheetCommand(IDX_SERIES);
        Is(At(0, (col + L"5").c_str()), series[i][2], std::wstring(L"in order after ") + series[i][0]);
    }
    Put(L"S1", L"7");
    Go(L"S1");
    g_testInputs = {L"4"};
    SheetCommand(IDX_SERIES);
    Check(At(0, L"S4") == L"10" && At(0, L"S5").empty(), L"in order from one cell: " + g_lastSpoken);
    SheetCommand(IDX_UNDO);
    Check(At(0, L"S2").empty(), L"undo of filling in order");
    // fonts, colors, borders
    Go(L"B1:C2");
    g_testInputs = {L"Yellow"};
    SheetCommand(IDX_CELLCOLOR);
    g_testInputs = {L"Dark red"};
    SheetCommand(IDX_TEXTCOLOR);
    g_testInputs = {L"14.5"};
    SheetCommand(IDX_FONTSIZE);
    SheetCommand(IDX_BORDERBOX);
    auto look = [](const wchar_t* cell) { Go(cell); SheetCommand(IDX_DETAILS); return g_lastSpoken; };
    std::wstring w = look(L"B1");
    Check(w.find(L"font size 14.5, dark red text, yellow cell, border at the left and top") != std::wstring::npos, L"the look of a cell is told: " + w);
    Go(L"B1:B2");
    SheetCommand(IDX_BORDERALL);
    Check(look(L"B2").find(L"borders on all sides") != std::wstring::npos, L"borders around every cell");
    Go(L"B2");
    SheetCommand(IDX_BORDERNONE);
    Check(look(L"B2").find(L"border at") == std::wstring::npos, L"no borders");
    SheetCommand(IDX_UNDO);
    Check(look(L"B2").find(L"borders on all sides") != std::wstring::npos, L"undo of borders");
    // links, lists of values
    Go(L"E3");
    g_testInputs = {L"example.org/a?b=1&c=2"};
    SheetCommand(IDX_LINK);
    Check(g_wb.LinkAt(0, 2, 4) == L"https://example.org/a?b=1&c=2" && !At(0, L"E3").empty(), L"a link: " + g_wb.LinkAt(0, 2, 4));
    Go(L"E4");
    g_testInputs = {L"B2"};
    SheetCommand(IDX_LINK);
    SheetCommand(IDX_OPENLINK);
    Check(g_lastSpoken.find(L"B2") != std::wstring::npos, L"a link to a cell goes there: " + g_lastSpoken);
    Go(L"F1:F3");
    g_testInputs = {L"type=3;1=ಹೌದು, ಇಲ್ಲ"};
    SheetCommand(IDX_CHOICELIST);
    Go(L"F2");
    g_testInputs = {L"ಇಲ್ಲ"};
    SheetCommand(IDX_CHOICES);
    Is(At(0, L"F2"), L"ಇಲ್ಲ", L"a value from the new list");
    // hidden rows, columns, sheets
    Go(L"A2:A3");
    SheetCommand(IDX_HIDEROWS);
    Check(g_wb.RowHidden(0, 1) && g_wb.RowHidden(0, 2) && g_lastSpoken.find(L"Rows 2 to 3 hidden") == 0, L"hiding rows: " + g_lastSpoken);
    Go(L"D1");
    SheetCommand(IDX_HIDECOLS);
    Go(L"C1");
    Key(VK_RIGHT);
    Check(g_lastSpoken.find(L"E1") != std::wstring::npos, L"the arrows pass over a hidden column: " + g_lastSpoken);
    int n = (int)g_wb.sheets.size();
    std::wstring first = g_wb.sheets[0].name;
    g_testInputs = {L"ಪ್ರತಿ"};
    SheetCommand(IDX_COPYSHEET);
    Check((int)g_wb.sheets.size() == n + 1 && SheetNow() == 1 && At(1, L"B5") == L"100" && g_wb.RowHidden(1, 1), L"a copy of the sheet: " + g_lastSpoken);
    Put(L"B1", L"1000");
    Check(At(1, L"B5") == L"1090" && At(0, L"B5") == L"100", L"the copy counts for itself");
    g_testInputs = {L"Before " + first};
    SheetCommand(IDX_MOVESHEET);
    Check(SheetNow() == 0 && g_wb.sheets[0].name == L"ಪ್ರತಿ" && At(0, L"B5") == L"1090", L"moving a sheet: " + g_lastSpoken);
    SheetCommand(IDX_HIDESHEET);
    Check(g_wb.sheets[0].hidden && SheetNow() == 1, L"hiding a sheet: " + g_lastSpoken);
    std::wstring file = dir + L"\\excel_looks.xlsx";
    Check(SaveWorkbookTo(file) && OpenPath(file, true), L"saving looks, links, lists and hidden parts");
    Check(g_wb.sheets[0].hidden && At(0, L"B5") == L"1090" && At(1, L"B5") == L"100" && g_wb.RowHidden(1, 2) && g_wb.ColHidden(1, 3), L"hidden parts and the order of the sheets are in the file");
    Check(look(L"B1").find(L"font size 14.5, dark red text, yellow cell, borders on all sides") != std::wstring::npos, L"the look is in the file: " + g_lastSpoken);
    Check(g_wb.LinkAt(1, 2, 4) == L"https://example.org/a?b=1&c=2" && g_wb.CheckAt(1, 0, 5) && g_wb.CheckAt(1, 0, 5)->list, L"the link and the list are in the file");
    SheetCommand(IDX_SHOWSHEET);
    Check(!g_wb.sheets[0].hidden && SheetNow() == 0, L"showing a hidden sheet: " + g_lastSpoken);
    SheetCommand(IDX_UNHIDE);
    Check(!g_wb.RowHidden(0, 1) && !g_wb.ColHidden(0, 3) && g_lastSpoken.find(L"2 rows and 1 column shown again") == 0, L"hidden rows and columns come back: " + g_lastSpoken);
}

// The keys that move and select, as in Excel; also right after a cell was typed
static void TestKeys(const std::wstring& dir) {
    if (!OpenPath(dir + L"\\excel_sample.xlsx", true)) return;
    auto sel = [] { Area a = SheetSelection(); return RangeName(a.r1, a.c1, a.r2, a.c2); };
    struct { const wchar_t* typed; int key; bool ctrl; const wchar_t* ends; } after[] = {
        {L"7", VK_HOME, true, L"  A1"}, {L"7", VK_END, true, L"  F11"}, {L"7", VK_HOME, false, L"  A3"}, {L"7", VK_END, false, L"  F3"}, {L"7", VK_NEXT, false, L"  B23"},
        {L"7", VK_UP, true, L"  B1"}, {L"7", VK_RIGHT, true, L"  F3"}, {L"=1+2", VK_HOME, true, L"  A1"}};
    for (auto& t : after) {
        Go(L"B3");
        Type(t.typed);
        Key(t.key, t.ctrl);
        std::wstring at = g_lastSpoken;
        size_t n = wcslen(t.ends), p = at.find(t.ends);
        Check(!SheetEditing() && p != std::wstring::npos && (p + n == at.size() || at[p + n] == L',') && g_wb.Get(0, 2, 1).n == (t.typed[0] == L'=' ? 3 : 7), std::wstring(L"typed, and on with a key") + t.ends + L": " + at);
        SheetCommand(IDX_UNDO);
    }
    Go(L"B3");
    Type(L"=A2");
    Key(VK_HOME);
    Check(SheetEditing(), L"in a formula Home stays in its text");
    Key(VK_ESCAPE);
    Type(L"=SUM(");
    Key(VK_END, true);
    wchar_t box[50] = L"";
    GetWindowTextW(SheetEditBox(), box, 50);
    Is(box, L"=SUM(F11", L"and Ctrl+End chooses a cell for it");
    Key(VK_ESCAPE);
    Go(L"B2:C3");
    std::wstring way;
    for (int i = 0; i < 4; ++i) { Key(VK_RETURN); way += g_lastSpoken.substr(g_lastSpoken.rfind(L' ') + 1) + L" "; }
    Key(VK_TAB);
    way += g_lastSpoken.substr(g_lastSpoken.rfind(L' ') + 1) + L" ";
    Key(VK_RETURN, false, true);
    way += g_lastSpoken.substr(g_lastSpoken.rfind(L' ') + 1);
    Check(way == L"B3 C2 C3 B2 C2 B3" && sel() == L"B2:C3", L"Enter and Tab stay in the selected cells: " + way + L", " + sel());
    Type(L"8");
    Key(VK_RETURN);
    Check(sel() == L"B2:C3" && g_wb.Get(0, 2, 1).n == 8 && g_lastSpoken.find(L"C2") != std::wstring::npos, L"also after typing: " + g_lastSpoken);
    SheetCommand(IDX_UNDO);
    Go(L"B4");
    SheetCommand(IDX_SELALL);
    std::wstring all = sel();
    Key(VK_DOWN);
    Check(all == L"A1:F11" && g_lastSpoken.find(L"B5") != std::wstring::npos, L"Ctrl+A keeps the place: " + g_lastSpoken);
    SheetCommand(IDX_SELROW);
    Key(VK_DOWN, false, true);
    Is(g_lastSpoken, L"rows 5 to 6 selected", L"Shift+Space and Shift+Down");
    Key(VK_BACK, false, true);
    Check(g_lastSpoken.find(L"B5") != std::wstring::npos && !SheetEditing(), L"Shift+Backspace leaves the one cell: " + g_lastSpoken);
    Key('8', true, true);
    std::wstring region = sel();
    Key(VK_OEM_PERIOD, true);
    Key(VK_OEM_PERIOD, true);
    Check(region == L"A1:F7" && sel() == region, L"Ctrl+Shift+8 selects the filled cells around: " + region + L", a corner: " + g_lastSpoken);
    Go(L"A1:A1");
    SendMessageW(g_grid, WM_SYSKEYDOWN, VK_NEXT, 0);
    Is(g_lastSpoken, L"blank  K1", L"Alt+Page Down");
    Go(L"A1");
    SheetCommand(IDX_HIDEROWS);
    Go(L"B4");
    Key(VK_HOME, true);
    Check(g_lastSpoken.find(L"A2") != std::wstring::npos, L"Ctrl+Home goes to the first cell that is not hidden: " + g_lastSpoken);
}

// Data validation: every kind of rule from the dialog, in the file, and with cells that are copied, filled and moved
static void TestRules(const std::wstring& dir) {
    auto rule = [](const wchar_t* in) { g_lastSpoken.clear(); g_testInputs = {in}; SheetCommand(IDX_CHOICELIST); g_testInputs.clear(); return g_lastSpoken; };
    auto type = [](const std::wstring& cell, const std::wstring& t) { Go(cell); Type(t); g_lastSpoken.clear(); Key(VK_RETURN); bool open = SheetEditing(); std::wstring s = g_lastSpoken; if (open) Key(VK_ESCAPE); return (open ? L"refused: " : L"taken: ") + s; };
    SheetCommand(IDX_NEW);
    Go(L"B2:B10");
    std::wstring s = rule(L"type=1;op=0;1=5;2=99;title=Age;hint=In full years");
    Is(s, L"B2 to B10 take only: a whole number from 5 to 99. B2 to B10 selected", L"a rule for whole numbers");
    Go(L"B3");
    Is(g_lastSpoken, L"blank  B3. Age: In full years", L"the hint is said at the cell");
    for (auto& t : {std::pair<const wchar_t*, bool>{L"4", false}, {L"5.5", false}, {L"ಐದು", false}, {L"5", true}, {L"99", true}, {L"100", false}}) {
        s = type(L"B3", t.first);
        Check((s.find(L"taken") == 0) == t.second, std::wstring(t.first) + L" " + s);
    }
    struct { const wchar_t *cell, *in, *says, *good, *bad; } kinds[] = {
        {L"C2", L"type=2;op=4;1=0", L"C2 takes only: a number greater than 0", L"0.5", L"-1"},
        {L"C3", L"type=4;op=6;1=1-1-2027", L"C3 takes only: a date of at least ", L"5-1-2027", L"31-12-2026"},
        {L"C4", L"type=5;op=0;1=9:00;2=17:30", L"C4 takes only: a time from 9:00 AM to 5:30 PM", L"10:15", L"18:00"},
        {L"C5", L"type=6;op=7;1=10", L"C5 takes only: a text with a length of at most 10", L"9876543210", L"98765432101"},
        {L"C6", L"type=7;1==C6>B3", L"C6 takes only: =C6>B3 must be true", L"100", L"3"},
        {L"C7", L"type=3;1=Yes, No ,ಬಹುಶಃ", L"C7 has a list of values now. Alt+Down opens it", L"ಬಹುಶಃ", L"Perhaps"},
        {L"C8", L"type=1;op=2;1==B3", L"C8 takes only: a whole number equal to 99", L"99", L"98"},
        {L"C9", L"type=1;op=1;1=3;2=6", L"C9 takes only: a whole number not from 3 to 6", L"7", L"4"}};
    for (auto& k : kinds) {
        Go(k.cell);
        s = rule(k.in);
        std::wstring good = type(k.cell, k.good), bad = type(k.cell, k.bad);
        Check(s.find(k.says) == 0 && good.find(L"taken") == 0 && bad.find(L"refused") == 0, std::wstring(k.cell) + L": " + s + L" | " + good + L" | " + bad);
    }
    for (auto& w : {std::pair<const wchar_t*, const wchar_t*>{L"type=1;op=0;1=9;2=5", L"The minimum is more than the maximum."}, {L"type=1;op=2;1=abc", L"This is not a number."}, {L"type=4;op=2;1=12", L"This is not a date, such as 25-12-2026."},
                    {L"type=3;1=", L"Write the values, with commas between them."}, {L"type=7;1==SUM((", L"This formula does not work: =SUM(("}}) {
        Go(L"D2");
        s = rule(w.first);
        Check(s == w.second && !g_wb.CheckAt(0, 1, 3), L"the dialog says what is wrong: " + s);
    }
    // what happens with anything else
    Go(L"D2");
    rule(L"type=1;op=0;1=1;2=5;style=1;error=Only 1 to 5;blank=0");
    s = type(L"D2", L"9");
    Check(s.find(L"refused: Only 1 to 5") == 0 && s.find(L"Keep it?") != std::wstring::npos, L"a warning asks: " + s);
    Go(L"D2");
    rule(L"style=2");
    s = type(L"D2", L"9");
    Check(s.find(L"taken") == 0 && s.find(L"Only 1 to 5") != std::wstring::npos && At(0, L"D2") == L"9", L"information only says it: " + s);
    Go(L"D2");
    rule(L"style=0");
    SheetCommand(IDX_EDITCELL);
    SetWindowTextW(SheetEditBox(), L"");
    Key(VK_RETURN);
    Check(SheetEditing() && g_lastSpoken == L"Only 1 to 5", L"an empty cell is not taken when it is not allowed");
    Key(VK_ESCAPE);
    Check(rule(L"style=0").find(L"1 cell has something else now") != std::wstring::npos, L"what is against a new rule is counted: " + g_lastSpoken);
    // copying, filling, and a rule with cells beside it
    Go(L"E2");
    rule(L"type=7;1==E2>D2");
    SheetCommand(IDX_COPY);
    Go(L"E4:E5");
    SheetCommand(IDX_PASTE);
    Check(g_wb.RuleText(0, 4, 4) == L"=E5>D5 must be true" && g_wb.RuleText(0, 1, 4) == L"=E2>D2 must be true" && g_wb.RuleText(0, 2, 4).empty(), L"a copied cell brings its rule: " + g_wb.RuleText(0, 4, 4));
    SheetCommand(IDX_UNDO);
    Check(g_wb.RuleText(0, 4, 4).empty(), L"and undo takes it away");
    Go(L"E2:E6");
    SheetCommand(IDX_FILLDOWN);
    Check(g_wb.RuleText(0, 5, 4) == L"=E6>D6 must be true", L"filling down brings it: " + g_wb.RuleText(0, 5, 4));
    Go(L"E4");
    rule(L"all=1;1==E4>=D4");
    Check(g_wb.RuleText(0, 2, 4) == L"=E3>=D3 must be true" && g_wb.RuleText(0, 1, 4) == L"=E2>D2 must be true", L"all cells with the same rule are changed: " + g_wb.RuleText(0, 2, 4) + L" " + g_wb.RuleText(0, 1, 4));
    Go(L"E4");
    rule(L"all=0;1==E4=1");
    Check(g_wb.RuleText(0, 2, 4) == L"=E3>=D3 must be true" && g_wb.RuleText(0, 3, 4) == L"=E4=1 must be true" && g_wb.RuleText(0, 4, 4) == L"=E5>=D5 must be true", L"or only this one: " + g_wb.RuleText(0, 4, 4));
    Go(L"E2:E6");
    rule(L"clear");
    Check(!g_wb.HasRules(0, {1, 4, 5, 4}), L"and a rule is cleared: " + g_lastSpoken);
    std::wstring file = dir + L"\\rules_saved.xlsx";
    Check(SaveWorkbookTo(file) && OpenPath(file, true), L"a workbook with rules is saved and opened");
    Check(g_wb.RuleText(0, 4, 1) == L"a whole number from 5 to 99" && g_wb.RuleText(0, 5, 2) == L"=C6>B3 must be true" && g_wb.Choices(0, 6, 2).size() == 3 && g_wb.CheckAt(0, 1, 1)->prompt == L"In full years", L"the rules are in the file");
    // one list leads to the next, and cells that are cut take their rules with them
    CloseWorkbookWindow();
    NewWorkbook();
    Put(L"H1", L"Mysuru"); Put(L"H2", L"Mandya"); Put(L"I1", L"Karwar"); Put(L"I2", L"Ankola"); Put(L"I3", L"Kumta");
    Put(L"A2", L"H1:H2"); Put(L"A3", L"I1:I3"); Put(L"C2", L"2");
    Go(L"B2:B3");
    rule(L"type=3;1==INDIRECT(A2)");
    Check(g_wb.Choices(0, 1, 1).size() == 2 && g_wb.Choices(0, 2, 1).size() == 3 && g_wb.Choices(0, 2, 1)[1] == L"Ankola", L"a list that depends on the cell beside it: " + g_lastSpoken);
    Go(L"B4");
    rule(L"type=3;1==OFFSET($I$1,0,0,C2)");
    Check(g_wb.Choices(0, 3, 1).size() == 2, L"a list as long as another cell says");
    Go(L"B5");
    rule(L"type=3;1==IF(C2=2,$H$1:$H$2,$I$1:$I$3)");
    Check(g_wb.Choices(0, 4, 1).size() == 2, L"one of two lists");
    Go(L"D2:D6");
    rule(L"type=7;1==D2>C2");
    Go(L"D3:D4");
    SheetCommand(IDX_CUT);
    Go(L"F10");
    SheetCommand(IDX_PASTE);
    Check(g_wb.RuleText(0, 9, 5) == L"=F10>C3 must be true" && g_wb.RuleText(0, 10, 5) == L"=F11>C4 must be true" && !g_wb.CheckAt(0, 2, 3) && !g_wb.CheckAt(0, 3, 3) && g_wb.RuleText(0, 1, 3) == L"=D2>C2 must be true" &&
          g_wb.RuleText(0, 5, 3) == L"=D6>C6 must be true", L"cut cells take their rules along: " + g_wb.RuleText(0, 9, 5) + L", " + g_wb.RuleText(0, 5, 3));
    SheetCommand(IDX_UNDO);
    Check(!g_wb.CheckAt(0, 9, 5) && g_wb.RuleText(0, 3, 3) == L"=D4>C4 must be true", L"and back with undo");
    // as Excel writes them
    if (!OpenPath(dir + L"\\excel_rules.xlsx", true)) { Check(false, L"excel_rules.xlsx is missing: run tests\\make_excel_like.py"); return; }
    Go(L"B2");
    Is(g_lastSpoken, L"17  B2. Age: In full years", L"the hint of a file of Excel");
    Check(g_wb.Choices(0, 4, 0).size() == 3, L"a list on another sheet");
    Go(L"A3:A4");
    rule(L"type=3;1=X,Y");
    Check(g_wb.Choices(0, 2, 0).size() == 2 && g_wb.Choices(0, 1, 0).size() == 3 && g_wb.Choices(0, 4, 0).size() == 3, L"a part of it gets another list");
    Go(L"A1:A30");
    rule(L"clear");
    Go(L"D2:D4");
    rule(L"clear");
    Check(g_wb.RuleText(0, 4, 3) == L"=D5>B5 must be true", L"the rest of a rule stays right: " + g_wb.RuleText(0, 4, 3));
    file = dir + L"\\rules_changed.xlsx";
    Check(SaveWorkbookTo(file) && OpenPath(file, true) && !g_wb.CheckAt(0, 1, 0) && g_wb.RuleText(0, 4, 3) == L"=D5>B5 must be true" && g_wb.sheets[0].checks.size() == 2, L"and so it is saved");
}

static void TestCsvKept(const std::wstring& dir) {
    std::wstring f = dir + L"\\kept.csv";
    std::string was = "a,b,c,d,e\r\n12345678901234567890,1.50,2026-12-01,+919880012345,\"1,25,000\"\r\n007,1e5,12:30,3.0%,5\r\n";
    if (FILE* h = _wfopen(f.c_str(), L"wb")) { fwrite(was.data(), 1, was.size(), h); fclose(h); }
    Check(OpenPath(f, true) && g_wb.Get(0, 1, 1).n == 1.5 && g_wb.Get(0, 1, 4).n == 125000, L"numbers of a .csv file count as numbers");
    Put(L"E3", L"6");
    Put(L"A5", L"ಹೊಸ");
    SheetCommand(IDX_SAVE);
    std::string now;
    if (FILE* h = _wfopen(f.c_str(), L"rb")) { char b[4096]; now.assign(b, fread(b, 1, sizeof b, h)); fclose(h); }
    was.replace(was.rfind(",5\r\n"), 2, ",6");
    Check(now == "\xEF\xBB\xBF" + was + "\r\n\xE0\xB2\xB9\xE0\xB3\x8A\xE0\xB2\xB8\r\n", L"what was not changed in a .csv file is written as it was: " + Utf8ToWide(now));
}

// The whole workbook in words
static std::wstring Dump() {
    std::wstring o;
    for (int s = 0; s < (int)g_wb.sheets.size(); ++s) {
        auto& sh = g_wb.sheets[s];
        o += L"[" + sh.name + (sh.hidden ? L", hidden" : L"") + L"]";
        int rows, cols;
        g_wb.Extent(s, rows, cols);
        for (int r = 0; r < rows; ++r) {
            if (g_wb.RowHidden(s, r)) o += L"(row " + std::to_wstring(r + 1) + L" hidden)";
            for (int c = 0; c < cols; ++c) {
                std::wstring e = g_wb.EditText(s, r, c), look = CellLookWords(g_wb, g_wb.StyleAt(s, r, c)), link = g_wb.LinkAt(s, r, c), note = g_wb.CommentAt(s, r, c);
                FontInfo f = g_wb.Font(g_wb.StyleAt(s, r, c));
                if (f.b) look += L"b";
                if (f.i) look += L"i";
                if (e.empty() && look.empty() && link.empty() && note.empty()) continue;
                o += Addr(r, c) + L"=" + e + L"/" + g_wb.Shown(s, r, c) + L"/" + g_wb.FormatCode(g_wb.StyleAt(s, r, c)) + L"/" + look + L"/" + link + L"/" + note + L";";
            }
        }
        for (int c = 0; c < 40; ++c) if (g_wb.ColHidden(s, c)) o += L"(column " + ColName(c) + L" hidden)";
        std::vector<std::wstring> m;
        for (auto& a : sh.merges) m.push_back(Addr(a.r1, a.c1) + L":" + Addr(a.r2, a.c2));
        std::sort(m.begin(), m.end());
        for (auto& x : m) o += L"(" + x + L" merged)";
    }
    return o;
}
static std::wstring Differs(const std::wstring& a, const std::wstring& b) {
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    size_t f = i > 60 ? i - 60 : 0;
    return a == b ? L"" : L" ..." + a.substr(f, 160) + L" <> ..." + b.substr(f, 160);
}
// Everyday commands one after another in any order: undo goes back over all of them, redo does them again, and the file has it all.
static void TestAnyOrder(const std::wstring& dir) {
    std::mt19937 rnd(35);
    auto pick = [&](int n) { return (int)(rnd() % (unsigned)n); };
    for (int round = 0; round < 6; ++round) {
        CloseWorkbookWindow();
        NewWorkbook();
        std::vector<std::wstring> was{Dump()}, done;
        std::wstring wrong;
        for (int i = 0; i < 60; ++i) {
            int r = pick(12), c = pick(7), h = pick(3), w = pick(3);
            std::wstring cell = Addr(r, c), area = cell + L":" + Addr(r + h, c + w), what;
            static const wchar_t* values[] = {L"12", L"3.5", L"Asha", L"ರಾಮ", L"=A1+1", L"=SUM(A1:C4)", L"25%", L"5-3-2026", L"ಸೋಮವಾರ", L"=B2&\"x\"", L"Item 1"};
            static const int plain[] = {IDX_BOLD, IDX_ITALIC, IDX_FILLDOWN, IDX_FILLRIGHT, IDX_CLEAR, IDX_ROWABOVE, IDX_COLLEFT, IDX_DELROWS, IDX_DELCOLS, IDX_MERGE, IDX_UNMERGE, IDX_BORDERALL, IDX_BORDERBOX, IDX_BORDERNONE, IDX_HIDEROWS, IDX_HIDECOLS, IDX_UNHIDE, IDX_SERIES, IDX_CENTER, IDX_WRAP};
            int k = pick(12);
            g_testInputs.clear();
            if (k < 4) { what = values[pick(11)]; Put(cell, what); what = L"typing " + what; }
            else if (k < 9) { int id = plain[pick(20)]; what = L"command " + std::to_wstring(id); Go(area); if (id == IDX_SERIES) g_testInputs = {L"4", L"yes"}; if (id == IDX_MERGE) g_testInputs = {L"yes"}; SheetCommand(id); }
            else if (k == 9) { what = L"color"; Go(area); g_testInputs = {pick(2) ? L"Yellow" : L"Red"}; SheetCommand(pick(2) ? IDX_CELLCOLOR : IDX_TEXTCOLOR); }
            else if (k == 10) { what = L"copy and paste"; Go(area); SheetCommand(pick(3) ? IDX_COPY : IDX_CUT); Go(Addr(pick(14), pick(8))); SheetCommand(pick(4) ? IDX_PASTE : IDX_PASTEVALUES); }
            else { what = L"link or sheet"; Go(cell); int z = pick(4); g_testInputs = {z == 0 ? L"example.org" : L"S" + std::to_wstring(i)}; SheetCommand(z == 0 ? IDX_LINK : z == 1 ? IDX_COPYSHEET : z == 2 ? IDX_NEWSHEET : IDX_PREVSHEET); }
            g_testInputs.clear();
            std::wstring now = Dump();
            if (now != was.back()) { was.push_back(now); done.push_back(what + L" at " + area); }
        }
        std::wstring all = was.back();
        // undo: each step may only lead to a state that was there, in order
        int at = (int)was.size() - 1, steps = 0;
        while (g_wb.CanUndo() && steps++ < 400) {
            SheetCommand(IDX_UNDO);
            std::wstring now = Dump();
            if (now == was[at]) continue;  // a command that changed nothing to be seen
            if (at && now == was[at - 1]) { --at; continue; }
            wrong = L"undo of " + (at ? done[at - 1] : L"") + (at ? Differs(now, was[at - 1]) : L"");
            break;
        }
        Check(wrong.empty() && at == 0, L"round " + std::to_wstring(round + 1) + L": undo goes back over " + std::to_wstring(done.size()) + L" steps " + wrong);
        steps = 0;
        while (g_wb.CanRedo() && steps++ < 400) SheetCommand(IDX_REDO);
        std::wstring now = Dump();
        Check(now == all, L"and redo does them again" + Differs(now, all));
        std::wstring file = dir + L"\\excel_any.xlsx";
        bool ok = SaveWorkbookTo(file) && OpenPath(file, true);
        now = Dump();
        Check(ok && now == all, L"and the file has it all" + Differs(now, all));
    }
}

static void TestTrouble(const std::wstring& dir) {
    // another program writes the file while it is open here (the self-test answers No)
    std::wstring shared = dir + L"\\excel_shared.xlsx";
    CopyFileW((dir + L"\\excel_sample.xlsx").c_str(), shared.c_str(), FALSE);
    OpenPath(shared, true);
    Put(L"A1", L"mine");
    Sleep(20);
    HANDLE h = CreateFileW(shared.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    SetFileTime(h, nullptr, nullptr, &now);
    CloseHandle(h);
    SheetCommand(IDX_SAVE);
    Check(g_wb.modified && g_lastSpoken.find(L"Another program has changed this file") == 0, L"a file that another program changed is not written over without asking");
    std::wstring bad = dir + L"\\broken.xlsx";
    if (FILE* f = _wfopen(bad.c_str(), L"wb")) { fputs("this is not a workbook", f); fclose(f); }
    bool no = !OpenPath(bad, true);
    Check(no && g_lastSpoken.find(L"Could not open") == 0, L"a broken file is refused: " + g_lastSpoken);
    NewWorkbook();
    Put(L"A1", L"5");
    no = !SaveWorkbookTo(dir + L"\\no such folder\\x.xlsx");
    Check(no && g_wb.modified, L"a failed save says so and the change stays: " + g_lastSpoken);
    Put(L"A2", L"=A3");
    Put(L"A3", L"=A2");
    Go(L"A3");
    Check(g_lastSpoken.find(L"not up to date") != std::wstring::npos, L"a formula that depends on itself is told: " + g_lastSpoken);
    CloseWorkbookWindow();
    Check(!WorkbookOpen(), L"the workbook window closes");
}

void TestWorkbooks(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestKeys();
    TestFormulas();
    TestTyping();
    TestSample(dir);
    TestBig(dir);
    TestLists(dir);
    TestLooks(dir);
    TestAnyOrder(dir);
    TestKeys(dir);
    TestRules(dir);
    TestCsvKept(dir);
    TestTrouble(dir);
}
