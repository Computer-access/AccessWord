#include "context.h"

#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>

#include "app.h"
#include "quick.h"

std::vector<std::wstring> g_contextShown;
int g_contextPick;

void ContextMenu::Sub(const std::wstring& text, std::initializer_list<int> ids, int checked) {
    ContextItem s;
    s.text = text;
    for (int i : ids) s.items.push_back({i, L"", {}, i && i == checked});
    items.push_back(s);
}

// The letter that chooses an item is the one from the menu bar when it is free here, and otherwise another one of its text.
static std::wstring WithKey(const std::wstring& t, std::wstring& used) {
    size_t end = std::min(t.find(L'\t'), t.size()), amp = t.find(L'&');
    auto key = [&](size_t i) { wchar_t c = t[i]; if (!iswalnum(c) || c > 0x7E) return false; c = (wchar_t)towlower(c); if (used.find(c) != std::wstring::npos) return false; used += c; return true; };
    if (amp != std::wstring::npos && amp + 1 < end && t[amp + 1] != L'&' && key(amp + 1)) return t;
    if (amp == std::wstring::npos || amp + 1 >= end || t[amp + 1] == L'&') return t;
    std::wstring p = t;
    p.erase(amp, 1);
    --end;
    for (int pass = 0; pass < 2; ++pass)  // the beginning of a word first
        for (size_t i = 0; i < end; ++i) {
            if (!pass && i && p[i - 1] != L' ') continue;
            wchar_t c = (wchar_t)towlower(p[i]);
            if (p[i] > 0x7E || !iswalnum(p[i]) || used.find(c) != std::wstring::npos) continue;
            used += c;
            return p.substr(0, i) + L"&" + p.substr(i);
        }
    return p;
}

static HMENU Build(HMENU bar, std::vector<ContextItem> v, const std::wstring& path) {
    while (!v.empty() && !v.back().id && v.back().items.empty()) v.pop_back();
    HMENU m = CreatePopupMenu();
    std::wstring used;
    for (auto& i : v) {
        if (!i.id && i.items.empty()) { AppendMenuW(m, MF_SEPARATOR, 0, nullptr); continue; }
        std::wstring t = i.text;
        UINT state = i.checked ? MF_CHECKED : 0;
        if (t.empty() && bar) {
            wchar_t b[200] = L"";
            GetMenuStringW(bar, i.id, b, 200, MF_BYCOMMAND);
            t = b;
            UINT s = GetMenuState(bar, i.id, MF_BYCOMMAND);
            if (s != (UINT)-1 && s & MF_CHECKED) state |= MF_CHECKED;
        }
        if (g_autoTest) g_contextShown.push_back(path + (t.empty() ? L"?" + std::to_wstring(i.id) : t));
        t = WithKey(t, used);
        if (i.items.empty()) AppendMenuW(m, MF_STRING | state, i.id, t.c_str());
        else AppendMenuW(m, MF_POPUP | MF_STRING, (UINT_PTR)Build(bar, i.items, path + i.text + L" > "), t.c_str());
    }
    return m;
}

int ContextMenu::Show(HWND window, POINT p) {
    g_contextShown.clear();
    HMENU m = Build(GetMenu(window), items, L"");
    int id = g_contextPick;
    if (!g_autoTest) id = (int)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | (GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN), p.x, p.y, window, nullptr);
    g_contextPick = 0;
    DestroyMenu(m);
    if (!id || (id >= CX_FIRST && id <= CX_LAST)) return id;
    if (g_autoTest) SendMessageW(window, WM_COMMAND, id, 0); else PostMessageW(window, WM_COMMAND, id, 0);
    return 0;
}

ContextAsk AsksMenu(HWND box, UINT m, WPARAM w, LPARAM l, POINT& mouse) {
    switch (m) {
    case WM_RBUTTONDOWN: SetFocus(box); return CA_MINE;
    case WM_RBUTTONUP: mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)}; return CA_MOUSE;
    case WM_KEYUP: return w == VK_APPS ? CA_KEY : CA_NO;
    case WM_SYSKEYDOWN: return w == VK_F10 && GetKeyState(VK_SHIFT) < 0 && GetKeyState(VK_CONTROL) >= 0 ? CA_KEY : CA_NO;
    case WM_CONTEXTMENU:
        if (l == -1) return CA_KEY;
        mouse = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        ScreenToClient(box, &mouse);
        return CA_MOUSE;
    }
    return CA_NO;
}

POINT BelowInBox(HWND box, POINT p) {
    RECT rc;
    GetClientRect(box, &rc);
    HDC dc = GetDC(box);
    int line = MulDiv(22, dc ? GetDeviceCaps(dc, LOGPIXELSY) : 96, 96);
    if (dc) ReleaseDC(box, dc);
    p.x = std::max<LONG>(0, std::min(p.x, rc.right - 1));
    p.y = std::max<LONG>(0, std::min<LONG>(p.y + line, rc.bottom - 1));
    ClientToScreen(box, &p);
    return p;
}
POINT ListPlace(HWND list) {
    RECT r{0, 0, 0, 0};
    SendMessageW(list, LB_GETITEMRECT, SendMessageW(list, LB_GETCURSEL, 0, 0), (LPARAM)&r);
    RECT rc;
    GetClientRect(list, &rc);
    POINT p{r.left + 12, std::max<LONG>(0, std::min(r.bottom, rc.bottom - 1))};
    ClientToScreen(list, &p);
    return p;
}

bool PutOnClipboard(HWND owner, const std::wstring& t) {
    if (!OpenClipboard(owner)) return false;
    EmptyClipboard();
    bool ok = false;
    if (HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, (t.size() + 1) * sizeof(wchar_t))) {
        memcpy(GlobalLock(g), t.c_str(), (t.size() + 1) * sizeof(wchar_t));
        GlobalUnlock(g);
        ok = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
        if (!ok) GlobalFree(g);
    }
    CloseClipboard();
    return ok;
}
std::wstring OpenAddress(HWND owner, const std::wstring& url) {
    std::wstring u = url;
    for (auto& c : u) c = (wchar_t)towlower(c);
    if (u.compare(0, 7, L"http://") && u.compare(0, 8, L"https://") && u.compare(0, 7, L"mailto:")) return L"This link is not opened: " + url;
    if (g_autoTest) return L"open " + url;
    if (Msg(L"Open this address in your browser?\n" + url, MB_YESNO | MB_ICONQUESTION, owner) == IDYES) ShellExecuteW(owner, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return L"";
}

// ---------------------------------------------------------------- the lists in dialogs
static std::wstring LabelOf(HWND h) { wchar_t t[200] = L""; GetWindowTextW(h, t, 200); return t; }
static bool ClassIs(HWND h, const wchar_t* name) { wchar_t c[20] = L""; GetClassNameW(h, c, 20); return lstrcmpiW(c, name) == 0; }
static void DialogListMenu(HWND list, HWND dlg, POINT at) {
    bool box = ClassIs(list, L"EDIT");
    LRESULT k = box ? SendMessageW(list, EM_LINEFROMCHAR, (WPARAM)-1, 0) : SendMessageW(list, LB_GETCURSEL, 0, 0), n = k < 0 ? -1 : box ? SendMessageW(list, EM_LINELENGTH, SendMessageW(list, EM_LINEINDEX, k, 0), 0) : SendMessageW(list, LB_GETTEXTLEN, k, 0);
    std::wstring line(n > 0 ? n + 2 : 1, L'\0');
    if (n > 0 && box) { *(WORD*)&line[0] = (WORD)n; SendMessageW(list, EM_GETLINE, k, (LPARAM)&line[0]); }
    else if (n > 0) SendMessageW(list, LB_GETTEXT, k, (LPARAM)&line[0]);
    line.resize(n > 0 ? n : 0);
    ContextMenu m;
    LRESULT usual = SendMessageW(dlg, DM_GETDEFID, 0, 0);
    if (HIWORD(usual) == DC_HASDEFID && k >= 0) { HWND b = GetDlgItem(dlg, LOWORD(usual)); if (b && IsWindowEnabled(b) && LOWORD(usual) != IDCANCEL) m.Add(LOWORD(usual), (LabelOf(b) == L"OK" ? L"&Choose This Line" : LabelOf(b)) + L"\tEnter"); }
    size_t first = m.items.size();
    for (HWND b = GetWindow(dlg, GW_CHILD); b; b = GetWindow(b, GW_HWNDNEXT)) {
        wchar_t c[20] = L"";
        GetClassNameW(b, c, 20);
        int id = GetDlgCtrlID(b);
        LONG kind = GetWindowLongW(b, GWL_STYLE) & BS_TYPEMASK;
        if (lstrcmpiW(c, L"BUTTON") || kind > BS_DEFPUSHBUTTON || !IsWindowVisible(b) || !IsWindowEnabled(b) || id == IDCANCEL || (first && id == m.items[0].id)) continue;
        m.Add(id, LabelOf(b));
    }
    if (!line.empty()) { m.Line(); m.Add(CX_COPY, L"&Copy This Line"); }
    if (m.items.empty()) return;
    int id = m.Show(dlg, at);
    if (id == CX_COPY && PutOnClipboard(dlg, line)) SendSpeech(L"Copied", true);
}
static HHOOK g_dialogHook;
static LRESULT CALLBACK DialogMessage(int code, WPARAM w, LPARAM l) {
    MSG* q = (MSG*)l;
    if (code == MSGF_DIALOGBOX && (q->message == WM_KEYUP || q->message == WM_SYSKEYDOWN || q->message == WM_RBUTTONDOWN || q->message == WM_RBUTTONUP)) {
        HWND dlg = GetAncestor(q->hwnd, GA_ROOT);
        wchar_t c[20] = L"";
        GetClassNameW(q->hwnd, c, 20);
        POINT p;
        // a box with text that is only read, in a dialog that has the menu for it
        if (lstrcmpiW(c, L"EDIT") == 0 && GetParent(q->hwnd) == dlg && (HINSTANCE)GetWindowLongPtrW(dlg, GWLP_HINSTANCE) == g_inst) {
            ContextAsk a = AsksMenu(q->hwnd, q->message, q->wParam, q->lParam, p);
            LRESULT now = a == CA_NO ? 0 : SendMessageW(dlg, kAskMenu, (WPARAM)q->hwnd, 0);
            if (now == 2 && a == CA_MOUSE) ClientToScreen(q->hwnd, &p);
            if (now == 2 && a == CA_KEY) { p = POINT{0, 0}; GetCaretPos(&p); p = BelowInBox(q->hwnd, p); }
            if (now == 2 && a > CA_MINE) DialogListMenu(q->hwnd, dlg, p);
            if (now) return 1;
        }
        // a dialog of Windows itself (Open, Print, Font) has its own ways
        if (lstrcmpiW(c, L"LISTBOX") == 0 && GetParent(q->hwnd) == dlg && (HINSTANCE)GetWindowLongPtrW(dlg, GWLP_HINSTANCE) == g_inst) {
            ContextAsk a = AsksMenu(q->hwnd, q->message, q->wParam, q->lParam, p);
            if (a == CA_MOUSE) {
                LRESULT i = SendMessageW(q->hwnd, LB_ITEMFROMPOINT, 0, MAKELPARAM(p.x, p.y));
                if (!HIWORD(i) && LOWORD(i) != SendMessageW(q->hwnd, LB_GETCURSEL, 0, 0)) {
                    SendMessageW(q->hwnd, LB_SETCURSEL, LOWORD(i), 0);
                    SendMessageW(dlg, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(q->hwnd), LBN_SELCHANGE), (LPARAM)q->hwnd);
                }
                ClientToScreen(q->hwnd, &p);
            } else if (a == CA_KEY) p = ListPlace(q->hwnd);
            if (a > CA_MINE && SendMessageW(dlg, kAskMenu, 0, 0)) return 1;
            if (a > CA_MINE) DialogListMenu(q->hwnd, dlg, p);
            if (a != CA_NO) return 1;
        }
    }
    return CallNextHookEx(g_dialogHook, code, w, l);
}
void ListMenus() { if (!g_dialogHook) g_dialogHook = SetWindowsHookExW(WH_MSGFILTER, DialogMessage, nullptr, GetCurrentThreadId()); }

// ---------------------------------------------------------------- spelling
ContextSpelling::ContextSpelling(const std::wstring& t, size_t from, size_t to) {
    if (!SpellWordAt(t, from, a, b) || (from != to && (from != a || to != b))) return;
    word = t.substr(a, b - a);
    wrong = SpellLook(word, better);
    if (better.size() > 6) better.resize(6);
}
void ContextSpelling::AddTo(ContextMenu& m) const {
    if (!wrong) return;
    for (size_t i = 0; i < better.size(); ++i) m.Add(CX_BETTER + (int)i, better[i]);
    m.Add(CX_LEARN, L"Add \"" + word + L"\" to the &Dictionary");
    m.Line();
}
