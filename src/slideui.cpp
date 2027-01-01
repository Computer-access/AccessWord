// The PowerPoint window: a list of slides, a list of the objects of the slide, and a box for the text of an
// object. All three are ordinary Windows controls. See HANDOFF.md, "PowerPoint presentations".

#include "guard.h"
#include "recover.h"
#include "files.h"
#include "slideui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <initguid.h>
#include <oleacc.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <functional>

#include "app.h"
#include "looks.h"
#include "textacc.h"
#include "apps.h"
#include "context.h"
#include "quickres.h"
#include "quick.h"
#include "oldopen.h"
#include "chart.h"
#include "pdfexport.h"
#include "pdfres.h"
#include "sheetres.h"
#include "narrui.h"
#include "print.h"
#include "slidedraw.h"
#include "slideres.h"
#include "workbook.h"
#include "xml.h"

using namespace pp;

HWND g_slideWin, g_slideList, g_objList, g_slideText;
Deck g_deck;

static HWND g_view, g_bar, g_label[3];     // the picture of the slide, the status bar, names of the three parts
static HACCEL g_keys;
static WNDPROC g_listProc, g_textProc;
static int g_s, g_o;                       // slide; object, kNotes for the notes
static int g_r = -1, g_c = -1;             // cell of a table
static std::vector<std::wstring> g_slideNames, g_objNames;  // as they are in the lists
static std::wstring g_model, g_shown;      // the text in the box: as in the presentation, and with \r\n
static bool g_filling, g_soft;             // soft: the next Enter is a line break inside the paragraph
static size_t g_typedAt = (size_t)-1;      // where typing goes on in the same step of undo
static int g_typedKind;
static struct { bool on = false; size_t at = 0; std::vector<std::function<void(Node&)>> f; } g_next;  // format for what is typed next
static double g_scale = 1;                 // how far the text was shrunk when it was last told
static ULONGLONG g_fileTime;
static std::wstring g_what, g_with;
static bool g_case;
static struct { std::shared_ptr<Deck> deck; int slide = 0; std::vector<int> way; DWORD seq = 0; } g_clip;  // way empty: a whole slide

static const UINT_PTR kLater = 1, kLists = 2, kPicture = 3, kChosen = 4;
static const int kIds[3] = {801, 802, 803};

// ---------------------------------------------------------------- speech and messages
static bool g_fromMenu, g_afterDialog;
static std::wstring g_later;

static void Status(const std::wstring& s) { if (g_bar) SendMessageW(g_bar, SB_SETTEXTW, 1, (LPARAM)s.c_str()); }
static void SayAfter(const std::wstring& s) {  // after the screen reader has read what has the focus now
    if (s.empty()) return;
    Status(s);
    if (g_autoTest) { g_lastSpoken += (g_lastSpoken.empty() ? L"" : L" | ") + s; return; }
    g_later = s;
    SetTimer(g_slideWin, kLater, 500, nullptr);
}
// The words of the line of a list that is chosen now. When the list has the focus and tells the screen reader about that
// line by itself, Say leaves these words out, so that they are heard once.
static bool g_listReads;
static std::wstring Own(const std::wstring& s) { return L"\x1" + s + L"\x2"; }
static void Say(std::wstring s, bool interrupt = true) {
    size_t a = s.find(L'\x1'), b = s.find(L'\x2');
    if (a != std::wstring::npos && b != std::wstring::npos) {
        if (g_listReads) interrupt = false;
        s = s.substr(0, a) + (g_listReads ? L"" : s.substr(a + 1, b - a - 1)) + s.substr(b + 1);
    }
    g_listReads = false;
    if (s.empty()) return;
    if (g_fromMenu || g_afterDialog) { if (g_autoTest) g_lastSpoken.clear(); SayAfter(s); return; }  // a menu or dialog that closes stops the speech
    KillTimer(g_slideWin, kLater);
    g_later.clear();
    Status(s);
    SendSpeech(s, interrupt);
}
static INT_PTR Dialog(int id, DLGPROC proc, LPARAM l) { g_afterDialog = true; return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(id), g_slideWin, proc, l); }
static bool AskText(const std::wstring& title, const std::wstring& label, std::wstring& value) { g_afterDialog = true; return Prompt(title, label, value, g_slideWin); }
static void Show(const std::wstring& title, const std::wstring& text) {
    std::wstring t;
    for (size_t i = 0; i < text.size(); ++i) { if ((text[i] == L'\n' && (!i || text[i - 1] != L'\r')) || text[i] == L'\v') t += L'\r'; t += text[i] == L'\v' ? L'\n' : text[i]; }
    if (g_autoTest) { g_lastSpoken = t; return; }
    g_afterDialog = true;
    ShowText(title, t, g_slideWin);
}
static int Ask(const std::wstring& text, UINT flags) { g_afterDialog = true; return Msg(text, flags, g_slideWin ? g_slideWin : g_main); }
static void Refuse(const std::wstring& why) { Ask(why, MB_ICONEXCLAMATION); }

static std::wstring Low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }
static std::wstring Many(int n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); }
static std::wstring Cm(double emu) {
    wchar_t b[40];
    swprintf(b, 40, L"%.1f", emu / kCm);
    std::wstring s = b;
    if (s == L"-0.0") s = L"0.0";
    if (s.size() > 2 && s.compare(s.size() - 2, 2, L".0") == 0) s.resize(s.size() - 2);
    return s;
}
static std::wstring Size(double p) { wchar_t b[40]; swprintf(b, 40, L"%.1f", p); std::wstring s = b; if (s.size() > 2 && s.compare(s.size() - 2, 2, L".0") == 0) s.resize(s.size() - 2); return s; }
static bool ShiftDown() { return GetKeyState(VK_SHIFT) < 0; }
static bool CtrlDown() { return GetKeyState(VK_CONTROL) < 0; }
static bool AltDown() { return GetKeyState(VK_MENU) < 0; }

// ---------------------------------------------------------------- where we are
int SlideNow() { return g_s; }
int ObjectNow() { return g_o; }
bool DeckOpen() { return g_slideWin != nullptr; }
static TextAt Here() { return {g_s, g_o, g_r, g_c}; }
static bool InText() { return GetFocus() == g_slideText; }
static bool InSlides() { return GetFocus() == g_slideList; }
static bool NowObject(pp::Obj& o) {
    auto v = g_deck.Objects(g_s);
    if (g_o < 0 || g_o >= (int)v.size()) return false;
    o = v[g_o];
    return true;
}

// Places in the box (\r\n) and in the text of the presentation (\n, or \v for a line break inside a paragraph)
static std::wstring ToBox(const std::wstring& m) { std::wstring s; for (wchar_t c : m) if (c == L'\n' || c == L'\v') s += L"\r\n"; else s += c; return s; }
static size_t FromBox(const std::wstring& box, size_t at) { size_t n = 0; for (size_t i = 0; i < at && i < box.size(); ++i) if (box[i] != L'\r') ++n; return n; }
static size_t BoxPlace(size_t at) { size_t n = at; for (size_t i = 0; i < at && i < g_model.size(); ++i) if (g_model[i] == L'\n' || g_model[i] == L'\v') ++n; return n; }
static void Selection(size_t& a, size_t& b) {
    DWORD x = 0, y = 0;
    SendMessageW(g_slideText, EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
    a = FromBox(g_shown, x);
    b = FromBox(g_shown, y);
}
static void Select(size_t a, size_t b) {
    SendMessageW(g_slideText, EM_SETSEL, BoxPlace(a), BoxPlace(b));
    SendMessageW(g_slideText, EM_SCROLLCARET, 0, 0);
}
static Where Spot() { Where w; w.slide = g_s; w.obj = g_o; w.r = g_r; w.c = g_c; Selection(w.a, w.b); return w; }

static std::wstring SlideName(int s) {
    std::wstring t = g_deck.Title(s);
    return std::to_wstring(s + 1) + L". " + (t.empty() ? L"no title" : t) + (g_deck.Hidden(s) ? L", hidden" : L"");
}
static std::wstring NotesName() {
    std::wstring t = g_deck.Notes(g_s);
    for (auto& c : t) if (c == L'\n' || c == L'\v') c = L' ';
    if (t.size() > 900) t = t.substr(0, 900) + L"...";
    return L"Speaker notes: " + (t.empty() ? L"empty" : t);
}
static std::wstring SlideOf(int s) { return L"Slide " + std::to_wstring(s + 1) + L" of " + std::to_wstring(g_deck.Count()); }

// A list box that gets the focus tells the screen reader twice: Windows says that the list has the focus, and a moment
// later the list box says it of its line. NVDA then reads the line twice. So the list box itself hears of the focus
// only when it is needed: at the next key, or when another line is chosen.
static HWND g_asleep;
static void Awake() { if (HWND h = g_asleep) { g_asleep = nullptr; CallWindowProcW(g_listProc, h, WM_SETFOCUS, 0, 0); } }

// Brings a list up to date and touches only the lines that are different, so that nothing is read twice.
static void Sync(HWND list, std::vector<std::wstring>& now, const std::vector<std::wstring>& want, int at) {
    int sel = (int)SendMessageW(list, LB_GETCURSEL, 0, 0);
    if (now.size() != want.size()) {
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        while (now.size() > want.size()) { SendMessageW(list, LB_DELETESTRING, now.size() - 1, 0); now.pop_back(); }
        while (now.size() < want.size()) { SendMessageW(list, LB_ADDSTRING, 0, (LPARAM)want[now.size()].c_str()); now.push_back(want[now.size()]); }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
    }
    for (size_t i = 0; i < want.size(); ++i) {
        if (now[i] == want[i]) continue;
        SendMessageW(list, LB_DELETESTRING, i, 0);
        SendMessageW(list, LB_INSERTSTRING, i, (LPARAM)want[i].c_str());
        if ((int)i == sel) sel = -1;
        now[i] = want[i];
    }
    if (at >= 0 && ((int)SendMessageW(list, LB_GETCURSEL, 0, 0) != at || sel == -1)) {
        SendMessageW(list, LB_SETCURSEL, at, 0);
        if (GetFocus() == list) { Awake(); g_listReads = !g_autoTest; }
    }
}
static void SyncSlides() {
    std::vector<std::wstring> v;
    for (int s = 0; s < g_deck.Count(); ++s) v.push_back(SlideName(s));
    Sync(g_slideList, g_slideNames, v, g_s);
}
static void SyncObjects() {
    std::vector<std::wstring> v;
    auto o = g_deck.Objects(g_s);
    for (auto& x : o) v.push_back(g_deck.ObjWords(g_s, x));
    v.push_back(NotesName());
    Sync(g_objList, g_objNames, v, g_o == kNotes ? (int)o.size() : g_o);
}
static void Title() {
    static std::wstring shown;
    static HWND of;
    std::wstring name = g_deck.path.empty() ? L"New presentation" : g_deck.path.substr(g_deck.path.find_last_of(L"\\/") + 1);
    std::wstring t = name + (g_deck.Modified() ? L" *" : L"") + L" - " + SlideOf(g_s) + L" - " + AppTitle(APP_SLIDE);
    if (t != shown || of != g_slideWin) { shown = t; of = g_slideWin; SetWindowTextW(g_slideWin, t.c_str()); }
    std::wstring s = SlideOf(g_s) + L"   " + g_deck.LayoutName(g_s);
    static std::wstring bar;
    if (s != bar || of != g_slideWin) { bar = s; SendMessageW(g_bar, SB_SETTEXTW, 0, (LPARAM)s.c_str()); }
}
static std::wstring CellName(const pp::Table& t, int r, int c) {
    std::wstring s = L"Row " + std::to_wstring(r + 1) + L", column " + std::to_wstring(c + 1);
    if (t.head && r > 0 && t.cells[0][c].node) { std::wstring h = PlainText(t.cells[0][c].node->Kid("a:txBody")); for (auto& x : h) if (x == L'\n' || x == L'\v') x = L' '; if (!h.empty()) s += L", " + h; }
    return s;
}
// The text of the object in the box
static void FillText(bool keep = false) {
    size_t a = 0, b = 0;
    if (keep) Selection(a, b);
    pp::Obj o;
    std::wstring name;
    bool can = false;
    if (g_o == kNotes) { name = L"Speaker notes"; can = true; g_r = g_c = -1; }
    else if (NowObject(o)) {
        if (o.kind == OB_TABLE) {
            pp::Table t = g_deck.TableOf(o);
            g_r = std::max(0, std::min(g_r, t.rows - 1));
            g_c = std::max(0, std::min(g_c, t.cols - 1));
            if (t.rows && t.cols) { const pp::Cell& x = t.cells[g_r][g_c]; g_r = x.node && x.merged ? x.r : g_r; g_c = x.node && x.merged ? x.c : g_c; name = CellName(t, g_r, g_c); can = true; }
        } else {
            g_r = g_c = -1;
            can = o.kind == OB_TEXT;
            name = g_deck.KindName(o);
        }
    }
    std::wstring m = can ? g_deck.Text(Here()) : L"", old = name;
    if (!can) {
        std::wstring d = g_o < 0 ? L"" : g_deck.ObjWords(g_s, o);
        m = d.find(L": ") == std::wstring::npos ? d : d.substr(d.find(L": ") + 2);
        name += L", cannot be typed in";
    }
    g_filling = true;
    g_model = m;
    std::wstring box = ToBox(m);
    if (box != g_shown || !keep) { g_shown = box; SetWindowTextW(g_slideText, g_shown.c_str()); }
    SetWindowTextW(g_label[2], name.c_str());
    SendMessageW(g_slideText, EM_SETREADONLY, !can, 0);
    if (keep) Select(std::min(a, m.size()), std::min(b, m.size()));
    g_filling = false;
    g_next.on = false;
    if (can && g_o != kNotes && g_r < 0) g_scale = g_deck.Frame(Here()).scale; else g_scale = 1;
}
// The slide that an arrow went to in the list. A screen reader asks for its name at once, so the rest of the window follows a moment later, or
// as soon as something else is done.
static int g_chosen = -1;
static void Chosen() {
    if (g_chosen < 0) return;
    int s = g_chosen;
    g_chosen = -1;
    KillTimer(g_slideWin, kChosen);
    if (s != g_s && s < g_deck.Count()) GoToObject(s, 0);
}
static void Picture() { SetTimer(g_slideWin, kPicture, g_autoTest ? 1000000 : 120, nullptr); }
static void Labels() { SetWindowTextW(g_label[1], (L"Objects on slide " + std::to_wstring(g_s + 1)).c_str()); }
static void Refresh(bool keepText = false) {
    if (!g_slideWin) return;
    g_s = std::max(0, std::min(g_s, g_deck.Count() - 1));
    int n = (int)g_deck.Objects(g_s).size();
    if (g_o != kNotes && g_o >= n) g_o = n ? n - 1 : kNotes;
    if (g_o < 0) g_o = n ? 0 : kNotes;
    Labels();
    SyncSlides();
    SyncObjects();
    FillText(keepText);
    Title();
    Picture();
}
static std::wstring ObjectLine() { return g_o == kNotes ? NotesName() : (g_o >= 0 && g_o < (int)g_objNames.size() ? g_objNames[g_o] : L""); }

static void EndTyping() { g_typedAt = (size_t)-1; g_deck.EndTyping(); }
static void FocusOn(HWND h) { if (GetFocus() == h) return; SetFocus(h); g_listReads = h != g_slideText && !g_autoTest; }

void GoToObject(int s, int o) {
    g_chosen = -1;
    EndTyping();
    if (s != g_s || o != g_o) g_r = g_c = -1;
    g_s = s;
    g_o = o;
    Refresh();
}
// Another slide, with the same part of the window: in the notes to the notes, in a title to the title.
static void GoSlide(int s, const std::wstring& before = L"") {
    if (s < 0 || s >= g_deck.Count()) { Say(s < 0 ? L"First slide" : L"Last slide"); return; }
    bool text = InText(), list = InSlides();
    pp::Obj was;
    int o = -1;
    if (g_o == kNotes && !list) o = kNotes;
    else if (text && NowObject(was) && was.isPh) { auto v = g_deck.Objects(s); for (size_t i = 0; i < v.size() && o < 0; ++i) if (v[i].isPh && (v[i].ph == was.ph || (was.IsTitle() && v[i].IsTitle()))) o = (int)i; }
    bool same = o >= 0;
    GoToObject(s, same ? o : 0);
    if (list) { if (!before.empty()) SayAfter(before); return; }  // the list reads it by itself
    if (text && !same) { pp::Obj x; if (!NowObject(x) || !g_deck.CanType(Here())) { FocusOn(g_objList); } }
    std::wstring t = g_deck.Title(s);
    Say(before + L"Slide " + std::to_wstring(s + 1) + (t.empty() ? L", no title" : L", " + t) + (g_deck.Hidden(s) ? L", hidden" : L"") + L". " + Own(ObjectLine()));
}

static void SayParagraph(const std::wstring& before) {  // the paragraph with the caret
    size_t a, b;
    Selection(a, b);
    size_t p = std::min(b, g_model.size()), s = p ? g_model.rfind(L'\n', p - 1) : std::wstring::npos, e = g_model.find(L'\n', p);
    s = s == std::wstring::npos ? 0 : s + 1;
    std::wstring t = g_model.substr(s, e == std::wstring::npos ? e : e - s);
    for (auto& c : t) if (c == L'\v') c = L' ';
    Say(before + (t.empty() ? L"blank" : t));
}

void GoToText() {
    if (!g_deck.CanType(Here())) return;
    if (g_o != kNotes && g_r < 0) { pp::Obj o; if (NowObject(o) && o.kind == OB_TABLE) { g_r = g_c = 0; FillText(); } }
    Select(0, 0);
    FocusOn(g_slideText);
}

// ---------------------------------------------------------------- changes
// Does the change as one step of undo, or puts everything back and says why not.
static bool Change(const std::wstring& what, const std::function<std::wstring()>& f, bool keepText = false) {
    EndTyping();
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    g_deck.Begin(what, Spot());
    std::wstring no = f();
    if (!no.empty() && no[0] != L'!') g_deck.Cancel(); else { g_deck.End(Spot()); }
    SetCursor(old);
    Refresh(keepText);
    if (!no.empty() && no[0] == L'!') { Ask(no.substr(1), MB_ICONINFORMATION); return true; }
    if (!no.empty()) { Refuse(no); return false; }
    return true;
}

static std::wstring FitWords() {
    if (g_o == kNotes || g_r >= 0) return L"";
    double now = g_deck.Frame(Here()).scale, was = g_scale;
    g_scale = now;
    if (now < was - 0.001 && now < 0.86) return L"The letters are now " + std::to_wstring((int)std::lround(now * 100)) + L" percent of their size, so that the text fits.";
    return L"";
}

// The box has another text than the presentation: what was typed, deleted or pasted goes there.
static void TakeTyping() {
    if (g_filling) return;
    int n = GetWindowTextLengthW(g_slideText);
    std::wstring now(n + 1, L'\0');
    GetWindowTextW(g_slideText, &now[0], n + 1);
    now.resize(n);
    if (now == g_shown) return;
    DWORD x = 0, y = 0;
    SendMessageW(g_slideText, EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
    // the end of the change is at the caret; what is after it is the same as before
    size_t tail = now.size() - std::min<size_t>(y, now.size());
    if (tail > g_shown.size() || g_shown.compare(g_shown.size() - tail, tail, now, now.size() - tail, tail) != 0) {
        tail = 0;
        while (tail < now.size() && tail < g_shown.size() && now[now.size() - 1 - tail] == g_shown[g_shown.size() - 1 - tail]) ++tail;
    }
    size_t head = 0, most = std::min(now.size(), g_shown.size()) - std::min(tail, std::min(now.size(), g_shown.size()));
    while (head < most && now[head] == g_shown[head]) ++head;
    if (head && head < g_shown.size() && g_shown[head] == L'\n' && g_shown[head - 1] == L'\r') --head;  // not between \r and \n
    if (tail && tail < now.size() && now[now.size() - tail] == L'\n' && now[now.size() - tail - 1] == L'\r') --tail;
    size_t a = FromBox(g_shown, head), b = FromBox(g_shown, g_shown.size() - tail);
    std::wstring in;
    for (size_t i = head; i < now.size() - tail; ++i) if (now[i] != L'\r') in += now[i] == L'\n' && g_soft ? L'\v' : now[i];
    int kind = in.empty() ? 2 : 1;
    bool line = in.find(L'\n') != std::wstring::npos;
    if (g_typedAt == (size_t)-1 || kind != g_typedKind || (kind == 1 ? a != g_typedAt : b != g_typedAt && a != g_typedAt) || line || in.size() > 3) EndTyping();
    std::string key = "text " + std::to_string(g_s) + " " + std::to_string(g_o) + " " + std::to_string(g_r) + " " + std::to_string(g_c);
    TextAt at = Here();
    Where w = Spot();
    w.a = a;
    w.b = b;
    if (b - a <= 2 && in.empty()) w.a = w.b = GetKeyState(VK_DELETE) < 0 ? a : b;  // one letter: undo puts the caret back, and selects nothing
    g_deck.Begin(in.empty() ? L"deleting text" : L"typing", w, key);
    std::wstring no = g_deck.Replace(at, a, b, in);
    if (no.empty() && !in.empty() && g_next.on && a == g_next.at) for (auto& f : g_next.f) g_deck.Format(at, a, a + in.size(), f);
    if (no.empty()) Fit(g_deck, at);
    std::wstring model = g_deck.Text(at);
    g_model = model;
    g_shown = now;
    w.a = w.b = a + in.size();
    g_deck.End(w);
    if (g_next.on) g_next.at = a + in.size();
    if (!no.empty()) { FillText(); Refuse(no); return; }
    if (ToBox(model) != now) {  // a sign that cannot be in a file was left out
        size_t c = std::min(model.size(), a + in.size());
        g_filling = true;
        g_shown = ToBox(model);
        SetWindowTextW(g_slideText, g_shown.c_str());
        Select(c, c);
        g_filling = false;
    }
    g_typedAt = kind == 1 ? a + in.size() : a;
    g_typedKind = kind;
    SetTimer(g_slideWin, kLists, g_autoTest ? 1000000 : 400, nullptr);
    Picture();
    Title();
    std::wstring f = FitWords();
    if (!f.empty()) SayAfter(f);
}
static void ListsNow() { Chosen(); KillTimer(g_slideWin, kLists); SyncSlides(); SyncObjects(); }

static void UndoRedo(bool undo) {
    EndTyping();
    std::wstring what;
    Where w;
    if (!(undo ? g_deck.Undo(what, w) : g_deck.Redo(what, w))) { Say(undo ? L"Nothing to undo." : L"Nothing to redo."); return; }
    bool text = InText();
    g_s = w.slide;
    g_o = w.obj;
    g_r = w.r;
    g_c = w.c;
    Refresh();
    Select(std::min(w.a, g_model.size()), std::min(w.b, g_model.size()));
    std::wstring s = (undo ? L"Undone: " : L"Redone: ") + what + L". ";
    if (text && g_deck.CanType(Here())) SayParagraph(s);
    else Say(s + Own(InSlides() ? SlideName(g_s) : ObjectLine()));
}

// ---------------------------------------------------------------- dialogs
static void AutoCancel(HWND h) { if (g_autoTest) PostMessageW(h, WM_COMMAND, IDCANCEL, 0); }
static std::wstring ItemText(HWND h, int id) { int n = GetWindowTextLengthW(GetDlgItem(h, id)); std::wstring s(n + 1, L'\0'); GetDlgItemTextW(h, id, &s[0], n + 1); s.resize(n); return s; }

struct PickData { std::wstring title, label; const std::vector<std::wstring>* items; int at; };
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
    if (TestInput(v)) { for (size_t i = 0; i < items.size(); ++i) if (items[i].compare(0, v.size(), v) == 0) return (int)i; return -1; }
    PickData d{title, label, &items, at};
    return Dialog(IDD_PICK, PickProc, (LPARAM)&d) == IDOK ? d.at : -1;
}

struct AltData { std::wstring text; bool decor; };
static INT_PTR CALLBACK AltProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (AltData*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_INITDIALOG) {
        d = (AltData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetDlgItemTextW(h, IDC_PA_TEXT, d->text.c_str());
        SendDlgItemMessageW(h, IDC_PA_TEXT, EM_SETSEL, 0, -1);
        CheckDlgButton(h, IDC_PA_DECOR, d->decor);
        AutoCancel(h);
        return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) { d->text = ItemText(h, IDC_PA_TEXT); d->decor = IsDlgButtonChecked(h, IDC_PA_DECOR); EndDialog(h, IDOK); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}
static std::wstring OneLine(std::wstring t) { std::wstring o; for (wchar_t c : t) { if (c == L'\r' || c == L'\n' || c == L'\v' || c == L'\t') c = L' '; if (c != L' ' || (!o.empty() && o.back() != L' ')) o += c; } while (!o.empty() && o.back() == L' ') o.pop_back(); return o; }
static bool AskAlt(std::wstring& t, bool& decor) {
    if (TestInput(t)) { decor = t == L"decorative"; if (decor) t.clear(); return true; }
    AltData d{t, decor};
    if (Dialog(IDD_PALT, AltProc, (LPARAM)&d) != IDOK) return false;
    t = OneLine(d.text);
    decor = d.decor && t.empty();
    return true;
}

struct PlaceData { Box b; double w, h; bool ready; };
static const wchar_t* kPresets[] = {L"As the numbers say", L"Whole slide", L"Center", L"Left half", L"Right half", L"Top half", L"Bottom half", L"Under the title", L"Under the title, left half", L"Under the title, right half",
                                    L"Top left corner", L"Top right corner", L"Bottom left corner", L"Bottom right corner"};
static Box Preset(int i, const Box& b, double w, double h) {
    Box o = b;
    double m = w * 0.04, top = h * 0.26;
    auto set = [&](double x, double y, double ww, double hh) { o.x = x; o.y = y; o.w = ww; o.h = hh; };
    // whole parts change the size; places keep it
    switch (i) {
    case 1: set(0, 0, w, h); break;
    case 2: o.x = (w - b.w) / 2; o.y = (h - b.h) / 2; break;
    case 3: set(m, m, w / 2 - 1.5 * m, h - 2 * m); break;
    case 4: set(w / 2 + m / 2, m, w / 2 - 1.5 * m, h - 2 * m); break;
    case 5: set(m, m, w - 2 * m, h / 2 - 1.5 * m); break;
    case 6: set(m, h / 2 + m / 2, w - 2 * m, h / 2 - 1.5 * m); break;
    case 7: set(m, top, w - 2 * m, h - top - m); break;
    case 8: set(m, top, w / 2 - 1.5 * m, h - top - m); break;
    case 9: set(w / 2 + m / 2, top, w / 2 - 1.5 * m, h - top - m); break;
    case 10: o.x = m; o.y = m; break;
    case 11: o.x = w - b.w - m; o.y = m; break;
    case 12: o.x = m; o.y = h - b.h - m; break;
    case 13: o.x = w - b.w - m; o.y = h - b.h - m; break;
    }
    return o;
}
// A picture keeps its form in a half of the slide.
static Box Inside(const Box& want, const Box& was, bool keep) {
    if (!keep || was.w <= 0 || was.h <= 0) return want;
    double f = std::min(want.w / was.w, want.h / was.h);
    Box o = want;
    o.w = was.w * f;
    o.h = was.h * f;
    o.x += (want.w - o.w) / 2;
    o.y += (want.h - o.h) / 2;
    return o;
}
static bool g_keepForm;
static INT_PTR CALLBACK PlaceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (PlaceData*)GetWindowLongPtrW(h, DWLP_USER);
    static const int ids[] = {IDC_PP_X, IDC_PP_Y, IDC_PP_W, IDC_PP_H};
    auto put = [&](const Box& b) { double v[] = {b.x, b.y, b.w, b.h}; d->ready = false; for (int i = 0; i < 4; ++i) SetDlgItemTextW(h, ids[i], Cm(v[i]).c_str()); d->ready = true; };
    switch (m) {
    case WM_INITDIALOG:
        d = (PlaceData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetDlgItemTextW(h, IDC_PP_INFO, (L"The slide is " + Cm(d->w) + L" cm wide and " + Cm(d->h) + L" cm high.").c_str());
        for (auto p : kPresets) SendDlgItemMessageW(h, IDC_PP_PRESET, CB_ADDSTRING, 0, (LPARAM)p);
        SendDlgItemMessageW(h, IDC_PP_PRESET, CB_SETCURSEL, 0, 0);
        put(d->b);
        AutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_PP_PRESET && HIWORD(w) == CBN_SELCHANGE) {
            int i = (int)SendDlgItemMessageW(h, IDC_PP_PRESET, CB_GETCURSEL, 0, 0);
            Box b = Preset(i, d->b, d->w, d->h);
            put(i >= 1 && i <= 9 && i != 2 ? Inside(b, d->b, g_keepForm) : b);
            return TRUE;
        }
        if (HIWORD(w) == EN_CHANGE && d && d->ready) { SendDlgItemMessageW(h, IDC_PP_PRESET, CB_SETCURSEL, 0, 0); return TRUE; }
        if (LOWORD(w) == IDOK) {
            double v[4], was[] = {d->b.x, d->b.y, d->b.w, d->b.h};
            for (int i = 0; i < 4; ++i) {
                std::wstring t = ItemText(h, ids[i]);
                for (auto& c : t) if (c == L',') c = L'.';
                wchar_t* e = nullptr;
                v[i] = wcstod(t.c_str(), &e) * kCm;
                if (e == t.c_str() || std::fabs(v[i]) > 400 * kCm || (i > 1 && v[i] <= 0)) {
                    MessageBoxW(h, i > 1 ? L"The width and height are numbers above 0, in centimetres." : L"This is a number of centimetres.", L"Place and Size", MB_ICONEXCLAMATION);
                    SetFocus(GetDlgItem(h, ids[i]));
                    return TRUE;
                }
                if (Cm(v[i]) == Cm(was[i])) v[i] = was[i];  // not rounded when it was left as it is
            }
            d->b.x = v[0];
            d->b.y = v[1];
            d->b.w = v[2];
            d->b.h = v[3];
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

static INT_PTR CALLBACK TableProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (int*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_INITDIALOG) {
        SetWindowLongPtrW(h, DWLP_USER, l);
        d = (int*)l;
        SetDlgItemInt(h, IDC_PT_ROWS, d[0], FALSE);
        SetDlgItemInt(h, IDC_PT_COLS, d[1], FALSE);
        SendDlgItemMessageW(h, IDC_PT_ROWS, EM_SETSEL, 0, -1);
        AutoCancel(h);
        return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) { d[0] = GetDlgItemInt(h, IDC_PT_ROWS, nullptr, FALSE); d[1] = GetDlgItemInt(h, IDC_PT_COLS, nullptr, FALSE); EndDialog(h, IDOK); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}
static INT_PTR CALLBACK FromTextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) { SetWindowLongPtrW(h, DWLP_USER, l); SendDlgItemMessageW(h, IDC_PX_TEXT, EM_SETLIMITTEXT, 1000000, 0); AutoCancel(h); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) { *(std::wstring*)GetWindowLongPtrW(h, DWLP_USER) = ItemText(h, IDC_PX_TEXT); EndDialog(h, IDOK); return TRUE; }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}

// ---------------------------------------------------------------- slides
static std::string LayoutFor(int s) {  // of a new slide after this one
    auto v = g_deck.Layouts(s);
    std::string now = g_deck.Count() ? g_deck.LayoutPart(s) : "", type;
    for (auto& l : v) if (_stricmp(l.part.c_str(), now.c_str()) == 0) type = l.type;
    if (now.empty() || type == "title" || type == "secHead" || type.empty()) for (auto& l : v) if (l.type == "obj") return l.part;
    if (!now.empty()) return now;
    return v.empty() ? "" : v[0].part;
}
static void AddSlideAt(int at, const std::string& layout) {
    std::wstring name;
    for (auto& l : g_deck.Layouts(g_s)) if (l.part == layout) name = l.name;
    if (!Change(L"new slide", [&] { std::wstring no = g_deck.AddSlide(at, layout); if (no.empty()) { g_s = at; g_o = 0; g_r = g_c = -1; } return no; })) return;
    // straight into the first box, to type the title
    if (g_o != kNotes && g_deck.CanType(Here())) GoToText(); else FocusOn(g_objList);
    Say(L"Slide " + std::to_wstring(at + 1) + L", new, " + name + L". " + Own(ObjectLine()));
}
static void NewSlide(bool ask) {
    auto v = g_deck.Layouts(g_s);
    std::string layout = LayoutFor(g_s);
    if (ask) {
        std::vector<std::wstring> n;
        int at = 0;
        for (auto& l : v) { if (l.part == layout) at = (int)n.size(); n.push_back(l.name); }
        int k = Pick(L"New Slide", L"&Layout:", n, at);
        if (k < 0) return;
        layout = v[k].part;
    }
    AddSlideAt(g_s + 1, layout);
}
static void ChangeLayout() {
    auto v = g_deck.Layouts(g_s);
    std::vector<std::wstring> n;
    int at = 0;
    std::string now = g_deck.LayoutPart(g_s);
    for (auto& l : v) { if (_stricmp(l.part.c_str(), now.c_str()) == 0) at = (int)n.size(); n.push_back(l.name); }
    int k = Pick(L"Change Layout", L"&Layout of slide " + std::to_wstring(g_s + 1) + L":", n, at);
    if (k < 0) return;
    if (Change(L"layout", [&] {
            std::wstring no = g_deck.SetLayout(g_s, v[k].part);
            if (no.empty()) for (size_t i = 0; i < g_deck.Objects(g_s).size(); ++i) Fit(g_deck, {g_s, (int)i});
            return no;
        })) Say(L"Layout: " + n[k] + L". " + Many((int)g_deck.Objects(g_s).size(), L"object", L"objects") + L" on the slide.");
}
static void DeleteSlideNow() {
    if (g_deck.Count() < 2) { Refuse(L"This is the only slide. A presentation has at least one."); return; }
    std::wstring name = SlideName(g_s);
    if (Change(L"deleting slide " + std::to_wstring(g_s + 1), [&] { std::wstring no = g_deck.DeleteSlide(g_s); g_o = 0; return no; })) {
        if (InText() && !g_deck.CanType(Here())) FocusOn(g_objList);
        Say(L"Deleted slide " + name + L". " + (InSlides() ? Own(L"Now " + SlideName(g_s)) : L"Now " + SlideName(g_s)));
    }
}
static void MoveSlideNow(bool later) {
    int to = g_s + (later ? 1 : -1);
    if (to < 0 || to >= g_deck.Count()) { Say(later ? L"It is the last slide already." : L"It is the first slide already."); return; }
    std::wstring sec = g_deck.Section(g_s);
    if (Change(L"moving a slide", [&] { std::wstring no = g_deck.MoveSlide(g_s, to); g_s = to; return no; })) {
        std::wstring t = g_deck.Title(to), now = g_deck.Section(to);
        Say(L"Moved to place " + std::to_wstring(to + 1) + L" of " + std::to_wstring(g_deck.Count()) + (t.empty() ? L"" : Own(L", " + t)) + (now != sec && !now.empty() ? L", in the section " + now : L""));
    }
}
static void FromText() {
    std::wstring t;
    if (!TestInput(t) && Dialog(IDD_PTEXT, FromTextProc, (LPARAM)&t) != IDOK) return;
    struct NewOne { std::wstring title, text; std::vector<int> level; };
    std::vector<NewOne> v;
    bool gap = true;
    std::wstring line;
    for (size_t i = 0; i <= t.size(); ++i) {
        if (i < t.size() && t[i] != L'\n') { if (t[i] != L'\r') line += t[i]; continue; }
        int lvl = 0;
        size_t p = 0;
        while (p < line.size() && (line[p] == L' ' || line[p] == L'\t' || line[p] == L'-' || line[p] == L'\x2022')) { if (line[p] == L'-' || line[p] == L'\t') ++lvl; ++p; }
        std::wstring x = line.substr(p);
        while (!x.empty() && iswspace(x.back())) x.pop_back();
        line.clear();
        if (x.empty()) { gap = true; continue; }
        if (gap) { v.push_back({x, L"", {}}); gap = false; continue; }
        v.back().text += (v.back().level.empty() ? L"" : L"\n") + x;
        v.back().level.push_back(std::min(lvl, 4));
    }
    if (v.empty()) { Say(L"No text, so no slides."); return; }
    std::string with, only;
    for (auto& l : g_deck.Layouts(g_s)) { if (l.type == "obj") with = l.part; if (l.type == "titleOnly") only = l.part; }
    if (with.empty()) with = LayoutFor(g_s);
    int at = g_s + 1;
    if (Change(L"slides from text", [&] {
            for (auto& n : v) {
                std::wstring no = g_deck.AddSlide(at, n.text.empty() && !only.empty() ? only : with);
                if (!no.empty()) return no;
                auto o = g_deck.Objects(at);
                int title = -1, body = -1;
                for (size_t i = 0; i < o.size(); ++i) { if (o[i].IsTitle() && title < 0) title = (int)i; else if (o[i].kind == OB_TEXT && body < 0 && !o[i].IsFooter() && o[i].ph != "pic") body = (int)i; }
                if (title >= 0) { g_deck.Replace({at, title}, 0, 0, n.title); Fit(g_deck, {at, title}); }
                if (body >= 0 && !n.text.empty()) {
                    TextAt b{at, body};
                    g_deck.Replace(b, 0, 0, n.text);
                    g_deck.FormatParas(b, 0, n.text.size(), [&](Node& p, int k) { if (k < (int)n.level.size() && n.level[k]) p.Set("lvl", std::to_string(n.level[k])); });
                    Fit(g_deck, b);
                }
                ++at;
            }
            g_s = g_s + 1;
            g_o = 0;
            return std::wstring();
        })) { FocusOn(g_slideList); Say(Many((int)v.size(), L"slide", L"slides") + L" added. " + Own(SlideName(g_s))); }
}
static void SlideTransition() {
    static const struct { const wchar_t* n; const char* k; } t[] = {{L"None", ""}, {L"Fade", "fade"}, {L"Push", "push"}, {L"Wipe", "wipe"}, {L"Cut", "cut"}, {L"Split", "split"}, {L"Cover", "cover"}, {L"Dissolve", "dissolve"}};
    std::vector<std::wstring> v;
    std::wstring now = g_deck.Transition(g_s);
    int at = 0;
    for (auto& x : t) { if (now == x.n) at = (int)v.size(); v.push_back(std::wstring(x.n) + L", this slide"); }
    for (auto& x : t) v.push_back(std::wstring(x.n) + L", all slides");
    int k = Pick(L"Transition", L"How the slide &comes in:", v, at);
    if (k < 0) return;
    int n = (int)(sizeof(t) / sizeof(t[0]));
    if (Change(L"transition", [&] { for (int s = 0; s < g_deck.Count(); ++s) if (k >= n || s == g_s) g_deck.SetTransition(s, t[k % n].k); return std::wstring(); })) Say(L"Transition: " + v[k]);
}
static const struct { const wchar_t* n; const char* rgb; } kColors[] = {{L"Black", "000000"}, {L"White", "FFFFFF"}, {L"Red", "FF0000"}, {L"Dark red", "C00000"}, {L"Orange", "ED7D31"}, {L"Yellow", "FFFF00"}, {L"Green", "00B050"}, {L"Dark green", "006400"},
    {L"Light blue", "00B0F0"}, {L"Blue", "0070C0"}, {L"Dark blue", "002060"}, {L"Purple", "7030A0"}, {L"Brown", "7B3F00"}, {L"Gray", "808080"}, {L"Dark gray", "404040"}, {L"Light gray", "D9D9D9"}, {L"Cream", "FFF8E7"}};
static bool PickColor(const std::wstring& title, const wchar_t* none, std::string& rgb) {
    std::vector<std::wstring> v{none};
    for (auto& c : kColors) v.push_back(c.n);
    v.push_back(L"Another, by its number...");
    int k = Pick(title, L"&Color:", v, 0);
    if (k < 0) return false;
    if (k == 0) { rgb.clear(); return true; }
    if (k <= (int)(sizeof(kColors) / sizeof(kColors[0]))) { rgb = kColors[k - 1].rgb; return true; }
    std::wstring t;
    if (!AskText(title, L"&Six signs from 0 to 9 and A to F, for example 1F4E79:", t)) return false;
    if (!t.empty() && t[0] == L'#') t.erase(0, 1);
    if (t.size() != 6 || t.find_first_not_of(L"0123456789abcdefABCDEF") != std::wstring::npos) { Refuse(L"This is not the number of a color."); return false; }
    rgb = WideToUtf8(t);
    for (auto& c : rgb) c = (char)toupper((unsigned char)c);
    return true;
}
static void Background() {
    std::string rgb;
    if (!PickColor(L"Background Color of This Slide", L"The design's own", rgb)) return;
    if (Change(L"background color", [&] { return g_deck.SetBackground(g_s, rgb); })) Say(rgb.empty() ? L"The background is the one of the design." : L"Background " + Utf8ToWide(Deck::ColorName(rgb)));
}
static void FillColor() {
    pp::Obj o;
    if (!NowObject(o)) return;
    if (o.kind != OB_TEXT || o.IsFooter()) { Say(L"Only a shape or a text box has a color of its own."); return; }
    std::string rgb;
    if (!PickColor(L"Color of This " + g_deck.KindName(o), L"No color, see-through", rgb)) return;
    if (Change(L"color of the shape", [&] { return g_deck.SetFill(g_s, g_o, rgb); }, true)) Say(rgb.empty() ? L"No color, see-through" : L"Now " + Utf8ToWide(Deck::ColorName(rgb)));
}
struct FootData { Deck::Feet f; bool notFirst = false, all = true; };
static INT_PTR CALLBACK FootProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (FootData*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_INITDIALOG) {
        d = (FootData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        CheckDlgButton(h, IDC_FT_NUMBER, d->f.number);
        CheckDlgButton(h, IDC_FT_DATE, d->f.date);
        SetDlgItemTextW(h, IDC_FT_TEXT, d->f.text.c_str());
        CheckDlgButton(h, IDC_FT_FIRST, d->notFirst);
        CheckDlgButton(h, IDC_FT_ALL, d->all);
        AutoCancel(h);
        return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDOK) {
        d->f.number = IsDlgButtonChecked(h, IDC_FT_NUMBER);
        d->f.date = IsDlgButtonChecked(h, IDC_FT_DATE);
        d->f.text = ItemText(h, IDC_FT_TEXT);
        d->notFirst = IsDlgButtonChecked(h, IDC_FT_FIRST);
        d->all = IsDlgButtonChecked(h, IDC_FT_ALL);
        EndDialog(h, IDOK);
        return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}
static void Footers() {
    FootData d;
    int from = g_s == 0 && g_deck.Count() > 1 ? 1 : g_s;  // the first slide may be without
    d.f = g_deck.FeetOf(from);
    if (from != g_s) { auto a = g_deck.FeetOf(0); bool any = d.f.number || d.f.date || !d.f.text.empty(); d.notFirst = any && !a.number && !a.date && a.text.empty(); if (!any) d.f = a; }
    std::wstring t;
    if (TestInput(t)) {
        d.f = Deck::Feet();
        d.f.number = t.find(L"number") != std::wstring::npos;
        d.f.date = t.find(L"date") != std::wstring::npos;
        d.notFirst = t.find(L"notfirst") != std::wstring::npos;
        d.all = t.find(L"here") == std::wstring::npos;
        size_t k = t.find(L"text=");
        if (k != std::wstring::npos) d.f.text = t.substr(k + 5);
    } else if (Dialog(IDD_PFOOT, FootProc, (LPARAM)&d) != IDOK) return;
    while (!d.f.text.empty() && iswspace(d.f.text.back())) d.f.text.pop_back();
    int n = 0;
    if (!Change(L"slide numbers and footer", [&] {
            for (int s = 0; s < g_deck.Count(); ++s) {
                if (!d.all && s != g_s) continue;
                std::wstring no = g_deck.SetFeet(s, d.all && d.notFirst && s == 0 ? Deck::Feet() : d.f);
                if (!no.empty()) return no;
                ++n;
            }
            return std::wstring();
        })) return;
    std::wstring w;
    auto add = [&](const std::wstring& x) { w += (w.empty() ? L"" : L", ") + x; };
    if (d.f.number) add(L"slide numbers");
    if (d.f.date) add(L"the date");
    if (!d.f.text.empty()) add(L"the text " + d.f.text);
    std::wstring where = !d.all ? L" on this slide" : d.notFirst ? L" on all slides but the first" : L" on all slides";
    Say(w.empty() ? L"No numbers, date or footer" + where : L"Now " + w + where);
}
static void Colors() {
    std::vector<std::wstring> v;
    for (int i = 0; i < kSchemeCount; ++i) v.push_back(kSchemes[i].name);
    int k = Pick(L"Colors of the Presentation", L"&Colors for all slides:", v, 0);
    if (k < 0) return;
    if (Change(L"colors of the presentation", [&] { return g_deck.SetScheme(g_s, kSchemes[k]); })) Say(L"Colors: " + v[k]);
}

// ---------------------------------------------------------------- objects
static int EmptyPlace(std::initializer_list<const char*> kinds) {  // an empty placeholder that can take it: the chosen one first
    auto v = g_deck.Objects(g_s);
    auto good = [&](int i) {
        const pp::Obj& o = v[i];
        if (!o.isPh || o.kind != OB_TEXT || o.IsTitle() || o.IsFooter() || o.depth || !PlainText(o.node->Kid("p:txBody")).empty()) return false;
        for (auto k : kinds) if (o.ph == k) return true;
        return false;
    };
    if (g_o >= 0 && g_o < (int)v.size() && good(g_o)) return g_o;
    for (size_t i = 0; i < v.size(); ++i) if (good((int)i)) return (int)i;
    return -1;
}
static std::wstring LiesOn(int obj);
static void Inserted(const std::wstring& what, bool type) {
    if (type && g_deck.CanType(Here())) GoToText(); else FocusOn(g_objList);
    Say(what + L" inserted. " + (type && g_r >= 0 ? L"Row 1, column 1" : Own(ObjectLine())) + LiesOn(g_o));
}
static std::vector<Box> Taken(int but = -1) {  // places of the other objects; an empty placeholder is not seen and takes none
    std::vector<Box> v;
    auto o = g_deck.Objects(g_s);
    for (int i = 0; i < (int)o.size(); ++i) {
        if (i == but || o[i].IsFooter() || o[i].depth || g_deck.Decorative(o[i]) || (o[i].isPh && o[i].kind == OB_TEXT && !o[i].IsTitle() && PlainText(o[i].node->Kid("p:txBody")).empty())) continue;
        Box b = g_deck.Place(g_s, o[i]);
        if (b.ok) v.push_back(b);
    }
    return v;
}
static bool Meets(const std::vector<Box>& v, const Box& b) {
    for (auto& u : v) if (b.x < u.x + u.w - 20000 && u.x < b.x + b.w - 20000 && b.y < u.y + u.h - 20000 && u.y < b.y + b.h - 20000) return true;
    return false;
}
// A place for something new: under what is there, or anywhere where nothing is, a little smaller if it has to be.
static Box FreeBox(double w, double h, bool form = false, int but = -1) {
    double sw, sh, low = 0;
    g_deck.Size(sw, sh);
    auto used = Taken(but);
    for (auto& u : used) low = std::max(low, u.y + u.h);
    Box b;
    b.w = std::min(w, sw * 0.9);
    b.h = h;
    b.x = sw * 0.069;
    b.y = low + 100000;
    b.ok = true;
    if (b.y + h < sh * 0.95) return b;
    for (double part : {1.0, 0.75, 0.55, 0.4}) {
        Box t = b;
        t.w = b.w * part;
        if (form) t.h = b.h * part;
        for (t.y = sh * 0.05; t.y + t.h < sh * 0.96; t.y += sh * 0.05) for (t.x = sw * 0.05; t.x + t.w <= sw * 0.96; t.x += sw * 0.05) if (!Meets(used, t)) return t;
    }
    b.x = (sw - b.w) / 2;
    b.y = std::max(0.0, (sh - h) / 2);
    return b;
}
static void Settle(int obj, bool form) {  // a new object that lies on others goes where there is room
    Box b = g_deck.Place(g_s, g_deck.Objects(g_s)[obj]);
    if (!b.ok || !Meets(Taken(obj), b)) return;
    Box t = FreeBox(b.w, b.h, form, obj);
    if (!Meets(Taken(obj), t)) g_deck.SetPlace(g_s, obj, t);
}
static std::wstring LiesOn(int obj) {
    Box b = g_deck.Place(g_s, g_deck.Objects(g_s)[obj]);
    return b.ok && Meets(Taken(obj), b) ? L". It lies on other objects. Ctrl+Shift+G changes its place" : L"";
}
static void InsertTextBox() {
    if (Change(L"text box", [&] { double w, h; g_deck.Size(w, h); g_o = g_deck.AddText(g_s, FreeBox(w * 0.862, 461665)); g_r = g_c = -1; return std::wstring(); })) Inserted(L"Text box", true);
}
static void InsertShape() {
    static const struct { const wchar_t* n; const char* k; } t[] = {{L"Rectangle", "rect"}, {L"Rounded rectangle", "roundRect"}, {L"Oval", "ellipse"}, {L"Triangle", "triangle"}, {L"Diamond", "diamond"}, {L"Hexagon", "hexagon"},
        {L"Right arrow", "rightArrow"}, {L"Left arrow", "leftArrow"}, {L"Up arrow", "upArrow"}, {L"Down arrow", "downArrow"}, {L"Star", "star5"}, {L"Speech bubble", "wedgeRoundRectCallout"}};
    std::vector<std::wstring> v;
    for (auto& x : t) v.push_back(x.n);
    int k = Pick(L"Insert Shape", L"&Shape:", v, 0);
    if (k < 0) return;
    if (Change(L"shape", [&] { g_o = g_deck.AddText(g_s, FreeBox(3600000, 1440000), t[k].k); g_r = g_c = -1; return std::wstring(); })) Inserted(v[k], true);
}
static bool ReadBytes(const std::wstring& path, std::string& out) { return ReadWhole(path, out) && out.size() < 200u * 1024 * 1024; }
static void PutPicture(const std::string& data, bool ask) {
    std::string ext;
    int w = 0, h = 0;
    if (!PictureSize(data, ext, w, h)) { Refuse(L"This is not a picture that PowerPoint can show. Use a PNG, JPEG, GIF, BMP or TIFF file."); return; }
    std::wstring alt;
    bool decor = false;
    if (ask && !AskAlt(alt, decor)) return;
    int fill = EmptyPlace({"pic", "obj", "clipArt"});
    if (Change(L"picture", [&] {
            std::wstring err;
            int n = g_deck.AddPicture(g_s, data, ext, w, h, alt, fill, err);
            if (n < 0) return err.empty() ? std::wstring(L"The picture could not be put in.") : err;
            g_o = n;
            if (decor) g_deck.SetAlt(g_s, n, L"", true);
            if (fill < 0) Settle(n, true);
            return std::wstring();
        })) Inserted(L"Picture", false);
}
static void InsertPicture() {
    std::string data, ext;
    int w, h;
    g_afterDialog = true;
    if (AskPicture(g_slideWin, data, ext, w, h)) PutPicture(data, true);
}
static void InsertTable() {
    int z[2] = {3, 3};
    std::wstring t;
    if (TestInput(t)) swscanf(t.c_str(), L"%d x %d", &z[0], &z[1]);
    else if (Dialog(IDD_PTABLE, TableProc, (LPARAM)z) != IDOK) return;
    if (z[0] < 1 || z[1] < 1 || z[0] > 75 || z[1] > 25) { Refuse(L"A table has 1 to 75 rows and 1 to 25 columns."); return; }
    int fill = EmptyPlace({"tbl", "obj"});
    if (Change(L"table", [&] { g_o = g_deck.AddTable(g_s, z[0], z[1], fill); g_r = g_c = 0; if (fill < 0) Settle(g_o, false); return std::wstring(); })) Inserted(L"Table, " + Many(z[0], L"row", L"rows") + L", " + Many(z[1], L"column", L"columns") + L",", true);
}
// The chart with a small workbook in it, so that PowerPoint can change its data.
static bool ChartBook(const Chart& c, std::string& xml, std::string& book) {
    xl::Workbook w;
    w.New();
    std::wstring note;
    auto text = [&](int r, int col, const std::wstring& t) { w.Enter(0, r, col, L"'" + t, note); };
    auto number = [&](int r, int col, double v) { wchar_t b[60]; swprintf(b, 60, L"%.15g", v); w.Enter(0, r, col, b, note); };
    w.Begin(L"");
    for (size_t i = 0; i < c.cats.size(); ++i) { wchar_t* e = nullptr; double v = wcstod(c.cats[i].c_str(), &e); if (c.type == CT_SCATTER) number((int)i + 1, 0, e != c.cats[i].c_str() ? v : (double)i + 1); else text((int)i + 1, 0, c.cats[i]); }
    for (size_t j = 0; j < c.series.size(); ++j) { text(0, (int)j + 1, c.series[j].name); for (size_t i = 0; i < c.series[j].vals.size(); ++i) number((int)i + 1, (int)j + 1, c.series[j].vals[i]); }
    w.End();
    wchar_t dir[MAX_PATH] = L"", file[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, dir);
    if (!GetTempFileNameW(dir, L"acs", 0, file)) return false;
    std::wstring err, name = std::wstring(file) + L".xlsx";
    bool ok = w.Save(name, err) && ReadBytes(name, book);
    DeleteFileW(name.c_str());
    DeleteFileW(file);
    std::string sheet = "'" + WideToUtf8(w.sheets[0].name) + "'!", last = std::to_string(c.cats.size() + 1);
    ChartRefs refs;
    refs.cats = sheet + "$A$2:$A$" + last;
    for (size_t j = 0; j < c.series.size(); ++j) {
        std::string col = WideToUtf8(xl::ColName((int)j + 1));
        refs.names.push_back(sheet + "$" + col + "$1");
        refs.vals.push_back(sheet + "$" + col + "$2:$" + col + "$" + last);
    }
    xml = ChartXmlFor(c, refs);
    return ok && !xml.empty();
}
static void InsertChart() {
    Chart c;
    pp::Obj o;
    if (NowObject(o) && o.kind == OB_TABLE) {  // from the table, when one is chosen
        pp::Table t = g_deck.TableOf(o);
        auto at = [&](int r, int k) { return t.cells[r][k].node ? OneLine(PlainText(t.cells[r][k].node->Kid("a:txBody"))) : L""; };
        std::vector<Chart::Series> v;
        for (int k = 1; k < t.cols; ++k) {
            Chart::Series s;
            s.name = at(0, k);
            bool any = false;
            for (int r = 1; r < t.rows; ++r) { std::wstring x = at(r, k), y; for (wchar_t q : x) if (iswdigit(q) || q == L'.' || q == L'-') y += q; wchar_t* e = nullptr; double n = wcstod(y.c_str(), &e); if (e != y.c_str()) any = true; else n = 0; s.vals.push_back(n); }
            if (any) v.push_back(s);
        }
        if (!v.empty() && t.rows > 1) { c.series = v; for (int r = 1; r < t.rows; ++r) c.cats.push_back(at(r, 0)); }
    }
    if (c.series.empty()) { c.cats = {L"2024", L"2025", L"2026"}; c.series = {{L"Students", {10, 20, 30}}}; }
    g_afterDialog = true;
    if (!ChartDialog(L"Insert Chart", c, g_slideWin)) return;
    std::string xml, book;
    if (!ChartBook(c, xml, book)) { Refuse(L"The chart could not be made."); return; }
    int fill = EmptyPlace({"chart", "obj"});
    if (Change(L"chart", [&] { g_o = g_deck.AddChart(g_s, xml, book, L"", fill); g_r = g_c = -1; if (fill < 0) Settle(g_o, true); return std::wstring(); })) Inserted(L"Chart", false);
}
static void EditChart() {
    pp::Obj o;
    Chart c;
    if (!NowObject(o) || o.kind != OB_CHART) { Say(L"Choose a chart in the list of objects first."); return; }
    if (!g_deck.ChartData(g_s, o, c)) { Refuse(L"This kind of chart cannot be read here. It stays in the file as it is."); return; }
    if (c.series.empty()) c.series.push_back({L"Series 1", {}});
    g_afterDialog = true;
    if (!ChartDialog(L"Chart Data", c, g_slideWin)) return;
    std::string xml, book;
    if (!ChartBook(c, xml, book)) { Refuse(L"The chart could not be changed."); return; }
    if (Change(L"chart data", [&] { return g_deck.SetChart(g_s, g_o, c, xml, book); }, true)) Say(L"Chart changed. " + ChartShortDescription(c));
}

// ---- comments
static std::wstring RemarkWords(const pp::Remark& r) {
    return std::wstring(r.answer ? L"Answer" : L"Comment") + (r.who.empty() ? L"" : L" by " + r.who) + (r.when.empty() ? L"" : L", " + r.when) + L": " + OneLine(r.text);
}
static void NewComment() {
    std::wstring t;
    g_afterDialog = true;
    if (!AskLong(L"New Comment", L"&Comment on slide " + std::to_wstring(g_s + 1) + L":", t, g_slideWin)) return;
    while (!t.empty() && iswspace(t.back())) t.pop_back();
    if (t.empty()) return;
    std::wstring who = CommentName(g_slideWin);
    if (who.empty()) return;
    if (Change(L"comment", [&] { return g_deck.AddRemark(g_s, who, t); }, true)) Say(L"Comment added to slide " + std::to_wstring(g_s + 1) + L".");
}
static void CommentsList() {
    std::vector<std::wstring> items;
    std::vector<std::pair<int, int>> at;
    int now = 0;
    for (int s = 0; s < g_deck.Count(); ++s) {
        auto v = g_deck.Remarks(s);
        if (s == g_s) now = (int)items.size();
        for (size_t i = 0; i < v.size(); ++i) { items.push_back(L"Slide " + std::to_wstring(s + 1) + L". " + RemarkWords(v[i])); at.push_back({s, (int)i}); }
    }
    if (items.empty()) { Say(L"The presentation has no comments. Shift+F2 writes one."); return; }
    int k = Pick(L"Comments", L"&Comments of all slides:", items, std::min(now, (int)items.size() - 1));
    if (k < 0) return;
    pp::Remark r = g_deck.Remarks(at[k].first)[at[k].second];
    int what = Pick(L"Comment", L"&" + items[k].substr(0, 200) + L":", {L"Go to its slide", L"Read it", L"Change it", L"Delete it"}, 0);
    if (what < 0) return;
    if (what == 1) { Show(L"Comment", RemarkWords(r) + L"\r\n\r\n" + ToBox(r.text)); return; }
    GoToObject(at[k].first, 0);
    if (what == 0) { FocusOn(g_slideList); return; }
    if (what == 2) {
        std::wstring t = r.text;
        g_afterDialog = true;
        if (r.modern) { Refuse(L"This comment is of the newer kind. Only PowerPoint can change it."); return; }
        if (!AskLong(L"Change Comment", L"&Comment:", t, g_slideWin) || t == r.text) return;
        if (Change(L"comment", [&] { return g_deck.SetRemark(at[k].first, at[k].second, t); }, true)) Say(L"Comment changed.");
    } else if (Change(L"deleting a comment", [&] { return g_deck.DeleteRemark(at[k].first, at[k].second); }, true)) Say(L"Comment deleted.");
}

// ---- one after another in the slide show
static void Appear() {
    pp::Obj o;
    if (!NowObject(o)) { Say(L"Choose an object in the list first, for example the text with the points."); return; }
    int now = g_deck.AppearOf(g_s, o);
    std::vector<std::wstring> v = {L"There from the start", L"The whole object on a press of the space bar"};
    if (o.kind == OB_TEXT && !o.IsTitle()) v.push_back(L"Each point on its own press");
    int k = Pick(L"Appear One After Another", L"&When does this object appear in the slide show?", v, std::min(now, (int)v.size() - 1));
    if (k < 0 || k == now) return;
    if (!Change(L"appearing", [&] { return g_deck.SetAppear(g_s, g_o, k); }, true)) return;
    size_t n = g_deck.Steps(g_s).size();
    Say(k ? std::wstring(k == 1 ? L"It appears on a press." : L"Each point appears on its own press.") + L" The slide has " + Many((int)n - 1, L"press", L"presses") + L"." : L"It is there from the start.");
}

static void PrintDeck() {
    int k = Pick(L"Print", L"&What to print:", {L"Slides, one on a page", L"Slides with their speaker notes", L"2 slides on a page", L"6 slides on a page", L"Only the text, as an outline"}, 0);
    if (k < 0) return;
    static const int kinds[] = {HO_SLIDES, HO_NOTES, HO_TWO, HO_SIX, HO_OUTLINE};
    bool hidden = false, any = false;
    for (int i = 0; i < g_deck.Count(); ++i) any |= g_deck.Hidden(i);
    if (any) { int r = Ask(L"Print the hidden slides too?", MB_YESNOCANCEL | MB_ICONQUESTION); if (r == IDCANCEL) return; hidden = r == IDYES; }
    g_afterDialog = true;
    StartPrint(g_slideWin, DeckJob(g_deck, kinds[k], hidden, g_opt));
}

static void InsertLink() {
    size_t a, b, x, y;
    if (!g_deck.CanType(Here())) { Say(L"Choose a text first."); return; }
    Selection(a, b);
    bool text = InText();
    std::wstring now = g_deck.LinkAt(Here(), text ? a : 0, x, y), url = now;
    if (!now.empty() && a == b) { a = x; b = y; }
    if (!text && now.empty()) { a = 0; b = g_model.size(); }
    if (a == b && now.empty()) { Say(L"Select the words for the link first, or go to the list of objects for the whole text."); return; }
    if (!AskText(L"Link", L"&Address, or for example slide 3. Leave it empty to take the link off:", url)) return;
    while (!url.empty() && iswspace(url.back())) url.pop_back();
    while (!url.empty() && iswspace(url[0])) url.erase(0, 1);
    if (url == now) return;
    if (Change(L"link", [&] { return g_deck.SetLink(Here(), a, b, url); }, true)) Say(url.empty() ? L"Link taken off." : L"Link to " + url);
}
static void Describe() {
    pp::Obj o;
    if (!NowObject(o)) { Say(L"Choose an object in the list first."); return; }
    std::wstring t = g_deck.Alt(o);
    bool decor = g_deck.Decorative(o);
    if (!AskAlt(t, decor)) return;
    if (Change(L"description", [&] { g_deck.SetAlt(g_s, g_o, t, decor); return std::wstring(); }, true)) {
        if (t.empty()) Say(decor ? L"Marked as decoration." : L"No description.");
        else Say(Own(L"Description: " + t));
    }
}
static std::wstring PlaceWords(const Box& b) {
    double w, h;
    g_deck.Size(w, h);
    double x = b.x + b.w / 2, y = b.y + b.h / 2;
    std::wstring s = b.w > w * 0.75 && b.h > h * 0.75 ? L"over the whole slide" : (y < h / 3 ? L"at the top" : y > h * 2 / 3 ? L"at the bottom" : L"in the middle") + std::wstring(b.w > w * 0.75 ? L", over the full width" : x < w * 0.4 ? L", left" : x > w * 0.6 ? L", right" : L", center");
    return s + L"; " + Cm(b.x) + L" cm from the left, " + Cm(b.y) + L" from the top, " + Cm(b.w) + L" wide, " + Cm(b.h) + L" high";
}
static void PlaceObject() {
    pp::Obj o;
    if (!NowObject(o)) { Say(L"Choose an object in the list first."); return; }
    PlaceData d{g_deck.Place(g_s, o), 0, 0, false};
    g_deck.Size(d.w, d.h);
    g_keepForm = o.kind == OB_PICTURE || o.kind == OB_VIDEO;
    std::wstring t;
    if (TestInput(t)) { for (int i = 0; i < 14; ++i) if (t == kPresets[i]) d.b = i >= 1 && i <= 9 && i != 2 ? Inside(Preset(i, d.b, d.w, d.h), d.b, g_keepForm) : Preset(i, d.b, d.w, d.h); }
    else if (Dialog(IDD_PPLACE, PlaceProc, (LPARAM)&d) != IDOK) return;
    if (Change(L"place and size", [&] { std::wstring no = g_deck.SetPlace(g_s, g_o, d.b); if (no.empty()) Fit(g_deck, {g_s, g_o}); return no; }, true)) { NowObject(o); Say(PlaceWords(g_deck.Place(g_s, o))); }
}
static void DeleteObjectNow() {
    pp::Obj o;
    if (g_o == kNotes) {
        if (g_deck.Notes(g_s).empty()) { Say(L"The notes are empty."); return; }
        if (Change(L"deleting the notes", [&] { return g_deck.Replace({g_s, kNotes}, 0, g_deck.Notes(g_s).size(), L""); })) Say(L"Notes deleted.");
        return;
    }
    if (!NowObject(o)) return;
    std::wstring name = g_deck.ObjWords(g_s, o, false);
    int fx = g_deck.EffectsOf(g_s, o);
    if (Change(L"deleting an object", [&] { return g_deck.DeleteObject(g_s, g_o); })) {
        FocusOn(g_objList);
        Say(L"Deleted " + name + (fx ? L", with its " + Many(fx, L"effect", L"effects") : L"") + L". " + Own(L"Now " + ObjectLine()));
    }
}
static void MoveObjectNow(bool later) {
    pp::Obj o;
    if (!NowObject(o)) { Say(L"The notes stay last."); return; }
    int now = g_o;
    EndTyping();
    g_deck.Begin(L"moving an object", Spot());
    std::wstring no = g_deck.MoveObject(g_s, g_o, later, now);
    if (!no.empty()) g_deck.Cancel(); else { g_o = now; g_deck.End(Spot()); }
    if (!no.empty()) Say(no);
    else {
        Refresh(true);
        Say(L"Moved " + std::wstring(later ? L"later" : L"earlier") + L". " + Own(ObjectLine()));
    }
}
static void MoveParagraph(bool later) {
    size_t a, b;
    Selection(a, b);
    size_t s = a ? g_model.rfind(L'\n', a - 1) : std::wstring::npos, e = g_model.find(L'\n', a);
    s = s == std::wstring::npos ? 0 : s + 1;
    if (e == std::wstring::npos) e = g_model.size();
    if (later ? e == g_model.size() : s == 0) { Say(later ? L"It is the last paragraph already." : L"It is the first paragraph already."); return; }
    size_t caret = a - s, other;
    // the whole a:p elements change places, so format and level go with them
    int n = (int)std::count(g_model.begin(), g_model.begin() + s, L'\n');
    if (later) { size_t e2 = g_model.find(L'\n', e + 1); other = s + ((e2 == std::wstring::npos ? g_model.size() : e2) - e); }
    else { size_t s2 = s >= 2 ? g_model.rfind(L'\n', s - 2) : std::wstring::npos; other = s2 == std::wstring::npos ? 0 : s2 + 1; }
    if (Change(L"moving a paragraph", [&] { return g_deck.SwapParas(Here(), later ? n : n - 1); }, true)) { Select(other + caret, other + caret); SayParagraph(later ? L"Moved down: " : L"Moved up: "); }
}

// ---------------------------------------------------------------- format
static bool Range(size_t& a, size_t& b, std::wstring& name) {  // what a format command acts on
    if (!g_deck.CanType(Here())) { Say(L"Choose a text first."); return false; }
    pp::Obj o;
    if (InText()) { Selection(a, b); name = L"Selected text"; return true; }
    if (InSlides()) { Say(L"Go to the objects of the slide first."); return false; }
    if (NowObject(o) && o.kind == OB_TABLE) { Say(L"Go into a cell of the table first, with Enter."); return false; }
    a = 0;
    b = g_model.size();
    name = g_o == kNotes ? L"Notes" : g_deck.KindName(o);
    return true;
}
static void FormatChars(const std::wstring& what, const std::function<void(Node&)>& f, const std::wstring& after, const std::wstring& next) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    if (a == b && InText()) {
        if (!g_next.on || g_next.at != a) { g_next.f.clear(); EndTyping(); }
        g_next.on = true;
        g_next.at = a;
        g_next.f.push_back(f);
        Say(next);
        return;
    }
    if (Change(what, [&] { g_deck.Format(Here(), a, b, f); Fit(g_deck, Here()); return std::wstring(); }, true)) Say(name + L" " + after);
}
static CharLook LookNow() {
    size_t a, b;
    Selection(a, b);
    return g_deck.LookAt(Here(), InText() ? (a == b ? a : a + 1) : 1);
}
static void Toggle(const char* attr, const wchar_t* word) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    std::string k = attr;
    auto has = [&](const CharLook& c) { return k == "b" ? c.b : k == "i" ? c.i : c.u; };
    bool on;
    if (a == b) {
        static bool next[3];
        int i = k == "b" ? 0 : k == "i" ? 1 : 2;
        on = !(g_next.on && g_next.at == a ? next[i] : has(g_deck.LookAt(Here(), a)));
        if (!g_next.on || g_next.at != a) for (int j = 0; j < 3; ++j) { CharLook c = g_deck.LookAt(Here(), a); next[j] = j == 0 ? c.b : j == 1 ? c.i : c.u; }
        next[i] = on;
    } else {
        bool all = true;  // partly bold becomes bold, as in PowerPoint
        for (size_t p = a; p < b && all; ++p) if (g_model[p] != L'\n' && g_model[p] != L'\v' && !has(g_deck.LookAt(Here(), p + 1))) all = false;
        on = !all;
    }
    std::string v = k == "u" ? (on ? "sng" : "none") : on ? "1" : "0";
    FormatChars(word, [k, v](Node& r) { r.Set(k, v); }, (on ? L"is " : L"is not ") + std::wstring(word), std::wstring(word) + (on ? L" on" : L" off"));
}
static void SetSize(double (*step)(double), double fixed) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    auto want = [=](double s) { return step ? step(s) : fixed; };
    if (a == b) { double s = want(LookNow().size); std::string v = std::to_string((int)std::lround(s * 100)); FormatChars(L"font size", [v](Node& r) { r.Set("sz", v); }, L"", L"Font size " + Size(s)); return; }
    // each part of the text keeps its own size
    double lo = 1e9, hi = 0;
    TextAt at = Here();
    if (Change(L"font size", [&] {
            for (size_t p = a; p < b;) {
                double s = g_deck.LookAt(at, p + 1).size, n = want(s);
                size_t e = p + 1;
                while (e < b && g_deck.LookAt(at, e + 1).size == s) ++e;
                std::string v = std::to_string((int)std::lround(n * 100));
                g_deck.Format(at, p, e, [v](Node& r) { r.Set("sz", v); });
                lo = std::min(lo, n);
                hi = std::max(hi, n);
                p = e;
            }
            Fit(g_deck, at);
            return std::wstring();
        }, true)) { std::wstring f = FitWords(); Say(L"Font size " + Size(lo) + (hi != lo ? L" to " + Size(hi) : L"") + (f.empty() ? L"" : L". " + f)); }
}
static double Larger(double s) { static const double k[] = {8, 9, 10, 10.5, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 40, 44, 48, 54, 60, 66, 72, 80, 88, 96}; for (double x : k) if (x > s + 0.05) return x; return std::min(400.0, s + 10); }
static double Smaller(double s) { static const double k[] = {96, 88, 80, 72, 66, 60, 54, 48, 44, 40, 36, 32, 28, 24, 20, 18, 16, 14, 12, 11, 10.5, 10, 9, 8}; if (s > 96) return std::max(96.0, s - 10); for (double x : k) if (x < s - 0.05) return x; return std::max(1.0, s - 1); }
static void AskSize() {
    size_t a, b;
    std::wstring name, v = Size(LookNow().size);
    if (!Range(a, b, name) || !AskText(L"Font Size", L"&Size in points (1 to 400):", v)) return;
    double s = _wtof(v.c_str());
    if (s < 1 || s > 400) { Refuse(L"The size is a number from 1 to 400."); return; }
    SetSize(nullptr, s);
}
static void ChooseLetters() {
    size_t a, b;
    std::wstring name, face;
    if (!Range(a, b, name)) return;
    CharLook c = LookNow();
    if (!TestInput(face)) {
        LOGFONTW lf{};
        wcsncpy(lf.lfFaceName, c.font.c_str(), LF_FACESIZE - 1);
        lf.lfHeight = -MulDiv((int)std::lround(c.size), 96, 72);
        lf.lfWeight = c.b ? FW_BOLD : FW_NORMAL;
        lf.lfItalic = c.i;
        lf.lfCharSet = DEFAULT_CHARSET;
        CHOOSEFONTW f{};
        f.lStructSize = sizeof(f);
        f.hwndOwner = g_slideWin;
        f.lpLogFont = &lf;
        f.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOSCRIPTSEL | CF_NOVERTFONTS;
        g_afterDialog = true;
        if (!ChooseFontW(&f)) return;
        face = lf.lfFaceName;
        bool bold = lf.lfWeight >= FW_SEMIBOLD, it = lf.lfItalic != 0, size = std::fabs(f.iPointSize / 10.0 - c.size) > 0.6;
        std::string z = std::to_string(f.iPointSize * 10), t = WideToUtf8(face);
        FormatChars(L"font", [=](Node& r) {
            for (auto n : {"a:latin", "a:cs"}) { r.Need(n, {"a:ln", "a:noFill", "a:solidFill", "a:gradFill", "a:effectLst", "a:highlight", "a:latin", "a:ea", "a:cs", "a:sym", "a:hlinkClick", "a:hlinkMouseOver"})->Set("typeface", t); }
            r.Set("b", bold ? "1" : "0");
            r.Set("i", it ? "1" : "0");
            if (size) r.Set("sz", z);
        }, L"in " + face, L"Font " + face);
        return;
    }
    std::string t = WideToUtf8(face);
    FormatChars(L"font", [t](Node& r) { for (auto n : {"a:latin", "a:cs"}) r.Need(n, {"a:ln", "a:noFill", "a:solidFill", "a:gradFill", "a:effectLst", "a:highlight", "a:latin", "a:ea", "a:cs", "a:sym", "a:hlinkClick", "a:hlinkMouseOver"})->Set("typeface", t); }, L"in " + face, L"Font " + face);
}
static void LetterColor() {
    size_t a, b;
    std::wstring name;
    std::string rgb;
    if (!Range(a, b, name) || !PickColor(L"Color of the Letters", L"The design's own", rgb)) return;
    std::wstring w = rgb.empty() ? L"the design's own color" : Utf8ToWide(Deck::ColorName(rgb));
    FormatChars(L"color", [rgb](Node& r) {
        r.DropAll({"a:noFill", "a:solidFill", "a:gradFill", "a:blipFill", "a:pattFill", "a:grpFill"});
        if (rgb.empty()) return;
        P f = xd::Make("a:solidFill");
        f->Add(xd::Make("a:srgbClr", {{"val", rgb}}));
        r.Place(f, {"a:ln", "a:solidFill", "a:effectLst", "a:effectDag", "a:highlight", "a:uLnTx", "a:uLn", "a:uFillTx", "a:uFill", "a:latin", "a:ea", "a:cs", "a:sym", "a:hlinkClick", "a:hlinkMouseOver", "a:rtl"});
    }, L"in " + w, L"Color: " + w);
}
static void Align(const char* v, const wchar_t* word) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    std::string k = v;
    if (Change(L"alignment", [&] { g_deck.FormatParas(Here(), a, b, [&](Node& p, int) { p.Set("algn", k); }); return std::wstring(); }, true)) Say(word);
}
static int ParaNumber(size_t at) { return (int)std::count(g_model.begin(), g_model.begin() + std::min(at, g_model.size()), L'\n'); }
static std::wstring BulletWords(const ParaLook& p) { return p.bullet == 0 ? L"no bullet" : p.bullet == 2 ? L"number" : L"bullet"; }
static void Bullets(bool numbers) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    pp::Obj o;
    if (NowObject(o) && o.IsTitle()) { Say(L"A title has no bullets."); return; }
    auto looks = g_deck.ParaLooks(Here());
    int n = ParaNumber(a);
    int want = numbers ? 2 : 1;
    bool off = n < (int)looks.size() && looks[n].bullet == want;
    if (Change(numbers ? L"numbering" : L"bullets", [&] {
            g_deck.FormatParas(Here(), a, b, [&](Node& p, int i) {
                p.DropAll({"a:buNone", "a:buChar", "a:buAutoNum", "a:buBlip", "a:buFont", "a:buFontTx"});
                static const std::initializer_list<const char*> order = {"a:lnSpc", "a:spcBef", "a:spcAft", "a:buClrTx", "a:buClr", "a:buSzTx", "a:buSzPct", "a:buSzPts", "a:buFontTx", "a:buFont", "a:buNone", "a:buAutoNum", "a:buChar", "a:buBlip", "a:tabLst", "a:defRPr"};
                if (off) { p.Set("marL", "0"); p.Set("indent", "0"); p.Place(xd::Make("a:buNone"), order); return; }
                double mar = i < (int)looks.size() ? looks[i].marL : 0;
                if (i < (int)looks.size() && looks[i].indent >= 0) { p.Set("marL", std::to_string((long)(mar + 342900))); p.Set("indent", "-342900"); }
                if (numbers) { p.Place(xd::Make("a:buFont", {{"typeface", "+mj-lt"}}), order); p.Place(xd::Make("a:buAutoNum", {{"type", "arabicPeriod"}}), order); }
                else { p.Place(xd::Make("a:buFont", {{"typeface", "Arial"}}), order); p.Place(xd::Make("a:buChar", {{"char", "\xE2\x80\xA2"}}), order); }
            });
            Fit(g_deck, Here());
            return std::wstring();
        }, true)) Say(numbers ? (off ? L"Numbering off" : L"Numbering on") : off ? L"Bullets off" : L"Bullets on");
}
static void NextBox();
static void ChangeLevel(int by) {
    size_t a, b;
    std::wstring name;
    if (!Range(a, b, name)) return;
    pp::Obj o;
    if (NowObject(o) && (o.IsTitle() || o.kind == OB_TABLE)) { Say(o.IsTitle() ? L"A title has no levels." : L"A cell has no levels."); return; }
    auto looks = g_deck.ParaLooks(Here());
    int n = ParaNumber(a);
    if (n >= (int)looks.size()) return;
    int now = looks[n].level, to = std::max(0, std::min(8, now + by));
    if (to == now) { Say(by > 0 ? L"It is the lowest level already." : L"Level 1, the highest"); return; }
    if (Change(L"level", [&] { g_deck.FormatParas(Here(), a, b, [&](Node& p, int) { int l = std::max(0, std::min(8, p.Int("lvl") + by)); if (l) p.Set("lvl", std::to_string(l)); else p.Del("lvl"); }); Fit(g_deck, Here()); return std::wstring(); }, true))
        Say(L"Level " + std::to_wstring(to + 1));
}

// ---------------------------------------------------------------- tables
static bool TableNow(pp::Obj& o, pp::Table& t) {
    if (!NowObject(o) || o.kind != OB_TABLE) { Say(L"This is not a table."); return false; }
    t = g_deck.TableOf(o);
    return t.rows && t.cols;
}
static void SayCell(int fr, int fc, bool read = false) {  // read: NVDA reads the line itself after this key
    pp::Obj o;
    if (!NowObject(o)) return;
    pp::Table t = g_deck.TableOf(o);
    std::wstring x = OneLine(g_model), h, s;
    const pp::Cell& c = t.cells[g_r][g_c];
    if (g_r != fr) s += L"Row " + std::to_wstring(g_r + 1) + L", ";
    if (fc < g_c || fc >= g_c + c.span) { s += L"Column " + std::to_wstring(g_c + 1) + L", "; if (t.head && g_r > 0) { h = OneLine(PlainText(t.cells[0][g_c].node ? t.cells[0][g_c].node->Kid("a:txBody") : nullptr)); if (!h.empty()) s += h + L", "; } }
    if (read && g_r != fr && NvdaReads() && g_model.find_first_of(L"\n\v") == std::wstring::npos) x = s.substr(0, s.size() - 2), s.clear();
    Say(s + (x.empty() ? L"blank" : x) + (c.span > 1 || c.down > 1 ? L", merged" : L""));
}
// One cell over, past merged ones as a whole. wrap: Tab goes on in the next row.
static bool CellStep(int dr, int dc, bool wrap, bool say = true, bool read = false) {
    pp::Obj o;
    pp::Table t;
    if (!TableNow(o, t)) return true;
    int r = std::max(0, g_r), c = std::max(0, g_c), fr = g_r, fc = g_c;
    const pp::Cell& now = t.cells[r][c];
    static int column;  // where Up and Down go on after a merged cell
    if (!dr || column < c || column >= c + now.span) column = c;
    if (dr) c = column;
    if (dc > 0) c += now.span; else if (dc < 0) --c;
    if (dr > 0) r += now.down; else if (dr < 0) --r;
    if (wrap) { if (c >= t.cols) { c = 0; ++r; } if (c < 0) { c = t.cols - 1; --r; } }
    if (r < 0 || c < 0 || r >= t.rows || c >= t.cols) return false;
    if (wrap) while (t.cells[r][c].merged && t.cells[r][c].node && (t.cells[r][c].r != r || t.cells[r][c].c != c)) {  // Tab passes over covered places
        c += dc;
        if (c >= t.cols) { c = 0; ++r; } else if (c < 0) { c = t.cols - 1; --r; }
        if (r < 0 || r >= t.rows) return false;
    }
    EndTyping();
    g_r = r;
    g_c = c;
    if (dc) column = c;
    FillText();
    if (dc < 0 || dr < 0) Select(0, 0);
    if (say) SayCell(fr, fc, read);
    return true;
}
static void CellKey(int dr, int dc) {
    pp::Obj o;
    if (!NowObject(o) || o.kind != OB_TABLE) { Say(L"This is not a table."); return; }
    if (!InText()) { GoToText(); return; }
    if (!CellStep(dr, dc, false)) Say(dr < 0 ? L"First row" : dr > 0 ? L"Last row" : dc < 0 ? L"First column" : L"Last column");
}
static void TableChange(bool row, bool insert, bool after, int goTo = -1) {
    pp::Obj o;
    pp::Table t;
    if (!TableNow(o, t)) return;
    if (g_r < 0) { Say(L"Go into a cell of the table first, with Enter."); return; }
    const pp::Cell& x = t.cells[g_r][g_c];
    int at = row ? g_r + (after ? x.down : 0) : g_c + (after ? x.span : 0);
    std::wstring what = std::wstring(insert ? L"inserting" : L"deleting") + (row ? L" a row" : L" a column");
    if (Change(what, [&] {
            std::wstring no = insert ? g_deck.TableInsert(g_s, g_o, row, at) : g_deck.TableDelete(g_s, g_o, row, row ? g_r : g_c);
            if (no.empty() && insert) (row ? g_r : g_c) = at;
            if (goTo >= 0) g_c = goTo;
            return no;
        })) Say(std::wstring(row ? L"Row" : L"Column") + (insert ? L" inserted. " : L" deleted. ") + L"Row " + std::to_wstring(g_r + 1) + L", column " + std::to_wstring(g_c + 1) + L", " + (g_model.empty() ? L"blank" : OneLine(g_model)));
}
static void HeadRow() {
    pp::Obj o;
    pp::Table t;
    if (!TableNow(o, t)) return;
    if (Change(L"heading row", [&] { g_deck.TableHead(g_s, g_o, !t.head); return std::wstring(); }, true)) Say(t.head ? L"The first row has no headings now." : L"The first row has the headings.");
}

// ---------------------------------------------------------------- reading
static std::wstring Where1() {
    std::wstring s = SlideOf(g_s) + (g_deck.Hidden(g_s) ? L", hidden" : L""), sec = g_deck.Section(g_s), t = g_deck.Title(g_s);
    if (!sec.empty()) s += L", section " + sec;
    s += t.empty() ? L", no title" : L", " + t;
    int n = (int)g_deck.Objects(g_s).size();
    if (InSlides()) return s + L". " + Many(n, L"object", L"objects") + L".";
    pp::Obj o;
    if (g_o == kNotes) s += L". Speaker notes";
    else if (NowObject(o)) s += L". Object " + std::to_wstring(g_o + 1) + L" of " + std::to_wstring(n) + L", " + g_deck.KindName(o);
    if (InText()) {
        if (g_r >= 0) s += L", row " + std::to_wstring(g_r + 1) + L", column " + std::to_wstring(g_c + 1);
        size_t a, b;
        Selection(a, b);
        int p = ParaNumber(b), all = ParaNumber(g_model.size()) + 1;
        s += L". Paragraph " + std::to_wstring(p + 1) + L" of " + std::to_wstring(all);
        auto l = g_deck.ParaLooks(Here());
        if (p < (int)l.size() && !(NowObject(o) && o.IsTitle())) s += L", level " + std::to_wstring(l[p].level + 1) + L", " + BulletWords(l[p]);
    }
    return s + L".";
}
static std::wstring TextDetails() {
    size_t a, b, x, y;
    Selection(a, b);
    CharLook c = LookNow();
    BodyLook f = g_o == kNotes ? BodyLook() : g_deck.Frame(Here());
    std::wstring o = L"Letters: " + c.font + L", " + Size(c.size) + L" points";
    if (f.scale < 0.999) o += L", shown at " + Size(std::round(c.size * f.scale * 10) / 10) + L" so that the text fits";
    o += std::wstring(c.b ? L", bold" : L"") + (c.i ? L", italic" : L"") + (c.u ? L", underlined" : L"") + L", " + Utf8ToWide(Deck::ColorName(c.color)) + L"\r\n";
    auto l = g_deck.ParaLooks(Here());
    int p = InText() ? ParaNumber(b) : 0;
    if (p < (int)l.size()) {
        static const wchar_t* al[] = {L"left", L"center", L"right", L"justified"};
        o += L"Paragraph: aligned " + std::wstring(al[l[p].align]) + L", level " + std::to_wstring(l[p].level + 1) + L", " + BulletWords(l[p]) + L"\r\n";
    }
    std::wstring u = g_deck.LinkAt(Here(), InText() ? b : 0, x, y);
    if (!u.empty()) o += L"Link: " + u + L"\r\n";
    return o;
}
static std::wstring SlideDetails() {
    std::wstring o = SlideOf(g_s) + L"\r\n", t = g_deck.Title(g_s), s;
    o += L"Title: " + (t.empty() ? L"none" : t) + L"\r\nLayout: " + g_deck.LayoutName(g_s) + L"\r\n";
    s = g_deck.Section(g_s);
    if (!s.empty()) o += L"Section: " + s + L"\r\n";
    if (g_deck.Hidden(g_s)) o += L"Hidden: it is left out of the slide show\r\n";
    s = g_deck.Transition(g_s);
    o += L"Transition: " + (s.empty() ? L"none" : s) + L"\r\n";
    int n = g_deck.Animations(g_s);
    if (n) o += L"Animation: " + Many(n, L"effect", L"effects") + L". In the slide show here, objects and points appear with the space bar; other effects stay in the file and play in PowerPoint\r\n";
    s.clear();
    n = g_deck.Comments(g_s, s);
    if (n) o += Many(n, L"comment", L"comments") + L":\r\n" + s + L"\r\n";
    s = g_deck.Notes(g_s);
    o += L"Speaker notes: " + (s.empty() ? L"none" : s) + L"\r\n";
    return o;
}
static void Details() {
    if (InSlides()) { Show(L"About Slide " + std::to_wstring(g_s + 1), SlideDetails()); return; }
    if (g_o == kNotes) { Show(L"Speaker Notes", TextDetails()); return; }
    pp::Obj o;
    if (!NowObject(o)) return;
    std::wstring t = g_deck.KindName(o) + L", on slide " + std::to_wstring(g_s + 1) + L"\r\n";
    std::wstring name = g_deck.ObjName(o);
    if (!name.empty()) t += L"Name: " + name + L"\r\n";
    Box b = g_deck.Place(g_s, o);
    if (b.ok) t += L"Place: " + PlaceWords(b) + (b.rot ? L", turned by " + Size(b.rot) + L" degrees" : L"") + L"\r\n";
    if (o.kind == OB_TEXT && !o.IsFooter()) { std::string c = g_deck.FillOf(g_s, o); if (c.size() == 6) t += L"Color of the shape: " + Utf8ToWide(Deck::ColorName(c)) + L"\r\n"; }
    if (g_deck.CanType(Here())) t += TextDetails();
    else if (o.kind == OB_TEXT) t += TextDetails();
    if (o.kind == OB_TABLE) { pp::Table x = g_deck.TableOf(o); t += Many(x.rows, L"row", L"rows") + L", " + Many(x.cols, L"column", L"columns") + (x.head ? L", the first row has the headings" : L"") + L"\r\n"; }
    if (o.kind == OB_CHART) { std::wstring c = g_deck.ChartWords(g_s, o); t += c.empty() ? L"This kind of chart is not read here. It stays in the file.\r\n" : c + L"\r\n"; }
    if (o.kind == OB_DIAGRAM) t += L"SmartArt. Its text: " + g_deck.DiagramText(g_s, o) + L"\r\nIt is changed in PowerPoint.\r\n";
    std::wstring alt = g_deck.Alt(o);
    if (!alt.empty()) t += L"Description: " + alt + L"\r\n";
    else if (g_deck.Decorative(o)) t += L"Marked as decoration\r\n";
    else if (o.kind != OB_TEXT && o.kind != OB_LINE && o.kind != OB_GROUP) t += L"No description. Ctrl+Shift+D writes one\r\n";
    int fx = g_deck.EffectsOf(g_s, o);
    if (fx) t += L"Animation: " + Many(fx, L"effect", L"effects") + L"\r\n";
    for (auto& f : CheckSlides(g_deck)) if (f.slide == g_s && f.obj == g_o) t += L"Note: " + f.text + L"\r\n";
    Show(L"About This " + g_deck.KindName(o), t);
}
static std::wstring SlideText(int s) {
    std::wstring t;
    auto add = [&](std::wstring x) { x = OneLine(x); if (x.empty()) return; if (!t.empty()) { wchar_t e = t.back(); t += e == L'.' || e == L'!' || e == L'?' || e == L':' || e == 0x0964 ? L" " : L". "; } t += x; };
    for (auto& o : g_deck.Objects(s)) {
        if (o.IsFooter() || g_deck.Decorative(o)) continue;
        if (o.kind == OB_TEXT) {
            std::wstring x = SpokenText(o.node->Kid("p:txBody")), l;
            for (size_t i = 0; i <= x.size(); ++i) if (i == x.size() || x[i] == L'\n') { add(l); l.clear(); } else l += x[i];
        } else if (o.kind == OB_TABLE) {
            pp::Table b = g_deck.TableOf(o);
            for (int r = 0; r < b.rows; ++r) { std::wstring l; for (int c = 0; c < b.cols; ++c) if (b.cells[r][c].node && !b.cells[r][c].merged) { std::wstring w = OneLine(SpokenText(b.cells[r][c].node->Kid("a:txBody"))); l += (l.empty() ? L"" : L", ") + (w.empty() ? L"blank" : w); } add((r ? L"" : L"Table: ") + l); }
        } else if (o.kind == OB_CHART || o.kind == OB_DIAGRAM || o.kind == OB_PICTURE || o.kind == OB_VIDEO || o.kind == OB_AUDIO || (o.kind == OB_GROUP && !g_deck.Alt(o).empty())) add(g_deck.ObjWords(s, o));
    }
    return t.empty() ? L"The slide is empty." : t;
}
// The texts of a slide line by line, as the slide show reads them; without the title: for the narration
static std::vector<std::wstring> SlideLines(int s, bool title) {
    std::vector<std::wstring> v;
    for (auto& o : g_deck.Objects(s)) {
        if (o.IsFooter() || g_deck.Decorative(o) || (o.IsTitle() && !title)) continue;
        if (o.kind == OB_TEXT) { std::wstring x = SpokenText(o.node->Kid("p:txBody")), l; for (size_t i = 0; i <= x.size(); ++i) if (i == x.size() || x[i] == L'\n') { l = OneLine(l); if (!l.empty()) v.push_back(l); l.clear(); } else l += x[i]; }
        else if (o.kind == OB_TABLE) { pp::Table b = g_deck.TableOf(o); for (int r = 0; r < b.rows; ++r) { std::wstring l; for (int c = 0; c < b.cols; ++c) if (b.cells[r][c].node && !b.cells[r][c].merged) { std::wstring w = OneLine(SpokenText(b.cells[r][c].node->Kid("a:txBody"))); l += (l.empty() ? L"" : L", ") + (w.empty() ? L"blank" : w); } v.push_back(L"Table row " + std::to_wstring(r + 1) + L": " + l); } }
        else if (o.kind != OB_GROUP && o.kind != OB_LINE) {
            std::wstring w = g_deck.ObjWords(s, o);
            if (!title) { w = OneLine(g_deck.Alt(o)); if (w.empty() && o.kind == OB_CHART) w = OneLine(g_deck.ChartWords(s, o)); if (w.empty()) continue; }  // to be said to others: only what describes it
            v.push_back(w);
        }
    }
    return v;
}
nar::Script ScriptOf(int s) { return {g_deck.Title(s), g_deck.Notes(s), SlideLines(s, false)}; }

static std::vector<TextAt> AllTexts();
void SlidesReadText() {
    if (!g_slideWin) return;
    std::wstring t;
    std::vector<ReadPlace> at;
    size_t start = 0;
    auto add = [&](int s, int o, const std::wstring& x) {
        if (s < g_s || (s == g_s && (o <= g_o || o < 0))) start = t.size();
        at.push_back({t.size(), s, o});
        t += x + L"\r\n";
    };
    for (int s = 0; s < g_deck.Count(); ++s) {
        add(s, -1, L"Slide " + std::to_wstring(s + 1) + (g_deck.Hidden(s) ? L", hidden" : L""));
        auto objs = g_deck.Objects(s);
        for (size_t i = 0; i < objs.size(); ++i) {
            auto& o = objs[i];
            if (o.IsFooter()) continue;
            if (o.kind == OB_TEXT) { std::wstring x = SpokenText(o.node->Kid("p:txBody")); if (!x.empty()) add(s, (int)i, x); }
            else if (o.kind == OB_TABLE) {
                pp::Table b = g_deck.TableOf(o);
                std::wstring x;
                for (int r = 0; r < b.rows; ++r) { std::wstring l; for (int c = 0; c < b.cols; ++c) l += (c ? L" | " : L"") + (b.cells[r][c].node && !b.cells[r][c].merged ? OneLine(SpokenText(b.cells[r][c].node->Kid("a:txBody"))) : L""); x += (r ? L"\r\n" : L"") + l; }
                add(s, (int)i, x);
            } else add(s, (int)i, g_deck.ObjWords(s, o));
        }
        std::wstring n = g_deck.Notes(s);
        if (!n.empty()) add(s, kNotes, L"Notes: " + n);
        t += L"\r\n";
    }
    int k = ReadWholeText(g_slideWin, L"All Text", t, at, start);
    if (k < 0) return;
    GoToObject(at[k].a, at[k].b == -1 ? 0 : at[k].b);
    FocusOn(at[k].b == -1 ? g_slideList : g_objList);
}
void SlidesSpelling() {
    if (!g_slideWin) return;
    auto v = AllTexts();
    size_t from = 0;
    while (from + 1 < v.size() && (v[from].slide < g_s || (v[from].slide == g_s && g_o != kNotes && v[from].obj != kNotes && v[from].obj < g_o) || (v[from].slide == g_s && g_o == kNotes && v[from].obj != kNotes))) ++from;
    std::rotate(v.begin(), v.begin() + from, v.end());        // the ones before the cursor come at the end
    SpellDoc d;
    d.parts = [&] { return (int)v.size(); };
    d.look = [&](int i) { return g_deck.Text(v[i]); };
    d.get = [&](int i) { return SpellPart{g_deck.Text(v[i]), 0}; };
    auto to = [&](int i) { GoToObject(v[i].slide, v[i].obj); g_r = v[i].r; g_c = v[i].c; FillText(); };
    d.show = [&](int i, size_t a, size_t b) { to(i); Select(a, b); };
    d.change = [&](int i, size_t a, size_t b, const std::wstring& with) {
        to(i);
        bool ok = Change(L"spelling", [&] { std::wstring no = g_deck.Replace(v[i], a, b, with); if (no.empty()) Fit(g_deck, v[i]); return no; });
        if (ok) FillText();
        return ok;
    };
    std::wstring say = CheckSpelling(g_slideWin, d);
    SayAfter(say);
}
static void Check() {
    auto v = CheckSlides(g_deck);
    if (v.empty()) { Say(L"Nothing found. Every slide has a title, the pictures have descriptions, and the texts fit."); return; }
    std::vector<std::wstring> n;
    int at = 0;
    for (auto& f : v) { if (f.slide < g_s) at = (int)n.size() + 1; n.push_back(L"Slide " + std::to_wstring(f.slide + 1) + L": " + f.text); }
    int k = Pick(L"Check Slides: " + Many((int)v.size(), L"thing", L"things") + L" to look at", L"&Enter goes there:", n, std::min(at, (int)n.size() - 1));
    if (k < 0) return;
    GoToObject(v[k].slide, v[k].obj < 0 ? 0 : v[k].obj);
    FocusOn(v[k].obj < 0 ? g_slideList : g_objList);
    Say(n[k]);
}
static void Information() {
    std::wstring o = g_deck.path.empty() ? L"New presentation, not saved yet\r\n" : g_deck.path + L"\r\n", x;
    int hidden = 0, fx = 0, notes = 0, cm = 0, pics = 0, charts = 0, words = 0;
    for (int s = 0; s < g_deck.Count(); ++s) {
        hidden += g_deck.Hidden(s);
        fx += g_deck.Animations(s);
        if (!g_deck.Notes(s).empty()) ++notes;
        cm += g_deck.Comments(s, x);
        for (auto& k : g_deck.Objects(s)) {
            pics += k.kind == OB_PICTURE;
            charts += k.kind == OB_CHART;
            std::wstring t = k.kind == OB_TEXT ? PlainText(k.node->Kid("p:txBody")) : L"";
            bool in = false;
            for (wchar_t c : t) { bool w = !iswspace(c); if (w && !in) ++words; in = w; }
        }
    }
    double w, h;
    g_deck.Size(w, h);
    o += Many(g_deck.Count(), L"slide", L"slides") + (hidden ? L", " + std::to_wstring(hidden) + L" of them hidden" : L"") + L"; " + Cm(w) + L" by " + Cm(h) + L" cm\r\n";
    o += Many(words, L"word", L"words") + L", " + Many(pics, L"picture", L"pictures") + L", " + Many(charts, L"chart", L"charts") + L"\r\n";
    o += L"Speaker notes on " + Many(notes, L"slide", L"slides") + L"\r\n";
    if (cm) o += Many(cm, L"comment", L"comments") + L". Alt+Shift+M lists them\r\n";
    if (fx) o += Many(fx, L"animation effect", L"animation effects") + L". They stay in the file. In the slide show here things appear one after another, without movement\r\n";
    if (g_deck.macros) o += L"The presentation has macros. They are kept and do not run here.\r\n";
    if (g_deck.isSigned) o += L"The presentation has a digital signature. Saving a change removes it.\r\n";
    if (g_deck.writeLocked) o += L"The file has a password against changes. Changes are saved under another name.\r\n";
    Show(L"Presentation Information", o);
}

static const wchar_t* kSlideKeys =
    L"The window has three parts: the list of slides, the objects on the slide, and the text of the object\r\n"
    L"F6 or Tab: next part.  Shift+F6 or Shift+Tab: the part before (in the text, Tab changes the level; in a title, it goes to the text)\r\n"
    L"Enter: from the slides to the objects, from an object into its text.  Escape: back\r\n"
    L"Ctrl+Page Down / Ctrl+Page Up: next / previous slide from anywhere.  Alt+Home / Alt+End: first / last\r\n"
    L"Ctrl+G: go to a slide.  F4: speaker notes and back\r\n"
    L"\r\nMaking slides\r\n"
    L"Ctrl+M: new slide.  Ctrl+Shift+M: new slide, choose the layout\r\n"
    L"Ctrl+Enter: from the title to the text, and after the last text to a new slide\r\n"
    L"Slide menu, Slides From Text: many slides at once from a typed or pasted text\r\n"
    L"Ctrl+D: duplicate the slide.  Delete in the list of slides: delete it\r\n"
    L"Alt+Shift+Up / Down: move the slide, the object or the paragraph\r\n"
    L"\r\nTyping\r\n"
    L"Tab / Shift+Tab: one level lower / higher.  Ctrl+Tab: a tab sign.  Shift+Enter: a new line in the same paragraph\r\n"
    L"Ctrl+B, I, U: bold, italic, underline.  Ctrl+Shift+> / Ctrl+Shift+<: larger / smaller letters\r\n"
    L"Ctrl+L, E, R, J: align left, center, right, justify.  Ctrl+Shift+L: bullets.  Ctrl+Shift+N: numbers\r\n"
    L"Ctrl+K: link.  In the list of objects these act on the whole text\r\n"
    L"\r\nObjects\r\n"
    L"Ctrl+Shift+B: text box.  Ctrl+Shift+P: picture.  Ctrl+Shift+T: table.  Ctrl+Shift+C: chart\r\n"
    L"Ctrl+Shift+D: description for blind readers.  Ctrl+Shift+G: place and size\r\n"
    L"Ctrl+Shift+F8 or Enter on a chart: change its data.  Ctrl+Shift+A: appear one after another in the slide show\r\n"
    L"Object menu, Color of the Shape.  Insert menu, Slide Numbers and Footer: numbers, the date or a text on all slides\r\n"
    L"The objects are in reading order; a later one lies in front of an earlier one\r\n"
    L"In a table: Tab / Shift+Tab: next / previous cell.  Ctrl+Alt+arrows: the cell in that direction\r\n"
    L"\r\nReading\r\n"
    L"Ctrl+Shift+W: where am I.  F8: all about the slide, object or text.  Ctrl+Shift+R: read the whole slide\r\n"
    L"F7: check the slides: titles, descriptions, texts that do not fit, letters that are too small\r\n"
    L"Shift+F2: write a comment on the slide.  Alt+Shift+M: all comments\r\n"
    L"\r\nSlide show\r\n"
    L"F5: from the beginning.  Shift+F5: from this slide.  Escape ends it\r\n"
    L"In it: Space, Enter, Right or Page Down: next.  Backspace, Left or Page Up: previous\r\n"
    L"Down / Up: read the slide line by line.  N: read the notes.  R: read the slide again.  B: black screen\r\n"
    L"A number and Enter: that slide\r\n"
    L"\r\nA video with your voice\r\n"
    L"Ctrl+F5: record what you say to each slide. The title and the notes are read to you sentence by sentence; Space records, Space ends. F1 there tells all keys\r\n"
    L"Ctrl+Shift+F5: make a video (.mp4) of the slides with your voice, or with a voice of the computer\r\n"
    L"\r\nQuick work, in every window\r\n"
    L"Alt+Q: find a command. Type what you want to do, in English or Kannada, and press Enter\r\n"
    L"Applications key, Shift+F10 or the right mouse button: a menu of what can be done with the slide, the object or the text\r\n"
    L"Ctrl+O: open any file (Word, Excel, PowerPoint, PDF, also the old .doc, .xls and .ppt).  Ctrl+Shift+O: recent files\r\n"
    L"F11: all slides as one text; Enter there goes to the place.  Alt+F7: spelling\r\n"
    L"F12: save as.  File menu, Lock with a Password: the file opens only with its password\r\n"
    L"\r\nFiles\r\n"
    L"Ctrl+N new, Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+P print, Ctrl+F4 close\r\n"
    L"Ctrl+Z / Ctrl+Y: undo / redo.  Ctrl+F find, F3 / Shift+F3 next / previous, Ctrl+H replace\r\n";

// ---------------------------------------------------------------- find and replace
static std::vector<TextAt> AllTexts() {
    std::vector<TextAt> v;
    for (int s = 0; s < g_deck.Count(); ++s) {
        auto o = g_deck.Objects(s);
        for (size_t i = 0; i < o.size(); ++i) {
            if (o[i].kind == OB_TEXT) v.push_back({s, (int)i});
            if (o[i].kind == OB_TABLE) { pp::Table t = g_deck.TableOf(o[i]); for (int r = 0; r < t.rows; ++r) for (int c = 0; c < t.cols; ++c) if (t.cells[r][c].node && !t.cells[r][c].merged) v.push_back({s, (int)i, r, c}); }
        }
        v.push_back({s, kNotes});
    }
    return v;
}
static void FindIt(bool back) {
    if (g_what.empty()) { SlideCommand(IDP_FIND); return; }
    auto v = AllTexts();
    std::wstring what = g_case ? g_what : Low(g_what);
    size_t a, b;
    Selection(a, b);
    int at = 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i].slide < g_s || (v[i].slide == g_s && (v[i].obj < g_o || (v[i].obj == g_o && (v[i].r < std::max(g_r, -1) || (v[i].r == g_r && v[i].c <= g_c)))))) at = (int)i;
    bool here = v[at].slide == g_s && v[at].obj == g_o && v[at].r == g_r && v[at].c == g_c;
    int n = (int)v.size();
    for (int k = 0; k <= n; ++k) {
        int i = ((back ? at - k : at + k) % n + n) % n;
        std::wstring t = g_deck.Text(v[i]);
        if (!g_case) t = Low(t);
        size_t p;
        if (k == 0) { if (!here && back) p = t.rfind(what); else if (!here) continue; else p = back ? (a ? t.rfind(what, a - 1) : std::wstring::npos) : t.find(what, InText() ? b : 0); }
        else p = back ? t.rfind(what) : t.find(what);
        if (p == std::wstring::npos) continue;
        bool wrapped = back ? i > at : i < at || (k == n && k);
        GoToObject(v[i].slide, v[i].obj);
        g_r = v[i].r;
        g_c = v[i].c;
        FillText();
        Select(p, p + what.size());
        FocusOn(g_slideText);
        pp::Obj o;
        std::wstring where = g_o == kNotes ? L"notes" : NowObject(o) ? g_deck.KindName(o) : L"";
        SayParagraph((wrapped ? (back ? L"From the end. " : L"From the beginning. ") : std::wstring()) + L"Slide " + std::to_wstring(g_s + 1) + L", " + where + L": ");
        return;
    }
    Say(g_what + L" was not found.");
}
static void ReplaceAll() {
    int n = 0;
    std::set<int> on;
    std::wstring what = g_case ? g_what : Low(g_what);
    if (what.empty()) return;
    if (Change(L"replacing " + g_what, [&] {
            for (auto& x : AllTexts()) {
                std::wstring t = g_deck.Text(x);
                if (!g_case) t = Low(t);
                bool any = false;
                for (size_t p = t.size(); (p = t.rfind(what, p)) != std::wstring::npos;) {
                    std::wstring no = g_deck.Replace(x, p, p + what.size(), g_with);
                    if (!no.empty()) return no;
                    ++n;
                    any = true;
                    on.insert(x.slide);
                    if (!p) break;
                    if (p < what.size()) break;
                    p -= what.size();
                }
                if (any) Fit(g_deck, x);
            }
            return std::wstring();
        }, true)) Say(n ? Many(n, L"place", L"places") + L" replaced on " + Many((int)on.size(), L"slide", L"slides") + L"." : g_what + L" was not found.");
}
static INT_PTR CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        SetDlgItemTextW(h, IDC_PF_WHAT, g_what.c_str());
        SetDlgItemTextW(h, IDC_PF_REPL, g_with.c_str());
        CheckDlgButton(h, IDC_PF_CASE, g_case);
        SendDlgItemMessageW(h, IDC_PF_WHAT, EM_SETSEL, 0, -1);
        AutoCancel(h);
        return TRUE;
    }
    if (m == WM_COMMAND && (LOWORD(w) == IDOK || LOWORD(w) == IDC_PF_PREV || LOWORD(w) == IDC_PF_ALL)) {
        g_what = ItemText(h, IDC_PF_WHAT);
        g_with = ItemText(h, IDC_PF_REPL);
        g_case = IsDlgButtonChecked(h, IDC_PF_CASE);
        EndDialog(h, g_what.empty() ? IDCANCEL : LOWORD(w));
        return TRUE;
    }
    if (m == WM_COMMAND && LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    (void)l;
    return FALSE;
}
static void FindDialog(bool replace) {
    std::wstring v;
    INT_PTR r;
    if (InText()) { size_t a, b; Selection(a, b); if (b > a && b - a < 100 && g_model.substr(a, b - a).find_first_of(L"\n\v") == std::wstring::npos) g_what = g_model.substr(a, b - a); }
    if (TestInput(v)) { g_what = v; r = IDOK; if (replace) { TestInput(g_with); r = IDC_PF_ALL; } }
    else r = Dialog(IDD_PFIND, FindProc, 0);
    if (r == IDOK) FindIt(false);
    if (r == IDC_PF_PREV) FindIt(true);
    if (r == IDC_PF_ALL) ReplaceAll();
}

// ---------------------------------------------------------------- clipboard
static bool PutText(const std::wstring& t) {
    if (!OpenClipboard(g_slideWin)) return false;
    EmptyClipboard();
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t));
    if (m) { memcpy(GlobalLock(m), t.c_str(), (t.size() + 1) * sizeof(wchar_t)); GlobalUnlock(m); SetClipboardData(CF_UNICODETEXT, m); }
    CloseClipboard();
    return true;
}
static void Copy(bool cut) {
    if (InText()) {
        if (GetWindowLongPtrW(g_slideText, GWL_STYLE) & ES_READONLY) cut = false;
        size_t a, b;
        Selection(a, b);
        if (a == b) { Say(L"Nothing is selected."); return; }
        EndTyping();
        SendMessageW(g_slideText, cut ? WM_CUT : WM_COPY, 0, 0);
        EndTyping();
        g_clip.deck.reset();
        Say(cut ? L"Cut" : L"Copied");
        return;
    }
    EndTyping();
    pp::Obj o;
    bool slide = InSlides();
    if (!slide && !NowObject(o)) { PutText(ToBox(g_deck.Notes(g_s))); g_clip.deck.reset(); Say(L"Notes copied as text"); return; }
    if (cut && slide && g_deck.Count() < 2) { Refuse(L"This is the only slide. A presentation has at least one."); return; }
    PutText(ToBox(slide ? SlideText(g_s) : o.kind == OB_TEXT ? g_deck.Text({g_s, g_o}) : g_deck.ObjWords(g_s, o)));
    g_clip.deck = std::make_shared<Deck>(g_deck);
    g_clip.slide = g_s;
    g_clip.way = slide ? std::vector<int>() : o.way;
    g_clip.seq = GetClipboardSequenceNumber();
    if (cut) { if (slide) DeleteSlideNow(); else DeleteObjectNow(); return; }
    Say(slide ? L"Copied slide " + SlideName(g_s) : L"Copied " + g_deck.ObjWords(g_s, o, false));
}
std::string PngFromClipboard();  // slidepic.cpp
static void Paste() {
    bool mine = g_clip.deck && g_clip.seq == GetClipboardSequenceNumber();
    if (InText()) {
        if (GetWindowLongPtrW(g_slideText, GWL_STYLE) & ES_READONLY) { Say(L"Nothing can be typed here."); return; }
        if (mine && !g_clip.way.empty()) { pp::Obj o; }
        EndTyping();
        SendMessageW(g_slideText, WM_PASTE, 0, 0);
        EndTyping();
        ListsNow();
        Say(L"Pasted");
        return;
    }
    if (mine && g_clip.way.empty()) {
        int at = g_s + 1;
        if (Change(L"pasting a slide", [&] { std::wstring no = g_deck.PasteSlide(*g_clip.deck, g_clip.slide, at); if (no.empty() || no[0] == L'!') { g_s = at; g_o = 0; } return no; })) Say(L"Pasted slide " + (InSlides() ? Own(SlideName(g_s)) : SlideName(g_s)));
        return;
    }
    if (mine) {
        if (Change(L"pasting an object", [&] { std::wstring err; int n = g_deck.CopyFrom(*g_clip.deck, g_clip.slide, g_clip.way, g_s, err); if (n >= 0) g_o = n; return err; })) { FocusOn(g_objList); Say(L"Pasted " + Own(ObjectLine())); }
        return;
    }
    if (IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        std::wstring t;
        if (OpenClipboard(g_slideWin)) { if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) { if (auto* p = (const wchar_t*)GlobalLock(h)) t = p; GlobalUnlock(h); } CloseClipboard(); }
        std::wstring flat;
        for (wchar_t c : t) if (c != L'\r') flat += c;
        while (!flat.empty() && flat.back() == L'\n') flat.pop_back();
        if (flat.empty()) { Say(L"Nothing to paste."); return; }
        if (Change(L"pasting text", [&] { double w, h; g_deck.Size(w, h); int n = g_deck.AddText(g_s, FreeBox(w * 0.862, 461665)); g_deck.Replace({g_s, n}, 0, 0, flat); Fit(g_deck, {g_s, n}); g_o = n; g_r = g_c = -1; return std::wstring(); })) { FocusOn(g_objList); Say(L"Pasted " + Own(ObjectLine())); }
        return;
    }
    if (IsClipboardFormatAvailable(CF_DIB) || IsClipboardFormatAvailable(CF_BITMAP)) { std::string d = PngFromClipboard(); if (!d.empty()) { PutPicture(d, true); return; } }
    Say(L"There is nothing here that can be pasted on a slide.");
}

// ---------------------------------------------------------------- files
static std::wstring Extension(const std::wstring& p) {
    size_t d = p.find_last_of(L'.'), s = p.find_last_of(L"\\/");
    return d == std::wstring::npos || (s != std::wstring::npos && d < s) ? L"" : Low(p.substr(d));
}
bool IsDeckPath(const std::wstring& p) {
    std::wstring e = Extension(p);
    for (auto x : {L".pptx", L".pptm", L".potx", L".potm", L".ppsx", L".ppsm", L".ppt", L".pps", L".pot"}) if (e == x) return true;
    return false;
}
static bool AskDeckPath(std::wstring& out, bool save) {
    if (g_autoTest) return false;
    static wchar_t buf[MAX_PATH * 4];
    buf[0] = 0;
    if (save && !g_deck.path.empty()) wcsncpy(buf, g_deck.path.substr(0, g_deck.path.size() - Extension(g_deck.path).size()).c_str(), MAX_PATH * 4 - 1);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof(o);
    o.hwndOwner = g_slideWin ? g_slideWin : g_main;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    const wchar_t* ext = save && g_deck.macros ? L"pptm" : L"pptx";
    o.lpstrDefExt = ext;
    if (save) {
        o.lpstrFilter = g_deck.macros ? L"PowerPoint Presentation with Macros (*.pptm)\0*.pptm\0" : L"PowerPoint Presentation (*.pptx)\0*.pptx\0";
        o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    } else {
        o.lpstrFilter = OpenFilter();
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    }
    g_afterDialog = true;
    if (!FileDialog(&o, save)) return false;
    out = buf;
    if (save && Extension(out) != std::wstring(L".") + ext) out += std::wstring(L".") + ext;
    return true;
}
static ULONGLONG FileTimeOf(const std::wstring& p) {
    WIN32_FILE_ATTRIBUTE_DATA d;
    return !p.empty() && GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &d) ? ((ULONGLONG)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime : 0;
}
bool SaveDeckTo(const std::wstring& path) {
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    std::wstring err;
    const std::wstring was = g_deck.path;
    bool ok = g_deck.Save(path, err);
    SetCursor(old);
    if (!ok) { Ask(L"Could not save " + path + L".\n" + err, MB_ICONERROR); return false; }
    EndTyping();
    g_fileTime = FileTimeOf(path);
    GuardSaved(KEPT_SLIDES);
    AddRecent(path);
    RefreshRecentMenu();
    Title();
    if (_wcsicmp(was.c_str(), path.c_str()) != 0 && nar::Store::Any(was)) {  // the recordings go along
        auto copied = std::make_shared<bool>(false);
        RunWork(g_slideWin, L"Copying the Recordings", std::make_shared<Work>(), [was, path, copied](Work&) { *copied = nar::Store::CopyAll(was, path); });
        if (!*copied) Ask(L"The presentation is saved, but its recordings could not be copied. They are still in " + nar::Store::FolderOf(was) + L".", MB_ICONEXCLAMATION);
    }
    return true;
}
static bool SaveDeck(bool ask) {
    std::wstring p = g_deck.path;
    if (!ask && !p.empty() && g_deck.writeLocked) { Ask(L"This file has a password against changes, so the changes are saved under another name.", MB_ICONINFORMATION); ask = true; }
    if (ask || p.empty() || g_deck.origin.old) {
        if (!AskDeckPath(p, true)) return false;
        if (g_deck.writeLocked && _wcsicmp(p.c_str(), g_deck.path.c_str()) == 0) { Refuse(L"Choose another name. This file has a password against changes."); return false; }
    } else if (ULONGLONG t = FileTimeOf(p); t && t != g_fileTime &&
               Ask(L"Another program has changed this file since it was opened here. Save over it? What was changed there will be lost. With No, Save As keeps both.", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2) != IDYES) return false;
    if (!SaveDeckTo(p)) return false;
    Say(L"Saved.");
    return true;
}
static bool MayLeave() {
    if (!g_slideWin || !g_deck.Modified()) return true;
    int r = Ask(L"Save the changes to the presentation?", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    return r != IDYES || SaveDeck(false);
}
static bool MakeWindow();
static void Started(const std::wstring& say) {
    GuardSaved(KEPT_SLIDES);
    g_s = 0;
    g_o = 0;
    g_r = g_c = -1;
    EndTyping();
    MakeWindow();
    Refresh();
    if (!g_autoTest) ShowDeck();
    if (g_autoTest) g_lastSpoken.clear();
    SayAfter(say);
}
void NewDeck() {
    if (!MayLeave()) return;
    g_deck.New();
    g_fileTime = 0;
    std::string layout;
    for (auto& l : g_deck.Layouts(0)) if (l.type == "title") layout = l.part;
    g_deck.AddSlide(0, layout);
    Started(L"");
    GoToText();
}
bool OpenDeck(const std::wstring& path, bool quiet) {
    if (!MayLeave()) return false;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    Deck d;
    std::wstring err;
    bool ok = d.Load(path, err);
    if (ok && !d.Count()) { std::string l; for (auto& x : d.Layouts(0)) if (l.empty() || x.type == "title") l = x.part; ok = d.AddSlide(0, l).empty(); if (!ok) err = L"It has no slides and no layouts."; }
    SetCursor(old);
    if (!ok && err == kCancelled) return false;
    if (!ok) { Ask(L"Could not open " + path + L".\n" + err, MB_ICONERROR); return false; }
    g_deck = std::move(d);
    g_deck.keepIds = nar::Store::TopSlide(path);
    g_fileTime = FileTimeOf(path);
    AddRecent(path);
    RefreshRecentMenu();
    std::wstring say = Many(g_deck.Count(), L"slide", L"slides") + L".", kept, x;
    int fx = 0, cm = 0;
    for (int s = 0; s < g_deck.Count(); ++s) { fx += g_deck.Animations(s); cm += g_deck.Comments(s, x); }
    if (cm) say += L" " + Many(cm, L"comment", L"comments") + L". Alt+Shift+M lists them.";
    if (fx) say += L" " + Many(fx, L"animation effect", L"animation effects") + L". In the slide show here things appear one after another, without movement.";
    if (g_deck.isSigned) say += L" The presentation has a digital signature. Saving a change removes it.";
    if (g_deck.writeLocked) say += L" The file has a password against changes. Changes are saved under another name.";
    std::wstring from = OriginWords(g_deck.origin, OFFICE_SLIDES), lost = LostWords(g_deck.origin);
    if (!from.empty()) say += L" " + from;
    Started(quiet ? L"" : say);
    if (!quiet && !lost.empty()) { Ask(lost, MB_ICONINFORMATION); SayAfter(say); }
    if (!g_autoTest || true) FocusOn(g_slideList);
    return true;
}
void AskDeck() { std::wstring p; if (AskDeckPath(p, false)) OpenPath(p, false); }

// ---------------------------------------------------------------- the slide show
static HWND g_show;
static int g_at, g_line = -1;             // slide, and the line read last with the arrows
static std::vector<pp::Unseen> g_steps;   // what the slide starts without, and what each press shows
static int g_step;
static pp::Unseen g_unseen;
static bool g_black;
static std::wstring g_number;
static std::vector<std::wstring> g_lines;
HWND SlideShowWindow() { return g_show; }

static bool g_showStarts;
static void ShowSay(const std::wstring& s) { if (g_showStarts) { SayAfter(s); return; } g_later.clear(); SendSpeech(s, true); }
static void ShowSlide(int s, const std::wstring& before = L"") {
    g_at = s;
    g_black = false;
    g_line = -1;
    g_lines = SlideLines(s, true);
    g_steps = g_deck.Steps(s);
    g_step = 0;
    g_unseen = g_steps.empty() ? pp::Unseen() : g_steps[0];
    InvalidateRect(g_show, nullptr, FALSE);
    std::wstring head = before + L"Slide " + std::to_wstring(s + 1) + L". ";
    if (g_steps.empty()) { ShowSay(head + SlideText(s)); return; }
    // the speaker hears what the others see: the points come with the presses
    std::wstring t = g_deck.Title(s);
    ShowSay(head + OneLine(t) + (t.empty() ? L"" : L". ") + Many((int)g_steps.size() - 1, L"point", L"points") + L" to come. The space bar shows the next one.");
}
// The text of what a press shows.
static std::wstring StepWords(int n) {
    std::wstring w;
    auto add = [&](const std::wstring& t) { if (!t.empty()) w += (w.empty() ? L"" : L". ") + t; };
    for (auto& o : g_deck.Objects(g_at)) {
        if (g_steps[n].objs.count(o.id)) { add(o.kind == OB_TEXT ? OneLine(SpokenText(o.node->Kid("p:txBody"))) : g_deck.ObjWords(g_at, o)); continue; }
        auto p = g_steps[n].paras.find(o.id);
        if (p == g_steps[n].paras.end()) continue;
        std::wstring x = SpokenText(o.node->Kid("p:txBody")), l;
        int k = 0;
        for (size_t i = 0; i <= x.size(); ++i) if (i == x.size() || x[i] == L'\n') { if (p->second.count(k)) add(OneLine(l)); l.clear(); ++k; } else l += x[i];
    }
    return w.empty() ? L"Shown" : w;
}
static bool StepBy(int by) {  // false: the slide has no more of them
    if (g_steps.empty()) return false;
    int n = g_step + by;
    if (n < 0 || n >= (int)g_steps.size()) return false;
    g_step = n;
    g_unseen = pp::Unseen();
    for (int i = n + 1; i < (int)g_steps.size(); ++i) {
        g_unseen.objs.insert(g_steps[i].objs.begin(), g_steps[i].objs.end());
        for (auto& p : g_steps[i].paras) g_unseen.paras[p.first].insert(p.second.begin(), p.second.end());
    }
    InvalidateRect(g_show, nullptr, FALSE);
    ShowSay(by > 0 ? StepWords(n) : n ? L"Back to: " + StepWords(n) : std::wstring(L"Back to the start of the slide"));
    return true;
}
static void EndShow() {
    HWND h = g_show;
    if (!h) return;
    g_show = nullptr;
    int s = std::min(g_at, g_deck.Count() - 1);
    DestroyWindow(h);
    if (!g_slideWin) return;
    EnableWindow(g_slideWin, TRUE);
    SetForegroundWindow(g_slideWin);
    GoToObject(s, 0);
    SetFocus(g_slideList);
    SayAfter(L"Slide show ended.");
}
static bool Turn(int by) {
    for (int s = g_at + by; s >= 0 && s < g_deck.Count(); s += by) if (!g_deck.Hidden(s)) { ShowSlide(s); return true; }
    return false;
}
void ShowKey(int vk) {
    if (!g_show) return;
    if (vk >= '0' && vk <= '9') { g_number += (wchar_t)vk; return; }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) { g_number += (wchar_t)(L'0' + vk - VK_NUMPAD0); return; }
    if (vk == VK_RETURN && !g_number.empty()) {
        int n = _wtoi(g_number.c_str());
        g_number.clear();
        if (n >= 1 && n <= g_deck.Count()) ShowSlide(n - 1); else ShowSay(L"There is no slide " + std::to_wstring(n) + L".");
        return;
    }
    if (vk != VK_SHIFT && vk != VK_CONTROL && vk != VK_MENU) g_number.clear();
    switch (vk) {
    case VK_ESCAPE: EndShow(); break;
    case VK_SPACE: case VK_RETURN: case VK_RIGHT: case VK_NEXT:
        if (g_black) { g_black = false; InvalidateRect(g_show, nullptr, FALSE); ShowSay(L"Slide " + std::to_wstring(g_at + 1)); break; }
        if (StepBy(1)) break;
        if (!Turn(1)) ShowSay(L"This is the last slide. Escape ends the slide show.");
        break;
    case VK_BACK: case VK_LEFT: case VK_PRIOR: if (StepBy(-1)) break; if (!Turn(-1)) ShowSay(L"This is the first slide."); break;
    case VK_HOME: g_at = -1; Turn(1); break;
    case VK_END: g_at = g_deck.Count(); Turn(-1); break;
    case VK_DOWN: case VK_UP: {
        int n = g_line + (vk == VK_DOWN ? 1 : -1);
        if (n < 0 || n >= (int)g_lines.size()) { ShowSay(n < 0 ? L"Top of the slide" : L"End of the slide"); g_line = n < 0 ? -1 : (int)g_lines.size(); break; }
        g_line = n;
        ShowSay(g_lines[n]);
        break;
    }
    case 'N': { std::wstring t = g_deck.Notes(g_at); ShowSay(t.empty() ? L"No notes on this slide." : t); break; }
    case 'R': ShowSay(SlideText(g_at)); break;
    case 'W': ShowSay(SlideOf(g_at)); break;
    case 'B': case VK_OEM_PERIOD: g_black = !g_black; InvalidateRect(g_show, nullptr, FALSE); ShowSay(g_black ? L"The screen is black" : L"Slide " + std::to_wstring(g_at + 1)); break;
    }
}
static LRESULT CALLBACK ShowProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc0 = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HDC dc = CreateCompatibleDC(dc0);
        HBITMAP bm = CreateCompatibleBitmap(dc0, std::max(1L, rc.right), std::max(1L, rc.bottom)), old = (HBITMAP)SelectObject(dc, bm);
        FillRect(dc, &rc, (HBRUSH)GetStockObject(BLACK_BRUSH));
        if (!g_black) DrawSlide(dc, rc, g_deck, g_at, -1, &g_unseen);
        BitBlt(dc0, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bm);
        DeleteDC(dc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_SETCURSOR: SetCursor(nullptr); return TRUE;
    case WM_KEYDOWN: ShowKey((int)w); return 0;
    case WM_SYSKEYDOWN: if (w == VK_F4) { EndShow(); return 0; } break;
    case WM_LBUTTONDOWN: ShowKey(VK_SPACE); return 0;
    case WM_CLOSE: EndShow(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
struct Screens { RECT main{}, other{}; bool two = false; };
static BOOL CALLBACK EachScreen(HMONITOR m, HDC, LPRECT, LPARAM l) {
    auto* s = (Screens*)l;
    MONITORINFO i{};
    i.cbSize = sizeof(i);
    GetMonitorInfoW(m, &i);
    if (i.dwFlags & MONITORINFOF_PRIMARY) s->main = i.rcMonitor; else { s->other = i.rcMonitor; s->two = true; }
    return TRUE;
}
static void StartShow(int s) {
    static bool done;
    if (!done) {
        done = true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ShowProc;
        wc.hInstance = g_inst;
        wc.lpszClassName = L"AccessibleOfficeShow";
        RegisterClassExW(&wc);
    }
    while (s < g_deck.Count() && g_deck.Hidden(s) && s != g_s) ++s;
    if (s >= g_deck.Count()) { Say(L"All slides are hidden."); return; }
    ListsNow();
    EndTyping();
    Screens v;
    EnumDisplayMonitors(nullptr, nullptr, EachScreen, (LPARAM)&v);
    RECT r = v.two ? v.other : v.main;  // a projector is the second screen
    g_at = s;
    g_show = CreateWindowExW(WS_EX_TOPMOST, L"AccessibleOfficeShow", L"Slide show", WS_POPUP, r.left, r.top, r.right - r.left, r.bottom - r.top, g_slideWin, nullptr, g_inst, nullptr);
    if (!g_show) return;
    IAccPropServices* acc = nullptr;  // a picture for the screen reader, or it would read the drawn letters too
    if (SUCCEEDED(CoCreateInstance(CLSID_AccPropServices, nullptr, CLSCTX_INPROC_SERVER, IID_IAccPropServices, (void**)&acc)) && acc) {
        VARIANT role;
        role.vt = VT_I4;
        role.lVal = ROLE_SYSTEM_GRAPHIC;
        acc->SetHwndProp(g_show, OBJID_CLIENT, CHILDID_SELF, PROPID_ACC_ROLE, role);
        acc->Release();
    }
    if (!g_autoTest) { ShowWindow(g_show, SW_SHOW); SetForegroundWindow(g_show); SetFocus(g_show); }
    g_number.clear();
    g_showStarts = true;  // after the screen reader has said the window
    ShowSlide(s, v.two ? L"On the second screen. " : L"");
    g_showStarts = false;
}

// ---------------------------------------------------------------- narration and video
static bool HasPlace() {  // the recordings lie beside the file, so there has to be one
    if (!g_deck.path.empty() && !g_deck.origin.old) return true;
    if (Ask(L"The recordings are kept in a folder beside the presentation. So the presentation has to be saved first. Save it now?", MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) return false;
    return SaveDeck(false) && !g_deck.path.empty();
}
static void Narrate(bool video) {
    EndTyping();
    if (!HasPlace()) return;
    std::wstring say;
    for (;;) {
        if (video) {
            g_afterDialog = true;
            say = MakeVideo(g_slideWin);
            if (say.empty() || say[0] != L'\x1') break;
            GoToObject(_wtoi(say.c_str() + 1), 0);
            say.clear();
        }
        g_afterDialog = true;
        NarrationEnd e = RecordNarration(g_slideWin, g_s);
        GoToObject(e.slide, e.edit ? kNotes : 0);
        if (e.edit) { GoToText(); Say(L"The notes of slide " + std::to_wstring(e.slide + 1) + L". Ctrl+F5 goes back to recording."); return; }
        if (!e.video) { FocusOn(g_slideList); return; }
        video = true;
    }
    if (!say.empty()) Say(say);
}

// ---------------------------------------------------------------- commands
static void NextPart(int by) {
    HWND v[3] = {g_slideList, g_objList, g_slideText};
    int at = InSlides() ? 0 : InText() ? 2 : 1;
    ListsNow();
    EndTyping();
    at = (at + by + 3) % 3;
    if (at == 2 && !g_deck.CanType(Here())) at = by > 0 ? 0 : 1;
    if (at == 2) GoToText(); else SetFocus(v[at]);
    if (g_autoTest) g_lastSpoken = at == 0 ? SlideName(g_s) : at == 1 ? ObjectLine() : g_model;
}
static void NextBox() {  // Ctrl+Enter
    EndTyping();
    auto v = g_deck.Objects(g_s);
    if (g_o != kNotes && !InSlides()) for (int i = g_o + 1; i < (int)v.size(); ++i) if (v[i].kind == OB_TEXT && !v[i].IsFooter() && !v[i].depth && v[i].ph != "pic") {
        GoToObject(g_s, i);
        GoToText();
        Select(g_model.size(), g_model.size());
        Say(ObjectLine());
        return;
    }
    if (InSlides()) { GoToObject(g_s, 0); GoToText(); if (InText()) Say(ObjectLine()); else FocusOn(g_objList); return; }
    AddSlideAt(g_s + 1, LayoutFor(g_s));
}
static void EnterObject() {
    if (g_deck.CanType(Here())) { GoToText(); if (g_autoTest) g_lastSpoken = g_model; return; }
    pp::Obj o;
    if (!NowObject(o)) return;
    if (o.kind == OB_GROUP) { Say(L"The objects of the group are next in the list."); return; }
    if (o.kind == OB_PICTURE) { Describe(); return; }
    if (o.kind == OB_CHART) { EditChart(); return; }
    Details();
}

static void BackspaceNow();
void SlideCommand(int id) {
    if (!g_slideWin) return;
    BackspaceNow();
    Chosen();
    g_afterDialog = g_listReads = false;
    if (g_show) EndShow();
    if (id != IDP_KEYS && id != IDP_ABOUT) ListsNow();
    if (QuickCommand(QW_SLIDES, g_slideWin, id)) return;
    switch (id) {
    case IDP_NEW: NewDeck(); break;
    case IDP_OPEN: AskDeck(); break;
    case IDP_SAVE: SaveDeck(false); break;
    case IDP_SAVEAS: SaveDeck(true); break;
    case IDP_PDF: Say(SaveDeckAsPdf()); break;
    case IDP_INFO: Information(); break;
    case IDP_PRINT: PrintDeck(); break;
    case IDP_COMMENT: NewComment(); break;
    case IDP_COMMENTS: CommentsList(); break;
    case IDP_CHARTDATA: EditChart(); break;
    case IDP_APPEAR: Appear(); break;
    case IDP_CLOSE: PostMessageW(g_slideWin, WM_CLOSE, 0, 0); break;
    case IDP_UNDO: UndoRedo(true); break;
    case IDP_REDO: UndoRedo(false); break;
    case IDP_CUT: Copy(true); break;
    case IDP_COPY: Copy(false); break;
    case IDP_PASTE: Paste(); break;
    case IDP_DELETE:
        if (InText()) { SendMessageW(g_slideText, WM_KEYDOWN, VK_DELETE, 0); break; }
        if (InSlides()) DeleteSlideNow(); else DeleteObjectNow();
        break;
    case IDP_SELALL: if (InText()) { SendMessageW(g_slideText, EM_SETSEL, 0, -1); if (g_model.empty() || !ReadsLooks(g_slideText)) Say(g_model.empty() ? L"blank" : L"All of the text selected"); } else Say(L"Select All works in a text."); break;
    case IDP_FIND: FindDialog(false); break;
    case IDP_FINDNEXT: FindIt(false); break;
    case IDP_FINDPREV: FindIt(true); break;
    case IDP_REPLACE: FindDialog(true); break;
    case IDP_GOTO: {
        std::wstring v;
        if (!AskText(L"Go to Slide", L"&Number, from 1 to " + std::to_wstring(g_deck.Count()) + L", or a word of the title:", v)) break;
        int n = _wtoi(v.c_str());
        if (n >= 1 && n <= g_deck.Count()) { GoSlide(n - 1); break; }
        std::wstring w = Low(v);
        bool found = false;
        for (int k = 1; k <= g_deck.Count() && !found && !w.empty(); ++k) { int s = (g_s + k) % g_deck.Count(); if (Low(g_deck.Title(s)).find(w) != std::wstring::npos) { GoSlide(s); found = true; } }
        if (!found) Say(L"There is no slide " + v + L".");
        break;
    }
    case IDP_EDIT: if (InSlides()) FocusOn(g_objList); EnterObject(); break;
    case IDP_DUPLICATE: {
        pp::Obj o;
        if (!NowObject(o)) { Say(L"Choose an object in the list first."); break; }
        if (Change(L"duplicating an object", [&] {
                std::wstring err;
                int n = g_deck.CopyObject(g_s, g_o, g_s, err);
                if (n < 0) return err.empty() ? std::wstring(L"The object could not be copied.") : err;
                g_o = n;
                auto v = g_deck.Objects(g_s);
                Box b = g_deck.Place(g_s, v[n]);
                if (b.ok) { b.x += 360000; b.y += 360000; g_deck.SetPlace(g_s, n, b); }  // not exactly on the first one
                return std::wstring();
            })) Say(L"Duplicated: " + Own(ObjectLine()));
        break;
    }
    case IDP_NEWSLIDE: NewSlide(false); break;
    case IDP_NEWSLIDEAS: NewSlide(true); break;
    case IDP_FROMTEXT: FromText(); break;
    case IDP_LAYOUT: ChangeLayout(); break;
    case IDP_DUPSLIDE: if (Change(L"duplicating a slide", [&] { std::wstring no = g_deck.DuplicateSlide(g_s); if (no.empty()) { ++g_s; g_o = 0; } return no; })) { FocusOn(g_slideList); Say(L"Duplicated as slide " + Own(SlideName(g_s))); } break;
    case IDP_DELSLIDE: DeleteSlideNow(); break;
    case IDP_EARLIER: case IDP_LATER:
        if (InSlides()) MoveSlideNow(id == IDP_LATER); else if (InText()) MoveParagraph(id == IDP_LATER); else MoveObjectNow(id == IDP_LATER);
        break;
    case IDP_HIDE: {
        bool on = !g_deck.Hidden(g_s);
        if (Change(on ? L"hiding a slide" : L"showing a slide", [&] { g_deck.SetHidden(g_s, on); return std::wstring(); }, true)) Say(on ? L"The slide is left out of the slide show." : L"The slide is in the slide show again.");
        break;
    }
    case IDP_TRANSITION: SlideTransition(); break;
    case IDP_BACKGROUND: Background(); break;
    case IDP_FOOTERS: Footers(); break;
    case IDP_FILL: FillColor(); break;
    case IDP_COLORS: Colors(); break;
    case IDP_NEXTSLIDE: GoSlide(g_s + 1); break;
    case IDP_PREVSLIDE: GoSlide(g_s - 1); break;
    case IDP_FIRSTSLIDE: GoSlide(0); break;
    case IDP_LASTSLIDE: GoSlide(g_deck.Count() - 1); break;
    case IDP_TEXTBOX: InsertTextBox(); break;
    case IDP_PICTURE: InsertPicture(); break;
    case IDP_TABLE: InsertTable(); break;
    case IDP_CHART: InsertChart(); break;
    case IDP_SHAPE: InsertShape(); break;
    case IDP_LINK: InsertLink(); break;
    case IDP_NEXTBOX: NextBox(); break;
    case IDP_BOLD: Toggle("b", L"bold"); break;
    case IDP_ITALIC: Toggle("i", L"italic"); break;
    case IDP_UNDERLINE: Toggle("u", L"underlined"); break;
    case IDP_LARGER: SetSize(Larger, 0); break;
    case IDP_SMALLER: SetSize(Smaller, 0); break;
    case IDP_FONTSIZE: AskSize(); break;
    case IDP_FONT: ChooseLetters(); break;
    case IDP_COLOR: LetterColor(); break;
    case IDP_LEFT: Align("l", L"Aligned left"); break;
    case IDP_CENTER: Align("ctr", L"Centered"); break;
    case IDP_RIGHT: Align("r", L"Aligned right"); break;
    case IDP_JUSTIFY: Align("just", L"Justified"); break;
    case IDP_BULLETS: Bullets(false); break;
    case IDP_NUMBERING: Bullets(true); break;
    case IDP_LOWER: ChangeLevel(1); break;
    case IDP_HIGHER: ChangeLevel(-1); break;
    case IDP_ALT: Describe(); break;
    case IDP_PLACE: PlaceObject(); break;
    case IDP_ROWABOVE: TableChange(true, true, false); break;
    case IDP_ROWBELOW: TableChange(true, true, true); break;
    case IDP_COLLEFT: TableChange(false, true, false); break;
    case IDP_COLRIGHT: TableChange(false, true, true); break;
    case IDP_DELROW: TableChange(true, false, false); break;
    case IDP_DELCOL: TableChange(false, false, false); break;
    case IDP_HEADROW: HeadRow(); break;
    case IDP_CELLLEFT: CellKey(0, -1); break;
    case IDP_CELLRIGHT: CellKey(0, 1); break;
    case IDP_CELLUP: CellKey(-1, 0); break;
    case IDP_CELLDOWN: CellKey(1, 0); break;
    case IDP_WHERE: Say(Where1()); break;
    case IDP_DETAILS: Details(); break;
    case IDP_READSLIDE: Say(SlideText(g_s)); break;
    case IDP_READALL: SlidesReadText(); break;
    case IDP_CHECK: Check(); break;
    case IDP_NOTES: {
        static int back;
        static bool text;
        if (g_o == kNotes) {
            GoToObject(g_s, back);
            if (text && g_deck.CanType(Here())) GoToText(); else FocusOn(g_objList);
            if (InText()) Say(ObjectLine());
            break;
        }
        back = g_o;
        text = InText();
        GoToObject(g_s, kNotes);
        GoToText();
        Say(ObjectLine());
        break;
    }
    case IDP_NEXTPANE: NextPart(1); break;
    case IDP_PREVPANE: NextPart(-1); break;
    case IDP_SHOW: StartShow(0); break;
    case IDP_SHOWHERE: StartShow(g_s); break;
    case IDP_NARRATE: Narrate(false); break;
    case IDP_VIDEO: Narrate(true); break;
    case IDP_KEYS: Show(L"Keyboard Shortcuts for Presentations", kSlideKeys); break;
    case IDP_ABOUT: g_afterDialog = true; ShowAbout(g_slideWin); break;
    }
    g_afterDialog = false;
}

// ---------------------------------------------------------------- the menu of the Applications key and the right mouse button
static void AddTableItems(ContextMenu& m) { m.Sub(L"&Table", {IDP_ROWABOVE, IDP_ROWBELOW, IDP_COLLEFT, IDP_COLRIGHT, 0, IDP_DELROW, IDP_DELCOL, 0, IDP_HEADROW}); }
void SlidesMenu(POINT p) {  // the list of slides
    ContextMenu m;
    m.Add({IDP_NEWSLIDE, IDP_NEWSLIDEAS, IDP_DUPSLIDE, IDP_DELSLIDE});
    m.Line();
    m.Add({IDP_CUT, IDP_COPY});
    if (CountClipboardFormats() > 0) m.Add({IDP_PASTE});
    m.Line();
    m.Add({IDP_EARLIER, IDP_LATER, IDP_LAYOUT});
    ContextItem hide;
    hide.id = IDP_HIDE;
    hide.checked = g_deck.Hidden(g_s);
    m.items.push_back(hide);
    m.Add({IDP_TRANSITION, IDP_BACKGROUND, IDP_FOOTERS});
    m.Line();
    m.Add({IDP_READSLIDE, IDP_NOTES, IDP_COMMENT, IDP_SHOWHERE, IDP_NARRATE, IDP_VIDEO, IDG_COMMANDS});
    m.Show(g_slideWin, p);
}
void ObjectMenu(POINT p) {  // the list of objects, and the picture of the slide
    pp::Obj o;
    bool notes = g_o == kNotes, there = !notes && NowObject(o), type = g_deck.CanType(Here());
    ContextMenu m;
    if (type || (there && o.kind == OB_TABLE)) m.Add({IDP_EDIT});
    if (there) {
        if (o.kind == OB_CHART) m.Add({IDP_CHARTDATA});
        m.Add({IDP_ALT, IDP_PLACE, IDP_APPEAR});
        if (o.kind == OB_TEXT && !o.IsFooter()) m.Add({IDP_FILL});
        m.Line();
        m.Add({IDP_CUT, IDP_COPY});
    } else if (notes) m.Add({IDP_COPY});
    if (!notes && CountClipboardFormats() > 0) m.Add({IDP_PASTE});
    if (there) {
        m.Add({IDP_DUPLICATE, IDP_DELETE});
        m.Line();
        m.Add({IDP_EARLIER, IDP_LATER});
        if (type) m.Sub(L"Te&xt", {IDP_BOLD, IDP_ITALIC, IDP_UNDERLINE, IDP_FONT, IDP_FONTSIZE, IDP_COLOR, 0, IDP_LEFT, IDP_CENTER, IDP_RIGHT, 0, IDP_LINK});
    }
    m.Line();
    if (!notes) m.Sub(L"&Insert", {IDP_TEXTBOX, IDP_PICTURE, IDP_TABLE, IDP_CHART, IDP_SHAPE});
    if (notes) m.Add({IDP_NARRATE, IDP_VIDEO});
    m.Add({IDP_COMMENT});
    if (there) m.Add({IDP_DETAILS});
    m.Add({IDP_WHERE, IDG_COMMANDS});
    m.Show(g_slideWin, p);
}
static void ListMenu(HWND list, const POINT* at) {
    Chosen();
    ListsNow();
    Awake();
    POINT p;
    if (at) {
        LRESULT i = SendMessageW(list, LB_ITEMFROMPOINT, 0, MAKELPARAM(at->x, at->y));
        if (!HIWORD(i) && LOWORD(i) != SendMessageW(list, LB_GETCURSEL, 0, 0)) {
            SendMessageW(list, LB_SETCURSEL, LOWORD(i), 0);
            SendMessageW(g_slideWin, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(list), LBN_SELCHANGE), (LPARAM)list);
        }
        p = *at;
        ClientToScreen(list, &p);
    } else p = ListPlace(list);
    if (list == g_slideList) SlidesMenu(p); else ObjectMenu(p);
}

// ---------------------------------------------------------------- the three parts
static LRESULT CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) ListMenu(h, ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    bool slides = h == g_slideList;
    if (m == WM_KILLFOCUS || m == WM_LBUTTONDOWN || (m == WM_KEYDOWN && !(w >= VK_PRIOR && w <= VK_DOWN) && w != VK_CONTROL && w != VK_SHIFT)) Chosen();
    if (m == WM_GETDLGCODE) return DLGC_WANTALLKEYS | DLGC_WANTARROWS;
    if (m == WM_SETFOCUS && !g_autoTest) { g_asleep = h; Picture(); return 0; }
    if (m == WM_KILLFOCUS && g_asleep == h) { g_asleep = nullptr; return 0; }
    if (m == WM_KEYDOWN) {
        g_listReads = false;
        bool ctrl = CtrlDown();
        switch (w) {
        case VK_RETURN: if (!ctrl) { if (slides) { SetFocus(g_objList); if (g_autoTest) g_lastSpoken = ObjectLine(); } else { g_afterDialog = false; EnterObject(); g_afterDialog = false; } } return 0;
        case VK_TAB: if (!ctrl) NextPart(ShiftDown() ? -1 : 1); return 0;
        case VK_ESCAPE: if (!slides) { SetFocus(g_slideList); if (g_autoTest) g_lastSpoken = SlideName(g_s); } return 0;
        case VK_DELETE: SlideCommand(IDP_DELETE); return 0;
        case VK_SPACE: SlideCommand(slides ? IDP_READSLIDE : IDP_DETAILS); return 0;
        }
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_TAB || w == VK_ESCAPE || w == VK_SPACE)) return 0;
    if ((m == WM_KEYDOWN && w != VK_CONTROL && w != VK_SHIFT) || m == WM_CHAR || m == WM_LBUTTONDOWN || m == WM_MOUSEWHEEL) Awake();
    if (m == WM_LBUTTONDBLCLK) { LRESULT r = CallWindowProcW(g_listProc, h, m, w, l); if (slides) SetFocus(g_objList); else EnterObject(); return r; }
    return CallWindowProcW(g_listProc, h, m, w, l);
}

// After an arrow: what is different in the paragraph the caret came to
static void TellParagraph(int before, size_t was) {
    size_t a, b;
    Selection(a, b);
    if (b < g_model.size() && g_model[b] == L'\xFFFC' && b != was) {
        const Node* tx = g_deck.Body(Here());
        std::wstring all = SpokenText(tx), plain = PlainText(tx);
        size_t skip = 0;  // the equation in words: what SpokenText has in its place
        for (size_t i = 0; i < b; ++i) if (plain[i] == L'\xFFFC') ++skip;
        if (!skip && all.size() > b) { size_t rest = plain.size() - b - 1; Say(all.substr(b, all.size() - rest - b)); } else Say(L"equation");
        return;
    }
    int now = ParaNumber(b);
    if (now == before) return;
    auto l = g_deck.ParaLooks(Here());
    if (now >= (int)l.size() || before >= (int)l.size()) return;
    if (l[now].level != l[before].level) SendSpeech(L"Level " + std::to_wstring(l[now].level + 1), false);
    else if (l[now].bullet != l[before].bullet) SendSpeech(BulletWords(l[now]), false);
}
// The key w moved the caret. NVDA reads the text there; where letters stand out (bold, a link ...) the program reads it in
// its place and says so.
static LetterLook LookOfRun(const std::vector<pp::Deck::LookRun>& runs, size_t at, size_t to, size_t* end = nullptr) {
    LetterLook k;
    if (end) *end = to;
    for (auto& r : runs) {
        if (r.to <= at) continue;
        if (r.from > at) { if (end) *end = std::min(to, r.from); break; }
        k.link = r.link;
        if (ReadsLooks(g_slideText) ? LooksWanted(g_slideText).letters : SaysFormat()) k.effects = (r.b ? CFE_BOLD : 0) | (r.i ? CFE_ITALIC : 0) | (r.u && !r.link ? CFE_UNDERLINE : 0);
        if (end) *end = std::min(to, r.to);
        break;
    }
    return k;
}
static void TellMove(WPARAM w, bool ctrl, int before, size_t was) {
    size_t a, b;
    Selection(a, b);
    auto runs = g_deck.LookRuns(Here());
    if (ReadsLooks(g_slideText) || runs.empty() || a != b || b == was || (b < g_model.size() && g_model[b] == L'\xFFFC')) { TellParagraph(before, was); return; }
    bool updown = w == VK_UP || w == VK_DOWN;
    if ((!ctrl && (updown || w == VK_PRIOR || w == VK_NEXT)) || (ctrl && (updown || w == VK_HOME || w == VK_END))) {
        size_t from, to;
        if (updown && ctrl) { from = b; to = std::min(g_model.find(L'\n', b), g_model.size()); }
        else {
            DWORD x = 0, y = 0;
            SendMessageW(g_slideText, EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
            LRESULT start = SendMessageW(g_slideText, EM_LINEINDEX, SendMessageW(g_slideText, EM_LINEFROMCHAR, y, 0), 0);
            from = FromBox(g_shown, start);
            to = FromBox(g_shown, start + SendMessageW(g_slideText, EM_LINELENGTH, start, 0));
        }
        bool any = false;
        std::wstring only, s = TextWithLooks(g_model.substr(from, to - from), from, LetterLook(), [&](size_t at, size_t end, size_t& stop) { return LookOfRun(runs, at, end, &stop); }, any, &only);
        if (!any) { TellParagraph(before, was); return; }
        std::wstring p;
        int now = ParaNumber(b);
        auto l = g_deck.ParaLooks(Here());
        if (now != before && now < (int)l.size() && before < (int)l.size()) p = l[now].level != l[before].level ? L"Level " + std::to_wstring(l[now].level + 1) : l[now].bullet != l[before].bullet ? BulletWords(l[now]) : L"";
        if (NvdaReads()) Say(p.empty() ? s : p + L"  " + s); else Say(p.empty() ? only : p + L". " + only, false);
        return;
    }
    if (LookOfRun(runs, was, was + 1) == LookOfRun(runs, b, b + 1)) { TellParagraph(before, was); return; }
    SayPiece(g_model, b, ctrl, LookOfRun(runs, was, was + 1), LookOfRun(runs, b, b + 1), [](const std::wstring& s, bool now) { Say(s, now); });
}
static void WordBack() {  // Ctrl+Backspace
    size_t a, b;
    Selection(a, b);
    if (a == b) { size_t p = a; while (p > 0 && iswspace(g_model[p - 1]) && g_model[p - 1] != L'\n') --p; while (p > 0 && !iswspace(g_model[p - 1])) --p; if (p == a && p > 0) --p; Select(p, a); }
    SendMessageW(g_slideText, EM_REPLACESEL, TRUE, (LPARAM)L"");
}

// Backspace inside a letter of several signs takes only the last one, and only that sign is said, as in the Word
// window (BackspaceLetter in main.cpp): a moment later, or NVDA would say the whole letter as removed.
static struct { bool on = false; std::wstring say; } g_bs;
static void BackspaceNow() {
    if (!g_bs.on) return;
    g_bs.on = false;
    KillTimer(g_slideText, 1);
    CallWindowProcW(g_textProc, g_slideText, WM_CHAR, VK_BACK, 0);
    Say(g_bs.say);
}
static bool BackspaceSign(HWND h) {
    size_t a, b;
    Selection(a, b);
    if (a != b || b < 2) return false;
    LONG from = b > 40 ? (LONG)b - 40 : 0, to = (LONG)b, s = to - 1;
    std::wstring t = g_model.substr(0, b);
    std::vector<char> st = LetterStops(t, from, to);
    while (s > from && !st[s - from]) --s;
    if (to - s < 2) return false;
    for (LONG i = s; i < to; ++i) if (!PlainLetter(t[i])) return false;
    g_bs.on = true;
    g_bs.say = SignWord(t[to - 1]);
    if (g_autoTest) BackspaceNow(); else SetTimer(h, 1, BackspaceWait(), nullptr);
    return true;
}

// The text for a screen reader that asks how it looks (textacc.h)
static struct SlideWords : TextSource {
    std::wstring t;
    const std::wstring& Text() override { t = g_model; for (auto& c : t) if (c == L'\v') c = L' '; return t; }
    void Selection(size_t& a, size_t& b) override { ::Selection(a, b); }
    void Select(size_t a, size_t b) override { ::Select(a, b); }
    void Line(size_t at, size_t& a, size_t& b) override {
        LRESULT n = SendMessageW(g_slideText, EM_LINEFROMCHAR, BoxPlace(at), 0), x = SendMessageW(g_slideText, EM_LINEINDEX, n, 0), y = SendMessageW(g_slideText, EM_LINEINDEX, n + 1, 0);
        a = x < 0 ? 0 : FromBox(g_shown, x);
        b = y <= x ? g_model.size() : FromBox(g_shown, y);
    }
    TextFace Face(size_t at, size_t to, size_t& end) override {
        TextFace f;
        end = to;
        if (g_o != kNotes && !g_deck.CanType(Here())) return f;
        for (auto& r : g_deck.LookRuns(Here())) {
            if (r.to <= at) continue;
            if (r.from > at) end = std::min(to, r.from); else { f.link = r.link; end = std::min(to, r.to); }
            break;
        }
        CharLook k = g_deck.LookAt(Here(), at + 1);
        f.effects = (k.b ? CFE_BOLD : 0) | (k.i ? CFE_ITALIC : 0) | (k.u ? CFE_UNDERLINE : 0) | (k.baseline > 0 ? CFE_SUPERSCRIPT : k.baseline < 0 ? CFE_SUBSCRIPT : 0);
        f.font = k.font;
        f.size = k.size;
        LONG c = strtol(k.color.c_str(), nullptr, 16);
        f.color = (LONG)RGB((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
        auto l = g_deck.ParaLooks(Here());
        int p = ParaNumber(at);
        if (p >= 0 && p < (int)l.size()) f.align = l[p].align;
        return f;
    }
    bool ReadOnly() override { return GetWindowLongPtrW(g_slideText, GWL_STYLE) & ES_READONLY; }
    std::wstring Name() override { wchar_t n[300]; return std::wstring(n, GetWindowTextW(g_label[2], n, 300)); }
    POINT Where(size_t at) override {
        LRESULT r = SendMessageW(g_slideText, EM_POSFROMCHAR, BoxPlace(at), 0);
        if (r == -1 && at) r = SendMessageW(g_slideText, EM_POSFROMCHAR, BoxPlace(at - 1), 0);
        return r == -1 ? POINT{0, 0} : POINT{(short)LOWORD(r), (short)HIWORD(r)};
    }
    size_t At(POINT p) override { return FromBox(g_shown, LOWORD(SendMessageW(g_slideText, EM_CHARFROMPOS, 0, MAKELPARAM(p.x, p.y)))); }
} g_slideWords;
void SlideTextMenu(const POINT* at) {
    BackspaceNow();
    ListsNow();
    size_t a, b;
    Selection(a, b);
    if (at) { size_t c = g_slideWords.At(*at); if (a == b || c < a || c >= b) { EndTyping(); Select(c, c); a = b = c; } }
    bool lock = GetWindowLongPtrW(g_slideText, GWL_STYLE) & ES_READONLY;
    ContextSpelling word(lock ? std::wstring() : g_model, a, b);
    ContextMenu m;
    word.AddTo(m);
    size_t x, y;
    std::wstring link = g_o == kNotes || lock ? L"" : g_deck.LinkAt(Here(), a, x, y);
    if (!link.empty()) { m.Add(IDP_LINK, L"Change the &Link...\tCtrl+K"); m.Line(); }
    if (a != b) { if (!lock) m.Add({IDP_CUT}); m.Add({IDP_COPY}); }
    if (!lock && IsClipboardFormatAvailable(CF_UNICODETEXT)) m.Add({IDP_PASTE});
    if (!g_model.empty()) m.Add({IDP_SELALL});
    m.Line();
    if (!lock && g_o != kNotes) {
        m.Add({IDP_BOLD, IDP_ITALIC, IDP_UNDERLINE, IDP_FONT, IDP_FONTSIZE, IDP_COLOR});
        if (a != b && link.empty()) m.Add({IDP_LINK});
        m.Line();
        m.Sub(L"P&aragraph", {IDP_BULLETS, IDP_NUMBERING, IDP_LOWER, IDP_HIGHER, 0, IDP_EARLIER, IDP_LATER, 0, IDP_LEFT, IDP_CENTER, IDP_RIGHT, IDP_JUSTIFY});
        if (g_r >= 0) AddTableItems(m);
        m.Add({IDP_COMMENT});
    }
    if (g_o == kNotes) m.Add({IDP_NARRATE, IDP_VIDEO});
    m.Add({IDP_WHERE, IDG_COMMANDS});
    POINT p;
    if (at) { p = *at; ClientToScreen(g_slideText, &p); } else p = BelowInBox(g_slideText, g_slideWords.Where(b));
    int id = m.Show(g_slideWin, p);
    std::wstring with = word.Chosen(id);
    if (!with.empty()) {
        EndTyping();
        if (Change(L"spelling", [&] { std::wstring no = g_deck.Replace(Here(), word.a, word.b, with); if (no.empty() && g_o != kNotes) Fit(g_deck, Here()); return no; })) {
            FillText();
            Select(word.a + with.size(), word.a + with.size());
            SayAfter(L"Changed to " + with);
        }
    }
    if (id == CX_LEARN) { SpellLearn(word.word); SayAfter(word.word + L" is in the dictionary."); }
}
static size_t ParaAfter(size_t b) { size_t p = g_model.find(L'\n', b); return p == std::wstring::npos ? g_model.size() : p + 1; }
static size_t ParaStart(size_t b) {  // of this paragraph, or of the one before when b is there already
    size_t p = b ? g_model.rfind(L'\n', b - 1) : std::wstring::npos;
    p = p == std::wstring::npos ? 0 : p + 1;
    if (p == b && p) { p = p > 1 ? g_model.rfind(L'\n', p - 2) : std::wstring::npos; p = p == std::wstring::npos ? 0 : p + 1; }
    return p;
}
// What an ordinary edit box leaves out: Ctrl+Shift with Up and Down by paragraphs, Shift with Up in the first line and
// Down in the last one, Page Up and Page Down in a text that is shown as a whole. False: the box does it.
static bool MoveInText(HWND h, WPARAM w, bool ctrl, bool shift) {
    static size_t from;  // where the selection began
    size_t a, b;
    Selection(a, b);
    if (a == b) from = a;
    bool down = w == VK_DOWN || w == VK_NEXT, page = w == VK_NEXT || w == VK_PRIOR;
    if ((!page && w != VK_DOWN && w != VK_UP) || (!page && !shift) || (page && ctrl)) return false;
    size_t c = b == from ? a : b, to;
    int line = (int)SendMessageW(h, EM_LINEFROMCHAR, BoxPlace(c), 0), lines = (int)SendMessageW(h, EM_GETLINECOUNT, 0, 0);
    if (ctrl) to = down ? ParaAfter(c) : ParaStart(c);
    else if (down ? line >= lines - 1 : line == 0) { if (!shift) return false; to = down ? g_model.size() : 0; }
    else if (page) {
        RECT rc;
        GetClientRect(h, &rc);
        POINTL p{};
        LRESULT end = SendMessageW(h, EM_POSFROMCHAR, SendMessageW(h, EM_LINEINDEX, lines - 1, 0), 0);
        p.y = end == -1 ? rc.bottom : (short)HIWORD(end);
        if (SendMessageW(h, EM_GETFIRSTVISIBLELINE, 0, 0) > 0 || p.y >= rc.bottom) return false;
        to = down ? FromBox(g_shown, SendMessageW(h, EM_LINEINDEX, lines - 1, 0)) : 0;
    } else return false;
    Select(shift ? c == b && a != b ? a : from : to, to);
    return true;
}
static LRESULT CALLBACK TextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) SlideTextMenu(ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    LRESULT answer;
    if (TextMessage(h, m, w, l, answer)) return answer;
    if (g_bs.on && ((m == WM_TIMER && w == 1) || m == WM_KEYDOWN || m == WM_CHAR || m == WM_LBUTTONDOWN || m == WM_KILLFOCUS || m == WM_PASTE || m == WM_CUT)) {
        BackspaceNow();
        if (m == WM_TIMER) return 0;
    }
    switch (m) {
    case WM_GETDLGCODE: return DLGC_WANTALLKEYS | CallWindowProcW(g_textProc, h, m, w, l);
    case WM_UNDO: case EM_UNDO: UndoRedo(true); return 0;
    case WM_KEYDOWN: {
        bool ctrl = CtrlDown(), shift = ShiftDown();
        size_t a, b;
        if (w == VK_TAB) {
            if (ctrl) { if (!(GetWindowLongPtrW(h, GWL_STYLE) & ES_READONLY)) SendMessageW(h, EM_REPLACESEL, TRUE, (LPARAM)L"\t"); }
            else if (g_r >= 0) { if (!CellStep(0, shift ? -1 : 1, true)) { if (shift) Say(L"First cell"); else { pp::Obj o; NowObject(o); g_r = g_deck.TableOf(o).rows - 1; TableChange(true, true, true, 0); } } }
            else {
                // a title has no levels: Tab goes on to the text of the slide
                pp::Obj o;
                bool more = false;
                if (!shift && g_o != kNotes && NowObject(o) && o.IsTitle()) { auto v = g_deck.Objects(g_s); for (int i = g_o + 1; i < (int)v.size(); ++i) more |= v[i].kind == OB_TEXT && !v[i].IsFooter() && !v[i].depth && v[i].ph != "pic"; }
                if (more) NextBox(); else ChangeLevel(shift ? -1 : 1);
            }
            return 0;
        }
        if (w == VK_ESCAPE) { ListsNow(); EndTyping(); SetFocus(g_objList); if (g_autoTest) g_lastSpoken = ObjectLine(); return 0; }
        if (w == VK_RETURN) { g_soft = shift && !ctrl; return 0; }
        if (w == VK_BACK && ctrl) { WordBack(); return 0; }
        if (w == VK_UP || w == VK_DOWN || w == VK_LEFT || w == VK_RIGHT || w == VK_HOME || w == VK_END || w == VK_PRIOR || w == VK_NEXT) {
            Selection(a, b);
            int before = ParaNumber(b);
            LooksKey(h);
            if (ctrl && (w == VK_UP || w == VK_DOWN) && !shift) {  // by paragraph
                size_t p = w == VK_DOWN ? ParaAfter(b) : ParaStart(b);
                Select(p, p);
                EndTyping();
                TellMove(w, true, before, b);
                TextSelectionMoved(h);
                return 0;
            }
            DWORD x = 0, y = 0;
            SendMessageW(h, EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
            int line = (int)SendMessageW(h, EM_LINEFROMCHAR, y, 0), lines = (int)SendMessageW(h, EM_GETLINECOUNT, 0, 0);
            if (g_r >= 0 && !shift && !ctrl && ((w == VK_UP && line == 0) || (w == VK_DOWN && line >= lines - 1))) {
                if (!CellStep(w == VK_UP ? -1 : 1, 0, false, true, true)) Say(w == VK_UP ? L"First row" : L"Last row");
                return 0;
            }
            LRESULT r = MoveInText(h, w, ctrl, shift) ? 0 : CallWindowProcW(g_textProc, h, m, w, l);
            g_next.on = false;
            if (!shift) TellMove(w, ctrl, before, b);
            size_t c, d;
            Selection(c, d);
            if (d != b) EndTyping();
            TextSelectionMoved(h);
            return r;
        }
        break;
    }
    case WM_CHAR:
        if (w == VK_BACK && !(GetWindowLongPtrW(h, GWL_STYLE) & ES_READONLY) && BackspaceSign(h)) return 0;
        if (w == VK_TAB || w == VK_ESCAPE || w == 0x7F || (w < 32 && w != VK_RETURN && w != VK_BACK)) return 0;
        if (w == VK_RETURN) {
            if (CtrlDown()) return 0;
            LRESULT r = CallWindowProcW(g_textProc, h, m, w, l);
            g_soft = false;
            return r;
        }
        break;
    case WM_LBUTTONDOWN: g_next.on = false; EndTyping(); break;
    }
    return CallWindowProcW(g_textProc, h, m, w, l);
}

static LRESULT CALLBACK ViewProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc0 = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HDC dc = CreateCompatibleDC(dc0);
        HBITMAP bm = CreateCompatibleBitmap(dc0, std::max(1L, rc.right), std::max(1L, rc.bottom)), old = (HBITMAP)SelectObject(dc, bm);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_APPWORKSPACE));
        InflateRect(&rc, -8, -8);
        if (g_deck.Count()) DrawSlide(dc, rc, g_deck, g_s, InSlides() ? -1 : g_o == kNotes ? -1 : g_o);
        GetClientRect(h, &rc);
        BitBlt(dc0, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bm);
        DeleteDC(dc);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_LBUTTONDOWN && g_deck.Count()) {  // the front object at this place
        RECT rc;
        GetClientRect(h, &rc);
        InflateRect(&rc, -8, -8);
        double sw, sh;
        g_deck.Size(sw, sh);
        double k = std::min((rc.right - rc.left) / sw, (rc.bottom - rc.top) / sh), x = (GET_X_LPARAM(l) - rc.left - ((rc.right - rc.left) - sw * k) / 2) / k, y = (GET_Y_LPARAM(l) - rc.top - ((rc.bottom - rc.top) - sh * k) / 2) / k;
        auto v = g_deck.Objects(g_s);
        for (size_t i = v.size(); i-- > 0;) { Box b = g_deck.Place(g_s, v[i]); if (b.ok && v[i].kind != OB_GROUP && x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h) { GoToObject(g_s, (int)i); SetFocus(g_objList); break; } }
        return 0;
    }
    if (m == WM_LBUTTONDBLCLK) { EnterObject(); return 0; }
    if (m == WM_RBUTTONUP && g_deck.Count()) {
        ListsNow();
        SendMessageW(h, WM_LBUTTONDOWN, 0, l);
        if (InText()) SetFocus(g_objList);
        POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ClientToScreen(h, &p);
        if (InSlides()) SlidesMenu(p); else ObjectMenu(p);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---------------------------------------------------------------- the window
static int Scale(int px) {
    typedef UINT(WINAPI * Fn)(HWND);
    static Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT d = fn && g_slideWin ? fn(g_slideWin) : 96;
    return MulDiv(px, d ? d : 96, 96);
}
static void Layout() {
    if (!g_view) return;
    RECT rc, sr;
    GetClientRect(g_slideWin, &rc);
    SendMessageW(g_bar, WM_SIZE, 0, 0);
    GetWindowRect(g_bar, &sr);
    int parts[2] = {rc.right / 2, -1};
    SendMessageW(g_bar, SB_SETPARTS, 2, (LPARAM)parts);
    int h = std::max(0, (int)(rc.bottom - (sr.bottom - sr.top))), lab = Scale(22), pad = Scale(6), left = std::min(Scale(280), (int)rc.right / 3), low = std::max(Scale(150), h * 36 / 100);
    int x = left + pad, w = std::max(0, (int)rc.right - x - pad), y = std::max(0, h - low), half = w * 45 / 100;
    MoveWindow(g_label[0], pad, pad, left - pad, lab, TRUE);
    MoveWindow(g_slideList, pad, pad + lab, left - pad, std::max(0, h - lab - 2 * pad), TRUE);
    MoveWindow(g_view, x, pad, w, std::max(0, y - 2 * pad), TRUE);
    MoveWindow(g_label[1], x, y, half, lab, TRUE);
    MoveWindow(g_objList, x, y + lab, half, std::max(0, low - lab - pad), TRUE);
    MoveWindow(g_label[2], x + half + pad, y, std::max(0, w - half - pad), lab, TRUE);
    MoveWindow(g_slideText, x + half + pad, y + lab, std::max(0, w - half - pad), std::max(0, low - lab - pad), TRUE);
}
static void Fonts() {
    static HFONT f;
    if (f) DeleteObject(f);
    f = CreateFontW(-Scale(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Nirmala UI");
    for (HWND h : {g_label[0], g_label[1], g_label[2], g_slideList, g_objList, g_slideText}) SendMessageW(h, WM_SETFONT, (WPARAM)f, TRUE);
}

static void MakeText() {
    g_slideText = CreateWindowExW(WS_EX_CLIENTEDGE, TextClass(L"EDIT"), L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | ES_NOHIDESEL,
                                  0, 0, 0, 0, g_slideWin, (HMENU)(UINT_PTR)kIds[2], g_inst, nullptr);
    SendMessageW(g_slideText, EM_SETLIMITTEXT, 10000000, 0);
    g_textProc = (WNDPROC)SetWindowLongPtrW(g_slideText, GWLP_WNDPROC, (LONG_PTR)TextProc);
    SetTextSource(g_slideText, &g_slideWords);
}

static LRESULT CALLBACK DeckProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static HWND last;  // the part that had the focus
    switch (m) {
    case WM_CREATE: {
        g_slideWin = h;
        last = nullptr;
        auto make = [&](const wchar_t* cls, const wchar_t* text, DWORD ex, DWORD st, int id) { return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | st, 0, 0, 0, 0, h, (HMENU)(UINT_PTR)id, g_inst, nullptr); };
        // each name stands before its part, so the screen reader takes it as the name
        g_label[0] = make(L"STATIC", L"Slides", 0, SS_NOPREFIX, 0);
        g_slideList = make(L"LISTBOX", L"", WS_EX_CLIENTEDGE, WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, kIds[0]);
        g_label[1] = make(L"STATIC", L"Objects", 0, SS_NOPREFIX, 0);
        g_objList = make(L"LISTBOX", L"", WS_EX_CLIENTEDGE, WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, kIds[1]);
        g_label[2] = make(L"STATIC", L"Text", 0, SS_NOPREFIX, 0);
        MakeText();
        g_view = make(L"AccessibleOfficeSlide", L"", 0, 0, 0);
        g_bar = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, h, nullptr, g_inst, nullptr);
        g_listProc = (WNDPROC)SetWindowLongPtrW(g_slideList, GWLP_WNDPROC, (LONG_PTR)ListProc);
        SetWindowLongPtrW(g_objList, GWLP_WNDPROC, (LONG_PTR)ListProc);
        g_slideNames.clear();
        g_objNames.clear();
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
    case WM_SETTINGCHANGE: case WM_SYSCOLORCHANGE: InvalidateRect(h, nullptr, TRUE); break;
    case WM_SETFOCUS: SetFocus(last ? last : g_slideList); return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { HWND f = GetFocus(); if (f == g_slideList || f == g_objList || f == g_slideText) last = f; }
        else {
            if (WantsTextClass(g_slideText)) {  // NVDA was started after the window
                bool here = last == g_slideText;
                size_t a, b;
                Selection(a, b);
                bool lock = GetWindowLongPtrW(g_slideText, GWL_STYLE) & ES_READONLY;
                g_filling = true;
                DestroyWindow(g_slideText);
                MakeText();
                SetWindowPos(g_slideText, g_label[2], 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);  // after its name
                SetWindowTextW(g_slideText, g_shown.c_str());
                SendMessageW(g_slideText, EM_SETREADONLY, lock, 0);
                Fonts();
                Layout();
                Select(a, b);
                g_filling = false;
                if (here) last = g_slideText;
            }
            SetFocus(last ? last : g_slideList);
        }
        return 0;
    case WM_TIMER:
        if (w == kChosen) Chosen();
        if (w == kLists) ListsNow();
        if (w == kPicture) { KillTimer(h, kPicture); InvalidateRect(g_view, nullptr, FALSE); }
        if (w == kLater) { KillTimer(h, kLater); std::wstring s; s.swap(g_later); if (!s.empty()) SendSpeech(s, false); }
        return 0;
    case WM_COMMAND:
        if (l) {
            if ((HWND)l == g_slideList && HIWORD(w) == LBN_SELCHANGE) { int s = (int)SendMessageW(g_slideList, LB_GETCURSEL, 0, 0); if (s >= 0 && g_autoTest) { if (s != g_s) { GoToObject(s, 0); g_lastSpoken = SlideName(s); } } else if (s >= 0) { g_chosen = s; SetTimer(h, kChosen, 60, nullptr); } }
            if ((HWND)l == g_objList && HIWORD(w) == LBN_SELCHANGE) { int o = (int)SendMessageW(g_objList, LB_GETCURSEL, 0, 0); if (o >= 0) { GoToObject(g_s, o == (int)g_objNames.size() - 1 ? kNotes : o); if (g_autoTest) g_lastSpoken = g_objNames[o]; } }
            if ((HWND)l == g_slideText && HIWORD(w) == EN_CHANGE) { TakeTyping(); TextWasChanged(g_slideText); }
            if (HIWORD(w) == LBN_SETFOCUS || (HWND)l == g_slideText) Picture();
            return 0;
        }
        g_fromMenu = HIWORD(w) == 0;
        SlideCommand(LOWORD(w));
        g_fromMenu = false;
        return 0;
    case WM_CLOSE: if (g_show) { EndShow(); return 0; } if (MayLeave()) CloseDeckWindow(); g_afterDialog = false; return 0;
    case WM_QUERYENDSESSION: GuardKeepAll(); return TRUE;
    case WM_ENDSESSION: if (w) EndSession(); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool MakeWindow() {
    if (g_slideWin) return true;
    static bool done;
    if (!done) {
        done = true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DeckProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)GetClassLongPtrW(g_main, GCLP_HICON);
        wc.hIconSm = (HICON)GetClassLongPtrW(g_main, GCLP_HICONSM);
        wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"AccessibleOfficeSlides";
        wc.lpszMenuName = MAKEINTRESOURCEW(IDR_SLIDEMENU);
        RegisterClassExW(&wc);
        wc.lpfnWndProc = ViewProc;
        wc.style = CS_DBLCLKS;
        wc.hbrBackground = nullptr;
        wc.lpszClassName = L"AccessibleOfficeSlide";
        wc.lpszMenuName = nullptr;
        RegisterClassExW(&wc);
        g_keys = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_SLIDEACCEL));
    }
    CreateWindowExW(0, L"AccessibleOfficeSlides", AppTitle(APP_SLIDE).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1120, 780, nullptr, nullptr, g_inst, nullptr);
    return g_slideWin != nullptr;
}
void ShowDeck() {
    if (!g_slideWin) return;
    ComeForward(g_slideWin);
}
// The open presentation is a copy of unsaved work that belongs to this file.
void DeckWasKept(const std::wstring& path) {
    g_deck.path = path;
    g_deck.keepIds = std::max(g_deck.keepIds, nar::Store::TopSlide(path));
    g_deck.NeedsSaving();
    g_fileTime = FileTimeOf(path);
    Title();
}
void CloseDeckWindow() {
    if (g_show) { HWND s = g_show; g_show = nullptr; DestroyWindow(s); }
    HWND h = g_slideWin;
    for (UINT_PTR t : {kLater, kLists, kPicture, kChosen}) KillTimer(h, t);
    g_chosen = -1;
    g_later.clear();
    g_filling = true;
    g_slideWin = g_slideList = g_objList = g_slideText = g_view = g_bar = g_label[0] = g_label[1] = g_label[2] = nullptr;
    DestroyWindow(h);
    g_filling = false;
    g_deck = Deck();
    g_shown.clear();
    g_model.clear();
    GuardSaved(KEPT_SLIDES);
    WindowClosed();
}
bool SlideKeys(MSG* msg) {
    if (!g_slideWin || (msg->hwnd != g_slideWin && !IsChild(g_slideWin, msg->hwnd))) return false;
    // AltGr types signs of many keyboards and comes as Ctrl+Alt: only the arrows are shortcuts with it
    if ((msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) && CtrlDown() && AltDown() && !(msg->wParam >= VK_LEFT && msg->wParam <= VK_DOWN)) return false;
    return TranslateAcceleratorW(g_slideWin, g_keys, msg) != 0;
}
