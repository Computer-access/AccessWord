#include "sheetdlg.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "app.h"
#include "sheetres.h"
#include "sheetui.h"

using namespace xl;

static const int kBoxes = 6;

static std::wstring TextOf(HWND h, int id) {
    HWND c = GetDlgItem(h, id);
    int n = GetWindowTextLengthW(c);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(c, &s[0], n + 1);
    s.resize(n);
    return s;
}
static std::wstring Trimmed(const std::wstring& s) {
    size_t a = s.find_first_not_of(L" \t\r\n");
    return a == std::wstring::npos ? L"" : s.substr(a, s.find_last_not_of(L" \t\r\n") - a + 1);
}
static std::wstring Small(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static void CloseInTest(HWND h) { if (g_autoTest) PostMessageW(h, WM_COMMAND, IDCANCEL, 0); }

// ---------------------------------------------------------------- choosing
static std::vector<const FnHelp*> Found(const std::wstring& typed, int group) {
    std::vector<const FnHelp*> best, starts, most, rest;
    std::wstring w = Small(Trimmed(typed));
    const wchar_t* same = FnSameAs(Trimmed(typed).empty() ? L"" : [&] { std::wstring u = Trimmed(typed); CharUpperBuffW(&u[0], (DWORD)u.size()); return u; }());
    for (auto& f : FnList()) {
        if (w.empty()) { if (group == 0 ? FnMostUsed(f.name) : f.group == group) rest.push_back(&f); continue; }
        std::wstring n = Small(f.name);
        if (n == w || (same && std::wstring(same) == f.name)) best.push_back(&f);
        else if (n.compare(0, w.size(), w) == 0) starts.push_back(&f);
        else {
            // every word somewhere in the name or in what it does
            std::wstring in = n + L" " + Small(f.what) + L" " + f.kannada + L" " + FnWords(f.name) + L" " + Small(kFnGroups[f.group]), word;
            bool all = true;
            for (wchar_t c : w + L" ") { if (c != L' ') { word += c; continue; } if (!word.empty() && in.find(word) == std::wstring::npos) all = false; word.clear(); }
            if (all) (FnMostUsed(f.name) ? most : rest).push_back(&f);
        }
    }
    best.insert(best.end(), starts.begin(), starts.end());
    best.insert(best.end(), most.begin(), most.end());
    best.insert(best.end(), rest.begin(), rest.end());
    return best;
}

struct PickState { const FnHelp* f; std::vector<const FnHelp*> shown; };
static const UINT_PTR kTell = 1;
static int g_lastGroup;

static void ShowFn(HWND h, PickState* d) {
    int i = (int)SendDlgItemMessageW(h, IDC_FP_LIST, LB_GETCURSEL, 0, 0);
    std::wstring s;
    if (i >= 0 && i < (int)d->shown.size()) { auto* f = d->shown[i]; s = std::wstring(f->name) + L": " + f->what + L".\r\n" + f->kannada + L".\r\n" + FnPattern(*f); }
    SetDlgItemTextW(h, IDC_FP_ABOUT, s.c_str());
    EnableWindow(GetDlgItem(h, IDOK), i >= 0);
}
static void FillFnList(HWND h, PickState* d) {
    d->shown = Found(TextOf(h, IDC_FP_FIND), (int)SendDlgItemMessageW(h, IDC_FP_GROUP, CB_GETCURSEL, 0, 0));
    HWND l = GetDlgItem(h, IDC_FP_LIST);
    SendMessageW(l, WM_SETREDRAW, FALSE, 0);
    SendMessageW(l, LB_RESETCONTENT, 0, 0);
    int at = 0, k = 0;
    for (auto* f : d->shown) { SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)(std::wstring(f->name) + L", " + f->what).c_str()); if (f == d->f) at = k; ++k; }
    SendMessageW(l, LB_SETCURSEL, d->shown.empty() ? -1 : at, 0);
    SendMessageW(l, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(l, nullptr, TRUE);
    ShowFn(h, d);
}

static WNDPROC g_findProc;
static LRESULT CALLBACK FindBox(HWND e, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && (w == VK_DOWN || w == VK_UP)) { SetFocus(GetDlgItem(GetParent(e), IDC_FP_LIST)); return 0; }
    return CallWindowProcW(g_findProc, e, m, w, l);
}

static INT_PTR CALLBACK PickFnProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (PickState*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (PickState*)l;
        for (int i = 0; i < kFnGroupCount; ++i) SendDlgItemMessageW(h, IDC_FP_GROUP, CB_ADDSTRING, 0, (LPARAM)kFnGroups[i]);
        SendDlgItemMessageW(h, IDC_FP_GROUP, CB_SETCURSEL, g_lastGroup, 0);
        SetWindowLongPtrW(h, DWLP_USER, l);
        FillFnList(h, d);
        g_findProc = (WNDPROC)SetWindowLongPtrW(GetDlgItem(h, IDC_FP_FIND), GWLP_WNDPROC, (LONG_PTR)FindBox);
        SetFocus(GetDlgItem(h, d->f ? IDC_FP_LIST : IDC_FP_FIND));
        CloseInTest(h);
        return FALSE;
    case WM_TIMER: {  // after typing: how many there are, and the first one
        KillTimer(h, kTell);
        if (GetFocus() != GetDlgItem(h, IDC_FP_FIND)) return TRUE;
        size_t n = d->shown.size();
        SendSpeech(!n ? L"Nothing found" : std::to_wstring(n) + (n == 1 ? L" formula. " : L" formulas. ") + d->shown[0]->name + L", " + d->shown[0]->what, false);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (!d) return FALSE;
        if (id == IDC_FP_FIND && code == EN_CHANGE) { FillFnList(h, d); SetTimer(h, kTell, 700, nullptr); return TRUE; }
        if (id == IDC_FP_GROUP && code == CBN_SELCHANGE) { g_lastGroup = (int)SendDlgItemMessageW(h, IDC_FP_GROUP, CB_GETCURSEL, 0, 0); SetDlgItemTextW(h, IDC_FP_FIND, L""); KillTimer(h, kTell); FillFnList(h, d); return TRUE; }
        if (id == IDC_FP_LIST && code == LBN_SELCHANGE) { ShowFn(h, d); return TRUE; }
        if (id == IDOK || (id == IDC_FP_LIST && code == LBN_DBLCLK)) {
            int i = (int)SendDlgItemMessageW(h, IDC_FP_LIST, LB_GETCURSEL, 0, 0);
            if (i < 0) return TRUE;
            d->f = d->shown[i];
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    }
    return FALSE;
}
const FnHelp* PickFormula(HWND owner, const FnHelp* now) {
    std::wstring v;
    if (TestInput(v)) { auto f = Found(v, 0); return f.empty() ? nullptr : f[0]; }
    PickState d{now, {}};
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_FNPICK), owner, PickFnProc, (LPARAM)&d) == IDOK ? d.f : nullptr;
}

// ---------------------------------------------------------------- filling in
std::wstring FormulaPart(const std::wstring& typed, int sheet) {
    std::wstring s = Trimmed(typed);
    if (!s.empty() && s[0] == L'=') s = Trimmed(s.substr(1));
    if (s.empty()) return s;
    std::wstring fmt;
    Value v = ParseEntry(s, fmt, g_wb.date1904, 2026);
    if (v.t == V_NUM && IsDateFormat(fmt)) {
        // two signs make a date; 1/2 is a half
        int signs = 0;
        for (wchar_t c : s) signs += c == L'-' || c == L'/' || c == L'.' || c == L' ';
        if (signs >= 2 && v.n == std::floor(v.n)) {
            int y, m, d;
            SerialToDate(v.n, g_wb.date1904, y, m, d);
            return L"DATE(" + std::to_wstring(y) + L"," + std::to_wstring(m) + L"," + std::to_wstring(d) + L")";
        }
        if (s.find(L':') != std::wstring::npos && v.n < 1) return L"TIMEVALUE(\"" + s + L"\")";
    } else if (v.t == V_NUM && s.find(L'%') == std::wstring::npos) return FullNumber(v.n);
    auto k = Compile(s, sheet, g_wb);
    if (k->root && !k->unknownName) return s;
    if (s.find(L',') != std::wstring::npos) {  // B2:B6, D2:D6
        std::wstring part, all;
        bool cells = true;
        for (wchar_t c : s + L",") {
            if (c != L',') { part += c; continue; }
            int r1, c1, r2, c2;
            part = Trimmed(part);
            cells &= ParseRange(part, r1, c1, r2, c2);
            all += (all.empty() ? L"" : L",") + part;
            part.clear();
        }
        if (cells) return all;
    }
    if (s[0] == L'"') return s;
    // a formula with a mistake in it is told as such; anything else is a text
    for (wchar_t c : {L'(', L'"'}) if (s.find(c) != std::wstring::npos && k->root == nullptr) return s;
    std::wstring q = L"\"";
    for (wchar_t c : s) { q += c; if (c == L'"') q += c; }
    return q + L"\"";
}
std::wstring MakeFormula(const FnHelp& f, const std::vector<std::wstring>& typed, int sheet) {
    size_t n = typed.size();
    while (n && Trimmed(typed[n - 1]).empty()) --n;
    std::wstring o = std::wstring(f.name) + L"(";
    for (size_t i = 0; i < n; ++i) o += (i ? L"," : L"") + FormulaPart(typed[i], sheet);
    return o + L")";
}

struct FillState {
    const FnHelp* f;
    std::vector<FnNeed> needs;
    int sheet, r, c;
    std::wstring first, *place, formula;
};
static std::vector<std::wstring> Typed(HWND h, FillState* d) {
    std::vector<std::wstring> v;
    for (size_t i = 0; i < d->needs.size(); ++i) v.push_back(TextOf(h, IDC_FA_BOX + (int)i));
    return v;
}
static std::wstring Missing(HWND h, FillState* d, int& box) {
    for (size_t i = 0; i < d->needs.size(); ++i)
        if (!d->needs[i].optional && Trimmed(TextOf(h, IDC_FA_BOX + (int)i)).empty()) { box = (int)i; return L"Still needed: " + d->needs[i].text; }
    return L"";
}
static std::wstring Outcome(FillState* d, const std::wstring& formula, std::wstring& problem) {
    auto k = Compile(formula, d->sheet, g_wb);
    if (!k->root) { problem = k->problem; return L""; }
    if (!k->cannot.empty()) { problem = L"Accessible Office does not know " + k->cannot + L"."; return L""; }
    Value v = Evaluate(*k, EvalContext{&g_wb, d->sheet, d->r, d->c});
    std::wstring fmt = ResultFormat(*k, [](int s, int r, int c) { return g_wb.FormatCode(g_wb.StyleAt(s, r, c)); });
    return FormatValue(v, fmt.empty() ? L"General" : fmt, g_wb.date1904);
}
static void Preview(HWND h, FillState* d) {
    int box = 0;
    std::wstring s = Missing(h, d, box), f = MakeFormula(*d->f, Typed(h, d), d->sheet);
    SetDlgItemTextW(h, IDC_FA_FORMULA, (L"=" + f).c_str());
    if (s.empty()) { std::wstring bad, v = Outcome(d, f, bad); s = bad.empty() ? (v.empty() ? L"blank" : v) : bad; }
    SetDlgItemTextW(h, IDC_FA_RESULT, s.c_str());
}
static INT_PTR CALLBACK FillProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (FillState*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG: {
        d = (FillState*)l;
        SetWindowTextW(h, (std::wstring(d->f->name) + L", " + d->f->what).c_str());
        for (int i = 0; i < kBoxes; ++i) {
            bool use = i < (int)d->needs.size();
            HWND t = GetDlgItem(h, IDC_FA_LABEL + i), e = GetDlgItem(h, IDC_FA_BOX + i);
            if (use) SetWindowTextW(t, (L"&" + std::to_wstring(i + 1) + L". " + d->needs[i].text + (d->needs[i].optional ? L" (may be left empty):" : L":")).c_str());
            ShowWindow(t, use ? SW_SHOW : SW_HIDE);
            ShowWindow(e, use ? SW_SHOW : SW_HIDE);
        }
        if (!d->needs.empty()) SetDlgItemTextW(h, IDC_FA_BOX, d->first.c_str());
        if (d->place) SetDlgItemTextW(h, IDC_FA_PLACE, d->place->c_str());
        else { ShowWindow(GetDlgItem(h, IDC_FA_PLACELABEL), SW_HIDE); ShowWindow(GetDlgItem(h, IDC_FA_PLACE), SW_HIDE); }
        SetWindowLongPtrW(h, DWLP_USER, l);
        Preview(h, d);
        HWND e = GetDlgItem(h, d->needs.empty() ? IDOK : IDC_FA_BOX);
        SetFocus(e);
        SendMessageW(e, EM_SETSEL, 0, -1);
        CloseInTest(h);
        return FALSE;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (!d) return FALSE;
        if (id >= IDC_FA_BOX && id < IDC_FA_BOX + kBoxes && HIWORD(w) == EN_CHANGE) { Preview(h, d); return TRUE; }
        if (id == IDOK) {
            int box = 0;
            std::wstring bad = Missing(h, d, box), f = MakeFormula(*d->f, Typed(h, d), d->sheet);
            if (bad.empty()) Outcome(d, f, bad);
            if (!bad.empty()) {
                Msg(bad, MB_ICONEXCLAMATION, h);
                SetFocus(GetDlgItem(h, IDC_FA_BOX + box));
                return TRUE;
            }
            if (d->place) {
                *d->place = Trimmed(TextOf(h, IDC_FA_PLACE));
                int r, c;
                if (!ParseAddr(*d->place, r, c)) { Msg(L"The result goes to one cell, for example D8.", MB_ICONEXCLAMATION, h); SetFocus(GetDlgItem(h, IDC_FA_PLACE)); return TRUE; }
            }
            d->formula = f;
            EndDialog(h, FILL_OK + 1);
            return TRUE;
        }
        if (id == IDC_FA_BACK) { EndDialog(h, FILL_BACK + 1); return TRUE; }
        if (id == IDCANCEL) { EndDialog(h, FILL_CANCEL + 1); return TRUE; }
        break;
    }
    }
    return FALSE;
}
FillEnd FillFormula(HWND owner, const FnHelp& f, int sheet, int r, int c, const std::wstring& first, std::wstring* place, std::wstring& formula) {
    // one part that may be repeated gets two boxes more, to keep the way to the result short
    std::wstring n = f.needs;
    size_t more = std::count(n.begin(), n.end(), L'+'), parts = std::count(n.begin(), n.end(), L';') + 1;
    FillState d{&f, FnNeeds(f, more == 1 ? std::min<size_t>(kBoxes, parts + 2) : kBoxes), sheet, r, c, first, place, L""};
    std::wstring v;
    if (TestInput(v)) {  // the parts with | between them, then the place
        std::vector<std::wstring> t;
        std::wstring cur;
        for (wchar_t ch : v + L"|") if (ch == L'|') { t.push_back(cur); cur.clear(); } else cur += ch;
        if (t[0].empty()) t[0] = first;
        formula = MakeFormula(f, t, sheet);
        if (place && TestInput(v) && !v.empty()) *place = v;
        return FILL_OK;
    }
    INT_PTR k = DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_FNFILL), owner, FillProc, (LPARAM)&d);
    formula = d.formula;
    return k <= 0 ? FILL_CANCEL : (FillEnd)(k - 1);
}

// ---------------------------------------------------------------- sort and filter
struct SortState { const std::function<std::vector<std::wstring>(bool)>* cols; SortChoice2* s; };
static void SortCols(HWND h, SortState* d) {
    int at = (int)SendDlgItemMessageW(h, IDC_XS_COL, CB_GETCURSEL, 0, 0);
    if (at < 0) at = d->s->col;
    SendDlgItemMessageW(h, IDC_XS_COL, CB_RESETCONTENT, 0, 0);
    for (auto& c : (*d->cols)(IsDlgButtonChecked(h, IDC_XS_HEAD) == BST_CHECKED)) SendDlgItemMessageW(h, IDC_XS_COL, CB_ADDSTRING, 0, (LPARAM)c.c_str());
    SendDlgItemMessageW(h, IDC_XS_COL, CB_SETCURSEL, at, 0);
}
static INT_PTR CALLBACK SortProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (SortState*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (SortState*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        CheckDlgButton(h, IDC_XS_HEAD, d->s->head);
        SortCols(h, d);
        for (const wchar_t* o : {L"A to Z, smallest or earliest first", L"Z to A, largest or latest first"}) SendDlgItemMessageW(h, IDC_XS_ORDER, CB_ADDSTRING, 0, (LPARAM)o);
        SendDlgItemMessageW(h, IDC_XS_ORDER, CB_SETCURSEL, d->s->down, 0);
        CloseInTest(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_XS_HEAD) { SortCols(h, d); return TRUE; }
        if (LOWORD(w) == IDOK) {
            d->s->col = std::max(0, (int)SendDlgItemMessageW(h, IDC_XS_COL, CB_GETCURSEL, 0, 0));
            d->s->down = SendDlgItemMessageW(h, IDC_XS_ORDER, CB_GETCURSEL, 0, 0) == 1;
            d->s->head = IsDlgButtonChecked(h, IDC_XS_HEAD) == BST_CHECKED;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
bool SortDialog(HWND owner, const std::function<std::vector<std::wstring>(bool)>& cols, SortChoice2& s) {
    std::wstring v;
    if (TestInput(v)) { s.col = _wtoi(v.c_str()); s.down = v.find(L"down") != std::wstring::npos; s.head = v.find(L"all") == std::wstring::npos; return true; }
    SortState d{&cols, &s};
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_XSORT), owner, SortProc, (LPARAM)&d) == IDOK;
}

struct FilterState { const std::vector<std::wstring>* cols; const std::function<std::vector<std::wstring>(int)>* values; FilterChoice* f; };
static void FilterValues(HWND h, FilterState* d) {
    int col = (int)SendDlgItemMessageW(h, IDC_XL_COL, CB_GETCURSEL, 0, 0), op = (int)SendDlgItemMessageW(h, IDC_XL_OP, CB_GETCURSEL, 0, 0);
    std::wstring t = TextOf(h, IDC_XL_VALUE);
    SendDlgItemMessageW(h, IDC_XL_VALUE, CB_RESETCONTENT, 0, 0);
    if (op == FO_IS || op == FO_NOT) for (auto& v : (*d->values)(col)) SendDlgItemMessageW(h, IDC_XL_VALUE, CB_ADDSTRING, 0, (LPARAM)v.c_str());
    SetDlgItemTextW(h, IDC_XL_VALUE, t.c_str());
    EnableWindow(GetDlgItem(h, IDC_XL_VALUE), op < FO_EMPTY);
}
static INT_PTR CALLBACK FilterProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (FilterState*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (FilterState*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        for (auto& c : *d->cols) SendDlgItemMessageW(h, IDC_XL_COL, CB_ADDSTRING, 0, (LPARAM)c.c_str());
        SendDlgItemMessageW(h, IDC_XL_COL, CB_SETCURSEL, d->f->col, 0);
        for (const wchar_t* o : {L"is", L"is not", L"contains", L"is more than, or later than", L"is less than, or earlier than", L"is empty", L"is not empty"}) SendDlgItemMessageW(h, IDC_XL_OP, CB_ADDSTRING, 0, (LPARAM)o);
        SendDlgItemMessageW(h, IDC_XL_OP, CB_SETCURSEL, d->f->op, 0);
        SetDlgItemTextW(h, IDC_XL_VALUE, d->f->value.c_str());
        FilterValues(h, d);
        CloseInTest(h);
        return TRUE;
    case WM_COMMAND:
        if ((LOWORD(w) == IDC_XL_COL || LOWORD(w) == IDC_XL_OP) && HIWORD(w) == CBN_SELCHANGE) { if (LOWORD(w) == IDC_XL_COL) SetDlgItemTextW(h, IDC_XL_VALUE, L""); FilterValues(h, d); return TRUE; }
        if (LOWORD(w) == IDOK) {
            d->f->col = std::max(0, (int)SendDlgItemMessageW(h, IDC_XL_COL, CB_GETCURSEL, 0, 0));
            d->f->op = std::max(0, (int)SendDlgItemMessageW(h, IDC_XL_OP, CB_GETCURSEL, 0, 0));
            d->f->value = Trimmed(TextOf(h, IDC_XL_VALUE));
            if (d->f->value.empty() && d->f->op < FO_EMPTY) { Msg(L"Choose or type a value.", MB_ICONEXCLAMATION, h); SetFocus(GetDlgItem(h, IDC_XL_VALUE)); return TRUE; }
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
bool FilterDialog(HWND owner, const std::vector<std::wstring>& cols, const std::function<std::vector<std::wstring>(int)>& values, FilterChoice& f) {
    std::wstring v;
    if (TestInput(v)) { f.col = v[0] - L'0'; f.op = v[1] - L'0'; f.value = v.substr(2); return true; }  // "01Ravi": column 0, is not
    FilterState d{&cols, &values, &f};
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_XFILTER), owner, FilterProc, (LPARAM)&d) == IDOK;
}
