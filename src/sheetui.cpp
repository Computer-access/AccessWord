// The Excel workbook window: cells with a cursor, a line above them where a cell is edited, and the
// commands. See HANDOFF.md, "Excel workbooks".

#include "guard.h"
#include "recover.h"
#include "sheetui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <functional>

#include "app.h"
#include "apps.h"
#include "context.h"
#include "quickres.h"
#include "quick.h"
#include "oldopen.h"
#include "gridacc.h"
#include "pdfexport.h"
#include "pdfres.h"
#include "print.h"
#include "sheetdlg.h"
#include "sheetres.h"
#include "sort.h"

using namespace xl;

HWND g_book, g_grid;
Workbook g_wb;

static HWND g_nameBox, g_line, g_lines, g_bookStatus;  // cell name, edit boxes for one line and for several
static HACCEL g_keys;
static bool g_editing, g_overwrite;   // overwrite: started by typing, the arrows leave the cell
static WNDPROC g_lineProc;
static int g_sheet;
static int g_r, g_c, g_er, g_ec;      // the cursor's cell, and the other corner of the selection
static int g_top, g_left;             // first row and column on the screen
struct Place { int r = 0, c = 0, top = 0, left = 0; };
static std::vector<Place> g_places;
static std::wstring g_later;
static const UINT_PTR kLater = 1;
static std::wstring g_what, g_with;
static bool g_case, g_whole, g_everySheet;
static long g_bookId;                 // another number for each opened workbook

static struct {
    DWORD seq = 0;
    long book = -1;
    int sheet = 0;
    Area area;
    std::vector<int> rows;            // the copied rows, without the hidden ones
    bool cut = false;
    std::vector<std::pair<std::pair<int, int>, Cell>> cells;
} g_clip;

static const int kNameBox = 601, kLine = 602, kLines = 603;

// ---------------------------------------------------------------- speech and messages
static void Status(const std::wstring& s) { if (g_bookStatus) SendMessageW(g_bookStatus, SB_SETTEXTW, 1, (LPARAM)s.c_str()); }
// A command can close a dialog or the edit line. The cells get the focus at the end of the command, when it is
// known what to read, so that one reading says it all.
static int g_working;
static bool g_focusWaits, g_fromMenu, g_told;
static std::wstring g_onFocus, g_said;
static const UINT_PTR kPlain = 2, kLineText = 3, kShow = 4;

static void SayAfter(const std::wstring& s);
static void Say(const std::wstring& s, bool interrupt = true) {
    if (g_fromMenu && !g_focusWaits) { SayAfter(s); return; }  // a menu that closes stops the speech
    KillTimer(g_book, kLater);
    g_later.clear();
    Status(s);
    if (g_focusWaits) { g_said = g_lastSpoken = s; return; }
    SendSpeech(s, interrupt);
}
// After the screen reader has read the cell.
static void SayAfter(const std::wstring& s) {
    if (s.empty()) return;
    Status(s);
    if (g_autoTest) { g_lastSpoken += L" | " + s; return; }
    g_later = s;
    SetTimer(g_book, kLater, 500, nullptr);
}
// Before a dialog: Windows gives the focus back to where it was, and the screen reader would read the old cell
// before the new one. So it goes back to the window, and the cells get it at the end of the command.
static void LeaveCells() {
    if (!g_working || !g_grid || GetFocus() != g_grid) return;
    g_focusWaits = true;
    SetFocus(g_book);
}
static INT_PTR Dialog(int id, DLGPROC proc, LPARAM l) {
    LeaveCells();
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(id), g_book, proc, l);
}
static bool AskText(const std::wstring& title, const std::wstring& label, std::wstring& value) {
    LeaveCells();
    return Prompt(title, label, value, g_book);
}
static void Show(const std::wstring& title, const std::wstring& text) {
    LeaveCells();
    ShowText(title, text, g_book);
}
static int Ask(const std::wstring& text, UINT flags) {
    LeaveCells();
    return Msg(text, flags, g_book);
}
static void Refuse(const std::wstring& why) { Ask(why, MB_ICONEXCLAMATION); }

static std::wstring Low(std::wstring s);
static Area Used(Area a);
static struct { bool on = false; DWORD a = 0, len = 0; int r = 0, c = 0, fr = 0, fc = 0; } g_point;  // the text of the reference; the cell, and where the range began
static bool IsText(int r, int c);
static std::wstring NewHeads();

// ---------------------------------------------------------------- the cursor
int SheetNow() { return g_sheet; }
bool SheetEditing() { return g_editing; }
bool WorkbookOpen() { return g_book != nullptr; }

static Area Whole(Area a) {  // merged cells are in or out as a whole
    for (bool again = true; again;) {
        again = false;
        for (auto& m : g_wb.sheets[g_sheet].merges)
            if (m.Meets(a) && !m.Inside(a)) {
                a = {std::min(a.r1, m.r1), std::min(a.c1, m.c1), std::max(a.r2, m.r2), std::max(a.c2, m.c2)};
                again = true;
            }
    }
    return a;
}
// The cell that is worked on is the first corner of the selection, or a cell inside it: after Ctrl+A, and with Enter and Tab in
// selected cells. Then the corner is kept here. It holds only as long as nothing has moved the cursor or the other corner.
static struct { int r = -1, c, ar, ac, er, ec; } g_first;
static bool Inside() { return g_first.r >= 0 && g_first.ar == g_r && g_first.ac == g_c && g_first.er == g_er && g_first.ec == g_ec; }
static void SelectFrom(int r, int c, int er, int ec) { g_er = er; g_ec = ec; g_first = {r, c, g_r, g_c, er, ec}; }  // the cursor stays
Area SheetSelection() {
    int r = Inside() ? g_first.r : g_r, c = Inside() ? g_first.c : g_c;
    return Whole({std::min(r, g_er), std::min(c, g_ec), std::max(r, g_er), std::max(c, g_ec)});
}
static bool OneCell() {
    Area a = SheetSelection();
    const Area* m = g_wb.MergeAt(g_sheet, g_r, g_c);
    return a.One() || (m && a.Inside(*m));
}

static std::wstring CellPlace(int r, int c) {
    const Area* m = g_wb.MergeAt(g_sheet, r, c);
    return m ? Addr(m->r1, m->c1) + L" to " + Addr(m->r2, m->c2) + L", merged" : Addr(r, c);
}
static std::wstring CellText(int s, int r, int c) {
    std::wstring t = g_wb.Shown(s, r, c);
    size_t a = t.find_first_not_of(L" \t\r\n");
    if (a == std::wstring::npos) return L"";
    t = t.substr(a, t.find_last_not_of(L" \t\r\n") - a + 1);
    Value v = g_wb.ValueOf(s, r, c);
    if (v.t == V_NUM && v.n < 0 && t.find(L'-') == std::wstring::npos) t += L", negative";  // (1,250.00) is read without the brackets
    return t;
}
// "₹ 625.00  D2, formula"
static std::wstring CellWords(int r, int c) {
    const Cell* x = g_wb.At(g_sheet, r, c);
    std::wstring t = CellText(g_sheet, r, c);
    std::wstring s = (t.empty() ? L"blank" : t) + L"  " + CellPlace(r, c);
    if (x && x->f) s += x->stale ? L", formula, value not up to date" : L", formula";
    if (!g_wb.CommentAt(g_sheet, r, c).empty()) s += L", has comment";
    if (!g_wb.LinkAt(g_sheet, r, c).empty()) s += L", link";
    const Validation* v = g_wb.CheckAt(g_sheet, r, c);
    if (v && v->list) s += L", list";
    if (g_wb.RowHidden(g_sheet, r)) s += L", hidden row";
    return s;
}
static std::wstring AreaWords(const Area& a) {
    if (a.r1 == 0 && a.r2 == kMaxRow - 1 && a.c1 == 0 && a.c2 == kMaxCol - 1) return L"whole sheet";
    if (a.r1 == 0 && a.r2 == kMaxRow - 1) return a.c1 == a.c2 ? L"column " + ColName(a.c1) : L"columns " + ColName(a.c1) + L" to " + ColName(a.c2);
    if (a.c1 == 0 && a.c2 == kMaxCol - 1) return a.r1 == a.r2 ? L"row " + std::to_wstring(a.r1 + 1) : L"rows " + std::to_wstring(a.r1 + 1) + L" to " + std::to_wstring(a.r2 + 1);
    return a.One() ? Addr(a.r1, a.c1) : Addr(a.r1, a.c1) + L" to " + Addr(a.r2, a.c2);
}
static std::wstring Count(double n, const wchar_t* one, const wchar_t* many) { return GeneralNumber(n) + L" " + (n == 1 ? one : many); }

static int Scale(int px) {
    typedef UINT(WINAPI * Fn)(HWND);
    static Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT d = fn && g_book ? fn(g_book) : 96;
    return MulDiv(px, d ? d : 96, 96);
}
static int RowPx(int r) { return g_wb.RowHidden(g_sheet, r) ? 0 : Scale(24); }
static int ColPx(int c) { return g_wb.ColHidden(g_sheet, c) ? 0 : Scale(std::max(12, std::min(700, (int)(g_wb.ColWidth(g_sheet, c) * 9 + 8)))); }
static int HeadW() { return Scale(56); }
static int HeadH() { return Scale(24); }

static bool CellRect(int r, int c, RECT& o) {
    if (r < g_top || c < g_left) return false;
    RECT rc;
    GetClientRect(g_grid, &rc);
    int x = HeadW(), y = HeadH();
    for (int i = g_left; i < c && x < rc.right; ++i) x += ColPx(i);
    for (int i = g_top; i < r && y < rc.bottom; ++i) y += RowPx(i);
    const Area* m = g_wb.MergeAt(g_sheet, r, c);
    int w = 0, h = 0;
    for (int i = c; i <= (m ? std::min(m->c2, c + 60) : c); ++i) w += ColPx(i);
    for (int i = r; i <= (m ? std::min(m->r2, r + 60) : r); ++i) h += RowPx(i);
    o = {x, y, x + w, y + h};
    return x < rc.right && y < rc.bottom;
}
static void PlaceOnScreen(RECT& o) {
    RECT r;
    if (!g_grid || !CellRect(g_r, g_c, r)) return;
    MapWindowPoints(g_grid, nullptr, (POINT*)&r, 2);
    o = r;
}

static void Bars() {
    int rows, cols;
    g_wb.Used(g_sheet, rows, cols);
    SCROLLINFO si{sizeof(si), SIF_ALL, 0, std::max(rows + 40, g_top + 60), 20, g_top, 0};
    SetScrollInfo(g_grid, SB_VERT, &si, TRUE);
    si.nMax = std::max(cols + 10, g_left + 20);
    si.nPage = 6;
    si.nPos = g_left;
    SetScrollInfo(g_grid, SB_HORZ, &si, TRUE);
}
static void Scroll(int r, int c) {  // brings the cell into view
    RECT rc;
    GetClientRect(g_grid, &rc);
    if (r < g_top) g_top = r;
    if (c < g_left) g_left = c;
    int y = HeadH();
    for (int i = r; i >= g_top; --i) { y += RowPx(i); if (y > rc.bottom) { if (i < r) g_top = i + 1; else g_top = r; break; } }
    int x = HeadW();
    for (int i = c; i >= g_left; --i) { x += ColPx(i); if (x > rc.right) { if (i < c) g_left = i + 1; else g_left = c; break; } }
    Bars();
}

static void Title() {
    std::wstring name = L"New workbook";
    if (!g_wb.path.empty()) name = g_wb.path.substr(g_wb.path.find_last_of(L"\\/") + 1);
    std::wstring t = name + (g_wb.modified ? L" *" : L"") + L" - " + g_wb.sheets[g_sheet].name + L" - " + AppTitle(APP_SHEET);
    static std::wstring shown;
    static HWND of;
    if (t == shown && of == g_book) return;
    shown = t;
    of = g_book;
    SetWindowTextW(g_book, t.c_str());
}

// The parts of an area without its hidden rows, and how many rows those are
static std::vector<Area> Visible(const Area& a, int& hidden) {
    std::vector<Area> v;
    int from = a.r1;
    hidden = 0;
    for (auto& r : g_wb.sheets[g_sheet].rows) {
        if (!r.second.hidden || r.first < a.r1 || r.first > a.r2) continue;
        ++hidden;
        if (r.first > from) v.push_back({from, a.c1, r.first - 1, a.c2});
        from = r.first + 1;
    }
    if (from <= a.r2) v.push_back({from, a.c1, a.r2, a.c2});
    return v;
}
static std::wstring HiddenWords(int n) { return n ? L". " + Count(n, L"hidden row", L"hidden rows") + (n == 1 ? L" stays as it is" : L" stay as they are") : L""; }

// Sum, average and count of the selection
static bool Sums(const Area& a, double& sum, double& nums, double& full, bool all = false) {
    sum = nums = full = 0;
    g_wb.Each(Ref{g_sheet, a.r1, a.c1, a.r2, a.c2}, [&](int r, int, const CV& v) { if (!all && g_wb.RowHidden(g_sheet, r)) return; ++full; if (v.t == V_NUM) { ++nums; sum += v.n; } });
    return nums > 0;
}
static std::wstring SumWords(const Area& a) {
    double sum, n, full;
    std::wstring s;
    if (Sums(a, sum, n, full)) {
        std::wstring f = g_wb.FormatCode(g_wb.StyleAt(g_sheet, a.r1, a.c1));
        if (IsDateFormat(f) || f == L"@") f = L"General";
        s = L"Sum " + FormatValue(Value::Num(RoundDec(sum, 9)), f, false) + L", average " + GeneralNumber(sum / n) + L", " + Count(n, L"number", L"numbers");
    }
    if (full > n) s += (s.empty() ? L"" : L", ") + Count(full, L"filled cell", L"filled cells");
    return s;
}

// What the screen shows of the cursor and the selection, to draw only what a step changes: a screen full of cells takes long on a slow computer.
static struct { int sheet = -1, top = 0, left = 0, r = 0, c = 0; Area a; } g_drawn;
static void Redraw(const Area& a) {  // these cells and their headings
    RECT rc;
    GetClientRect(g_grid, &rc);
    int x1 = HeadW(), y1 = HeadH();
    for (int i = g_left; i < a.c1 && x1 < rc.right; ++i) x1 += ColPx(i);
    for (int i = g_top; i < a.r1 && y1 < rc.bottom; ++i) y1 += RowPx(i);
    int x2 = x1, y2 = y1;
    for (int i = std::max(a.c1, g_left); i <= a.c2 && x2 < rc.right; ++i) x2 += ColPx(i);
    for (int i = std::max(a.r1, g_top); i <= a.r2 && y2 < rc.bottom; ++i) y2 += RowPx(i);
    for (RECT q : {RECT{x1 - 1, y1 - 1, x2 + 1, y2 + 1}, RECT{x1 - 1, 0, x2 + 1, HeadH() + 1}, RECT{0, y1 - 1, HeadW() + 1, y2 + 1}}) InvalidateRect(g_grid, &q, FALSE);
}
static Area CursorArea() { const Area* m = g_wb.MergeAt(g_sheet, g_r, g_c); return m ? *m : Area{g_r, g_c, g_r, g_c}; }
static void ShowStatus() {
    KillTimer(g_book, kShow);
    SetWindowTextW(g_nameBox, Addr(g_r, g_c).c_str());
    std::wstring s = g_wb.sheets[g_sheet].name + L"   " + AreaWords(SheetSelection());
    if (!OneCell()) { std::wstring m = SumWords(SheetSelection()); if (!m.empty()) s += L"   " + m; }
    SendMessageW(g_bookStatus, SB_SETTEXTW, 0, (LPARAM)s.c_str());
    Title();
    if (g_drawn.sheet < 0) InvalidateRect(g_grid, nullptr, FALSE);
    else { Redraw(g_drawn.a); Redraw(SheetSelection()); Redraw(CursorArea()); const Area* m = g_wb.MergeAt(g_sheet, g_drawn.r, g_drawn.c); Redraw(m ? *m : Area{g_drawn.r, g_drawn.c, g_drawn.r, g_drawn.c}); }
    g_drawn = {g_sheet, g_top, g_left, g_r, g_c, SheetSelection()};
}
// Everything on the screen that shows where the cursor is. moved: nothing but the cursor and the selection has changed. Then the screen reader gets
// the cell first, and the screen follows a moment later; while it is drawn, the program could not answer.
static void ShowCursor2(bool moved = false) {
    Scroll(g_r, g_c);
    // a moment later, or NVDA reads a letter of the new text when an arrow has just left the line
    if (!g_editing) SetTimer(g_book, kLineText, 200, nullptr);
    if (!moved || g_drawn.sheet != g_sheet || g_drawn.top != g_top || g_drawn.left != g_left) g_drawn.sheet = -1;
    if (moved && !g_autoTest) SetTimer(g_book, kShow, KillTimer(g_book, kShow) ? 10 : 30, nullptr);  // also while a key is held down
    else ShowStatus();
}
static std::wstring HereWords() { return OneCell() ? CellWords(g_r, g_c) : AreaWords(SheetSelection()) + L" selected"; }
static void TellFocus(const std::wstring& text) {
    GridFocus(g_grid, text);
    // when the screen reader asks again later, only the cell and not the message with it
    if (text != HereWords()) SetTimer(g_book, kPlain, 1000, nullptr);
}
static void Read(const std::wstring& text) {
    g_lastSpoken = text;
    if (GetFocus() == g_grid && !g_focusWaits) TellFocus(text); else g_onFocus = text;
}
struct Work {
    Work() { ++g_working; }
    ~Work() {
        if (--g_working) return;
        bool waits = g_focusWaits;
        g_focusWaits = false;
        if (waits && g_grid && !g_editing) {
            if (g_onFocus.empty()) g_onFocus = HereWords();
            if (!g_said.empty()) g_onFocus = g_said + (g_said.back() == L'.' ? L" " : L". ") + g_onFocus;
            std::wstring t;
            t.swap(g_onFocus);
            TellFocus(t);  // before the focus moves: a screen reader may ask at once
            if (GetFocus() != g_grid) { g_told = true; SetFocus(g_grid); g_told = false; }
        }
        g_said.clear();
    }
};
static std::wstring HintWords() {  // of data validation, said when the cursor comes to the cell
    const Validation* v = g_wb.CheckAt(g_sheet, g_r, g_c);
    if (!v || !v->tells || (v->title.empty() && v->prompt.empty())) return L"";
    std::wstring t = v->title + (v->title.empty() || v->prompt.empty() ? L"" : L": ") + v->prompt;
    for (auto& c : t) if (c == L'\r' || c == L'\n') c = L' ';
    return L". " + t;
}
static void ReadCursor(const std::wstring& before = L"") {
    std::wstring t = before.empty() ? L"" : before + (before.back() == L'.' ? L" " : L". ");
    t += NewHeads();
    Read(t + HereWords() + (OneCell() ? HintWords() : L""));
}
static void Settle(int& r, int& c) {
    r = std::max(0, std::min(kMaxRow - 1, r));
    c = std::max(0, std::min(kMaxCol - 1, c));
    if (const Area* m = g_wb.MergeAt(g_sheet, r, c)) { r = m->r1; c = m->c1; }
}
static void GoTo(int r, int c, const std::wstring& before = L"") {
    Settle(r, c);
    g_first.r = -1;
    g_r = g_er = r;
    g_c = g_ec = c;
    ShowCursor2(true);
    ReadCursor(before);
}
static void Extend(int r, int c) {
    int fr = Inside() ? g_first.r : g_r, fc = Inside() ? g_first.c : g_c;
    SelectFrom(fr, fc, std::max(0, std::min(kMaxRow - 1, r)), std::max(0, std::min(kMaxCol - 1, c)));
    if (!SheetSelection().Has(g_r, g_c)) { g_r = fr; g_c = fc; }
    Scroll(g_er, g_ec);
    int top = g_top, left = g_left;
    ShowCursor2(true);
    if (g_top != top || g_left != left) { g_top = top; g_left = left; g_drawn.sheet = -1; InvalidateRect(g_grid, nullptr, FALSE); }
    Bars();
    std::wstring t = CellText(g_sheet, g_er, g_ec);
    Area a = SheetSelection();
    bool rows = a.c1 == 0 && a.c2 == kMaxCol - 1, cols = a.r1 == 0 && a.r2 == kMaxRow - 1;
    if (OneCell() || rows || cols) ReadCursor();  // of whole columns the last cell says nothing
    else Read((t.empty() ? L"blank" : t) + L"  " + Addr(g_er, g_ec) + L". " + AreaWords(SheetSelection()) + L" selected");
}
static void Refresh() {
    if (!g_book) return;
    ShowCursor2();
}

static bool ShiftDown() { return GetKeyState(VK_SHIFT) < 0; }
static bool CtrlDown() { return GetKeyState(VK_CONTROL) < 0; }

static bool Filled(int r, int c) { return r >= 0 && c >= 0 && r < kMaxRow && c < kMaxCol && g_wb.Get(g_sheet, r, c).t != V_EMPTY; }

// One step with an arrow: over hidden rows and columns, and past a merged cell as a whole.
static bool Step(int& r, int& c, int dr, int dc) {
    int nr = r, nc = c;
    if (const Area* m = g_wb.MergeAt(g_sheet, r, c)) {
        if (dr > 0) nr = m->r2;
        if (dr < 0) nr = m->r1;
        if (dc > 0) nc = m->c2;
        if (dc < 0) nc = m->c1;
    }
    for (;;) {
        nr += dr;
        nc += dc;
        if (nr < 0 || nc < 0 || nr >= kMaxRow || nc >= kMaxCol) return false;
        if (dr && g_wb.RowHidden(g_sheet, nr)) continue;
        if (dc && g_wb.ColHidden(g_sheet, nc)) continue;
        break;
    }
    r = nr;
    c = nc;
    return true;
}
// Ctrl+arrow: to the end of the filled cells, or to the next filled cell.
static bool Jump(int& r, int& c, int dr, int dc) {
    int rows, cols;
    g_wb.Extent(g_sheet, rows, cols);
    int nr = r, nc = c;
    if (!Step(nr, nc, dr, dc)) return false;
    if (Filled(r, c) && Filled(nr, nc)) {
        for (;;) {
            int pr = nr, pc = nc;
            if (!Step(pr, pc, dr, dc) || !Filled(pr, pc)) break;
            nr = pr;
            nc = pc;
        }
        r = nr;
        c = nc;
        return true;
    }
    while (!Filled(nr, nc)) {
        if ((dr > 0 && nr >= rows) || (dc > 0 && nc >= cols) || !Step(nr, nc, dr, dc)) {
            // nothing more: up and left end at the edge of the sheet, as in Excel
            if (dr < 0) { nr = 0; while (nr < r && g_wb.RowHidden(g_sheet, nr)) ++nr; }
            else if (dc < 0) { nc = 0; while (nc < c && g_wb.ColHidden(g_sheet, nc)) ++nc; }
            else return false;
            break;
        }
    }
    r = nr;
    c = nc;
    return true;
}

// Where a key that moves goes from r, c, in the cells and while a cell is written. 1: there, 0: no further, -1: another key.
static int Target(WPARAM w, bool ctrl, int& r, int& c) {
    int dr = w == VK_UP ? -1 : w == VK_DOWN ? 1 : 0, dc = w == VK_LEFT ? -1 : w == VK_RIGHT ? 1 : 0, rows, cols;
    if (dr || dc) return ctrl ? Jump(r, c, dr, dc) : Step(r, c, dr, dc);
    auto seen = [&] {  // the first one that is not hidden
        while (r < kMaxRow - 1 && g_wb.RowHidden(g_sheet, r)) ++r;
        while (c < kMaxCol - 1 && g_wb.ColHidden(g_sheet, c)) ++c;
    };
    switch (w) {
    case VK_HOME: c = 0; if (ctrl) r = 0; seen(); return 1;
    case VK_END:
        g_wb.Extent(g_sheet, rows, cols);
        if (ctrl) {
            r = std::max(0, rows - 1);
            c = std::max(0, cols - 1);
            while (r > 0 && g_wb.RowHidden(g_sheet, r)) --r;
            while (c > 0 && g_wb.ColHidden(g_sheet, c)) --c;
            return 1;
        }
        for (c = cols - 1; c > 0 && (!Filled(r, c) || g_wb.ColHidden(g_sheet, c));) --c;  // the last filled cell of the row
        c = std::max(0, c);
        seen();
        return 1;
    case VK_NEXT: case VK_PRIOR: {
        if (ctrl) return -1;
        bool any = false;
        for (int i = 0; i < 20 && Step(r, c, w == VK_NEXT ? 1 : -1, 0); ++i) any = true;
        return any;
    }
    }
    return -1;
}
static std::wstring NoFurther(WPARAM w, bool ctrl) {
    if (ctrl) return L"No more filled cells this way.";
    return w == VK_UP || w == VK_PRIOR ? L"First row" : w == VK_DOWN || w == VK_NEXT ? L"Last row" : w == VK_LEFT ? L"First column" : L"Last column";
}

static const wchar_t* Edge(int dr, int dc) { return dr < 0 ? L"First row" : dr > 0 ? L"Last row" : dc < 0 ? L"First column" : L"Last column"; }

// Enter and Tab with cells selected: the next of them, and after the last one the first again. False: only one is selected.
static bool NextInside(bool column, bool back) {
    if (OneCell()) return false;
    Area a = SheetSelection();
    int fr = Inside() ? g_first.r : g_r, fc = Inside() ? g_first.c : g_c, r = g_r, c = g_c;
    if (!a.Has(r, c)) return false;
    for (long long n = (long long)(a.r2 - a.r1 + 1) * (a.c2 - a.c1 + 1); n-- > 0;) {
        int &x = column ? r : c, &y = column ? c : r, x1 = column ? a.r1 : a.c1, x2 = column ? a.r2 : a.c2, y1 = column ? a.c1 : a.r1, y2 = column ? a.c2 : a.r2;
        if (back ? --x < x1 : ++x > x2) { x = back ? x2 : x1; if (back ? --y < y1 : ++y > y2) y = back ? y2 : y1; }
        if (g_wb.RowHidden(g_sheet, r) || g_wb.ColHidden(g_sheet, c)) continue;
        if (const Area* m = g_wb.MergeAt(g_sheet, r, c)) if (m->r1 != r || m->c1 != c) continue;
        break;
    }
    int er = g_er, ec = g_ec;
    g_r = r;
    g_c = c;
    SelectFrom(fr, fc, er, ec);
    ShowCursor2();
    Read(NewHeads() + CellWords(g_r, g_c) + HintWords());
    return true;
}
// Ctrl+.: from corner to corner of the selected cells
static void NextCorner() {
    Area a = SheetSelection();
    if (OneCell()) { ReadCursor(); return; }
    bool top = g_r == a.r1, left = g_c == a.c1;
    int er = g_er == a.r1 ? a.r1 : a.r2, ec = g_ec == a.c1 ? a.c1 : a.c2;
    g_r = top ? (left ? a.r1 : a.r2) : (left ? a.r1 : a.r2);
    g_c = top ? a.c2 : a.c1;
    SelectFrom(er == a.r1 ? a.r2 : a.r1, ec == a.c1 ? a.c2 : a.c1, er, ec);
    ShowCursor2();
    Read(NewHeads() + CellWords(g_r, g_c));
}

// ---------------------------------------------------------------- editing a cell
HWND SheetEditBox() { return GetWindowLongPtrW(g_lines, GWL_STYLE) & WS_VISIBLE ? g_lines : g_line; }

static void Layout();
static std::wstring BoxText() {
    HWND h = SheetEditBox();
    int n = GetWindowTextLengthW(h);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize(n);
    return s;
}
static void UseLines(bool several, const std::wstring& text) {
    std::wstring t;
    for (size_t i = 0; i < text.size(); ++i) { if (text[i] == L'\n' && (!i || text[i - 1] != L'\r')) t += L'\r'; t += text[i]; }
    ShowWindow(g_lines, several ? SW_SHOW : SW_HIDE);
    ShowWindow(g_line, several ? SW_HIDE : SW_SHOW);
    SetWindowTextW(several ? g_lines : g_line, t.c_str());
    Layout();
}
static void StartEdit(const std::wstring& text, bool typed) {
    std::wstring no = g_wb.MayChange(g_sheet, {g_r, g_c, g_r, g_c});
    if (!no.empty()) { Refuse(no); return; }
    g_editing = true;
    g_overwrite = typed;
    g_point.on = false;
    Scroll(g_r, g_c);
    InvalidateRect(g_grid, nullptr, FALSE);
    SetWindowTextW(g_nameBox, Addr(g_r, g_c).c_str());
    UseLines(text.find(L'\n') != std::wstring::npos, text);
    HWND h = SheetEditBox();
    int n = GetWindowTextLengthW(h);
    SendMessageW(h, EM_SETSEL, n, n);
    SetFocus(h);
}
static void StopEdit() {
    g_editing = false;
    g_focusWaits = true;
    SetTimer(g_book, kLineText, 200, nullptr);
}

// A value against the rule of its cell: taken, or not, or the user is asked.
static bool KeepBroken(int s, int r, int c, const std::wstring& broken, HWND owner) {
    const Validation* v = g_wb.CheckAt(s, r, c);
    LeaveCells();
    if (!v || v->stop) { Msg(broken, MB_ICONEXCLAMATION, owner); return false; }
    return v->note || Msg(broken + L"\n\nKeep it?", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2, owner) == IDYES;
}
// Takes what was typed. false: it was refused and the box stays open.
static bool Commit(std::wstring& note) {
    std::wstring t = BoxText(), was = g_wb.EditText(g_sheet, g_r, g_c), flat;
    for (wchar_t c : t) if (c != L'\r') flat += c;
    if (flat == was) { StopEdit(); return true; }
    g_wb.Begin(L"typing in " + Addr(g_r, g_c));
    g_wb.NoteWhere(g_sheet, {g_r, g_c, g_r, g_c});
    std::wstring no = g_wb.Enter(g_sheet, g_r, g_c, flat, note);
    if (!no.empty() && !flat.empty() && flat[0] == L'=') {  // the last brackets may be left out
        int open = 0;
        bool text = false;
        for (wchar_t c : flat) { if (c == L'"') text = !text; else if (!text) open += c == L'(' ? 1 : c == L')' ? -1 : 0; }
        std::wstring closed = flat + std::wstring(std::max(0, open), L')'), other;
        if (open > 0 && !text && g_wb.Enter(g_sheet, g_r, g_c, closed, other).empty()) { no.clear(); note = other; }
    }
    if (!no.empty()) {
        g_wb.Cancel();
        Refuse(no);
        SetFocus(SheetEditBox());
        return false;
    }
    g_wb.End();
    bool stop;
    std::wstring broken = g_wb.RuleBroken(g_sheet, g_r, g_c, stop, true);
    if (!broken.empty() && !KeepBroken(g_sheet, g_r, g_c, broken, g_book)) {
        g_wb.TakeBack();
        SetFocus(SheetEditBox());
        return false;
    }
    if (!broken.empty() && g_wb.CheckAt(g_sheet, g_r, g_c)->note) note = broken;
    const Cell* x = g_wb.At(g_sheet, g_r, g_c);
    if (x && x->f && x->stale && note.empty()) note = L"This formula depends on itself, or on a value that is not up to date.";
    StopEdit();
    return true;
}
// Tab goes to the right, and Enter after it to the next row, under the cell where the first Tab was: so a list is typed row by row.
static struct { int sheet = -1, r = -1, from = 0, at = -1; } g_tabs;
static void TabFrom(int r, int c) { if (g_tabs.sheet != g_sheet || g_tabs.r != r || g_tabs.at != c) g_tabs = {g_sheet, r, c, c}; }
static void TabTo(int c) { g_tabs.at = c; }
static int EnterColumn(int r, int c) { int to = g_tabs.sheet == g_sheet && g_tabs.r == r && g_tabs.at == c ? g_tabs.from : c; g_tabs.r = -1; return to; }

static void CommitAndGo(int dr, int dc, bool inside = false) {
    std::wstring note;
    int fr = g_r, fc = g_c;
    if (!Commit(note)) return;
    if (inside && NextInside(dr != 0, dr + dc < 0)) { SayAfter(note); return; }
    if (dc) TabFrom(fr, fc);
    int r = g_r, c = dr > 0 ? EnterColumn(g_r, g_c) : g_c;
    if (c != g_c) if (const Area* m = g_wb.MergeAt(g_sheet, r, c)) c = m->c1;
    bool moved = (dr || dc) && Step(r, c, dr, dc);
    if (!moved) { r = fr; c = fc; }
    if (dc) TabTo(c);
    GoTo(r, c);
    SayAfter(note);
}

// ---- cells for a formula, chosen with the arrow keys while it is written: =SUM( and Up, Shift+Up ...

static bool PointKey(HWND h, WPARAM w) {
    DWORD a = 0, b = 0;
    SendMessageW(h, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    std::wstring t = BoxText();
    if (a != b || t.empty() || (t[0] != L'=' && t[0] != L'+' && t[0] != L'-')) return false;
    bool going = g_point.on && b == g_point.a + g_point.len && b <= t.size();
    if (!going) {
        size_t k = b;
        while (k > 0 && t[k - 1] == L' ') --k;
        if (!k || std::wstring(L"=(,+-*/^&<>:;").find(t[k - 1]) == std::wstring::npos) return false;
        if (std::count(t.begin(), t.begin() + b, L'"') % 2) return false;  // inside a text
        g_point = {true, b, 0, g_r, g_c, g_r, g_c};
    }
    int r = g_point.r, c = g_point.c;
    if (Target(w, CtrlDown(), r, c) != 1) { Say(NoFurther(w, CtrlDown())); if (!going) g_point.on = false; return true; }
    g_point.r = r;
    g_point.c = c;
    bool range = ShiftDown() && going;
    if (!range) { g_point.fr = r; g_point.fc = c; }
    std::wstring name = r == g_point.fr && c == g_point.fc ? Addr(r, c) : RangeName(std::min(r, g_point.fr), std::min(c, g_point.fc), std::max(r, g_point.fr), std::max(c, g_point.fc));
    SendMessageW(h, EM_SETSEL, g_point.a, g_point.a + g_point.len);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)name.c_str());
    g_point.len = (DWORD)name.size();
    g_point.on = true;
    std::wstring v = CellText(g_sheet, r, c);
    Scroll(r, c);
    InvalidateRect(g_grid, nullptr, FALSE);
    Say((v.empty() ? L"blank" : v) + L"  " + Addr(r, c) + (name.find(L':') != std::wstring::npos ? L". " + AreaWords({std::min(r, g_point.fr), std::min(c, g_point.fc), std::max(r, g_point.fr), std::max(c, g_point.fc)}) : L""));
    return true;
}
// F4: B2, $B$2, B$2, $B2. With a $ the reference stays when the formula is copied.
static bool FixReference(HWND h) {
    DWORD a = 0, b = 0;
    SendMessageW(h, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    std::wstring t = BoxText();
    if (t.empty() || t[0] != L'=') return false;
    auto part = [&](size_t i) { return i < t.size() && (t[i] == L'$' || (t[i] < 128 && iswalnum(t[i]))); };
    size_t x = b, y = b;
    while (x > 0 && part(x - 1)) --x;
    while (part(y)) ++y;
    std::wstring ref = t.substr(x, y - x), bare;
    for (wchar_t c : ref) if (c != L'$') bare += c;
    int r, c;
    if (!ParseAddr(bare, r, c)) { Say(L"No cell of the formula at the cursor."); return true; }
    size_t d = ref.rfind(L'$');
    int kind = (ref[0] == L'$' ? 1 : 0) | (d != std::wstring::npos && d > 0 ? 2 : 0);  // 1 the column stays, 2 the row
    kind = kind == 0 ? 3 : kind == 3 ? 2 : kind == 2 ? 1 : 0;
    std::wstring now = (kind & 1 ? L"$" : L"") + ColName(c) + (kind & 2 ? L"$" : L"") + std::to_wstring(r + 1);
    SendMessageW(h, EM_SETSEL, x, y);
    SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)now.c_str());
    if (g_point.on && x >= g_point.a && x < g_point.a + g_point.len) g_point.len += (DWORD)(now.size() - ref.size());
    Say(Addr(r, c) + (kind == 3 ? L" stays, when the formula is copied" : kind == 2 ? L": the row stays" : kind == 1 ? L": the column stays" : L" goes along"));
    return true;
}
// In a formula these keys move in its text: it is long, and one goes back to change it.
static bool InFormula(WPARAM w) {
    std::wstring t = BoxText();
    return !t.empty() && t[0] == L'=' && (CtrlDown() ? w == VK_LEFT || w == VK_RIGHT : w == VK_HOME || w == VK_END);
}
// Ctrl+Home, Page Down ... after typing: the cell is taken, and the cursor goes where the key goes in the cells.
static void CommitAndKey(WPARAM w) {
    std::wstring note;
    bool ctrl = CtrlDown();
    if (!Commit(note)) return;
    int r = g_r, c = g_c, to = Target(w, ctrl, r, c);
    GoTo(r, c, to == 0 ? NoFurther(w, ctrl) : L"");
    SayAfter(note);
}
static void FillSelection() {  // Ctrl+Enter: the text goes to every selected cell
    Area a = SheetSelection();
    if (OneCell()) { CommitAndGo(0, 0); return; }
    if ((double)(a.r2 - a.r1 + 1) * (a.c2 - a.c1 + 1) > 500000) { Refuse(L"That is too many cells at once."); return; }
    std::wstring t = BoxText(), flat, note;
    for (wchar_t c : t) if (c != L'\r') flat += c;
    g_wb.Begin(L"filling " + AreaWords(a));
    g_wb.NoteWhere(g_sheet, a);
    std::wstring no = g_wb.MayChange(g_sheet, a);
    if (no.empty()) no = g_wb.Enter(g_sheet, g_r, g_c, flat, note);
    for (int r = a.r1; r <= a.r2 && no.empty(); ++r) for (int c = a.c1; c <= a.c2 && no.empty(); ++c) {
        if ((r == g_r && c == g_c) || g_wb.RowHidden(g_sheet, r)) continue;
        if (const Area* m = g_wb.MergeAt(g_sheet, r, c)) if (m->r1 != r || m->c1 != c) continue;
        const Cell* x = g_wb.At(g_sheet, g_r, g_c);
        no = g_wb.Put(g_sheet, r, c, x ? *x : Cell(), g_r, g_c, true);
    }
    if (!no.empty()) { g_wb.Cancel(); Refuse(no); SetFocus(SheetEditBox()); return; }
    g_wb.End();
    StopEdit();
    ShowCursor2();
    ReadCursor(L"Filled");
    SayAfter(note);
}
static bool FinishEdit() {  // before a command
    if (!g_editing) return true;
    std::wstring note;
    if (!Commit(note)) return false;
    ShowCursor2();
    return true;
}

static void LineMenu(HWND box, const POINT* at);
static LRESULT CALLBACK LineProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) LineMenu(h, ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS | CallWindowProcW(g_lineProc, h, m, w, l);
    if (m == WM_KEYDOWN && g_editing) {
        Work work;
        switch (w) {
        case VK_RETURN:
            if (CtrlDown()) FillSelection(); else CommitAndGo(ShiftDown() ? -1 : 1, 0, true);
            return 0;
        case VK_TAB: CommitAndGo(0, ShiftDown() ? -1 : 1, true); return 0;
        case VK_ESCAPE:
            StopEdit();
            ShowCursor2();
            ReadCursor(L"Cancelled");
            return 0;
        case VK_F2:
            g_overwrite = !g_overwrite;
            Say(g_overwrite ? L"Arrows leave the cell" : L"Arrows move in the text");
            return 0;
        case VK_F4:
            if (!CtrlDown() && FixReference(h)) return 0;
            break;
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: case VK_NEXT: case VK_PRIOR:
            if (g_overwrite && h == g_line && !(CtrlDown() && (w == VK_NEXT || w == VK_PRIOR)) && PointKey(h, w)) return 0;
            if (g_overwrite && !ShiftDown() && h == g_line && !InFormula(w)) {  // typed, and on to another cell, as in Excel
                CommitAndKey(w);
                return 0;
            }
            if (h == g_line && (w == VK_UP || w == VK_DOWN)) return 0;
            break;
        }
    }
    if (m == WM_SYSKEYDOWN && w == VK_RETURN && g_editing) {  // Alt+Enter: a new line in the cell
        if (h == g_line) {
            DWORD a = 0, b = 0;
            SendMessageW(h, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
            std::wstring t = BoxText();
            t = t.substr(0, a) + L"\r\n" + t.substr(b);
            UseLines(true, t);
            SetFocus(g_lines);
            SendMessageW(g_lines, EM_SETSEL, a + 2, a + 2);
        } else SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"\r\n");
        g_overwrite = false;
        Say(L"New line");
        return 0;
    }
    if ((m == WM_CHAR && (w == VK_RETURN || w == VK_TAB || w == VK_ESCAPE)) || (m == WM_SYSCHAR && w == VK_RETURN)) return 0;
    if (m == WM_LBUTTONDOWN && !g_editing) { StartEdit(g_wb.EditText(g_sheet, g_r, g_c), false); return 0; }
    return CallWindowProcW(g_lineProc, h, m, w, l);
}

// ---------------------------------------------------------------- dialogs
struct PickData { std::wstring title, label; const std::vector<std::wstring>* items; int at; };
static void AutoCancel(HWND h) { if (g_autoTest) PostMessageW(h, WM_COMMAND, IDCANCEL, 0); }

static INT_PTR CALLBACK PickProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (PickData*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (PickData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, d->title.c_str());
        SetDlgItemTextW(h, IDC_PICK_LABEL, d->label.c_str());
        for (auto& i : *d->items) SendDlgItemMessageW(h, IDC_PICK_LIST, LB_ADDSTRING, 0, (LPARAM)i.c_str());
        SendDlgItemMessageW(h, IDC_PICK_LIST, LB_SETCURSEL, std::max(0, d->at), 0);
        SetFocus(GetDlgItem(h, IDC_PICK_LIST));
        AutoCancel(h);
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK || (LOWORD(w) == IDC_PICK_LIST && HIWORD(w) == LBN_DBLCLK)) {
            d->at = (int)SendDlgItemMessageW(h, IDC_PICK_LIST, LB_GETCURSEL, 0, 0);
            EndDialog(h, d->at >= 0 ? IDOK : IDCANCEL);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
static int Pick(const std::wstring& title, const std::wstring& label, const std::vector<std::wstring>& items, int at) {
    std::wstring v;
    if (TestInput(v)) { for (size_t i = 0; i < items.size(); ++i) if (items[i] == v || items[i].compare(0, v.size(), v) == 0) return (int)i; return -1; }
    PickData d{title, label, &items, at};
    return Dialog(IDD_PICK, PickProc, (LPARAM)&d) == IDOK ? d.at : -1;
}

struct NamedFormat { const wchar_t* name; const wchar_t* code; };
static const NamedFormat kFormats[] = {
    {L"General", L"General"},
    {L"Whole number: 1235", L"0"},
    {L"Number with 2 decimals: 1234.50", L"0.00"},
    {L"Number with commas: 1,235", L"#,##0"},
    {L"Number with commas and 2 decimals: 1,234.50", L"#,##0.00"},
    {L"Rupees: ₹ 1,234.50", L"[$₹-4009] #,##0.00"},
    {L"Rupees in lakhs and crores: ₹ 12,34,567.00", L"[>=10000000][$₹-4009] ##\\,##\\,##\\,##0.00;[>=100000][$₹-4009] ##\\,##\\,##0.00;[$₹-4009] #,##0.00"},
    {L"Percent: 12%", L"0%"},
    {L"Percent with 2 decimals: 12.50%", L"0.00%"},
    {L"Date: 25-12-2026", L"dd-mm-yyyy"},
    {L"Date as set in Windows", L"mm-dd-yy"},
    {L"Date in words: 25 December 2026", L"d mmmm yyyy"},
    {L"Date with the day: Friday, 25 December 2026", L"dddd, d mmmm yyyy"},
    {L"Time: 1:30 PM", L"h:mm AM/PM"},
    {L"Date and time: 25-12-2026 13:30", L"dd-mm-yyyy hh:mm"},
    {L"Text: exactly as typed", L"@"}};

static INT_PTR CALLBACK FormatProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (std::wstring*)GetWindowLongPtrW(h, DWLP_USER);
    auto code = [&]() { wchar_t b[300] = L""; GetDlgItemTextW(h, IDC_NF_CODE, b, 300); return std::wstring(b); };
    auto sample = [&]() { SetDlgItemTextW(h, IDC_NF_SAMPLE, FormatValue(g_wb.ValueOf(g_sheet, g_r, g_c), code(), g_wb.date1904).c_str()); };
    switch (m) {
    case WM_INITDIALOG: {
        d = (std::wstring*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        int at = -1, i = 0;
        for (auto& f : kFormats) { SendDlgItemMessageW(h, IDC_NF_LIST, LB_ADDSTRING, 0, (LPARAM)f.name); if (*d == f.code) at = i; ++i; }
        SendDlgItemMessageW(h, IDC_NF_LIST, LB_SETCURSEL, at, 0);
        SetDlgItemTextW(h, IDC_NF_CODE, d->c_str());
        sample();
        SetFocus(GetDlgItem(h, IDC_NF_LIST));
        AutoCancel(h);
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDC_NF_LIST && HIWORD(w) == LBN_SELCHANGE) {
            int i = (int)SendDlgItemMessageW(h, IDC_NF_LIST, LB_GETCURSEL, 0, 0);
            if (i >= 0) SetDlgItemTextW(h, IDC_NF_CODE, kFormats[i].code);
            return TRUE;
        }
        if (LOWORD(w) == IDC_NF_CODE && HIWORD(w) == EN_CHANGE && d) { sample(); return TRUE; }
        if (LOWORD(w) == IDOK || (LOWORD(w) == IDC_NF_LIST && HIWORD(w) == LBN_DBLCLK)) { *d = code(); EndDialog(h, d->empty() ? IDCANCEL : IDOK); return TRUE; }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------- changes with undo
// Does the change, or puts everything back and says why not.
static bool Change(const std::wstring& what, bool everything, const std::function<std::wstring()>& f) {
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    g_wb.Begin(what, everything);
    g_wb.NoteWhere(g_sheet, SheetSelection());
    std::wstring no = f();
    if (!no.empty()) g_wb.Cancel(); else g_wb.End();
    SetCursor(old);
    Refresh();
    if (!no.empty()) { Refuse(no); return false; }
    return true;
}

static void UndoRedo(bool undo) {
    std::wstring what;
    int s = g_sheet;
    Area a;
    auto order = [] { std::wstring t; for (auto& x : g_wb.sheets) t += x.name + L"/"; return t; };
    std::wstring was = order();
    if (!(undo ? g_wb.Undo(what, s, a) : g_wb.Redo(what, s, a))) { Say(undo ? L"Nothing to undo." : L"Nothing to redo."); return; }
    if (s < 0 || s >= (int)g_wb.sheets.size() || !g_wb.sheets[s].grid) s = std::min(g_sheet, (int)g_wb.sheets.size() - 1);
    if (g_wb.sheets[s].hidden) for (int i = 0; i < (int)g_wb.sheets.size(); ++i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) { s = i; break; }
    if (order() != was) g_clip.book = -1;  // copied cells are known by the number of their sheet
    g_places.resize(g_wb.sheets.size());
    bool other = s != g_sheet;
    g_sheet = s;
    g_first.r = -1;
    g_r = a.r1;
    g_c = a.c1;
    Settle(g_r, g_c);
    g_er = a.One() ? g_r : a.r2;
    g_ec = a.One() ? g_c : a.c2;
    ShowCursor2();
    ReadCursor((undo ? L"Undone: " : L"Redone: ") + what + (other ? L", sheet " + g_wb.sheets[s].name : L""));
}

static std::wstring CellsWords(const Area& a) { return OneCell() ? Addr(g_r, g_c) : AreaWords(a); }

static void ClearCells() {
    Area a = SheetSelection();
    double sum, n, full;
    Sums(a, sum, n, full);
    bool any = full > 0;
    if (!any && OneCell()) { Say(L"blank"); return; }
    int hidden;
    auto parts = OneCell() ? std::vector<Area>{a} : Visible(a, hidden);
    if (OneCell()) hidden = 0;
    if (Change(L"clearing " + CellsWords(a), false, [&] {
            std::wstring no;
            for (auto& p : parts) if (no.empty()) no = g_wb.Clear(g_sheet, p);
            return no;
        })) Say(L"Cleared " + CellsWords(a) + HiddenWords(hidden));
}

static void FormatCells(StyleWhat what, const wchar_t* name) {
    Area a = SheetSelection();
    const FontInfo& f = g_wb.Font(g_wb.StyleAt(g_sheet, g_r, g_c));
    bool on = !(what == ST_BOLD ? f.b : what == ST_ITALIC ? f.i : f.u);
    bool wide = a.r2 == kMaxRow - 1 || a.c2 == kMaxCol - 1;
    std::wstring low = name;
    low[0] = (wchar_t)towlower(low[0]);
    if (Change(low, wide, [&] { return g_wb.SetStyle(g_sheet, a, what, on); }))
        Say(OneCell() ? Addr(g_r, g_c) + (on ? L" is " : L" is not ") + low + L"." : L"Selected cells are " + std::wstring(on ? L"" : L"not ") + low + L".");
}
static void AlignCells(int v, const wchar_t* say) {
    Area a = SheetSelection();
    if (g_wb.Xf(g_wb.StyleAt(g_sheet, g_r, g_c)).align == v) { v = 0; say = L"Normal alignment"; }
    if (Change(L"alignment", a.r2 == kMaxRow - 1 || a.c2 == kMaxCol - 1, [&] { return g_wb.SetStyle(g_sheet, a, ST_ALIGN, v); })) Say(say);
}
static void WrapCells() {
    Area a = SheetSelection();
    bool on = !g_wb.Xf(g_wb.StyleAt(g_sheet, g_r, g_c)).wrap;
    if (Change(L"wrapping", a.r2 == kMaxRow - 1 || a.c2 == kMaxCol - 1, [&] { return g_wb.SetStyle(g_sheet, a, ST_WRAP, on); })) Say(on ? L"Text wraps in the cell" : L"Text does not wrap");
}
static void NumberFormat() {
    std::wstring code = g_wb.FormatCode(g_wb.StyleAt(g_sheet, g_r, g_c)), v;
    if (TestInput(v)) code = v;
    else if (Dialog(IDD_NUMFMT, FormatProc, (LPARAM)&code) != IDOK) return;
    Area a = SheetSelection();
    if (Change(L"number format", a.r2 == kMaxRow - 1 || a.c2 == kMaxCol - 1, [&] { return g_wb.SetStyle(g_sheet, a, ST_FORMAT, 0, code); })) ReadCursor(L"Format changed");
}

static void InsertDelete(bool rows, bool insert) {
    Area a = SheetSelection();
    int at = rows ? a.r1 : a.c1, n = rows ? a.r2 - a.r1 + 1 : a.c2 - a.c1 + 1;
    if (n > 100000 || (!rows && n > 5000)) { Refuse(rows ? L"Select fewer rows." : L"Select fewer columns."); return; }
    int hidden = 0;
    std::vector<Area> parts{a};
    if (rows && !insert) {
        parts = Visible(a, hidden);
        n -= hidden;
        if (!n) { Refuse(L"This row is hidden."); return; }
    }
    std::wstring what = Count(n, rows ? L"row" : L"column", rows ? L"rows" : L"columns");
    if (!Change((insert ? L"inserting " : L"deleting ") + what, true, [&] {
            if (!hidden) return g_wb.InsertDelete(g_sheet, rows, at, insert ? n : -n);
            std::wstring no;
            for (size_t i = parts.size(); i-- && no.empty();) no = g_wb.InsertDelete(g_sheet, true, parts[i].r1, parts[i].r1 - parts[i].r2 - 1);
            return no;
        })) return;
    g_clip.book = -1;
    int to = rows ? at : g_r;
    if (rows && !insert) while (to < kMaxRow - 1 && g_wb.RowHidden(g_sheet, to)) ++to;
    GoTo(to, rows ? g_c : at, what + (insert ? L" inserted" : L" deleted") + HiddenWords(hidden));
}
static void InsertDeleteAsk(bool insert) {
    Area a = SheetSelection();
    if (a.c1 == 0 && a.c2 == kMaxCol - 1) { InsertDelete(true, insert); return; }
    if (a.r1 == 0 && a.r2 == kMaxRow - 1) { InsertDelete(false, insert); return; }
    int nr = a.r2 - a.r1 + 1, nc = a.c2 - a.c1 + 1;
    std::vector<std::wstring> items;
    if (insert) items = {Count(nr, L"row", L"rows") + L" above", Count(nc, L"column", L"columns") + L" to the left"};
    else items = {nr == 1 ? L"Row " + std::to_wstring(a.r1 + 1) : L"Rows " + std::to_wstring(a.r1 + 1) + L" to " + std::to_wstring(a.r2 + 1),
                  nc == 1 ? L"Column " + ColName(a.c1) : L"Columns " + ColName(a.c1) + L" to " + ColName(a.c2)};
    int k = Pick(insert ? L"Insert" : L"Delete", insert ? L"&Insert:" : L"&Delete:", items, 0);
    if (k >= 0) InsertDelete(k == 0, insert);
}

// ---- fonts, colors, borders
static const struct { const wchar_t* n; int rgb; } kColors[] = {{L"Black", 0x000000}, {L"White", 0xFFFFFF}, {L"Red", 0xFF0000}, {L"Dark red", 0xC00000}, {L"Orange", 0xED7D31}, {L"Yellow", 0xFFFF00}, {L"Light yellow", 0xFFF2CC},
    {L"Green", 0x00B050}, {L"Light green", 0xC6EFCE}, {L"Dark green", 0x006400}, {L"Light blue", 0xBDD7EE}, {L"Blue", 0x0070C0}, {L"Dark blue", 0x002060}, {L"Pink", 0xFFC7CE}, {L"Purple", 0x7030A0}, {L"Light gray", 0xD9D9D9}, {L"Gray", 0x808080}};
static bool WideArea(const Area& a) { return a.r2 == kMaxRow - 1 || a.c2 == kMaxCol - 1; }
static void CellColor(bool cell) {
    std::vector<std::wstring> v{cell ? L"No color" : L"The usual color"};
    for (auto& c : kColors) v.push_back(c.n);
    int k = Pick(cell ? L"Color of the Cells" : L"Color of the Text", L"&Color:", v, 0);
    if (k < 0) return;
    Area a = SheetSelection();
    if (Change(cell ? L"color of cells" : L"color of the text", WideArea(a), [&] { return g_wb.SetStyle(g_sheet, a, cell ? ST_FILL : ST_COLOR, k ? kColors[k - 1].rgb : -1); }))
        Say((cell ? L"Cells: " : L"Text: ") + v[k]);
}
static void FontSize() {
    std::wstring v = GeneralNumber(g_wb.Font(g_wb.StyleAt(g_sheet, g_r, g_c)).size);
    if (!AskText(L"Font Size", L"&Size in points, for example 14:", v)) return;
    double n;
    if (!ParseNumber(v, n) || n < 1 || n > 409) { Refuse(L"The size is a number from 1 to 409."); return; }
    Area a = SheetSelection();
    if (Change(L"font size", WideArea(a), [&] { return g_wb.SetStyle(g_sheet, a, ST_SIZE, (int)std::lround(n * 10)); })) Say(L"Font size " + GeneralNumber(std::lround(n * 10) / 10.0));
}
static void Borders(int kind) {
    Area a = Used(SheetSelection());
    if (Change(L"borders", false, [&] { return g_wb.SetBorders(g_sheet, a, kind); }))
        Say(kind == 1 ? L"Borders around every cell, " + AreaWords(a) : kind == 2 ? L"A border around " + AreaWords(a) : L"No borders, " + AreaWords(a));
}
static void HideRowsCols(bool rows) {
    Area a = SheetSelection();
    if (rows ? a.r2 - a.r1 + 1 >= kMaxRow : a.c2 - a.c1 + 1 >= kMaxCol) { Refuse(rows ? L"Not all rows can be hidden." : L"Not all columns can be hidden."); return; }
    int from = rows ? a.r1 : a.c1, to = rows ? a.r2 : a.c2;
    std::wstring what = rows ? AreaWords({from, 0, to, kMaxCol - 1}) : AreaWords({0, from, kMaxRow - 1, to});
    if (!Change(L"hiding " + what, true, [&] { return g_wb.Hide(g_sheet, rows, from, to, true); })) return;
    what[0] = (wchar_t)towupper(what[0]);
    int r = g_r, c = g_c;
    int next = to + 1, most = rows ? kMaxRow : kMaxCol;
    while (next < most && (rows ? g_wb.RowHidden(g_sheet, next) : g_wb.ColHidden(g_sheet, next))) ++next;
    if (next >= most) { next = from - 1; while (next > 0 && (rows ? g_wb.RowHidden(g_sheet, next) : g_wb.ColHidden(g_sheet, next))) --next; }
    (rows ? r : c) = std::max(0, next);
    GoTo(r, c, what + L" hidden");
}
static void ShowHidden() {  // in the selected cells, or in the whole sheet
    Area a = OneCell() ? Area{0, 0, kMaxRow - 1, kMaxCol - 1} : SheetSelection();
    int rows = 0, cols = 0;
    for (auto& r : g_wb.sheets[g_sheet].rows) rows += r.second.hidden && r.first >= a.r1 && r.first <= a.r2;
    int c1 = a.c2, c2 = a.c1;
    for (auto& k : g_wb.sheets[g_sheet].cols) if (k.hidden && k.min <= a.c2 && k.max >= a.c1) { c1 = std::min(c1, std::max(k.min, a.c1)); c2 = std::max(c2, std::min(k.max, a.c2)); cols += std::min(k.max, a.c2) - std::max(k.min, a.c1) + 1; }
    if (!rows && !cols) { Say(L"There are no hidden rows or columns" + std::wstring(OneCell() ? L"." : L" in the selected cells.")); return; }
    Area f;
    int table;
    if (rows && g_wb.sheets[g_sheet].filtered && g_wb.FilterAt(g_sheet, g_r, g_c, f, table)) { Say(L"The filter hides rows. Data menu, Show All Rows, brings them back."); return; }
    if (Change(L"showing rows and columns", true, [&]() -> std::wstring {
            std::wstring no = rows ? g_wb.Hide(g_sheet, true, a.r1, a.r2, false) : L"";
            // only the hidden ones: the others keep their width
            if (no.empty() && cols) { std::vector<std::pair<int, int>> v; for (auto& k : g_wb.sheets[g_sheet].cols) if (k.hidden && k.min <= c2 && k.max >= c1) v.push_back({std::max(k.min, a.c1), std::min(k.max, a.c2)}); for (auto& k : v) if (no.empty()) no = g_wb.Hide(g_sheet, false, k.first, k.second, false); }
            return no;
        })) ReadCursor((rows ? Count(rows, L"row", L"rows") : L"") + (rows && cols ? L" and " : L"") + (cols ? Count(cols, L"column", L"columns") : L"") + L" shown again");
}

// ---- links, lists of allowed values, 1 2 3
static void CellLink() {
    std::wstring was = g_wb.LinkAt(g_sheet, g_r, g_c), to = was.empty() ? L"https://" : was;
    if (!AskText(L"Link of " + Addr(g_r, g_c), L"&Address: a web page, a mail address or a place such as Sheet2!A1; empty takes the link away", to)) return;
    while (!to.empty() && iswspace(to.back())) to.pop_back();
    while (!to.empty() && iswspace(to[0])) to.erase(0, 1);
    if (to == L"https://" || to == L"http://") to.clear();
    if (to == was) { Say(was.empty() ? L"No address, so no link." : L"The link is as it was."); return; }
    std::wstring place = !to.empty() && to[0] == L'#' ? to.substr(1) : to;
    if (!to.empty() && to.find(L"://") == std::wstring::npos && _wcsnicmp(to.c_str(), L"mailto:", 7)) {
        auto k = Compile(place, g_sheet, g_wb);
        if (k->root && k->refs.size() == 1 && k->cannot.empty()) to = L"#" + (place.find(L'!') == std::wstring::npos ? QuoteSheet(g_wb.sheets[g_sheet].name) + L"!" + place : place);
        else if (to.find(L'@') != std::wstring::npos && to.find(L'/') == std::wstring::npos) to = L"mailto:" + to;
        else if (to.find(L':') == std::wstring::npos && to.find(L'\\') == std::wstring::npos) to = L"https://" + to;
    }
    std::wstring note;
    if (Change(to.empty() ? L"taking a link away" : L"a link", true, [&]() -> std::wstring {
            std::wstring no = g_wb.MayChange(g_sheet, {g_r, g_c, g_r, g_c});
            if (no.empty()) no = g_wb.SetLink(g_sheet, g_r, g_c, to);
            if (no.empty() && !to.empty() && g_wb.Shown(g_sheet, g_r, g_c).empty()) no = g_wb.Enter(g_sheet, g_r, g_c, L"'" + (to[0] == L'#' ? place : to.compare(0, 7, L"mailto:") == 0 ? to.substr(7) : to), note);
            Area one{g_r, g_c, g_r, g_c};
            if (no.empty() && was.empty() != to.empty()) no = g_wb.SetStyle(g_sheet, one, ST_COLOR, to.empty() ? -1 : 0x0563C1);
            if (no.empty() && was.empty() != to.empty()) no = g_wb.SetStyle(g_sheet, one, ST_UNDERLINE, !to.empty());
            return no;
        })) ReadCursor(to.empty() ? L"The link is gone" : L"Link");
}
// Data Validation: what may be written in the selected cells, the hint they give, and what happens with anything else.
static void DataRule() {
    Area a = SheetSelection();
    const Validation* v = g_wb.CheckAt(g_sheet, g_r, g_c);
    RuleChoice d;
    d.sheet = g_sheet;
    d.r = g_r;
    d.c = g_c;
    d.cells = CellsWords(a);
    d.v.blank = d.v.list = true;
    std::vector<Area> same;
    if (v) {
        d.v = *v;
        same = v->on;
        Area f = same[0];
        for (auto& x : same) if (x.r1 < f.r1 || (x.r1 == f.r1 && x.c1 < f.c1)) f = x;
        bool values = d.v.type == L"list" && !d.v.f1.empty() && d.v.f1[0] == L'"';
        if (!values && !d.v.f1.empty()) d.v.f1 = MoveFormula(d.v.f1, g_r - f.r1, g_c - f.c1);
        if (!d.v.f2.empty()) d.v.f2 = MoveFormula(d.v.f2, g_r - f.r1, g_c - f.c1);
        bool more = false;
        for (auto& x : same) { more |= !x.Inside(a); if (d.others.size() < 200) d.others += (d.others.empty() ? L"" : L", ") + CellsWords(x); }
        if (!more) d.others.clear();
    }
    LeaveCells();
    if (!RuleDialog(g_book, d)) return;
    std::vector<Area> on{a};
    if (d.all) for (auto& x : same) if (!x.Inside(a)) on.push_back(x);
    for (size_t i = 1; i < on.size(); ++i) if (on[i].Meets(a)) { on = same; on.erase(std::remove_if(on.begin(), on.end(), [&](const Area& x) { return x.Inside(a); }), on.end()); bool has = false; for (auto& x : on) has |= a.Inside(x); if (!has) { on = {a}; d.all = false; } break; }
    if (!Change(L"data validation", true, [&] { return g_wb.SetRule(g_sheet, on, d.clear ? nullptr : &d.v, g_r, g_c); })) return;
    std::wstring all;
    for (auto& x : on) if (all.size() < 200) all += (all.empty() ? L"" : L", ") + CellsWords(x);
    bool one = on.size() == 1 && on[0].One();
    std::wstring says = all + (d.clear || d.v.type == L"none" ? one ? L" takes any value" : L" take any value" : d.v.type == L"list" ? one ? L" has a list of values now. Alt+Down opens it" : L" have a list of values now. Alt+Down opens it"
                               : (one ? L" takes only: " : L" take only: ") + g_wb.RuleText(g_sheet, g_r, g_c));
    int broken = 0;
    bool stop;
    if (!d.clear) for (auto& x : on) { Area u = Used(x); g_wb.Each(Ref{g_sheet, u.r1, u.c1, u.r2, u.c2}, [&](int r, int c, const CV&) { broken += !g_wb.RuleBroken(g_sheet, r, c, stop).empty(); }); }
    if (broken) says += L". " + Count(broken, L"cell has", L"cells have") + L" something else now. Check the Workbook in the Read menu lists them";
    ReadCursor(says);
}
static void FillSeries() {
    Area a = Used(SheetSelection());
    if (OneCell()) {
        if (!Filled(g_r, g_c)) { Say(L"Write the first value, for example 1, a date or Monday, and go to its cell."); return; }
        std::wstring v = L"10";
        if (!AskText(L"Fill in Order", L"&How many cells down, with this one:", v)) return;
        int n = _wtoi(v.c_str());
        if (n < 2 || g_r + n > kMaxRow || n > 200000) { Refuse(L"Type how many cells, for example 20."); return; }
        a = {g_r, g_c, g_r + n - 1, g_c};
        // two values one above the other give the step
        if (g_r > 0 && Filled(g_r - 1, g_c) && g_wb.Get(g_sheet, g_r - 1, g_c).t == V_NUM && g_wb.Get(g_sheet, g_r, g_c).t == V_NUM && !Filled(g_r + 1, g_c)) --a.r1;
        for (int r = g_r + 1; r <= a.r2; ++r) if (Filled(r, g_c)) {
            std::wstring y;
            if ((TestInput(y) ? y == L"yes" ? IDYES : IDNO : Ask(L"There are filled cells below. Write over them?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2)) != IDYES) return;
            break;
        }
    }
    bool down = a.r2 - a.r1 >= 1 && (a.c1 == a.c2 || a.r2 - a.r1 >= a.c2 - a.c1 || Filled(a.r1, std::min(a.c2, a.c1 + 1)));
    if (((double)a.r2 - a.r1 + 1) * (a.c2 - a.c1 + 1) > 500000) { Refuse(L"That is too many cells at once."); return; }
    int n = 0;
    if (!Change(L"filling in order", false, [&] { return g_wb.Series(g_sheet, a, down, n); })) return;
    if (!n) { Say(L"Write the first value, for example 1, a date or Monday, and select it with the cells to fill."); return; }
    std::wstring last = CellText(g_sheet, a.r2, a.c2);
    ReadCursor(Count(n, L"cell", L"cells") + L" filled, the last one: " + last + L"  " + Addr(a.r2, a.c2));
}

static void MergeCells() {
    Area a = SheetSelection();
    if (OneCell()) { Refuse(L"Select the cells to merge first, with Shift and the arrows."); return; }
    double sum, n, full;
    Sums(a, sum, n, full, true);
    if (full > 1) {
        std::wstring v;
        int k = TestInput(v) ? (v == L"yes" ? IDYES : IDNO) : Ask(L"Only the first text of " + AreaWords(a) + L" will stay; the text of the other cells will be cleared. Merge them?", MB_YESNO | MB_ICONQUESTION);
        if (k != IDYES) return;
    }
    if (Change(L"merging " + AreaWords(a), true, [&] { return g_wb.Merge(g_sheet, a); })) GoTo(a.r1, a.c1, L"Merged");
}
static void SplitCells() {
    Area a = SheetSelection();
    if (Change(L"splitting merged cells", true, [&] { return g_wb.Unmerge(g_sheet, a); })) GoTo(a.r1, a.c1, L"Split");
}

static void FillFrom(bool down) {
    Area a = SheetSelection();
    if (a.r2 - a.r1 > 200000 || a.c2 - a.c1 > 2000) { Refuse(L"Select fewer cells."); return; }
    bool one = down ? a.r1 == a.r2 : a.c1 == a.c2;
    if (one && (down ? a.r1 == 0 : a.c1 == 0)) { Say(down ? L"There is no row above." : L"There is no column to the left."); return; }
    if (one) { if (down) { do --a.r1; while (a.r1 && g_wb.RowHidden(g_sheet, a.r1)); } else --a.c1; }
    Area from = down ? Area{a.r1, a.c1, a.r1, a.c2} : Area{a.r1, a.c1, a.r2, a.c1};
    bool rules = a.r2 - a.r1 + a.c2 - a.c1 < 5000 && (g_wb.HasRules(g_sheet, from) || g_wb.HasRules(g_sheet, a));
    bool ok = Change(down ? L"filling down" : L"filling right", rules, [&]() -> std::wstring {
        for (int r = a.r1 + (down ? 1 : 0); r <= a.r2; ++r)
            if (!g_wb.RowHidden(g_sheet, r)) for (int c = a.c1 + (down ? 0 : 1); c <= a.c2; ++c) {
                int fr = down ? a.r1 : r, fc = down ? c : a.c1;
                const Cell* x = g_wb.At(g_sheet, fr, fc);
                if (!x && !g_wb.At(g_sheet, r, c)) continue;
                std::wstring no = g_wb.Put(g_sheet, r, c, x ? *x : Cell(), fr, fc, true);
                if (!no.empty()) return no;
            }
        if (rules) {
            Area rest = down ? Area{a.r1 + 1, a.c1, a.r2, a.c2} : Area{a.r1, a.c1 + 1, a.r2, a.c2};
            g_wb.SpreadRules(g_sheet, from, rest);
        }
        return L"";
    });
    if (ok) ReadCursor(down ? L"Filled down" : L"Filled right");
}

static void AutoSum() {
    int r = g_r - 1, c = g_c - 1;
    auto num = [&](int rr, int cc) { return rr >= 0 && cc >= 0 && g_wb.Get(g_sheet, rr, cc).t == V_NUM; };
    std::wstring f = L"=SUM()";
    if (num(r, g_c) || (!num(g_r, c) && num(r - 1, g_c))) {
        int e = r;
        while (r >= 0 && !num(r, g_c)) --r;
        while (num(r - 1, g_c)) --r;
        f = L"=SUM(" + RangeName(r, g_c, e, g_c) + L")";
    } else if (num(g_r, c)) {
        int e = c;
        while (num(g_r, c - 1)) --c;
        f = L"=SUM(" + RangeName(g_r, c, g_r, e) + L")";
    }
    StartEdit(f, false);
    if (!g_editing) return;
    if (f == L"=SUM()") { SendMessageW(SheetEditBox(), EM_SETSEL, 5, 5); g_overwrite = true; }  // the arrows choose the cells
}

// Choose a Formula: at the caret when a formula is being typed, or into a cell. With cells selected they go into
// the first box, and the result goes under them (beside them for one row).
static void ChooseFormula() {
    bool typing = g_editing;
    Area a = SheetSelection();
    std::wstring first, place = Addr(g_r, g_c), f;
    int r = g_r, c = g_c;
    if (!typing) {
        if (!OneCell()) {
            Area u = a;
            int rows, cols;
            g_wb.Extent(g_sheet, rows, cols);
            if (a.r2 == kMaxRow - 1) { first = ColName(a.c1) + L":" + ColName(a.c2); place = L""; }
            else if (a.c2 == kMaxCol - 1) { first = std::to_wstring(a.r1 + 1) + L":" + std::to_wstring(a.r2 + 1); place = L""; }
            else { first = RangeName(u.r1, u.c1, u.r2, u.c2); if (a.r1 == a.r2) { r = a.r1; c = std::min(kMaxCol - 1, a.c2 + 1); } else { r = std::min(kMaxRow - 1, a.r2 + 1); c = a.c1; } place = Addr(r, c); }
        } else {
            auto num = [&](int rr, int cc) { return rr >= 0 && cc >= 0 && g_wb.Get(g_sheet, rr, cc).t == V_NUM; };
            int k = r - 1;
            if (num(k, c)) { while (num(k - 1, c)) --k; first = RangeName(k, c, r - 1, c); }
            else if (k = c - 1; num(r, k)) { while (num(r, k - 1)) --k; first = RangeName(r, k, r, c - 1); }
        }
    }
    LeaveCells();
    const FnHelp* h = nullptr;
    for (;;) {
        h = PickFormula(g_book, h);
        if (!h) { if (typing) SetFocus(SheetEditBox()); return; }
        // numbers beside the cell are a guess for formulas that take a list of cells first
        std::wstring n = Low(h->needs);
        bool list = n.compare(0, 4, L"cell") == 0 || n.compare(0, 3, L"all") == 0 || n.compare(0, 5, L"numbe") == 0;
        FillEnd e = FillFormula(g_book, *h, g_sheet, r, c, OneCell() && !(list && n.compare(0, 7, L"number;") != 0 && n != L"number") ? L"" : first, typing ? nullptr : &place, f);
        if (e == FILL_BACK) continue;
        if (e == FILL_CANCEL) { if (typing) SetFocus(SheetEditBox()); return; }
        break;
    }
    if (typing) {
        HWND b = SheetEditBox();
        SetFocus(b);
        SendMessageW(b, EM_REPLACESEL, TRUE, (LPARAM)((BoxText().empty() ? L"=" : L"") + f).c_str());
        g_overwrite = false;
        return;
    }
    if (!ParseAddr(place, r, c)) return;
    Settle(r, c);
    std::wstring was = g_wb.Shown(g_sheet, r, c), note;
    g_first.r = -1;
    g_r = g_er = r;
    g_c = g_ec = c;
    if (Change(L"the formula " + std::wstring(h->name) + L" in " + Addr(r, c), false, [&] { return g_wb.Enter(g_sheet, r, c, L"=" + f, note); })) {
        ReadCursor(was.empty() ? L"Formula inserted" : L"Formula inserted in place of " + was);
        SayAfter(note);
    }
}

// ---------------------------------------------------------------- sort and filter
static std::vector<std::wstring> ColumnNames(const Area& a, bool head) {
    std::vector<std::wstring> v;
    for (int c = a.c1; c <= a.c2; ++c) { std::wstring t = head ? CellText(g_sheet, a.r1, c) : L""; v.push_back(t.empty() ? L"Column " + ColName(c) : t + L", column " + ColName(c)); }
    return v;
}
static void SortRows() {
    Area a = OneCell() ? g_wb.Region(g_sheet, g_r, g_c) : Used(SheetSelection());
    if (a.r1 == a.r2) { Say(L"Go to a cell of the list first, or select its rows."); return; }
    if (!OneCell()) {  // a part of the columns alone would leave the other columns of the rows behind
        Area all = g_wb.Region(g_sheet, g_r, g_c);
        if (all.c1 < a.c1 || all.c2 > a.c2) {
            std::wstring v;
            LeaveCells();
            int y = TestInput(v) ? (v == L"rows" ? IDYES : v == L"part" ? IDNO : IDCANCEL)
                                 : Ask(L"There are cells beside the selected ones, in the same rows. Move the whole rows, so that they stay together?\n\nNo sorts only the selected cells.", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (y == IDCANCEL) return;
            if (y == IDYES) { a.c1 = std::min(a.c1, all.c1); a.c2 = std::max(a.c2, all.c2); }
        }
    }
    SortChoice2 k;
    k.col = std::max(0, std::min(a.c2, g_c) - a.c1);
    // headings: only texts in the first row, and the second row is not like it
    bool texts = true, other = false;
    for (int c = a.c1; c <= a.c2; ++c) {
        VType x = g_wb.Get(g_sheet, a.r1, c).t, y = g_wb.Get(g_sheet, a.r1 + 1, c).t;
        texts &= x == V_STR || x == V_EMPTY;
        other |= x == V_STR && y != V_STR;
        if (g_wb.Font(g_wb.StyleAt(g_sheet, a.r1, c)).b && !g_wb.Font(g_wb.StyleAt(g_sheet, a.r1 + 1, c)).b) other = true;
    }
    Area t;
    int table;
    bool inTable = g_wb.FilterAt(g_sheet, a.r1, a.c1, t, table) && table >= 0 && t.r1 == a.r1;
    k.head = inTable || (texts && (other || a.c1 == a.c2));
    LeaveCells();
    if (!SortDialog(g_book, [&](bool head) { return ColumnNames(a, head); }, k)) return;
    Area body = a;
    if (k.head) ++body.r1;
    int c = std::min(a.c2, a.c1 + k.col);
    std::wstring sample;
    for (int r = body.r1; r <= body.r2 && sample.size() < 4000; ++r) if (IsText(r, c)) sample += g_wb.Shown(g_sheet, r, c) + L" ";
    std::wstring loc = SortLocale(sample);
    if (Change(L"sorting", true, [&] { return g_wb.Sort(g_sheet, body, c, k.down, [&](const std::wstring& x, const std::wstring& y) { return CompareWords(x, y, loc); }); }))
        GoTo(body.r1, c, L"Sorted " + Count(body.r2 - body.r1 + 1, L"row", L"rows"));
}
static void FilterRows() {
    Area a;
    int table;
    if (!g_wb.FilterAt(g_sheet, g_r, g_c, a, table) || !a.Has(g_r, g_c)) a = OneCell() ? g_wb.Region(g_sheet, g_r, g_c) : Used(SheetSelection());
    if (a.r1 == a.r2) { Say(L"Go to a cell of the list first. Its first row has the headings."); return; }
    FilterChoice k;
    k.col = std::max(0, std::min(a.c2, g_c) - a.c1);
    if (g_r > a.r1 && a.Has(g_r, g_c)) k.value = g_wb.Shown(g_sheet, g_r, g_c);
    auto values = [&](int col) {
        std::vector<std::wstring> v;
        for (int r = a.r1 + 1; r <= a.r2 && v.size() < 5000; ++r) { std::wstring t = g_wb.Shown(g_sheet, r, a.c1 + col); if (!t.empty()) v.push_back(t); }
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
        return v;
    };
    LeaveCells();
    if (!FilterDialog(g_book, ColumnNames(a, true), values, k)) return;
    int shown = 0, c = a.c1 + k.col;
    if (!Change(L"the filter", true, [&] { return g_wb.Filter(g_sheet, a, c, (FilterOp)k.op, k.value, shown); })) return;
    int r = a.r1 + 1;
    while (r <= a.r2 && g_wb.RowHidden(g_sheet, r)) ++r;
    GoTo(r <= a.r2 ? r : a.r1, c, Count(shown, L"row", L"rows") + L" shown of " + std::to_wstring(a.r2 - a.r1));
}
static void ShowAll() {
    int back = 0;
    if (Change(L"showing all rows", true, [&] { return g_wb.ShowAllRows(g_sheet, back); })) ReadCursor(L"All rows shown, " + std::to_wstring(back) + L" came back");
}

static void Today() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wstring note;
    std::wstring text = std::to_wstring(st.wYear) + L"-" + std::to_wstring(st.wMonth) + L"-" + std::to_wstring(st.wDay);
    if (Change(L"today's date", false, [&] { return g_wb.Enter(g_sheet, g_r, g_c, text, note); })) ReadCursor();
}

// ---------------------------------------------------------------- clipboard
static std::wstring Tsv(const Area& a) {
    std::wstring o;
    for (int r = a.r1; r <= a.r2; ++r) {
        if (r != g_r && g_wb.RowHidden(g_sheet, r)) continue;
        for (int c = a.c1; c <= a.c2; ++c) {
            std::wstring t = g_wb.Shown(g_sheet, r, c);
            if (t.find_first_of(L"\t\n\"") != std::wstring::npos) {
                std::wstring q = L"\"";
                for (wchar_t ch : t) { q += ch; if (ch == L'"') q += ch; }
                t = q + L"\"";
            }
            if (c > a.c1) o += L"\t";
            o += t;
        }
        if (r < a.r2 || a.r1 != a.r2 || a.c1 != a.c2) o += L"\r\n";
    }
    return o;
}
static Area Used(Area a) {  // whole columns and rows only as far as there are cells
    int rows, cols;
    g_wb.Extent(g_sheet, rows, cols);
    if (a.r2 == kMaxRow - 1) a.r2 = std::max(a.r1, rows - 1);
    if (a.c2 == kMaxCol - 1) a.c2 = std::max(a.c1, cols - 1);
    return a;
}
static void Copy(bool cut) {
    Area a = Used(SheetSelection());
    std::vector<int> rows;
    for (int r = a.r1; r <= a.r2; ++r) if (r == g_r || !g_wb.RowHidden(g_sheet, r)) rows.push_back(r);
    if (rows.empty()) rows.push_back(a.r1);
    int hidden = a.r2 - a.r1 + 1 - (int)rows.size();
    if (cut && hidden) { Refuse(L"There are hidden rows between these cells. Show all rows first, or copy them."); return; }
    std::wstring t = Tsv(a);
    if (!OpenClipboard(g_book)) { Say(L"The clipboard is in use by another program."); return; }
    EmptyClipboard();
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t));
    if (g) {
        memcpy(GlobalLock(g), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        SetClipboardData(CF_UNICODETEXT, g);
    }
    CloseClipboard();
    g_clip.cells.clear();
    g_clip.seq = GetClipboardSequenceNumber();
    g_clip.book = g_bookId;
    g_clip.sheet = g_sheet;
    g_clip.area = a;
    g_clip.rows = rows;
    g_clip.cut = cut;
    for (int r : rows) for (int c = a.c1; c <= a.c2; ++c) if (const Cell* x = g_wb.At(g_sheet, r, c)) g_clip.cells.push_back({{r, c}, *x});
    std::wstring what = OneCell() ? CellText(g_sheet, g_r, g_c) : AreaWords(SheetSelection());
    if (what.empty()) what = L"blank cell";
    Say((cut ? L"Cut " : L"Copied ") + what + (hidden ? L", " + Count((int)rows.size(), L"row", L"rows") + L" without the hidden ones" : L""));
}

static std::vector<std::vector<std::wstring>> FromTsv(const std::wstring& t) {
    std::vector<std::vector<std::wstring>> rows(1);
    std::wstring cur;
    bool quoted = false, start = true;
    auto cell = [&]() { rows.back().push_back(cur); cur.clear(); start = true; };
    for (size_t i = 0; i < t.size(); ++i) {
        wchar_t c = t[i];
        if (quoted) {
            if (c == L'"') { if (i + 1 < t.size() && t[i + 1] == L'"') { cur += c; ++i; } else quoted = false; }
            else if (c != L'\r') cur += c;
            continue;
        }
        if (c == L'"' && start) {
            // a quoted cell only when the quote ends before a tab or the end of the line
            size_t e = i + 1;
            while (e < t.size() && !(t[e] == L'"' && (e + 1 >= t.size() || t[e + 1] != L'"'))) e += t[e] == L'"' ? 2 : 1;
            if (e < t.size() && (e + 1 >= t.size() || t[e + 1] == L'\t' || t[e + 1] == L'\r' || t[e + 1] == L'\n')) { quoted = true; start = false; continue; }
        }
        start = false;
        if (c == L'\t') cell();
        else if (c == L'\r') continue;
        else if (c == L'\n') { cell(); if (i + 1 < t.size()) rows.emplace_back(); }
        else cur += c;
    }
    if (!cur.empty() || !rows.back().empty() || rows.size() == 1) cell();
    return rows;
}

static bool HiddenThere(int r, int n) {  // pasted cells would go into rows that nobody sees
    for (int i = r; i < r + n; ++i) if (g_wb.RowHidden(g_sheet, i)) { Refuse(L"There are hidden rows where these cells would go. Show all rows first."); return true; }
    return false;
}
static void Paste(bool valuesOnly) {
    Area to = SheetSelection();
    if (g_clip.book == g_bookId && g_clip.seq == GetClipboardSequenceNumber() && g_clip.seq) {
        Area a = g_clip.area;
        int h = (int)g_clip.rows.size(), w = a.c2 - a.c1 + 1;
        if (g_clip.cut && !valuesOnly) {
            if (g_clip.sheet != g_sheet) { Refuse(L"Cut cells can only be put on the same sheet, because formulas that use them must follow. Copy them instead."); return; }
            int r = to.r1, c = to.c1;
            if (!Change(L"moving cells", true, [&] { return g_wb.MoveCells(g_sheet, a, r, c); })) return;
            g_clip.book = -1;
            g_first.r = -1; g_r = r; g_c = c; g_er = r + h - 1; g_ec = c + w - 1;
            ShowCursor2();
            ReadCursor(L"Moved");
            return;
        }
        // the selection is filled when it holds the copied cells a whole number of times
        Area t = Used(to);
        int nh = (t.r2 - t.r1 + 1) % h ? 1 : (t.r2 - t.r1 + 1) / h, nw = (t.c2 - t.c1 + 1) % w ? 1 : (t.c2 - t.c1 + 1) / w;
        if (to.r1 + nh * h > kMaxRow || to.c1 + nw * w > kMaxCol) { Refuse(L"The copied cells do not fit there."); return; }
        if ((double)nh * h * nw * w > 500000) { Refuse(L"That is too many cells at once."); return; }
        if (nh * h > 1 && HiddenThere(to.r1, nh * h)) return;
        // what the cells take is copied with them
        bool rules = !valuesOnly && (g_wb.HasRules(g_clip.sheet, a) || g_wb.HasRules(g_sheet, {to.r1, to.c1, to.r1 + nh * h - 1, to.c1 + nw * w - 1}));
        bool ok = Change(L"pasting", rules, [&]() -> std::wstring {
            // cells that the copied range has empty become empty
            Area all{to.r1, to.c1, to.r1 + nh * h - 1, to.c1 + nw * w - 1};
            std::wstring no = g_wb.MayChange(g_sheet, all);
            if (!no.empty()) return no;
            for (int i = 0; i < nh; ++i) for (int j = 0; j < nw; ++j) {
                int dr = to.r1 + i * h, dc = to.c1 + j * w;
                size_t k = 0;
                for (int r = 0; r < h; ++r) for (int c = 0; c < w; ++c) {
                    std::pair<int, int> from{g_clip.rows[r], a.c1 + c};
                    while (k < g_clip.cells.size() && g_clip.cells[k].first < from) ++k;
                    bool has = k < g_clip.cells.size() && g_clip.cells[k].first == from;
                    if (!has && !g_wb.At(g_sheet, dr + r, dc + c)) continue;
                    if (const Area* m = g_wb.MergeAt(g_sheet, dr + r, dc + c)) if (m->r1 != dr + r || m->c1 != dc + c) continue;
                    Cell x = has ? g_clip.cells[k].second : Cell();
                    if (valuesOnly) { x.f = nullptr; x.style = g_wb.StyleAt(g_sheet, dr + r, dc + c); }
                    if (x.f && x.f->kind == F_ARRAY && !x.f->area.One()) x.f = nullptr;
                    no = g_wb.Put(g_sheet, dr + r, dc + c, x, from.first, from.second, true);
                    if (!no.empty()) return no;
                }
            }
            if (rules) for (int i = 0; i < nh; ++i) for (int j = 0; j < nw; ++j)
                for (int r = 0, e; r < h; r = e) {  // rows that were hidden were not copied
                    for (e = r + 1; e < h && g_clip.rows[e] == g_clip.rows[e - 1] + 1;) ++e;
                    g_wb.CopyRules(g_clip.sheet, {g_clip.rows[r], a.c1, g_clip.rows[e - 1], a.c2}, g_sheet, to.r1 + i * h + r, to.c1 + j * w);
                }
            return L"";
        });
        if (!ok) return;
        g_first.r = -1; g_r = to.r1; g_c = to.c1; g_er = to.r1 + nh * h - 1; g_ec = to.c1 + nw * w - 1;
        ShowCursor2();
        ReadCursor(L"Pasted");
        return;
    }
    std::wstring text;
    if (OpenClipboard(g_book)) {
        if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) if (const wchar_t* p = (const wchar_t*)GlobalLock(h)) { text = p; GlobalUnlock(h); }
        CloseClipboard();
    }
    if (text.empty()) { Say(L"There is no text on the clipboard."); return; }
    auto rows = FromTsv(text);
    size_t w = 1;
    for (auto& r : rows) w = std::max(w, r.size());
    if (to.r1 + (int)rows.size() > kMaxRow || to.c1 + (int)w > kMaxCol) { Refuse(L"The text does not fit there."); return; }
    if (rows.size() > 1 && HiddenThere(to.r1, (int)rows.size())) return;
    std::wstring note;
    int odd = 0;
    bool ok = Change(L"pasting", false, [&]() -> std::wstring {
        for (size_t r = 0; r < rows.size(); ++r) for (size_t c = 0; c < rows[r].size(); ++c) {
            // a text that only looks like a formula stays a text
            std::wstring no = g_wb.Enter(g_sheet, to.r1 + (int)r, to.c1 + (int)c, rows[r][c], note);
            if (!no.empty() && rows[r][c][0] == L'=' && g_wb.MayChange(g_sheet, {to.r1 + (int)r, to.c1 + (int)c, to.r1 + (int)r, to.c1 + (int)c}).empty()) {
                ++odd;
                no = g_wb.Enter(g_sheet, to.r1 + (int)r, to.c1 + (int)c, L"'" + rows[r][c], note);
            }
            if (!no.empty()) return no;
        }
        return L"";
    });
    if (!ok) return;
    g_first.r = -1; g_r = to.r1; g_c = to.c1; g_er = to.r1 + (int)rows.size() - 1; g_ec = to.c1 + (int)w - 1;
    ShowCursor2();
    ReadCursor(L"Pasted");
    if (odd) SayAfter(Count(odd, L"text", L"texts") + L" that starts with = could not be used as a formula and stays as text.");
}

// ---------------------------------------------------------------- find and replace
static std::wstring Low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static bool Matches(int s, int r, int c) {
    std::wstring w = g_case ? g_what : Low(g_what);
    for (const std::wstring& t0 : {g_wb.Shown(s, r, c), g_wb.EditText(s, r, c)}) {
        std::wstring t = g_case ? t0 : Low(t0);
        if (g_whole ? t == w : t.find(w) != std::wstring::npos) return true;
    }
    return false;
}
static void SwitchSheet(int s) {
    g_places.resize(g_wb.sheets.size());
    g_places[g_sheet] = {g_r, g_c, g_top, g_left};
    g_sheet = s;
    Place p = g_places[s];
    g_top = p.top;
    g_left = p.left;
    g_first.r = -1;
    g_r = g_er = p.r;
    g_c = g_ec = p.c;
}
static bool FindCell(bool back) {
    if (g_what.empty()) { Say(L"Nothing to find. Press Ctrl+F."); return false; }
    int n = (int)g_wb.sheets.size();
    std::vector<std::pair<int, std::pair<int, int>>> all;
    for (int s = 0; s < n; ++s) {
        if (!g_wb.sheets[s].grid || g_wb.sheets[s].hidden || (!g_everySheet && s != g_sheet)) continue;
        for (auto& r : g_wb.sheets[s].rows) for (auto& c : r.second.cells) if ((c.second.t != V_EMPTY || c.second.f) && Matches(s, r.first, c.first)) all.push_back({s, {r.first, c.first}});
    }
    if (all.empty()) { Say(L"Not found: " + g_what); return false; }
    std::pair<int, std::pair<int, int>> here{g_sheet, {g_r, g_c}};
    size_t i;
    bool wrapped = false;
    if (!back) { i = std::upper_bound(all.begin(), all.end(), here) - all.begin(); if (i == all.size()) { i = 0; wrapped = true; } }
    else { i = std::lower_bound(all.begin(), all.end(), here) - all.begin(); if (i == 0) { i = all.size(); wrapped = true; } --i; }
    std::wstring before;
    if (all[i].first != g_sheet) { SwitchSheet(all[i].first); before = L"Sheet " + g_wb.sheets[g_sheet].name; }
    else if (wrapped) before = back ? L"From the end" : L"From the start";
    GoTo(all[i].second.first, all[i].second.second, before);
    return true;
}
static std::wstring g_kept;  // formulas that would not be formulas any more
static int ReplaceEverywhere() {
    int count = 0, kept = 0;
    std::wstring at;
    Change(L"replacing", false, [&]() -> std::wstring {
        for (int s = 0; s < (int)g_wb.sheets.size(); ++s) {
            if (!g_wb.sheets[s].grid || g_wb.sheets[s].hidden || (!g_everySheet && s != g_sheet)) continue;
            std::vector<std::pair<int, int>> hits;
            std::wstring w = g_case ? g_what : Low(g_what);
            auto has = [&](const std::wstring& t0) { std::wstring t = g_case ? t0 : Low(t0); return g_whole ? t == w : t.find(w) != std::wstring::npos; };
            for (auto& r : g_wb.sheets[s].rows) for (auto& c : r.second.cells) if ((c.second.t != V_EMPTY || c.second.f) && has(g_wb.EditText(s, r.first, c.first))) hits.push_back({r.first, c.first});
            for (auto& h : hits) {
                std::wstring t = g_wb.EditText(s, h.first, h.second), low = g_case ? t : Low(t), o, note;
                if (g_whole) o = g_with;
                else for (size_t i = 0;;) {
                    size_t p = low.find(w, i);
                    if (p == std::wstring::npos) { o += t.substr(i); break; }
                    o += t.substr(i, p - i) + g_with;
                    i = p + w.size();
                }
                std::wstring no = g_wb.Enter(s, h.first, h.second, o, note);
                if (!no.empty() && !t.empty() && t[0] == L'=' && !g_wb.sheets[s].isProtected) { if (!kept++) at = Addr(h.first, h.second); continue; }
                if (!no.empty()) return L"Nothing was replaced. " + Addr(h.first, h.second) + L" on the sheet " + g_wb.sheets[s].name + L": " + no;
                ++count;
            }
        }
        return L"";
    }) || (count = -1);
    g_kept = kept && count >= 0 ? L" " + Count(kept, L"formula stays as it was", L"formulas stay as they were") + L", the first one in " + at + L"." : L"";
    return count;
}
static INT_PTR CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto text = [&](int id) { wchar_t b[1000] = L""; GetDlgItemTextW(h, id, b, 1000); return std::wstring(b); };
    switch (m) {
    case WM_INITDIALOG:
        SetDlgItemTextW(h, IDC_XF_WHAT, g_what.c_str());
        SetDlgItemTextW(h, IDC_XF_REPL, g_with.c_str());
        CheckDlgButton(h, IDC_XF_CASE, g_case);
        CheckDlgButton(h, IDC_XF_WHOLE, g_whole);
        CheckDlgButton(h, IDC_XF_ALLSHEETS, g_everySheet);
        SetFocus(GetDlgItem(h, IDC_XF_WHAT));
        if (!l) SendDlgItemMessageW(h, IDC_XF_WHAT, EM_SETSEL, 0, -1);
        AutoCancel(h);
        return FALSE;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == IDOK || id == IDC_XF_PREV || id == IDC_XF_ALL) {
            g_what = text(IDC_XF_WHAT);
            g_with = text(IDC_XF_REPL);
            g_case = IsDlgButtonChecked(h, IDC_XF_CASE) == BST_CHECKED;
            g_whole = IsDlgButtonChecked(h, IDC_XF_WHOLE) == BST_CHECKED;
            g_everySheet = IsDlgButtonChecked(h, IDC_XF_ALLSHEETS) == BST_CHECKED;
            if (g_what.empty()) { SetFocus(GetDlgItem(h, IDC_XF_WHAT)); return TRUE; }
            EndDialog(h, id);
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    }
    return FALSE;
}
static void FindDialog(bool replace) {
    std::wstring a, b;
    if (TestInput(a)) {
        g_what = a;
        if (!replace) { FindCell(false); return; }
        TestInput(b);
        g_with = b;
        Say(Count(std::max(0, ReplaceEverywhere()), L"cell", L"cells") + L" changed.");
        return;
    }
    INT_PTR k = Dialog(IDD_XFIND, FindProc, replace);
    if (k == IDOK) FindCell(false);
    else if (k == IDC_XF_PREV) FindCell(true);
    else if (k == IDC_XF_ALL) {
        int n = ReplaceEverywhere();
        if (n >= 0) ReadCursor(n ? Count(n, L"cell", L"cells") + L" changed" + (g_kept.empty() ? L"" : L"." + g_kept) : g_kept.empty() ? L"Not found: " + g_what : L"Nothing was replaced." + g_kept);
    }
}

// ---------------------------------------------------------------- sheets
static std::wstring SheetWords() {
    int n = 0, at = 0, hidden = 0;
    for (auto& r : g_wb.sheets[g_sheet].rows) hidden += r.second.hidden;
    for (int i = 0; i < (int)g_wb.sheets.size(); ++i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) { ++n; if (i == g_sheet) at = n; }
    return g_wb.sheets[g_sheet].name + (at ? L", sheet " + std::to_wstring(at) + L" of " + std::to_wstring(n) : L", hidden sheet") +
           (g_wb.sheets[g_sheet].isProtected ? L", protected" : L"") + (hidden ? L", " + Count(hidden, L"row", L"rows") + L" hidden" : L"");
}
static void OpenSheet(int s, const std::wstring& before = L"") {
    SwitchSheet(s);
    ShowCursor2();
    ReadCursor((before.empty() ? L"" : before + L". ") + SheetWords());
}
static void NextSheet(int d) {
    int s = g_sheet;
    for (;;) {
        s += d;
        if (s < 0 || s >= (int)g_wb.sheets.size()) { Say(d > 0 ? L"Last sheet, " + g_wb.sheets[g_sheet].name : L"First sheet, " + g_wb.sheets[g_sheet].name); return; }
        if (g_wb.sheets[s].grid && !g_wb.sheets[s].hidden) break;
    }
    OpenSheet(s);
}
static void SheetList() {
    std::vector<std::wstring> items;
    std::vector<int> at;
    int cur = 0;
    for (int i = 0; i < (int)g_wb.sheets.size(); ++i) {
        auto& s = g_wb.sheets[i];
        if (!s.grid || s.hidden == 2) continue;
        int rows, cols;
        g_wb.Extent(i, rows, cols);
        if (i == g_sheet) cur = (int)items.size();
        items.push_back(s.name + (rows ? L", " + Count(rows, L"row", L"rows") + L", " + Count(cols, L"column", L"columns") : L", empty") + (s.hidden ? L", hidden" : L"") + (s.isProtected ? L", protected" : L""));
        at.push_back(i);
    }
    int k = Pick(L"Sheets", L"&Sheets:", items, cur);
    if (k >= 0) OpenSheet(at[k]);
}
static void NewSheet() {
    std::wstring name = g_wb.NewSheetName();
    if (!AskText(L"Add a Sheet", L"&Name of the new sheet:", name)) return;
    if (Change(L"adding a sheet", true, [&] { return g_wb.AddSheet(name); })) { g_wb.NoteAfter((int)g_wb.sheets.size() - 1); OpenSheet((int)g_wb.sheets.size() - 1, L"Added"); }
}
static void RenameSheet() {
    std::wstring name = g_wb.sheets[g_sheet].name;
    if (!AskText(L"Rename the Sheet", L"&New name:", name) || name == g_wb.sheets[g_sheet].name) return;
    if (Change(L"renaming the sheet", true, [&] { return g_wb.RenameSheet(g_sheet, name); })) ReadCursor(L"The sheet is now named " + name);
}
static void CopySheet() {
    std::wstring name;
    for (int i = 2;; ++i) { name = g_wb.sheets[g_sheet].name.substr(0, 25) + L" " + std::to_wstring(i); if (g_wb.SheetIndex(name) < 0) break; }
    if (!AskText(L"Copy the Sheet " + g_wb.sheets[g_sheet].name, L"&Name of the copy:", name)) return;
    std::wstring left;
    int s = g_sheet;
    if (!Change(L"copying the sheet", true, [&] { return g_wb.CopySheet(s, name, left); })) return;
    g_places.insert(g_places.begin() + std::min<size_t>(s + 1, g_places.size()), Place());
    g_wb.NoteAfter(s + 1);
    g_clip.book = -1;
    OpenSheet(s + 1, L"Copied");
    if (!left.empty()) SayAfter(L"The copy is without " + left + L".");
}
static void MoveSheet() {
    std::vector<std::wstring> v;
    std::vector<int> at;
    int cur = -1;
    for (int i = 0; i < (int)g_wb.sheets.size(); ++i) {
        if (i == g_sheet) { cur = (int)v.size(); continue; }
        if (g_wb.sheets[i].hidden) continue;
        v.push_back(L"Before " + g_wb.sheets[i].name);
        at.push_back(i);
    }
    if (v.empty()) { Say(L"This is the only sheet."); return; }
    v.push_back(L"To the end");
    int k = Pick(L"Move the Sheet " + g_wb.sheets[g_sheet].name, L"&Place:", v, std::min(cur + 1, (int)v.size() - 1));
    if (k < 0) return;
    int s = g_sheet, to = k < (int)at.size() ? at[k] - (at[k] > s ? 1 : 0) : (int)g_wb.sheets.size() - 1;
    if (to == s) { Say(L"The sheet is there already."); return; }
    SwitchSheet(s);
    Place mine = g_places[s];
    if (!Change(L"moving the sheet", true, [&] { std::wstring no = g_wb.MoveSheet(s, to); if (no.empty()) g_sheet = to; return no; })) return;
    g_wb.NoteAfter(to);
    g_places.erase(g_places.begin() + s);
    g_places.insert(g_places.begin() + to, mine);
    g_clip.book = -1;
    ReadCursor(L"Moved. " + SheetWords());
}
static void HideSheet() {
    int s = g_sheet, to = -1;
    for (int i = s + 1; i < (int)g_wb.sheets.size() && to < 0; ++i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) to = i;
    for (int i = s - 1; i >= 0 && to < 0; --i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) to = i;
    if (to < 0) { Refuse(L"This is the only sheet that is not hidden."); return; }
    std::wstring name = g_wb.sheets[s].name;
    if (Change(L"hiding the sheet " + name, true, [&] { return g_wb.HideSheet(s, true); })) { g_wb.NoteAfter(to); OpenSheet(to, L"The sheet " + name + L" is hidden"); }
}
static void ShowSheet() {
    std::vector<std::wstring> v;
    std::vector<int> at;
    for (int i = 0; i < (int)g_wb.sheets.size(); ++i) if (g_wb.sheets[i].hidden == 1 && g_wb.sheets[i].grid) { v.push_back(g_wb.sheets[i].name); at.push_back(i); }
    if (v.empty()) { Say(L"There are no hidden sheets."); return; }
    int k = v.size() == 1 ? 0 : Pick(L"Show a Hidden Sheet", L"&Hidden sheets:", v, 0);
    if (k >= 0 && Change(L"showing the sheet " + v[k], true, [&] { return g_wb.HideSheet(at[k], false); })) { g_wb.NoteAfter(at[k]); OpenSheet(at[k], L"Shown again"); }
}
static void DeleteSheet() {
    std::wstring name = g_wb.sheets[g_sheet].name, v;
    int k = TestInput(v) ? (v == L"yes" ? IDYES : IDNO) : Ask(L"Delete the sheet " + name + L" with everything on it?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
    if (k != IDYES) return;
    int s = g_sheet, to = -1;
    if (!Change(L"deleting the sheet " + name, true, [&] {
            std::wstring no = g_wb.DeleteSheet(s);
            if (no.empty()) {
                for (int i = std::min(s, (int)g_wb.sheets.size() - 1); i >= 0 && to < 0; --i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) to = i;
                for (int i = 0; i < (int)g_wb.sheets.size() && to < 0; ++i) if (g_wb.sheets[i].grid && !g_wb.sheets[i].hidden) to = i;
                g_sheet = to;
                if (s < (int)g_places.size()) g_places.erase(g_places.begin() + s);
                g_places.resize(g_wb.sheets.size());
                g_first.r = -1;
                g_r = g_er = g_places[to].r;
                g_c = g_ec = g_places[to].c;
                g_top = g_places[to].top;
                g_left = g_places[to].left;
            }
            return no;
        })) return;
    g_clip.book = -1;
    g_wb.NoteAfter(g_sheet);
    ReadCursor(L"Deleted the sheet " + name + L". " + SheetWords());
}

// ---------------------------------------------------------------- reading
static bool IsText(int r, int c) { return g_wb.Get(g_sheet, r, c).t == V_STR; }
// The headings of a cell: the first text above it in its column, the first text to its left.
static std::wstring Heading(int r, int c, bool column) {
    for (auto& t : g_wb.sheets[g_sheet].tables) if (column && t.header && t.a.Has(r, c) && r > t.a.r1) return CellText(g_sheet, t.a.r1, c);
    std::wstring h;
    for (int i = 0; i < (column ? std::min(r, 200000) : c); ++i) {
        int rr = column ? i : r, cc = column ? c : i;
        if (!IsText(rr, cc)) continue;
        if (!column || Filled(rr, cc + 1) || Filled(rr, cc - 1)) return CellText(g_sheet, rr, cc);
        if (h.empty()) h = CellText(g_sheet, rr, cc);  // a title stands alone in its row, the headings under it do not
        if (i > 20) break;
    }
    return h;
}
static std::wstring Where() {
    Area a = SheetSelection();
    std::wstring s = L"Sheet " + SheetWords() + L". ";
    if (!OneCell()) {
        s += AreaWords(a) + L" selected";
        std::wstring m = SumWords(a);
        return s + (m.empty() ? L", all blank." : L". " + m + L".");
    }
    s += L"Cell " + CellWords(g_r, g_c) + L".";
    std::wstring ch = Heading(g_r, g_c, true), rh = Heading(g_r, g_c, false);
    if (!ch.empty()) s += L" Column heading: " + ch + L".";
    if (!rh.empty()) s += L" Row heading: " + rh + L".";
    return s;
}
static std::wstring FormatName(const std::wstring& code) {
    for (auto& f : kFormats) if (code == f.code) { std::wstring n = f.name; size_t p = n.find(L':'); return p == std::wstring::npos ? n : n.substr(0, p); }
    return code;
}
static void Details() {
    int r = g_r, c = g_c;
    const Cell* x = g_wb.At(g_sheet, r, c);
    int st = g_wb.StyleAt(g_sheet, r, c);
    std::wstring t = CellText(g_sheet, r, c), o = L"Cell " + CellPlace(r, c) + L", sheet " + g_wb.sheets[g_sheet].name + L"\r\n";
    o += L"Shows: " + (t.empty() ? L"blank" : t) + L"\r\n";
    if (x && x->f) {
        o += L"Formula: =" + ShownFormula(x->f->text) + L"\r\n";
        std::wstring no = g_wb.CannotAt(g_sheet, r, c);
        if (!no.empty()) o += L"Accessible Office cannot calculate " + no + L". The value is the one saved in the file; Excel calculates it when it opens the file.\r\n";
        else if (x->stale) o += L"The value is not up to date: the formula uses a cell that Accessible Office cannot calculate, or it depends on itself.\r\n";
    } else if (x && x->t == V_NUM && g_wb.EditText(g_sheet, r, c) != t) o += L"Value: " + g_wb.EditText(g_sheet, r, c) + L"\r\n";
    std::wstring ch = Heading(r, c, true), rh = Heading(r, c, false);
    if (!ch.empty()) o += L"Column heading: " + ch + L"\r\n";
    if (!rh.empty()) o += L"Row heading: " + rh + L"\r\n";
    o += L"Number format: " + FormatName(g_wb.FormatCode(st)) + L"\r\n";
    const FontInfo& f = g_wb.Font(st);
    std::wstring look;
    if (f.b) look += L"bold, ";
    if (f.i) look += L"italic, ";
    if (f.u) look += L"underlined, ";
    int al = g_wb.Xf(st).align;
    look += al == 1 ? L"aligned left, " : al == 2 ? L"centered, " : al == 3 ? L"aligned right, " : L"";
    if (g_wb.Xf(st).wrap) look += L"text wraps, ";
    look += L"font size " + GeneralNumber(f.size);
    std::wstring more = CellLookWords(g_wb, st);
    if (!more.empty()) look += L", " + more;
    o += L"Look: " + look + L"\r\n";
    std::wstring s = g_wb.CommentAt(g_sheet, r, c);
    if (!s.empty()) o += L"Comment: " + s + L"\r\n";
    s = g_wb.LinkAt(g_sheet, r, c);
    if (!s.empty()) o += L"Link: " + s + L"\r\n";
    auto list = g_wb.Choices(g_sheet, r, c);
    if (!list.empty()) { o += L"Allowed values (Alt+Down to choose): "; for (size_t i = 0; i < list.size() && i < 50; ++i) o += (i ? L", " : L"") + list[i]; o += L"\r\n"; }
    s = g_wb.RuleText(g_sheet, r, c);
    if (!s.empty()) o += L"Takes only: " + s + L"\r\n";
    if (const Validation* v = g_wb.CheckAt(g_sheet, r, c)) if (!v->prompt.empty() || !v->title.empty()) o += L"Hint: " + v->title + (v->title.empty() || v->prompt.empty() ? L"" : L": ") + v->prompt + L"\r\n";
    if (const Area* a = g_wb.ArrayAt(g_sheet, r, c)) o += L"Part of an array formula in " + AreaWords(*a) + L"\r\n";
    for (auto& tb : g_wb.sheets[g_sheet].tables) if (tb.a.Has(r, c)) o += L"In the table " + tb.name + L", " + AreaWords(tb.a) + L"\r\n";
    if (g_wb.sheets[g_sheet].isProtected) o += g_wb.Xf(st).locked ? L"Locked: the sheet is protected\r\n" : L"Can be changed, though the sheet is protected\r\n";
    std::wstring fixed;
    for (size_t i = 0; i < o.size(); ++i) { if (o[i] == L'\n' && (!i || o[i - 1] != L'\r')) fixed += L'\r'; fixed += o[i]; }
    if (g_autoTest) { g_lastSpoken = fixed; return; }
    Show(L"About Cell " + Addr(r, c), fixed);
}
static void ChooseValue() {
    auto list = g_wb.Choices(g_sheet, g_r, g_c);
    std::wstring label = L"&Value for " + Addr(g_r, g_c) + L":";
    if (list.empty()) {
        // as in Excel: the texts used in this column
        std::vector<std::wstring> seen;
        for (auto& r : g_wb.sheets[g_sheet].rows) {
            const Cell* x = g_wb.At(g_sheet, r.first, g_c);
            if (x && x->t == V_STR && !x->f && r.first != g_r) { std::wstring t = g_wb.Shown(g_sheet, r.first, g_c); if (seen.size() < 1000 && std::find(seen.begin(), seen.end(), t) == seen.end()) seen.push_back(t); }
        }
        std::sort(seen.begin(), seen.end());
        list = seen;
        label = L"&Texts in this column:";
    }
    if (list.empty()) { Say(L"This cell has no list of values."); return; }
    std::wstring no = g_wb.MayChange(g_sheet, {g_r, g_c, g_r, g_c});
    if (!no.empty()) { Refuse(no); return; }
    std::wstring now = g_wb.Shown(g_sheet, g_r, g_c), note;
    int at = (int)(std::find(list.begin(), list.end(), now) - list.begin());
    int k = Pick(L"Choose", label, list, at < (int)list.size() ? at : 0);
    if (k < 0) return;
    std::wstring v = list[k];
    std::wstring f;
    if (ParseEntry(v, f, false, 2000).t == V_STR && !v.empty() && (v[0] == L'=' || v[0] == L'\'')) v = L"'" + v;
    if (Change(L"choosing a value", false, [&] { return g_wb.Enter(g_sheet, g_r, g_c, v, note); })) ReadCursor();
}
static void Information() {
    std::wstring o = g_wb.path.empty() ? L"New workbook, not saved yet\r\n" : g_wb.path + L"\r\n";
    int hidden = 0, sheets = 0;
    size_t cells = 0, formulas = 0, comments = 0;
    for (auto& s : g_wb.sheets) { if (s.hidden) ++hidden; else ++sheets; comments += s.comments.size(); for (auto& r : s.rows) for (auto& c : r.second.cells) { if (c.second.t != V_EMPTY) ++cells; if (c.second.f) ++formulas; } }
    o += Count(sheets, L"sheet", L"sheets") + (hidden ? L", and " + Count(hidden, L"hidden sheet", L"hidden sheets") : L"") + L"\r\n";
    o += Count((double)cells, L"filled cell", L"filled cells") + L", " + Count((double)formulas, L"formula", L"formulas") + (comments ? L", " + Count((double)comments, L"comment", L"comments") : L"") + L"\r\n";
    int charts = 0;
    for (auto& s : g_wb.sheets) charts += s.grid ? s.charts : 0;
    if (charts) o += Count(charts, L"chart", L"charts") + L". Alt+Shift+C reads the charts of a sheet.\r\n";
    std::wstring n = g_wb.NotShown();
    if (!n.empty()) o += L"Not shown here, but kept in the file: " + n + L"\r\n";
    if (g_wb.macros) o += L"The workbook has macros. They are kept and do not run here.\r\n";
    if (g_wb.isSigned) o += L"The workbook has a digital signature. Saving a change removes it.\r\n";
    int stale = g_wb.StaleCount();
    if (stale) o += Count(stale, L"formula", L"formulas") + L" not up to date. Excel calculates them when it opens the file.\r\n";
    if (g_autoTest) { g_lastSpoken = o; return; }
    Show(L"Workbook Information", o);
}

// ---------------------------------------------------------------- comments, charts, printing
static void Comment() {
    std::wstring now = g_wb.CommentAt(g_sheet, g_r, g_c), t = now;
    if (!now.empty() && g_wb.ThreadAt(g_sheet, g_r, g_c)) { Show(L"Comment of " + Addr(g_r, g_c), now + L"\r\n\r\nThis is a conversation made in a newer Excel. Only Excel can add to it."); return; }
    LeaveCells();
    if (!AskLong(now.empty() ? L"New Comment" : L"Change Comment", L"&Comment of " + Addr(g_r, g_c) + (now.empty() ? L":" : L" (empty deletes it):"), t, g_book) || t == now) return;
    while (!t.empty() && iswspace(t.back())) t.pop_back();
    if (t.empty() && now.empty()) return;
    if (Change(L"comment", true, [&] { return g_wb.SetComment(g_sheet, g_r, g_c, t); })) Say(t.empty() ? L"Comment deleted." : now.empty() ? L"Comment added." : L"Comment changed.");
}
static void DeleteComment() {
    if (g_wb.CommentAt(g_sheet, g_r, g_c).empty()) { Say(L"This cell has no comment."); return; }
    if (g_wb.ThreadAt(g_sheet, g_r, g_c) && Ask(L"This comment is a conversation with all its answers. Delete all of it?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    if (Change(L"deleting a comment", true, [&] { return g_wb.SetComment(g_sheet, g_r, g_c, L""); })) Say(L"Comment deleted.");
}
static void CommentList() {
    auto& all = g_wb.sheets[g_sheet].comments;
    if (all.empty()) { Say(L"This sheet has no comments. Shift+F2 writes one."); return; }
    std::vector<std::wstring> items;
    std::vector<std::pair<int, int>> at;
    int now = 0;
    for (auto& c : all) {
        std::wstring t = c.second;
        for (auto& ch : t) if (ch == L'\n' || ch == L'\r') ch = L' ';
        if (c.first == std::make_pair(g_r, g_c)) now = (int)at.size();
        items.push_back(Addr(c.first.first, c.first.second) + L": " + t.substr(0, 300));
        at.push_back(c.first);
    }
    int k = Pick(L"Comments", L"&Comments of this sheet; Enter goes to the cell:", items, now);
    if (k >= 0) GoTo(at[k].first, at[k].second);
}

static void NewChart() {
    Area a = SheetSelection();
    if (OneCell()) { int t; Area f; a = g_wb.FilterAt(g_sheet, g_r, g_c, f, t) ? f : g_wb.Region(g_sheet, g_r, g_c); }  // the table around the cursor, as in Excel
    a = Used(a);
    Chart c;
    ChartRefs refs;
    if (!Workbook::ChartRange(g_wb, g_sheet, a, c, refs)) { Say(L"There are no numbers here. Select the cells with the numbers and their headings first."); return; }
    std::vector<std::wstring> kinds;
    for (int i = 0; i < CT_COUNT; ++i) kinds.push_back(ChartTypeName(i));
    std::wstring what = std::to_wstring(c.series.size()) + (c.series.size() == 1 ? L" series: " : L" series: ") + c.series[0].name;
    for (size_t i = 1; i < c.series.size() && i < 4; ++i) what += L", " + c.series[i].name;
    int k = Pick(L"New Chart", L"&Kind of chart for " + AreaWords(a) + L", " + what + L", " + Count((double)c.cats.size(), L"category", L"categories") + L":", kinds, 0);
    if (k < 0) return;
    std::wstring title = c.series.size() == 1 ? c.series[0].name : L"";
    if (!AskText(L"New Chart", L"&Title of the chart (may stay empty):", title)) return;
    if (!Change(L"new chart", true, [&] { return g_wb.AddChart(g_sheet, a, k, title); })) return;
    Say(kinds[k] + L" added" + (title.empty() ? L"" : L": " + title) + L". Alt+Shift+C reads the charts of this sheet.");
}
static void ChartList() {
    auto all = g_wb.Charts(g_sheet);
    if (all.empty()) { Say(L"This sheet has no charts. Select cells and press Ctrl+Shift+C for one."); return; }
    std::vector<std::wstring> items;
    for (auto& c : all) items.push_back((c.data.title.empty() ? c.name : c.data.title) + L". " + ChartTypeName(c.data.type) + L", at " + Addr(c.place.r1, c.place.c1));
    int k = all.size() == 1 && !g_autoTest ? 0 : Pick(L"Charts", L"&Charts of this sheet:", items, 0);
    if (k < 0) return;
    std::wstring t = ChartToText(all[k].data), at = Addr(all[k].place.r1, all[k].place.c1);
    int what = Pick(L"Chart", L"&" + items[k] + L":", {L"Read it", L"Delete it", L"Go to its place"}, 0);
    if (what == 0) Show(L"Chart", ChartSummary(all[k].data) + L"\r\n\r\n" + t);
    else if (what == 1) { if (Change(L"deleting a chart", true, [&] { return g_wb.DeleteChart(g_sheet, all[k].part); })) Say(L"Chart deleted."); }
    else if (what == 2) GoTo(all[k].place.r1, all[k].place.c1);
}

static void PrintSheet() {
    int rows, cols;
    g_wb.Extent(g_sheet, rows, cols);
    if (!rows) { Say(L"The sheet is empty."); return; }
    Area a{0, 0, rows - 1, cols - 1};
    if (!OneCell()) {
        Area b = Used(SheetSelection());
        int k = Pick(L"Print", L"&What to print:", {L"The whole sheet " + g_wb.sheets[g_sheet].name, L"Only the selected cells, " + AreaWords(b)}, 1);
        if (k < 0) return;
        if (k == 1) a = b;
    }
    LeaveCells();
    StartPrint(g_book, SheetJob(g_wb, g_sheet, a));
}

static const wchar_t* kSheetKeys =
    L"Quick work, in every window\r\n"
    L"Alt+Q: find a command. Type what you want to do, in English or Kannada, and press Enter\r\n"
    L"Applications key, Shift+F10 or the right mouse button: a menu of what can be done with the cell or the selected cells, rows or columns\r\n"
    L"Ctrl+O: open any file (Word, Excel, PowerPoint, PDF, also the old .doc, .xls and .ppt).  Ctrl+Shift+O: recent files\r\n"
    L"F11: the whole sheet, with the heading before each value, as one text; Enter there goes to the place.  Alt+F7: spelling\r\n"
    L"F12: save as.  File menu, Lock with a Password: the file opens only with its password\r\n"
    L"Ctrl+Shift+H: say the headings when the cursor comes to another column or row, or not\r\n"
    L"Ctrl+Shift+F: the row as a form. Type a value, Enter: next field, Page Down: next row; after the last row a new one begins\r\n"
    L"Data menu: totals for each group, remove repeated rows, split one column into several.  Read menu: check the workbook\r\n"
    L"\r\nMoving\r\n"
    L"Arrows: next cell; its value is read first, then its name (B3)\r\n"
    L"Ctrl+arrows: the end of the filled cells.  Home: first column.  Ctrl+Home: A1.  Ctrl+End: last filled cell\r\n"
    L"  After something was typed these keys, Home, Page Down and Page Up take it into the cell and go on\r\n"
    L"Page Down / Page Up: 20 rows.  Alt+Page Down / Alt+Page Up: 10 columns.  Tab / Shift+Tab: right / left\r\n"
    L"Ctrl+G or F5: go to a cell, for example C25 or Sheet2!A1\r\n"
    L"Ctrl+Page Down / Ctrl+Page Up: next / previous sheet.  F7: list of sheets\r\n"
    L"\r\nReading\r\n"
    L"Ctrl+Shift+W: where am I, with the headings of the column and row; with cells selected, their sum\r\n"
    L"F8: all about this cell: formula, format, comment, link, allowed values\r\n"
    L"\r\nTyping\r\n"
    L"Type to replace a cell; F2 changes what is there.  Enter: down.  Tab: right.  Escape: leave it as it was\r\n"
    L"After cells typed with Tab, Enter goes to the beginning of the next row\r\n"
    L"Alt+Enter: a new line in the cell.  Alt+Down: choose from the list of values\r\n"
    L"A formula starts with =, for example =SUM(B2:B10).  Alt+=: sum of the numbers above or to the left\r\n"
    L"  While a formula is written, the arrows go to the cells and put their names in: =SUM( then Up, and Shift+Up for more cells.\r\n"
    L"  F4: the cell stays the same when the formula is copied, as $B$2.  Closing brackets at the end may be left out\r\n"
    L"Shift+F3: choose a formula from a list, by name or by what it does (English or Kannada), and fill it in box by box.\r\n"
    L"  Select the cells first and they are filled in for you; the result goes under them. Also while typing a formula\r\n"
    L"Ctrl+;: today's date.  Delete: clear.  Ctrl+Z / Ctrl+Y: undo / redo\r\n"
    L"\r\nSelecting and changing\r\n"
    L"Shift+arrows: select.  Ctrl+Space: column.  Shift+Space: row.  Ctrl+Shift+8: the filled cells around.  Ctrl+A: all filled cells\r\n"
    L"  Ctrl+Shift+Space: the whole sheet.  Ctrl+Shift+Home / End: up to the first / last cell.  Shift+Backspace: only this cell again\r\n"
    L"  In selected cells: Enter and Tab go round in them, with Shift backward; Ctrl+.: the next corner; Ctrl+Backspace: say the cell again\r\n"
    L"Ctrl+C, X, V: copy, cut, paste.  Ctrl+Shift+V: paste only the values\r\n"
    L"Ctrl+Shift+D: fill in order: 1, 2, 3, or 5, 10, 15, dates, days, months.  Ctrl+K: a link\r\n"
    L"Format menu: font size, colors, borders, hide rows and columns\r\n"
    L"Data menu, Data Validation: what the cells take (numbers, dates, a list, a length, a formula), a hint that is said there, and a message of your own\r\n"
    L"Sheet menu: copy, move or hide the sheet\r\n"
    L"Ctrl+D / Ctrl+R: fill down / right.  Ctrl++ / Ctrl+-: insert / delete rows or columns\r\n"
    L"Ctrl+1: number format.  Ctrl+B, I, U: bold, italic, underline.  Ctrl+L, E, Ctrl+Shift+R: left, center, right\r\n"
    L"Ctrl+Shift+J: merge cells.  Shift+F11: add a sheet\r\n"
    L"Shift+F2: write or change the comment of a cell.  Alt+Shift+M: all comments of the sheet\r\n"
    L"Ctrl+Shift+C: a chart of the selected cells.  Alt+Shift+C: the charts of the sheet, read or deleted\r\n"
    L"F9: sort rows.  Ctrl+Shift+L: show only some rows (filter); Data menu, Show All Rows brings the others back\r\n"
    L"\r\nFiles and finding\r\n"
    L"Ctrl+N new, Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+F4 close the workbook\r\n"
    L"Ctrl+P print.  Open and Save As also take .csv files (values separated by commas)\r\n"
    L"Ctrl+F find, F3 / Ctrl+F3 next / previous, Ctrl+H replace\r\n";

// ---------------------------------------------------------------- files
static std::wstring Extension(const std::wstring& p) {
    size_t d = p.find_last_of(L'.'), s = p.find_last_of(L"\\/");
    return d == std::wstring::npos || (s != std::wstring::npos && d < s) ? L"" : Low(p.substr(d));
}
static bool IsCsv(const std::wstring& p) { std::wstring e = Extension(p); return e == L".csv" || e == L".tsv"; }
bool IsWorkbookPath(const std::wstring& p) {
    std::wstring e = Extension(p);
    return e == L".xlsx" || e == L".xlsm" || e == L".xltx" || e == L".xltm" || e == L".xlt" || e == L".xls" || e == L".xlsb" || IsCsv(p);
}
static bool AskBookPath(std::wstring& out, bool save) {
    if (g_autoTest) return false;
    static wchar_t buf[MAX_PATH * 4];
    buf[0] = 0;
    if (save && !g_wb.path.empty()) {
        std::wstring b = g_wb.path.substr(0, g_wb.path.size() - Extension(g_wb.path).size());
        wcsncpy(buf, b.c_str(), MAX_PATH * 4 - 1);
    }
    LeaveCells();
    OPENFILENAMEW o{};
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_book ? g_book : g_main;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    const wchar_t* ext = save && g_wb.macros ? L"xlsm" : L"xlsx";
    o.lpstrDefExt = ext;
    if (save) {
        o.lpstrFilter = g_wb.macros ? L"Excel Workbook with Macros (*.xlsm)\0*.xlsm\0Values of this sheet (*.csv)\0*.csv\0" : L"Excel Workbook (*.xlsx)\0*.xlsx\0Values of this sheet (*.csv)\0*.csv\0";
        o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    } else {
        o.lpstrFilter = OpenFilter();
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    }
    if (!FileDialog(&o, save)) return false;
    out = buf;
    if (save && o.nFilterIndex == 2 && !IsCsv(out)) out = out.substr(0, out.size() - (Extension(out) == std::wstring(L".") + ext ? 5 : 0)) + L".csv";
    if (save && !IsCsv(out) && Extension(out) != std::wstring(L".") + ext) out += std::wstring(L".") + ext;
    return true;
}
static ULONGLONG g_fileTime;  // of the file when it was opened or saved here
static ULONGLONG FileTimeOf(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    return !p.empty() && GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d) ? ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime : 0;
}
bool SaveWorkbookTo(const std::wstring& path) {
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    std::wstring err;
    bool ok = IsCsv(path) ? g_wb.SaveCsv(g_sheet, path, err) : g_wb.Save(path, err);
    if (ok && IsCsv(path)) { g_wb.path = path; g_wb.modified = false; g_wb.origin = Origin(); }
    SetCursor(old);
    if (!ok) { Ask(L"Could not save " + path + L".\n" + err, MB_ICONERROR); return false; }
    g_fileTime = FileTimeOf(path);
    GuardSaved(KEPT_SHEET);
    AddRecent(path);
    RefreshRecentMenu();
    Refresh();
    return true;
}
static bool SaveBook(bool ask) {
    if (!FinishEdit()) return false;
    std::wstring p = g_wb.path;
    if (ask || p.empty() || g_wb.origin.old) { if (!AskBookPath(p, true)) return false; }
    else if (ULONGLONG t = FileTimeOf(p); t && t != g_fileTime &&
             Ask(L"Another program has changed this file since it was opened here. Save over it? What was changed there will be lost. With No, Save As keeps both.",
                 MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2) != IDYES) return false;
    if (IsCsv(p) && !g_wb.OnlyValues(g_sheet)) {
        int r = Ask(L"A .csv file keeps only the values of this sheet: no formulas, formats, comments, charts or other sheets. Save an Excel workbook instead?\n\nYes saves an Excel workbook. No saves the .csv file.", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return false;
        if (r == IDYES) {
            p = p.substr(0, p.size() - 4) + L".xlsx";
            if (GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES && Ask(p + L" is there already. Replace it?", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2) != IDYES) return false;
        }
    }
    if (IsCsv(p) && !MayLosePassword(g_wb.origin, g_book)) return false;
    if (!SaveWorkbookTo(p)) return false;
    int n = g_wb.StaleCount();
    Say(n ? L"Saved. Excel will calculate " + Count(n, L"formula", L"formulas") + L" when it opens the file." : L"Saved.");
    return true;
}
static bool MayLeave() {
    if (!g_book) return true;
    if (!FinishEdit()) return false;
    if (!g_wb.modified) return true;
    int r = Ask(L"Save the changes to the workbook?", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    return r != IDYES || SaveBook(false);
}

static bool MakeWindow();
static void Started(const std::wstring& say) {
    GuardSaved(KEPT_SHEET);
    ++g_bookId;
    g_clip.book = -1;
    g_sheet = g_wb.firstSheet;
    g_places.assign(g_wb.sheets.size(), Place());
    g_first.r = -1;
    g_r = g_c = g_er = g_ec = g_top = g_left = 0;
    Settle(g_r, g_c);
    g_editing = false;
    MakeWindow();
    UseLines(false, L"");
    ShowCursor2();
    ReadCursor(SheetWords());
    if (!g_autoTest) ShowWorkbook();
    SayAfter(say);
}
void NewWorkbook() {
    if (!MayLeave()) return;
    g_wb.New();
    Started(L"");
}
bool OpenWorkbook(const std::wstring& path, bool quiet) {
    Trace(L"open");
    if (!MayLeave()) return false;
    if (Extension(path) == L".xlsb") { Ask(L"Could not open " + path + L".\nIt is an Excel binary workbook (.xlsb). In Excel, save it as an Excel Workbook (.xlsx), and open that here.", MB_ICONERROR); return false; }
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    Workbook w;
    std::wstring err;
    bool ok = IsCsv(path) ? w.LoadCsv(path, err) : w.Load(path, err);
    SetCursor(old);
    std::wstring warn = ok ? err : L"";
    if (!ok && err == kCancelled) return false;
    if (!ok) { Ask(L"Could not open " + path + L".\n" + err, MB_ICONERROR); return false; }
    g_wb = std::move(w);
    g_fileTime = FileTimeOf(path);
    AddRecent(path);
    RefreshRecentMenu();
    std::wstring say, n = g_wb.NotShown();
    if (!n.empty()) say = n + (n.compare(0, 2, L"1 ") == 0 && n.find(L" and ") == std::wstring::npos ? L" is not shown here, but stays in the file." : L" are not shown here, but stay in the file.");
    int charts = 0;
    for (auto& s : g_wb.sheets) charts += s.grid && !s.hidden ? s.charts : 0;
    if (charts) say += (say.empty() ? L"" : L" ") + Count(charts, L"chart", L"charts") + L". Alt+Shift+C reads the charts of a sheet.";
    if (g_wb.isSigned) say += (say.empty() ? L"" : L" ") + std::wstring(L"The workbook has a digital signature. Saving a change removes it.");
    if (int k = g_wb.StaleCount()) say += (say.empty() ? L"" : L" ") + Count(k, L"formula", L"formulas") + L" cannot be calculated here.";
    if (!warn.empty()) say = warn;
    std::wstring from = OriginWords(g_wb.origin, OFFICE_SHEET), lost = LostWords(g_wb.origin);
    if (!from.empty()) say += (say.empty() ? L"" : L" ") + from;
    Trace(L"loaded");
    Started(quiet ? L"" : say);
    Trace(L"started");
    if (!quiet && !lost.empty()) { Ask(lost, MB_ICONINFORMATION); SayAfter(say); }
    return true;
}

// The open workbook is a copy of unsaved work that belongs to this file.
void WorkbookWasKept(const std::wstring& path) {
    g_wb.path = path;
    g_wb.modified = true;
    g_fileTime = FileTimeOf(path);
    Refresh();
}

void AskWorkbook() {
    std::wstring p;
    if (AskBookPath(p, false)) OpenPath(p, false);
}

// ---------------------------------------------------------------- everyday helpers
static bool g_sayHeads;                   // the heading of a column or row, when the cursor comes to another one
static int g_headR = -1, g_headC = -1, g_headS = -1;
static std::wstring NewHeads() {
    int r = g_headR, c = g_headC, s = g_headS;
    g_headR = g_r; g_headC = g_c; g_headS = g_sheet;
    if (!g_sayHeads || !OneCell() || s != g_sheet || (r == g_r && c == g_c)) return L"";
    std::wstring t;
    if (c != g_c) t = Heading(g_r, g_c, true);
    if (r != g_r) { std::wstring h = Heading(g_r, g_c, false); if (!h.empty()) t += (t.empty() ? L"" : L", ") + h; }
    return t.empty() ? L"" : t + L": ";
}
static void ToggleHeads() {
    g_sayHeads = !g_sayHeads;
    PutSetting(L"SayHeadings", g_sayHeads);
    Say(g_sayHeads ? L"Headings are read when you come to another column or row." : L"Headings are not read any more.");
}

// The list the cursor is in: one row of headings and the rows under it.
static bool ListHere(Area& a, bool& head) {
    a = OneCell() ? g_wb.Region(g_sheet, g_r, g_c) : Used(SheetSelection());
    bool alone = a.c1 < a.c2;             // a title stands alone above the headings
    while (alone && a.r1 < a.r2 && a.r1 < g_r) {
        int n = 0;
        for (int c = a.c1; c <= a.c2; ++c) n += Filled(a.r1, c);
        if (n > 1) break;
        ++a.r1;
    }
    if (a.r1 >= a.r2) { Say(L"Go to a cell of a list first. Its first row has the headings."); return false; }
    head = true;
    bool any = false;
    for (int c = a.c1; c <= a.c2; ++c) { VType t = g_wb.Get(g_sheet, a.r1, c).t; any |= t == V_STR; head &= t == V_STR || t == V_EMPTY; }
    head &= any;
    return true;
}

// Read the whole sheet: "Row 5. Name: Ravi. Age: 12."
void SheetReadText() {
    if (!g_book) return;
    int rows, cols;
    g_wb.Extent(g_sheet, rows, cols);
    if (!rows) { Say(L"The sheet is empty."); return; }
    std::wstring t;
    std::vector<ReadPlace> at;
    std::map<int, std::wstring> heads;    // the headings that hold now, by column
    int last = -2, count = 0;
    size_t start = 0;
    bool cut = false;
    for (auto& r : g_wb.sheets[g_sheet].rows) {
        if (r.second.hidden) continue;
        std::vector<std::pair<int, std::wstring>> v;
        bool texts = true;
        for (auto& c : r.second.cells) {
            if (g_wb.ColHidden(g_sheet, c.first)) continue;
            std::wstring x = CellText(g_sheet, r.first, c.first);
            for (auto& k : x) if (k < 32) k = L' ';
            if (!x.empty()) { v.push_back({c.first, x}); texts &= g_wb.Get(g_sheet, r.first, c.first).t == V_STR; }
        }
        if (v.empty()) continue;
        if (r.first != last + 1) heads.clear();      // after an empty row another list begins
        last = r.first;
        if (r.first <= g_r) start = t.size();
        at.push_back({t.size(), r.first, v[0].first});
        bool isHead = heads.empty() && texts && v.size() > 1;
        t += L"Row " + std::to_wstring(r.first + 1) + (isHead ? L", headings. " : L". ");
        for (size_t i = 0; i < v.size(); ++i) {
            auto h = heads.find(v[i].first);
            t += (i ? L"; " : L"") + (h == heads.end() || isHead ? L"" : h->second + L": ") + v[i].second;
        }
        t += L"\r\n";
        if (isHead) for (auto& x : v) heads[x.first] = x.second;
        ++count;
        if (t.size() > 8000000) { cut = true; break; }
    }
    if (cut) t += L"The sheet is very large. The text ends here.\r\n";
    LeaveCells();
    int k = ReadWholeText(g_book, g_wb.sheets[g_sheet].name + L", " + Count(count, L"row", L"rows"), t, at, start);
    if (k >= 0) GoTo(at[k].a, at[k].a == g_r ? g_c : at[k].b);
}

void SheetSpelling() {
    if (!g_book) return;
    std::vector<std::pair<int, int>> v;
    for (auto& r : g_wb.sheets[g_sheet].rows) {
        if (r.second.hidden) continue;
        for (auto& c : r.second.cells) if (c.second.t == V_STR && !c.second.f) v.push_back({r.first, c.first});
    }
    std::rotate(v.begin(), std::lower_bound(v.begin(), v.end(), std::make_pair(g_r, g_c)), v.end());  // from the cursor on, then the ones before it
    LeaveCells();
    SpellDoc d;
    d.parts = [&] { return (int)v.size(); };
    d.get = [&](int i) { return SpellPart{g_wb.EditText(g_sheet, v[i].first, v[i].second), 0}; };
    d.show = [&](int i, size_t, size_t) { g_first.r = -1; g_r = g_er = v[i].first; g_c = g_ec = v[i].second; ShowCursor2(); };
    d.change = [&](int i, size_t a, size_t b, const std::wstring& with) {
        std::wstring t = g_wb.EditText(g_sheet, v[i].first, v[i].second), note;
        t.replace(a, b - a, with);
        g_first.r = -1; g_r = g_er = v[i].first; g_c = g_ec = v[i].second;
        return Change(L"spelling in " + Addr(v[i].first, v[i].second), false, [&] { return g_wb.Enter(g_sheet, v[i].first, v[i].second, t, note); });
    };
    std::wstring say = CheckSpelling(g_book, d);
    ReadCursor(say);
}

// ---- one row as a form
struct RowForm { Area a; bool head; int r, c; bool fresh = true; WNDPROC edit = nullptr; };  // fresh: typing replaces the value
static std::wstring FieldName(const RowForm& f, int c) {
    std::wstring t = f.head ? CellText(g_sheet, f.a.r1, c) : L"";
    return t.empty() ? L"Column " + ColName(c) : t;
}
static void FormShow(HWND h, RowForm& f, bool rowToo, const std::wstring& before = L"") {
    std::wstring v = g_wb.EditText(g_sheet, f.r, f.c), name = FieldName(f, f.c);
    const Cell* x = g_wb.At(g_sheet, f.r, f.c);
    SetDlgItemTextW(h, IDC_RF_LABEL, (name + L" (" + std::to_wstring(f.c - f.a.c1 + 1) + L" of " + std::to_wstring(f.a.c2 - f.a.c1 + 1) + L"):").c_str());
    SetWindowTextW(h, (f.r > f.a.r2 ? L"New Row " + std::to_wstring(f.r + 1) : L"Row " + std::to_wstring(f.r + 1)).c_str());
    std::wstring e;
    for (wchar_t c : v) e += c == L'\n' ? std::wstring(L"\r\n") : std::wstring(1, c);
    SetDlgItemTextW(h, IDC_RF_VALUE, e.c_str());
    SendDlgItemMessageW(h, IDC_RF_VALUE, EM_SETSEL, 0, 0);  // not selected: a screen reader would say so each time
    f.fresh = true;
    std::wstring s = before + (rowToo ? (f.r > f.a.r2 ? L"New row. " : L"Row " + std::to_wstring(f.r + 1) + L". ") : L"") + name + L": " + (v.empty() ? L"blank" : x && x->f ? CellText(g_sheet, f.r, f.c) + L", formula" : v);
    SendSpeech(s, true);
}
static bool FormKeep(HWND h, RowForm& f, std::wstring& note) {  // writes the field when it was changed
    std::wstring t, was = g_wb.EditText(g_sheet, f.r, f.c);
    HWND e = GetDlgItem(h, IDC_RF_VALUE);
    int n = GetWindowTextLengthW(e);
    std::wstring raw(n + 1, 0);
    GetWindowTextW(e, &raw[0], n + 1);
    raw.resize(n);
    for (wchar_t c : raw) if (c != L'\r') t += c;
    if (t == was) return true;
    g_wb.Begin(L"typing in " + Addr(f.r, f.c));
    g_wb.NoteWhere(g_sheet, {f.r, f.c, f.r, f.c});
    std::wstring no;
    if (f.r > f.a.r2 && f.a.r2 >= f.a.r1 + 1 && !g_wb.At(g_sheet, f.r, f.c))  // a new row looks like the one above it
        for (int c = f.a.c1; c <= f.a.c2 && no.empty(); ++c) if (const Cell* up = g_wb.At(g_sheet, f.a.r2, c)) { Cell x; x.style = up->style; if (up->f) x = *up; no = g_wb.Put(g_sheet, f.r, c, x, f.a.r2, c, true); }
    if (no.empty()) no = g_wb.Enter(g_sheet, f.r, f.c, t, note);
    if (!no.empty()) { g_wb.Cancel(); Msg(no, MB_ICONEXCLAMATION, h); return false; }
    g_wb.End();
    bool stop;
    std::wstring broken = g_wb.RuleBroken(g_sheet, f.r, f.c, stop, true);
    if (!broken.empty() && !KeepBroken(g_sheet, f.r, f.c, broken, h)) { g_wb.TakeBack(); return false; }
    if (!broken.empty() && g_wb.CheckAt(g_sheet, f.r, f.c)->note) note = broken;
    if (!note.empty()) note += L" ";
    if (f.r > f.a.r2) f.a.r2 = f.r;
    return true;
}
static void FormMove(HWND h, RowForm& f, int dr, int dc) {
    std::wstring note;
    int last = f.a.r2;
    if (!FormKeep(h, f, note)) return;
    bool row = dr != 0;
    if (dc) {
        f.c += dc;
        if (f.c > f.a.c2) { f.c = f.a.c1; dr = 1; row = true; }
        if (f.c < f.a.c1) { if (f.r <= f.a.r1 + f.head) f.c = f.a.c1; else { f.c = f.a.c2; dr = -1; row = true; } }
    }
    int to = f.r;
    if (dr) do to += dr; while (to > f.a.r1 && to <= f.a.r2 && g_wb.RowHidden(g_sheet, to));
    if (to < f.a.r1 + f.head) { FormShow(h, f, false, note + L"First row. "); return; }
    if (to > f.a.r2 + 1 || to >= kMaxRow) { FormShow(h, f, false, note + L"This row is new and still empty. "); return; }
    (void)last;
    f.r = to;
    if (dr && !dc) f.c = f.a.c1;
    FormShow(h, f, row, note);
}
static LRESULT CALLBACK FormEdit(HWND e, UINT m, WPARAM w, LPARAM l) {
    HWND h = GetParent(e);
    RowForm& f = *(RowForm*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_KEYDOWN) switch (w) {
        case VK_DOWN: FormMove(h, f, 0, 1); return 0;
        case VK_UP: FormMove(h, f, 0, -1); return 0;
        case VK_NEXT: FormMove(h, f, 1, 0); return 0;
        case VK_PRIOR: FormMove(h, f, -1, 0); return 0;
        case VK_DELETE: if (f.fresh && GetWindowTextLengthW(e)) { SetWindowTextW(e, L""); SendSpeech(L"blank", true); f.fresh = false; return 0; } break;
        case VK_LEFT: case VK_RIGHT: case VK_HOME: case VK_END: case VK_BACK: f.fresh = false; break;
        case VK_F2: f.fresh = false; SendMessageW(e, EM_SETSEL, 32767, 32767); SendSpeech(L"Change", true); return 0;
    }
    if (f.fresh && ((m == WM_CHAR && w >= 32 && w != 127) || m == WM_PASTE)) { SetWindowTextW(e, L""); f.fresh = false; }
    if (m == WM_LBUTTONDOWN) f.fresh = false;
    return CallWindowProcW(f.edit, e, m, w, l);
}
static INT_PTR CALLBACK FormProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    RowForm* f = (RowForm*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_INITDIALOG) {
        f = (RowForm*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        f->edit = (WNDPROC)SetWindowLongPtrW(GetDlgItem(h, IDC_RF_VALUE), GWLP_WNDPROC, (LONG_PTR)FormEdit);
        SendDlgItemMessageW(h, IDC_RF_VALUE, EM_SETLIMITTEXT, 32767, 0);
        FormShow(h, *f, true);
        std::wstring v;
        while (TestInput(v)) {           // self-test: texts are typed, words with < are keys
            if (v == L"<next>") FormMove(h, *f, 0, 1); else if (v == L"<row>") FormMove(h, *f, 1, 0); else if (v == L"<up>") FormMove(h, *f, -1, 0); else if (v == L"<end>") { PostMessageW(h, WM_COMMAND, IDCANCEL, 0); PostMessageW(h, WM_COMMAND, IDCANCEL, 0); return TRUE; }
            else SetDlgItemTextW(h, IDC_RF_VALUE, v.c_str());
        }
        AutoCancel(h);
        return TRUE;
    }
    if (m == WM_COMMAND) switch (LOWORD(w)) {
        case IDOK: FormMove(h, *f, 0, 1); SetFocus(GetDlgItem(h, IDC_RF_VALUE)); return TRUE;
        case IDC_RF_NEXT: FormMove(h, *f, 1, 0); SetFocus(GetDlgItem(h, IDC_RF_VALUE)); return TRUE;
        case IDC_RF_PREV: FormMove(h, *f, -1, 0); SetFocus(GetDlgItem(h, IDC_RF_VALUE)); return TRUE;
        case IDC_RF_NEW: { std::wstring note; if (FormKeep(h, *f, note)) { f->r = f->a.r2 + 1; f->c = f->a.c1; FormShow(h, *f, true, note); SetFocus(GetDlgItem(h, IDC_RF_VALUE)); } return TRUE; }
        case IDCANCEL: { std::wstring note; if (FormKeep(h, *f, note)) EndDialog(h, IDCANCEL); else FormShow(h, *f, false, L"The old value is back. "); return TRUE; }
    }
    return FALSE;
}
static void OpenRowForm() {
    RowForm f;
    if (!ListHere(f.a, f.head)) return;
    if (f.a.c2 - f.a.c1 > 499) { Say(L"The list has too many columns for a form."); return; }
    f.r = std::max(f.a.r1 + (f.head ? 1 : 0), std::min(g_r, f.a.r2));
    f.c = OneCell() ? std::max(f.a.c1, std::min(g_c, f.a.c2)) : f.a.c1;
    Dialog(IDD_ROWFORM, FormProc, (LPARAM)&f);
    GoTo(std::min(f.r, std::max(f.a.r2, f.a.r1)), f.c);
}

// ---- totals for each group, on a sheet of their own, as formulas
static void GroupTotals() {
    Area a;
    bool head;
    if (!ListHere(a, head)) return;
    if (!head) { Refuse(L"The first row of the list has no headings. Write a heading above each column first."); return; }
    std::vector<std::wstring> names = ColumnNames(a, true);
    LeaveCells();
    int by = Pick(L"Totals for Each Group", L"&Make a group for each different text in:", names, std::max(0, std::min(a.c2, g_c) - a.c1));
    if (by < 0) return;
    int bc = a.c1 + by;
    std::vector<int> nums;
    for (int c = a.c1; c <= a.c2; ++c) {
        if (c == bc) continue;
        int n = 0, t = 0;
        g_wb.Each(Ref{g_sheet, a.r1 + 1, c, a.r2, c}, [&](int r, int, const CV& v) { if (v.t == V_NUM && !IsDateFormat(g_wb.FormatCode(g_wb.StyleAt(g_sheet, r, c)))) ++n; else if (v.t != V_EMPTY) ++t; });
        if (n && n > t) nums.push_back(c);
    }
    std::vector<std::wstring> groups;
    std::map<std::wstring, int> seen;
    bool blank = false;
    std::wstring sample;
    std::map<std::wstring, int> from;
    int lastRow = a.r2;
    if (std::wstring t = Low(CellText(g_sheet, a.r2, a.c1)); t.compare(0, 5, L"total") == 0 || t.compare(0, 11, L"grand total") == 0 || t.compare(0, 6, L"ಒಟ್ಟು") == 0) --lastRow;  // the list's own total
    for (int r = a.r1 + 1; r <= lastRow; ++r) {
        std::wstring t = CellText(g_sheet, r, bc);
        if (t.empty()) { blank = true; continue; }
        if (seen.emplace(Low(t), r).second) { groups.push_back(t); from[t] = r; if (sample.size() < 4000) sample += t + L" "; }
    }
    if (groups.empty()) { Say(L"That column is empty."); return; }
    if (groups.size() > 20000) { Refuse(L"There are more than 20000 different texts in that column. Choose another column."); return; }
    std::wstring loc = SortLocale(sample), src = QuoteSheet(g_wb.sheets[g_sheet].name) + L"!";
    std::sort(groups.begin(), groups.end(), [&](const std::wstring& x, const std::wstring& y) {
        CV p = g_wb.Get(g_sheet, from[x], bc), q = g_wb.Get(g_sheet, from[y], bc);
        if (p.t == V_NUM && q.t == V_NUM) return p.n < q.n;
        if ((p.t == V_NUM) != (q.t == V_NUM)) return p.t == V_NUM;
        return CompareWords(x, y, loc) < 0;
    });
    auto range = [&](int c) { return src + L"$" + ColName(c) + L"$" + std::to_wstring(a.r1 + 2) + L":$" + ColName(c) + L"$" + std::to_wstring(lastRow + 1); };
    std::wstring name, base = L"Totals by " + CellText(g_sheet, a.r1, bc);
    for (auto& c : base) if (wcschr(L"[]:*?/\\'", c) || c < 32) c = L' ';
    base = base.substr(0, 26);
    while (!base.empty() && base.back() == L' ') base.pop_back();
    name = base;
    for (int i = 2; g_wb.SheetIndex(name) >= 0; ++i) name = base + L" " + std::to_wstring(i);
    int old = g_sheet, made = 0;
    if (!Change(L"totals for each group", true, [&]() -> std::wstring {
            std::wstring no = g_wb.AddSheet(name), note;
            if (!no.empty()) return no;
            int s = made = (int)g_wb.sheets.size() - 1, row = 0;
            auto put = [&](int c, const std::wstring& t) { if (no.empty()) no = g_wb.Enter(s, row, c, t, note); };
            auto cell = [&](int c, const Cell* x) { if (no.empty() && x) { Cell y = *x; y.f = nullptr; no = g_wb.Put(s, row, c, y, 0, 0, false); } };
            cell(0, g_wb.At(old, a.r1, bc));
            put(1, L"Rows");
            for (size_t i = 0; i < nums.size(); ++i) cell(2 + (int)i, g_wb.At(old, a.r1, nums[i]));
            auto line = [&](const std::wstring& what) {
                put(1, what == L"\"\"" ? L"=COUNTBLANK(" + range(bc) + L")" : L"=COUNTIF(" + range(bc) + L"," + what + L")");
                for (size_t i = 0; i < nums.size(); ++i) put(2 + (int)i, L"=SUMIF(" + range(bc) + L"," + what + L"," + range(nums[i]) + L")");
            };
            for (auto& g : groups) {
                ++row;
                const Cell* x = g_wb.At(old, from[g], bc);
                cell(0, x);
                std::wstring what = L"$A" + std::to_wstring(row + 1);
                if (x && x->t == V_STR && g.find_first_of(L"*?~<>=") != std::wstring::npos) {  // signs that have a meaning of their own there
                    std::wstring e;
                    for (wchar_t c : g_wb.Text(x->str)) { if (c == L'*' || c == L'?' || c == L'~') e += L'~'; e += c; if (c == L'"') e += L'"'; }
                    what = L"\"=" + e + L"\"";
                }
                line(what);
                if (!no.empty()) return no;
            }
            if (blank) { ++row; put(0, L"(blank)"); line(L"\"\""); }
            int last = row++;
            put(0, L"Total");
            for (int c = 1; c < 2 + (int)nums.size(); ++c) put(c, L"=SUM(" + ColName(c) + L"2:" + ColName(c) + std::to_wstring(last + 1) + L")");
            for (size_t i = 0; i < nums.size() && no.empty(); ++i) {
                std::wstring f = g_wb.FormatCode(g_wb.StyleAt(old, a.r1 + 1, nums[i]));
                if (f != L"General" && f != L"@") no = g_wb.SetStyle(s, {1, 2 + (int)i, row, 2 + (int)i}, ST_FORMAT, 0, f);
            }
            if (no.empty()) no = g_wb.SetStyle(s, {0, 0, 0, 1 + (int)nums.size()}, ST_BOLD, 1);
            if (no.empty()) no = g_wb.SetStyle(s, {row, 0, row, 1 + (int)nums.size()}, ST_BOLD, 1);
            if (no.empty()) no = g_wb.SetColWidth(s, 0, 1 + (int)nums.size(), 0);
            return no;
        })) return;
    SwitchSheet(made);
    GoTo(0, 0, L"New sheet " + name + L", " + Count((double)groups.size() + blank, L"group", L"groups") + L". The totals are formulas and follow the list");
}

// ---- rows that are there twice
static void DuplicateRows() {
    Area a;
    bool head;
    if (!ListHere(a, head)) return;
    std::vector<std::wstring> names = ColumnNames(a, head);
    names.insert(names.begin(), L"All columns");
    LeaveCells();
    int by = Pick(L"Remove Repeated Rows", L"&Rows are the same when they are the same in:", names, 0);
    if (by < 0) return;
    int first = a.r1 + (head ? 1 : 0);
    for (int r = first; r <= a.r2; ++r) if (g_wb.RowHidden(g_sheet, r)) { Refuse(L"Some rows are hidden. Show all rows first."); return; }
    for (auto& m : g_wb.sheets[g_sheet].merges) if (m.Meets(a)) { Refuse(L"There are merged cells here, " + RangeName(m.r1, m.c1, m.r2, m.c2) + L". Split them first."); return; }
    for (auto& k : g_wb.sheets[g_sheet].comments) if (k.first.first >= first && a.Has(k.first.first, k.first.second)) { Refuse(Addr(k.first.first, k.first.second) + L" has a comment, and Accessible Office cannot move comments with their rows."); return; }
    std::set<std::wstring> seen;
    std::vector<int> keep;
    std::vector<int> gone;
    for (int r = first; r <= a.r2; ++r) {
        std::wstring k;
        bool any = false;
        for (int c = by ? a.c1 + by - 1 : a.c1; c <= (by ? a.c1 + by - 1 : a.c2); ++c) { std::wstring t = CellText(g_sheet, r, c); any |= !t.empty(); k += t + L'\1'; }
        if (any && !seen.insert(Low(k)).second) gone.push_back(r); else keep.push_back(r);
    }
    if (gone.empty()) { Say(L"No row is there twice."); return; }
    std::wstring list;
    for (size_t i = 0; i < gone.size() && i < 8; ++i) list += (i ? L", " : L"") + std::to_wstring(gone[i] + 1);
    if (gone.size() > 8) list += L" and more";
    std::wstring v;
    int y = TestInput(v) ? (v == L"yes" ? IDYES : IDNO) : Ask(Count((double)gone.size(), L"row is", L"rows are") + L" there again: " + list + L".\nRemove " + (gone.size() == 1 ? L"it" : L"them") + L"? The first one of each stays. Ctrl+Z brings " + (gone.size() == 1 ? L"it" : L"them") + L" back.", MB_YESNO | MB_ICONQUESTION);
    if (y != IDYES) return;
    if (Change(L"removing repeated rows", true, [&]() -> std::wstring {
            std::wstring no = g_wb.MayChange(g_sheet, a);
            int to = first;
            for (int r : keep) {
                if (r != to) for (int c = a.c1; c <= a.c2 && no.empty(); ++c) {
                    const Cell* x = g_wb.At(g_sheet, r, c);
                    if (x || g_wb.At(g_sheet, to, c)) { Cell y = x ? *x : Cell(); no = g_wb.Put(g_sheet, to, c, y, r, c, true); }
                }
                if (!no.empty()) return no;
                ++to;
            }
            return g_wb.Clear(g_sheet, {to, a.c1, a.r2, a.c2});
        })) GoTo(std::min(g_r, first + (int)keep.size() - 1), g_c, Count((double)gone.size(), L"row", L"rows") + L" removed, " + Count((double)keep.size(), L"row stays", L"rows stay"));
}

// ---- one column into several
static void SplitColumn() {
    Area a = Used(SheetSelection());
    if (OneCell()) { Area g = g_wb.Region(g_sheet, g_r, g_c); a.r1 = g.r1; a.r2 = g.r2; }
    if (a.c1 != a.c2) { Refuse(L"Select cells of one column only."); return; }
    static const wchar_t* kAt[] = {L"Comma", L"Space", L"Semicolon", L"Dash", L"Slash", L"Colon", L"Vertical line"};
    static const wchar_t kSign[] = L", ;-/:|";
    std::vector<std::wstring> items;
    std::vector<wchar_t> sign;
    int best = 0;
    size_t most = 0;
    for (int i = 0; i < 7; ++i) {
        size_t rows = 0, all = 0;
        std::wstring show;
        for (int r = a.r1; r <= a.r2; ++r) if (IsText(r, a.c1)) { ++all; std::wstring t = CellText(g_sheet, r, a.c1); if (t.find(kSign[i]) != std::wstring::npos) { if (!rows++) show = t; } }
        if (!rows) continue;
        if (rows > most) { most = rows; best = (int)items.size(); }
        items.push_back(std::wstring(kAt[i]) + L", in " + Count((double)rows, L"cell", L"cells") + L", for example " + show.substr(0, 60));
        sign.push_back(kSign[i]);
    }
    if (items.empty()) { Say(L"These cells have no comma, space or other sign to split at."); return; }
    LeaveCells();
    int k = Pick(L"Split One Column into Several", L"Split the cells of column " + ColName(a.c1) + L" &at each:", items, best);
    if (k < 0) return;
    auto parts = [&](const std::wstring& t) {
        std::vector<std::wstring> v;
        std::wstring cur;
        bool quote = false;
        for (wchar_t c : t) { if (c == L'"' && (cur.empty() || quote)) { quote = !quote; continue; } if (c == sign[k] && !quote) { v.push_back(cur); cur.clear(); } else cur += c; }
        v.push_back(cur);
        for (auto& p : v) { while (!p.empty() && p[0] == L' ') p.erase(0, 1); while (!p.empty() && p.back() == L' ') p.pop_back(); }
        if (sign[k] == L' ') v.erase(std::remove(v.begin(), v.end(), L""), v.end());
        return v;
    };
    size_t wide = 1;
    for (int r = a.r1; r <= a.r2; ++r) if (const Cell* x = g_wb.At(g_sheet, r, a.c1); x && x->t == V_STR && !x->f && x->str >= 0) wide = std::max(wide, parts(g_wb.Text(x->str)).size());
    if (wide < 2) { Say(L"Nothing to split."); return; }
    if (wide > 200) { Refuse(L"That would make more than 200 columns."); return; }
    int more = 0;                         // columns to be put in, so that nothing is written over
    for (int c = a.c1 + 1; c < a.c1 + (int)wide; ++c) { bool f = false; g_wb.Each(Ref{g_sheet, a.r1, c, a.r2, c}, [&](int, int, const CV&) { f = true; }); if (f) { more = a.c1 + (int)wide - c; break; } }
    if (Change(L"splitting a column", true, [&]() -> std::wstring {
            std::wstring no, note;
            if (more) no = g_wb.InsertDelete(g_sheet, false, a.c1 + (int)wide - more, more);
            for (int r = a.r1; r <= a.r2 && no.empty(); ++r) {
                if (!IsText(r, a.c1) || g_wb.At(g_sheet, r, a.c1)->f) continue;
                auto v = parts(g_wb.Text(g_wb.At(g_sheet, r, a.c1)->str));
                if (v.size() < 2) continue;
                for (size_t i = 0; i < v.size() && no.empty(); ++i) {
                    bool zero = v[i].size() > 1 && v[i][0] == L'0' && iswdigit(v[i][1]);  // 08012 stays as it is
                    no = g_wb.Enter(g_sheet, r, a.c1 + (int)i, (zero || (!v[i].empty() && v[i][0] == L'=') ? L"'" : L"") + v[i], note);
                }
            }
            return no;
        })) GoTo(a.r1, a.c1, L"Split into " + Count((double)wide, L"column", L"columns") + (more ? L". " + Count(more, L"new column was", L"new columns were") + L" put in" : L""));
}

// ---- what is wrong in the workbook
static void Problems() {
    struct P { int s, r, c; std::wstring t; };
    std::vector<P> v;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    for (int s = 0; s < (int)g_wb.sheets.size() && v.size() < 500; ++s) {
        auto& sh = g_wb.sheets[s];
        if (!sh.grid) continue;
        if (sh.hidden) { v.push_back({-1, 0, 0, L"The sheet " + sh.name + L" is hidden"}); continue; }
        int hr = 0;
        for (auto& r : sh.rows) hr += r.second.hidden;
        std::wstring on = g_wb.sheets.size() > 1 ? L", sheet " + sh.name : L"";
        if (hr) v.push_back({s, 0, 0, Count(hr, L"row is", L"rows are") + L" hidden" + on});
        std::map<int, std::pair<int, int>> kinds;  // column: numbers, texts
        for (auto& r : sh.rows) for (auto& c : r.second.cells) { if (c.second.t == V_NUM) ++kinds[c.first].first; else if (c.second.t == V_STR) ++kinds[c.first].second; }
        for (auto& r : sh.rows) {
            for (auto& c : r.second.cells) {
                if (v.size() >= 500) break;
                const Cell& x = c.second;
                std::wstring at = Addr(r.first, c.first) + on + L": ";
                if (x.t == V_ERR) { std::wstring e = g_wb.Shown(s, r.first, c.first); v.push_back({s, r.first, c.first, at + e + (e == L"#DIV/0!" ? L", a division by zero or by an empty cell" : e == L"#N/A" ? L", what was looked for was not found" : e == L"#NAME?" ? L", a name in the formula is not known" : e == L"#REF!" ? L", the formula uses a cell that was deleted" : e == L"#VALUE!" ? L", the formula has a text where it needs a number" : L"")}); }
                else if (x.f && !g_wb.CannotAt(s, r.first, c.first).empty()) v.push_back({s, r.first, c.first, at + L"this formula cannot be calculated here"});
                else if (x.f && x.stale) v.push_back({s, r.first, c.first, at + L"this formula depends on itself"});
                else if (x.t == V_STR && !x.f) {
                    std::wstring t = g_wb.Text(x.str);
                    double n;
                    if (!t.empty() && t.find_first_of(L"0123456789") != std::wstring::npos && !(t[0] == L'0' && t.size() > 1 && iswdigit(t[1])) && t.size() < 15 && ParseNumber(t, n) && kinds[c.first].first > kinds[c.first].second)
                        v.push_back({s, r.first, c.first, at + t + L" is a text, not a number, so sums leave it out"});
                }
                bool stop;
                if (sh.checks.size()) { std::wstring b = g_wb.RuleBroken(s, r.first, c.first, stop); if (!b.empty()) v.push_back({s, r.first, c.first, at + CellText(s, r.first, c.first) + L" is against the rule of this cell"}); }
            }
        }
    }
    SetCursor(old);
    if (v.empty()) { Say(L"Nothing found. No formula has an error, and no number is written as a text."); return; }
    std::vector<std::wstring> n;
    for (auto& p : v) n.push_back(p.t);
    LeaveCells();
    int k = Pick(L"Check the Workbook: " + (v.size() >= 500 ? L"the first 500 things" : Count((double)v.size(), L"thing", L"things")) + L" to look at", L"&Enter goes there:", n, 0);
    if (k < 0 || v[k].s < 0) return;
    if (v[k].s != g_sheet) SwitchSheet(v[k].s);
    GoTo(v[k].r, v[k].c);
}

// "C25", "Sheet2!A1:B4" or a name
static bool GoToPlace(const std::wstring& v) {
    auto k = Compile(v, g_sheet, g_wb);
    if (!k->root || k->refs.size() != 1 || !k->cannot.empty() || !g_wb.sheets[k->refs[0].sheet].grid) return false;
    Ref a = k->refs[0];
    std::wstring before;
    if (a.sheet != g_sheet) { SwitchSheet(a.sheet); before = SheetWords(); }
    GoTo(a.r1, a.c1, before);
    if (!a.One()) { g_er = a.r2; g_ec = a.c2; ShowCursor2(); ReadCursor(before); }
    return true;
}
static void OpenCellLink() {
    std::wstring to = g_wb.LinkAt(g_sheet, g_r, g_c);
    if (to.empty()) { Say(L"No link in this cell."); return; }
    if (to[0] == L'#') to.erase(0, 1);
    if (to.find(L':') == std::wstring::npos || to.find(L'!') != std::wstring::npos) if (GoToPlace(to)) return;  // a place in this workbook
    std::wstring no = OpenAddress(g_book, to);
    if (!no.empty()) Say(no);
}

// ---------------------------------------------------------------- commands
void SheetCommand(int id) {
    if (!g_book) return;
    Work work;
    if (g_editing && id != IDX_KEYS && id != IDX_ABOUT && id != IDX_FUNCTION && !FinishEdit()) return;
    if (QuickCommand(QW_SHEET, g_book, id)) { if (g_book && !g_editing) Title(); return; }
    switch (id) {
    case IDX_HEADS: ToggleHeads(); break;
    case IDX_ROWFORM: OpenRowForm(); break;
    case IDX_GROUPS: GroupTotals(); break;
    case IDX_REPEATED: DuplicateRows(); break;
    case IDX_SPLITCOL: SplitColumn(); break;
    case IDX_PROBLEMS: Problems(); break;
    case IDX_NEW: NewWorkbook(); return;
    case IDX_OPEN: AskWorkbook(); return;
    case IDX_SAVE: SaveBook(false); break;
    case IDX_SAVEAS: SaveBook(true); break;
    case IDX_PDF: if (FinishEdit()) Say(SaveWorkbookAsPdf()); break;
    case IDX_CLOSE: PostMessageW(g_book, WM_CLOSE, 0, 0); break;
    case IDX_INFO: Information(); break;
    case IDX_PRINT: PrintSheet(); break;
    case IDX_COMMENT: Comment(); break;
    case IDX_DELCOMMENT: DeleteComment(); break;
    case IDX_COMMENTS: CommentList(); break;
    case IDX_CHART: NewChart(); break;
    case IDX_CHARTS: ChartList(); break;
    case IDX_UNDO: UndoRedo(true); break;
    case IDX_REDO: UndoRedo(false); break;
    case IDX_CUT: Copy(true); break;
    case IDX_COPY: Copy(false); break;
    case IDX_PASTE: Paste(false); break;
    case IDX_PASTEVALUES: Paste(true); break;
    case IDX_CLEAR: ClearCells(); break;
    case IDX_FILLDOWN: FillFrom(true); break;
    case IDX_FILLRIGHT: FillFrom(false); break;
    case IDX_SELALL: {
        int rows, cols;
        g_wb.Extent(g_sheet, rows, cols);
        if (!rows) { Say(L"The sheet is empty."); break; }
        if (g_r >= rows || g_c >= cols) g_r = g_c = 0;  // else the cursor stays where it is, as in Excel
        SelectFrom(0, 0, rows - 1, cols - 1);
        ShowCursor2();
        ReadCursor();
        break;
    }
    case IDX_SELCOL: { Area a = SheetSelection(); SelectFrom(0, a.c1, kMaxRow - 1, a.c2); ShowCursor2(); ReadCursor(); break; }
    case IDX_SELROW: { Area a = SheetSelection(); SelectFrom(a.r1, 0, a.r2, kMaxCol - 1); ShowCursor2(); ReadCursor(); break; }
    case IDX_FIND: FindDialog(false); break;
    case IDX_FINDNEXT: FindCell(false); break;
    case IDX_FINDPREV: FindCell(true); break;
    case IDX_REPLACE: FindDialog(true); break;
    case IDX_GOTO: {
        std::wstring v;
        if (!AskText(L"Go to Cell", L"&Cell, for example C25 or Sheet2!A1:", v)) break;
        while (!v.empty() && iswspace(v.back())) v.pop_back();
        while (!v.empty() && iswspace(v[0])) v.erase(0, 1);
        if (v.empty()) break;
        if (!GoToPlace(v)) Say(L"There is no cell or name " + v + L".");
        break;
    }
    case IDX_EDITCELL: StartEdit(g_wb.EditText(g_sheet, g_r, g_c), false); return;
    case IDX_INSERT: InsertDeleteAsk(true); break;
    case IDX_DELETE: InsertDeleteAsk(false); break;
    case IDX_ROWABOVE: InsertDelete(true, true); break;
    case IDX_COLLEFT: InsertDelete(false, true); break;
    case IDX_DELROWS: InsertDelete(true, false); break;
    case IDX_DELCOLS: InsertDelete(false, false); break;
    case IDX_SUM: AutoSum(); return;
    case IDX_TODAY: Today(); break;
    case IDX_FUNCTION: ChooseFormula(); return;
    case IDX_SORT: SortRows(); break;
    case IDX_FILTER: FilterRows(); break;
    case IDX_SHOWALL: ShowAll(); break;
    case IDX_BOLD: FormatCells(ST_BOLD, L"Bold"); break;
    case IDX_ITALIC: FormatCells(ST_ITALIC, L"Italic"); break;
    case IDX_UNDERLINE: FormatCells(ST_UNDERLINE, L"Underlined"); break;
    case IDX_NUMFMT: NumberFormat(); break;
    case IDX_LEFT: AlignCells(1, L"Aligned left"); break;
    case IDX_CENTER: AlignCells(2, L"Centered"); break;
    case IDX_RIGHT: AlignCells(3, L"Aligned right"); break;
    case IDX_WRAP: WrapCells(); break;
    case IDX_FONTSIZE: FontSize(); break;
    case IDX_TEXTCOLOR: CellColor(false); break;
    case IDX_CELLCOLOR: CellColor(true); break;
    case IDX_BORDERALL: Borders(1); break;
    case IDX_BORDERBOX: Borders(2); break;
    case IDX_BORDERNONE: Borders(0); break;
    case IDX_HIDEROWS: HideRowsCols(true); break;
    case IDX_HIDECOLS: HideRowsCols(false); break;
    case IDX_UNHIDE: ShowHidden(); break;
    case IDX_SERIES: FillSeries(); break;
    case IDX_LINK: CellLink(); break;
    case IDX_CHOICELIST: DataRule(); break;
    case IDX_COPYSHEET: CopySheet(); break;
    case IDX_MOVESHEET: MoveSheet(); break;
    case IDX_HIDESHEET: HideSheet(); break;
    case IDX_SHOWSHEET: ShowSheet(); break;
    case IDX_MERGE: MergeCells(); break;
    case IDX_UNMERGE: SplitCells(); break;
    case IDX_COLWIDTH: {
        Area a = SheetSelection();
        std::wstring v = GeneralNumber(std::round(g_wb.ColWidth(g_sheet, g_c) * 100) / 100);
        if (!AskText(L"Column Width", L"&Width in characters (0 to 255):", v)) break;
        double w;
        if (!ParseNumber(v, w) || w <= 0 || w > 255) { Refuse(L"The width is a number from 1 to 255."); break; }
        if (Change(L"column width", true, [&] { return g_wb.SetColWidth(g_sheet, a.c1, a.c2, w); })) Say(L"Width " + GeneralNumber(w));
        break;
    }
    case IDX_COLFIT: {
        Area a = Used(SheetSelection());
        if (Change(L"fitting columns", true, [&] { return g_wb.SetColWidth(g_sheet, a.c1, a.c2, 0); })) Say(a.c1 == a.c2 ? L"Column " + ColName(a.c1) + L" fits its text" : L"Columns " + ColName(a.c1) + L" to " + ColName(a.c2) + L" fit their text");
        break;
    }
    case IDX_NEXTSHEET: NextSheet(1); break;
    case IDX_PREVSHEET: NextSheet(-1); break;
    case IDX_SHEETS: SheetList(); break;
    case IDX_NEWSHEET: NewSheet(); break;
    case IDX_RENAMESHEET: RenameSheet(); break;
    case IDX_DELSHEET: DeleteSheet(); break;
    case IDX_WHERE: Say(Where()); break;
    case IDX_DETAILS: Details(); break;
    case IDX_CHOICES: ChooseValue(); break;
    case IDX_OPENLINK: OpenCellLink(); break;
    case IDX_KEYS: Show(L"Keyboard Shortcuts for Excel Workbooks", kSheetKeys); break;
    case IDX_ABOUT: LeaveCells(); ShowAbout(g_book); break;
    }
    if (g_book && !g_editing) Title();
}

// ---------------------------------------------------------------- the cells on the screen
static void Paint(HWND h) {
    PAINTSTRUCT ps;
    HDC dc0 = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    HDC dc = CreateCompatibleDC(dc0);
    HBITMAP bm = CreateCompatibleBitmap(dc0, std::max(1L, rc.right), std::max(1L, rc.bottom)), ob = (HBITMAP)SelectObject(dc, bm);
    bool hc = IsHighContrast();
    FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
    COLORREF grid = hc ? GetSysColor(COLOR_WINDOWTEXT) : RGB(217, 217, 217), head = hc ? GetSysColor(COLOR_WINDOW) : RGB(234, 238, 245);
    HPEN pen = CreatePen(PS_SOLID, 1, grid), op = (HPEN)SelectObject(dc, pen);
    HBRUSH hb = CreateSolidBrush(head), sel = CreateSolidBrush(hc ? GetSysColor(COLOR_HIGHLIGHT) : RGB(218, 232, 252));
    HFONT fonts[8] = {};
    auto font = [&](bool b, bool i, bool u) {
        HFONT& f = fonts[b + 2 * i + 4 * u];
        if (!f) f = CreateFontW(-Scale(15), 0, 0, 0, b ? FW_BOLD : FW_NORMAL, i, u, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Nirmala UI");
        return f;
    };
    HFONT of = (HFONT)SelectObject(dc, font(false, false, false));
    SetBkMode(dc, TRANSPARENT);
    Area a = SheetSelection();
    int hw = HeadW(), hh = HeadH();
    // cells
    int y = hh;
    for (int r = g_top; y < rc.bottom && r < kMaxRow; ++r) {
        int hpx = RowPx(r);
        if (!hpx) continue;
        int x = hw;
        for (int c = g_left; x < rc.right && c < kMaxCol; ++c) {
            int w = ColPx(c);
            if (!w) continue;
            RECT q{x, y, x + w, y + hpx};
            const Area* m = g_wb.MergeAt(g_sheet, r, c);
            bool first = !m || (m->r1 == r && m->c1 == c), part = m && !first;
            if (m && first) { for (int i = c + 1; i <= m->c2 && q.right < rc.right; ++i) q.right += ColPx(i); for (int i = r + 1; i <= m->r2 && q.bottom < rc.bottom; ++i) q.bottom += RowPx(i); }
            if (part && !((r == g_top && m->r1 < r) || (c == g_left && m->c1 < c))) { x += w; continue; }
            bool in = a.Has(r, c), cur = r == g_r && c == g_c;
            if (!RectVisible(dc0, &q)) { x += w; continue; }
            RECT inner{q.left + 1, q.top + 1, q.right, q.bottom};
            FillRect(dc, &inner, in && !cur ? sel : GetSysColorBrush(COLOR_WINDOW));
            MoveToEx(dc, q.right, q.top, nullptr);
            LineTo(dc, q.right, q.bottom);
            LineTo(dc, q.left, q.bottom);
            int st = g_wb.StyleAt(g_sheet, r, c);
            std::wstring t = part ? L"" : g_wb.Shown(g_sheet, r, c);
            if (!t.empty()) {
                const FontInfo& f = g_wb.Font(st);
                SelectObject(dc, font(f.b, f.i, f.u));
                SetTextColor(dc, GetSysColor(in && !cur && hc ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
                int al = g_wb.Xf(st).align;
                VType vt = g_wb.Get(g_sheet, r, c).t;
                UINT fmt = al == 2 || (!al && (vt == V_BOOL || vt == V_ERR)) ? DT_CENTER : al == 3 || (!al && vt == V_NUM) ? DT_RIGHT : DT_LEFT;
                RECT tr{q.left + Scale(4), q.top + 1, q.right - Scale(4), q.bottom - 1};
                DrawTextW(dc, t.c_str(), (int)std::min<size_t>(t.size(), 400), &tr, fmt | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
            }
            x += w;
        }
        y += hpx;
    }
    // headings
    SelectObject(dc, font(false, false, false));
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    RECT corner{0, 0, hw, hh};
    FillRect(dc, &corner, hb);
    int x = hw;
    for (int c = g_left; x < rc.right && c < kMaxCol; ++c) {
        int w = ColPx(c);
        if (!w) continue;
        RECT q{x, 0, x + w, hh};
        FillRect(dc, &q, c >= a.c1 && c <= a.c2 && !hc ? sel : hb);
        MoveToEx(dc, q.right, 0, nullptr);
        LineTo(dc, q.right, hh);
        LineTo(dc, q.left, hh);
        DrawTextW(dc, ColName(c).c_str(), -1, &q, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        x += w;
    }
    y = hh;
    for (int r = g_top; y < rc.bottom && r < kMaxRow; ++r) {
        int hpx = RowPx(r);
        if (!hpx) continue;
        RECT q{0, y, hw, y + hpx};
        FillRect(dc, &q, r >= a.r1 && r <= a.r2 && !hc ? sel : hb);
        MoveToEx(dc, 0, q.bottom, nullptr);
        LineTo(dc, hw, q.bottom);
        LineTo(dc, hw, q.top);
        DrawTextW(dc, std::to_wstring(r + 1).c_str(), -1, &q, DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        y += hpx;
    }
    RECT cur;
    if (CellRect(g_r, g_c, cur)) {
        HBRUSH edge = CreateSolidBrush(hc ? GetSysColor(COLOR_HIGHLIGHT) : RGB(16, 110, 70));
        for (int i = 0; i < Scale(2); ++i) { FrameRect(dc, &cur, edge); InflateRect(&cur, -1, -1); }
        DeleteObject(edge);
    }
    BitBlt(dc0, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, of);
    SelectObject(dc, op);
    SelectObject(dc, ob);
    for (auto f : fonts) if (f) DeleteObject(f);
    DeleteObject(pen);
    DeleteObject(hb);
    DeleteObject(sel);
    DeleteObject(bm);
    DeleteDC(dc);
    EndPaint(h, &ps);
}

static bool CellFromPoint(int px, int py, int& r, int& c) {
    if (px < HeadW() || py < HeadH()) return false;
    int x = HeadW(), y = HeadH();
    for (c = g_left; c < kMaxCol - 1 && x + ColPx(c) <= px; ++c) x += ColPx(c);
    for (r = g_top; r < kMaxRow - 1 && y + RowPx(r) <= py; ++r) y += RowPx(r);
    return true;
}

static bool GridKey(WPARAM w) {
    bool shift = ShiftDown(), ctrl = CtrlDown();
    int r = shift ? g_er : g_r, c = shift ? g_ec : g_c;
    int to = Target(w, ctrl, r, c);
    if (to == 0) { Say(NoFurther(w, ctrl)); return true; }
    if (to == 1) { if (shift) Extend(r, c); else GoTo(r, c); return true; }
    switch (w) {
    case VK_TAB: case VK_RETURN: {
        if (ctrl) return true;
        if (NextInside(w == VK_RETURN, shift)) return true;
        int rr = g_r, cc = g_c, d = shift ? -1 : 1;
        if (w == VK_TAB) TabFrom(rr, cc); else if (!shift) cc = EnterColumn(rr, cc);
        if (Step(rr, cc, w == VK_RETURN ? d : 0, w == VK_TAB ? d : 0)) { if (w == VK_TAB) TabTo(cc); GoTo(rr, cc); } else Say(Edge(w == VK_RETURN ? d : 0, w == VK_TAB ? d : 0));
        return true;
    }
    case VK_BACK:
        if (ctrl || shift) { if (shift) GoTo(g_r, g_c); else { ShowCursor2(); Read(NewHeads() + CellWords(g_r, g_c)); } return true; }
        StartEdit(L"", true);
        return true;
    case VK_ESCAPE:
        if (!OneCell()) GoTo(g_r, g_c);
        return true;
    case VK_OEM_PERIOD:
        if (!ctrl) return false;
        NextCorner();
        return true;
    case VK_SPACE:
        if (!ctrl || !shift) return false;
        SelectFrom(0, 0, kMaxRow - 1, kMaxCol - 1);
        ShowCursor2();
        ReadCursor();
        return true;
    case '8': case VK_MULTIPLY: {  // Ctrl+*: the filled cells around this one
        if (!ctrl || (w == '8') != shift) return false;
        Area a = g_wb.Region(g_sheet, g_r, g_c);
        if (a.One() && !Filled(a.r1, a.c1)) { Say(L"There are no filled cells around this one."); return true; }
        if (!a.Has(g_r, g_c)) { g_r = a.r1; g_c = a.c1; }
        SelectFrom(a.r1, a.c1, a.r2, a.c2);
        ShowCursor2();
        ReadCursor();
        return true;
    }
    }
    return false;
}
// Alt+Page Down and Alt+Page Up: ten columns to the right and to the left
static void AcrossKey(bool right) {
    int r = ShiftDown() ? g_er : g_r, c = ShiftDown() ? g_ec : g_c;
    bool any = false;
    for (int i = 0; i < 10 && Step(r, c, 0, right ? 1 : -1); ++i) any = true;
    if (!any) Say(Edge(0, right ? 1 : -1)); else if (ShiftDown()) Extend(r, c); else GoTo(r, c);
}

// The Applications key or the right mouse button on the cells. at: where the mouse is, or nullptr.
void GridMenu(const POINT* at) {
    if (g_wb.sheets.empty()) return;
    if (g_editing) { Work work; if (!FinishEdit()) return; SetFocus(g_grid); }
    int r, c;
    if (at) {  // on what is selected it stays selected, anything else is chosen first
        Area s = SheetSelection();
        bool top = at->y < HeadH(), side = at->x < HeadW();
        POINT p{std::max<LONG>(at->x, HeadW()), std::max<LONG>(at->y, HeadH())};
        if (!CellFromPoint(p.x, p.y, r, c) || (!side && (c < s.c1 || c > s.c2)) || (!top && (r < s.r1 || r > s.r2)) || (top && s.r2 != kMaxRow - 1) || (side && s.c2 != kMaxCol - 1)) {
            SendMessageW(g_grid, WM_LBUTTONDOWN, 0, MAKELPARAM(at->x, at->y));
            SendMessageW(g_grid, WM_LBUTTONUP, 0, MAKELPARAM(at->x, at->y));
        }
    }
    Area a = SheetSelection();
    bool rows = a.c1 == 0 && a.c2 == kMaxCol - 1, cols = a.r1 == 0 && a.r2 == kMaxRow - 1, one = OneCell(), comment = !g_wb.CommentAt(g_sheet, g_r, g_c).empty();
    ContextMenu m;
    if (one && !g_wb.LinkAt(g_sheet, g_r, g_c).empty()) { m.Add({IDX_OPENLINK}); m.Line(); }
    m.Add({IDX_CUT, IDX_COPY});
    if (CountClipboardFormats() > 0) m.Add({IDX_PASTE, IDX_PASTEVALUES});
    m.Add({IDX_CLEAR});
    m.Line();
    if (one) {
        m.Add({IDX_EDITCELL});
        if (!g_wb.Choices(g_sheet, g_r, g_c).empty()) m.Add({IDX_CHOICES});
        m.Add({IDX_FUNCTION});
        m.Add(IDX_COMMENT, comment ? L"Edit the Co&mment...\tShift+F2" : L"Co&mment...\tShift+F2");
        if (comment) m.Add({IDX_DELCOMMENT});
        m.Add({IDX_LINK});
        m.Line();
    }
    if (rows && !cols) m.Add({IDX_ROWABOVE, IDX_DELROWS, IDX_HIDEROWS, IDX_UNHIDE});
    else if (cols && !rows) m.Add({IDX_COLLEFT, IDX_DELCOLS, IDX_COLWIDTH, IDX_COLFIT, IDX_HIDECOLS, IDX_UNHIDE});
    else if (!rows) m.Add({IDX_INSERT, IDX_DELETE});
    m.Line();
    m.Add({IDX_NUMFMT});
    m.Sub(L"Fo&rmat", {IDX_BOLD, IDX_ITALIC, IDX_UNDERLINE, IDX_FONTSIZE, IDX_TEXTCOLOR, IDX_CELLCOLOR, 0, IDX_BORDERALL, IDX_BORDERBOX, IDX_BORDERNONE, 0, IDX_LEFT, IDX_CENTER, IDX_RIGHT, IDX_WRAP, 0, IDX_COLWIDTH, IDX_COLFIT});
    if (!one) m.Add({IDX_MERGE});
    if (g_wb.MergeAt(g_sheet, g_r, g_c)) m.Add({IDX_UNMERGE});
    m.Line();
    m.Add({IDX_SERIES, IDX_SORT, IDX_FILTER, IDX_CHOICELIST});
    if (one) m.Add({IDX_ROWFORM}); else m.Add({IDX_SUM, IDX_CHART});
    m.Line();
    m.Sub(L"This S&heet", {IDX_SHEETS, IDX_NEXTSHEET, IDX_PREVSHEET, 0, IDX_NEWSHEET, IDX_RENAMESHEET, IDX_COPYSHEET, IDX_MOVESHEET, IDX_HIDESHEET, IDX_SHOWSHEET, IDX_DELSHEET, 0, IDX_COMMENTS, IDX_CHARTS});
    m.Add({IDX_DETAILS, IDX_WHERE, IDG_COMMANDS});
    POINT p{0, 0};
    if (at) { p = *at; ClientToScreen(g_grid, &p); }
    else { RECT o{0, 0, 0, 0}; PlaceOnScreen(o); if (o.right <= o.left) { p = {HeadW(), HeadH()}; ClientToScreen(g_grid, &p); } else p = {o.left + 8, o.bottom}; }
    m.Show(g_book, p);
}
// in the box where a cell is written
static void LineMenu(HWND box, const POINT* at) {
    if (!g_editing) { GridMenu(nullptr); return; }
    DWORD a = 0, b = 0;
    SendMessageW(box, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    ContextMenu m;
    if (SendMessageW(box, EM_CANUNDO, 0, 0)) m.Add(CX_UNDO, L"&Undo\tCtrl+Z");
    if (a != b) { m.Add(CX_CUT, L"Cu&t\tCtrl+X"); m.Add(CX_COPY, L"&Copy\tCtrl+C"); }
    if (IsClipboardFormatAvailable(CF_UNICODETEXT)) m.Add(CX_PASTE, L"&Paste\tCtrl+V");
    if (GetWindowTextLengthW(box)) m.Add(CX_ALL, L"Select &All\tCtrl+A");
    m.Line();
    m.Add({IDX_FUNCTION});
    POINT p;
    if (at) { p = *at; ClientToScreen(box, &p); }
    else { LRESULT x = b ? SendMessageW(box, EM_POSFROMCHAR, b - 1, 0) : 0; p = BelowInBox(box, x == -1 ? POINT{0, 0} : POINT{(short)LOWORD(x), (short)HIWORD(x)}); }
    switch (m.Show(g_book, p)) {
    case CX_UNDO: SendMessageW(box, EM_UNDO, 0, 0); break;
    case CX_CUT: SendMessageW(box, WM_CUT, 0, 0); break;
    case CX_COPY: SendMessageW(box, WM_COPY, 0, 0); break;
    case CX_PASTE: SendMessageW(box, WM_PASTE, 0, 0); break;
    case CX_ALL: SendMessageW(box, EM_SETSEL, 0, -1); break;
    }
}

static LRESULT CALLBACK GridProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) GridMenu(ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    static wchar_t high;
    static bool drag;
    switch (m) {
    case WM_GETOBJECT: { Trace((L"asked " + std::to_wstring((long)l) + L" " + std::to_wstring((long)w)).c_str()); LRESULT r = GridObject(h, w, l); return r; }
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS;
    case WM_PAINT: Trace(L"paint"); Paint(h); Trace(L"painted"); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: if (g_book && !g_wb.sheets.empty()) Bars(); return 0;
    case WM_SETFOCUS:
        Trace(L"focus");
        if (g_told) { GridTell(h); return 0; }
        if (!g_wb.sheets.empty()) TellFocus(g_onFocus.empty() ? HereWords() : g_onFocus);
        g_onFocus.clear();
        g_focusWaits = false;
        return 0;
    case WM_KEYDOWN: { Trace(L"key"); bool r = GridKey(w); Trace(L"key done"); if (r) return 0; break; }
    case WM_SYSKEYDOWN: if (w == VK_NEXT || w == VK_PRIOR) { AcrossKey(w == VK_NEXT); return 0; } break;
    case WM_CHAR: {
        if (g_editing) { SendMessageW(SheetEditBox(), m, w, l); return 0; }  // came before the box was open
        wchar_t c = (wchar_t)w;
        if (c < 32 || c == 0x7F || (CtrlDown() && GetKeyState(VK_MENU) >= 0)) return 0;
        if (c >= 0xD800 && c < 0xDC00) { high = c; return 0; }
        std::wstring t;
        if (c >= 0xDC00 && c < 0xE000 && high) t = high;
        high = 0;
        StartEdit(t + c, true);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        Work work;
        if (g_editing && !FinishEdit()) return 0;
        SetFocus(h);
        int r, c;
        if (CellFromPoint(GET_X_LPARAM(l), GET_Y_LPARAM(l), r, c)) { if (ShiftDown()) Extend(r, c); else GoTo(r, c); drag = true; SetCapture(h); }
        else if (GET_X_LPARAM(l) >= HeadW() && CellFromPoint(GET_X_LPARAM(l), HeadH(), r, c)) { g_first.r = -1; g_r = 0; g_c = g_ec = c; g_er = kMaxRow - 1; int t = g_top; ShowCursor2(); g_top = t; ReadCursor(); }
        else if (GET_Y_LPARAM(l) >= HeadH() && CellFromPoint(HeadW(), GET_Y_LPARAM(l), r, c)) { g_first.r = -1; g_c = 0; g_r = g_er = r; g_ec = kMaxCol - 1; ShowCursor2(); ReadCursor(); }
        return 0;
    }
    case WM_MOUSEMOVE: {
        int r, c;
        if (drag && (w & MK_LBUTTON) && CellFromPoint(GET_X_LPARAM(l), GET_Y_LPARAM(l), r, c) && (r != g_er || c != g_ec)) Extend(r, c);
        return 0;
    }
    case WM_LBUTTONUP: drag = false; ReleaseCapture(); return 0;
    case WM_LBUTTONDBLCLK: StartEdit(g_wb.EditText(g_sheet, g_r, g_c), false); return 0;
    case WM_MOUSEWHEEL: {
        g_top = std::max(0, std::min(kMaxRow - 1, g_top - GET_WHEEL_DELTA_WPARAM(w) / 40));
        Bars();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_VSCROLL: case WM_HSCROLL: {
        bool v = m == WM_VSCROLL;
        SCROLLINFO si{sizeof(si), SIF_ALL, 0, 0, 0, 0, 0};
        GetScrollInfo(h, v ? SB_VERT : SB_HORZ, &si);
        int& p = v ? g_top : g_left;
        switch (LOWORD(w)) {
        case SB_LINEUP: --p; break;
        case SB_LINEDOWN: ++p; break;
        case SB_PAGEUP: p -= si.nPage; break;
        case SB_PAGEDOWN: p += si.nPage; break;
        case SB_THUMBTRACK: p = si.nTrackPos; break;
        }
        p = std::max(0, std::min((v ? kMaxRow : kMaxCol) - 1, p));
        Bars();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- the window
static void Layout() {
    if (!g_grid) return;
    RECT rc, sr;
    GetClientRect(g_book, &rc);
    SendMessageW(g_bookStatus, WM_SIZE, 0, 0);
    GetWindowRect(g_bookStatus, &sr);
    int parts[2] = {rc.right / 2, -1};
    SendMessageW(g_bookStatus, SB_SETPARTS, 2, (LPARAM)parts);
    int bar = Scale(30), several = GetWindowLongPtrW(g_lines, GWL_STYLE) & WS_VISIBLE ? Scale(90) : bar;
    MoveWindow(g_nameBox, Scale(6), Scale(6), Scale(70), bar - Scale(8), TRUE);
    MoveWindow(g_line, Scale(80), Scale(3), rc.right - Scale(86), bar - Scale(5), TRUE);
    MoveWindow(g_lines, Scale(80), Scale(3), rc.right - Scale(86), several - Scale(5), TRUE);
    MoveWindow(g_grid, 0, several, rc.right, std::max(0, (int)(rc.bottom - several - (sr.bottom - sr.top))), TRUE);
}
static void Fonts() {
    static HFONT f;
    if (f) DeleteObject(f);
    f = CreateFontW(-Scale(15), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Nirmala UI");
    for (HWND h : {g_nameBox, g_line, g_lines}) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
}

static LRESULT CALLBACK BookProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        g_book = h;
        g_nameBox = CreateWindowExW(0, L"STATIC", L"A1", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_CENTER, 0, 0, 0, 0, h, (HMENU)(UINT_PTR)kNameBox, g_inst, nullptr);
        // the screen reader takes the name of the cell before it as the name of the box
        g_line = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, h, (HMENU)(UINT_PTR)kLine, g_inst, nullptr);
        g_lines = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 0, 0, 0, 0, h, (HMENU)(UINT_PTR)kLines, g_inst, nullptr);
        SetWindowPos(g_lines, g_nameBox, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        g_grid = CreateWindowExW(0, L"AccessibleOfficeCells", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_HSCROLL | WS_TABSTOP, 0, 0, 0, 0, h, nullptr, g_inst, nullptr);
        // Never seen. When NVDA gets no answer about the cells in time, it takes a window without children for a picture of text and reads all of it.
        CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, 0, 0, 0, g_grid, nullptr, g_inst, nullptr);
        g_bookStatus = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, h, nullptr, g_inst, nullptr);
        SendMessageW(g_line, EM_SETLIMITTEXT, 32767, 0);
        SendMessageW(g_lines, EM_SETLIMITTEXT, 65534, 0);
        g_lineProc = (WNDPROC)SetWindowLongPtrW(g_line, GWLP_WNDPROC, (LONG_PTR)LineProc);
        SetWindowLongPtrW(g_lines, GWLP_WNDPROC, (LONG_PTR)LineProc);
        Fonts();
        Layout();
        return 0;
    }
    case WM_SIZE: Layout(); return 0;
    case WM_DPICHANGED: {
        RECT* r = (RECT*)l;
        SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Fonts();
        Layout();
        return 0;
    }
    case WM_SETTINGCHANGE: case WM_SYSCOLORCHANGE: case WM_THEMECHANGED: InvalidateRect(g_grid, nullptr, TRUE); break;
    case WM_SETFOCUS:
        if (!g_working || !g_focusWaits) SetFocus(g_editing ? SheetEditBox() : g_grid);
        return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) return 0;
        if (g_working && !g_editing) g_focusWaits = true;
        else SetFocus(g_editing ? SheetEditBox() : g_grid);
        return 0;
    case WM_TIMER:
        if (w == kLineText) { KillTimer(h, kLineText); if (!g_editing) { if (SheetEditBox() == g_lines) UseLines(false, L""); SetWindowTextW(g_line, g_wb.EditText(g_sheet, g_r, g_c).c_str()); } }
        if (w == kShow) ShowStatus();
        if (w == kPlain) { KillTimer(h, kPlain); GridText(HereWords()); }
        if (w == kLater) {
            KillTimer(h, kLater);
            std::wstring s;
            s.swap(g_later);
            if (!s.empty()) SendSpeech(s, false);
        }
        return 0;
    case WM_COMMAND:
        if (l && (HWND)l != h) return 0;  // the edit boxes
        g_fromMenu = HIWORD(w) == 0;
        SheetCommand(LOWORD(w));
        g_fromMenu = false;
        return 0;
    case WM_CLOSE:
    {
        Work work;
        if (MayLeave()) CloseWorkbookWindow();
        return 0;
    }
    case WM_QUERYENDSESSION: GuardKeepAll(); return TRUE;
    case WM_ENDSESSION: if (w) EndSession(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static bool MakeWindow() {
    if (g_book) return true;
    g_sayHeads = GetSetting(L"SayHeadings", !g_autoTest);
    static bool done;
    if (!done) {
        done = true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = BookProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)GetClassLongPtrW(g_main, GCLP_HICON);
        wc.hIconSm = (HICON)GetClassLongPtrW(g_main, GCLP_HICONSM);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"AccessibleOfficeBook";
        wc.lpszMenuName = MAKEINTRESOURCEW(IDR_SHEETMENU);
        RegisterClassExW(&wc);
        wc.lpfnWndProc = GridProc;
        wc.style = CS_DBLCLKS;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"AccessibleOfficeCells";
        wc.lpszMenuName = nullptr;
        RegisterClassExW(&wc);
        g_keys = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_SHEETACCEL));
        GridAccInit(PlaceOnScreen);
        // how Windows writes short dates and groups digits
        wchar_t b[80] = L"";
        if (!g_autoTest) {
            if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SSHORTDATE, b, 80) > 1) {
                std::wstring f;
                for (wchar_t c : std::wstring(b)) if (c != L'\'') f += (wchar_t)towlower(c);
                if (f.find(L'd') != std::wstring::npos && f.find(L'm') != std::wstring::npos && f.find(L'y') != std::wstring::npos) {
                    g_numLocale.shortDate = f;
                    g_numLocale.dateOrder = f.find(L'y') < f.find(L'm') && f.find(L'y') < f.find(L'd') ? 2 : f.find(L'm') < f.find(L'd') ? 0 : 1;
                }
            }
            if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_SGROUPING, b, 80) > 1) g_numLocale.indianGroups = std::wstring(b).compare(0, 3, L"3;2") == 0;
        }
    }
    CreateWindowExW(0, L"AccessibleOfficeBook", AppTitle(APP_SHEET).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1040, 760, nullptr, nullptr, g_inst, nullptr);
    return g_book != nullptr;
}

void ShowWorkbook() {
    if (!g_book) return;
    ComeForward(g_book);
    SetFocus(g_editing ? SheetEditBox() : g_grid);
}

void CloseWorkbookWindow() {
    HWND h = g_book;
    g_editing = false;
    g_book = g_grid = g_line = g_lines = g_nameBox = g_bookStatus = nullptr;
    DestroyWindow(h);
    g_wb = Workbook();
    g_clip.book = -1;
    GuardSaved(KEPT_SHEET);
    WindowClosed();
}

bool SheetKeys(MSG* msg) {
    if (!g_book || (msg->hwnd != g_book && !IsChild(g_book, msg->hwnd))) return false;
    if (g_editing && msg->message == WM_KEYDOWN) {
        // the box has its own keys; only these act on the workbook
        bool ctrl = CtrlDown();
        if (!(ctrl && (msg->wParam == 'S' || msg->wParam == VK_F4)) && msg->wParam != VK_F1 && !(ShiftDown() && msg->wParam == VK_F3)) return false;
    } else if (g_editing) return false;
    return TranslateAcceleratorW(g_book, g_keys, msg) != 0;
}
