// The spelling of Windows is there from Windows 8 on; some compilers leave it out unless they are told so.
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000000
#endif
#include "quick.h"

#define MIN_SPELLING_NTDDI 0
#include <spellcheck.h>

#include <algorithm>
#include <map>
#include <set>

#include "app.h"
#include "oldopen.h"
#include "pdfres.h"
#include "pdfui.h"
#include "quickres.h"
#include "resource.h"
#include "scripts.h"
#include "sheetres.h"
#include "sheetui.h"
#include "slideres.h"
#include "slideui.h"

static std::wstring Low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static std::wstring ItemText(HWND h, int id) {
    HWND c = GetDlgItem(h, id);
    int n = GetWindowTextLengthW(c);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(c, &s[0], n + 1);
    s.resize(n);
    return s;
}
static HWND WindowOf(QuickWindow w) { return w == QW_SHEET ? g_book : w == QW_SLIDES ? g_slideWin : w == QW_PDF ? g_pdfWin : g_main; }

// ---------------------------------------------------------------- finding a command
// Words that people use for the commands, in English and in Kannada. The first word stands in the name of the command.
static const struct { const wchar_t *in, *also; } kAlso[] = {
    {L"save", L"ಉಳಿಸು ಸೇವ್ keep store"}, {L"open", L"ತೆರೆ ಓಪನ್ load"}, {L"new", L"ಹೊಸ create"}, {L"print", L"ಮುದ್ರಿಸು ಪ್ರಿಂಟ್ printer"}, {L"close", L"ಮುಚ್ಚು exit quit"},
    {L"pdf", L"ಪಿಡಿಎಫ್ export"}, {L"password", L"ಪಾಸ್‌ವರ್ಡ್ ಗುಪ್ತಪದ lock protect encrypt"}, {L"recent", L"ಇತ್ತೀಚಿನ last history"},
    {L"undo", L"ರದ್ದು ಹಿಂದಕ್ಕೆ back"}, {L"redo", L"ಮತ್ತೆ again"}, {L"cut", L"ಕತ್ತರಿಸು"}, {L"copy", L"ನಕಲು ಕಾಪಿ"}, {L"paste", L"ಅಂಟಿಸು ಪೇಸ್ಟ್"}, {L"delete", L"ಅಳಿಸು ತೆಗೆ remove erase"},
    {L"clear", L"ಅಳಿಸು empty erase"}, {L"select", L"ಆಯ್ಕೆ ಆರಿಸು mark"}, {L"find", L"ಹುಡುಕು search look"}, {L"replace", L"ಬದಲಿಸು change"}, {L"go to", L"ಹೋಗು jump"},
    {L"spelling", L"ಕಾಗುಣಿತ mistakes check dictionary"}, {L"bold", L"ದಪ್ಪ strong dark"}, {L"italic", L"ಓರೆ slanted"}, {L"underline", L"ಅಡಿಗೆರೆ line"}, {L"font", L"ಅಕ್ಷರ ಫಾಂಟ್ letters typeface"},
    {L"larger", L"ದೊಡ್ಡ bigger size"}, {L"smaller", L"ಚಿಕ್ಕ size"}, {L"color", L"ಬಣ್ಣ colour"}, {L"heading", L"ಶೀರ್ಷಿಕೆ title chapter"}, {L"center", L"ಮಧ್ಯ middle centre"},
    {L"align", L"ಜೋಡಣೆ alignment"}, {L"right", L"ಬಲ"}, {L"left", L"ಎಡ"}, {L"bullet", L"ಪಟ್ಟಿ ಬುಲೆಟ್ list points"}, {L"numbering", L"ಸಂಖ್ಯೆ ಕ್ರಮಸಂಖ್ಯೆ list numbers"},
    {L"table", L"ಕೋಷ್ಟಕ ಟೇಬಲ್ grid"}, {L"row", L"ಸಾಲು"}, {L"column", L"ಕಂಬ ಕಾಲಮ್"}, {L"cell", L"ಕೋಶ ಸೆಲ್"}, {L"merge", L"ಸೇರಿಸು join combine"}, {L"split", L"ಬೇರ್ಪಡಿಸು separate divide"},
    {L"insert", L"ಸೇರಿಸು add"}, {L"picture", L"ಚಿತ್ರ image photo"}, {L"chart", L"ಚಾರ್ಟ್ ನಕ್ಷೆ graph"}, {L"link", L"ಕೊಂಡಿ ಲಿಂಕ್ web address url"}, {L"comment", L"ಟಿಪ್ಪಣಿ ಅಭಿಪ್ರಾಯ remark note"},
    {L"footnote", L"ಅಡಿಟಿಪ್ಪಣಿ note reference"}, {L"endnote", L"ಕೊನೆಟಿಪ್ಪಣಿ note reference"}, {L"page", L"ಪುಟ"}, {L"date", L"ದಿನಾಂಕ today"}, {L"time", L"ಸಮಯ"},
    {L"sort", L"ವಿಂಗಡಿಸು ಅಕಾರಾದಿ order arrange alphabetical"}, {L"filter", L"ಸೋಸು show only"}, {L"sum", L"ಮೊತ್ತ ಒಟ್ಟು total add"}, {L"formula", L"ಸೂತ್ರ ಫಾರ್ಮುಲಾ function calculate"},
    {L"sheet", L"ಹಾಳೆ ಶೀಟ್ tab"}, {L"slide", L"ಸ್ಲೈಡ್"}, {L"show", L"ಪ್ರದರ್ಶನ present play start"}, {L"text", L"ಪಠ್ಯ words"}, {L"word count", L"ಪದಗಳು ಎಣಿಕೆ how many words"},
    {L"keyboard shortcuts", L"ಕೀಲಿ ಸಹಾಯ keys help"}, {L"where am i", L"ಎಲ್ಲಿದ್ದೇನೆ position place"}, {L"read", L"ಓದು speak"}, {L"header", L"ತಲೆಬರಹ top"}, {L"footer", L"ಅಡಿಬರಹ bottom page number"},
    {L"number format", L"ರೂಪ currency percent rupees decimal"}, {L"width", L"ಅಗಲ size"}, {L"transition", L"ಬದಲಾವಣೆ effect"}, {L"notes", L"ಟಿಪ್ಪಣಿ speaker"}, {L"duplicate", L"ನಕಲು copy"},
    {L"group", L"ಗುಂಪು subtotal summary pivot"}, {L"check", L"ಪರಿಶೀಲಿಸು problems errors accessibility"}, {L"changes", L"ಬದಲಾವಣೆ track review accept reject"}, {L"letters", L"ಪತ್ರ mail merge"},
    {L"user guide", L"ಸೂಚನೆ ಕೈಪಿಡಿ ಸಹಾಯ manual help"}, {L"preferences", L"ಸೆಟ್ಟಿಂಗ್ settings options"}, {L"window", L"ಕಿಟಕಿ switch"},
    {L"border", L"ಗಡಿಗೆರೆ ಅಂಚು frame box lines"}, {L"in order", L"ಕ್ರಮವಾಗಿ ತುಂಬು series autofill sequence"}, {L"hide", L"ಮರೆಮಾಡು hidden"}, {L"hidden", L"ಮರೆಮಾಡಿದ ತೋರಿಸು unhide"},
    {L"validation", L"ಆಯ್ಕೆಪಟ್ಟಿ ಮೌಲ್ಯ ಷರತ್ತು ನಿಯಮ ಡೇಟಾ ವ್ಯಾಲಿಡೇಶನ್ dropdown drop-down list allowed values rule restrict limit"}, {L"move", L"ಸರಿಸು ಸ್ಥಳಾಂತರ"}, {L"size", L"ಗಾತ್ರ"}, {L"slide numbers", L"ಸ್ಲೈಡ್ ಸಂಖ್ಯೆ"}, {L"shape", L"ಆಕಾರ fill"},
    {L"narration", L"ಧ್ವನಿ ರೆಕಾರ್ಡ್ ದನಿ ಮುದ್ರಿಸು voice microphone sound audio speak braille ಬ್ರೈಲ್"}, {L"video", L"ವಿಡಿಯೋ ವೀಡಿಯೊ ಚಲನಚಿತ್ರ mp4 movie film export youtube"},
};
static void Walk(HMENU m, const std::wstring& path, std::vector<QuickItem>& out, int depth) {
    if (depth > 4) return;
    int n = GetMenuItemCount(m);
    for (int i = 0; i < n; ++i) {
        wchar_t b[300] = L"";
        MENUITEMINFOW q{};
        q.cbSize = sizeof(q);
        q.fMask = MIIM_ID | MIIM_SUBMENU | MIIM_FTYPE | MIIM_STATE | MIIM_STRING;
        q.dwTypeData = b;
        q.cch = 299;
        if (!GetMenuItemInfoW(m, i, TRUE, &q) || q.fType & MFT_SEPARATOR) continue;
        std::wstring t = b, key;
        size_t tab = t.find(L'\t');
        if (tab != std::wstring::npos) { key = t.substr(tab + 1); t.resize(tab); }
        t.erase(std::remove(t.begin(), t.end(), L'&'), t.end());
        if (q.hSubMenu) { Walk(q.hSubMenu, t, out, depth + 1); continue; }
        if (!q.wID || q.wID == IDG_COMMANDS || q.fState & MFS_GRAYED || (q.wID >= IDM_FILE_RECENT && q.wID < IDM_FILE_RECENT + 9)) continue;
        while (!t.empty() && t.back() == L'.') t.pop_back();
        QuickItem x;
        x.id = (int)q.wID;
        x.text = t + (key.empty() ? L"" : L", " + key) + L", " + path + L" menu";
        std::wstring l = L" " + Low(t) + L" ";
        for (auto& a : kAlso) if (l.find(std::wstring(L" ") + a.in) != std::wstring::npos) x.more += std::wstring(L" ") + a.also;
        x.more = Low(x.more);
        out.push_back(x);
    }
}
std::vector<QuickItem> CommandsOf(HWND w) {
    std::vector<QuickItem> v;
    if (HMENU m = GetMenu(w)) Walk(m, L"", v, 0);
    return v;
}
std::vector<int> QuickMatch(const std::vector<QuickItem>& items, const std::wstring& typed) {
    std::vector<std::wstring> words;
    std::wstring t = Low(typed), cur;
    for (wchar_t c : t + L" ") { if (c == L' ' || c == L'\t') { if (!cur.empty()) words.push_back(cur); cur.clear(); } else cur += c; }
    std::vector<std::pair<int, int>> hit;                  // how far off, number
    for (size_t i = 0; i < items.size(); ++i) {
        std::wstring name = L" " + Low(items[i].text) + L" ", more = L" " + items[i].more + L" ";
        int off = 0;
        for (auto& w : words) {
            size_t p = name.find(L" " + w);
            if (p == 0) continue;                          // the first word of the name
            if (p != std::wstring::npos) off += 1;
            else if (more.find(L" " + w) != std::wstring::npos) off += 3;
            else if (w.size() > 2 && name.find(w) != std::wstring::npos) off += 5;
            else { off = -1; break; }
        }
        if (off >= 0) hit.push_back({off, (int)i});
    }
    std::stable_sort(hit.begin(), hit.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<int> v;
    for (auto& h : hit) v.push_back(h.second);
    return v;
}

namespace {
struct Finder { std::wstring title, label; const std::vector<QuickItem>* items; std::vector<int> now; int chosen = -1; bool readFirst = true; WNDPROC edit = nullptr; };
void Fill(HWND h, Finder& f) {
    f.now = QuickMatch(*f.items, ItemText(h, IDC_FN_TEXT));
    HWND l = GetDlgItem(h, IDC_FN_LIST);
    SendMessageW(l, WM_SETREDRAW, FALSE, 0);
    SendMessageW(l, LB_RESETCONTENT, 0, 0);
    for (int i : f.now) SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)(*f.items)[i].text.c_str());
    SendMessageW(l, LB_SETCURSEL, 0, 0);
    SendMessageW(l, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(l, nullptr, TRUE);
}
void Tell(HWND h, Finder& f) {  // the first find, after a short rest in typing
    size_t n = f.now.size();
    int s = (int)SendDlgItemMessageW(h, IDC_FN_LIST, LB_GETCURSEL, 0, 0);
    if (!n) { SendSpeech(L"Nothing fits.", true); return; }
    if (s < 0 || s >= (int)n) s = 0;
    SendSpeech((*f.items)[f.now[s]].text + L". " + std::to_wstring(s + 1) + L" of " + std::to_wstring(n), true);
}
LRESULT CALLBACK EditProc(HWND e, UINT m, WPARAM w, LPARAM l) {
    HWND h = GetParent(e);
    Finder& f = *(Finder*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_KEYDOWN && (w == VK_DOWN || w == VK_UP || w == VK_NEXT || w == VK_PRIOR)) {  // the arrows move in the list while the letters stay here
        HWND b = GetDlgItem(h, IDC_FN_LIST);
        int n = (int)SendMessageW(b, LB_GETCOUNT, 0, 0), s = (int)SendMessageW(b, LB_GETCURSEL, 0, 0);
        int to = std::max(0, std::min(n - 1, s + (w == VK_DOWN ? 1 : w == VK_UP ? -1 : w == VK_NEXT ? 10 : -10)));
        if (n) SendMessageW(b, LB_SETCURSEL, to, 0);
        KillTimer(h, 1);
        Tell(h, f);
        return 0;
    }
    return CallWindowProcW(f.edit, e, m, w, l);
}
INT_PTR CALLBACK FinderProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Finder* f = (Finder*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        f = (Finder*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, f->title.c_str());
        SetDlgItemTextW(h, IDC_FN_LABEL, f->label.c_str());
        f->edit = (WNDPROC)SetWindowLongPtrW(GetDlgItem(h, IDC_FN_TEXT), GWLP_WNDPROC, (LONG_PTR)EditProc);
        Fill(h, *f);
        if (f->readFirst) SetTimer(h, 1, 1200, nullptr);
        if (g_autoTest) { std::wstring v; if (TestInput(v)) { SetDlgItemTextW(h, IDC_FN_TEXT, v.c_str()); Fill(h, *f); PostMessageW(h, WM_COMMAND, IDOK, 0); } else PostMessageW(h, WM_COMMAND, IDCANCEL, 0); }
        return TRUE;
    case WM_TIMER: KillTimer(h, 1); Tell(h, *f); return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_FN_TEXT && HIWORD(w) == EN_CHANGE) { Fill(h, *f); SetTimer(h, 1, 350, nullptr); return TRUE; }
        if (LOWORD(w) == IDOK || (LOWORD(w) == IDC_FN_LIST && HIWORD(w) == LBN_DBLCLK)) {
            int s = (int)SendDlgItemMessageW(h, IDC_FN_LIST, LB_GETCURSEL, 0, 0);
            if (s < 0 || s >= (int)f->now.size()) { SendSpeech(L"Nothing fits.", true); return TRUE; }
            f->chosen = f->now[s];
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
}  // namespace
int QuickPick(HWND owner, const std::wstring& title, const std::wstring& label, const std::vector<QuickItem>& items, bool readFirst) {
    Finder f{title, label, &items};
    f.readFirst = readFirst;
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_FINDER), owner, FinderProc, (LPARAM)&f) == IDOK ? f.chosen : -1;
}
static void FindCommand(HWND w) {
    static std::map<int, int> used;                        // what was chosen last stands first
    static int clock;
    auto v = CommandsOf(w);
    std::stable_sort(v.begin(), v.end(), [](const QuickItem& a, const QuickItem& b) { auto x = used.find(a.id), y = used.find(b.id); return (x == used.end() ? 0 : x->second) > (y == used.end() ? 0 : y->second); });
    int k = QuickPick(w, L"Find a Command", L"&Type what you want to do, in English or \x0C95\x0CA8\x0CCD\x0CA8\x0CA1:", v, false);  // ಕನ್ನಡ
    if (k < 0) return;
    used[v[k].id] = ++clock;
    if (g_autoTest) SendMessageW(w, WM_COMMAND, v[k].id, 0); else PostMessageW(w, WM_COMMAND, v[k].id, 0);
}
static void Recent(HWND w) {
    std::vector<QuickItem> v;
    std::vector<std::wstring> files = RecentFiles(), there;
    for (auto& f : files) {
        size_t s = f.find_last_of(L"\\/"), d = f.find_last_of(L'.');
        std::wstring e = d == std::wstring::npos ? L"" : Low(f.substr(d + 1)), folder = s == std::wstring::npos ? L"" : f.substr(0, s);
        std::wstring kind = IsWorkbookPath(f) ? L"Excel sheet \x0CB6\x0CC0\x0C9F\x0CCD" : IsDeckPath(f) ? L"PowerPoint presentation \x0CB8\x0CCD\x0CB2\x0CC8\x0CA1\x0CCD" : IsPdfPath(f) ? L"PDF" : L"Word document";
        v.push_back({f.substr(s == std::wstring::npos ? 0 : s + 1) + (folder.empty() ? L"" : L", in " + folder), Low(kind), 0});
        there.push_back(f);
    }
    if (v.empty()) { SendSpeech(L"No file was opened or saved here yet.", true); return; }
    int k = QuickPick(w, L"Recent Files", L"&Type a part of the name, or press the down arrow:", v);
    if (k < 0) return;
    if (GetFileAttributesW(there[k].c_str()) == INVALID_FILE_ATTRIBUTES) { Msg(L"The file is not there any more, or its disk is not connected:\n" + there[k], MB_ICONWARNING, w); return; }
    OpenRecent(there[k]);
}

// ---------------------------------------------------------------- the whole text
namespace {
struct Reading { std::wstring title; const std::wstring* text; size_t start, at = 0; };
INT_PTR CALLBACK ReadProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Reading* d = (Reading*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG: {
        d = (Reading*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, d->title.c_str());
        HWND e = GetDlgItem(h, IDC_RD_TEXT);
        SendMessageW(e, EM_SETLIMITTEXT, 0, 0);
        SetWindowTextW(e, d->text->c_str());
        SetFocus(e);
        SendMessageW(e, EM_SETSEL, d->start, d->start);
        SendMessageW(e, EM_SCROLLCARET, 0, 0);
        if (g_autoTest) { std::wstring v; PostMessageW(h, WM_COMMAND, TestInput(v) && (SendMessageW(e, EM_SETSEL, d->text->find(v), d->text->find(v)), true) ? IDOK : IDCANCEL, 0); }
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) { DWORD a = 0, b = 0; SendDlgItemMessageW(h, IDC_RD_TEXT, EM_GETSEL, (WPARAM)&a, (LPARAM)&b); d->at = a; EndDialog(h, IDOK); return TRUE; }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}
}  // namespace
int ReadWholeText(HWND owner, const std::wstring& title, const std::wstring& text, const std::vector<ReadPlace>& places, size_t start) {
    if (g_autoTest) g_lastSpoken = text;
    // An edit box of Windows needs many seconds for millions of letters. A very long text is shown from a little
    // before the cursor, and says where it goes on.
    const size_t kBefore = 40000, kMost = 400000;
    size_t from = 0, to = text.size();
    if (text.size() > kMost + kBefore) {
        for (auto& p : places) { if (p.at + kBefore <= start) from = p.at; if (p.at > start && p.at - from <= kMost) to = p.at; }
        if (text.size() - from <= kMost) to = text.size();
    }
    std::wstring part, head = from ? L"The text before this is left out here, because the file is very long.\r\n" : L"";
    if (from || to < text.size()) part = head + text.substr(from, to - from) + (to < text.size() ? L"The text goes on. Press Enter here, and F11 again.\r\n" : L"");
    const std::wstring& shown = part.empty() ? text : part;
    Reading d{title + L", Enter goes to the place", &shown, start - from + head.size()};
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_READ), owner, ReadProc, (LPARAM)&d) != IDOK) return -1;
    size_t at = from + (d.at > head.size() ? d.at - head.size() : 0);
    int k = -1;
    for (size_t i = 0; i < places.size(); ++i) if (places[i].at <= at) k = (int)i;
    return k;
}

// ---------------------------------------------------------------- spelling
std::function<bool(const std::wstring&, std::vector<std::wstring>&)> g_spellTest;
static const GUID kFactory = {0x7ab36653, 0x1796, 0x484b, {0xbd, 0xfa, 0xe7, 0x4f, 0x1d, 0xb7, 0xc1, 0xdc}}, kIFactory = {0x8e018a9d, 0x2415, 0x4677, {0xbf, 0x08, 0x79, 0x4e, 0xa6, 0x1f, 0x94, 0xbb}};
namespace {
struct Speller {
    ISpellCheckerFactory* factory = nullptr;
    std::map<int, ISpellChecker*> of;                      // one for each script; null: Windows has none
    std::map<std::wstring, bool> known;
    std::set<std::wstring> skip, missing;
    Speller() { CoCreateInstance(kFactory, nullptr, CLSCTX_INPROC_SERVER, kIFactory, (void**)&factory); }
    ~Speller() { for (auto& s : of) if (s.second) s.second->Release(); if (factory) factory->Release(); }
    static int Script(wchar_t c) { return c < 0x250 ? 0 : c >= 0x900 && c < 0xD80 ? (c - 0x900) / 0x80 + 1 : -1; }
    ISpellChecker* For(int s) {
        auto i = of.find(s);
        if (i != of.end()) return i->second;
        static const wchar_t* tag[10] = {nullptr, L"hi-IN", L"bn-IN", L"pa-IN", L"gu-IN", L"or-IN", L"ta-IN", L"te-IN", L"kn-IN", L"ml-IN"};
        static const wchar_t* name[10] = {L"English", L"Hindi", L"Bengali", L"Punjabi", L"Gujarati", L"Odia", L"Tamil", L"Telugu", L"Kannada", L"Malayalam"};
        std::vector<std::wstring> want;
        if (s == 0) { wchar_t l[LOCALE_NAME_MAX_LENGTH] = L""; GetUserDefaultLocaleName(l, LOCALE_NAME_MAX_LENGTH); if (wcsncmp(l, L"en", 2) == 0) want.push_back(l); for (auto t : {L"en-IN", L"en-GB", L"en-US"}) want.push_back(t); }
        else want.push_back(tag[s]);
        ISpellChecker* c = nullptr;
        if (factory) for (auto& t : want) { BOOL yes = FALSE; if (SUCCEEDED(factory->IsSupported(t.c_str(), &yes)) && yes && SUCCEEDED(factory->CreateSpellChecker(t.c_str(), &c)) && c) break; c = nullptr; }
        if (!c) missing.insert(name[s]);
        return of[s] = c;
    }
    bool Wrong(const std::wstring& w) {
        if (skip.count(w)) return false;
        if (g_spellTest) { std::vector<std::wstring> no; return g_spellTest(w, no); }
        auto k = known.find(w);
        if (k != known.end()) return k->second;
        bool bad = false;
        int s = Script(w[0]);
        ISpellChecker* c = s >= 0 && s < 10 ? For(s) : nullptr;
        IEnumSpellingError* e = nullptr;
        if (c && SUCCEEDED(c->Check(w.c_str(), &e)) && e) { ISpellingError* x = nullptr; if (e->Next(&x) == S_OK && x) { bad = true; x->Release(); } e->Release(); }
        return known[w] = bad;
    }
    std::vector<std::wstring> Better(const std::wstring& w) {
        std::vector<std::wstring> v;
        if (g_spellTest) { g_spellTest(w, v); return v; }
        int s = Script(w[0]);
        ISpellChecker* c = s >= 0 && s < 10 ? For(s) : nullptr;
        IEnumString* e = nullptr;
        if (c && SUCCEEDED(c->Suggest(w.c_str(), &e)) && e) { LPOLESTR t = nullptr; while (v.size() < 15 && e->Next(1, &t, nullptr) == S_OK && t) { if (w != t) v.push_back(t); CoTaskMemFree(t); t = nullptr; } e->Release(); }
        return v;
    }
    void Learn(const std::wstring& w) { int s = Script(w[0]); if (!g_spellTest) if (ISpellChecker* c = s >= 0 && s < 10 ? For(s) : nullptr) c->Add(w.c_str()); skip.insert(w); }
};
bool Letter(wchar_t c) { return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= 0xC0 && c < 0x250 && c != 0xD7 && c != 0xF7) || (c >= 0x900 && c < 0xD80 && c != 0x964 && c != 0x965 && !(((c & 0x7F) >= 0x66) && ((c & 0x7F) <= 0x6F))); }
// The next word at or after p that is worth a look: no numbers, no addresses, no short names of capitals.
bool NextWord(const std::wstring& t, size_t& p, size_t& a, size_t& b) {
    while (p < t.size()) {
        while (p < t.size() && !Letter(t[p]) && !iswdigit(t[p])) ++p;
        size_t from = p, end = p;
        while (end < t.size() && !iswspace(t[end]) && t[end] >= 0x20 && t[end] != 0xFFFC) ++end;
        std::wstring chunk = t.substr(from, end - from);
        if (chunk.find(L'@') != std::wstring::npos || chunk.find(L"://") != std::wstring::npos || chunk.compare(0, 4, L"www.") == 0) { p = end; continue; }
        while (p < t.size() && (Letter(t[p]) || iswdigit(t[p]) || t[p] == 0x200C || t[p] == 0x200D || ((t[p] == L'\'' || t[p] == 0x2019) && p + 1 < t.size() && p > from && Letter(t[p + 1])))) ++p;
        if (p == from) { ++p; continue; }
        std::wstring w = t.substr(from, p - from);
        while (!w.empty() && iswdigit(w.back())) w.pop_back();  // the number of a note after the word
        if (w.empty()) continue;
        bool digit = false, small = false, mixed = false;
        for (wchar_t c : w) { digit |= iswdigit(c) != 0; small |= c >= 0x250 || iswlower(c); mixed |= Speller::Script(c) != Speller::Script(w[0]) && c != L'\'' && c < 0x2000; }
        if (digit || !small || mixed || (w.size() < 2)) continue;
        a = from; b = from + w.size();
        return true;
    }
    return false;
}
struct SpellAsk { std::wstring word, line; std::vector<std::wstring> better; std::wstring with; };
INT_PTR CALLBACK SpellProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    SpellAsk* d = (SpellAsk*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG: {
        d = (SpellAsk*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, (L"Spelling: " + d->word).c_str());
        std::wstring spelled;                              // letter by letter, so that the mistake is heard
        for (size_t i = 0; i < d->word.size(); ++i) { if (i && Speller::Script(d->word[i]) == 0) spelled += L' '; spelled += d->word[i]; }
        SetDlgItemTextW(h, IDC_SP_WORD, (d->word + L": " + spelled + (d->better.empty() ? L". No suggestions." : L".") + L"\r\n" + d->line).c_str());
        for (auto& b : d->better) SendDlgItemMessageW(h, IDC_SP_LIST, LB_ADDSTRING, 0, (LPARAM)b.c_str());
        SendDlgItemMessageW(h, IDC_SP_LIST, LB_SETCURSEL, 0, 0);
        SetDlgItemTextW(h, IDC_SP_WITH, d->better.empty() ? d->word.c_str() : d->better[0].c_str());
        SetFocus(GetDlgItem(h, d->better.empty() ? IDC_SP_WITH : IDC_SP_LIST));
        if (g_autoTest) { std::wstring v; PostMessageW(h, WM_COMMAND, !TestInput(v) ? IDCANCEL : v == L"skip" ? IDC_SP_SKIP : v == L"all" ? IDC_SP_CHANGEALL : IDC_SP_CHANGE, 0); }
        return FALSE;
    }
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == IDC_SP_LIST && HIWORD(w) == LBN_SELCHANGE) { int s = (int)SendDlgItemMessageW(h, IDC_SP_LIST, LB_GETCURSEL, 0, 0); if (s >= 0 && s < (int)d->better.size()) SetDlgItemTextW(h, IDC_SP_WITH, d->better[s].c_str()); return TRUE; }
        if (id == IDC_SP_LIST && HIWORD(w) == LBN_DBLCLK) id = IDC_SP_CHANGE;
        if (id == IDOK) id = IDC_SP_CHANGE;
        if (id == IDCANCEL || (id >= IDC_SP_CHANGE && id <= IDC_SP_ADD)) { d->with = ItemText(h, IDC_SP_WITH); EndDialog(h, id); return TRUE; }
        break;
    }
    }
    return FALSE;
}
}  // namespace
// For one word. The speller stays: starting it takes a moment. It is not released at the end, when COM is gone.
static Speller& OneSpeller() { static Speller* s = new Speller; return *s; }
bool SpellWordAt(const std::wstring& t, size_t at, size_t& a, size_t& b) {
    size_t p = std::min(at, t.size());
    while (p > 0 && t[p - 1] >= 0x20) --p;  // from the beginning of the paragraph: what is a word depends on what is before it
    while (NextWord(t, p, a, b) && a <= at) if (at <= b) return true;
    return false;
}
bool SpellLook(const std::wstring& word, std::vector<std::wstring>& better) {
    Speller& s = OneSpeller();
    if (!s.Wrong(word)) return false;
    better = s.Better(word);
    return true;
}
void SpellLearn(const std::wstring& word) { OneSpeller().Learn(word); }

std::wstring CheckSpelling(HWND owner, SpellDoc& d) {
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    Speller s;
    std::map<std::wstring, std::wstring> always;
    int changed = 0, looked = 0;
    bool stop = false;
    for (int i = 0; i < d.parts() && !stop; ++i) {
        if (d.look && i) {                                 // most parts are right, and are not shown
            std::wstring x = d.look(i);
            size_t p = 0, a, b;
            bool any = false;
            while (!any && NextWord(x, p, a, b)) { ++looked; any = s.Wrong(x.substr(a, b - a)); }
            if (!any) continue;
        }
        SpellPart t = d.get(i);
        size_t p = t.from, a, b;
        while (!stop && NextWord(t.text, p, a, b)) {
            if (a >= t.to) break;
            std::wstring w = t.text.substr(a, b - a);
            ++looked;
            if (!s.Wrong(w)) continue;
            std::wstring with;
            auto k = always.find(w);
            if (k != always.end()) with = k->second;
            else {
                SetCursor(old);
                d.show(i, a, b);
                SpellAsk q;
                q.word = w;
                size_t x = a, y = b;
                while (x > 0 && a - x < 80 && t.text[x - 1] >= 0x20 && t.text[x - 1] != 0xFFFC) --x;
                while (y < t.text.size() && y - b < 80 && t.text[y] >= 0x20 && t.text[y] != 0xFFFC) ++y;
                q.line = t.text.substr(x, y - x);
                q.better = s.Better(w);
                INT_PTR r = DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_SPELL), owner, SpellProc, (LPARAM)&q);
                if (r == IDCANCEL || r <= 0) { stop = true; break; }
                if (r == IDC_SP_SKIP) continue;
                if (r == IDC_SP_SKIPALL) { s.skip.insert(w); continue; }
                if (r == IDC_SP_ADD) { s.Learn(w); continue; }
                with = q.with;
                if (with == w) { s.skip.insert(w); continue; }
                if (r == IDC_SP_CHANGEALL) always[w] = with;
            }
            if (!d.change(i, a, b, with)) { stop = true; break; }
            ++changed;
            size_t to = t.to == (size_t)-1 ? t.to : t.to + with.size() - (b - a);
            t = d.get(i);
            t.to = to;
            p = a + with.size();
        }
    }
    SetCursor(old);
    std::wstring say = changed ? std::to_wstring(changed) + (changed == 1 ? L" word" : L" words") + L" changed. " : L"";
    if (!stop) say = (looked ? L"The spelling is checked. " : L"There are no words to check. ") + say;
    if (!s.missing.empty()) {
        std::wstring n;
        for (auto& m : s.missing) n += (n.empty() ? L"" : L", ") + m;
        say += L"Not checked: " + n + L". Windows has no dictionary for it on this computer.";
    }
    while (!say.empty() && say.back() == L' ') say.pop_back();
    return say.empty() ? L"Nothing was changed." : say;
}

bool OriginFor(const std::wstring& path) {
    size_t d = path.find_last_of(L'.');
    std::wstring e = d == std::wstring::npos ? L"" : Low(path.substr(d + 1));
    for (auto x : {L"rtf", L"txt", L"csv", L"tsv", L"htm", L"html", L"pdf", L"md"}) if (e == x) return false;
    return true;
}
bool MayLosePassword(const Origin& o, HWND owner) {
    if (o.password.empty()) return true;
    std::wstring v;
    return (TestInput(v) ? v == L"yes" ? IDYES : IDNO : Msg(L"This kind of file cannot have a password. Everyone who has the file will be able to read it.\n\nSave it without the password?", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2, owner)) == IDYES;
}

// ---------------------------------------------------------------- the commands
bool QuickKeys(MSG* m) {
    static HACCEL keys = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_QUICKACCEL));
    if (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN) return false;
    HWND w = GetAncestor(m->hwnd, GA_ROOT);
    if (w != g_main && w != g_book && w != g_slideWin && w != g_pdfWin) return false;
    return TranslateAcceleratorW(w, keys, m) != 0;
}
bool QuickCommand(QuickWindow where, HWND w, int id) {
    if (id < IDG_FIRST || id > IDG_LAST) return false;
    switch (id) {
    case IDG_COMMANDS: FindCommand(w); break;
    case IDG_RECENT: Recent(w); break;
    case IDG_SAVEAS: PostMessageW(w, WM_COMMAND, where == QW_WORD ? IDM_FILE_SAVEAS : where == QW_SHEET ? IDX_SAVEAS : where == QW_SLIDES ? IDP_SAVEAS : IDV_SAVEAS, 0); break;
    case IDG_PASSWORD: {
        Origin* o = OriginOf(where);
        if (!o) { SendSpeech(L"This kind of file has no password here.", true); break; }
        if (ChangePassword(*o, w)) PasswordChanged(where), SendSpeech(o->password.empty() ? L"No password. Save the file to take it away." : L"The password is set. It works from the next time you save. Keep it well: without it nobody can open the file.", true);
        else SendSpeech(L"The password was not changed.", true);
        break;
    }
    case IDG_READTEXT: if (where == QW_WORD) WordReadText(); else if (where == QW_SHEET) SheetReadText(); else if (where == QW_SLIDES) SlidesReadText(); else SendSpeech(L"The whole file is in this box already.", true); break;
    case IDG_SPELLING: if (where == QW_WORD) WordSpelling(); else if (where == QW_SHEET) SheetSpelling(); else if (where == QW_SLIDES) SlidesSpelling(); else SendSpeech(L"A PDF file can only be read here.", true); break;
    }
    (void)WindowOf;
    return true;
}
