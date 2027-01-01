// Accessible Office Doc (AccessibleDoc.exe), a screen-reader friendly document editor for large Word documents.
// One page at a time is shown in a Rich Edit control (fast for books of thousands of pages);
// footnotes, endnotes and charts are kept as real Word objects and can be read and edited.
// Build with GCC (MinGW-w64): see build.cmd.

#include <windows.h>
#include <uiautomationcore.h>
#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <richole.h>
#include <shellapi.h>
#include <shlobj.h>
#include <tom.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <functional>
#include <string>
#include <vector>

#include "app.h"
#include "apps.h"
#include "contents.h"
#include "context.h"
#include "chart.h"
#include "check.h"
#include "docx.h"
#include "oldfile.h"
#include "oldopen.h"
#include "files.h"
#include "guard.h"
#include "looks.h"
#include "textacc.h"
#include "ownedit.h"
#include "pdfexport.h"
#include "pdfres.h"
#include "pdfui.h"
#include "print.h"
#include "recover.h"
#include "quick.h"
#include "quickres.h"
#include "render.h"
#include "resource.h"
#include "scripts.h"
#include "sheetres.h"
#include "sheetui.h"
#include "slideres.h"
#include "slideui.h"
#include "sound.h"
#include "sort.h"
#include "table.h"
#include "wordmore.h"
#include "workbook.h"
#include "xml.h"

// ---------------------------------------------------------------- globals
HINSTANCE g_inst;
HWND g_main, g_edit, g_hidden, g_status;
Document g_doc;
int g_page = 0;
RenderMap g_map;
Numbers g_nums;
RenderOptions g_opt;
bool g_autoTest = false;
std::vector<std::wstring> g_testInputs;
bool TestInput(std::wstring& v) {
    if (!g_autoTest || g_testInputs.empty()) return false;
    v = g_testInputs.front();
    g_testInputs.erase(g_testInputs.begin());
    return true;
}
std::wstring g_lastSpoken;

enum FileFormat { FMT_DOCX, FMT_RTF, FMT_TXT };
static FileFormat g_format = FMT_DOCX;
static int g_textMark = 2;       // a text file begins with the mark of UTF-8: 1 yes, 0 no, 2 only with letters that need it (each as the file was opened)
static bool g_textAsked = false; // that a text file loses the format was told for this document
static bool g_statusVisible = true;
static bool g_allowProtected = false;
static bool g_busy = false;
static WNDPROC g_editProc;
bool g_tomHidden = false;  // NVDA was refused TOM and reads whole letters itself
static std::wstring g_findWhat, g_replWith;
static int g_navKind = IDM_NAV_NEXTNOTE;  // Alt+Down / Alt+Up repeat the last Alt+Shift jump
static bool g_navBack = false;
static bool g_findCase = false, g_findWord = false;
static int g_zoom = 100;

// Ctrl+A, All pages. Only one page is in the editor, so the selection of the whole document is
// kept here: the page on screen is selected in the editor, and copy, cut, delete, typing, paste,
// format and sort then act on every page. It ends when the selection or the page changes.
// Shift with the arrow keys and the like goes on over the edge of a page, too: then a part of the document
// is selected, from a place on another page to the caret, and the same commands act on that part.
static struct {
    bool on = false;
    CHARRANGE shown{0, 0};  // the editor's own selection while it is on
    LONG caret = 0;         // where the caret was before Ctrl+A; of a part: where it is
    bool part = false;
    Spot from;              // of a part: where the selection began
    LONG edge = 0;          // the end of the selection on this page that stays: the top or the bottom of the page
} g_all;
static void EndAllPages(bool backToCaret);

struct Settings {
    bool arrowTurn = true, announce = true, resume = true, sayFormat = true;
    bool ownEditor = true;   // false: the user chose the page editor of Windows (Rich Edit)
    std::wstring font = L"Nirmala UI";
    int size = 12;
    std::vector<std::wstring> recent;
} g_set;

static const IID kIID_ITextDocument = {0x8CC497C0, 0xA1DF, 0x11CE, {0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D}};

// ---------------------------------------------------------------- settings
// %APPDATA%\Accessible Office, or a folder in the temporary files when Windows does not tell it.
std::wstring AppFolder() {
    static std::wstring dir;
    if (!dir.empty()) return dir;
    wchar_t buf[MAX_PATH + 1];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA | CSIDL_FLAG_CREATE, nullptr, 0, buf))) {
        DWORD n = GetEnvironmentVariableW(L"APPDATA", buf, MAX_PATH);
        if (!n || n >= MAX_PATH) GetTempPathW(MAX_PATH, buf);
    }
    dir = buf;
    while (!dir.empty() && dir.back() == L'\\') dir.pop_back();
    std::wstring old = dir + L"\\AccessWord";  // its name before version 3.1
    dir += L"\\Accessible Office";
    if (!g_autoTest) TakeOverFolder(old, dir, FromStore());
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}
static std::wstring SettingsPath() { return SettingsFile(); }

static std::wstring IniGet(const wchar_t* sec, const wchar_t* key, const wchar_t* def) {
    wchar_t buf[2048];
    GetPrivateProfileStringW(sec, key, def, buf, 2048, SettingsPath().c_str());
    return buf;
}
static void IniSet(const wchar_t* sec, const wchar_t* key, const std::wstring& v) {
    WritePrivateProfileStringW(sec, key, v.c_str(), SettingsPath().c_str());
}

static const int kRecent = 30;  // the menu shows the first 9, Ctrl+Shift+O all

static void LoadSettings() {
    g_set.arrowTurn = IniGet(L"General", L"ArrowTurn", L"1") == L"1";
    g_set.announce = IniGet(L"General", L"Announce", L"1") == L"1";
    g_set.resume = IniGet(L"General", L"Resume", L"1") == L"1";
    g_set.sayFormat = IniGet(L"General", L"SayFormat", L"1") == L"1";
    g_set.ownEditor = IniGet(L"General", L"PageEditor", L"own") != L"windows";  // up to 3.6.0 OwnEditor, and 0 was the usual one
    g_set.font = IniGet(L"General", L"Font", L"Nirmala UI");
    g_set.size = std::max(8, std::min(48, _wtoi(IniGet(L"General", L"Size", L"12").c_str())));
    g_statusVisible = IniGet(L"General", L"StatusBar", L"1") == L"1";
    g_set.recent.clear();
    for (int i = 1; i <= kRecent; ++i) {
        std::wstring v = IniGet(L"Recent", std::to_wstring(i).c_str(), L"");
        if (!v.empty() && v.find(L'?') == std::wstring::npos && OwnFile(v)) g_set.recent.push_back(v);
    }
    g_opt.font = g_set.font;
    g_opt.halfPts = g_set.size * 2;
    g_doc.displayFont = g_set.font;
}

static void SaveSettings() {
    if (g_autoTest) return;
    IniSet(L"General", L"ArrowTurn", g_set.arrowTurn ? L"1" : L"0");
    IniSet(L"General", L"Announce", g_set.announce ? L"1" : L"0");
    IniSet(L"General", L"Resume", g_set.resume ? L"1" : L"0");
    IniSet(L"General", L"SayFormat", g_set.sayFormat ? L"1" : L"0");
    IniSet(L"General", L"PageEditor", g_set.ownEditor ? L"own" : L"windows");
    IniSet(L"General", L"Font", g_set.font);
    IniSet(L"General", L"Size", std::to_wstring(g_set.size));
    IniSet(L"General", L"StatusBar", g_statusVisible ? L"1" : L"0");
    for (int i = 1; i <= kRecent; ++i)
        IniSet(L"Recent", std::to_wstring(i).c_str(), i <= (int)g_set.recent.size() ? g_set.recent[i - 1] : L"");
}

static std::wstring PathKey(const std::wstring& p) {
    std::wstring low = p;
    CharLowerBuffW(&low[0], (DWORD)low.size());
    unsigned long long h = 1469598103934665603ull;
    for (wchar_t c : low) { h ^= (unsigned long long)c; h *= 1099511628211ull; }
    wchar_t buf[32];
    swprintf(buf, 32, L"%016llx", h);
    return buf;
}

static void RememberPosition() {
    if (g_autoTest || g_doc.path.empty()) return;
    IniSet(L"Positions", PathKey(g_doc.path).c_str(), std::to_wstring(g_page) + L"," + std::to_wstring(Caret()));
}
void KeepPosition(const std::wstring& path, const std::wstring& place) { IniSet(L"Positions", PathKey(path).c_str(), place); }
std::wstring KeptPosition(const std::wstring& path) { return g_set.resume ? IniGet(L"Positions", PathKey(path).c_str(), L"") : L""; }

// ---------------------------------------------------------------- speech
typedef unsigned long(__stdcall* NvdaSpeak)(const wchar_t*);
typedef unsigned long(__stdcall* NvdaVoid)();
static NvdaSpeak g_nvdaSpeak;
static NvdaVoid g_nvdaCancel, g_nvdaTest;

static void LoadNvda() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    dir = dir.substr(0, dir.find_last_of(L"\\/") + 1);
    const wchar_t* name = sizeof(void*) == 8 ? L"nvdaControllerClient64.dll" : L"nvdaControllerClient32.dll";
    HMODULE m = LoadLibraryExW((dir + name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) m = LoadLibraryExW((dir + L"lib\\" + name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!m) return;
    g_nvdaSpeak = (NvdaSpeak)(void*)GetProcAddress(m, "nvdaController_speakText");
    g_nvdaCancel = (NvdaVoid)(void*)GetProcAddress(m, "nvdaController_cancelSpeech");
    g_nvdaTest = (NvdaVoid)(void*)GetProcAddress(m, "nvdaController_testIfRunning");
}

// NVDA is called from a thread of its own, so the editor never waits for the
// screen reader (each call can take 10 to 20 ms, longer while NVDA is busy).
// NVDA queues these calls after the script of the key that was pressed, so an
// interrupting message always comes after NVDA's own reading of that key and
// replaces it: a table cell instead of the whole row, a whole letter instead of
// its first code point.
struct SpeechItem { bool cancel; std::wstring text; };
static CRITICAL_SECTION g_speechLock;
static HANDLE g_speechEvent;
static std::vector<SpeechItem> g_speechQueue;

// Windows' own way to give a message to any screen reader (Windows 10 1709 and later). Used when NVDA is not
// running, so that Narrator and JAWS say the messages too, and when NVDA's own way does not work.
static struct {
    HRESULT(WINAPI* host)(HWND, IUnknown**) = nullptr;
    HRESULT(WINAPI* raise)(IUnknown*, int, int, BSTR, BSTR) = nullptr;
    BOOL(WINAPI* listening)() = nullptr;
} g_uia;
bool g_nvdaAnswers = false;

// What Windows wants to know about the window that a message comes from: only which window it is.
struct MessageSource : IRawElementProviderSimple {
    HWND w;
    LONG refs = 1;
    explicit MessageSource(HWND h) : w(h) {}
    virtual ~MessageSource() {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** p) override {
        if (!p) return E_POINTER;
        *p = nullptr;
        // the number of IRawElementProviderSimple, from Microsoft's UIAutomationCore.h
        static const IID kSimple = {0xd6dd68d1, 0x86fd, 0x4332, {0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c}};
        if (id != IID_IUnknown && id != kSimple) return E_NOINTERFACE;
        *p = static_cast<IRawElementProviderSimple*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override { LONG n = InterlockedDecrement(&refs); if (!n) delete this; return n; }
    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* o) override { *o = ProviderOptions_ServerSideProvider; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID, IUnknown** p) override { *p = nullptr; return S_OK; }
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID, VARIANT* v) override { v->vt = VT_EMPTY; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(IRawElementProviderSimple** p) override {
        *p = nullptr;
        return g_uia.host ? g_uia.host(w, reinterpret_cast<IUnknown**>(p)) : E_FAIL;
    }
};

static void LoadUia() {
    HMODULE m = LoadLibraryExW(L"UIAutomationCore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!m) return;
    g_uia.host = (HRESULT(WINAPI*)(HWND, IUnknown**))(void*)GetProcAddress(m, "UiaHostProviderFromHwnd");
    g_uia.raise = (HRESULT(WINAPI*)(IUnknown*, int, int, BSTR, BSTR))(void*)GetProcAddress(m, "UiaRaiseNotificationEvent");
    g_uia.listening = (BOOL(WINAPI*)())(void*)GetProcAddress(m, "UiaClientsAreListening");
}

static void Notify(const std::wstring& text, bool interrupt) {
    if (!g_uia.host || !g_uia.raise || (g_uia.listening && !g_uia.listening())) return;
    HWND w = GetForegroundWindow();
    DWORD owner = 0;
    GetWindowThreadProcessId(w, &owner);
    if (owner != GetCurrentProcessId()) return;
    GUITHREADINFO gi{};
    gi.cbSize = sizeof(gi);
    if (GetGUIThreadInfo(GetWindowThreadProcessId(w, nullptr), &gi) && gi.hwndFocus) w = gi.hwndFocus;
    IRawElementProviderSimple* p = new MessageSource(w);
    BSTR t = SysAllocString(text.c_str()), id = SysAllocString(L"AccessibleOffice");
    g_uia.raise(p, 4, interrupt ? 1 : 2, t, id);  // NotificationKind_Other; ImportantMostRecent or All
    SysFreeString(t);
    SysFreeString(id);
    p->Release();
}

static DWORD WINAPI SpeechThread(LPVOID) {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    LoadUia();
    ULONGLONG lastCheck = 0;
    bool running = false;
    for (;;) {
        WaitForSingleObject(g_speechEvent, INFINITE);
        std::vector<SpeechItem> q;
        EnterCriticalSection(&g_speechLock);
        q.swap(g_speechQueue);
        LeaveCriticalSection(&g_speechLock);
        size_t from = 0;  // an interrupting message makes the ones before it pointless
        for (size_t i = 0; i < q.size(); ++i) if (q[i].cancel) from = i;
        ULONGLONG now = GetTickCount64();
        if (!running || now - lastCheck > 3000) { running = g_nvdaTest && g_nvdaSpeak && g_nvdaTest() == 0; lastCheck = now; }
        g_nvdaAnswers = running;
        for (size_t i = from; i < q.size(); ++i) {
            if (q[i].text.empty()) { if (running && q[i].cancel && g_nvdaCancel) g_nvdaCancel(); continue; }
            if (!running) { Notify(q[i].text, q[i].cancel); continue; }
            if (q[i].cancel && g_nvdaCancel) g_nvdaCancel();
            g_nvdaSpeak(q[i].text.c_str());
        }
    }
}

static void StartSpeechThread() {
    if (g_autoTest) return;
    InitializeCriticalSection(&g_speechLock);
    g_speechEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE t = CreateThread(nullptr, 0, SpeechThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t); else { CloseHandle(g_speechEvent); g_speechEvent = nullptr; }
}

// From any thread; the status bar and the self-test do not know about it.
void SpeakNow(const std::wstring& s) {
    if (g_autoTest || !g_speechEvent) return;
    EnterCriticalSection(&g_speechLock);
    g_speechQueue.push_back({true, s});
    LeaveCriticalSection(&g_speechLock);
    SetEvent(g_speechEvent);
}

void HushSpeech() {
    if (g_autoTest || !g_speechEvent) return;
    EnterCriticalSection(&g_speechLock);
    g_speechQueue.push_back({true, L""});
    LeaveCriticalSection(&g_speechLock);
    SetEvent(g_speechEvent);
}

std::wstring SpeechState() {
    if (g_nvdaAnswers) return L"Messages: spoken by NVDA.";
    if (g_uia.raise) return std::wstring(g_nvdaSpeak ? L"Messages: NVDA is not running" : L"Messages: NVDA's file nvdaControllerClient64.dll is missing") + L", so they go to the screen reader through Windows.";
    return L"Messages: only on the status bar, because NVDA is not running and this Windows cannot pass them on.";
}

// A message after a dialog waits a moment: when the dialog closes, the screen reader stops
// its speech and reads the window again, and a message sent at once would be lost.
static const UINT_PTR kSayTimer = 0xB6;
static std::wstring g_sayLater;

void SendSpeech(const std::wstring& s, bool interrupt) {
    g_lastSpoken = s;
    if (g_autoTest || !g_speechEvent) return;
    EnterCriticalSection(&g_speechLock);
    g_speechQueue.push_back({interrupt, s});
    LeaveCriticalSection(&g_speechLock);
    SetEvent(g_speechEvent);
}

static int g_spoken;  // how many messages
static void Speak(const std::wstring& s, bool interrupt = true) {
    ++g_spoken;
    if (!g_sayLater.empty()) { g_sayLater.clear(); KillTimer(g_edit, kSayTimer); }
    if (g_status) SendMessageW(g_status, SB_SETTEXTW, 1, (LPARAM)s.c_str());
    SendSpeech(s, interrupt);
}

static void SpeakAfterDialog(const std::wstring& s) {
    if (g_autoTest) { Speak(s); return; }
    g_sayLater = s;
    SetTimer(g_edit, kSayTimer, 350, nullptr);
}

int Msg(const std::wstring& text, UINT flags, HWND owner) {
    if (g_autoTest) {
        g_lastSpoken = text;
        if ((flags & 0xF) == MB_YESNOCANCEL || (flags & 0xF) == MB_YESNO) return IDNO;
        return IDOK;
    }
    return MessageBoxW(owner ? owner : g_main, text.c_str(), g_autoTest ? L"Accessible Office" : AppTitle(ThisApp()).c_str(), flags);
}

// ---------------------------------------------------------------- editor helpers
LONG Caret() {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr.cpMax;
}

void SetCaret(LONG c) {
    LONG len = (LONG)RawText(g_edit).size();
    if (c < 0 || c > len) c = len;
    CHARRANGE cr{c, c};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);
}

static void Select(LONG a, LONG b) {
    CHARRANGE cr{a, b};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);
}

static std::wstring LineText(LONG line) {
    LONG start = (LONG)EditLineIndex(g_edit, line);
    if (start < 0) return L"";
    LONG len = (LONG)EditLineLength(g_edit, start);
    std::wstring t = RawText(g_edit);
    if (start > (LONG)t.size()) return L"";
    std::wstring s = t.substr(start, std::min<LONG>(len, (LONG)t.size() - start));
    for (auto& c : s) if (c == 0x0007 || c == 0xFFF9 || c == 0xFFFB || c == L'\v') c = L' ';
    return s;
}

static LONG CaretLine() { return (LONG)SendMessageW(g_edit, EM_EXLINEFROMCHAR, 0, Caret()); }

static bool EditorModified() { return SendMessageW(g_edit, EM_GETMODIFY, 0, 0) != 0; }

static ITextDocument* Tom() {
    static ITextDocument* doc = nullptr;
    static HWND of = nullptr;
    if (IsOwnEditor(g_edit)) return nullptr;
    if (of != g_edit) { doc = nullptr; of = g_edit; }
    if (!doc) {
        IRichEditOle* ole = nullptr;
        SendMessageW(g_edit, EM_GETOLEINTERFACE, 0, (LPARAM)&ole);
        if (ole) { ole->QueryInterface(kIID_ITextDocument, (void**)&doc); ole->Release(); }
    }
    return doc;
}

// ---------------------------------------------------------------- page layout of the editor text
struct RunPos {
    int block;     // absolute block index
    const Run* run;
    LONG start, len;
};

struct PageLayout {
    std::vector<LONG> blockStart;  // editor offset of each block of the page
    std::vector<RunPos> runs;      // notes and objects
};

static PageLayout Layout(int page) {
    PageLayout L;
    LONG pos = 0;
    int b0 = g_doc.PageBegin(page), b1 = g_doc.PageEnd(page);
    auto paraLen = [&](int bi, const Para& p, LONG at) {
        LONG n = 0;
        for (auto& r : p.runs) {
            LONG len = r.kind == RK_TEXT ? (LONG)r.text.size() : (LONG)MarkerText(g_doc, r, g_nums).size();
            if (r.kind == RK_TEXT) {
                for (wchar_t c : r.text) if (c == L'\r' || (c < 32 && c != L'\t' && c != L'\v' && c != L'\n')) --len;
            } else {
                L.runs.push_back({bi, &r, at + n, len});
            }
            n += len;
        }
        return n;
    };
    for (int i = b0; i < b1; ++i) {
        const Block& b = g_doc.blocks[i];
        L.blockStart.push_back(pos);
        if (!b.isTable) {
            pos += paraLen(i, b.p, pos) + 1;
            continue;
        }
        size_t cols = std::max<size_t>(1, b.t.Columns());
        for (auto& row : b.t.rows) {
            pos += 2;
            for (size_t c = 0; c < cols; ++c) {
                if (c < row.size() && !row[c].empty()) {
                    for (size_t k = 0; k < row[c].size(); ++k) {
                        pos += paraLen(i, row[c][k], pos);
                        if (k + 1 < row[c].size()) pos += 1;
                    }
                }
                pos += 1;
            }
            pos += 2;
        }
    }
    return L;
}

static int BlockAt(const PageLayout& L, LONG c) {
    int idx = 0;
    for (size_t i = 0; i < L.blockStart.size(); ++i) if (L.blockStart[i] <= c) idx = (int)i;
    return g_doc.PageBegin(g_page) + idx;
}

// ---------------------------------------------------------------- status and title
static int PrintedPage(int page) { return page < (int)g_doc.wordPage.size() ? g_doc.wordPage[page] : page + 1; }

// "Page 2 of 10": status bar, title, Where am I, opening. Page turns say only "Page 2".
static std::wstring PageOf(int page) {
    int printed = PrintedPage(page);
    int last = g_doc.wordPage.empty() ? g_doc.PageCount() : g_doc.wordPage.back();
    return L"Page " + std::to_wstring(printed) + L" of " + std::to_wstring(std::max(last, printed));
}

static std::wstring PageWord(int page) { return L"Page " + std::to_wstring(PrintedPage(page)); }

static void UpdateStatus() {
    if (!g_status) return;
    std::wstring s = PageOf(g_page) + L"   Line " + std::to_wstring(CaretLine() + 1);
    if (g_doc.modified || EditorModified()) s += L"   Modified";
    static std::wstring shown;  // unchanged text is not sent again: each change is an event for the screen reader
    if (s == shown) return;
    shown = s;
    SendMessageW(g_status, SB_SETTEXTW, 0, (LPARAM)s.c_str());
}

static void UpdateTitle() {
    std::wstring name = L"Untitled";
    if (!g_doc.path.empty()) {
        size_t p = g_doc.path.find_last_of(L"\\/");
        name = g_doc.path.substr(p == std::wstring::npos ? 0 : p + 1);
    }
    bool dirty = g_doc.modified || EditorModified();
    std::wstring title = name + (dirty ? L" *" : L"") + L" - " + PageOf(g_page) + L" - " + AppTitle(APP_DOC);
    static std::wstring shown;
    if (title == shown) return;
    shown = title;
    SetWindowTextW(g_main, title.c_str());
}

// "10 pages", counted as in "Page 2 of 10"
static Spot SpotOf(LONG caret);
static std::wstring AllPagesWord() {
    if (g_all.on && g_all.part) {
        int a = g_doc.wordPage[g_doc.PageOfBlock(g_all.from.block)], b = g_doc.wordPage[g_page];
        if (a > b) std::swap(a, b);
        return L"the selection on pages " + std::to_wstring(a) + L" to " + std::to_wstring(b);
    }
    int last = g_doc.wordPage.empty() ? g_doc.PageCount() : std::max(g_doc.wordPage.back(), 1);
    return L"all " + std::to_wstring(last) + (last == 1 ? L" page" : L" pages");
}
static std::wstring Capital(std::wstring s) {
    if (!s.empty()) s[0] = (wchar_t)towupper(s[0]);
    return s;
}

// ---------------------------------------------------------------- undo of changes to the whole document
// The editor's own undo knows only the page on screen, and only while it stays there. So the document keeps its
// own steps: the paragraphs of a page as they were before each time the page is taken over (a pause in typing, a
// command, another page), and the whole document before a change of the document itself (all pages, sort, a page
// break). Ctrl+Z asks the editor first and goes on with these when the editor has nothing more.
struct DocState {
    std::vector<Block> blocks;
    std::vector<int> pageStart, wordPage;
    bool modified = false;
    int page = 0;
    LONG caret = 0;
    std::wstring said;  // spoken after the undo
    std::shared_ptr<Document> whole;  // when more than the paragraphs was changed
    bool soft = false;                // text that went to another page: no step of its own
    int from = -1, count = 0;         // only these paragraphs of the document were changed; -1: any
    int session = -1;                 // the page as it was shown, see g_session
    PageSetup setup;
    std::shared_ptr<std::vector<Note>> notes;
    std::shared_ptr<std::vector<Obj>> objs;
};
static std::vector<DocState> g_docUndo, g_docRedo;
static int g_session = 0;             // counts the times a page was put into the editor
static std::wstring g_sessionText;    // and the text it had then
static bool g_undoing = false;        // the last change in the editor was an undo or a redo
static int g_partOfStep = 0;          // the page is taken over as a part of a step that is kept already
struct PartOfStep { PartOfStep() { ++g_partOfStep; } ~PartOfStep() { --g_partOfStep; } };

static void DropDocUndo() {
    g_docUndo.clear();
    g_docRedo.clear();
}

static void PushUndo(DocState&& u) {
    g_docRedo.clear();
    g_docUndo.push_back(std::move(u));
    // some hundred steps in a small document, fewer of the whole of a very big one
    size_t total = 0, k = g_docUndo.size();
    while (k > 0 && g_docUndo.size() - k < 400 && (total += g_docUndo[k - 1].blocks.size()) <= 100000) --k;
    k = std::min(k, g_docUndo.size() - 1);
    g_docUndo.erase(g_docUndo.begin(), g_docUndo.begin() + k);
}

static void KeepForUndo(LONG caret, const std::wstring& said, bool soft = false, bool refs = false) {
    DocState u;
    u.blocks = g_doc.blocks;
    u.pageStart = g_doc.pageStart;
    u.wordPage = g_doc.wordPage;
    u.modified = g_doc.modified;
    u.page = g_page;
    u.caret = caret;
    u.said = said;
    u.soft = soft;
    u.setup = g_doc.page;
    if (refs) { u.notes = std::make_shared<std::vector<Note>>(g_doc.notes); u.objs = std::make_shared<std::vector<Obj>>(g_doc.objs); }
    PushUndo(std::move(u));
}

// The last step of one list is taken, and what it takes away goes to the other list.
static DocState TakeStep(std::vector<DocState>& list, std::vector<DocState>& back) {
    DocState u = std::move(list.back()), r;
    list.pop_back();
    Document& d = g_doc;
    r.page = u.from >= 0 ? u.page : g_page;
    r.caret = Caret();
    r.said = u.said;
    r.soft = u.soft;
    r.from = u.from;
    r.modified = d.modified;
    r.setup = d.page;
    r.pageStart = std::move(d.pageStart);
    r.wordPage = std::move(d.wordPage);
    if (u.from >= 0) {
        r.count = (int)u.blocks.size();
        auto a = d.blocks.begin() + u.from, b = a + u.count;
        r.blocks.assign(std::make_move_iterator(a), std::make_move_iterator(b));
        d.blocks.erase(a, b);
        d.blocks.insert(d.blocks.begin() + u.from, std::make_move_iterator(u.blocks.begin()), std::make_move_iterator(u.blocks.end()));
    } else {
        r.blocks = std::move(d.blocks);
        if (u.whole) { r.whole = std::make_shared<Document>(std::move(d)); d = std::move(*u.whole); }
        d.blocks = std::move(u.blocks);
    }
    if (u.notes) { r.notes = std::make_shared<std::vector<Note>>(std::move(d.notes)); d.notes = std::move(*u.notes); }
    if (u.objs) { r.objs = std::make_shared<std::vector<Obj>>(std::move(d.objs)); d.objs = std::move(*u.objs); }
    d.page = u.setup;
    d.pageStart = std::move(u.pageStart);
    d.wordPage = std::move(u.wordPage);
    d.modified = u.modified;
    back.push_back(std::move(r));
    return u;
}

// After a step that changed only the text of a page: the caret goes to the place of the change.
static void ShowChange(int page, const std::wstring& was) {
    ShowPage(page, 0, 0);
    std::wstring now = RawText(g_edit);
    size_t a = 0, n = std::min(was.size(), now.size()), e = 0;
    while (a < n && was[a] == now[a]) ++a;
    while (e < n - a && was[was.size() - 1 - e] == now[now.size() - 1 - e]) ++e;
    SetCaret((LONG)(now.size() - e));
}

static std::wstring AfterStep(const wchar_t* word, bool turned) {
    std::wstring line = LineText(CaretLine());
    return std::wstring(word) + (turned ? L" " + PageWord(g_page) + L"." : L"") + (line.empty() ? L"" : L" " + line);
}

static void EditorStep(bool redo) {
    g_undoing = true;
    ++g_partOfStep;  // the message comes back as a change of the text
    SendMessageW(g_edit, redo ? EM_REDO : EM_UNDO, 0, 0);
    --g_partOfStep;
    Speak(AfterStep(redo ? L"Redone." : L"Undone.", false));
}

static void Undo() {
    if (SendMessageW(g_edit, EM_CANUNDO, 0, 0)) {
        if (!g_undoing) CommitPage();  // what was written last can come back with redo
        EditorStep(false);
        return;
    }
    // the page is as it was when it was shown: its steps that the document knows are undone, too
    bool same = RawText(g_edit) == g_sessionText;
    if (same) SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0); else CommitPage();
    int was = g_page, page = -1;
    while (!g_docUndo.empty() && g_docUndo.back().from >= 0 && g_docUndo.back().session == g_session) page = TakeStep(g_docUndo, g_docRedo).page;
    if (page >= 0 && !same) {  // more than the editor could undo
        ShowChange(page, RawText(g_edit));
        Speak(AfterStep(L"Undone.", false));
        return;
    }
    while (!g_docUndo.empty()) {
        std::wstring before;
        int from = g_docUndo.back().from;
        page = g_docUndo.back().page;
        if (from >= 0) {
            if (page != g_page) ShowPage(page, 0, 0);
            before = RawText(g_edit);
        }
        DocState u = TakeStep(g_docUndo, g_docRedo);
        if (u.soft) { g_page = std::min(u.page, g_doc.PageCount() - 1); ShowPage(u.page, u.caret, 0); continue; }
        if (from >= 0) { ShowChange(page, before); Speak(AfterStep(L"Undone.", g_page != was)); }
        else { ShowPage(u.page, u.caret, 0); Speak(u.said); }
        return;
    }
    Speak(L"Nothing to undo.");
}

static void Redo() {
    if (SendMessageW(g_edit, EM_CANREDO, 0, 0)) { EditorStep(true); return; }
    CommitPage();  // after new text there is nothing to redo
    if (g_docRedo.empty()) { Speak(L"Nothing to redo."); return; }
    int was = g_page, from = g_docRedo.back().from, page = g_docRedo.back().page;
    std::wstring before;
    if (from >= 0) {
        if (page != g_page) ShowPage(page, 0, 0);
        before = RawText(g_edit);
    }
    DocState u = TakeStep(g_docRedo, g_docUndo);
    if (from >= 0) ShowChange(page, before); else ShowPage(u.page, u.caret, 0);
    while (!g_docRedo.empty() && g_docRedo.back().soft) { u = TakeStep(g_docRedo, g_docUndo); ShowPage(u.page, u.caret, 0); }
    Speak(AfterStep(L"Redone.", from < 0 || g_page != was));
}

// ---------------------------------------------------------------- showing and committing pages
static void PrepareRich(HWND h) {
    SendMessageW(h, EM_EXLIMITTEXT, 0, 0x7FFFFFF0);
    LRESULT lang = SendMessageW(h, EM_GETLANGOPTIONS, 0, 0);
    lang &= ~(IMF_AUTOFONT | IMF_AUTOFONTSIZEADJUST | IMF_DUALFONT);
    SendMessageW(h, EM_SETLANGOPTIONS, 0, lang);
    SendMessageW(h, EM_SETTYPOGRAPHYOPTIONS, TO_ADVANCEDTYPOGRAPHY, TO_ADVANCEDTYPOGRAPHY);
}

static DWORD g_eventMask = ENM_CHANGE | ENM_SELCHANGE | ENM_PROTECTED;

template <class F>
static void ForParas(const Block& b, F f);
template <class F>
static bool ChangeParas(Block& b, F f);

// Merge blocks read back from the editor into the document, keeping unchanged blocks as they were.
static void MergePage(std::vector<Block> nb) {
    Document& d = g_doc;
    int a = d.PageBegin(g_page), b = d.PageEnd(g_page);
    int oldN = b - a, nn = (int)nb.size();
    DocState u;  // the page as it was, and the paragraph after it, which may go on from it
    int more = b < (int)d.blocks.size() ? 1 : 0;
    if (!g_partOfStep) u.blocks.assign(d.blocks.begin() + a, d.blocks.begin() + b + more);
    bool firstBr = !d.blocks[a].isTable && d.blocks[a].p.brBefore;
    bool lastBr = !d.blocks[b - 1].isTable && d.blocks[b - 1].p.brAfter;
    bool firstCont = !d.blocks[a].isTable && d.blocks[a].p.cont;
    int pre = 0;
    while (pre < nn && pre < oldN && SameBlock(nb[pre], d.blocks[a + pre], g_opt.halfPts)) {
        nb[pre] = std::move(d.blocks[a + pre]);
        ++pre;
    }
    int suf = 0;
    while (suf < nn - pre && suf < oldN - pre && SameBlock(nb[nn - 1 - suf], d.blocks[b - 1 - suf], g_opt.halfPts)) {
        nb[nn - 1 - suf] = std::move(d.blocks[b - 1 - suf]);
        ++suf;
    }
    int nm = nn - pre - suf, om = oldN - pre - suf;
    if (!g_partOfStep && (nm || om)) {
        u.from = a;
        u.count = nn + more;
        u.pageStart = d.pageStart;
        u.wordPage = d.wordPage;
        u.modified = d.modified;
        u.page = g_page;
        u.session = g_session;
        u.setup = d.page;
        PushUndo(std::move(u));
    }
    std::vector<std::pair<std::string, bool>> sects;
    for (int j = 0; j < om; ++j) {
        const Block& ob = d.blocks[a + pre + j];
        if (!ob.isTable && !ob.p.sectPr.empty()) sects.push_back({ob.p.sectPr, ob.p.sectNewPage});
    }
    for (int j = 0; j < nm; ++j) {
        Block& n = nb[pre + j];
        n.dirty = true;
        if (j >= om) continue;
        const Block& o = d.blocks[a + pre + j];
        if (!n.isTable && !o.isTable) KeepParaDetails(d, n.p, o.p);
    }
    // tables: in order when there are as many as before, else the one with the most equal rows
    std::vector<int> newT, oldT;
    for (int j = 0; j < nm; ++j) if (nb[pre + j].isTable) newT.push_back(pre + j);
    for (int j = 0; j < om; ++j) if (d.blocks[a + pre + j].isTable) oldT.push_back(a + pre + j);
    bool inOrder = newT.size() == oldT.size();
    for (size_t k = 0; k < newT.size(); ++k) {
        Table& t = nb[newT[k]].t;
        size_t from = inOrder ? k : oldT.size();
        int most = 0;
        for (size_t q = 0; !inOrder && q < oldT.size(); ++q) {
            int same = oldT[q] < 0 ? 0 : SameRows(t, d.blocks[oldT[q]].t);
            if (same > most) { most = same; from = q; }
        }
        if (from >= oldT.size()) continue;
        KeepTableDetails(d, t, d.blocks[oldT[from]].t, g_opt.halfPts);
        oldT[from] = -1;
    }
    std::vector<const Para*> was;
    std::vector<Para*> now;
    for (int j = 0; j < om; ++j) ForParas(d.blocks[a + pre + j], [&](const Para& p) { was.push_back(&p); });
    for (int j = 0; j < nm; ++j) ChangeParas(nb[pre + j], [&](Para& p) { now.push_back(&p); return false; });
    CarryKept(was, now, g_opt.halfPts);
    if (!sects.empty()) {
        // section breaks stay at the end of the changed part
        std::vector<int> targets;
        for (int j = nm - 1; j >= 0 && targets.size() < sects.size(); --j)
            if (!nb[pre + j].isTable) targets.insert(targets.begin(), pre + j);
        if (targets.empty() && pre > 0 && !nb[pre - 1].isTable) { targets.push_back(pre - 1); nb[pre - 1].dirty = true; }
        size_t off = sects.size() - std::min(sects.size(), targets.size());
        for (size_t k = 0; k < targets.size() && off + k < sects.size(); ++k) {
            nb[targets[k]].p.sectPr = sects[off + k].first;
            nb[targets[k]].p.sectNewPage = sects[off + k].second;
        }
    }
    if (pre == 0 && !nb[0].isTable) { nb[0].p.brBefore = firstBr; nb[0].p.cont = firstCont; }
    if (b < (int)d.blocks.size() && !d.blocks[b].isTable && d.blocks[b].p.cont) {  // the last paragraph goes on on the next page
        if (nb.back().isTable) d.blocks[b].p.cont = false; else { nb.back().dirty = true; nb.back().raw.clear(); nb.back().runChanges.clear(); nb.back().paraChanged = false; }
    }
    if (suf == 0 && !nb.back().isTable) nb.back().p.brAfter = lastBr;
    d.blocks.erase(d.blocks.begin() + a, d.blocks.begin() + b);
    d.blocks.insert(d.blocks.begin() + a, std::make_move_iterator(nb.begin()), std::make_move_iterator(nb.end()));
    for (int p = g_page + 1; p < d.PageCount(); ++p) d.pageStart[p] += nn - oldN;
    d.modified = true;
}

bool CommitPage() {
    if (!EditorModified()) return false;
    std::string rtf = StreamOutRtf(g_edit);
    StreamInRtf(g_hidden, rtf, false);
    std::vector<Block> nb = ReadBack(g_hidden, g_doc, g_map, g_opt);
    SetWindowTextW(g_hidden, L"");
    MergePage(std::move(nb));
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    return true;
}

// announce: 0 quiet, 1 page number, 2 page number and first line, 3 page number and caret line
static std::wstring SyncTableState();
static std::wstring LineWithFormat(bool newParagraph, bool& any);
static std::wstring ParagraphWords(int* level = nullptr);
static std::wstring TextAround(LONG a, LONG b);

static void PageIsShown();
// announce: 0 nothing, 1 the page if Preferences say so, 2 the page and the line, 3 only a table that the caret comes into
void ShowPage(int page, LONG caret, int announce) {
    CommitPage();
    EndAllPages(false);
    if (page < 0) page = 0;
    if (page >= g_doc.PageCount()) page = g_doc.PageCount() - 1;
    g_page = page;
    g_nums = ComputeNumbers(g_doc);
    std::string rtf = RenderRtf(g_doc, g_doc.PageBegin(page), g_doc.PageEnd(page), g_nums, g_opt, g_map);
    g_busy = true;
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, 0);
    SendMessageW(g_edit, WM_SETREDRAW, FALSE, 0);
    g_allowProtected = true;
    StreamInRtf(g_edit, rtf, false);
    g_allowProtected = false;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    SendMessageW(g_edit, EM_EMPTYUNDOBUFFER, 0, 0);
    if (caret == -2) {  // start of the last line
        LONG lines = (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0);
        caret = (LONG)EditLineIndex(g_edit, std::max<LONG>(0, lines - 1));
    } else if (caret == -3) {  // start of the last paragraph
        std::wstring t = RawText(g_edit);
        size_t e = t.size();
        if (e > 1 && t[e - 2] == 0xFFFB) --e;  // the empty line that follows a table at the end of a page is no paragraph
        size_t p = e ? t.rfind(L'\r', e - 1) : std::wstring::npos;
        caret = p == std::wstring::npos ? 0 : (LONG)p + 1;
    }
    SetCaret(caret);
    SendMessageW(g_edit, WM_SETREDRAW, TRUE, 0);
    SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);  // while nothing is drawn it does not scroll
    InvalidateRect(g_edit, nullptr, TRUE);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, g_eventMask);
    g_busy = false;
    PageIsShown();
    TextWasChanged(g_edit);
    TextSelectionMoved(g_edit);
    UpdateStatus();
    UpdateTitle();
    std::wstring table = SyncTableState();
    if (announce == 3) {
        if (!table.empty()) Speak(table, false);
    } else if (announce) {
        std::wstring s = g_set.announce || announce >= 2 ? PageWord(page) : L"";
        if (announce >= 2) {
            if (!table.empty()) s += (s.empty() ? L"" : L". ") + table;
            bool any = false;
            std::wstring line = LineWithFormat(true, any);
            if (!s.empty() && !line.empty()) s += L". ";
            line = Capital(line);
            s += line;
        }
        if (!s.empty()) Speak(s);
    }
}

void ResetDocument() {
    DropDocUndo();
    NewDocument(g_doc);
    g_doc.displayFont = g_set.font;
    g_format = FMT_DOCX;
    g_textMark = 2;
    g_textAsked = false;
    g_page = 0;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    ShowPage(0, 0, 0);
    GuardSaved(KEPT_WORD);
}

// ---------------------------------------------------------------- a page that gets full
// While writing, what has no room on the page goes to the next one, with the caret when it is in that part. It is looked at after a
// space or Enter and in a pause, so that a word is not taken apart while it is typed. When the caret stays (text is put in further up)
// the page is a little longer until an arrow key or a command leaves the line: showing it again would end the editor's own undo.
static const UINT_PTR kFillTimer = 0xB8;
static const UINT WM_PAGEFILLS = WM_APP + 0x32;
static struct {
    double limit = 0, lines = 0, quick = 0;  // of the page when it was shown: what it may have, what it had, and that by LinesOf
    LONG hold = -1;                          // no need to look again before the caret is here
    bool over = false, composing = false;
} g_fill;

static void PageIsShown() {
    double full = LinesPerPage(g_doc);
    g_fill.lines = PageLines(g_doc, g_page);
    g_fill.limit = g_fill.lines > full * 1.5 ? full : std::max(full, g_fill.lines);  // a page from Word can have a little more
    g_sessionText = RawText(g_edit);
    ++g_session;
    g_undoing = false;
    g_fill.quick = LinesOf(g_sessionText, g_doc);
    g_fill.hold = -1;
    g_fill.over = false;
}
static Spot SpotOf(LONG caret) {  // the page is committed
    PageLayout L = Layout(g_page);
    int b = BlockAt(L, caret);
    return {b, caret - L.blockStart[b - g_doc.PageBegin(g_page)]};
}
// After a change of the document itself. limit: what the page may have, when that is known.
static void ShowSpot(const Spot& s, double limit) {
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    ShowPage(g_doc.PageOfBlock(s.block), 0, 0);
    SetCaret(Layout(g_page).blockStart[s.block - g_doc.PageBegin(g_page)] + s.off);
    if (limit > 0) { g_fill.limit = limit; g_fill.over = g_fill.lines > limit + 1e-6; }
}
static void ShowSpot(const Spot& s) { ShowSpot(s, 0); }
static void Flow(Spot spot) {
    int was = g_page;
    KeepForUndo(Caret(), L"", true);
    FlowPages(g_doc, g_page, g_fill.limit, &spot);
    ShowSpot(spot);
    if (g_page != was) Speak(PageWord(g_page), false);
}
static void SettlePage() {
    CommitPage();
    g_nums = ComputeNumbers(g_doc);
    Flow(SpotOf(Caret()));
}
void FillCheck(bool pause) {
    if (g_busy || g_all.on || g_fill.composing || BackspaceWaiting() || !IsWindowEnabled(g_main)) return;
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    LONG c = cr.cpMax;
    if (cr.cpMin != c || (c < g_fill.hold && !pause)) return;
    std::wstring t = RawText(g_edit);
    if (!pause && (c <= 0 || c > (LONG)t.size() || (t[c - 1] != L' ' && t[c - 1] != L'\r' && t[c - 1] != L'\t'))) return;
    double quick = LinesOf(t, g_doc);
    if (g_fill.lines + quick - g_fill.quick <= g_fill.limit + 1e-6) { g_fill.over = false; return; }
    if (c < g_fill.hold) return;
    CommitPage();
    g_nums = ComputeNumbers(g_doc);
    g_fill.lines = PageLines(g_doc, g_page);
    g_fill.quick = quick;
    Spot cut, me = SpotOf(c);
    g_fill.over = FindCut(g_doc, g_page, g_fill.limit, cut);
    if (!g_fill.over) return;
    if (me.block > cut.block || (me.block == cut.block && me.off >= cut.off)) Flow(me);
    else g_fill.hold = c + 60;
}

// In a pause of typing the page is taken over now and then, so that Ctrl+Z goes back step by step on another page, too.
static void KeepWhileTyping() {
    static ULONGLONG last = 0;
    if (g_busy || g_all.on || g_undoing || g_fill.composing || BackspaceWaiting() || !IsWindowEnabled(g_main) || GetTickCount64() - last < 3000) return;
    CommitPage();
    last = GetTickCount64();
}

// ---------------------------------------------------------------- files
static std::wstring Ext(const std::wstring& p) {
    size_t dot = p.find_last_of(L'.');
    size_t slash = p.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    std::wstring e = p.substr(dot);
    CharLowerBuffW(&e[0], (DWORD)e.size());
    return e;
}

static bool ReadAll(const std::wstring& path, std::string& out) { return ReadWhole(path, out); }

static bool WriteAll(const std::wstring& path, const std::string& data) {
    std::wstring tmp = path + L".awtmp";
    if (WriteWhole(tmp, {&data}) && TakePlace(tmp, path)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}

static std::wstring DecodeText(const std::string& b) {
    if (b.size() >= 2 && (unsigned char)b[0] == 0xFF && (unsigned char)b[1] == 0xFE)
        return std::wstring(reinterpret_cast<const wchar_t*>(b.data() + 2), (b.size() - 2) / 2);
    size_t off = (b.size() >= 3 && (unsigned char)b[0] == 0xEF && (unsigned char)b[1] == 0xBB && (unsigned char)b[2] == 0xBF) ? 3 : 0;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, b.data() + off, (int)(b.size() - off), nullptr, 0);
    UINT cp = CP_UTF8;
    if (n == 0 && b.size() > off) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, b.data() + off, (int)(b.size() - off), nullptr, 0); }
    std::wstring w(n, L'\0');
    if (n) MultiByteToWideChar(cp, 0, b.data() + off, (int)(b.size() - off), &w[0], n);
    return w;
}

// Files that hold only text. They stay so when they are saved.
static bool IsTextPath(const std::wstring& ext) {
    for (auto e : {L".txt", L".md", L".markdown", L".text", L".log", L".csv", L".tsv", L".ini", L".srt"}) if (ext == e) return true;
    return false;
}

static std::vector<Para> ParasFromText(const std::wstring& text) {
    std::vector<Para> out;
    std::wstring cur;
    bool newPage = false;
    auto push = [&]() {
        Para p;
        p.brBefore = newPage;
        newPage = false;
        if (!cur.empty()) { Run r; r.text = cur; p.runs.push_back(r); }
        out.push_back(std::move(p));
        cur.clear();
    };
    for (size_t i = 0; i < text.size(); ++i) {
        wchar_t c = text[i];
        if (c == L'\r') { if (i + 1 < text.size() && text[i + 1] == L'\n') ++i; push(); }
        else if (c == L'\n') push();
        else if (c == L'\f') { if (!cur.empty()) push(); if (!out.empty()) newPage = true; }
        else cur += c;
    }
    push();
    while (out.size() > 1 && !out.back().HasContent()) out.pop_back();
    return out;
}

static bool g_opensKept = false;  // a copy of unsaved work is being opened, not a file of the user
void AddRecent(const std::wstring& path) {
    if (g_opensKept) return;
    auto& r = g_set.recent;
    r.erase(std::remove_if(r.begin(), r.end(), [&](const std::wstring& x) { return _wcsicmp(x.c_str(), path.c_str()) == 0; }), r.end());
    r.insert(r.begin(), path);
    if (r.size() > (size_t)kRecent) r.resize(kRecent);
    SaveSettings();
}

void RefreshRecentMenu() {
    HMENU file = GetSubMenu(GetMenu(g_main), 0);
    HMENU rec = nullptr;
    for (int i = 0; i < GetMenuItemCount(file); ++i) {
        HMENU sub = GetSubMenu(file, i);
        if (sub) { rec = sub; break; }
    }
    if (!rec) return;
    while (GetMenuItemCount(rec) > 0) DeleteMenu(rec, 0, MF_BYPOSITION);
    if (g_set.recent.empty()) { AppendMenuW(rec, MF_STRING | MF_GRAYED, IDM_FILE_RECENT, L"(none)"); return; }
    for (size_t i = 0; i < g_set.recent.size() && i < 9; ++i) {
        std::wstring label = L"&" + std::to_wstring(i + 1) + L" " + g_set.recent[i];
        AppendMenuW(rec, MF_STRING, IDM_FILE_RECENT + (UINT)i, label.c_str());
    }
}

bool OpenPath(const std::wstring& path, bool quiet) {
    if (OpenElsewhere(path)) return false;
    if (IsWorkbookPath(path)) return OpenWorkbook(path, quiet);
    if (IsDeckPath(path)) return OpenDeck(path, quiet);
    if (IsPdfPath(path)) return OpenPdf(path, quiet);
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    Speak(L"Opening...");
    std::wstring ext = Ext(path), err;
    Document nd;
    nd.displayFont = g_set.font;
    bool ok = false;
    FileFormat fmt = FMT_DOCX;
    bool web = false;
    if (ext == L".doc" || ext == L".dot" || ext == L".htm" || ext == L".html") {  // many files with this name are something else inside
        char b[9] = {0};
        unsigned got = 0;
        if (ReadStart(path, b, 8, got) && got >= 4 && memcmp(b, "PK", 2) != 0 && memcmp(b, "\xD0\xCF\x11\xE0", 4) != 0) {
            nd.origin.old = true;
            if (memcmp(b, "{\\rtf", 5) == 0) ext = L".rtf"; else { std::string all; ext = L".txt"; web = ReadAll(path, all) && all.substr(0, 4000).find('<') != std::string::npos; }
        }
    }
    if (ext == L".rtf") {
        std::string data;
        if (ReadAll(path, data)) {
            Origin from = nd.origin;
            NewDocument(nd);
            nd.origin = from;
            StreamInRtf(g_hidden, data, false);
            RenderMap none;
            nd.blocks = ReadBack(g_hidden, nd, none, g_opt);
            SetWindowTextW(g_hidden, L"");
            Paginate(nd, false);
            ok = true;
            fmt = FMT_RTF;
        } else err = L"The file could not be read.";
    } else if (IsTextPath(ext)) {
        std::string data;
        if (ReadAll(path, data)) {
            Origin from = nd.origin;
            NewDocument(nd);
            nd.origin = from;
            nd.blocks.clear();
            for (auto& p : ParasFromText(web ? Utf8ToWide(old::WebText(data)) : DecodeText(data))) { Block b; b.p = std::move(p); nd.blocks.push_back(std::move(b)); }
            if (nd.blocks.empty()) nd.blocks.emplace_back();
            Paginate(nd, false);
            ok = true;
            fmt = FMT_TXT;
            g_textMark = !data.empty() && ((unsigned char)data[0] == 0xEF || (unsigned char)data[0] == 0xFF) ? 1 : std::none_of(data.begin(), data.end(), [](char c) { return (unsigned char)c >= 0x80; }) ? 2 : 0;
        } else err = L"The file could not be read.";
    } else {
        ok = LoadDocx(path, nd, err);
    }
    SetCursor(old);
    if (!ok && err == kCancelled) return false;
    if (!ok) {
        Msg(L"Could not open " + path + L".\n" + err, MB_ICONERROR);
        return false;
    }
    nd.path = path;
    nd.modified = false;
    g_doc = std::move(nd);
    GuardSaved(KEPT_WORD);
    DropDocUndo();
    g_format = g_doc.origin.old ? FMT_DOCX : fmt;
    g_textAsked = false;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    int page = 0;
    LONG caret = 0;
    if (g_set.resume && !g_autoTest) {
        std::wstring v = IniGet(L"Positions", PathKey(path).c_str(), L"");
        if (!v.empty()) {
            page = _wtoi(v.c_str());
            size_t comma = v.find(L',');
            if (comma != std::wstring::npos) caret = _wtol(v.c_str() + comma + 1);
        }
    }
    if (page >= g_doc.PageCount()) { page = 0; caret = 0; }
    ShowPage(page, caret, 0);
    if (!g_autoTest && ThisApp() == APP_DOC && !IsWindowVisible(g_main)) ShowWordWindow();  // the program was started with this file
    std::wstring first = WillReadLooks(g_edit) ? L"" : ParagraphWords();  // NVDA reads the line with its heading
    AddRecent(path);
    RefreshRecentMenu();
    if (!quiet) {
        size_t p = path.find_last_of(L"\\/");
        std::wstring from = OriginWords(g_doc.origin, OFFICE_WORD), lost = LostWords(g_doc.origin);
        if (wm::HasTracked(g_doc)) from += (from.empty() ? L"" : L" ") + std::wstring(L"It has tracked changes. Tracked Changes in the Tools menu lists them.");
        if (!lost.empty()) Msg(lost, MB_ICONINFORMATION);
        SpeakAfterDialog(L"Opened " + path.substr(p == std::wstring::npos ? 0 : p + 1) + L". " + PageOf(page) + L"." + (first.empty() ? L"" : L" " + Capital(first) + L".") + (from.empty() ? L"" : L" " + from));
    }
    return true;
}

// A copy of work that was not saved, from a run that ended: it becomes the open document again, under its
// own name, with changes to save.
bool OpenKept(const Kept& k) {
    g_opensKept = true;
    bool ok = OpenPath(k.file, true);
    g_opensKept = false;
    if (!ok) return false;
    if (k.kind == KEPT_SHEET) { WorkbookWasKept(k.path); return true; }
    if (k.kind == KEPT_SLIDES) { DeckWasKept(k.path); return true; }
    g_doc.path = k.path;
    g_doc.modified = true;
    std::wstring e = Ext(k.path);
    g_format = e == L".rtf" ? FMT_RTF : IsTextPath(e) ? FMT_TXT : FMT_DOCX;
    ShowPage(std::min(k.page, g_doc.PageCount() - 1), 0, 0);
    if (!g_autoTest) ShowWordWindow();
    return true;
}

// The document with whole paragraphs, for all that has pages of its own or none.
struct Whole {
    Document own;
    const Document& d;
    Whole() : own(AnyParts(g_doc) ? g_doc : Document()), d(own.blocks.empty() ? g_doc : own) { if (!own.blocks.empty()) JoinParts(own); }
};

static std::string PlainTextOfDocument() {
    Whole w;
    const Document& g_doc = w.d;
    Numbers n = ComputeNumbers(g_doc);
    std::wstring s;
    bool after = false;  // only the page breaks of the writer, not where a page happens to be full
    for (size_t b = 0; b < g_doc.blocks.size(); ++b) {
        const Block& k = g_doc.blocks[b];
        if (b && (after || (!k.isTable && k.p.brBefore))) s += L'\f';
        after = !k.isTable && (k.p.brAfter || (!k.p.sectPr.empty() && k.p.sectNewPage));
        for (wchar_t c : PlainBlockText(g_doc, k, n)) if (c == L'\v') s += L"\r\n"; else s += c;
        s += L"\r\n";
    }
    bool any = false;
    for (size_t i = 0; i < g_doc.notes.size(); ++i) {
        if (!n.note[i]) continue;
        if (!any) { s += L"\r\nNotes\r\n"; any = true; }
        s += L"[" + NoteLabel(g_doc, n.note[i], g_doc.notes[i].endnote) + L"] " + g_doc.notes[i].Text() + L"\r\n";
    }
    std::string text = WideToUtf8(s);
    bool mark = g_textMark == 1 || (g_textMark == 2 && std::any_of(text.begin(), text.end(), [](char c) { return (unsigned char)c >= 0x80; }));
    return (mark ? "\xEF\xBB\xBF" : "") + text;
}

// What a text file cannot hold, in words; "" when nothing would be lost.
static std::wstring MoreThanText() {
    bool head = false, look = false, list = false, table = false, link = false;
    for (auto& b : g_doc.blocks) {
        table |= b.isTable;
        ForParas(b, [&](const Para& p) {
            head |= p.heading > 0;
            list |= p.list != LT_NONE;
            look |= p.align != AL_LEFT;
            for (auto& r : p.runs) { look |= r.kind == RK_TEXT && (r.flags || r.halfPts || r.font >= 0 || r.color != kAutoColor); link |= !r.link.empty(); }
        });
    }
    bool pic = false;
    for (int n : ComputeNumbers(g_doc).obj) pic |= n > 0;
    std::wstring s;
    auto add = [&](bool on, const wchar_t* w) { if (on) s += (s.empty() ? L"" : L", ") + std::wstring(w); };
    add(head, L"headings");
    add(look, L"bold and other looks of letters");
    add(list, L"lists");
    add(table, L"tables");
    add(link, L"links");
    add(pic, L"pictures and charts");
    return s;
}

bool SaveTo(const std::wstring& path) {
    CommitPage();
    std::wstring ext = Ext(path), err;
    bool ok;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    if (ext == L".rtf") {
        RenderOptions o = g_opt;
        o.exportMode = true;
        RenderMap m;
        Whole w;
        Numbers n = ComputeNumbers(w.d);
        ok = WriteAll(path, RenderRtf(w.d, 0, (int)w.d.blocks.size(), n, o, m));
        if (!ok) err = L"The file could not be written.";
        g_format = FMT_RTF;
    } else if (IsTextPath(ext) || (g_format == FMT_TXT && !g_doc.path.empty() && _wcsicmp(path.c_str(), g_doc.path.c_str()) == 0)) {
        ok = WriteAll(path, PlainTextOfDocument());
        if (!ok) err = L"The file could not be written.";
        g_format = FMT_TXT;
    } else {
        ok = SaveDocx(g_doc, path, err);
        g_format = FMT_DOCX;
    }
    SetCursor(old);
    if (!ok) { Msg(L"Could not save " + path + L".\n" + err, MB_ICONERROR); return false; }
    g_doc.path = path;
    g_doc.modified = false;
    g_doc.origin.old = false;
    g_doc.origin.lost.clear();
    GuardSaved(KEPT_WORD);
    for (auto* list : {&g_docUndo, &g_docRedo}) for (auto& u : *list) u.modified = true;  // not what is in the file now
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    AddRecent(path);
    RefreshRecentMenu();
    RememberPosition();
    UpdateTitle();
    UpdateStatus();
    return true;
}

// The Open and Save As windows of Windows. When one cannot be shown at all, the name can be typed instead.
bool FileDialog(OPENFILENAMEW* o, bool save) {
    if (save ? GetSaveFileNameW(o) : GetOpenFileNameW(o)) return true;
    DWORD e = CommDlgExtendedError();
    if (!e) return false;  // cancelled
    if (e == FNERR_INVALIDFILENAME) o->lpstrFile[0] = 0;
    std::wstring v = o->lpstrFile;
    for (;;) {
        if (!Prompt(save ? L"Save As" : L"Open", L"Windows could not show its file window. Type the whole name, for example D:\\Books\\Chapter 1.docx:", v, o->hwndOwner)) return false;
        while (!v.empty() && (v.back() == L' ' || v.back() == L'"')) v.pop_back();
        while (!v.empty() && (v[0] == L' ' || v[0] == L'"')) v.erase(0, 1);
        if (v.empty() || v.size() + 1 >= o->nMaxFile) return false;
        bool there = GetFileAttributesW(v.c_str()) != INVALID_FILE_ATTRIBUTES;
        if (!save && !there) { Msg(L"There is no file with this name.", MB_ICONWARNING, o->hwndOwner); continue; }
        if (save && there && Msg(L"There is a file with this name. Replace it?", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2, o->hwndOwner) != IDYES) continue;
        break;
    }
    wcscpy(o->lpstrFile, v.c_str());
    o->nFilterIndex = o->nFilterIndex ? o->nFilterIndex : 1;
    return true;
}

static bool AskPath(std::wstring& out, bool save) {
    if (g_autoTest) return false;
    wchar_t buf[MAX_PATH * 4] = {0};
    if (save && !g_doc.path.empty()) {
        std::wstring base = g_doc.path;
        size_t dot = base.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > base.find_last_of(L"\\/")) base = base.substr(0, dot);
        wcsncpy(buf, base.c_str(), MAX_PATH * 4 - 1);
    }
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = MAX_PATH * 4;
    if (save) {
        ofn.lpstrFilter = L"Word Document (*.docx)\0*.docx\0Rich Text (*.rtf)\0*.rtf\0Plain Text (*.txt)\0*.txt\0";
        ofn.nFilterIndex = g_format == FMT_RTF ? 2 : g_format == FMT_TXT ? 3 : 1;
        ofn.lpstrDefExt = L"docx";
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    } else {
        ofn.lpstrFilter = OpenFilter();
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    }
    if (!FileDialog(&ofn, save)) return false;
    out = buf;
    if (save) {
        static const wchar_t* exts[] = {L".docx", L".docx", L".rtf", L".txt"};
        std::wstring want = exts[std::min<DWORD>(ofn.nFilterIndex, 3)];
        if (Ext(out) != L".docx" && Ext(out) != L".rtf" && !(IsTextPath(Ext(out)) && (Ext(out) == L".txt" || want == L".txt"))) out += want;
    }
    return true;
}

static bool SaveDocument(bool forceAsk) {
    std::wstring path = g_doc.path;
    if (forceAsk || path.empty() || g_doc.origin.old) {
        if (!AskPath(path, true)) return false;
    }
    if (IsTextPath(Ext(path)) && !g_textAsked && !g_autoTest) {
        CommitPage();
        std::wstring more = MoreThanText();
        if (!more.empty()) {
            int r = Msg(L"A text file holds only the words. This would not be in it: " + more + L".\n\nSave it as a Word document (.docx) instead? With No, only the words are saved.", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return false;
            if (r == IDNO) g_textAsked = true;
            else {
                g_format = FMT_DOCX;
                size_t dot = path.find_last_of(L'.');
                path = path.substr(0, dot) + L".docx";
                if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && !AskPath(path, true)) return false;
            }
        }
    }
    if (!OriginFor(path) && !MayLosePassword(g_doc.origin, g_main)) return false;
    bool other = _wcsicmp(path.c_str(), g_doc.path.c_str()) != 0;
    if (!SaveTo(path)) return false;
    if (other) SpeakAfterDialog(L"Saved as " + path.substr(path.find_last_of(L"\\/") + 1) + L"."); else Speak(L"Saved.");
    return true;
}

static bool ConfirmDiscard() {
    if (!g_doc.modified && !EditorModified()) return true;
    int r = Msg(L"Save the changes to the document?", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return SaveDocument(false);
    return true;
}

// A document made by another program of the four, such as the text of a PDF file: a new one, not saved yet.
void TakeDocument(Document&& d, const std::wstring& say) {
    if (!ConfirmDiscard()) return;
    RememberPosition();
    ResetDocument();
    d.displayFont = g_set.font;
    g_doc = std::move(d);
    ShowPage(0, 0, 0);
    if (!g_autoTest) ShowWordWindow();
    SpeakAfterDialog(say);
}

// Handed over by PDF (Edit the Text in Doc): a file of its own in the temporary files, gone after this.
static void TakeHandedOver(const std::wstring& file, const std::wstring& say) {
    Document d;
    std::wstring err;
    bool ok = LoadDocx(file, d, err);
    DeleteFileW(file.c_str());
    if (!ok) { Msg(L"The text could not be taken over.\n" + err, MB_ICONERROR); return; }
    d.path.clear();
    TakeDocument(std::move(d), say);
    g_doc.modified = true;
    UpdateTitle();
}

// ---------------------------------------------------------------- dialogs
static void InitAutoCancel(HWND h) {
    if (g_autoTest) PostMessageW(h, WM_COMMAND, IDCANCEL, 0);
}

static std::wstring GetText(HWND h, int id) {
    HWND c = GetDlgItem(h, id);
    int n = GetWindowTextLengthW(c);
    std::wstring s(n + 1, L'\0');
    GetWindowTextW(c, &s[0], n + 1);
    s.resize(n);
    return s;
}

struct PromptData { std::wstring title, label, value; bool hidden = false; };

static INT_PTR CALLBACK PromptProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (PromptData*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (PromptData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, d->title.c_str());
        SetDlgItemTextW(h, IDC_PROMPT_LABEL, d->label.c_str());
        if (d->hidden) { HWND e = GetDlgItem(h, IDC_PROMPT_EDIT); SetWindowLongPtrW(e, GWL_STYLE, GetWindowLongPtrW(e, GWL_STYLE) | ES_PASSWORD); SendMessageW(e, EM_SETPASSWORDCHAR, 0x25CF, 0); }
        SetDlgItemTextW(h, IDC_PROMPT_EDIT, d->value.c_str());
        SendDlgItemMessageW(h, IDC_PROMPT_EDIT, EM_SETSEL, 0, -1);
        InitAutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) { d->value = GetText(h, IDC_PROMPT_EDIT); EndDialog(h, IDOK); return TRUE; }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

bool Prompt(const std::wstring& title, const std::wstring& label, std::wstring& value, HWND owner) {
    if (TestInput(value)) return true;
    PromptData d{title, label, value};
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_PROMPT), owner ? owner : g_main, PromptProc, (LPARAM)&d) != IDOK) return false;
    value = d.value;
    return true;
}

bool PromptPassword(const std::wstring& title, const std::wstring& label, std::wstring& value, HWND owner) {
    if (TestInput(value)) return true;
    PromptData d{title, label, value, true};
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_PROMPT), owner ? owner : g_main, PromptProc, (LPARAM)&d) != IDOK) return false;
    value = d.value;
    return true;
}

struct NoteData { std::wstring title, label, text; };

static INT_PTR CALLBACK NoteProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (NoteData*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (NoteData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, d->title.c_str());
        SetDlgItemTextW(h, IDC_NOTE_LABEL, d->label.c_str());
        SetDlgItemTextW(h, IDC_NOTE_TEXT, d->text.c_str());
        InitAutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) { d->text = GetText(h, IDC_NOTE_TEXT); EndDialog(h, IDOK); return TRUE; }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

bool AskLong(const std::wstring& title, const std::wstring& label, std::wstring& text, HWND owner) {
    if (TestInput(text)) return true;
    NoteData d{title, label, text};
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NOTE), owner ? owner : g_main, NoteProc, (LPARAM)&d) != IDOK) return false;
    text = d.text;
    return true;
}
static bool NoteDialog(const std::wstring& title, const std::wstring& label, std::wstring& text) { return AskLong(title, label, text); }

std::wstring DateToday() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t b[20];
    swprintf(b, 20, L"%04d-%02d-%02d", t.wYear, t.wMonth, t.wDay);
    return b;
}
std::wstring CommentName(HWND owner) {
    if (g_autoTest) return L"Tester";
    std::wstring name = IniGet(L"General", L"Name", L"");
    if (!name.empty()) return name;
    wchar_t b[260] = L"";
    DWORD n = 260;
    GetUserNameW(b, &n);
    name = b;
    if (!Prompt(L"Your Name", L"Your &name, shown with the comments you write:", name, owner)) return L"";
    if (name.empty()) name = b;
    IniSet(L"General", L"Name", name);
    return name;
}

static INT_PTR CALLBACK TextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_INITDIALOG: {
        auto* p = (std::pair<std::wstring, std::wstring>*)l;
        SetWindowTextW(h, p->first.c_str());
        SetDlgItemTextW(h, IDC_TEXT_BODY, p->second.c_str());
        SetFocus(GetDlgItem(h, IDC_TEXT_BODY));
        SendDlgItemMessageW(h, IDC_TEXT_BODY, EM_SETSEL, 0, 0);
        InitAutoCancel(h);
        return FALSE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDCANCEL || LOWORD(w) == IDOK) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

void ShowText(const std::wstring& title, const std::wstring& body, HWND owner) {
    std::pair<std::wstring, std::wstring> p{title, body};
    DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_TEXT), owner ? owner : g_main, TextProc, (LPARAM)&p);
}

// chart dialog
struct ChartData { std::wstring title; Chart chart; };

static void ChartSummaryRefresh(HWND h) {
    Chart c;
    c.type = (int)SendDlgItemMessageW(h, IDC_CH_TYPE, CB_GETCURSEL, 0, 0);
    c.title = GetText(h, IDC_CH_TITLE);
    std::wstring err;
    if (ChartFromText(GetText(h, IDC_CH_DATA), c, err)) SetDlgItemTextW(h, IDC_CH_SUMMARY, ChartSummary(c).c_str());
    else SetDlgItemTextW(h, IDC_CH_SUMMARY, err.c_str());
}

static INT_PTR CALLBACK ChartProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* d = (ChartData*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        d = (ChartData*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, d->title.c_str());
        for (int i = 0; i < CT_COUNT; ++i) SendDlgItemMessageW(h, IDC_CH_TYPE, CB_ADDSTRING, 0, (LPARAM)ChartTypeName(i).c_str());
        SendDlgItemMessageW(h, IDC_CH_TYPE, CB_SETCURSEL, d->chart.type, 0);
        SetDlgItemTextW(h, IDC_CH_TITLE, d->chart.title.c_str());
        SetDlgItemTextW(h, IDC_CH_DATA, ChartToText(d->chart).c_str());
        ChartSummaryRefresh(h);
        InitAutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if ((LOWORD(w) == IDC_CH_DATA || LOWORD(w) == IDC_CH_TITLE) && HIWORD(w) == EN_CHANGE) { ChartSummaryRefresh(h); return TRUE; }
        if (LOWORD(w) == IDC_CH_TYPE && HIWORD(w) == CBN_SELCHANGE) { ChartSummaryRefresh(h); return TRUE; }
        if (LOWORD(w) == IDOK) {
            Chart c;
            c.type = (int)SendDlgItemMessageW(h, IDC_CH_TYPE, CB_GETCURSEL, 0, 0);
            c.title = GetText(h, IDC_CH_TITLE);
            std::wstring err;
            if (!ChartFromText(GetText(h, IDC_CH_DATA), c, err)) {
                MessageBoxW(h, err.c_str(), L"Chart", MB_ICONWARNING);
                SetFocus(GetDlgItem(h, IDC_CH_DATA));
                return TRUE;
            }
            d->chart = c;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

bool ChartDialog(const std::wstring& title, Chart& chart, HWND owner) {
    std::wstring data;
    if (TestInput(data)) {
        std::wstring err;
        if (data.empty()) return true;
        return ChartFromText(data, chart, err);
    }
    ChartData d{title, chart};
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_CHART), owner ? owner : g_main, ChartProc, (LPARAM)&d) != IDOK) return false;
    chart = d.chart;
    return true;
}

// page setup
struct PaperKind { const wchar_t* name; int w, h; };
static const PaperKind kPapers[] = {{L"A4 (21 x 29.7 cm)", 11906, 16838}, {L"A5 (14.8 x 21 cm)", 8391, 11906},
                                {L"A3 (29.7 x 42 cm)", 16838, 23811}, {L"B5 (17.6 x 25 cm)", 9979, 14175},
                                {L"Letter (21.59 x 27.94 cm)", 12240, 15840}, {L"Legal (21.59 x 35.56 cm)", 12240, 20160},
                                {L"Custom", 0, 0}};
static const int kPaperCount = 7;

static std::wstring Cm(int twips) {
    wchar_t b[32];
    swprintf(b, 32, L"%.2f", twips / 566.929);
    std::wstring s = b;
    while (!s.empty() && s.back() == L'0') s.pop_back();
    if (!s.empty() && s.back() == L'.') s.pop_back();
    return s;
}
static int Twips(const std::wstring& cm, bool& ok) {
    wchar_t* e = nullptr;
    double v = wcstod(cm.c_str(), &e);
    ok = e != cm.c_str() && v >= 0 && v < 200;
    return (int)(v * 566.929 + 0.5);
}

static bool g_psInit = false;

static void PsSyncPaper(HWND h) {
    bool ok;
    int w = Twips(GetText(h, IDC_PS_WIDTH), ok), hh = Twips(GetText(h, IDC_PS_HEIGHT), ok);
    int a = std::min(w, hh), b = std::max(w, hh);
    int idx = kPaperCount - 1;
    for (int i = 0; i < kPaperCount - 1; ++i)
        if (std::abs(kPapers[i].w - a) < 40 && std::abs(kPapers[i].h - b) < 40) { idx = i; break; }
    SendDlgItemMessageW(h, IDC_PS_PAPER, CB_SETCURSEL, idx, 0);
    SendDlgItemMessageW(h, IDC_PS_ORIENT, CB_SETCURSEL, w > hh ? 1 : 0, 0);
}

static void PsSyncPreset(HWND h) {
    bool ok;
    int t = Twips(GetText(h, IDC_PS_TOP), ok), b = Twips(GetText(h, IDC_PS_BOTTOM), ok);
    int l = Twips(GetText(h, IDC_PS_LEFT), ok), r = Twips(GetText(h, IDC_PS_RIGHT), ok);
    auto close = [](int a, int b) { return std::abs(a - b) < 20; };
    int idx = 0;
    if (close(t, 1440) && close(b, 1440) && close(l, 1440) && close(r, 1440)) idx = 1;
    else if (close(t, 720) && close(b, 720) && close(l, 720) && close(r, 720)) idx = 2;
    else if (close(t, 1440) && close(b, 1440) && close(l, 1080) && close(r, 1080)) idx = 3;
    else if (close(t, 1440) && close(b, 1440) && close(l, 2880) && close(r, 2880)) idx = 4;
    SendDlgItemMessageW(h, IDC_PS_PRESET, CB_SETCURSEL, idx, 0);
}

static INT_PTR CALLBACK PageSetupProc(HWND h, UINT m, WPARAM w, LPARAM) {
    switch (m) {
    case WM_INITDIALOG: {
        g_psInit = true;
        for (int i = 0; i < kPaperCount; ++i) SendDlgItemMessageW(h, IDC_PS_PAPER, CB_ADDSTRING, 0, (LPARAM)kPapers[i].name);
        SendDlgItemMessageW(h, IDC_PS_ORIENT, CB_ADDSTRING, 0, (LPARAM)L"Portrait");
        SendDlgItemMessageW(h, IDC_PS_ORIENT, CB_ADDSTRING, 0, (LPARAM)L"Landscape");
        for (const wchar_t* s : {L"Keep as they are", L"Bottom centre", L"Bottom right", L"Top centre", L"Top right", L"Remove"})
            SendDlgItemMessageW(h, IDC_PS_NUMBERS, CB_ADDSTRING, 0, (LPARAM)s);
        for (const wchar_t* s : {L"Custom", L"Normal (2.54 cm)", L"Narrow (1.27 cm)", L"Moderate (2.54 and 1.91 cm)", L"Wide (2.54 and 5.08 cm)"})
            SendDlgItemMessageW(h, IDC_PS_PRESET, CB_ADDSTRING, 0, (LPARAM)s);
        const PageSetup& p = g_doc.page;
        SetDlgItemTextW(h, IDC_PS_WIDTH, Cm(p.width).c_str());
        SetDlgItemTextW(h, IDC_PS_HEIGHT, Cm(p.height).c_str());
        SetDlgItemTextW(h, IDC_PS_TOP, Cm(p.top).c_str());
        SetDlgItemTextW(h, IDC_PS_BOTTOM, Cm(p.bottom).c_str());
        SetDlgItemTextW(h, IDC_PS_LEFT, Cm(p.left).c_str());
        SetDlgItemTextW(h, IDC_PS_RIGHT, Cm(p.right).c_str());
        SendDlgItemMessageW(h, IDC_PS_NUMBERS, CB_SETCURSEL, p.pageNumbers, 0);
        PsSyncPaper(h);
        PsSyncPreset(h);
        g_psInit = false;
        InitAutoCancel(h);
        return TRUE;
    }
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (g_psInit) break;
        if (id == IDC_PS_PAPER && code == CBN_SELCHANGE) {
            int i = (int)SendDlgItemMessageW(h, IDC_PS_PAPER, CB_GETCURSEL, 0, 0);
            if (i >= 0 && i < kPaperCount - 1) {
                bool land = SendDlgItemMessageW(h, IDC_PS_ORIENT, CB_GETCURSEL, 0, 0) == 1;
                g_psInit = true;
                SetDlgItemTextW(h, IDC_PS_WIDTH, Cm(land ? kPapers[i].h : kPapers[i].w).c_str());
                SetDlgItemTextW(h, IDC_PS_HEIGHT, Cm(land ? kPapers[i].w : kPapers[i].h).c_str());
                g_psInit = false;
            }
            return TRUE;
        }
        if (id == IDC_PS_ORIENT && code == CBN_SELCHANGE) {
            bool land = SendDlgItemMessageW(h, IDC_PS_ORIENT, CB_GETCURSEL, 0, 0) == 1;
            std::wstring a = GetText(h, IDC_PS_WIDTH), b = GetText(h, IDC_PS_HEIGHT);
            bool ok;
            bool wide = Twips(a, ok) > Twips(b, ok);
            if (wide != land) {
                g_psInit = true;
                SetDlgItemTextW(h, IDC_PS_WIDTH, b.c_str());
                SetDlgItemTextW(h, IDC_PS_HEIGHT, a.c_str());
                g_psInit = false;
            }
            return TRUE;
        }
        if ((id == IDC_PS_WIDTH || id == IDC_PS_HEIGHT) && code == EN_CHANGE) {
            g_psInit = true;
            PsSyncPaper(h);
            g_psInit = false;
            return TRUE;
        }
        if ((id == IDC_PS_TOP || id == IDC_PS_BOTTOM || id == IDC_PS_LEFT || id == IDC_PS_RIGHT) && code == EN_CHANGE) {
            g_psInit = true;
            PsSyncPreset(h);
            g_psInit = false;
            return TRUE;
        }
        if (id == IDC_PS_PRESET && code == CBN_SELCHANGE) {
            int i = (int)SendDlgItemMessageW(h, IDC_PS_PRESET, CB_GETCURSEL, 0, 0);
            static const int vals[5][4] = {{0, 0, 0, 0}, {1440, 1440, 1440, 1440}, {720, 720, 720, 720},
                                           {1440, 1440, 1080, 1080}, {1440, 1440, 2880, 2880}};
            if (i >= 1 && i <= 4) {
                g_psInit = true;
                SetDlgItemTextW(h, IDC_PS_TOP, Cm(vals[i][0]).c_str());
                SetDlgItemTextW(h, IDC_PS_BOTTOM, Cm(vals[i][1]).c_str());
                SetDlgItemTextW(h, IDC_PS_LEFT, Cm(vals[i][2]).c_str());
                SetDlgItemTextW(h, IDC_PS_RIGHT, Cm(vals[i][3]).c_str());
                g_psInit = false;
            }
            return TRUE;
        }
        if (id == IDOK) {
            bool ok1, ok2, ok3, ok4, ok5, ok6;
            PageSetup p = g_doc.page;
            p.width = Twips(GetText(h, IDC_PS_WIDTH), ok1);
            p.height = Twips(GetText(h, IDC_PS_HEIGHT), ok2);
            p.top = Twips(GetText(h, IDC_PS_TOP), ok3);
            p.bottom = Twips(GetText(h, IDC_PS_BOTTOM), ok4);
            p.left = Twips(GetText(h, IDC_PS_LEFT), ok5);
            p.right = Twips(GetText(h, IDC_PS_RIGHT), ok6);
            if (!(ok1 && ok2 && ok3 && ok4 && ok5 && ok6) || p.width < 1440 || p.height < 1440 ||
                p.left + p.right > p.width - 720 || p.top + p.bottom > p.height - 720) {
                MessageBoxW(h, L"Check the sizes: use centimetres, and leave room for text inside the margins.",
                            L"Page Setup", MB_ICONWARNING);
                return TRUE;
            }
            p.pageNumbers = (int)SendDlgItemMessageW(h, IDC_PS_NUMBERS, CB_GETCURSEL, 0, 0);
            p.changed = true;
            g_doc.page = p;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    }
    return FALSE;
}

static INT_PTR CALLBACK NoteOptsProc(HWND h, UINT m, WPARAM w, LPARAM) {
    switch (m) {
    case WM_INITDIALOG:
        for (const wchar_t* s : {L"1, 2, 3", L"i, ii, iii", L"I, II, III", L"a, b, c", L"A, B, C", L"*, **, ***"})
            SendDlgItemMessageW(h, IDC_NO_FORMAT, CB_ADDSTRING, 0, (LPARAM)s);
        SendDlgItemMessageW(h, IDC_NO_RESTART, CB_ADDSTRING, 0, (LPARAM)L"Continuous");
        SendDlgItemMessageW(h, IDC_NO_RESTART, CB_ADDSTRING, 0, (LPARAM)L"Restart each page");
        SendDlgItemMessageW(h, IDC_NO_FORMAT, CB_SETCURSEL, g_doc.fnSet.format, 0);
        SendDlgItemMessageW(h, IDC_NO_RESTART, CB_SETCURSEL, g_doc.fnSet.restart, 0);
        InitAutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            g_doc.fnSet.format = (int)SendDlgItemMessageW(h, IDC_NO_FORMAT, CB_GETCURSEL, 0, 0);
            g_doc.fnSet.restart = (int)SendDlgItemMessageW(h, IDC_NO_RESTART, CB_GETCURSEL, 0, 0);
            g_doc.fnSet.changed = true;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

static INT_PTR CALLBACK PrefsProc(HWND h, UINT m, WPARAM w, LPARAM) {
    switch (m) {
    case WM_INITDIALOG:
        CheckDlgButton(h, IDC_PREF_ARROW, g_set.arrowTurn ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(h, IDC_PREF_ANNOUNCE, g_set.announce ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(h, IDC_PREF_RESUME, g_set.resume ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(h, IDC_PREF_FORMAT, g_set.sayFormat ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(h, IDC_PREF_OWN, g_set.ownEditor ? BST_UNCHECKED : BST_CHECKED);
        SetDlgItemTextW(h, IDC_PREF_FONT, g_set.font.c_str());
        SetDlgItemInt(h, IDC_PREF_SIZE, g_set.size, FALSE);
        InitAutoCancel(h);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            int size = (int)GetDlgItemInt(h, IDC_PREF_SIZE, nullptr, FALSE);
            std::wstring font = GetText(h, IDC_PREF_FONT);
            if (size < 8 || size > 48 || font.empty()) {
                MessageBoxW(h, L"Use a font name and a size from 8 to 48.", L"Preferences", MB_ICONWARNING);
                return TRUE;
            }
            g_set.arrowTurn = IsDlgButtonChecked(h, IDC_PREF_ARROW) == BST_CHECKED;
            g_set.announce = IsDlgButtonChecked(h, IDC_PREF_ANNOUNCE) == BST_CHECKED;
            g_set.resume = IsDlgButtonChecked(h, IDC_PREF_RESUME) == BST_CHECKED;
            g_set.sayFormat = IsDlgButtonChecked(h, IDC_PREF_FORMAT) == BST_CHECKED;
            g_set.ownEditor = IsDlgButtonChecked(h, IDC_PREF_OWN) != BST_CHECKED;
            g_set.font = font;
            g_set.size = size;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

// ---------------------------------------------------------------- finding positions in the document
struct Target { int block; const Run* run; };  // run == nullptr: the block itself

// Go to a block (or a run in it); returns false if the document has no such place.
static void GoTo(const Target& t, const std::wstring& what) {
    int pg = g_doc.PageOfBlock(t.block);
    bool other = pg != g_page;
    if (other) ShowPage(pg, 0, 0);
    PageLayout L = Layout(g_page);
    LONG c = L.blockStart[t.block - g_doc.PageBegin(g_page)];
    if (t.run) {
        for (auto& rp : L.runs) if (rp.run == t.run) { c = rp.start; break; }
    }
    SetCaret(c);
    UpdateStatus();
    Speak((other ? PageWord(g_page) + L". " : std::wstring()) + what);
}

template <class F>
static void ForParas(const Block& b, F f) {
    if (!b.isTable) { f(b.p); return; }
    for (auto& row : b.t.rows) for (auto& cell : row) for (auto& p : cell) f(p);
}

static std::wstring Shorten(std::wstring s, size_t n) {
    for (auto& c : s) if (c < 32) c = L' ';
    if (s.size() > n) s = s.substr(0, n) + L"...";
    return s;
}

static std::wstring HeadingText(const Block& b) {
    return L"Heading level " + std::to_wstring(b.p.heading) + L": " + Shorten(b.p.Text(), 300);
}

static std::wstring TableText(const Block& b) {
    std::wstring first;
    if (!b.t.rows.empty() && !b.t.rows[0].empty() && !b.t.rows[0][0].empty()) first = b.t.rows[0][0][0].Text();
    return L"Table, " + std::to_wstring(b.t.rows.size()) + L" rows, " + std::to_wstring(b.t.Columns()) +
           L" columns. " + Shorten(first, 200);
}

static std::wstring NoteSpeech(int ref) {
    const Note& n = g_doc.notes[ref];
    int num = ref < (int)g_nums.note.size() ? g_nums.note[ref] : 0;
    return std::wstring(n.endnote ? L"Endnote " : L"Footnote ") + NoteLabel(g_doc, num, n.endnote) + L": " +
           (n.Text().empty() ? std::wstring(L"empty") : n.Text());
}

static std::wstring ObjSpeech(int ref) {
    int num = ref < (int)g_nums.obj.size() ? g_nums.obj[ref] : 0;
    return ObjDescription(g_doc, ref, num);
}

static void NextBlock(bool back, std::function<bool(const Block&)> pred, std::function<std::wstring(const Block&)> say,
                      const wchar_t* none) {
    CommitPage();
    PageLayout L = Layout(g_page);
    int cur = BlockAt(L, Caret());
    int n = (int)g_doc.blocks.size();
    for (int i = back ? cur - 1 : cur + 1; i >= 0 && i < n; i += back ? -1 : 1) {
        if (pred(g_doc.blocks[i])) { GoTo({i, nullptr}, say(g_doc.blocks[i])); return; }
    }
    Speak(none);
}

static void NextRun(bool back, std::function<bool(const Run&)> pred, std::function<std::wstring(const Run&)> say,
                    const wchar_t* none) {
    CommitPage();
    PageLayout L = Layout(g_page);
    LONG c = Caret();
    // current page first
    const RunPos* best = nullptr;
    for (auto& rp : L.runs) {
        if (!pred(*rp.run)) continue;
        if (!back && rp.start > c) { best = &rp; break; }
        if (back && rp.start < c && rp.start + rp.len <= c) best = &rp;
        if (back && rp.start < c && rp.start + rp.len > c) { /* inside: the one before */ }
    }
    if (back && best) {
        // skip the marker the caret is on
    }
    if (best) {
        SetCaret(best->start);
        UpdateStatus();
        Speak(say(*best->run));
        return;
    }
    int n = g_doc.PageCount();
    for (int pg = back ? g_page - 1 : g_page + 1; pg >= 0 && pg < n; pg += back ? -1 : 1) {
        const Run* found = nullptr;
        int fb = -1;
        for (int b = g_doc.PageBegin(pg); b < g_doc.PageEnd(pg); ++b) {
            ForParas(g_doc.blocks[b], [&](const Para& p) {
                for (auto& r : p.runs) {
                    if (!pred(r)) continue;
                    if (!back && found) return;
                    found = &r;
                    fb = b;
                }
            });
            if (!back && found) break;
        }
        if (found) { GoTo({fb, found}, say(*found)); return; }
    }
    Speak(none);
}

// note or object marker at (or just before) the caret
static const RunPos* MarkerAtCaret(PageLayout& L) {
    LONG c = Caret();
    for (auto& rp : L.runs) if (c >= rp.start && c < rp.start + rp.len) return &rp;
    for (auto& rp : L.runs) if (c == rp.start + rp.len) return &rp;
    return nullptr;
}

static int BlockOfRef(RunKind kind, int ref) {
    for (size_t i = 0; i < g_doc.blocks.size(); ++i) {
        bool hit = false;
        ForParas(g_doc.blocks[i], [&](const Para& p) {
            for (auto& r : p.runs) if (r.kind == kind && r.ref == ref) hit = true;
        });
        if (hit) return (int)i;
    }
    return -1;
}

// ---------------------------------------------------------------- inserting markers
static std::string RtfEsc(const std::wstring& s) {
    std::string o;
    for (wchar_t c : s) {
        if (c == L'\\' || c == L'{' || c == L'}') { o += '\\'; o += (char)c; }
        else if (c < 128) o += (char)c;
        else o += "\\u" + std::to_string((int)(short)c) + "?";
    }
    return o;
}

static std::string SnippetHead() {
    return "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fnil " + RtfEsc(g_opt.font) + ";}}\\f0\\fs" + std::to_string(g_opt.halfPts) + " ";
}

// Insert a protected marker at the caret, then re-show the page so numbers are right.
static void InsertMarker(const std::wstring& text, RunKind kind, int ref, bool super, bool ownParagraph) {
    LONG c = Caret();
    std::wstring raw = RawText(g_edit);
    std::string pre, post;
    if (ownParagraph) {
        if (c > 0 && raw[c - 1] != L'\r') pre = "\\par ";
        if (c < (LONG)raw.size() && raw[c] != L'\r') post = "\\par ";
    }
    g_map.markers.push_back({text, kind, ref});
    std::string rtf = SnippetHead() + pre + "{" + (super ? "\\super" : "") + "\\protect " + RtfEsc(text) + "}" + post + "}";
    CHARRANGE cr{c, c};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    g_allowProtected = true;
    StreamInRtf(g_edit, rtf, true);
    g_allowProtected = false;
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    LONG markerStart = c + (pre.empty() ? 0 : 1);
    CommitPage();
    ShowPage(g_page, markerStart, 0);
    PageLayout L = Layout(g_page);
    for (auto& rp : L.runs)
        if (rp.run->kind == kind && rp.run->ref == ref) { SetCaret(rp.start + rp.len); break; }
}

static void InsertNote(bool endnote) {
    std::wstring text;
    if (!NoteDialog(endnote ? L"Insert Endnote" : L"Insert Footnote", endnote ? L"Endnote &text:" : L"Footnote &text:", text))
        return;
    Note n;
    n.endnote = endnote;
    n.id = 0;
    n.paras = ParasFromText(text);
    n.dirty = true;
    g_doc.notes.push_back(n);
    int ref = (int)g_doc.notes.size() - 1;
    InsertMarker(L"[new note]", RK_NOTE, ref, true, false);
    Speak(std::wstring(endnote ? L"Endnote " : L"Footnote ") +
          NoteLabel(g_doc, ref < (int)g_nums.note.size() ? g_nums.note[ref] : 0, endnote) + L" inserted.");
}

// data for a new chart: the table at the caret if there is one
static Chart ChartFromTableAtCaret() {
    Chart c;
    CommitPage();
    PageLayout L = Layout(g_page);
    int bi = BlockAt(L, Caret());
    const Block& b = g_doc.blocks[bi];
    if (b.isTable && b.t.rows.size() >= 2 && b.t.Columns() >= 2) {
        auto cell = [&](size_t r, size_t k) {
            if (r < b.t.rows.size() && k < b.t.rows[r].size()) {
                std::wstring s;
                for (auto& p : b.t.rows[r][k]) s += p.Text();
                return s;
            }
            return std::wstring();
        };
        size_t cols = b.t.Columns();
        for (size_t k = 1; k < cols; ++k) c.series.push_back({cell(0, k).empty() ? L"Series " + std::to_wstring(k) : cell(0, k), {}});
        for (size_t r = 1; r < b.t.rows.size(); ++r) {
            c.cats.push_back(cell(r, 0));
            for (size_t k = 1; k < cols; ++k) c.series[k - 1].vals.push_back(wcstod(cell(r, k).c_str(), nullptr));
        }
        return c;
    }
    c.series.push_back({L"Sales", {5, 8, 3}});
    c.cats = {L"January", L"February", L"March"};
    return c;
}

static void InsertChart() {
    Chart c = ChartFromTableAtCaret();
    if (!ChartDialog(L"Insert Chart", c)) return;
    Obj o;
    o.kind = OK_CHART;
    o.chart = c;
    o.isNew = true;
    o.dirty = true;
    g_doc.objs.push_back(o);
    int ref = (int)g_doc.objs.size() - 1;
    InsertMarker(L"[new chart]", RK_OBJECT, ref, false, true);
    Speak(L"Chart inserted. " + ChartShortDescription(c));
}

bool AskPicture(HWND owner, std::string& data, std::string& ext, int& w, int& h) {
    std::wstring p;
    if (!TestInput(p)) {
        if (g_autoTest) return false;
        static wchar_t buf[MAX_PATH * 4];
        buf[0] = 0;
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = owner;
        o.lpstrFile = buf;
        o.nMaxFile = MAX_PATH * 4;
        o.lpstrFilter = L"Pictures (*.png;*.jpg;*.gif;*.bmp;*.tif)\0*.png;*.jpg;*.jpeg;*.gif;*.bmp;*.tif;*.tiff\0All Files (*.*)\0*.*\0";
        o.lpstrTitle = L"Insert Picture";
        o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
        if (!FileDialog(&o, false)) return false;
        p = buf;
    }
    if (!ReadWhole(p, data)) { Msg(L"The file could not be read.", MB_ICONERROR, owner); return false; }
    if (!pp::PictureSize(data, ext, w, h) || w < 1 || h < 1) { Msg(L"This kind of picture cannot be put in. PNG, JPEG, GIF, BMP and TIFF can.", MB_ICONERROR, owner); return false; }
    return true;
}

static void InsertPicture() {
    Obj o;
    int w = 0, h = 0;
    if (!AskPicture(g_main, o.data, o.ext, w, h)) return;
    if (!Prompt(L"Picture Description", L"&Description for people who cannot see the picture:", o.alt)) return;
    o.kind = OK_PICTURE;
    o.isNew = o.dirty = true;
    // 96 dots to the inch, and not larger than the text of the page
    double cx = w * 9525.0, cy = h * 9525.0, room = std::max(1440, g_doc.page.width - g_doc.page.left - g_doc.page.right) * 635.0,
           high = std::max(1440, g_doc.page.height - g_doc.page.top - g_doc.page.bottom) * 635.0 * 0.9, k = std::min(1.0, std::min(room / cx, high / cy));
    o.cx = (long long)(cx * k);
    o.cy = (long long)(cy * k);
    g_doc.objs.push_back(o);
    InsertMarker(L"[new picture]", RK_OBJECT, (int)g_doc.objs.size() - 1, false, true);
    Speak(L"Picture inserted" + (o.alt.empty() ? L", without a description. Shift+F8 adds one." : L": " + o.alt));
}

static void EditObject(int ref);
static void InsertComment() {
    CommitPage();
    PageLayout L = Layout(g_page);
    if (const RunPos* rp = MarkerAtCaret(L); rp && rp->run->kind == RK_OBJECT && g_doc.objs[rp->run->ref].kind == OK_COMMENT) { EditObject(rp->run->ref); return; }
    Obj o;
    if (!NoteDialog(L"Insert Comment", L"Comment &text:", o.text) || o.text.empty()) return;
    o.alt = CommentName(g_main);
    if (o.alt.empty()) return;
    o.kind = OK_COMMENT;
    o.when = DateToday();
    o.isNew = o.dirty = true;
    // it stands after the selected words, or after the word at the cursor
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    std::wstring raw = RawText(g_edit);
    LONG at = cr.cpMax;
    if (cr.cpMin == cr.cpMax) while (at < (LONG)raw.size() && raw[at] > L' ' && raw[at] != 0x0007 && raw[at] < 0xFFF0 && raw[at] != L'[') ++at;
    else while (at > cr.cpMin && raw[at - 1] <= L' ') --at;
    cr = {at, at};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    g_doc.objs.push_back(o);
    InsertMarker(L"[new comment]", RK_OBJECT, (int)g_doc.objs.size() - 1, false, false);
    Speak(L"Comment inserted.");
}

static bool InTable();
static void InsertTable() {
    if (InTable()) { Speak(L"The cursor is in a table. Go to the text after it, then insert the new table."); return; }
    std::wstring s = L"3x3";
    if (!Prompt(L"Insert Table", L"Rows and columns, for example 3x4:", s)) return;
    wchar_t* e = nullptr;
    long rows = wcstol(s.c_str(), &e, 10);
    while (*e && !iswdigit(*e)) ++e;
    long cols = wcstol(e, nullptr, 10);
    if (rows < 1 || cols < 1 || rows > 500 || cols > 30) {
        Msg(L"Type rows and columns, for example 3x4 (up to 500 rows and 30 columns).", MB_ICONWARNING);
        return;
    }
    LONG c = Caret();
    std::wstring raw = RawText(g_edit);
    std::string rtf = SnippetHead();
    bool apart = c > 0 && raw[c - 1] != L'\r';
    if (apart) rtf += "\\par ";
    int cw = 9000 / cols;
    for (long r = 0; r < rows; ++r) {
        rtf += "\\trowd\\trgaph108\\trleft0";
        for (long k = 1; k <= cols; ++k)
            rtf += "\\clbrdrt\\brdrs\\clbrdrl\\brdrs\\clbrdrb\\brdrs\\clbrdrr\\brdrs\\cellx" + std::to_string(k * cw);
        for (long k = 0; k < cols; ++k) rtf += "\\pard\\intbl\\cell ";
        rtf += "\\row ";
    }
    rtf += "\\pard\\par}";
    StreamInRtf(g_edit, rtf, true);
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    std::wstring now = RawText(g_edit);
    size_t cell = now.find((wchar_t)0xFFF9, (size_t)c);  // into the first cell
    if (cell != std::wstring::npos && cell <= (size_t)c + (apart ? 1 : 0)) SetCaret((LONG)cell + 2);
    SyncTableState();
    SpeakAfterDialog(L"Table with " + std::to_wstring(rows) + (rows == 1 ? L" row and " : L" rows and ") + std::to_wstring(cols) + (cols == 1 ? L" column" : L" columns") + L" inserted. Row 1, column 1. Tab moves to the next cell.");
}

static void InsertLink() {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    std::wstring text;
    if (cr.cpMax > cr.cpMin) text = RawText(g_edit).substr(cr.cpMin, cr.cpMax - cr.cpMin);
    std::wstring url = L"https://";
    if (!Prompt(L"Insert Hyperlink", L"Text to show:", text) || text.empty()) return;
    if (!Prompt(L"Insert Hyperlink", L"Web address:", url)) return;
    while (!url.empty() && iswspace(url.back())) url.pop_back();
    while (!url.empty() && iswspace(url[0])) url.erase(0, 1);
    if (url.empty() || url == L"https://" || url == L"http://") { SpeakAfterDialog(L"No address, so no link."); return; }
    if (url[0] != L'#' && url.find(L':') == std::wstring::npos) url = (url.find(L'@') != std::wstring::npos ? L"mailto:" : L"https://") + url;
    g_map.links.push_back({text, url, 0, kAutoColor});
    char col[64];
    snprintf(col, sizeof col, "{\\colortbl;\\red%u\\green%u\\blue%u;}", (kLinkColor >> 16) & 0xFF, (kLinkColor >> 8) & 0xFF, kLinkColor & 0xFF);
    std::string rtf = "{\\rtf1\\ansi\\deff0{\\fonttbl{\\f0\\fnil " + RtfEsc(g_opt.font) + ";}}" + col + "{\\f0\\fs" +
                      std::to_string(g_opt.halfPts) + "\\ul\\cf1 " + RtfEsc(text) + "}}";
    StreamInRtf(g_edit, rtf, true);
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    Speak(L"Link inserted.");
}

static void InsertPageBreak() {
    CommitPage();
    KeepForUndo(Caret(), L"Undone. The page break is gone.");
    PartOfStep part;
    InsertMarker(L"[page break]", RK_TEXT, -2, false, false);
    // the marker came back as a text run with ref -2? It is read as a plain token: find it in the model
    Document& d = g_doc;
    int b0 = d.PageBegin(g_page), b1 = d.PageEnd(g_page);
    for (int i = b0; i < b1; ++i) {
        Block& b = d.blocks[i];
        if (b.isTable) continue;
        for (size_t k = 0; k < b.p.runs.size(); ++k) {
            Run& r = b.p.runs[k];
            if (r.kind != RK_TEXT || r.ref != -2) continue;
            // split the paragraph here
            Para first = b.p, second = b.p;
            first.runs.assign(b.p.runs.begin(), b.p.runs.begin() + k);
            second.runs.assign(b.p.runs.begin() + k + 1, b.p.runs.end());
            first.sectPr.clear();
            first.brAfter = false;
            second.brBefore = true;
            second.cont = false;
            int newStart;
            if (!first.HasContent() && k == 0) {
                b.p = second;
                b.dirty = true;
                newStart = i;
            } else {
                b.p = first;
                b.dirty = true;
                Block nb;
                nb.p = second;
                nb.dirty = true;
                d.blocks.insert(d.blocks.begin() + i + 1, nb);
                for (int p = g_page + 1; p < d.PageCount(); ++p) d.pageStart[p] += 1;
                newStart = i + 1;
            }
            d.modified = true;
            if (newStart > b0) {
                d.pageStart.insert(d.pageStart.begin() + g_page + 1, newStart);
                int printed = d.wordPage[g_page] + 1;
                d.wordPage.insert(d.wordPage.begin() + g_page + 1, printed);
                for (size_t p = g_page + 2; p < d.wordPage.size(); ++p) d.wordPage[p] = std::max(d.wordPage[p], d.wordPage[p - 1] + 1);
                SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
                ShowPage(g_page + 1, 0, 0);
            } else {
                SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
                ShowPage(g_page, 0, 0);
            }
            Speak(L"Page break. " + PageWord(g_page));
            return;
        }
    }
}

// ---------------------------------------------------------------- reading and editing notes and objects
static std::wstring LinkAtCaret(PageLayout& L) {
    LONG c = Caret();
    int bi = BlockAt(L, c);
    const Block& b = g_doc.blocks[bi];
    if (b.isTable) return L"";
    LONG pos = L.blockStart[bi - g_doc.PageBegin(g_page)];
    std::wstring before;  // at the end of a link its address still counts, but the next link comes first
    for (auto& r : b.p.runs) {
        LONG len = r.kind == RK_TEXT ? (LONG)r.text.size() : (LONG)MarkerText(g_doc, r, g_nums).size();
        if (!r.link.empty()) { if (c >= pos && c < pos + len) return r.link; if (c == pos + len) before = r.link; }
        pos += len;
    }
    return before;
}

static void OpenLink(bool copy) {
    CommitPage();
    PageLayout L = Layout(g_page);
    std::wstring url = LinkAtCaret(L);
    if (url.empty()) { Speak(L"No link at the cursor. F7 lists the links of the document."); return; }
    if (copy) { Speak(PutOnClipboard(g_main, url) ? L"Copied: " + url : L"The clipboard is in use by another program."); return; }
    if (url[0] == L'#') {  // a place in this document
        int b = toc::BlockOfMark(g_doc, url.substr(1));
        if (b < 0) { Speak(L"The place that this link leads to is no longer in the document."); return; }
        GoTo(Target{b, nullptr}, g_doc.blocks[b].isTable ? TableText(g_doc.blocks[b]) : Shorten(g_doc.blocks[b].p.Text(), 300));
        return;
    }
    std::wstring no = OpenAddress(g_main, url);
    if (!no.empty()) Speak(no);
}

static void ReadMarker() {
    CommitPage();
    PageLayout L = Layout(g_page);
    const RunPos* rp = MarkerAtCaret(L);
    if (!rp) {
        std::wstring link = LinkAtCaret(L);
        Speak(link.empty() ? L"No footnote, chart, picture or comment at the cursor." : L"Link: " + link);
        return;
    }
    if (rp->run->kind == RK_NOTE) Speak(NoteSpeech(rp->run->ref));
    else Speak(ObjSpeech(rp->run->ref));
}

static void EditNote(int ref) {
    Note& n = g_doc.notes[ref];
    int num = ref < (int)g_nums.note.size() ? g_nums.note[ref] : 0;
    std::wstring label = std::wstring(n.endnote ? L"Endnote " : L"Footnote ") + NoteLabel(g_doc, num, n.endnote);
    std::wstring text = n.Text();
    if (!NoteDialog(L"Edit " + label, label + L" &text:", text)) return;
    KeepForUndo(Caret(), L"Undone. " + label + L" as before.", false, true);
    n.paras = ParasFromText(text);
    n.dirty = true;
    g_doc.modified = true;
    ShowPage(g_page, Caret(), 0);
    UpdateTitle();
    Speak(label + L" changed.");
}

static void EditObject(int ref) {
    Obj& o = g_doc.objs[ref];
    auto keep = [&] { KeepForUndo(Caret(), L"Undone. " + ObjKindName(o.kind) + L" as before.", false, true); };
    if (o.kind == OK_CHART) {
        Chart c = o.chart;
        if (c.series.empty()) { c.series.push_back({L"Series 1", {}}); }
        if (!ChartDialog(L"Edit Chart", c)) return;
        keep();
        o.chart = c;
        o.dirty = true;
    } else if (o.kind == OK_COMMENT) {
        std::wstring t = o.text;
        if (!NoteDialog(L"Edit Comment", L"Comment &text:", t) || t == o.text) return;
        keep();
        o.text = t;
        o.dirty = true;
    } else if (o.kind == OK_PICTURE || o.kind == OK_OTHER) {
        std::wstring alt = o.alt;
        if (!Prompt(L"Picture Description", L"Description (alt text) for screen readers:", alt)) return;
        keep();
        o.alt = alt;
        o.dirty = true;
    } else {
        ShowText(ObjKindName(o.kind), o.text.empty() ? L"(empty)" : o.text);
        return;
    }
    int bi = BlockOfRef(RK_OBJECT, ref);
    if (bi >= 0) g_doc.blocks[bi].dirty = true;
    g_doc.modified = true;
    LONG c = Caret();
    ShowPage(g_page, c, 0);
    Speak(ObjKindName(o.kind) + L" changed.");
}

static void EditMarker() {
    CommitPage();
    PageLayout L = Layout(g_page);
    const RunPos* rp = MarkerAtCaret(L);
    if (!rp) { Speak(L"No footnote, chart, picture or comment at the cursor."); return; }
    if (rp->run->kind == RK_NOTE) EditNote(rp->run->ref);
    else EditObject(rp->run->ref);
}

static void RemoveMarkerText(LONG a, LONG b);
static void DeleteMarker() {
    CommitPage();
    PageLayout L = Layout(g_page);
    const RunPos* rp = MarkerAtCaret(L);
    if (!rp) { Speak(L"No footnote, chart, picture or comment at the cursor."); return; }
    RemoveMarkerText(rp->start, rp->start + rp->len);
}

static void ShowChartData() {
    CommitPage();
    PageLayout L = Layout(g_page);
    const RunPos* rp = MarkerAtCaret(L);
    if (!rp || rp->run->kind != RK_OBJECT || g_doc.objs[rp->run->ref].kind != OK_CHART) {
        Speak(L"Put the cursor on a chart first. Alt+Shift+C goes to the next chart.");
        return;
    }
    const Chart& c = g_doc.objs[rp->run->ref].chart;
    std::wstring body = ChartShortDescription(c) + L"\r\n\r\n";
    std::wstring t = ChartToText(c);
    for (auto& ch : t) if (ch == L',') ch = L'\t';
    body += t + L"\r\n\r\n" + ChartSummary(c);
    ShowText(L"Chart Data", body);
}

static void RemoveRef(RunKind kind, int ref) {
    CommitPage();
    KeepForUndo(Caret(), L"Undone. It is back.");
    for (auto& b : g_doc.blocks) {
        bool hit = false;
        auto strip = [&](Para& p) {
            auto it = std::remove_if(p.runs.begin(), p.runs.end(), [&](const Run& r) { return r.kind == kind && r.ref == ref; });
            if (it != p.runs.end()) { p.runs.erase(it, p.runs.end()); hit = true; }
        };
        if (b.isTable) { for (auto& row : b.t.rows) for (auto& cell : row) for (auto& p : cell) strip(p); }
        else strip(b.p);
        if (hit) b.dirty = true;
    }
    g_doc.modified = true;
}

static void ConvertNotes(bool toEndnotes) {
    CommitPage();
    KeepForUndo(Caret(), L"Undone. The notes are as before.", false, true);
    int count = 0;
    std::vector<bool> changed(g_doc.notes.size(), false);
    for (size_t i = 0; i < g_doc.notes.size(); ++i) {
        Note& n = g_doc.notes[i];
        if (n.endnote == toEndnotes) continue;
        n.endnote = toEndnotes;
        n.id = 0;
        n.dirty = true;
        changed[i] = true;
        ++count;
    }
    if (!count) { g_docUndo.pop_back(); Speak(toEndnotes ? L"There are no footnotes." : L"There are no endnotes."); return; }
    for (auto& b : g_doc.blocks)
        ForParas(b, [&](const Para& p) {
            for (auto& r : p.runs) if (r.kind == RK_NOTE && r.ref >= 0 && changed[r.ref]) b.dirty = true;
        });
    g_doc.modified = true;
    ShowPage(g_page, Caret(), 0);
    Speak(std::to_wstring(count) + (toEndnotes ? L" footnotes converted to endnotes." : L" endnotes converted to footnotes."));
}

// ---------------------------------------------------------------- lists (notes, elements)
enum ListKind { LK_HEADINGS, LK_NOTES, LK_CHARTS, LK_TABLES, LK_PICTURES, LK_OTHER, LK_COMMENTS, LK_COUNT };
static const wchar_t* kListKinds[LK_COUNT] = {L"Headings", L"Footnotes and endnotes", L"Charts", L"Tables",
                                              L"Pictures", L"Equations and text boxes", L"Comments"};

struct ListEntry { std::wstring text; Target target; RunKind kind; int ref; };
struct ListState { bool notesMode; int kind; std::vector<ListEntry> items; Target chosen{-1, nullptr}; };

static std::vector<ListEntry> BuildList(int kind) {
    std::vector<ListEntry> out;
    Numbers& n = g_nums;
    for (int pg = 0; pg < g_doc.PageCount(); ++pg) {
        std::wstring where = L" (page " + std::to_wstring(g_doc.wordPage[pg]) + L")";
        for (int bi = g_doc.PageBegin(pg); bi < g_doc.PageEnd(pg); ++bi) {
            const Block& b = g_doc.blocks[bi];
            if (kind == LK_HEADINGS && !b.isTable && b.p.heading) {
                out.push_back({std::wstring((b.p.heading - 1) * 2, L' ') + L"Level " + std::to_wstring(b.p.heading) + L": " +
                                   Shorten(b.p.Text(), 120) + where, {bi, nullptr}, RK_TEXT, -1});
            } else if (kind == LK_TABLES && b.isTable) {
                out.push_back({TableText(b) + where, {bi, nullptr}, RK_TEXT, -1});
            } else if (kind != LK_HEADINGS && kind != LK_TABLES) {
                ForParas(b, [&](const Para& p) {
                    for (auto& r : p.runs) {
                        if (kind == LK_NOTES && r.kind == RK_NOTE && r.ref >= 0) {
                            const Note& no = g_doc.notes[r.ref];
                            out.push_back({std::wstring(no.endnote ? L"Endnote " : L"Footnote ") +
                                               NoteLabel(g_doc, n.note[r.ref], no.endnote) + L": " + Shorten(no.Text(), 150) + where,
                                           {bi, &r}, RK_NOTE, r.ref});
                        } else if (r.kind == RK_OBJECT && r.ref >= 0) {
                            ObjKind ok = g_doc.objs[r.ref].kind;
                            bool want = (kind == LK_CHARTS && ok == OK_CHART) || (kind == LK_PICTURES && ok == OK_PICTURE) || (kind == LK_COMMENTS && ok == OK_COMMENT) ||
                                        (kind == LK_OTHER && (ok == OK_EQUATION || ok == OK_TEXTBOX || ok == OK_OTHER));
                            if (want) out.push_back({Shorten(ObjSpeech(r.ref), 150) + where, {bi, &r}, RK_OBJECT, r.ref});
                        }
                    }
                });
            }
        }
    }
    return out;
}

static void FillList(HWND h, ListState* s) {
    s->items = BuildList(s->kind);
    HWND lb = GetDlgItem(h, IDC_LIST_ITEMS);
    SendMessageW(lb, WM_SETREDRAW, FALSE, 0);
    SendMessageW(lb, LB_RESETCONTENT, 0, 0);
    for (auto& e : s->items) SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)e.text.c_str());
    if (s->items.empty()) SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)L"(none)");
    SendMessageW(lb, LB_SETCURSEL, 0, 0);
    SendMessageW(lb, WM_SETREDRAW, TRUE, 0);
    std::wstring label = L"&Items: " + std::to_wstring(s->items.size());
    SetDlgItemTextW(h, IDC_LIST_LABEL, label.c_str());
    bool notes = s->kind == LK_NOTES;
    EnableWindow(GetDlgItem(h, IDC_LIST_EDIT), notes || s->kind == LK_CHARTS || s->kind == LK_PICTURES || s->kind == LK_COMMENTS);
    EnableWindow(GetDlgItem(h, IDC_LIST_DELETE), notes || s->kind == LK_CHARTS || s->kind == LK_PICTURES || s->kind == LK_COMMENTS);
}

static INT_PTR CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto* s = (ListState*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        s = (ListState*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, s->notesMode ? L"List of Notes" : L"Elements List");
        for (int i = 0; i < LK_COUNT; ++i) SendDlgItemMessageW(h, IDC_LIST_KIND, CB_ADDSTRING, 0, (LPARAM)kListKinds[i]);
        SendDlgItemMessageW(h, IDC_LIST_KIND, CB_SETCURSEL, s->kind, 0);
        if (s->notesMode) {
            ShowWindow(GetDlgItem(h, IDC_LIST_KIND), SW_HIDE);
            ShowWindow(GetDlgItem(h, IDC_LIST_KINDLBL), SW_HIDE);
        }
        FillList(h, s);
        SetFocus(GetDlgItem(h, IDC_LIST_ITEMS));
        InitAutoCancel(h);
        return FALSE;
    case WM_COMMAND: {
        int id = LOWORD(w);
        int sel = (int)SendDlgItemMessageW(h, IDC_LIST_ITEMS, LB_GETCURSEL, 0, 0);
        bool valid = sel >= 0 && sel < (int)s->items.size();
        if (id == IDC_LIST_KIND && HIWORD(w) == CBN_SELCHANGE) {
            s->kind = (int)SendDlgItemMessageW(h, IDC_LIST_KIND, CB_GETCURSEL, 0, 0);
            FillList(h, s);
            return TRUE;
        }
        if ((id == IDOK || (id == IDC_LIST_ITEMS && HIWORD(w) == LBN_DBLCLK)) && valid) {
            s->chosen = s->items[sel].target;
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (id == IDC_LIST_EDIT && valid) {
            auto& e = s->items[sel];
            if (e.kind == RK_NOTE) EditNote(e.ref);
            else if (e.kind == RK_OBJECT) EditObject(e.ref);
            g_nums = ComputeNumbers(g_doc);
            FillList(h, s);
            SendDlgItemMessageW(h, IDC_LIST_ITEMS, LB_SETCURSEL, std::min(sel, (int)s->items.size() - 1), 0);
            SetFocus(GetDlgItem(h, IDC_LIST_ITEMS));
            return TRUE;
        }
        if (id == IDC_LIST_DELETE && valid) {
            auto& e = s->items[sel];
            if (e.kind != RK_NOTE && e.kind != RK_OBJECT) return TRUE;
            if (MessageBoxW(h, (L"Delete " + e.text + L"?").c_str(), L"Delete", MB_YESNO | MB_ICONQUESTION) != IDYES) return TRUE;
            RemoveRef(e.kind, e.ref);
            ShowPage(g_page, Caret(), 0);
            FillList(h, s);
            SendDlgItemMessageW(h, IDC_LIST_ITEMS, LB_SETCURSEL, std::max(0, std::min(sel, (int)s->items.size() - 1)), 0);
            SetFocus(GetDlgItem(h, IDC_LIST_ITEMS));
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    }
    return FALSE;
}

static void ShowList(bool notesMode) {
    CommitPage();
    g_nums = ComputeNumbers(g_doc);
    static int lastKind = LK_HEADINGS;
    ListState s{notesMode, notesMode ? LK_NOTES : lastKind, {}};
    INT_PTR r = DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_LIST), g_main, ListProc, (LPARAM)&s);
    if (!notesMode) lastKind = s.kind;
    if (r != IDOK || s.chosen.block < 0) return;
    std::wstring say;
    const Block& b = g_doc.blocks[s.chosen.block];
    if (s.chosen.run) say = s.chosen.run->kind == RK_NOTE ? NoteSpeech(s.chosen.run->ref) : ObjSpeech(s.chosen.run->ref);
    else say = b.isTable ? TableText(b) : HeadingText(b);
    GoTo(s.chosen, say);
}

// ---------------------------------------------------------------- find and replace
static std::wstring Lower(std::wstring s) {
    if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size());
    return s;
}

static bool IsWordChar(wchar_t c) { return iswalnum(c) || c == L'_' || (c >= 0x0900 && c <= 0x0DFF); }

static size_t FindIn(const std::wstring& hay, const std::wstring& needle, size_t from, bool back) {
    std::wstring h = g_findCase ? hay : Lower(hay), n = g_findCase ? needle : Lower(needle);
    if (n.empty()) return std::wstring::npos;
    size_t p = back ? h.rfind(n, from) : h.find(n, from);
    while (p != std::wstring::npos) {
        bool ok = true;
        if (g_findWord) {
            if (p > 0 && IsWordChar(h[p - 1])) ok = false;
            if (p + n.size() < h.size() && IsWordChar(h[p + n.size()])) ok = false;
        }
        if (ok) return p;
        if (back) { if (p == 0) break; p = h.rfind(n, p - 1); }
        else p = h.find(n, p + 1);
    }
    return std::wstring::npos;
}

static std::wstring EditorSearchText() {
    std::wstring t = RawText(g_edit);
    for (auto& c : t) if (c == 0x0007 || c == 0xFFF9 || c == 0xFFFB) c = L'\r';
    return t;
}

static std::wstring PageSearchText(int pg) {
    Numbers n = ComputeNumbers(g_doc);
    std::wstring s;
    for (int b = g_doc.PageBegin(pg); b < g_doc.PageEnd(pg); ++b) s += PlainBlockText(g_doc, g_doc.blocks[b], n) + L"\r";
    return s;
}

// Page p and the next one share a paragraph: its two parts are one again, on page p. Returns where the second part began.
static LONG JoinShared(int p) {
    Document& d = g_doc;
    int b = d.PageBegin(p + 1), a = b - 1;
    LONG len = ParaLength(d, d.blocks[a].p, ComputeNumbers(d));
    JoinPara(d.blocks[a].p, d.blocks[b].p);
    d.blocks[a].dirty = true;
    d.blocks[a].raw.clear();
    d.blocks[a].runChanges.clear();
    d.blocks[a].paraChanged = false;
    d.blocks.erase(d.blocks.begin() + b);
    for (int q = p + 2; q < d.PageCount(); ++q) --d.pageStart[q];
    if (d.PageBegin(p + 1) >= d.PageEnd(p + 1)) { d.pageStart.erase(d.pageStart.begin() + p + 1); d.wordPage.erase(d.wordPage.begin() + p + 1); }
    return len;
}

// What is looked for may stand half on page p and half on the next one, when a paragraph goes over the edge.
static bool FindOverEdge(int p) {
    Document& d = g_doc;
    if (p < 0 || p + 1 >= d.PageCount()) return false;
    int b = d.PageBegin(p + 1), a = b - 1;
    if (d.blocks[b].isTable || !d.blocks[b].p.cont || d.blocks[a].isTable) return false;
    Numbers n = ComputeNumbers(d);
    std::wstring one = PlainBlockText(d, d.blocks[a], n), two = PlainBlockText(d, d.blocks[b], n);
    size_t k = g_findWhat.size(), from = one.size() > k ? one.size() - k : 0;
    std::wstring t = one.substr(from) + two.substr(0, k);
    size_t edge = one.size() - from, q = FindIn(t, g_findWhat, 0, false);
    while (q != std::wstring::npos && (q >= edge || q + k <= edge)) q = FindIn(t, g_findWhat, q + 1, false);
    if (q == std::wstring::npos) return false;
    double limit = std::max(LinesPerPage(d), PageLines(d, p));
    KeepForUndo(Caret(), L"", true);
    LONG len = JoinShared(p);
    ShowSpot({a, len - (LONG)(edge - q)}, limit);
    LONG c = Caret();
    Select(c, c + (LONG)k);
    return true;
}

static bool FindNext(bool back) {
    if (g_findWhat.empty()) { Speak(L"Nothing to find. Press Ctrl+F."); return false; }
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    std::wstring t = EditorSearchText();
    size_t p;
    if (!back) p = FindIn(t, g_findWhat, cr.cpMax, false);
    else p = cr.cpMin == 0 ? std::wstring::npos : FindIn(t, g_findWhat, cr.cpMin - 1, true);
    if (p != std::wstring::npos) {
        Select((LONG)p, (LONG)(p + g_findWhat.size()));
        Speak(LineText(CaretLine()));
        return true;
    }
    CommitPage();
    int n = g_doc.PageCount(), start = g_page;
    for (int step = 1; step <= n; ++step) {
        int pg = back ? (start - step + n * 2) % n : (start + step) % n;
        std::wstring round = back ? (pg >= start ? L"From the end. " : L"") : (pg <= start ? L"From the beginning. " : L"");
        auto say = [&] { Speak(round + (g_page != start || !round.empty() ? PageWord(g_page) + L". " : L"") + LineText(CaretLine())); };
        if (FindOverEdge(back ? pg : pg - 1)) { say(); return true; }
        if (FindIn(PageSearchText(pg), g_findWhat, back ? std::wstring::npos : 0, back) == std::wstring::npos) continue;
        ShowPage(pg, 0, 0);
        std::wstring t2 = EditorSearchText();
        size_t q = back ? FindIn(t2, g_findWhat, std::wstring::npos, true) : FindIn(t2, g_findWhat, 0, false);
        if (q == std::wstring::npos) continue;
        Select((LONG)q, (LONG)(q + g_findWhat.size()));
        say();
        return true;
    }
    Speak(L"Not found: " + g_findWhat);
    return false;
}

// Replace every match in the whole document; matches do not cross notes or objects.
static int ReplaceAll() {
    CommitPage();
    KeepForUndo(Caret(), L"Undone. The replaced words are back.");
    bool parts = AnyParts(g_doc);
    Spot spot = SpotOf(Caret());
    if (parts) JoinParts(g_doc, {&spot});  // what stands over the edge of a page is found, too
    int count = 0;
    std::wstring needle = g_findCase ? g_findWhat : Lower(g_findWhat);
    auto doPara = [&](Para& p) -> bool {
        bool changed = false;
        size_t i = 0;
        while (i < p.runs.size()) {
            if (p.runs[i].kind != RK_TEXT) { ++i; continue; }
            size_t j = i;
            std::wstring flat;
            std::vector<size_t> starts;
            while (j < p.runs.size() && p.runs[j].kind == RK_TEXT) { starts.push_back(flat.size()); flat += p.runs[j].text; ++j; }
            size_t pos = 0;
            std::vector<std::pair<size_t, size_t>> hits;
            while ((pos = FindIn(flat, g_findWhat, pos, false)) != std::wstring::npos) { hits.push_back({pos, g_findWhat.size()}); pos += g_findWhat.size(); }
            for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
                size_t a = it->first, e = it->first + it->second;
                // first run touched gets the replacement
                size_t ra = 0;
                while (ra + 1 < starts.size() && starts[ra + 1] <= a) ++ra;
                size_t rb = ra;
                while (rb + 1 < starts.size() && starts[rb + 1] < e) ++rb;
                for (size_t r = rb; r > ra; --r) {
                    Run& run = p.runs[i + r];
                    size_t s0 = starts[r], cut = std::min(e, s0 + run.text.size()) - s0;
                    run.text.erase(0, cut);
                }
                Run& first = p.runs[i + ra];
                size_t off = a - starts[ra];
                size_t len = std::min(first.text.size() - off, e - a);
                first.text.replace(off, len, g_replWith);
                ++count;
                changed = true;
            }
            i = j;
        }
        if (changed) p.runs.erase(std::remove_if(p.runs.begin(), p.runs.end(), [](const Run& r) { return r.kind == RK_TEXT && r.text.empty(); }), p.runs.end());
        return changed;
    };
    (void)needle;
    for (auto& b : g_doc.blocks) {
        bool ch = false;
        if (b.isTable) { for (auto& row : b.t.rows) for (auto& cell : row) for (auto& p : cell) ch |= doPara(p); }
        else ch = doPara(b.p);
        if (ch) b.dirty = true;
    }
    if (count) {
        g_doc.modified = true;
        double full = LinesPerPage(g_doc);
        if (parts) for (int p = 0; p < g_doc.PageCount(); ++p) FlowPages(g_doc, p, PageLines(g_doc, p) > full * 1.5 ? full : std::max(full, PageLines(g_doc, p)), &spot);
        ShowSpot(spot);
    } else {
        std::vector<DocState> gone;
        TakeStep(g_docUndo, gone);
    }
    return count;
}

static INT_PTR CALLBACK FindProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_INITDIALOG:
        SetDlgItemTextW(h, IDC_FIND_WHAT, g_findWhat.c_str());
        SetDlgItemTextW(h, IDC_FIND_REPL, g_replWith.c_str());
        CheckDlgButton(h, IDC_FIND_CASE, g_findCase ? BST_CHECKED : BST_UNCHECKED);
        CheckDlgButton(h, IDC_FIND_WORD, g_findWord ? BST_CHECKED : BST_UNCHECKED);
        SetFocus(GetDlgItem(h, IDC_FIND_WHAT));
        SendDlgItemMessageW(h, IDC_FIND_WHAT, EM_SETSEL, 0, -1);
        InitAutoCancel(h);
        return FALSE;
    case WM_COMMAND: {
        int id = LOWORD(w);
        if (id == IDOK || id == IDC_FIND_PREV || id == IDC_FIND_REPLACE || id == IDC_FIND_ALL) {
            g_findWhat = GetText(h, IDC_FIND_WHAT);
            g_replWith = GetText(h, IDC_FIND_REPL);
            g_findCase = IsDlgButtonChecked(h, IDC_FIND_CASE) == BST_CHECKED;
            g_findWord = IsDlgButtonChecked(h, IDC_FIND_WORD) == BST_CHECKED;
            if (g_findWhat.empty()) { SetFocus(GetDlgItem(h, IDC_FIND_WHAT)); return TRUE; }
        }
        if (id == IDOK || id == IDC_FIND_PREV) {
            EndDialog(h, IDOK);
            FindNext(id == IDC_FIND_PREV);
            return TRUE;
        }
        if (id == IDC_FIND_REPLACE) {
            CHARRANGE cr;
            SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
            std::wstring sel = cr.cpMax > cr.cpMin ? RawText(g_edit).substr(cr.cpMin, cr.cpMax - cr.cpMin) : L"";
            bool match = g_findCase ? sel == g_findWhat : Lower(sel) == Lower(g_findWhat);
            if (match) {
                SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)g_replWith.c_str());
            }
            if (!FindNext(false)) Speak(match ? L"Replaced. No more found." : L"Not found.");
            return TRUE;
        }
        if (id == IDC_FIND_ALL) {
            int n = ReplaceAll();
            Speak(n ? std::to_wstring(n) + L" replaced." : L"Not found: " + g_findWhat);
            if (!g_autoTest) MessageBoxW(h, (n ? std::to_wstring(n) + L" replaced." : L"Not found.").c_str(), L"Replace All", MB_ICONINFORMATION);
            return TRUE;
        }
        if (id == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    }
    return FALSE;
}

// ---------------------------------------------------------------- all pages: selecting and changing
static LONG ParagraphStart();
static LONG TextLength();
template <class F>
static bool ChangeParas(Block& b, F f) {
    bool changed = false;
    if (!b.isTable) return f(b.p);
    for (int r = 0; r < (int)b.t.rows.size(); ++r)
        for (size_t c = 0; c < b.t.rows[r].size(); ++c)
            if (!RowHasProps(b.t, r) || !b.t.props[r].covered[c])  // not the places a merged cell covers
                for (auto& p : b.t.rows[r][c]) changed |= f(p);
    return changed;
}

static void EndAllPages(bool backToCaret) {
    if (!g_all.on) return;
    g_all.on = g_all.part = false;
    if (!g_sayLater.empty()) { g_sayLater.clear(); KillTimer(g_edit, kSayTimer); }
    if (backToCaret) SetCaret(g_all.caret);
}

bool AllPagesSelected() { return g_all.on; }

static bool HasSelection() {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr.cpMin != cr.cpMax;
}

static void SelectAllPages(LONG caret) {
    SendMessageW(g_edit, EM_SETSEL, 0, -1);
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&g_all.shown);
    g_all.caret = caret;
    g_all.on = true;
    g_all.part = false;
}

// ---- a part of the document that goes over the edge of a page
static LONG g_selFrom = 0;  // where the selection of the editor began, when keys made it

// a selection with the caret at `to`, also when that is its beginning
static void SelectTo(LONG from, LONG to) {
    if (IsOwnEditor(g_edit)) { OwnSelect(g_edit, from, to); return; }
    Select(std::min(from, to), std::max(from, to));
    ITextSelection* s = nullptr;
    if (to < from && Tom() && SUCCEEDED(Tom()->GetSelection(&s)) && s) {
        LONG f = 0;
        s->GetFlags(&f);
        s->SetFlags(f | tomSelStartActive);
        s->Release();
        SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);
    }
}

// Is this the end of the editor's selection where the page before or after goes on? On a page that begins with a table a Rich Edit puts
// the beginning into the first cell while nothing or only a part of this cell is selected.
static bool AtEdge(LONG c) {
    if (c == g_all.edge) return true;
    if (g_all.edge != 0 || c > 2) return false;
    std::wstring t = RawText(g_edit);
    return !t.empty() && t[0] == 0xFFF9;
}
// The end of the editor's selection that moves with Shift and the arrow keys.
static LONG ActiveEnd(const CHARRANGE& cr) {
    LONG c = g_all.on && g_all.part ? AtEdge(cr.cpMax) ? AtEdge(cr.cpMin) ? g_all.edge : cr.cpMin : cr.cpMax : cr.cpMax == g_selFrom ? cr.cpMin : cr.cpMax;
    return std::min(c, TextLength());  // a Rich Edit can also select the end sign of the last paragraph, which is not in its text
}

static void ShowPart(const Spot& from, LONG caret) {  // the caret is on the page that is shown
    bool down = from.block < g_doc.PageBegin(g_page);
    LONG edge = down ? 0 : TextLength();
    SelectTo(edge, caret);
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&g_all.shown);
    g_all.from = from;
    g_all.edge = edge;
    g_all.caret = caret;
    g_all.on = g_all.part = true;
}

static bool SoftPart(int page) {  // the page begins with the rest of a paragraph
    const Block& b = g_doc.blocks[g_doc.PageBegin(page)];
    return b.p.cont && !b.isTable;
}
static void SayPageAndLine() {
    bool any = false;
    std::wstring line = LineWithFormat(true, any);
    Speak(PageWord(g_page) + (line.empty() ? L"" : L". " + Capital(line)));
}
// A key turns the page. NVDA reads the line, paragraph or letter that the key goes to by itself when it knows this editor well
// (textacc.h): then it hears only "Page 2" first, and not the line a second time.
static void TurnPage(int page, LONG caret) {
    bool reads = ReadsLooks(g_edit);
    if (reads) Speak(PageWord(page), false);
    ShowPage(page, caret, reads ? 3 : 2);
}
// Is the caret in the last paragraph of the page? The empty line that follows a table at the end of a page is no paragraph.
static bool InLastParagraph(const std::wstring& t, LONG c) {
    size_t q = t.find(L'\r', c);
    if (q != std::wstring::npos && q > 0 && t[q - 1] == 0xFFF9) q = t.find(L'\r', q + 1);
    return q == std::wstring::npos || (q + 1 >= t.size() && q > 0 && t[q - 1] == 0xFFFB);
}
// Is it on the first line? A page can begin with a table, and the mark before its first cell is a line for the editor.
static bool AtTop(const std::wstring& t, LONG c, bool line) {
    if (!t.empty() && t[0] == 0xFFF9) { size_t e = t.find(L'\r', 2); return c <= 2 || (line && c <= (LONG)std::min(e, t.size()) && CaretLine() <= 1); }
    return line ? CaretLine() == 0 : c == 0;
}

static bool TellsSelected();  // does the screen reader say that the text is selected?

// The selection goes on to a place on another page.
static void SelectOverTo(int page, LONG to, bool toEnd) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    LONG was = ActiveEnd(cr);
    CommitPage();
    Spot from = g_all.on && g_all.part ? g_all.from : SpotOf(cr.cpMin == was ? cr.cpMax : cr.cpMin), old = SpotOf(was);
    bool down = page > g_page;
    std::wstring t = RawText(g_edit), passed = down ? t.substr(was) : t.substr(0, was);
    bool reads = ReadsLooks(g_edit) && !toEnd;  // NVDA says what was selected
    if (reads) Speak(PageWord(page), false);
    ShowPage(page, 0, 0);
    t = RawText(g_edit);
    if (to <= -2) {
        LONG a = (LONG)EditLineIndex(g_edit, std::max<LONG>(0, (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0) - 1));
        to = std::max<LONG>(0, a) + (-2 - to);
    }
    if (to < 0) to = (LONG)t.size();
    to = std::min<LONG>(to, (LONG)t.size());
    if (g_doc.PageOfBlock(from.block) == page) {
        LONG a = Layout(page).blockStart[from.block - g_doc.PageBegin(page)] + from.off;
        g_selFrom = a;
        SelectTo(a, to);
    } else ShowPart(from, to);
    UpdateStatus();
    if (reads) return;
    bool more = (old.block == from.block && old.off == from.off) || down == (old.block > from.block || (old.block == from.block && old.off > from.off));
    if (toEnd) {
        // "selected" is for the screen reader to say, or it is heard twice
        Speak(std::wstring(TellsSelected() ? L"To the " : L"Selected to the ") + (down ? L"end" : L"beginning") + L" of the document" + (g_all.on ? L", " + AllPagesWord().substr(17) : L", on " + PageWord(page)) + L".");
        return;
    }
    passed = down ? passed + (g_doc.blocks[g_doc.PageBegin(page)].First().cont ? L"" : L" ") + t.substr(0, to) : t.substr(to) + (down || !g_doc.blocks[g_doc.PageEnd(page)].First().cont ? L" " : L"") + passed;
    for (auto& c : passed) if (c < 32 || c == 0xFFF9 || c == 0xFFFB) c = L' ';
    size_t a = passed.find_first_not_of(L' ');
    passed = a == std::wstring::npos ? L"" : passed.substr(a, passed.find_last_not_of(L' ') - a + 1);
    std::wstring what = passed.empty() ? L"" : passed.size() > 600 ? std::to_wstring(passed.size()) + L" characters " : passed + L" ";
    Speak(what + (more ? L"selected. " : L"unselected. ") + PageWord(page) + L".");
}

void SelectBetween(int page, LONG from, int toPage, LONG to) {
    ShowPage(page, from, 0);
    g_selFrom = Caret();
    if (toPage == g_page) SelectTo(g_selFrom, to); else SelectOverTo(toPage, to, false);
}

// The beginning of the next paragraph and of this one or the one before; a row of a table counts as one.
static LONG NextParagraph(const std::wstring& t, LONG c) {
    size_t q = t.find(L'\r', c);
    if (q != std::wstring::npos && q > 0 && t[q - 1] == 0xFFF9) q = t.find(L'\r', q + 1);
    return q == std::wstring::npos ? (LONG)t.size() : (LONG)q + 1;
}
static LONG ParagraphBefore(const std::wstring& t, LONG c) {
    auto begin = [&] { if (c > 0) --c; while (c > 0 && t[c - 1] != L'\r') --c; };
    begin();
    if (c > 1 && t[c - 2] == 0xFFF9) c -= 2;
    return c;
}

// Shift with a key that moves the caret, at the edge of a page. False: the editor does it.
static bool SelectOverEdge(WPARAM w, bool ctrl) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin == cr.cpMax && !g_all.on) g_selFrom = cr.cpMin;
    int last = g_doc.PageCount() - 1;
    if (g_all.on && !g_all.part) return false;
    LONG c = ActiveEnd(cr), n = TextLength();
    auto within = [&](LONG to) {  // what an ordinary edit box does not do; the other editor does it itself
        if (!IsOwnEditor(g_edit)) return false;
        if (to != c) SelectTo(g_all.on ? g_all.edge : g_selFrom, to);
        return true;
    };
    if (last < 1 && !IsOwnEditor(g_edit)) return false;
    if (ctrl && w == VK_END && g_page < last) { SelectOverTo(last, -1, true); return true; }
    if (ctrl && w == VK_HOME && g_page > 0) { SelectOverTo(0, 0, true); return true; }
    if (!g_set.arrowTurn || w == VK_HOME || w == VK_END) return false;
    LONG line = (LONG)SendMessageW(g_edit, EM_EXLINEFROMCHAR, 0, c), lines = (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0);
    LONG col = c - (LONG)EditLineIndex(g_edit, line);
    std::wstring t = RawText(g_edit);
    if (g_page < last && (w == VK_DOWN || w == VK_NEXT || w == VK_RIGHT)) {
        if (w == VK_RIGHT ? c < n : ctrl ? !InLastParagraph(t, c) : line < lines - 1) return ctrl && w == VK_DOWN && within(NextParagraph(t, c));
        bool goesOn = SoftPart(g_page + 1);
        LONG to = 0;
        CommitPage();
        std::wstring next = PlainBlockText(g_doc, g_doc.blocks[g_doc.PageBegin(g_page + 1)], g_nums);
        if (w == VK_RIGHT && goesOn && !next.empty()) { std::vector<char> st = LetterStops(next, 0, (LONG)next.size()); do ++to; while (to < (LONG)next.size() && !st[to]); }
        else if (ctrl && w == VK_DOWN && goesOn) to = (LONG)next.size();
        else if (!ctrl) to = std::min<LONG>(col, (LONG)next.size());
        SelectOverTo(g_page + 1, to, false);
        return true;
    }
    if (g_page > 0 && (w == VK_UP || w == VK_PRIOR || w == VK_LEFT)) {
        if (!AtTop(t, c, w != VK_LEFT && !ctrl)) return ctrl && w == VK_UP && within(ParagraphBefore(t, c));
        CommitPage();
        const Block& b = g_doc.blocks[g_doc.PageBegin(g_page) - 1];
        LONG at = Layout(g_page - 1).blockStart.back(), len = b.isTable ? 0 : ParaLength(g_doc, b.p, g_nums), to = at + len;
        if (w == VK_LEFT && SoftPart(g_page) && len) {
            std::wstring s = PlainBlockText(g_doc, b, g_nums);
            LONG k = (LONG)s.size();
            std::vector<char> st = LetterStops(s, 0, k);
            do --k; while (k > 0 && !st[k]);
            to = at + len - ((LONG)s.size() - k);
        } else if (w == VK_UP && ctrl) to = at;
        else if (w != VK_LEFT) to = -2 - col;  // on its last line, known when the page is shown
        SelectOverTo(g_page - 1, to, false);
        return true;
    }
    // the first and the last page: by paragraph, and from the last line to the end
    if (ctrl && (w == VK_DOWN || w == VK_UP)) return within(w == VK_DOWN ? NextParagraph(t, c) : ParagraphBefore(t, c));
    if (w == VK_DOWN || w == VK_NEXT) return line >= lines - 1 && within(n);
    if (w == VK_UP || w == VK_PRIOR) return line == 0 && within(0);
    return false;
}

// The part of the document that the commands act on.
struct Picked {
    int a = 0, b = 0;           // from this paragraph or table to that one
    LONG from = 0, to = -1;     // from a place in the first one to a place in the last one, -1: to its end
    int textEnd = 0;            // the last one that has any of it
};
static Picked PickedPart() {
    Picked p;
    p.b = p.textEnd = (int)g_doc.blocks.size() - 1;
    if (!g_all.part) return p;
    Spot x = g_all.from, y = SpotOf(g_all.caret);
    if (y.block < x.block || (y.block == x.block && y.off < x.off)) std::swap(x, y);
    p.a = x.block;
    p.b = y.block;
    p.from = g_doc.blocks[p.a].isTable ? 0 : x.off;
    p.to = y.off;
    if (g_doc.blocks[p.b].isTable && p.to > 0) p.to = -1;  // a table goes whole
    p.textEnd = p.to == 0 && p.b > p.a ? p.b - 1 : p.b;
    return p;
}
static Block PickedBlock(const Picked& p, int i) {
    Block b = g_doc.blocks[i];
    if (b.isTable || !g_all.part) return b;
    size_t from = i == p.a && p.from > 0 ? SplitRuns(g_doc, b.p, p.from, g_nums) : 0;
    size_t end = i == p.b && p.to >= 0 ? SplitRuns(g_doc, b.p, p.to, g_nums) : b.p.runs.size();
    if (from == 0 && end >= b.p.runs.size()) return b;
    b.p.runs.resize(end);
    b.p.runs.erase(b.p.runs.begin(), b.p.runs.begin() + std::min(from, b.p.runs.size()));
    b.p.marks.clear();
    b.raw.clear();
    b.dirty = true;
    b.runChanges.clear();
    b.paraChanged = false;
    return b;
}
static std::vector<Block> PickedBlocks(const Picked& p) {
    std::vector<Block> out;
    for (int i = p.a; i <= p.textEnd; ++i) {
        Block b = PickedBlock(p, i);
        if (!out.empty() && !b.isTable && b.p.cont && !out.back().isTable) {  // the rest of a paragraph on the next page
            JoinPara(out.back().p, b.p);
            out.back().dirty = true;
            out.back().raw.clear();
        } else {
            if (!b.isTable) b.p.cont = false;
            out.push_back(std::move(b));
        }
    }
    return out;
}

static INT_PTR CALLBACK SelectAllProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_INITDIALOG:
        SetDlgItemTextW(h, IDC_SELALL_PAGE, (L"&This page only, " + PageWord(g_page)).c_str());
        SetDlgItemTextW(h, IDC_SELALL_ALL, (L"&" + Capital(AllPagesWord())).c_str());
        if (l) PostMessageW(h, WM_COMMAND, (WPARAM)l, 0);  // self-test
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_SELALL_PAGE || LOWORD(w) == IDC_SELALL_ALL || LOWORD(w) == IDCANCEL) {
            EndDialog(h, LOWORD(w));
            return TRUE;
        }
        break;
    }
    return FALSE;
}

// Ctrl+A: this page or all pages? A document of one page has nothing to ask.
static void SelectAllCommand() {
    LONG caret = g_all.on ? g_all.caret : Caret();
    if (g_doc.PageCount() < 2) { SendMessageW(g_edit, EM_SETSEL, 0, -1); return; }
    LPARAM press = 0;
    std::wstring v;
    if (g_autoTest) press = !TestInput(v) ? IDCANCEL : v == L"all" ? IDC_SELALL_ALL : v == L"page" ? IDC_SELALL_PAGE : IDCANCEL;
    INT_PTR r = DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_SELALL), g_main, SelectAllProc, press);
    if (r == IDC_SELALL_PAGE) {
        EndAllPages(false);
        SendMessageW(g_edit, EM_SETSEL, 0, -1);
        SpeakAfterDialog(PageWord(g_page) + (ReadsLooks(g_edit) ? L"." : L" selected."));  // the screen reader says the rest
    } else if (r == IDC_SELALL_ALL) {
        SelectAllPages(caret);
        SpeakAfterDialog(Capital(AllPagesWord()) + (TellsSelected() ? L"." : L" selected."));
    }
}

static bool PutOnClipboard(UINT format, const void* data, size_t bytes) {
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!g) return false;
    void* p = GlobalLock(g);
    if (!p) { GlobalFree(g); return false; }
    memcpy(p, data, bytes);
    GlobalUnlock(g);
    if (!SetClipboardData(format, g)) { GlobalFree(g); return false; }
    return true;
}

// What was copied with all pages selected, for pasting in this window: the paragraphs themselves,
// with real footnotes and charts, and fast (the editor would need minutes for 2000 pages).
static struct {
    DWORD clipboard = 0;  // the clipboard still holds this copy while its number is the same
    std::vector<Block> blocks;
    bool part = false, openEnd = false;   // a part of the document; it ends inside a paragraph
    std::vector<Note> notes;
    std::vector<Obj> objs;
    std::vector<std::wstring> fonts;
    Numbers nums;
    std::shared_ptr<zipx::Reader> pkg;  // pictures can only go into the file they come from
} g_copied;
void ForgetCopied() { g_copied = {}; }

// For another window of Doc. The editor cannot take in a rich text footnote: it would be lost
// without a word. So there is a format of its own, with marks like [1] and the notes at the end.
static UINT OwnFormat() {
    static UINT f = RegisterClipboardFormatW(L"Accessible Office Document Text");
    return f;
}

static std::string RtfEsc(const std::wstring& s);

// The whole document as rich text (footnotes as real footnotes, for Word) and as plain text.
static bool CopyAllPages() {
    CommitPage();
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    Whole w;
    Document picked;
    bool part = g_all.part, openEnd = false;
    if (part) {
        Picked p = PickedPart();
        openEnd = p.to != 0 || p.a == p.b;
        picked = g_doc;
        picked.blocks = PickedBlocks(p);
        picked.pageStart = {0};
        picked.wordPage = {1};
    }
    const Document& g_doc = part ? picked : w.d;
    Numbers n = ComputeNumbers(g_doc);
    std::wstring text;
    for (auto& b : g_doc.blocks) {
        for (wchar_t c : PlainBlockText(g_doc, b, n)) { if (c == L'\v') text += L"\r\n"; else text += c; }
        text += L"\r\n";
    }
    if (openEnd && text.size() > 1) text.resize(text.size() - 2);
    RenderOptions o = g_opt;
    o.exportMode = true;
    o.onlyHardBreaks = true;
    RenderMap m;
    std::string rtf = RenderRtf(g_doc, 0, (int)g_doc.blocks.size(), n, o, m);
    o.noteMarks = true;
    std::string own = RenderRtf(g_doc, 0, (int)g_doc.blocks.size(), n, o, m), notes;
    for (size_t i = 0; i < g_doc.notes.size(); ++i)
        if (n.note[i]) {
            std::wstring t = g_doc.notes[i].Text();
            for (auto& c : t) if (c == L'\r' || c == L'\n') c = L' ';
            notes += "[" + RtfEsc(NoteLabel(g_doc, n.note[i], g_doc.notes[i].endnote)) + "] " + RtfEsc(t) + "\\par\r\n";
        }
    if (!notes.empty()) own.insert(own.size() - 1, "\\pard\\plain\\f0\\fs" + std::to_string(g_opt.halfPts) + " Notes\\par\r\n" + notes);
    bool open = false;
    for (int i = 0; i < 10 && !(open = OpenClipboard(g_main) != 0); ++i) Sleep(30);
    bool ok = false;
    if (open) {
        EmptyClipboard();
        ok = PutOnClipboard(CF_UNICODETEXT, text.c_str(), (text.size() + 1) * sizeof(wchar_t));
        ok = PutOnClipboard(RegisterClipboardFormatW(L"Rich Text Format"), rtf.c_str(), rtf.size() + 1) && ok;
        ok = PutOnClipboard(OwnFormat(), own.c_str(), own.size() + 1) && ok;
        CloseClipboard();
    }
    g_copied = {};
    if (ok) {
        g_copied.clipboard = GetClipboardSequenceNumber();
        g_copied.blocks = g_doc.blocks;
        g_copied.part = part;
        g_copied.openEnd = openEnd;
        g_copied.notes = g_doc.notes;
        g_copied.objs = g_doc.objs;
        g_copied.fonts = g_doc.fonts;
        g_copied.nums = n;
        g_copied.pkg = g_doc.pkg;
    }
    SetCursor(old);
    if (!ok) Speak(L"Could not copy. Another program is using the clipboard. Try again.");
    return ok;
}

// Take the selected part away. What is left of its first and its last paragraph becomes one.
static void ClearPicked() {
    Document& d = g_doc;
    Picked p = PickedPart();
    Spot at{p.a, p.from};
    if (p.b >= p.a) {
        Block &x = d.blocks[p.a], &y = d.blocks[p.b];
        auto changed = [](Block& b) { b.dirty = true; b.raw.clear(); b.runChanges.clear(); b.paraChanged = false; };
        bool keepX = !x.isTable && p.from > 0, keepY = !y.isTable && p.to >= 0;
        if (keepY) {  // its beginning goes
            size_t k = SplitRuns(d, y.p, p.to, g_nums);
            if (p.a == p.b) {
                size_t k0 = SplitRuns(d, y.p, p.from, g_nums);
                k = SplitRuns(d, y.p, p.to, g_nums);
                y.p.runs.erase(y.p.runs.begin() + k0, y.p.runs.begin() + k);
            } else y.p.runs.erase(y.p.runs.begin(), y.p.runs.begin() + k);
            if (k) { y.p.marks.clear(); changed(y); }
        } else if (y.isTable && p.to == 0) keepY = true;
        if (p.a != p.b || !keepY) {
            if (keepX) {
                x.p.runs.resize(SplitRuns(d, x.p, p.from, g_nums));
                x.p.marks.clear();
                changed(x);
                if (keepY && !y.isTable) { JoinPara(x.p, y.p); keepY = false; }
            }
            int a = keepX ? p.a + 1 : p.a, b = keepY ? p.b : p.b + 1, gone = b - a;  // blocks a to b go
            d.blocks.erase(d.blocks.begin() + a, d.blocks.begin() + b);
            if (a < (int)d.blocks.size() && !d.blocks[a].isTable && (d.blocks[a].p.cont && !keepX)) { d.blocks[a].p.cont = false; d.blocks[a].dirty = true; }
            for (int q = d.PageCount() - 1; q > 0; --q) {
                int& s = d.pageStart[q];
                if (s >= b) s -= gone;
                else if (s >= a) s = a;
            }
            if (d.blocks.empty()) d.blocks.emplace_back();
            int n = (int)d.blocks.size(), first = d.PageOfBlock(std::min(p.a, n - 1));
            // what is left on the first and the last page is on one page now
            for (int q = d.PageCount() - 1; q > 0; --q) {
                bool empty = d.pageStart[q] >= n || d.pageStart[q] <= d.pageStart[q - 1];
                if (empty || (d.pageStart[q] == a && !d.blocks[a].First().brBefore && q <= first + 1 && gone > 0)) { d.pageStart.erase(d.pageStart.begin() + q); d.wordPage.erase(d.wordPage.begin() + q); }
            }
            at.block = std::min(at.block, n - 1);
        }
    }
    d.modified = true;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_nums = ComputeNumbers(d);
    int page = d.PageOfBlock(at.block);
    double full = LinesPerPage(d);
    if (PageLines(d, page) > full) FlowPages(d, page, full, &at);
    ShowSpot(at);
}

// Take the text of all pages away; one empty paragraph stays.
static void ClearAllPages() {
    LONG caret = g_all.caret;
    CommitPage();
    KeepForUndo(caret, g_all.part ? L"Undone. The text is back. " + PageWord(g_page) : L"Undone. " + Capital(AllPagesWord()) + L" are back.");
    if (g_all.part) { ClearPicked(); return; }
    g_doc.blocks.clear();
    g_doc.blocks.emplace_back();
    g_doc.pageStart = {0};
    g_doc.wordPage = {1};
    g_doc.modified = true;
    ShowPage(0, 0, 0);
}

static void DeleteAllPages(const wchar_t* done) {
    std::wstring what = Capital(AllPagesWord()), back = g_all.part ? L" Ctrl+Z brings it back." : L" Ctrl+Z brings them back.";
    ClearAllPages();
    Speak(what + done + back);
}

// Typing or pasting over the selection: the new text comes in place of all pages.
static void ReplaceAllPages() {
    std::wstring what = Capital(AllPagesWord()), back = g_all.part ? L" replaced. Ctrl+Z brings it back." : L" replaced. Ctrl+Z brings them back.";
    ClearAllPages();
    Speak(what + back, false);
}

// The copied paragraphs as new ones of this document.
static std::vector<Block> CopiedBlocks() {
    Document& d = g_doc;
    bool same = g_copied.pkg && g_copied.pkg == d.pkg;
    Document from;  // for the words of a picture that cannot come along
    from.notes = g_copied.notes;
    from.objs = g_copied.objs;
    std::vector<int> note(g_copied.notes.size(), -1), obj(g_copied.objs.size(), -1), font;
    for (auto& f : g_copied.fonts) font.push_back(d.FontIndex(f));
    std::vector<Block> out = g_copied.blocks;
    for (auto& b : out) {
        ChangeParas(b, [&](Para& p) {
            p.numId = 0;
            p.sectPr.clear();
            p.sectNewPage = false;
            p.rbAtStart = false;
            p.rbInside = 0;
            p.marks.clear();
            if (!same) { p.styleId.clear(); p.extra.clear(); p.ind.clear(); p.jc.clear(); }
            for (auto& r : p.runs) {
                if (r.font >= 0) r.font = r.font < (int)font.size() ? (int16_t)font[r.font] : (int16_t)-1;
                if (r.kind == RK_NOTE && r.ref >= 0) {
                    int& to = note[r.ref];
                    if (to < 0) {
                        Note n = g_copied.notes[r.ref];
                        n.id = 0;
                        n.raw.clear();
                        n.dirty = true;
                        for (auto& np : n.paras) for (auto& nr : np.runs)
                            if (nr.font >= 0) nr.font = nr.font < (int)font.size() ? (int16_t)font[nr.font] : (int16_t)-1;
                        d.notes.push_back(std::move(n));
                        to = (int)d.notes.size() - 1;
                    }
                    r.ref = to;
                } else if (r.kind == RK_OBJECT && r.ref >= 0) {
                    const Obj& o = g_copied.objs[r.ref];
                    if (!same && o.kind != OK_CHART && o.kind != OK_COMMENT && !(o.kind == OK_PICTURE && !o.data.empty()) && !(o.kind == OK_EQUATION && o.paraLevel)) {
                        Run t;
                        t.text = MarkerText(from, r, g_copied.nums);
                        r = t;
                        continue;
                    }
                    int& to = obj[r.ref];
                    if (to < 0) {
                        Obj n = o;
                        if (o.kind == OK_COMMENT) { n.raw.clear(); n.isNew = n.dirty = true; }
                        if (o.kind == OK_CHART) {
                            n.raw.clear();
                            n.chartPart.clear();
                            n.rid.clear();
                            n.isNew = n.dirty = true;
                        }
                        d.objs.push_back(std::move(n));
                        to = (int)d.objs.size() - 1;
                    }
                    r.ref = to;
                }
            }
            return true;
        });
        if (b.isTable && !same) b.t.tblPr.clear();  // names a style of the other file
        for (auto& q : b.t.props) q.raw.clear();
        b.raw.clear();
        b.dirty = true;
        b.runChanges.clear();
        b.paraChanged = false;
    }
    return out;
}

// A copied part goes into the paragraph at the caret, as text does.
static void PastePart(int k) {
    Document& d = g_doc;
    std::vector<Block> in = CopiedBlocks();
    Block left = d.blocks[k], right = d.blocks[k];
    LONG off = SpotOf(Caret()).off;
    left.p.runs.resize(SplitRuns(d, left.p, off, g_nums));
    right.p.runs.erase(right.p.runs.begin(), right.p.runs.begin() + SplitRuns(d, right.p, off, g_nums));
    for (Block* b : {&left, &right}) { b->dirty = true; b->raw.clear(); b->runChanges.clear(); b->paraChanged = false; }
    left.p.sectPr.clear();
    left.p.sectNewPage = left.p.brAfter = false;
    right.p.brBefore = right.p.cont = false;
    std::vector<Block> all;
    if (in.empty()) return;
    if (!in[0].isTable && left.p.HasContent()) { JoinPara(left.p, in[0].p); left.p.brAfter = false; in[0] = left; }
    else if (left.p.HasContent()) all.push_back(left);
    else if (!in[0].isTable) { in[0].p.brBefore = left.p.brBefore; in[0].p.cont = left.p.cont; }
    for (auto& b : in) all.push_back(std::move(b));
    Spot at{k + (int)all.size() - 1, 0};
    if (g_copied.openEnd && !all.back().isTable) {
        at.off = ParaLength(d, all.back().p, ComputeNumbers(d));
        JoinPara(all.back().p, right.p);
    } else { all.push_back(right); ++at.block; }
    int more = (int)all.size() - 1;
    d.blocks.erase(d.blocks.begin() + k);
    d.blocks.insert(d.blocks.begin() + k, std::make_move_iterator(all.begin()), std::make_move_iterator(all.end()));
    for (int p = g_page + 1; p < d.PageCount(); ++p) d.pageStart[p] += more;
    d.modified = true;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    double full = std::max(LinesPerPage(d), g_fill.limit);
    FlowPages(d, g_page, full, &at);
    ShowSpot(at);
    Speak(L"Pasted. " + PageOf(g_page) + L".");
}

static bool PasteCopied() {
    if (!g_copied.clipboard || g_copied.clipboard != GetClipboardSequenceNumber()) return false;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    CommitPage();
    KeepForUndo(Caret(), L"Paste undone.");
    PartOfStep part;
    Document& d = g_doc;
    if (HasSelection()) SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CommitPage();
    // the paragraphs go in before block k: in the middle of a paragraph it is divided first
    int k = BlockAt(Layout(g_page), Caret());
    if (g_copied.part && !d.blocks[k].isTable) { PastePart(k); SetCursor(old); return true; }
    if (d.blocks[k].isTable) ++k;
    else if (Caret() > ParagraphStart()) {
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)L"\r");
        CommitPage();
        ++k;
    }
    std::vector<Block> in = CopiedBlocks();
    int n = (int)in.size();
    bool only = d.blocks.size() == 1 && !d.blocks[0].isTable && !d.blocks[0].p.HasContent();
    if (only) {
        d.blocks = std::move(in);
        Paginate(d, false);
        n = (int)d.blocks.size();
        k = 0;
    } else {
        Document part;
        part.page = d.page;
        part.blocks = std::move(in);
        Paginate(part, false);
        in = std::move(part.blocks);
        n = (int)in.size();
        int a = d.PageBegin(g_page), e = d.PageEnd(g_page), first = d.wordPage[g_page];
        std::vector<int> starts;
        for (int s : part.pageStart) if (s || k > a) starts.push_back(k + s);
        if (k < e) starts.push_back(k + n);
        for (int p = g_page + 1; p < d.PageCount(); ++p) { d.pageStart[p] += n; d.wordPage[p] += (int)starts.size(); }
        std::vector<int> printed;
        for (size_t i = 0; i < starts.size(); ++i) printed.push_back(first + 1 + (int)i);
        d.pageStart.insert(d.pageStart.begin() + g_page + 1, starts.begin(), starts.end());
        d.wordPage.insert(d.wordPage.begin() + g_page + 1, printed.begin(), printed.end());
        d.blocks.insert(d.blocks.begin() + k, std::make_move_iterator(in.begin()), std::make_move_iterator(in.end()));
    }
    d.modified = true;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    int last = k + n - 1;
    ShowPage(d.PageOfBlock(last), 0, 0);
    if (g_page + 1 < d.PageCount() || last + 1 < d.PageEnd(g_page)) SetCaret(Layout(g_page).blockStart[last - d.PageBegin(g_page)]);
    else SetCaret(-1);
    SetCursor(old);
    Speak(L"Pasted. " + PageOf(g_page) + L".");
    return true;
}

// Paste all pages copied in Doc. In a document of one page they are split into pages again.
static bool PasteOwn() {
    if (PasteCopied()) return true;
    if (!IsClipboardFormatAvailable(OwnFormat()) || !OpenClipboard(g_main)) return false;
    std::string rtf;
    if (HANDLE h = GetClipboardData(OwnFormat())) {
        if (const char* p = (const char*)GlobalLock(h)) { rtf.assign(p, strnlen(p, GlobalSize(h))); GlobalUnlock(h); }
    }
    CloseClipboard();
    if (rtf.empty()) return false;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    CommitPage();
    KeepForUndo(Caret(), L"Paste undone.");
    PartOfStep part;
    StreamInRtf(g_edit, rtf, true);
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    LONG caret = Caret();
    CommitPage();
    int bi = BlockAt(Layout(g_page), caret);
    for (int i = g_doc.PageBegin(g_page); i < g_doc.PageEnd(g_page); ++i) {
        // the editor shows a page break as the character U+000C
        Block& b = g_doc.blocks[i];
        if (b.isTable || b.p.runs.empty() || b.p.runs[0].kind != RK_TEXT || b.p.runs[0].text[0] != L'\f') continue;
        b.p.runs[0].text.erase(0, 1);
        if (b.p.runs[0].text.empty()) b.p.runs.erase(b.p.runs.begin());
        b.p.brBefore = true;
        b.dirty = true;
    }
    Spot spot{bi, 0};
    if (g_doc.PageCount() == 1) Paginate(g_doc, false, &spot);
    ShowSpot(spot);
    SetCursor(old);
    Speak(L"Pasted. " + PageOf(g_page) + L".");
    return true;
}

// A message to the editor while all pages are selected. Returns true when it is done here.
static bool AllPagesMessage(UINT m, WPARAM w) {
    auto copy = [] { std::wstring s = Capital(AllPagesWord()) + L" copied."; if (CopyAllPages()) Speak(s); };
    auto cut = [] { if (CopyAllPages()) DeleteAllPages(L" cut."); };
    auto paste = [] { if (SendMessageW(g_edit, EM_CANPASTE, 0, 0)) ReplaceAllPages(); };
    switch (m) {
    case WM_COPY: copy(); return true;
    case WM_CUT: cut(); return true;
    case WM_CLEAR: DeleteAllPages(L" deleted."); return true;
    case WM_PASTE: paste(); return false;
    case WM_CHAR:
        if (w < 32 || w == 127) return true;  // the Ctrl key letters were handled as keys
        ReplaceAllPages();
        return false;
    case WM_UNICHAR:
        if (w != UNICODE_NOCHAR) ReplaceAllPages();
        return false;
    case WM_IME_STARTCOMPOSITION:
    case WM_IME_CHAR: ReplaceAllPages(); return false;
    case WM_LBUTTONDOWN: EndAllPages(false); return false;
    case WM_KEYDOWN: break;
    default: return false;
    }
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    if (alt) return false;
    if (ctrl && !shift && (w == 'C' || w == VK_INSERT)) { copy(); return true; }
    if ((ctrl && !shift && w == 'X') || (shift && !ctrl && w == VK_DELETE)) { cut(); return true; }
    if ((ctrl && !shift && w == 'V') || (shift && !ctrl && w == VK_INSERT)) { paste(); return false; }
    switch (w) {
    case VK_BACK:
    case VK_DELETE: DeleteAllPages(L" deleted."); return true;
    case VK_RETURN: ReplaceAllPages(); return false;
    case VK_TAB:
        if (!ctrl && !shift) ReplaceAllPages();
        return false;
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        if (shift && g_all.part) return false;
        if (g_all.part && (w == VK_LEFT || w == VK_RIGHT)) {  // to the end of the selection on that side
            Picked p = PickedPart();
            Spot to = w == VK_LEFT ? Spot{p.a, p.from} : Spot{p.b, p.to};
            if (to.off < 0) to.off = 0;
            ShowSpot(to);
            if (ReadsLooks(g_edit)) Speak(PageWord(g_page), false); else Speak(PageWord(g_page) + L". " + LineText(CaretLine()));
            return true;
        }
        EndAllPages(false);
        return false;
    }
    return false;
}

// ---------------------------------------------------------------- formatting: all pages

// One change to the whole document, with undo. All pages stay selected for the next command.
static void ChangeAllPages(const std::function<void()>& change, bool afterDialog, const std::function<std::wstring()>& say) {
    LONG caret = g_all.caret;
    bool part = g_all.part;
    Spot from = g_all.from;
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    CommitPage();
    KeepForUndo(caret, L"Undone on " + AllPagesWord() + L".");
    change();
    g_doc.modified = true;
    ShowPage(g_page, caret, 0);
    if (part) ShowPart(from, caret); else SelectAllPages(caret);
    SetCursor(old);
    std::wstring s = say() + L", " + AllPagesWord() + L".";
    if (afterDialog) SpeakAfterDialog(s); else Speak(s);
}

// f changes a paragraph and returns whether it did
static void ChangeAllParas(const std::function<bool(Para&)>& f) {
    Picked p = PickedPart();
    for (int i = p.a; i <= p.textEnd; ++i) { Block& b = g_doc.blocks[i]; if (ChangeParas(b, f) && !b.dirty) b.paraChanged = true; }
}

// f sees each paragraph of the selection, with the runs k to e that are in it. Returns what f returned: whether it changed it.
template <class F>
static void PickedRuns(F f) {
    Picked p = PickedPart();
    for (int i = p.a; i <= p.textEnd; ++i) {
        Block& b = g_doc.blocks[i];
        bool cut = !b.isTable && ((i == p.a && p.from > 0) || (i == p.b && p.to >= 0));
        if (!cut) { f(b, 0, (size_t)-1); continue; }
        SplitRuns(g_doc, b.p, i == p.a ? p.from : 0, g_nums);
        size_t e = i == p.b && p.to >= 0 ? SplitRuns(g_doc, b.p, p.to, g_nums) : b.p.runs.size();
        size_t k = i == p.a ? SplitRuns(g_doc, b.p, p.from, g_nums) : 0;
        f(b, k, e);
        for (size_t j = 1; j < b.p.runs.size();) {
            Run &x = b.p.runs[j - 1], &y = b.p.runs[j];
            if (x.kind == RK_TEXT && y.kind == RK_TEXT && x.link == y.link && SameFormat(x, y)) { x.text += y.text; b.p.runs.erase(b.p.runs.begin() + j); }
            else ++j;
        }
    }
}

static void ChangeAllRuns(const RunChange& c, int* lo = nullptr, int* hi = nullptr) {
    int font = !c.setFont || _wcsicmp(c.font.c_str(), g_opt.font.c_str()) == 0 ? -1 : g_doc.FontIndex(c.font);
    PickedRuns([&](Block& b, size_t from, size_t to) {
        bool text = false, cut = to != (size_t)-1;
        bool changed = ChangeParas(b, [&](Para& p) {
            bool any = false;
            int normal = p.heading ? HeadingHalfPts(p.heading, g_opt.halfPts) : g_opt.halfPts;
            for (size_t q = from; q < p.runs.size() && q < to; ++q) {
                Run& r = p.runs[q];
                if (r.kind != RK_TEXT) continue;
                text = true;
                Run n = r;
                n.flags = (uint8_t)((n.flags & ~c.mask) | (c.flags & c.mask));
                if (p.heading) n.flags &= (uint8_t)~RF_BOLD;  // a heading is always bold
                if (c.setFont) n.font = (int16_t)font;
                if (c.setSize) n.halfPts = c.halfPts;
                if (c.step) {
                    n.halfPts = StepSize((uint16_t)(n.halfPts ? n.halfPts : normal), c.step);
                    if (lo) *lo = *lo ? std::min(*lo, (int)n.halfPts) : n.halfPts;
                    if (hi) *hi = std::max(*hi, (int)n.halfPts);
                }
                if ((c.setSize || c.step) && n.halfPts == normal) n.halfPts = 0;
                if (c.setColor) n.color = c.color;
                if (!SameFormat(n, r)) { n.text = std::move(r.text); r = std::move(n); any = true; }
            }
            // neighbours that are the same now become one, as the editor reads them
            for (size_t i = 1; any && !cut && i < p.runs.size();) {
                Run &a = p.runs[i - 1], &d = p.runs[i];
                if (a.kind == RK_TEXT && d.kind == RK_TEXT && SameFormat(a, d)) { a.text += d.text; p.runs.erase(p.runs.begin() + i); }
                else ++i;
            }
            return any;
        });
        // a font or size chosen by name is also written where it was only the default
        if (cut) { if (changed) { b.dirty = true; b.raw.clear(); b.runChanges.clear(); b.paraChanged = false; } }
        else if (!b.dirty && text && (changed || c.setFont || c.setSize || c.step)) b.runChanges.push_back(c);
    });
}

static std::wstring PointsWord(int halfPts) {
    return std::to_wstring(halfPts / 2) + (halfPts % 2 ? L".5" : L"");
}
static std::wstring FontSizeWords(int lo, int hi) {
    if (!hi) return L"No text to change";
    return L"Font size " + PointsWord(lo) + (hi != lo ? L" to " + PointsWord(hi) : L"");
}

static std::wstring EffectWord(DWORD effect, bool on) {
    const wchar_t* w = effect == CFE_BOLD ? L"bold" : effect == CFE_ITALIC ? L"italic" : effect == CFE_UNDERLINE ? L"underlined"
                     : effect == CFE_STRIKEOUT ? L"struck through" : effect == CFE_SUPERSCRIPT ? L"superscript" : L"subscript";
    return std::wstring(on ? L"" : L"not ") + w;
}

static void AllEffect(DWORD effect, const wchar_t*) {
    CommitPage();
    RunChange c;
    uint8_t flag = effect == CFE_BOLD ? RF_BOLD : effect == CFE_ITALIC ? RF_ITALIC : effect == CFE_UNDERLINE ? RF_UNDERLINE
                 : effect == CFE_STRIKEOUT ? RF_STRIKE : effect == CFE_SUPERSCRIPT ? RF_SUPER : RF_SUB;
    c.mask = flag == RF_SUPER || flag == RF_SUB ? RF_SUPER | RF_SUB : flag;
    bool on = false;  // on, unless all the text has it already
    PickedRuns([&](Block& b, size_t from, size_t to) {
        ForParas(b, [&](const Para& p) {
            if (p.heading && flag == RF_BOLD) return;
            for (size_t q = from; q < p.runs.size() && q < to; ++q) if (p.runs[q].kind == RK_TEXT && !(p.runs[q].flags & flag)) on = true;
        });
    });
    c.flags = on ? flag : 0;
    ChangeAllPages([&] { ChangeAllRuns(c); }, false, [&] { return L"Text is " + EffectWord(effect, on); });
}

static void AllFontSize(int step) {
    RunChange c;
    c.step = step;
    c.base = (uint16_t)g_opt.halfPts;
    int lo = 0, hi = 0;
    ChangeAllPages([&] { ChangeAllRuns(c, &lo, &hi); }, false, [&] { return FontSizeWords(lo, hi); });
}

static void AllFont(const CHARFORMAT2W& nf, const std::wstring& say) {
    RunChange c;
    c.mask = RF_BOLD | RF_ITALIC | RF_UNDERLINE | RF_STRIKE;
    c.flags = (uint8_t)((nf.dwEffects & CFE_BOLD ? RF_BOLD : 0) | (nf.dwEffects & CFE_ITALIC ? RF_ITALIC : 0) |
                        (nf.dwEffects & CFE_UNDERLINE ? RF_UNDERLINE : 0) | (nf.dwEffects & CFE_STRIKEOUT ? RF_STRIKE : 0));
    c.setFont = c.setSize = c.setColor = true;
    c.font = nf.szFaceName;
    c.halfPts = (uint16_t)(nf.yHeight / 10);
    COLORREF col = nf.crTextColor;
    if (!(nf.dwEffects & CFE_AUTOCOLOR)) c.color = ((uint32_t)GetRValue(col) << 16) | ((uint32_t)GetGValue(col) << 8) | GetBValue(col);
    ChangeAllPages([&] { ChangeAllRuns(c); }, true, [&] { return say; });
}

static void AllHeading(int level) {
    ChangeAllPages([&] {
        ChangeAllParas([&](Para& p) {
            bool same = p.heading == level && p.list == LT_NONE && !p.spBefore && !p.spAfter;
            if (same) return false;
            if (p.list != LT_NONE) { p.indLeft = 720 * (p.listLevel + 1); p.indFirst = -360; }  // as the editor does
            if (p.heading != level) p.styleId.clear();
            p.heading = (uint8_t)level;
            p.list = LT_NONE;
            p.listLevel = 0;
            p.numId = 0;
            p.spBefore = p.spAfter = 0;
            return true;
        });
        RunChange c;
        c.mask = RF_BOLD;
        c.setSize = true;  // the size of the style
        ChangeAllRuns(c);
    }, false, [&] { return level ? L"Heading " + std::to_wstring(level) : std::wstring(L"Normal text"); });
}

static void AllAlign(WORD a, const wchar_t* name) {
    uint8_t al = a == PFA_CENTER ? AL_CENTER : a == PFA_RIGHT ? AL_RIGHT : a == PFA_JUSTIFY ? AL_JUSTIFY : AL_LEFT;
    ChangeAllPages([&] {
        ChangeAllParas([&](Para& p) { bool ch = p.align != al; p.align = al; return ch; });
    }, false, [&] { return std::wstring(name); });
}

static void AllList(uint8_t type) {
    CommitPage();
    bool on = false;
    Picked part = PickedPart();
    for (int i = part.a; i <= part.textEnd; ++i) ForParas(g_doc.blocks[i], [&](const Para& p) { if (p.list != type) on = true; });
    ChangeAllPages([&] {
        ChangeAllParas([&](Para& p) {
            uint8_t want = on ? type : (uint8_t)LT_NONE;
            if (p.list == want && p.listLevel == 0 && !p.indLeft && !p.indFirst) return false;
            if (p.list != want || p.listLevel) p.numId = 0;
            p.list = want;
            p.listLevel = 0;
            p.indLeft = p.indFirst = 0;
            return true;
        });
    }, false, [&] { return std::wstring(type == LT_BULLET ? L"Bullets " : L"Numbering ") + (on ? L"on" : L"off"); });
}

static void AllIndent(int dir) {
    ChangeAllPages([&] {
        ChangeAllParas([&](Para& p) {
            if (p.list != LT_NONE) {
                int lv = std::max(0, std::min(8, p.listLevel + (dir > 0 ? 1 : -1)));
                if (lv == p.listLevel) return false;
                p.listLevel = (uint8_t)lv;
                p.numId = 0;
                return true;
            }
            int left = std::max(0, p.indLeft + (dir > 0 ? 720 : -720));
            bool ch = left != p.indLeft;
            p.indLeft = left;
            return ch;
        });
    }, false, [&] { return std::wstring(dir > 0 ? L"Indent increased" : L"Indent decreased"); });
}

static void AllLineSpacing(int twentieths, const wchar_t* name) {
    ChangeAllPages([&] {
        ChangeAllParas([&](Para& p) { bool ch = p.line != twentieths * 12; p.line = twentieths * 12; return ch; });
    }, false, [&] { return std::wstring(L"Line spacing ") + name; });
}

// ---------------------------------------------------------------- formatting
static bool g_cellQuiet = false;  // the caret move is spoken by the command itself
static void ToggleEffect(DWORD mask, DWORD effect, const wchar_t* name) {
    if (g_all.on) { AllEffect(effect, name); return; }
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    SendMessageW(g_edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    bool on = !((cf.dwMask & mask) && (cf.dwEffects & effect));  // partly bold text becomes all bold, as in Word
    CHARFORMAT2W set{};
    set.cbSize = sizeof(set);
    set.dwMask = mask;
    set.dwEffects = on ? effect : 0;
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&set);
    if (HasSelection()) Speak(L"Selected text is " + EffectWord(effect, on) + L".");
    else Speak(std::wstring(name) + (on ? L" on" : L" off"));
}

// Larger or smaller font (see StepSize) for the selection, or for the text typed next. Every
// part keeps its own size: a heading stays larger than the text around it.
static void ChangeFontSize(int step) {
    if (g_all.on) { AllFontSize(step); return; }
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    auto size = [&]() {  // half points at the selection, 0 when it has several sizes
        cf = CHARFORMAT2W();
        cf.cbSize = sizeof(cf);
        SendMessageW(g_edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        return (cf.dwMask & CFM_SIZE) ? (int)(cf.yHeight / 10) : 0;
    };
    auto set = [&](int hp) {
        cf = CHARFORMAT2W();
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_SIZE;
        cf.yHeight = hp * 10;
        SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    };
    int one = size();
    if (one) {
        int hp = StepSize((uint16_t)one, step);
        set(hp);
        Speak(FontSizeWords(hp, hp));
        return;
    }
    // several sizes: each part of one size on its own, one undo for all
    LONG a = cr.cpMin, end = std::min(cr.cpMax, TextLength());
    int lo = 0, hi = 0;
    ITextDocument* tom = Tom();
    g_cellQuiet = true;
    SendMessageW(g_edit, WM_SETREDRAW, FALSE, 0);
    if (tom) tom->BeginEditCollection();
    OwnGroup(g_edit, true);
    auto sel = [&](LONG x, LONG y) {
        CHARRANGE r{x, y};
        SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&r);
    };
    while (a < end) {
        sel(a, a + 1);
        int hp = size();
        LONG good = a + 1, bad = end + 1;  // the size is the same up to good, not up to bad
        for (LONG len = 2; good < end && bad > end; len *= 2) {
            LONG e = std::min(end, a + len);
            sel(a, e);
            if (size()) good = e; else bad = e;
        }
        while (bad - good > 1 && bad <= end) {
            LONG mid = good + (bad - good) / 2;
            sel(a, mid);
            if (size()) good = mid; else bad = mid;
        }
        sel(a, good);
        if (hp) {
            hp = StepSize((uint16_t)hp, step);
            set(hp);
            lo = lo ? std::min(lo, hp) : hp;
            hi = std::max(hi, hp);
        }
        a = good;
    }
    if (tom) tom->EndEditCollection();
    OwnGroup(g_edit, false);
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    SendMessageW(g_edit, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_edit, nullptr, TRUE);
    g_cellQuiet = false;
    if (hi) Speak(FontSizeWords(lo, hi));
}

static void SetParaFormat(PARAFORMAT2& pf) {
    pf.cbSize = sizeof(pf);
    SendMessageW(g_edit, EM_SETPARAFORMAT, 0, (LPARAM)&pf);
}

static PARAFORMAT2 GetParaFormat() {
    PARAFORMAT2 pf{};
    pf.cbSize = sizeof(pf);
    SendMessageW(g_edit, EM_GETPARAFORMAT, 0, (LPARAM)&pf);
    return pf;
}

// apply heading (1..6) or normal (0) to the paragraphs of the selection
static void ApplyHeading(int level) {
    if (g_all.on) { AllHeading(level); return; }
    PARAFORMAT2 pf{};
    pf.dwMask = PFM_SPACEBEFORE | PFM_SPACEAFTER | PFM_NUMBERING;
    pf.dySpaceBefore = level ? 240 + level : 0;
    pf.dySpaceAfter = level ? 120 : 0;
    pf.wNumbering = 0;
    OwnGroup(g_edit, true);
    SetParaFormat(pf);
    ITextDocument* tom = Tom();
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (!tom) {
        // the whole paragraphs, through the selection
        std::wstring t = RawText(g_edit);
        LONG a = cr.cpMin, b = std::max(cr.cpMin, cr.cpMax - (cr.cpMax > cr.cpMin ? 1 : 0));
        while (a > 0 && t[a - 1] != L'\r' && t[a - 1] != 7) --a;
        while (b < (LONG)t.size() && t[b] != L'\r' && t[b] != 7) ++b;
        if (b < (LONG)t.size()) ++b;
        CHARRANGE all{a, b};
        CHARFORMAT2W cf{};
        cf.cbSize = sizeof(cf);
        cf.dwMask = CFM_BOLD | CFM_SIZE;
        cf.dwEffects = level ? CFE_BOLD : 0;
        cf.yHeight = HeadingHalfPts(level, g_opt.halfPts) * 10;
        g_cellQuiet = true;
        SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&all);
        SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
        SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
        if (a == b) SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);  // an empty last paragraph
        g_cellQuiet = false;
    }
    OwnGroup(g_edit, false);
    if (tom) {
        ITextRange* r = nullptr;
        if (SUCCEEDED(tom->Range(cr.cpMin, cr.cpMax, &r)) && r) {
            r->Expand(tomParagraph, nullptr);
            ITextFont* f = nullptr;
            if (SUCCEEDED(r->GetFont(&f)) && f) {
                f->SetBold(level ? tomTrue : tomFalse);
                f->SetSize((float)HeadingHalfPts(level, g_opt.halfPts) / 2.0f);
                f->Release();
            }
            r->Release();
        }
    }
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    Speak(level ? L"Heading " + std::to_wstring(level) : L"Normal text");
}

static void SetAlign(WORD a, const wchar_t* name) {
    if (g_all.on) { AllAlign(a, name); return; }
    PARAFORMAT2 pf{};
    pf.dwMask = PFM_ALIGNMENT;
    pf.wAlignment = a;
    SetParaFormat(pf);
    Speak(name);
}

static void ToggleList(WORD numbering, bool quiet = false) {
    if (g_all.on) { AllList(numbering == PFN_BULLET ? LT_BULLET : LT_NUMBER); return; }
    PARAFORMAT2 cur = GetParaFormat();
    PARAFORMAT2 pf{};
    pf.dwMask = PFM_NUMBERING | PFM_STARTINDENT | PFM_OFFSET | PFM_NUMBERINGSTYLE | PFM_NUMBERINGSTART | PFM_NUMBERINGTAB;
    bool on = cur.wNumbering != numbering;
    pf.wNumbering = on ? numbering : 0;
    pf.dxStartIndent = on ? 360 : 0;
    pf.dxOffset = on ? 360 : 0;
    pf.wNumberingStyle = PFNS_PERIOD;
    pf.wNumberingStart = 1;
    pf.wNumberingTab = 360;
    SetParaFormat(pf);
    if (!quiet) Speak(numbering == PFN_BULLET ? (on ? L"Bullets on" : L"Bullets off") : (on ? L"Numbering on" : L"Numbering off"));
}

static void Indent(int dir) {
    if (g_all.on) { AllIndent(dir); return; }
    PARAFORMAT2 cur = GetParaFormat();
    PARAFORMAT2 pf{};
    pf.dwMask = PFM_OFFSETINDENT;
    int left = cur.dxStartIndent + cur.dxOffset;
    int delta = dir > 0 ? 720 : -std::min(720, left);
    if (delta == 0) { Speak(L"No indent"); return; }
    pf.dxStartIndent = delta;
    SetParaFormat(pf);
    PARAFORMAT2 now = GetParaFormat();
    int cm10 = (int)((now.dxStartIndent + now.dxOffset) / 56.7 + 0.5);
    Speak(L"Indent " + std::to_wstring(cm10 / 10) + L"." + std::to_wstring(cm10 % 10) + L" cm");
}

static void LineSpacing(int twentieths, const wchar_t* name) {
    if (g_all.on) { AllLineSpacing(twentieths, name); return; }
    PARAFORMAT2 pf{};
    pf.dwMask = PFM_LINESPACING;
    pf.bLineSpacingRule = twentieths == 0 ? 0 : 5;
    pf.dyLineSpacing = twentieths;
    SetParaFormat(pf);
    Speak(std::wstring(L"Line spacing ") + name);
}

void ApplyFont(const CHARFORMAT2W& nf) {
    std::wstring say = std::wstring(L"Font ") + nf.szFaceName + L", size " + PointsWord(nf.yHeight / 10);
    if (g_all.on) { AllFont(nf, say); return; }
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&nf);
    SpeakAfterDialog(say);
}

static void ChooseFontDlg() {
    if (g_autoTest) return;
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    SendMessageW(g_edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    if (cf.yHeight <= 0) cf.yHeight = g_opt.halfPts * 10;
    HDC dc = GetDC(g_main);
    LOGFONTW lf{};
    wcsncpy(lf.lfFaceName, cf.szFaceName[0] ? cf.szFaceName : g_opt.font.c_str(), LF_FACESIZE - 1);
    lf.lfHeight = -MulDiv(cf.yHeight / 20, GetDeviceCaps(dc, LOGPIXELSY), 72);
    ReleaseDC(g_main, dc);
    lf.lfWeight = (cf.dwEffects & CFE_BOLD) ? FW_BOLD : FW_NORMAL;
    lf.lfItalic = (cf.dwEffects & CFE_ITALIC) ? 1 : 0;
    lf.lfUnderline = (cf.dwEffects & CFE_UNDERLINE) ? 1 : 0;
    lf.lfStrikeOut = (cf.dwEffects & CFE_STRIKEOUT) ? 1 : 0;
    CHOOSEFONTW cfd{};
    cfd.lStructSize = sizeof(cfd);
    cfd.hwndOwner = g_main;
    cfd.lpLogFont = &lf;
    cfd.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_EFFECTS;
    cfd.rgbColors = (cf.dwEffects & CFE_AUTOCOLOR) ? 0 : cf.crTextColor;
    if (!ChooseFontW(&cfd)) return;
    CHARFORMAT2W nf{};
    nf.cbSize = sizeof(nf);
    nf.dwMask = CFM_FACE | CFM_SIZE | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_COLOR;
    wcsncpy(nf.szFaceName, lf.lfFaceName, LF_FACESIZE - 1);
    nf.yHeight = cfd.iPointSize * 2;
    nf.dwEffects = (lf.lfWeight >= FW_BOLD ? CFE_BOLD : 0) | (lf.lfItalic ? CFE_ITALIC : 0) |
                   (lf.lfUnderline ? CFE_UNDERLINE : 0) | (lf.lfStrikeOut ? CFE_STRIKEOUT : 0);
    if (cfd.rgbColors == 0) nf.dwEffects |= CFE_AUTOCOLOR;
    nf.crTextColor = cfd.rgbColors;
    ApplyFont(nf);
}

// Heading level (1 to 9) of the paragraph at the caret, or 0.
static int HeadingAtCaret() {
    PARAFORMAT2 pf = GetParaFormat();
    return pf.dySpaceBefore >= 241 && pf.dySpaceBefore <= 249 ? (int)pf.dySpaceBefore - 240 : 0;
}

// ---------------------------------------------------------------- how the text looks, in words
// A screen reader reads the text of this editor, but with its usual settings it says nothing of headings, links
// and bold letters: the editor cannot tell it about headings at all, and NVDA asks for the look of the first
// letter of a line at most. So Doc reads a line, paragraph, word or letter that has something to tell itself, with
// the words where the look changes ("heading level 2  Second part", "See link our web site out of link for more"),
// in place of the reading of NVDA. Text without anything special is left to NVDA.
//
// NVDA is the exception, when it reads this editor through textacc.cpp: it knows how the text looks, and reads headings,
// links and bold letters itself, as its own Document Formatting settings say. Then Doc reads only what NVDA does not
// read by itself (a cell of a table, a new page), with the same words that NVDA asks for.
static bool SaysLetters() { return ReadsLooks(g_edit) ? LooksWanted(g_edit).letters : g_set.sayFormat; }
static bool IsLinkLook(DWORD effects, COLORREF color) {
    return (effects & CFE_UNDERLINE) && !(effects & CFE_AUTOCOLOR) && color == RGB((kLinkColor >> 16) & 0xFF, (kLinkColor >> 8) & 0xFF, kLinkColor & 0xFF);
}
static LetterLook LookFrom(DWORD effects, COLORREF color, bool heading) {
    LetterLook k;
    if (effects & CFE_PROTECTED) return k;  // the mark of a note or picture says what it is
    k.link = IsLinkLook(effects, color);
    if (!SaysLetters()) return k;
    k.effects = effects & kSaidLooks;
    if (k.link) k.effects &= ~CFE_UNDERLINE;  // every link is
    if (heading) k.effects &= ~CFE_BOLD;
    return k;
}

// The look of the letter at a, and in end where the letters stop that look the same.
static LetterLook LookAt(LONG a, LONG to, LONG& end, bool heading) {
    DWORD fx = CFE_AUTOCOLOR;
    COLORREF color = 0;
    end = to;
    if (IsOwnEditor(g_edit)) { end = OwnLook(g_edit, a, to, fx, color); return LookFrom(fx, color, heading); }
    ITextDocument* doc = Tom();
    ITextRange* r = nullptr;
    ITextFont* f = nullptr;
    if (!doc || FAILED(doc->Range(a, a + 1, &r)) || !r) return LetterLook();
    if (SUCCEEDED(r->GetFont(&f)) && f) {
        LONG v = 0;
        auto flag = [&](HRESULT hr, DWORD bit) { if (SUCCEEDED(hr) && v != tomUndefined && v) fx |= bit; };
        flag(f->GetBold(&v), CFE_BOLD);
        flag(f->GetItalic(&v), CFE_ITALIC);
        flag(f->GetStrikeThrough(&v), CFE_STRIKEOUT);
        flag(f->GetUnderline(&v), CFE_UNDERLINE);
        flag(f->GetSuperscript(&v), CFE_SUPERSCRIPT);
        flag(f->GetSubscript(&v), CFE_SUBSCRIPT);
        flag(f->GetProtected(&v), CFE_PROTECTED);
        if (SUCCEEDED(f->GetForeColor(&v)) && v >= 0) { fx &= ~CFE_AUTOCOLOR; color = (COLORREF)v; }
        f->Release();
    }
    LONG moved = 0, e = a + 1;
    if (SUCCEEDED(r->Expand(tomCharFormat, &moved)) && SUCCEEDED(r->GetEnd(&e)) && e > a) end = std::min(to, e);
    else end = std::min(to, a + 1);
    r->Release();
    return LookFrom(fx, color, heading);
}

// The text [a, b) with the words for its look.
static std::wstring TextWithFormat(LONG a, LONG b, LetterLook k, bool heading, bool& any, std::wstring* only = nullptr) {
    std::wstring t = b > a ? TextAround(a, b) : std::wstring();
    while (b > a && t[b - 1] == L'\r') --b;
    return TextWithLooks(b > a ? t.substr(a, b - a) : L"", a, k, [&](size_t at, size_t to, size_t& end) {
        LONG e = (LONG)to;
        LetterLook n = LookAt((LONG)at, (LONG)to, e, heading);
        end = e;
        return n;
    }, any, only);
}

// The number of a list item: the paragraphs before it of the same list and level. 0: not known.
static int ItemNumberOf(int b) {
    int n = 0;
    if (b < 0 || b >= (int)g_doc.blocks.size() || g_doc.blocks[b].isTable || g_doc.blocks[b].p.list != LT_NUMBER) return 0;
    const Para& me = g_doc.blocks[b].p;
    for (; b >= 0; --b) {
        const Block& k = g_doc.blocks[b];
        bool list = !k.isTable && k.p.list != LT_NONE && k.p.numId == me.numId;
        if (list && k.p.listLevel == me.listLevel) ++n;
        else if (list ? k.p.listLevel < me.listLevel : me.numId <= 0) break;
    }
    return n;
}
static int ItemNumber(LONG at) { return ItemNumberOf(BlockAt(Layout(g_page), at)); }
// "heading level 2", "bullet", "item 3" of the paragraph with the caret
static std::wstring ParagraphWords(int* level) {
    PARAFORMAT2 pf = GetParaFormat();
    int h = pf.dySpaceBefore >= 241 && pf.dySpaceBefore <= 249 ? (int)pf.dySpaceBefore - 240 : 0;
    if (level) *level = h;
    if (h) return ReadsLooks(g_edit) && !LooksWanted(g_edit).headings ? L"" : L"heading level " + std::to_wstring(h);
    if (pf.wNumbering == PFN_BULLET) return L"bullet";
    if (pf.wNumbering != PFN_ARABIC) return L"";
    if (EditorModified()) return L"item";  // its number is known again when the page has been taken over
    int n = ItemNumber(Caret());
    return n ? L"item " + std::to_wstring(n) : L"item";
}

// The text from a to b, as it is to be heard; from: how the text before it looked, if it was just read.
static std::wstring Reading(LONG a, LONG b, bool newParagraph, const LetterLook& from, bool& any) {
    int level = 0;
    std::wstring p = ParagraphWords(&level), only;
    any = false;
    std::wstring s = TextWithFormat(a, b, from, level > 0, any, &only);
    if (!newParagraph) p.clear();
    if (!p.empty()) any = true;
    if (!NvdaReads()) return p + (p.empty() || only.empty() ? L"" : L". ") + only;
    return p.empty() ? s : p + L"  " + s;
}

static std::wstring LineWithFormat(bool newParagraph, bool& any) {
    LONG a = (LONG)EditLineIndex(g_edit, CaretLine());
    if (a < 0) return L"";
    LONG b = a + (LONG)EditLineLength(g_edit, a);
    std::wstring s = Reading(a, b, newParagraph, LetterLook(), any);
    if (!NvdaReads()) s += (s.empty() ? L"" : L".  ") + LineText(CaretLine());  // a page turn: nobody else reads the line
    return s;
}

// ---------------------------------------------------------------- table cells
// Where the caret is in a table on this page. The editor text of a table row is
// U+FFF9 CR, then each cell's text ending in U+0007, then U+FFFB CR.
// g: the merged cell it is in, with rows and columns from 1; the cell alone when not merged.
struct CellPos { LONG table = -1; int row = 0, col = 0, rows = 0, cols = 0; CellRegion g; };

static CellPos TextCellAt(const std::wstring& t, LONG c) {
    CellPos p;
    LONG n = (LONG)t.size();
    if (n == 0) return p;
    LONG rs = -1;
    for (LONG i = std::min(c, n - 1); i >= 0; --i) {
        if (t[i] == 0xFFFB && i < c - 1) break;
        if (t[i] == 0xFFF9) { rs = i; break; }
    }
    if (rs < 0) return p;
    // end of a row and its cell starts
    auto rowEnd = [&](LONG start, std::vector<LONG>* starts) -> LONG {
        LONG q = start + 2;
        while (q < n && t[q] != 0xFFFB) {
            if (starts) starts->push_back(q);
            size_t e = t.find((wchar_t)7, q);
            if (e == std::wstring::npos) return n;
            q = (LONG)e + 1;
        }
        return q;
    };
    std::vector<LONG> starts;
    LONG end = rowEnd(rs, &starts);
    if (c > end || starts.empty()) return p;
    for (size_t i = 0; i < starts.size(); ++i) if (c >= starts[i]) p.col = (int)i + 1;
    if (p.col == 0) p.col = 1;
    p.cols = (int)starts.size();
    // rows above
    LONG first = rs;
    p.row = 1;
    while (first >= 2 && t[first - 2] == 0xFFFB) {
        LONG prev = -1;
        for (LONG k = first - 3; k >= 0; --k) if (t[k] == 0xFFF9) { prev = k; break; }
        if (prev < 0) break;
        first = prev;
        ++p.row;
    }
    // rows below
    p.rows = p.row;
    while (end + 2 < n && t[end + 2] == 0xFFF9) { end = rowEnd(end + 2, nullptr); ++p.rows; }
    p.table = first;
    return p;
}

// "Row 2", "Rows 2 to 3", "column 1", "columns 1 to 2"
static std::wstring RowWords(const CellRegion& g) {
    return g.r1 == g.r2 ? L"Row " + std::to_wstring(g.r1) : L"Rows " + std::to_wstring(g.r1) + L" to " + std::to_wstring(g.r2);
}

static std::wstring ColumnWords(const CellRegion& g) {
    return g.c1 == g.c2 ? L"column " + std::to_wstring(g.c1) : L"columns " + std::to_wstring(g.c1) + L" to " + std::to_wstring(g.c2);
}

static std::wstring CellWords(const CellPos& p) { return RowWords(p.g) + L", " + ColumnWords(p.g); }

static std::wstring TableWords(const CellPos& p) {
    return L"Table, " + std::to_wstring(p.rows) + (p.rows == 1 ? L" row, " : L" rows, ") +
           std::to_wstring(p.cols) + (p.cols == 1 ? L" column" : L" columns");
}

// All cells of the table that starts at `first` (its first U+FFF9).
struct TCell {
    LONG s, e;  // text from s to e; e is the cell's end mark U+0007
    int row, col;
    CellRegion g;  // see CellPos
    // The editor has a cell for every column and row that a merged cell covers. They are empty,
    // and the caret passes them.
    bool Hidden() const { return row != g.r1 || col != g.c1; }
};

// The table of the document that is shown at `first`. The merged cells are only there: the
// editor knows nothing of them. Null when the text has other rows by now (a row was added).
static const Table* TableOf(const std::wstring& t, LONG first, int rows, int cols) {
    int k = 0;
    for (LONG i = 0; i < first; ++i) if (t[i] == 0xFFF9 && (i < 2 || t[i - 2] != 0xFFFB)) ++k;
    for (int b = g_doc.PageBegin(g_page); b < g_doc.PageEnd(g_page); ++b) {
        if (!g_doc.blocks[b].isTable || k-- > 0) continue;
        const Table& tb = g_doc.blocks[b].t;
        return (int)tb.rows.size() == rows && (int)tb.Columns() == cols ? &tb : nullptr;
    }
    return nullptr;
}

static std::vector<TCell> TextCells(const std::wstring& t, LONG first) {
    std::vector<TCell> out;
    LONG n = (LONG)t.size(), rs = first;
    int row = 1;
    while (rs >= 0 && rs < n && t[rs] == 0xFFF9) {
        LONG q = rs + 2;
        int col = 1;
        while (q < n && t[q] != 0xFFFB) {
            size_t e = t.find((wchar_t)7, q);
            if (e == std::wstring::npos) return out;
            out.push_back({q, (LONG)e, row, col, {row, col, row, col}});
            ++col;
            q = (LONG)e + 1;
        }
        rs = q + 2;
        ++row;
    }
    return out;
}

static std::vector<TCell> TableCells(const std::wstring& t, LONG first) {
    std::vector<TCell> cells = TextCells(t, first);
    int cols = 0;
    for (auto& c : cells) cols = std::max(cols, c.col);
    const Table* tb = cells.empty() ? nullptr : TableOf(t, first, cells.back().row, cols);
    if (!tb || tb->props.empty()) return cells;
    auto all = AllRegions(*tb);
    for (auto& c : cells) {
        if (c.col > (int)all[c.row - 1].size()) continue;
        CellRegion g = all[c.row - 1][c.col - 1];
        c.g = {g.r1 + 1, g.c1 + 1, g.r2 + 1, g.c2 + 1};
    }
    return cells;
}

static CellPos CellAt(const std::wstring& t, LONG c) {
    CellPos p = TextCellAt(t, c);
    p.g = {p.row, p.col, p.row, p.col};
    if (p.table < 0) return p;
    const Table* tb = TableOf(t, p.table, p.rows, p.cols);
    if (!tb) return p;
    CellRegion g = RegionAt(*tb, p.row - 1, p.col - 1);
    p.g = {g.r1 + 1, g.c1 + 1, g.r2 + 1, g.c2 + 1};
    return p;
}

static bool InTable() {
    std::wstring t = RawText(g_edit);
    return t.find((wchar_t)0xFFF9) != std::wstring::npos && TextCellAt(t, Caret()).table >= 0;
}

// The keys below pass the cells a merged cell covers, so the document has to know the table as it
// is in the editor: after a row was added or removed the page is read back first.
static void KnowTable(const std::wstring& t) {
    if (!EditorModified()) return;
    CellPos p = TextCellAt(t, Caret());
    if (p.table >= 0 && !TableOf(t, p.table, p.rows, p.cols)) CommitPage();
}

// index of the next cell that is shown from cell k, forward or back, or -1
static int ShownCell(const std::vector<TCell>& cells, int k, int step) {
    for (k += step; k >= 0 && k < (int)cells.size(); k += step) if (!cells[k].Hidden()) return k;
    return -1;
}

static int CellNo(const std::vector<TCell>& cells, int row, int col) {
    for (size_t i = 0; i < cells.size(); ++i) if (cells[i].row == row && cells[i].col == col) return (int)i;
    return -1;
}

static LONG AfterTable(const std::vector<TCell>& cells) { return cells.back().e + 3; }  // past U+FFFB CR

// index of the cell around caret c, or -1
static int CellIndex(const std::vector<TCell>& cells, LONG c) {
    int k = -1;
    for (size_t i = 0; i < cells.size(); ++i) if (c >= cells[i].s && c <= cells[i].e) k = (int)i;
    return k;
}

static std::wstring CellText(const std::wstring& t, const TCell& c) {
    std::wstring s = t.substr(c.s, c.e - c.s);
    bool any = false;  // with its links and bold words
    if (s.find_first_not_of(L" \r\v") != std::wstring::npos) { std::wstring f = TextWithFormat(c.s, c.e, LetterLook(), false, any); if (any) s = f; }
    for (auto& ch : s) if (ch == L'\r' || ch == L'\v') ch = L' ';
    while (!s.empty() && s.back() == L' ') s.pop_back();
    while (!s.empty() && s[0] == L' ') s.erase(0, 1);
    return s.empty() ? L"blank" : s;
}

// The screen reader does not report tables in this editor, so Doc says
// when the caret goes into a table, to another cell, or out of the table.
static CellPos g_cell;
static bool g_arrowKey = false;  // a key that makes NVDA read moves the caret
static int g_cellPage = -1;

// remember the table position without speaking; returns its words, if in a table
static std::wstring SyncTableState() {
    CellPos p;
    std::wstring t = RawText(g_edit);
    if (t.find((wchar_t)0xFFF9) != std::wstring::npos) p = CellAt(t, Caret());
    g_cell = p;
    g_cellPage = g_page;
    return p.table >= 0 ? TableWords(p) + L". " + CellWords(p) : L"";
}

// words for a move from one cell to another: only what changed, then the cell text
static std::wstring MoveWords(const std::wstring& t, const TCell& from, const TCell& to, bool text = true) {
    std::wstring s;
    if (to.g.r1 != from.g.r1 || to.g.r2 != from.g.r2) s = RowWords(to.g);
    if (to.g.c1 != from.g.c1 || to.g.c2 != from.g.c2) s += s.empty() ? Capital(ColumnWords(to.g)) : L", " + ColumnWords(to.g);
    if (!text) return s;
    return (s.empty() ? L"" : s + L", ") + CellText(t, to);
}

static void QuietCaret(LONG c) {
    g_cellQuiet = true;
    SetCaret(c);
    g_cellQuiet = false;
    SyncTableState();
}

static void ReportTableMove() {
    if (g_cellQuiet) return;
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin != cr.cpMax) return;
    std::wstring t = RawText(g_edit);
    CellPos p;
    if (t.find((wchar_t)0xFFF9) != std::wstring::npos) p = CellAt(t, cr.cpMax);
    bool samePage = g_cellPage == g_page;
    if (p.table >= 0) {
        std::vector<TCell> cells = TableCells(t, p.table);
        int k = CellIndex(cells, cr.cpMax);
        if (k >= 0 && cells[k].Hidden()) {
            // a step from the cell beside it goes on in the same direction; anything else (mouse,
            // going into the table) goes to the merged cell
            int from = samePage && p.table == g_cell.table ? CellNo(cells, g_cell.row, g_cell.col) : -1;
            int to = from == k - 1 ? ShownCell(cells, k, 1) : from == k + 1 ? ShownCell(cells, k, -1)
                                                                          : CellNo(cells, cells[k].g.r1, cells[k].g.c1);
            LONG at = to < 0 ? AfterTable(cells) : from == k + 1 ? cells[to].e : cells[to].s;
            g_cellQuiet = true;
            SetCaret(at);
            g_cellQuiet = false;
            p = CellAt(t, at);
            k = to;
        }
    }
    if (p.table >= 0) {
        std::vector<TCell> cells = TableCells(t, p.table);
        int k = CellIndex(cells, Caret());
        std::wstring text = k >= 0 && !(g_arrowKey && ReadsLooks(g_edit)) ? L" " + CellText(t, cells[k]) : L"";  // NVDA reads the cell an arrow goes to
        if (!samePage || p.table != g_cell.table) Speak(TableWords(p) + L". " + CellWords(p) + L"." + text, false);
        else if (!(p.g == g_cell.g)) Speak(CellWords(p) + L"." + text, false);
    } else if (samePage && g_cell.table >= 0) {
        Speak(L"Out of table.", false);
    }
    g_cell = p;
    g_cellPage = g_page;
}

// Ctrl+Alt+arrows: to the next cell; says only what changed and that cell's text
static void TableMove(int dr, int dc) {
    std::wstring t = RawText(g_edit);
    LONG c = Caret();
    KnowTable(t);
    CellPos p = CellAt(t, c);
    if (p.table < 0) { Speak(L"Not in a table."); return; }
    std::vector<TCell> cells = TableCells(t, p.table);
    int k = CellIndex(cells, c);
    if (k < 0) { Speak(L"Not in a table."); return; }
    const CellRegion& g = cells[k].g;
    int row = dr > 0 ? g.r2 + 1 : g.r1 + dr, col = dc > 0 ? g.c2 + 1 : g.c1 + dc;
    if (row < 1) { Speak(L"First row."); return; }
    if (col < 1) { Speak(L"First column."); return; }
    int target = -1, rowLen = 0;
    for (size_t i = 0; i < cells.size(); ++i)
        if (cells[i].row == row) {
            ++rowLen;
            if (cells[i].col == col) target = (int)i;
        }
    if (rowLen == 0) { Speak(L"Last row."); return; }
    if (target < 0) {
        if (dc) { Speak(L"Last column."); return; }
        // a shorter row: its last cell
        for (size_t i = 0; i < cells.size(); ++i) if (cells[i].row == row) target = (int)i;
    }
    if (cells[target].Hidden()) target = CellNo(cells, cells[target].g.r1, cells[target].g.c1);
    QuietCaret(cells[target].s);
    if (g_arrowKey && ReadsLooks(g_edit)) {  // NVDA reads the cell
        std::wstring s = MoveWords(t, cells[k], cells[target], false);
        if (!s.empty()) Speak(s, false);
    } else Speak(MoveWords(t, cells[k], cells[target]));
}

// Left and Right arrows in a table. Between two cells the caret stops once at the
// end of a cell, which is spoken as "blank"; going into a cell speaks its text.
// Returns false when the key is left to the editor.
static bool TableArrow(bool right) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin != cr.cpMax) return false;
    std::wstring t = RawText(g_edit);
    if (t.find((wchar_t)0xFFF9) == std::wstring::npos) return false;
    LONG c = cr.cpMax;
    KnowTable(t);
    CellPos p = CellAt(t, c);
    if (p.table < 0) return false;
    std::vector<TCell> cells = TableCells(t, p.table);
    int k = CellIndex(cells, c);
    if (k < 0) return false;
    const TCell& cell = cells[k];
    if (right) {
        if (c == cell.e) {
            int next = ShownCell(cells, k, 1);
            if (next < 0 && k + 1 == (int)cells.size()) return false;  // out of the table
            if (next < 0) { SetCaret(AfterTable(cells)); return true; }
            QuietCaret(cells[next].s);
            Speak(MoveWords(t, cell, cells[next]));
            return true;
        }
        if (c + 1 == cell.e) {
            QuietCaret(cell.e);
            Speak(L"blank");
            return true;
        }
        return false;
    }
    if (c == cell.s) {
        int before = ShownCell(cells, k, -1);
        if (before < 0) return false;  // out of the table
        QuietCaret(cells[before].e);
        Speak(L"blank");
        return true;
    }
    if (c == cell.e) {
        QuietCaret(c - 1);
        Speak(CellText(t, cell));
        return true;
    }
    return false;
}

// Up and Down arrows in a table: the cell above or below in the same column
static bool TableUpDown(bool down) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin != cr.cpMax) return false;
    std::wstring t = RawText(g_edit);
    if (t.find((wchar_t)0xFFF9) == std::wstring::npos) return false;
    KnowTable(t);
    CellPos p = CellAt(t, cr.cpMax);
    if (p.table < 0) return false;
    if (down && p.g.r2 >= p.rows && p.row < p.rows) {  // the last row is under this merged cell
        SetCaret(AfterTable(TableCells(t, p.table)));
        return true;
    }
    if (down ? p.row >= p.rows : p.row <= 1) return false;  // leave the table as usual
    TableMove(down ? 1 : -1, 0);
    return true;
}

// Ctrl+Down and Ctrl+Up in a table and into one: the next row, or the one before. The Rich Edit stays where it is there, and a screen reader waits for nothing.
static bool TableParagraph(bool down) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin != cr.cpMax) return false;
    std::wstring t = RawText(g_edit);
    if (t.find((wchar_t)0xFFF9) == std::wstring::npos) return false;
    LONG c = cr.cpMax, n = (LONG)t.size(), to;
    if (down) {
        to = NextParagraph(t, c);
        if (InLastParagraph(t, c)) return false;  // the page ends
    } else {
        to = c > 1 && t[c - 2] == 0xFFF9 ? c - 2 : c;
        to = ParagraphBefore(t, to);
    }
    bool row = to < n && t[to] == 0xFFF9;
    if (!row && CellAt(t, c).table < 0) return false;  // ordinary paragraphs
    to = std::min(n, row ? to + 2 : to);
    if (to == c) return false;
    SetCaret(to);
    return true;
}

// Tab and Shift+Tab in a table with merged cells. In other tables the editor does it.
static bool TableTab(bool back) {
    std::wstring t = RawText(g_edit);
    if (t.find((wchar_t)0xFFF9) == std::wstring::npos) return false;
    KnowTable(t);
    CellPos p = CellAt(t, Caret());
    if (p.table < 0) return false;
    std::vector<TCell> cells = TableCells(t, p.table);
    int k = CellIndex(cells, Caret()), to = k + (back ? -1 : 1);
    if (k < 0 || to < 0 || to >= (int)cells.size() || !cells[to].Hidden()) return false;
    to = ShownCell(cells, k, back ? -1 : 1);
    if (to < 0) {  // the last cell: the editor adds a row, from its own last cell
        QuietCaret(cells.back().s);
        return false;
    }
    QuietCaret(cells[to].s);
    Speak(MoveWords(t, cells[k], cells[to]));
    return true;
}

// ---------------------------------------------------------------- merging table cells
struct MergeChoice { CellRegion cell, want; int rows = 0, cols = 0; };  // from 0; want starts at cell

static CellRegion FromOne(CellRegion g) { return {g.r1 + 1, g.c1 + 1, g.r2 + 1, g.c2 + 1}; }

static INT_PTR CALLBACK MergeProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    MergeChoice* c = (MergeChoice*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG: {
        c = (MergeChoice*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        CellRegion g = FromOne(c->cell);
        SetDlgItemTextW(h, IDC_MERGE_CELL, (RowWords(g) + L", " + ColumnWords(g) + (g.Merged() ? L", merged cell." : L".")).c_str());
        for (int k = c->cell.c1; k < c->cols; ++k) {
            CellRegion a{g.r1, g.c1, g.r1, k + 1};
            std::wstring s = (k == c->cell.c1 ? L"Only " : L"") + ColumnWords(a);
            SendDlgItemMessageW(h, IDC_MERGE_ACROSS, CB_ADDSTRING, 0, (LPARAM)Capital(s).c_str());
        }
        for (int k = c->cell.r1; k < c->rows; ++k) {
            CellRegion a{g.r1, g.c1, k + 1, g.c1};
            std::wstring s = k == c->cell.r1 ? L"Only row " + std::to_wstring(g.r1) : RowWords(a);
            SendDlgItemMessageW(h, IDC_MERGE_DOWN, CB_ADDSTRING, 0, (LPARAM)s.c_str());
        }
        SendDlgItemMessageW(h, IDC_MERGE_ACROSS, CB_SETCURSEL, c->want.c2 - c->want.c1, 0);
        SendDlgItemMessageW(h, IDC_MERGE_DOWN, CB_SETCURSEL, c->want.r2 - c->want.r1, 0);
        std::wstring v;
        if (g_autoTest) {  // self-test: "columns,rows" to merge, or "as it is"; nothing is Cancel
            if (TestInput(v)) {
                size_t q = v.find(L',');
                if (v != L"as it is") SendDlgItemMessageW(h, IDC_MERGE_ACROSS, CB_SETCURSEL, _wtoi(v.c_str()) - 1, 0);
                if (v != L"as it is") SendDlgItemMessageW(h, IDC_MERGE_DOWN, CB_SETCURSEL, q == std::wstring::npos ? 0 : _wtoi(v.c_str() + q + 1) - 1, 0);
                PostMessageW(h, WM_COMMAND, IDOK, 0);
            } else PostMessageW(h, WM_COMMAND, IDCANCEL, 0);
        }
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            int across = (int)SendDlgItemMessageW(h, IDC_MERGE_ACROSS, CB_GETCURSEL, 0, 0);
            int down = (int)SendDlgItemMessageW(h, IDC_MERGE_DOWN, CB_GETCURSEL, 0, 0);
            c->want.c2 = c->want.c1 + std::max(0, across);
            c->want.r2 = c->want.r1 + std::max(0, down);
            if (!c->want.Merged() && !c->cell.Merged() && !g_autoTest) {
                MessageBoxW(h, L"Only one cell is chosen. Choose how many columns or rows to merge.", L"Merge Table Cells", MB_ICONWARNING);
                return TRUE;
            }
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

// Merges the cell at the caret with the ones to its right and below, or makes cells of it again.
static void MergeCells(bool split) {
    CommitPage();
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    std::wstring t = RawText(g_edit);
    CellPos p;
    if (t.find((wchar_t)0xFFF9) != std::wstring::npos) p = CellAt(t, cr.cpMin);
    std::vector<TCell> cells;
    if (p.table >= 0) cells = TableCells(t, p.table);
    int k = CellIndex(cells, cr.cpMin);
    // cells of more than one row are selected as whole rows, from the row mark
    for (size_t i = 0; k < 0 && i < cells.size(); ++i) if (cells[i].s >= cr.cpMin && cells[i].s < cr.cpMax) k = (int)i;
    if (k < 0) { Speak(L"Not in a table. Alt+Shift+T goes to the next table."); return; }
    PageLayout L = Layout(g_page);
    int bi = BlockAt(L, cells[k].s);
    if (!g_doc.blocks[bi].isTable) { Speak(L"Not in a table."); return; }
    // two tables with nothing between them are one in the editor
    int above = 0;
    for (auto& c : cells) if (c.s < L.blockStart[bi - g_doc.PageBegin(g_page)]) above = c.row;
    const Table& tb = g_doc.blocks[bi].t;
    MergeChoice ch;
    ch.rows = (int)tb.rows.size();
    ch.cols = (int)tb.Columns();
    ch.cell = RegionAt(tb, cells[k].row - 1 - above, cells[k].col - 1);
    ch.want = ch.cell;
    int last = -1;
    for (size_t i = 0; i < cells.size(); ++i) if (cells[i].s < cr.cpMax) last = (int)i;
    if (last > k && cells[last].row - 1 - above < ch.rows) {  // the selected cells
        int r = cells[last].row - 1 - above, c = cells[last].col - 1;
        CellRegion s{ch.cell.r1, std::min(ch.cell.c1, c), std::max(ch.cell.r2, r), std::max(ch.cell.c2, c)};
        ch.want = WholeRegion(tb, s);
        ch.cell = RegionAt(tb, ch.want.r1, ch.want.c1);
    }
    if (split) {
        if (!ch.cell.Merged()) { Speak(L"This cell is not merged."); return; }
        ch.want = {ch.cell.r1, ch.cell.c1, ch.cell.r1, ch.cell.c1};
    } else if (ch.cols - ch.cell.c1 < 2 && ch.rows - ch.cell.r1 < 2) {
        Speak(L"There is no cell to the right or below to merge with.");
        return;
    } else if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_MERGE), g_main, MergeProc, (LPARAM)&ch) != IDOK) {
        return;
    }
    auto say = [&](const std::wstring& s) { if (split) Speak(s); else SpeakAfterDialog(s); };
    if (ch.want == ch.cell) { say(L"Nothing changed."); return; }
    Table now = tb;
    int width = std::max(1440, g_doc.page.width - g_doc.page.left - g_doc.page.right);
    if (ch.cell.Merged()) SplitRegion(now, ch.cell.r1, ch.cell.c1, width);
    if (ch.want.Merged() && !MergeRegion(now, ch.want, width)) { say(L"These cells cannot be merged."); return; }
    KeepForUndo(cr.cpMin, ch.want.Merged() ? L"Merge undone." : L"Split undone.");
    Block& b = g_doc.blocks[bi];
    b.t = std::move(now);
    b.dirty = true;
    b.raw.clear();
    b.runChanges.clear();
    b.paraChanged = false;
    g_doc.modified = true;
    CellRegion g = RegionAt(b.t, ch.want.r1, ch.want.c1);
    ShowPage(g_page, 0, 0);
    // the first table on the page may stand lower now: find the cell again
    t = RawText(g_edit);
    LONG start = Layout(g_page).blockStart[bi - g_doc.PageBegin(g_page)];
    std::wstring text;
    p = CellAt(t, start + 2);
    if (p.table >= 0) {
        cells = TableCells(t, p.table);
        k = CellNo(cells, g.r1 + 1 + above, g.c1 + 1);
        if (k >= 0) { QuietCaret(cells[k].s); text = L" " + CellText(t, cells[k]); }
    }
    UpdateTitle();
    std::wstring where = RowWords(FromOne(g)) + L", " + ColumnWords(FromOne(g)) + L".";
    if (g.Merged()) say(L"Merged. " + where + text);
    else say(L"Split into " + std::to_wstring((ch.cell.r2 - ch.cell.r1 + 1) * (ch.cell.c2 - ch.cell.c1 + 1)) + L" cells. " + where + text);
}

// Rows and columns: insert one next to the cell at the caret, delete the ones the selection is in, or the whole table.
static void TableCommand(int id) {
    CommitPage();
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    std::wstring t = RawText(g_edit);
    CellPos p;
    if (t.find((wchar_t)0xFFF9) != std::wstring::npos) p = CellAt(t, cr.cpMin);
    std::vector<TCell> cells;
    if (p.table >= 0) cells = TableCells(t, p.table);
    int k = CellIndex(cells, cr.cpMin);
    for (size_t i = 0; k < 0 && i < cells.size(); ++i) if (cells[i].s >= cr.cpMin && cells[i].s < cr.cpMax) k = (int)i;
    if (k < 0) { Speak(L"Not in a table. Alt+Shift+T goes to the next table."); return; }
    PageLayout L = Layout(g_page);
    int bi = BlockAt(L, cells[k].s);
    if (!g_doc.blocks[bi].isTable) { Speak(L"Not in a table."); return; }
    int above = 0;  // two tables with nothing between them are one in the editor
    for (auto& c : cells) if (c.s < L.blockStart[bi - g_doc.PageBegin(g_page)]) above = c.row;
    Table now = g_doc.blocks[bi].t;
    int rows = (int)now.rows.size(), cols = (int)now.Columns(), width = std::max(1440, g_doc.page.width - g_doc.page.left - g_doc.page.right);
    CellRegion g = RegionAt(now, cells[k].row - 1 - above, cells[k].col - 1);
    for (size_t i = k; i < cells.size(); ++i)
        if (cells[i].s < cr.cpMax && cells[i].row - 1 - above < rows) {
            CellRegion q = RegionAt(now, cells[i].row - 1 - above, cells[i].col - 1);
            g = {std::min(g.r1, q.r1), std::min(g.c1, q.c1), std::max(g.r2, q.r2), std::max(g.c2, q.c2)};
        }
    int r = g.r1, c = g.c1;
    std::wstring what, undone;
    bool gone = id == IDM_TAB_DELETE || (id == IDM_TAB_DELROW && g.r1 == 0 && g.r2 == rows - 1) || (id == IDM_TAB_DELCOL && g.c1 == 0 && g.c2 == cols - 1);
    if (gone) { what = L"Table deleted."; undone = L"The table is back."; }
    else switch (id) {
    case IDM_TAB_ROWABOVE: InsertTableRow(now, g.r1, g.r1, width); what = L"Row inserted above. "; undone = L"Undone. The new row is gone."; break;
    case IDM_TAB_ROWBELOW: InsertTableRow(now, g.r2 + 1, g.r2, width); r = g.r2 + 1; what = L"Row inserted below. "; undone = L"Undone. The new row is gone."; break;
    case IDM_TAB_COLLEFT: case IDM_TAB_COLRIGHT:
        if (cols >= 63) { Speak(L"A table can have 63 columns at most."); return; }
        if (id == IDM_TAB_COLLEFT) InsertTableColumn(now, g.c1, g.c1, width); else { InsertTableColumn(now, g.c2 + 1, g.c2, width); c = g.c2 + 1; }
        what = id == IDM_TAB_COLLEFT ? L"Column inserted to the left. " : L"Column inserted to the right. ";
        undone = L"Undone. The new column is gone.";
        break;
    case IDM_TAB_DELROW:
        DeleteTableRows(now, g.r1, g.r2);
        what = Capital(RowWords(FromOne(g))) + L" deleted. ";
        undone = L"Undone. " + RowWords(FromOne(g)) + L" is back.";
        r = std::min(r, (int)now.rows.size() - 1);
        break;
    default:
        DeleteTableColumns(now, g.c1, g.c2, width);
        what = Capital(ColumnWords(FromOne(g))) + L" deleted. ";
        undone = L"Undone. " + Capital(ColumnWords(FromOne(g))) + L" is back.";
        c = std::min(c, (int)now.Columns() - 1);
    }
    KeepForUndo(cr.cpMin, undone);
    Block& b = g_doc.blocks[bi];
    b.raw.clear();
    b.runChanges.clear();
    b.paraChanged = false;
    b.dirty = true;
    g_doc.modified = true;
    if (gone) {  // an empty line stays in its place when nothing else is there
        bool alone = g_doc.PageEnd(g_page) - g_doc.PageBegin(g_page) < 2 || (bi + 1 >= (int)g_doc.blocks.size());
        if (alone) b = Block();
        else {
            g_doc.blocks.erase(g_doc.blocks.begin() + bi);
            for (int q = g_page + 1; q < g_doc.PageCount(); ++q) --g_doc.pageStart[q];
        }
        ShowPage(g_page, 0, 0);
        SetCaret(Layout(g_page).blockStart[std::min(bi, g_doc.PageEnd(g_page) - 1) - g_doc.PageBegin(g_page)]);
        SyncTableState();
        UpdateTitle();
        Speak(what + L" " + LineText(CaretLine()));
        return;
    }
    b.t = std::move(now);
    if (g_doc.PageEnd(g_page) - g_doc.PageBegin(g_page) > 1 && PageLines(g_doc, g_page) > std::max(LinesPerPage(g_doc), g_fill.limit)) {
        Spot at{bi, 0};
        FlowPages(g_doc, g_page, std::max(LinesPerPage(g_doc), g_fill.limit), &at);  // a table with more rows takes what follows to the next page
        bi = at.block;
    }
    ShowPage(g_doc.PageOfBlock(bi), 0, 0);
    t = RawText(g_edit);
    p = CellAt(t, Layout(g_page).blockStart[bi - g_doc.PageBegin(g_page)] + 2);
    std::wstring where;
    if (p.table >= 0) {
        cells = TableCells(t, p.table);
        CellRegion at = RegionAt(g_doc.blocks[bi].t, r, c);
        above = 0;
        for (auto& x : cells) if (x.s < Layout(g_page).blockStart[bi - g_doc.PageBegin(g_page)]) above = x.row;
        k = CellNo(cells, at.r1 + 1 + above, at.c1 + 1);
        if (k >= 0) { QuietCaret(cells[k].s); where = RowWords(FromOne(at)) + L", " + ColumnWords(FromOne(at)) + L". " + CellText(t, cells[k]); }
        SyncTableState();
    }
    UpdateTitle();
    Speak(what + where);
}

// ---------------------------------------------------------------- other commands
static void GoToPagePrompt() {
    std::wstring s = std::to_wstring(g_doc.wordPage[g_page]);
    int last = g_doc.wordPage.back();
    if (!Prompt(L"Go to Page", L"Page number (1 to " + std::to_wstring(last) + L"):", s)) return;
    int n = _wtoi(s.c_str());
    if (n < 1 || n > last) { Msg(L"Type a page number from 1 to " + std::to_wstring(last) + L".", MB_ICONWARNING); return; }
    int target = 0;
    for (int p = 0; p < g_doc.PageCount(); ++p) if (g_doc.wordPage[p] <= n) target = p;
    ShowPage(target, 0, 2);
}

static void GoToLinePrompt() {
    LONG lines = (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0);
    std::wstring s = std::to_wstring(CaretLine() + 1);
    if (!Prompt(L"Go to Line", L"Line on this page (1 to " + std::to_wstring(lines) + L"):", s)) return;
    LONG n = _wtol(s.c_str());
    if (n < 1 || n > lines) { Msg(L"Type a line number from 1 to " + std::to_wstring(lines) + L".", MB_ICONWARNING); return; }
    SetCaret((LONG)EditLineIndex(g_edit, n - 1));
    Speak(LineText(n - 1));
}

static void WhereAmI() {
    CommitPage();
    PageLayout L = Layout(g_page);
    int bi = BlockAt(L, Caret());
    std::wstring heading;
    for (int i = bi; i >= 0; --i)
        if (!g_doc.blocks[i].isTable && g_doc.blocks[i].p.heading) { heading = Shorten(g_doc.blocks[i].p.Text(), 200); break; }
    std::wstring s = PageOf(g_page) + L". Line " + std::to_wstring(CaretLine() + 1) + L".";
    if (g_doc.blocks[bi].isTable) {
        CellPos p = CellAt(RawText(g_edit), Caret());
        s += p.table >= 0 ? L" " + TableWords(p) + L". " + CellWords(p) + L"." : L" In a table.";
    }
    if (!heading.empty()) s += L" Heading: " + heading + L".";
    Speak(s);
}

static size_t CountWords(const std::wstring& t) {
    size_t n = 0;
    bool in = false;
    for (wchar_t c : t) {
        bool sp = iswspace(c) || c == L'\v';
        if (sp) in = false;
        else if (!in) { in = true; ++n; }
    }
    return n;
}

static void WordCount() {
    CommitPage();
    Numbers n = ComputeNumbers(g_doc);
    size_t words = 0, chars = 0, paras = 0, tables = 0, headings = 0;
    for (auto& b : g_doc.blocks) {
        if (b.isTable) ++tables;
        else if (b.p.heading) ++headings;
        ForParas(b, [&](const Para& p) {
            std::wstring t = p.Text();
            words += CountWords(t);
            chars += t.size();
            if (p.HasContent()) ++paras;
        });
    }
    size_t fn = 0, en = 0, noteWords = 0;
    for (size_t i = 0; i < g_doc.notes.size(); ++i) {
        if (!n.note[i]) continue;
        (g_doc.notes[i].endnote ? en : fn)++;
        noteWords += CountWords(g_doc.notes[i].Text());
    }
    size_t objs[OK_KINDS] = {};
    for (size_t i = 0; i < g_doc.objs.size(); ++i) if (n.obj[i]) objs[g_doc.objs[i].kind]++;
    std::wstring s = L"Pages: " + std::to_wstring(g_doc.wordPage.back()) + L"\r\nWords: " + std::to_wstring(words) +
                     L"\r\nCharacters with spaces: " + std::to_wstring(chars) + L"\r\nParagraphs: " + std::to_wstring(paras) +
                     L"\r\nHeadings: " + std::to_wstring(headings) + L"\r\nTables: " + std::to_wstring(tables) +
                     L"\r\nFootnotes: " + std::to_wstring(fn) + L"\r\nEndnotes: " + std::to_wstring(en) +
                     L"\r\nWords in notes: " + std::to_wstring(noteWords) + L"\r\nCharts: " + std::to_wstring(objs[OK_CHART]) +
                     L"\r\nPictures: " + std::to_wstring(objs[OK_PICTURE]) + L"\r\nEquations: " + std::to_wstring(objs[OK_EQUATION]) +
                     L"\r\nText boxes: " + std::to_wstring(objs[OK_TEXTBOX]) + L"\r\nComments: " + std::to_wstring(objs[OK_COMMENT]);
    ShowText(L"Word Count", s);
}

// ---------------------------------------------------------------- changes in the file's own XML
static bool Rework(const std::wstring& undone, const std::function<void(wm::Parts&)>& change, bool asNew = false) {
    CommitPage();
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    std::string bytes;
    std::wstring err;
    wm::Parts p;
    Document nd;
    nd.displayFont = g_doc.displayFont;
    int block = BlockAt(Layout(g_page), Caret());
    bool ok = SaveDocxData(g_doc, bytes, err);
    if (ok && (ok = p.Open(std::move(bytes)))) { change(p); ok = LoadDocxData(p.Bytes(), nd, err); }
    SetCursor(old);
    if (!ok) { Msg(L"This could not be done, and nothing was changed. " + err, MB_ICONERROR); return false; }
    if (asNew) { nd.path.clear(); }
    else {
        KeepForUndo(Caret(), undone);
        nd.path = g_doc.path;
        nd.origin = g_doc.origin;
        auto whole = std::make_shared<Document>(std::move(g_doc));
        whole->blocks.clear();
        g_docUndo.back().whole = whole;
    }
    g_doc = std::move(nd);
    g_doc.modified = true;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    if (block >= (int)g_doc.blocks.size() || asNew) block = asNew ? 0 : (int)g_doc.blocks.size() - 1;
    int pg = g_doc.PageOfBlock(block);
    ShowPage(pg, 0, 0);
    if (!asNew) SetCaret(Layout(pg).blockStart[block - g_doc.PageBegin(pg)]);
    UpdateTitle();
    UpdateStatus();
    return true;
}

static void TrackedChanges() {
    CommitPage();
    auto v = wm::TrackedIn(g_doc);
    if (v.empty()) { Speak(L"This document has no tracked changes."); return; }
    std::wstring n = std::to_wstring(v.size()) + (v.size() == 1 ? L" change" : L" changes");
    std::vector<QuickItem> items;
    int here = BlockAt(Layout(g_page), Caret());
    for (auto& t : v) items.push_back({t.Words(), L"", 0});
    items.push_back({L"Accept all " + n + L": the new text stays", L"", 0});
    items.push_back({L"Reject all " + n + L": the old text comes back", L"", 0});
    (void)here;
    int k = QuickPick(g_main, L"Tracked Changes: " + n, L"&Type a part of the text, or press the down arrow. Accept all and Reject all are at the end:", items);
    if (k < 0) return;
    if (k >= (int)v.size()) {
        bool yes = k == (int)v.size();
        if (Rework(L"The tracked changes are back.", [&](wm::Parts& p) { wm::Settle(p, yes, nullptr); })) SpeakAfterDialog((yes ? L"Accepted " : L"Rejected ") + n + L". Ctrl+Z brings them back.");
        return;
    }
    wm::Tracked t = v[k];
    std::vector<QuickItem> what{{L"Go to this place", L"", 0}, {L"Accept this change", L"", 0}, {L"Reject this change", L"", 0}};
    int w = QuickPick(g_main, t.Words(), L"&What to do:", what);
    if (w < 0) return;
    if (w == 0) {
        if (t.block < 0) SpeakAfterDialog(L"It is in a note, or at the top or bottom of the pages."); else GoTo(Target{t.block, nullptr}, Shorten(g_doc.blocks[t.block].First().Text(), 300));
        return;
    }
    if (t.block >= 0) GoTo(Target{t.block, nullptr}, L"");
    if (Rework(L"The tracked change is back.", [&](wm::Parts& p) { wm::Settle(p, w == 1, &t.ids); })) SpeakAfterDialog(w == 1 ? L"Accepted." : L"Rejected.");
}

static void HeaderFooter() {
    CommitPage();
    std::string bytes;
    std::wstring err;
    wm::Parts p;
    if (!SaveDocxData(g_doc, bytes, err) || !p.Open(std::move(bytes))) return;
    auto v = wm::Edges(p);
    std::vector<QuickItem> items;
    for (auto& e : v) {
        std::wstring n = e.header ? L"Header" : L"Footer", t = e.text;
        if (e.type == "first") n += L" of the first page"; else if (e.type == "even") n += L" of even pages"; else n += L" of all pages";
        if (e.section) n += L", section " + std::to_wstring(e.section + 1);
        for (auto& c : t) if (c < 32) c = L' ';
        items.push_back({n + L": " + (t.find_first_not_of(L" ") == std::wstring::npos ? L"empty" : Shorten(t, 200)) + (e.other ? L", also has a picture or a table" : L""), L"", 0});
    }
    int k = QuickPick(g_main, L"Header and Footer", L"&Header at the top or footer at the bottom of each page:", items);
    if (k < 0) return;
    std::wstring t, was;
    for (wchar_t c : v[k].text) { if (c == L'\n') t += L"\r\n"; else t += c; }
    was = t;
    if (!AskLong(v[k].header ? L"Header" : L"Footer", L"&Text. {page} is the number of the page, {pages} how many there are:", t) || t == was) return;
    if (Rework(v[k].header ? L"The old header is back." : L"The old footer is back.", [&](wm::Parts& q) { wm::SetEdge(q, v[k], t); })) SpeakAfterDialog(std::wstring(v[k].header ? L"The header is changed." : L"The footer is changed.") + (OriginFor(g_doc.path) ? L"" : L" This kind of file cannot keep it. Save the document as a Word file, .docx."));
}

// Letters: the document once for each row of an Excel list, with the texts of the row in it.
static std::wstring g_listPath;
static void LettersFromList() {
    CommitPage();
    for (;;) {
        if (g_listPath.empty() || GetFileAttributesW(g_listPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            wchar_t b[MAX_PATH * 4] = L"";
            OPENFILENAMEW o{};
            o.lStructSize = sizeof(o);
            o.hwndOwner = g_main;
            o.lpstrFile = b;
            o.nMaxFile = MAX_PATH * 4;
            o.lpstrTitle = L"The Excel List With the Names";
            o.lpstrFilter = L"Excel lists (*.xlsx;*.xls;*.csv)\0*.xlsx;*.xls;*.xlsm;*.csv\0All files (*.*)\0*.*\0";
            o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
            std::wstring v;
            if (TestInput(v)) wcsncpy(b, v.c_str(), MAX_PATH * 4 - 1); else if (g_autoTest || !FileDialog(&o, false)) return;
            g_listPath = b;
        }
        xl::Workbook w;
        std::wstring err, e = Ext(g_listPath);
        if (!(e == L".csv" || e == L".tsv" ? w.LoadCsv(g_listPath, err) : w.Load(g_listPath, err))) {
            std::wstring p = g_listPath;
            g_listPath.clear();
            if (err != kCancelled) Msg(L"Could not open " + p + L".\n" + err, MB_ICONERROR);
            return;
        }
        int s = std::max(0, w.firstSheet), rows = 0, cols = 0, head = 0;
        w.Extent(s, rows, cols);
        cols = std::min(cols, 500);
        auto cell = [&](int r, int c) { std::wstring t = w.Shown(s, r, c); size_t a = t.find_first_not_of(L" \t\r\n"); return a == std::wstring::npos ? std::wstring() : t.substr(a, t.find_last_not_of(L" \t\r\n") - a + 1); };
        for (int r = 0; r < rows && r < 20; ++r) { int n = 0; for (int c = 0; c < cols; ++c) n += !cell(r, c).empty(); if (n > 1 || (n == 1 && cols == 1)) { head = r; break; } }  // a title may stand above the headings
        std::vector<std::wstring> names;
        for (int c = 0; c < cols; ++c) names.push_back(cell(head, c));
        std::vector<std::vector<std::wstring>> list;
        for (int r = head + 1; r < rows; ++r) {
            if (w.RowHidden(s, r)) continue;
            std::vector<std::wstring> x;
            bool any = false;
            for (int c = 0; c < cols; ++c) { x.push_back(cell(r, c)); any |= !x.back().empty(); }
            if (any) list.push_back(x);
        }
        size_t sl = g_listPath.find_last_of(L"\\/");
        std::wstring file = g_listPath.substr(sl + 1);
        if (list.empty()) { g_listPath.clear(); Msg(file + L" has no list. Its first row needs headings such as Name and Address, and each row under it is one letter.", MB_ICONWARNING); return; }
        auto places = wm::Places(g_doc);
        std::vector<QuickItem> items;
        std::vector<int> what;                // -1 make, -2 another list, else the column
        auto key = [](std::wstring t) { std::wstring o; for (wchar_t c : Lower(t)) if (c != L' ' && c != L'_' && c != 0xA0) o += c; return o; };
        std::wstring missing;
        int fits = 0;
        for (auto& p : places) { bool f = false; for (auto& n : names) f |= key(n) == key(p); if (f) ++fits; else missing += (missing.empty() ? L"" : L", ") + p; }
        if (fits) { items.push_back({L"Make " + std::to_wstring(list.size()) + (list.size() == 1 ? L" letter" : L" letters") + L" now, as a new document", L"", 0}); what.push_back(-1); }
        for (int c = 0; c < cols; ++c) if (!names[c].empty()) { items.push_back({L"Put the place for " + names[c] + L" here, for example " + Shorten(list[0][c], 60), L"", 0}); what.push_back(c); }
        items.push_back({L"Choose another list. Now it is " + file, L"", 0});
        what.push_back(-2);
        int k = QuickPick(g_main, L"Letters From an Excel List", fits ? L"&What to do:" : L"The letter has no places for the texts of the list yet. &Put one at the cursor:", items);
        if (k < 0) return;
        if (what[k] == -2) { g_listPath.clear(); continue; }
        if (what[k] >= 0) {
            std::wstring t = L"\x00AB" + names[what[k]] + L"\x00BB";
            SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)t.c_str());
            SpeakAfterDialog(L"The place for " + names[what[k]] + L" is in the text.");
            return;
        }
        std::wstring v;
        if (!missing.empty() && (TestInput(v) ? v == L"yes" ? IDYES : IDNO : Msg(L"The list has no column for: " + missing + L". These places stay as they are.\n\nMake the letters?", MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON2)) != IDYES) return;
        if (list.size() * std::max<size_t>(1, g_doc.blocks.size()) > 400000) { Msg(L"That would be a document too large to open: " + std::to_wstring(list.size()) + L" letters. Split the list into smaller ones.", MB_ICONWARNING); return; }
        if (!ConfirmDiscard()) return;        // the letter itself stays in its file
        RememberPosition();
        if (Rework(L"", [&](wm::Parts& p) { wm::Letters(p, names, list); }, true)) {
            DropDocUndo();
            GuardSaved(KEPT_WORD);
            g_format = FMT_DOCX;
            SpeakAfterDialog(std::to_wstring(list.size()) + (list.size() == 1 ? L" letter is" : L" letters are") + L" ready in a new document. Each begins on a page of its own. Print it, or save it with a name.");
        }
        return;
    }
}

static void CheckDocument() {
    CommitPage();
    auto v = wm::CheckWords(g_doc);
    size_t t = wm::TrackedIn(g_doc).size();
    if (t) v.push_back({-1, std::to_wstring(t) + (t == 1 ? L" tracked change is" : L" tracked changes are") + L" still open"});
    Numbers n = ComputeNumbers(g_doc);
    size_t c = 0;
    for (size_t i = 0; i < g_doc.objs.size(); ++i) c += n.obj[i] && g_doc.objs[i].kind == OK_COMMENT;
    if (c) v.push_back({-2, std::to_wstring(c) + (c == 1 ? L" comment is" : L" comments are") + L" in the text"});
    if (toc::Range r = toc::Find(g_doc); r.from >= 0) {
        Document copy;  // only what the numbers need
        copy.blocks = g_doc.blocks;
        copy.pageStart = g_doc.pageStart;
        copy.wordPage = g_doc.wordPage;
        int wrong = toc::Number(copy, r);
        if (wrong || toc::Headings(g_doc, r) != r.to - r.from) v.push_back({r.from, L"The table of contents is not up to date. Insert menu, Table of Contents, renews it"});
    }
    if (v.empty()) { Speak(L"Nothing found. The headings follow one another, and pictures and tables are described."); return; }
    std::vector<QuickItem> items;
    for (auto& f : v) items.push_back({f.text + (f.block >= 0 ? L", page " + std::to_wstring(PrintedPage(g_doc.PageOfBlock(f.block))) : L""), L"", 0});
    int k = QuickPick(g_main, L"Check the Document: " + std::to_wstring(v.size()) + (v.size() == 1 ? L" thing" : L" things") + L" to look at", L"&Enter goes there:", items);
    if (k < 0) return;
    if (v[k].block == -1) { TrackedChanges(); return; }
    if (v[k].block == -2) { SetCaret(0); HandleCommand(IDM_NAV_NEXTCOMMENT); return; }
    const Block& b = g_doc.blocks[v[k].block];
    GoTo(Target{v[k].block, nullptr}, b.isTable ? TableText(b) : Shorten(b.p.Text(), 300));
}

static void InsertToc() {
    CommitPage();
    toc::Range old = toc::Find(g_doc);
    int count = toc::Headings(g_doc, old);
    if (!count) { Speak(L"No headings found. Use Heading 1, 2 or 3 from the Format menu first."); return; }
    KeepForUndo(Caret(), old.from >= 0 ? L"The table of contents is as it was." : L"The table of contents is taken out.");
    PartOfStep part;
    Spot here = SpotOf(Caret());
    int at = here.block;
    if (old.from < 0) {
        // before an empty paragraph or one with the cursor at its beginning, else after it
        while (at > 0 && g_doc.blocks[at].p.cont) --at;
        const Block& b = g_doc.blocks[at];
        if (!b.isTable && b.p.HasContent() && (at != here.block || here.off > 0)) for (++at; at < (int)g_doc.blocks.size() && g_doc.blocks[at].p.cont; ++at) {}
    }
    int page = at > 0 && at >= (int)g_doc.blocks.size() ? g_doc.PageCount() - 1 : at > here.block ? g_doc.PageOfBlock(at - 1) : g_doc.PageOfBlock(at);
    toc::Range now = toc::Put(g_doc, at, page, true);
    Spot spot{now.from, 0};
    page = g_doc.PageOfBlock(now.from);
    if (PageLines(g_doc, page) > LinesPerPage(g_doc)) FlowPages(g_doc, page, LinesPerPage(g_doc), &spot);
    toc::Number(g_doc, now);
    g_nums = ComputeNumbers(g_doc);
    ShowSpot(spot);
    UpdateTitle();
    std::wstring n = std::to_wstring(count) + (count == 1 ? L" heading. " : L" headings. ");
    Speak((old.from >= 0 ? L"The table of contents is up to date, with " : L"Table of contents inserted with ") + n + PageOf(g_page) + L".");
}

static void Repaginate(bool speak) {
    CommitPage();
    if (speak) KeepForUndo(Caret(), L"", true);
    Spot spot = SpotOf(Caret());
    Paginate(g_doc, false, &spot);
    ShowSpot(spot);
    if (speak) Speak(L"Repaginated. " + std::to_wstring(g_doc.PageCount()) + L" pages. " + PageOf(g_page) + L".");
}

// ---------------------------------------------------------------- sorting (dictionaries, word lists)
struct SortChoice { int what = 2, order = 0; bool hasSel = false; };  // what: 0 selection, 1 this page, 2 whole document

static INT_PTR CALLBACK SortProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    SortChoice* c = (SortChoice*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        c = (SortChoice*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        for (const wchar_t* t : {L"Selected paragraphs", L"This page", L"Whole document"})
            SendDlgItemMessageW(h, IDC_SORT_WHAT, CB_ADDSTRING, 0, (LPARAM)t);
        for (const wchar_t* t : {L"A to Z (ಅ to ಳ)", L"Z to A (ಳ to ಅ)"})
            SendDlgItemMessageW(h, IDC_SORT_ORDER, CB_ADDSTRING, 0, (LPARAM)t);
        SendDlgItemMessageW(h, IDC_SORT_WHAT, CB_SETCURSEL, c->what, 0);
        SendDlgItemMessageW(h, IDC_SORT_ORDER, CB_SETCURSEL, c->order, 0);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            c->what = (int)SendDlgItemMessageW(h, IDC_SORT_WHAT, CB_GETCURSEL, 0, 0);
            c->order = (int)SendDlgItemMessageW(h, IDC_SORT_ORDER, CB_GETCURSEL, 0, 0);
            if (c->what == 0 && !c->hasSel) {
                MessageBoxW(h, L"Nothing is selected. Select the paragraphs first, or sort this page or the whole document.",
                            L"Sort Paragraphs", MB_ICONWARNING);
                return TRUE;
            }
            EndDialog(h, IDOK);
            return TRUE;
        }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        break;
    }
    return FALSE;
}

static std::wstring LanguageName(const std::wstring& locale) {
    if (locale.empty()) return L"";
    wchar_t buf[80] = L"";
    if (!GetLocaleInfoEx(locale.c_str(), LOCALE_SENGLISHLANGUAGENAME, buf, 80)) return L"";
    return buf;
}

static void SortCommand() {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    SortChoice ch;
    ch.hasSel = cr.cpMin != cr.cpMax;
    ch.what = ch.hasSel && (!g_all.on || g_all.part) ? 0 : 2;
    std::wstring v;
    if (TestInput(v)) {  // self-test: "what,order"
        ch.what = _wtoi(v.c_str());
        ch.order = v.find(L',') != std::wstring::npos ? _wtoi(v.c_str() + v.find(L',') + 1) : 0;
    } else if (g_autoTest) {
        return;
    } else if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_SORT), g_main, SortProc, (LPARAM)&ch) != IDOK) {
        return;
    }
    if (g_all.on && !g_all.part && ch.what == 0) ch.what = 2;  // the selection is the whole document
    LONG caret = g_all.on ? g_all.caret : Caret();
    CommitPage();
    PageLayout L = Layout(g_page);
    int b0 = 0, b1 = (int)g_doc.blocks.size();
    if (ch.what == 0) {
        b0 = BlockAt(L, cr.cpMin);
        b1 = BlockAt(L, cr.cpMax > cr.cpMin ? cr.cpMax - 1 : cr.cpMax) + 1;
        if (g_all.part) { Picked p = PickedPart(); b0 = p.a; b1 = p.textEnd + 1; }
        if (b1 - b0 < 2) { Speak(L"Select two or more paragraphs to sort."); return; }
    } else if (ch.what == 1) {
        b0 = g_doc.PageBegin(g_page);
        b1 = g_doc.PageEnd(g_page);
    }
    KeepForUndo(caret, L"Sort undone.");
    bool joined = AnyParts(g_doc);
    if (joined) {
        Spot from{b0, 0}, to{b1 - 1, 0};
        JoinParts(g_doc, {&from, &to});
        b0 = from.block;
        b1 = to.block + 1;
        SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
        ShowPage(g_doc.PageOfBlock(b0), 0, 0);
        L = Layout(g_page);
    }
    SortResult r = SortParagraphs(g_doc, b0, b1, ch.order == 1);
    std::wstring lang = LanguageName(r.locale);
    std::wstring how = (lang.empty() ? std::wstring() : L" in " + lang + L" order") + (ch.order == 1 ? L", Z to A" : L"");
    if (!r.moved) {
        if (!joined) g_docUndo.pop_back();
        Speak(L"Already in order: " + std::to_wstring(r.sorted) + L" paragraphs" + how + L".");
        return;
    }
    ShowPage(g_page, ch.what == 0 ? L.blockStart[b0 - g_doc.PageBegin(g_page)] : 0, 0);
    UpdateTitle();
    Speak(L"Sorted " + std::to_wstring(r.sorted) + L" paragraphs" + how + L". Ctrl+Z brings back the old order.");
}

static const wchar_t* kKeys =
    L"Quick work, in every window\r\n"
    L"Alt+Q: find a command. Type what you want to do, in English or Kannada, and press Enter\r\n"
    L"Applications key, Shift+F10 or the right mouse button: a menu of what can be done at the cursor: right spellings, cut, copy, paste, look, link, note, table\r\n"
    L"Ctrl+O: open any file (Word, Excel, PowerPoint, PDF, also the old .doc, .xls and .ppt).  Ctrl+Shift+O: recent files\r\n"
    L"F11: the whole document as one text, for reading all of it; Enter there goes to the place.  Alt+F7: spelling\r\n"
    L"F12: save as.  File menu, Lock with a Password: the file opens only with its password\r\n"
    L"\r\nPages\r\n"
    L"Ctrl+Page Down / Ctrl+Page Up: next / previous page\r\n"
    L"Alt+Home / Alt+End: first / last page\r\n"
    L"Ctrl+Shift+G: go to page.  Ctrl+G: go to line on this page\r\n"
    L"Down arrow on the last line: next page (Preferences)\r\n"
    L"When a page is full, writing goes on by itself on the next one\r\n"
    L"Ctrl+Enter: page break.  Backspace at the start of a page removes the page break, or joins the line with the page before\r\n"
    L"\r\nFootnotes, endnotes, charts and tables\r\n"
    L"Ctrl+Shift+F: insert footnote.  Ctrl+Shift+E: insert endnote\r\n"
    L"Ctrl+Shift+C: insert chart (from the table at the cursor, if any).  Ctrl+Shift+T: insert table\r\n"
    L"Ctrl+Shift+P: insert a picture with its description.  Shift+F2: write a comment at the cursor, or change it\r\n"
    L"F8: read the footnote, chart, picture or comment at the cursor\r\n"
    L"Shift+F8: edit it.  Ctrl+F8: list of notes.  Ctrl+Shift+F8: chart data\r\n"
    L"Backspace or Delete next to a marker removes the note or chart (Ctrl+Z brings it back)\r\n"
    L"\r\nMoving around\r\n"
    L"Alt+Shift+F: next footnote or endnote.  Alt+Shift+C: next chart.  Alt+Shift+P: next picture.  Alt+Shift+M: next comment\r\n"
    L"Alt+Shift+T: next table.  Alt+Shift+H: next heading.  Alt+Shift+1, 2, 3: next heading at that level\r\n"
    L"Alt+Down / Alt+Up: next / previous of the same kind as the last Alt+Shift jump\r\n"
    L"In a table: Ctrl+Alt+arrows (or Alt+Shift+arrows) move by cell and say only that cell\r\n"
    L"Table menu: rows above and below, columns left and right, delete a row, a column or the table\r\n"
    L"Ctrl+Shift+J in a table: merge cells across (columns), down (rows) or both, or split a merged cell again\r\n"
    L"Up / Down arrows in a table: the cell above / below in the same column\r\n"
    L"Left / Right arrows: \"blank\" between two cells, then the next cell's text once\r\n"
    L"Left / Right arrows in Indian scripts: move by whole letters and say the whole letter (ಕಾ, ಕ್ಷ)\r\n"
    L"Backspace in Indian scripts: removes the last sign and says only that sign (ಕಾ: ಆ)\r\n"
    L"F7: elements list.  Ctrl+Shift+W: where am I (with the table row and column)\r\n"
    L"Alt+Enter on a link: open it, or go to the place in the document\r\n"
    L"Insert menu, Table of Contents: made from the headings. The same command again renews its page numbers\r\n"
    L"F9: sort paragraphs in alphabetical order (selection, this page or whole document; Ctrl+Z undoes)\r\n"
    L"Ctrl+Home / Ctrl+End: beginning / end of the whole document.  Ctrl+Page Down / Ctrl+Page Up: next / previous page\r\n"
    L"While reading, headings, links, bullets, bold, italic and underlined text are said where they begin and end.\r\n"
    L"  Tools, Preferences can leave out bold, italic and underlined\r\n"
    L"\r\nSelect\r\n"
    L"Shift with the arrows, Page Down, Ctrl+End and the like: also over the edge of a page. What is done then is done on all of those pages\r\n"
    L"Ctrl+A: select this page only (T) or all pages (A). With all pages selected, copy, cut, delete, paste,\r\n"
    L"  typing, format and sort act on every page; Ctrl+Z brings back\r\n"
    L"\r\nFormat\r\n"
    L"Ctrl+B, I, U: bold, italic, underline.  Ctrl+D: font\r\n"
    L"Ctrl+0: normal text.  Ctrl+1 to Ctrl+6: headings\r\n"
    L"Ctrl+L, E, R, J: align left, center, right, justify\r\n"
    L"Ctrl+Shift+L: bullets.  Ctrl+Shift+N: numbering.  Ctrl+M / Ctrl+Shift+M: indent\r\n"
    L"Ctrl+Shift+> / Ctrl+Shift+<: larger / smaller font.  Ctrl+] / Ctrl+[: one point larger / smaller\r\n"
    L"Ctrl+= / Ctrl+Shift+=: subscript / superscript\r\n"
    L"\r\nFiles\r\n"
    L"Ctrl+N new, Ctrl+O open, Ctrl+S save, Ctrl+Shift+S save as, Ctrl+P print. Page Setup is in the File menu\r\n"
    L"Ctrl+F find, F3 / Shift+F3 find next / previous, Ctrl+H replace\r\n"
    L"Excel, PowerPoint and PDF files have programs of their own: Sheet, Slide and PDF, in the Start menu under Accessible Office\r\n"
    L"Tools menu: tracked changes, letters from an Excel list, check the document.  Insert menu: header and footer\r\n"
    L"File menu, Save As PDF: this document as a PDF file\r\n";

// Commands that act on all pages, or do nothing to the selection. Any other command (jumps,
// inserting a footnote, a table, a page break ...) goes on from where the caret was before
// Ctrl+A, so that inserting never takes the pages away.
static bool KeepsAllPages(int id) {
    return (id >= IDM_FMT_FONT && id <= IDM_FMT_MINUS1) || (id >= IDM_VIEW_STATUS && id <= IDM_VIEW_ZOOMRESET) ||
           (id >= IDM_FILE_NEW && id <= IDM_FILE_SAVEAS) || id == IDM_PDF_SAVE || (id >= IDM_EDIT_UNDO && id <= IDM_EDIT_SELALL) ||
           id == IDM_TOOLS_SORT || id == IDM_TOOLS_WORDCOUNT || id == IDG_COMMANDS || id == IDM_HELP_KEYS || id == IDM_HELP_ABOUT || id == IDM_HELP_CHECK || id == IDM_HELP_GUIDE;
}

// Installed from the Microsoft Store: Windows runs the program from a package.
bool FromStore() {
    typedef LONG(WINAPI * Name)(UINT32*, PWSTR);
    UINT32 n = 0;
    Name name = (Name)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentPackageFullName");
    return name && name(&n, nullptr) == ERROR_INSUFFICIENT_BUFFER;
}

// Instruction.txt, next to the program. In a Store package nobody can open that folder.
static void ShowGuide() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring dir(exe);
    std::string raw;
    if (!ReadWhole(dir.substr(0, dir.find_last_of(L"\\/") + 1) + L"Instruction.txt", raw)) { Msg(L"The user guide, Instruction.txt, is not in the folder of the program.", MB_ICONWARNING); return; }
    std::wstring out;
    for (wchar_t c : Utf8ToWide(raw)) {
        if (c == L'\r' || c == 0xFEFF) continue;
        if (c == L'\n') out += L'\r';
        out += c;
    }
    ShowText(L"User Guide", out);
}

void ShowAbout(HWND owner) {
    static const wchar_t* what[] = {
        L"Word documents, also very large ones, page by page, with footnotes, endnotes and charts you can read and edit.",
        L"Excel workbooks, with formulas you choose from a list.",
        L"PowerPoint presentations, with slides, objects and texts you reach with the arrow keys.",
        L"PDF files read as text, page after page."};
    Msg(AppTitle(ThisApp()) + L" " APP_VERSION_W L"\n" + what[ThisApp()] + L"\n\nAccessible Office: Doc, Sheet, Slide and PDF, four programs for screen reader users.",
        MB_ICONINFORMATION, owner);
}

static int g_showHow = SW_SHOWNA;
void ShowWordWindow() {
    ComeForward(g_main, g_showHow);
    SetFocus(g_edit);
}

// The window of Sheet, Slide or PDF is closed. In these programs the window of Doc is there too, for messages and
// dialogs without a window, but never seen; it ends with them.
void WindowClosed() {
    if (g_autoTest) return;
    SaveSettings();
    DestroyWindow(g_main);
}

static void SwitchEditor();

// The whole document as one text (F11). Enter goes to the paragraph.
void WordReadText() {
    CommitPage();
    std::wstring t;
    std::vector<ReadPlace> at;
    Numbers n = ComputeNumbers(g_doc);
    int here = BlockAt(Layout(g_page), Caret());
    size_t start = 0;
    for (int b = 0; b < (int)g_doc.blocks.size(); ++b) {
        const Block& k = g_doc.blocks[b];
        if (b <= here) start = t.size();
        at.push_back({t.size(), b, 0});
        if (!k.isTable) {  // with the words that a screen reader has no other way to know here
            std::wstring x = PlainBlockText(g_doc, k, n);
            size_t from = 0;
            for (size_t i = 0; i < k.p.runs.size(); ++i) {
                if (k.p.runs[i].link.empty()) continue;
                std::wstring w = k.p.runs[i].text;
                while (i + 1 < k.p.runs.size() && k.p.runs[i + 1].link == k.p.runs[i].link) w += k.p.runs[++i].text;
                size_t f = w.empty() ? std::wstring::npos : x.find(w, from);
                if (f == std::wstring::npos) continue;
                x.insert(f + w.size(), L" (link)");
                from = f + w.size() + 7;
            }
            t += (k.p.heading ? L"Heading level " + std::to_wstring(k.p.heading) + L": " : L"") + x + L"\r\n";
            continue;
        }
        t += L"Table, " + std::to_wstring(k.t.rows.size()) + L" rows.\r\n";
        std::wstring x = PlainBlockText(g_doc, k, n);
        for (wchar_t c : x) if (c == L'\t') t += L" | "; else t += c;
        t += L"\r\n";
    }
    std::wstring clean;                       // an edit box wants \r\n; no signs of its own for objects
    clean.reserve(t.size());
    size_t k = 0;
    for (size_t i = 0; i <= t.size(); ++i) {
        while (k < at.size() && at[k].at == i) { if (start == i) start = clean.size(); at[k++].at = clean.size(); }
        if (i == t.size()) break;
        if (t[i] == L'\v') clean += L"\r\n"; else clean += t[i] < 32 && t[i] != L'\r' && t[i] != L'\n' && t[i] != L'\t' ? L' ' : t[i];
    }
    int p = ReadWholeText(g_main, L"The Whole Text", clean, at, std::min(start, clean.size()));
    if (p >= 0 && at[p].a < (int)g_doc.blocks.size()) {
        const Block& b = g_doc.blocks[at[p].a];
        GoTo(Target{at[p].a, nullptr}, b.isTable ? TableText(b) : Shorten(b.p.Text(), 300));
    }
}

void WordSpelling() {
    CommitPage();
    int first = g_page;
    std::wstring t = EditorSearchText();
    LONG c = Caret();
    while (c > 0 && c <= (LONG)t.size() && !iswspace(t[c - 1])) --c;
    SpellDoc d;
    // from the cursor to the end, then from the beginning to the cursor
    d.parts = [&] { return g_doc.PageCount() + (c > 0); };
    auto page = [&](int i) { int n = g_doc.PageCount(); return first + i < n ? first + i : std::min(first + i - n, n - 1); };
    d.look = [&](int i) { return PageSearchText(page(i)); };
    auto to = [&](int i) { if (g_page != page(i)) ShowPage(page(i), 0, 0); };
    d.get = [&](int i) { to(i); return SpellPart{EditorSearchText(), i ? 0 : (size_t)c, i && page(i) == first ? (size_t)c : (size_t)-1}; };
    d.show = [&](int i, size_t a, size_t b) { to(i); Select((LONG)a, (LONG)b); };
    d.change = [&](int i, size_t a, size_t b, const std::wstring& with) {
        to(i);
        Select((LONG)a, (LONG)b);
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)with.c_str());
        return EditorSearchText().compare(a, with.size(), with) == 0;
    };
    std::wstring say = CheckSpelling(g_main, d);
    UpdateStatus();
    SpeakAfterDialog(say);
}

bool GetSetting(const wchar_t* key, bool usual) { return g_autoTest ? usual : IniGet(L"General", key, usual ? L"1" : L"0") == L"1"; }
void PutSetting(const wchar_t* key, bool on) { if (!g_autoTest) IniSet(L"General", key, on ? L"1" : L"0"); }
std::vector<std::wstring> RecentFiles() { return g_set.recent; }
void OpenRecent(const std::wstring& path) {
    if (AppFor(path) != APP_DOC || !OwnFile(path)) OpenPath(path, false);
    else if (ConfirmDiscard()) { RememberPosition(); OpenPath(path, false); }
}
void PasswordChanged(QuickWindow w) {
    if (w == QW_SHEET) g_wb.modified = true; else if (w == QW_SLIDES) g_deck.NeedsSaving(); else { g_doc.modified = true; UpdateStatus(); }
}
Origin* OriginOf(QuickWindow w) {
    if (w == QW_SHEET) return OriginFor(g_wb.path) ? &g_wb.origin : nullptr;
    if (w == QW_SLIDES) return &g_deck.origin;
    return w == QW_WORD && OriginFor(g_doc.path) ? &g_doc.origin : nullptr;
}

void HandleCommand(int id) {
    if (g_all.on && !KeepsAllPages(id)) EndAllPages(true);
    if (QuickCommand(QW_WORD, g_main, id)) return;
    if (id >= IDM_FILE_RECENT && id < IDM_FILE_RECENT + 9) {
        size_t i = id - IDM_FILE_RECENT;
        if (i < g_set.recent.size()) OpenRecent(std::wstring(g_set.recent[i]));
        return;
    }
    if (g_fill.over && id >= IDM_NAV_NEXTPAGE && id <= IDM_NAV_PREVKIND) SettlePage();
    if (id >= IDM_FMT_H1 && id <= IDM_FMT_H6) { ApplyHeading(id - IDM_FMT_H1 + 1); return; }
    switch (id) {
    case IDM_FILE_NEW:
        if (ConfirmDiscard()) { RememberPosition(); ResetDocument(); Speak(L"New document."); }
        break;
    case IDM_FILE_OPEN: {
        std::wstring p;
        if (AskPath(p, false)) OpenRecent(p);
        break;
    }
    case IDM_FILE_SAVE: SaveDocument(false); break;
    case IDM_FILE_SAVEAS: SaveDocument(true); break;
    case IDM_PDF_SAVE: { CommitPage(); std::wstring said = SaveDocumentAsPdf(); if (!said.empty()) SpeakAfterDialog(said); break; }
    case IDM_FILE_PRINT:
        CommitPage();
        StartPrint(g_main, WordJob(g_doc, g_opt));
        break;
    case IDM_FILE_PAGESETUP:
        CommitPage();
        KeepForUndo(Caret(), L"Undone. The page setup is as before.");
        if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_PAGESETUP), g_main, PageSetupProc, 0) != IDOK) g_docUndo.pop_back();
        else {
            g_doc.modified = true;
            Repaginate(false);
            Speak(L"Page setup changed. " + std::to_wstring(g_doc.PageCount()) + L" pages.");
        }
        break;
    case IDM_FILE_EXIT: PostMessageW(g_main, WM_CLOSE, 0, 0); break;

    case IDM_EDIT_UNDO:
        FlushBackspace();
        Undo();
        break;
    case IDM_EDIT_REDO: Redo(); break;
    case IDM_EDIT_CUT: SendMessageW(g_edit, WM_CUT, 0, 0); break;
    case IDM_EDIT_COPY: SendMessageW(g_edit, WM_COPY, 0, 0); break;
    case IDM_EDIT_PASTE: SendMessageW(g_edit, WM_PASTE, 0, 0); break;
    case IDM_EDIT_PASTEPLAIN: {
        if (!OpenClipboard(g_main)) break;
        HANDLE hd = GetClipboardData(CF_UNICODETEXT);
        std::wstring text;
        if (hd) {
            const wchar_t* p = (const wchar_t*)GlobalLock(hd);
            if (p) { text = p; GlobalUnlock(hd); }
        }
        CloseClipboard();
        std::wstring fixed;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n') continue;
            fixed += text[i] == L'\n' ? L'\r' : text[i];
        }
        if (g_all.on) {
            if (fixed.empty()) break;
            ReplaceAllPages();
        }
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)fixed.c_str());
        break;
    }
    case IDM_EDIT_SELALL: SelectAllCommand(); break;
    case IDM_EDIT_FIND: {
        std::wstring v;
        if (TestInput(v)) { g_findWhat = v; FindNext(false); break; }
        DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_FIND), g_main, FindProc, 0);
        break;
    }
    case IDM_EDIT_REPLACE: {
        std::wstring a, b;
        if (TestInput(a) && TestInput(b)) {
            g_findWhat = a;
            g_replWith = b;
            int n = ReplaceAll();
            Speak(std::to_wstring(n) + L" replaced.");
            break;
        }
        DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_FIND), g_main, FindProc, 1);
        break;
    }
    case IDM_EDIT_FINDNEXT: FindNext(false); break;
    case IDM_EDIT_FINDPREV: FindNext(true); break;
    case IDM_EDIT_GOTOLINE: GoToLinePrompt(); break;

    case IDM_VIEW_STATUS: {
        g_statusVisible = !g_statusVisible;
        CheckMenuItem(GetMenu(g_main), IDM_VIEW_STATUS, g_statusVisible ? MF_CHECKED : MF_UNCHECKED);
        RECT rc;
        GetClientRect(g_main, &rc);
        SendMessageW(g_main, WM_SIZE, 0, MAKELPARAM(rc.right, rc.bottom));
        SaveSettings();
        break;
    }
    case IDM_VIEW_ZOOMIN:
    case IDM_VIEW_ZOOMOUT:
    case IDM_VIEW_ZOOMRESET:
        g_zoom = id == IDM_VIEW_ZOOMRESET ? 100 : std::max(50, std::min(400, g_zoom + (id == IDM_VIEW_ZOOMIN ? 25 : -25)));
        SendMessageW(g_edit, EM_SETZOOM, g_zoom, 100);
        Speak(L"Zoom " + std::to_wstring(g_zoom) + L" percent");
        break;

    case IDM_INS_FOOTNOTE: InsertNote(false); break;
    case IDM_INS_ENDNOTE: InsertNote(true); break;
    case IDM_INS_CHART: InsertChart(); break;
    case IDM_INS_PICTURE: InsertPicture(); break;
    case IDM_INS_COMMENT: InsertComment(); break;
    case IDM_INS_TABLE: InsertTable(); break;
    case IDM_INS_LINK: InsertLink(); break;
    case IDM_INS_PAGEBREAK: InsertPageBreak(); break;
    case IDM_INS_DATETIME: {
        wchar_t d[128] = L"", t[64] = L"";
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_LONGDATE, nullptr, nullptr, d, 128, nullptr);
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr, t, 64);
        std::wstring s = std::wstring(d) + L" " + t;
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)s.c_str());
        Speak(s);
        break;
    }
    case IDM_INS_TOC: InsertToc(); break;

    case IDM_FMT_FONT: ChooseFontDlg(); break;
    case IDM_FMT_BOLD: ToggleEffect(CFM_BOLD, CFE_BOLD, L"Bold"); break;
    case IDM_FMT_ITALIC: ToggleEffect(CFM_ITALIC, CFE_ITALIC, L"Italic"); break;
    case IDM_FMT_UNDERLINE: ToggleEffect(CFM_UNDERLINE, CFE_UNDERLINE, L"Underline"); break;
    case IDM_FMT_STRIKE: ToggleEffect(CFM_STRIKEOUT, CFE_STRIKEOUT, L"Strikethrough"); break;
    case IDM_FMT_SUPER: ToggleEffect(CFM_SUPERSCRIPT, CFE_SUPERSCRIPT, L"Superscript"); break;
    case IDM_FMT_SUB: ToggleEffect(CFM_SUBSCRIPT, CFE_SUBSCRIPT, L"Subscript"); break;
    case IDM_FMT_LARGER: ChangeFontSize(1); break;
    case IDM_FMT_SMALLER: ChangeFontSize(-1); break;
    case IDM_FMT_PLUS1: ChangeFontSize(2); break;
    case IDM_FMT_MINUS1: ChangeFontSize(-2); break;
    case IDM_TAB_ROWABOVE: case IDM_TAB_ROWBELOW: case IDM_TAB_COLLEFT: case IDM_TAB_COLRIGHT:
    case IDM_TAB_DELROW: case IDM_TAB_DELCOL: case IDM_TAB_DELETE: TableCommand(id); break;
    case IDM_FMT_MERGE: MergeCells(false); break;
    case IDM_FMT_SPLIT: MergeCells(true); break;
    case IDM_FMT_NORMAL: ApplyHeading(0); break;
    case IDM_FMT_ALIGN_L: SetAlign(PFA_LEFT, L"Left"); break;
    case IDM_FMT_ALIGN_C: SetAlign(PFA_CENTER, L"Centered"); break;
    case IDM_FMT_ALIGN_R: SetAlign(PFA_RIGHT, L"Right"); break;
    case IDM_FMT_ALIGN_J: SetAlign(PFA_JUSTIFY, L"Justified"); break;
    case IDM_FMT_BULLETS: ToggleList(PFN_BULLET); break;
    case IDM_FMT_NUMBERING: ToggleList(PFN_ARABIC); break;
    case IDM_FMT_INDENT: Indent(1); break;
    case IDM_FMT_OUTDENT: Indent(-1); break;
    case IDM_FMT_LS_1: LineSpacing(0, L"single"); break;
    case IDM_FMT_LS_115: LineSpacing(23, L"1.15"); break;
    case IDM_FMT_LS_15: LineSpacing(30, L"1.5"); break;
    case IDM_FMT_LS_2: LineSpacing(40, L"double"); break;

    case IDM_REF_READ: ReadMarker(); break;
    case IDM_REF_EDIT: EditMarker(); break;
    case IDM_REF_LIST: ShowList(true); break;
    case IDM_REF_CHARTDATA: ShowChartData(); break;
    case IDM_REF_DELETE: DeleteMarker(); break;
    case IDM_REF_OPENLINK: OpenLink(false); break;
    case IDM_REF_COPYLINK: OpenLink(true); break;
    case IDM_REF_OPTIONS:
        CommitPage();
        if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NOTEOPTS), g_main, NoteOptsProc, 0) == IDOK) {
            g_doc.modified = true;
            ShowPage(g_page, Caret(), 0);
            Speak(L"Footnote options changed.");
        }
        break;
    case IDM_REF_TOENDNOTES: ConvertNotes(true); break;
    case IDM_REF_TOFOOTNOTES: ConvertNotes(false); break;

    case IDM_NAV_NEXTPAGE:
        if (g_page + 1 < g_doc.PageCount()) ShowPage(g_page + 1, 0, 2);
        else {
            SetCaret(-1);
            UpdateStatus();
            bool any;
            Speak(L"Last page, the end of the document. " + LineWithFormat(false, any));
        }
        break;
    case IDM_NAV_PREVPAGE:
        if (g_page > 0) ShowPage(g_page - 1, 0, 2);
        else {
            SetCaret(0);
            UpdateStatus();
            bool any;
            Speak(L"First page, the beginning of the document. " + LineWithFormat(true, any));
        }
        break;
    case IDM_NAV_FIRSTPAGE: ShowPage(0, 0, 2); break;
    case IDM_NAV_LASTPAGE: ShowPage(g_doc.PageCount() - 1, 0, 2); break;
    case IDM_NAV_GOTOPAGE: GoToPagePrompt(); break;
    case IDM_NAV_NEXTHEAD:
    case IDM_NAV_PREVHEAD:
    case IDM_NAV_HEAD1:
    case IDM_NAV_HEAD2:
    case IDM_NAV_HEAD3: {
        int level = id >= IDM_NAV_HEAD1 ? id - IDM_NAV_HEAD1 + 1 : 0;
        g_navKind = id == IDM_NAV_PREVHEAD ? IDM_NAV_NEXTHEAD : id;
        NextBlock(g_navBack || id == IDM_NAV_PREVHEAD,
                  [level](const Block& b) { return !b.isTable && b.p.heading && (!level || b.p.heading == level); },
                  HeadingText, level ? L"No more headings at this level." : L"No more headings.");
        break;
    }
    case IDM_NAV_NEXTTABLE:
    case IDM_NAV_PREVTABLE:
        g_navKind = IDM_NAV_NEXTTABLE;
        NextBlock(g_navBack || id == IDM_NAV_PREVTABLE, [](const Block& b) { return b.isTable; }, TableText, L"No more tables.");
        break;
    case IDM_NAV_CELLRIGHT: TableMove(0, 1); break;
    case IDM_NAV_CELLLEFT: TableMove(0, -1); break;
    case IDM_NAV_CELLDOWN: TableMove(1, 0); break;
    case IDM_NAV_CELLUP: TableMove(-1, 0); break;
    case IDM_NAV_NEXTNOTE:
    case IDM_NAV_PREVNOTE:
        g_navKind = IDM_NAV_NEXTNOTE;
        NextRun(g_navBack || id == IDM_NAV_PREVNOTE, [](const Run& r) { return r.kind == RK_NOTE && r.ref >= 0; },
                [](const Run& r) { return NoteSpeech(r.ref); }, L"No more notes.");
        break;
    case IDM_NAV_NEXTCHART:
    case IDM_NAV_PREVCHART:
        g_navKind = IDM_NAV_NEXTCHART;
        NextRun(g_navBack || id == IDM_NAV_PREVCHART,
                [](const Run& r) { return r.kind == RK_OBJECT && r.ref >= 0 && g_doc.objs[r.ref].kind == OK_CHART; },
                [](const Run& r) { return ObjSpeech(r.ref); }, L"No more charts.");
        break;
    case IDM_NAV_NEXTPIC:
    case IDM_NAV_PREVPIC:
        g_navKind = IDM_NAV_NEXTPIC;
        NextRun(g_navBack || id == IDM_NAV_PREVPIC,
                [](const Run& r) { return r.kind == RK_OBJECT && r.ref >= 0 && g_doc.objs[r.ref].kind == OK_PICTURE; },
                [](const Run& r) { return ObjSpeech(r.ref); }, L"No more pictures.");
        break;
    case IDM_NAV_NEXTCOMMENT:
    case IDM_NAV_PREVCOMMENT:
        g_navKind = IDM_NAV_NEXTCOMMENT;
        NextRun(g_navBack || id == IDM_NAV_PREVCOMMENT,
                [](const Run& r) { return r.kind == RK_OBJECT && r.ref >= 0 && g_doc.objs[r.ref].kind == OK_COMMENT; },
                [](const Run& r) { return ObjSpeech(r.ref); }, L"No more comments.");
        break;
    case IDM_NAV_NEXTKIND:
    case IDM_NAV_PREVKIND:
        g_navBack = id == IDM_NAV_PREVKIND;
        HandleCommand(g_navKind);
        g_navBack = false;
        break;
    case IDM_NAV_ELEMENTS: ShowList(false); break;
    case IDM_NAV_WHERE: WhereAmI(); break;

    case IDM_TOOLS_WORDCOUNT: WordCount(); break;
    case IDM_TOOLS_CHANGES: TrackedChanges(); break;
    case IDM_TOOLS_LETTERS: LettersFromList(); break;
    case IDM_TOOLS_CHECKDOC: CheckDocument(); break;
    case IDM_INS_EDGES: HeaderFooter(); break;
    case IDM_TOOLS_REPAGINATE: Repaginate(true); break;
    case IDM_TOOLS_SORT: SortCommand(); break;
    case IDM_TOOLS_PREFS:
        if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_PREFS), g_main, PrefsProc, 0) == IDOK) {
            CommitPage();
            g_opt.font = g_set.font;
            g_opt.halfPts = g_set.size * 2;
            g_doc.displayFont = g_set.font;
            SaveSettings();
            if (g_set.ownEditor != IsOwnEditor(g_edit)) SwitchEditor();
            ShowPage(g_page, Caret(), 0);
            Speak(L"Preferences saved.");
        }
        break;
    case IDM_HELP_KEYS: ShowText(L"Keyboard Shortcuts", kKeys); break;
    case IDM_HELP_GUIDE: ShowGuide(); break;
    case IDM_HELP_CHECK: ShowText(L"Accessible Office on This Computer", GuardReport()); break;
    case IDM_HELP_ABOUT: ShowAbout(g_main); break;
    }
    UpdateStatus();
    UpdateTitle();
}

// ---------------------------------------------------------------- editor subclass
static bool MarkerRangeAt(LONG pos, bool before, LONG& a, LONG& b) {
    PageLayout L = Layout(g_page);
    if (EditorModified()) {
        // the layout may be out of date; find the marker by its text
        std::wstring t = RawText(g_edit);
        LONG p = before ? pos - 1 : pos;
        if (p < 0 || p >= (LONG)t.size()) return false;
        if ((before && t[p] != L']') || (!before && t[p] != L'[')) return false;
        LONG open = p, close = p;
        if (before) { while (open > 0 && t[open] != L'[') --open; }
        else { while (close + 1 < (LONG)t.size() && t[close] != L']') ++close; }
        std::wstring tok = t.substr(open, close - open + 1);
        for (auto& m : g_map.markers) if (m.text == tok) { a = open; b = close + 1; return true; }
        return false;
    }
    for (auto& rp : L.runs) {
        if (before && pos == rp.start + rp.len) { a = rp.start; b = pos; return true; }
        if (!before && pos == rp.start) { a = pos; b = rp.start + rp.len; return true; }
    }
    return false;
}

// Backspace at the top of a page that begins only because the one before was full, and Delete at the end of such a page.
static bool JoinSoft(bool back) {
    Document& d = g_doc;
    int p = back ? g_page - 1 : g_page, b = d.PageBegin(p + 1), a = b - 1;
    if (d.blocks[a].isTable || d.blocks[b].isTable) {
        Speak(back ? L"Top of " + PageWord(g_page) + L"." : L"End of " + PageWord(g_page) + L".");
        return true;
    }
    CommitPage();
    b = d.PageBegin(p + 1);
    a = b - 1;
    double limit = std::max(LinesPerPage(d), PageLines(d, p));
    KeepForUndo(Caret(), L"Undone. " + PageWord(g_page));
    bool cont = d.blocks[b].p.cont;
    LONG len = 0;
    if (cont || d.blocks[a].p.HasContent()) len = JoinShared(p);
    else {
        bool was = d.blocks[a].p.cont;
        d.blocks.erase(d.blocks.begin() + a);  // an empty line goes, the text keeps its own look
        d.blocks[a].p.cont = was;
        if (was) d.blocks[a].dirty = true;
        for (int q = p + 2; q < d.PageCount(); ++q) --d.pageStart[q];
        if (d.PageBegin(p + 1) >= d.PageEnd(p + 1)) { d.pageStart.erase(d.pageStart.begin() + p + 1); d.wordPage.erase(d.wordPage.begin() + p + 1); }
    }
    d.modified = true;
    ShowSpot({a, len}, limit);
    if (back) Speak(PageWord(g_page));
    if (cont && len) SendMessageW(g_edit, WM_KEYDOWN, back ? VK_BACK : VK_DELETE, 1);  // no paragraph mark was there: a letter goes
    return true;
}

static bool JoinWithPreviousPage() {
    Document& d = g_doc;
    if (g_page == 0) return false;
    int first = d.PageBegin(g_page);
    bool hard = (!d.blocks[first].isTable && d.blocks[first].p.brBefore) ||
                (!d.blocks[first - 1].isTable && (d.blocks[first - 1].p.brAfter));
    if (!hard) return JoinSoft(true);
    CommitPage();
    KeepForUndo(Caret(), L"Undone. The page break is back.");
    if (!d.blocks[first].isTable) { d.blocks[first].p.brBefore = false; d.blocks[first].dirty = true; }
    if (!d.blocks[first - 1].isTable) { d.blocks[first - 1].p.brAfter = false; d.blocks[first - 1].dirty = true; }
    d.pageStart.erase(d.pageStart.begin() + g_page);
    d.wordPage.erase(d.wordPage.begin() + g_page);
    d.modified = true;
    Spot spot{first, 0};
    FlowPages(d, g_page - 1, LinesPerPage(d), &spot);  // what has no room there stays on a page of its own
    ShowSpot(spot);
    Speak(L"Page break removed. " + PageWord(g_page));
    return true;
}

// ---------------------------------------------------------------- whole letters
// In Indian scripts one letter as read is often several code points: a consonant
// with its vowel sign (ಕಾ), a conjunct (ಕ್ಷ, ನ್ನ). The editor moves the caret over
// whole letters, but the screen reader reads only the first code point (ಕ for ಕಾ).
// So Left and Right move by whole letters here, and a letter of more than one code
// point is spoken whole, replacing the screen reader's reading.

bool SaysFormat() { return g_set.sayFormat; }
void SayFormat(bool on) { g_set.sayFormat = on; }

bool PlainLetter(wchar_t c) { return c >= 32 && c != 0x7F && (c < 0xFFF0 || c > 0xFFFD); }

static LONG TextLength() {
    GETTEXTLENGTHEX gl{GTL_NUMCHARS | GTL_PRECISE, 1200};
    return (LONG)SendMessageW(g_edit, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
}

// Text [a, b) of the page, at its own offsets in a string of length b (the part
// before a is left blank): each key reads only a few letters, not the whole page.
static std::wstring TextAround(LONG a, LONG b) {
    std::wstring t(std::max<LONG>(b, 0), L' ');
    if (b <= a) return t;
    std::wstring buf(b - a + 1, L'\0');
    TEXTRANGEW tr{{a, b}, &buf[0]};
    LONG got = (LONG)SendMessageW(g_edit, EM_GETTEXTRANGE, 0, (LPARAM)&tr);
    for (LONG i = 0; i < got && a + i < b; ++i) t[a + i] = buf[i];
    return t;
}

// Left / Right arrow without Shift, Ctrl or Alt. Returns false when the key is left to the editor.
static bool LetterArrow(bool right) {
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (cr.cpMin != cr.cpMax) return false;
    LONG n = TextLength(), c = cr.cpMax;
    if (right ? c >= n : c <= 0) return false;
    LONG a = std::max<LONG>(0, c - 40), b = std::min<LONG>(n, c + 40);
    std::wstring t = TextAround(a, b);
    std::vector<char> st = LetterStops(t, a, b);
    auto isStop = [&](LONG p) { return p <= a || p >= b || st[p - a]; };
    LONG nc = c;
    if (right) { do ++nc; while (nc < b && !isStop(nc)); }
    else { do --nc; while (nc > a && !isStop(nc)); }
    LONG end = nc;  // end of the letter at the new caret
    if (end < n) { do ++end; while (end < b && !isStop(end)); }
    for (LONG i = std::min(c, nc); i < std::max(c, end); ++i)
        if (!PlainLetter(t[i])) return false;  // line ends, table marks: the editor knows best
    bool whole = end - nc > 1;
    if (!whole && (nc - c == 1 || c - nc == 1)) return false;
    CHARRANGE ncr{nc, nc};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&ncr);
    SendMessageW(g_edit, EM_SCROLLCARET, 0, 0);
    if (whole && !g_tomHidden) Speak(t.substr(nc, end - nc));
    return true;
}

// A sign said so that it can be heard alone: a vowel sign as its vowel (ಾ as ಆ,
// ि as इ), anusvara and visarga after ಅ (ಅಂ, ಅಃ), the virama as "halant".
// The Indian script blocks (U+0900 to U+0DFF) share one layout, 0x80 each.
std::wstring SignWord(wchar_t c) {
    if (c < 0x0900 || c > 0x0DFF) return std::wstring(1, c);
    int off = c & 0x7F;
    wchar_t base = (wchar_t)(c - off);
    if (off >= 0x3E && off <= 0x4C && off != 0x44) return std::wstring(1, (wchar_t)(base + off - 0x38));
    if (off == 0x44) return std::wstring(1, (wchar_t)(base + 0x60));  // vocalic RR
    if (off == 0x62) return std::wstring(1, (wchar_t)(base + 0x0C));  // vocalic L
    if (off == 0x63) return std::wstring(1, (wchar_t)(base + 0x61));  // vocalic LL
    if (off >= 0x01 && off <= 0x03) return std::wstring{(wchar_t)(base + 0x05), c};
    if (off == 0x4D) return L"halant";
    if (off == 0x3C) return L"nukta";
    return std::wstring(1, c);
}

// Backspace inside a letter of several code points (ಕಾ, ರ್ಯ): the editor removes
// only the last code point, as Word does, so a vowel sign can be corrected
// without typing the consonant again. The screen reader's reading of a lone
// sign is hard to hear, so the app says only the removed sign, as its vowel:
// "ಆ" for ಕಾ, "ಯ" for ರ್ಯ.
// When NVDA reads whole letters itself (g_tomHidden), it would say the whole
// letter (ಕಾ) as removed before the app says "ಆ". NVDA says nothing when the caret
// has not moved before its caret timeout, so the sign is removed just after it.
// Returns false when the key is left to the editor alone.
static const UINT_PTR kBackspaceTimer = 0xB5;
static struct { bool on = false; LONG c = 0; LPARAM l = 0; std::wstring say; } g_bs;

bool BackspaceWaiting() { return g_bs.on; }

void FlushBackspace() {
    if (!g_bs.on) return;
    g_bs.on = false;
    KillTimer(g_edit, kBackspaceTimer);
    if (Caret() != g_bs.c) return;
    TextMayChange change(g_edit);
    CallWindowProcW(g_editProc, g_edit, WM_KEYDOWN, VK_BACK, g_bs.l);
    if (Caret() == g_bs.c - 1) Speak(g_bs.say);
}

// NVDA's caret timeout (Advanced settings, 100 ms unless changed) and a little more.
UINT BackspaceWait() {
    static UINT ms = 0;
    if (!ms) {
        wchar_t buf[MAX_PATH], val[32];
        ms = 100;
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, buf))) {
            std::wstring ini = std::wstring(buf) + L"\\nvda\\nvda.ini";
            GetPrivateProfileStringW(L"editableText", L"caretMoveTimeoutMs", L"100", val, 32, ini.c_str());
            int v = _wtoi(val);
            if (v >= 20 && v <= 1000) ms = (UINT)v;
        }
        ms += 40;
    }
    return ms;
}

static bool BackspaceLetter(HWND h, UINT m, WPARAM w, LPARAM l) {
    LONG c = Caret();
    if (c < 2) return false;
    LONG a = std::max<LONG>(0, c - 40);
    std::wstring t = TextAround(a, c);
    std::vector<char> st = LetterStops(t, a, c);
    LONG s = c - 1;
    while (s > a && !st[s - a]) --s;
    if (c - s < 2) return false;
    for (LONG i = s; i < c; ++i) if (!PlainLetter(t[i])) return false;
    if (g_tomHidden) {
        FlushBackspace();
        g_bs.on = true;
        g_bs.c = c;
        g_bs.l = l;
        g_bs.say = SignWord(t[c - 1]);
        SetTimer(h, kBackspaceTimer, BackspaceWait(), nullptr);
        return true;
    }
    CallWindowProcW(g_editProc, h, m, w, l);
    if (Caret() == c - 1) Speak(SignWord(t[c - 1]));
    return true;
}

// start of the paragraph the caret is in
static LONG ParagraphStart() {
    LONG c = Caret();
    while (c > 0) {
        LONG a = std::max<LONG>(0, c - 200);
        std::wstring t = TextAround(a, c);
        for (LONG i = c; i > a; --i) if (t[i - 1] == L'\r') return i;
        c = a;
    }
    return 0;
}

static LRESULT EditMessage(HWND h, UINT m, WPARAM w, LPARAM l);

// The document for a screen reader that asks how it looks (textacc.h). The marks of a table are spaces, and each cell is
// a paragraph and has lines of its own, so that a line that is read is the cell and not the whole row.
//
// It is all pages and not only the one in the editor. NVDA can move by paragraph itself (its setting "Paragraph style"), and then
// Ctrl+Down never comes to this program: at the last paragraph of a page NVDA found no more text and said "No next paragraph". In
// the same way it stopped reading at the end of a page (NVDA+Down). Now it finds the text of the next page there, and when it puts
// the cursor into it the page is turned. The page in the editor is taken from the editor, the others from the document.
static std::wstring PageText(int page) {  // as the editor shows it
    std::wstring s;
    auto para = [&](const Para& p) {
        for (auto& r : p.runs) {
            if (r.kind != RK_TEXT) { s += MarkerText(g_doc, r, g_nums); continue; }
            // in pieces: this goes over the whole document each time a page is turned
            const std::wstring& w = r.text;
            for (size_t i = 0, k; i < w.size(); i = k + 1) {
                for (k = i; k < w.size() && (w[k] >= 32 || w[k] == L'\t' || w[k] == L'\v' || w[k] == L'\n'); ) ++k;
                s.append(w, i, k - i);
            }
        }
    };
    for (int i = g_doc.PageBegin(page), first = i; i < g_doc.PageEnd(page); ++i) {
        const Block& b = g_doc.blocks[i];
        if (i > first && !g_doc.blocks[i - 1].isTable) s += L'\r';
        if (!b.isTable) { para(b.p); continue; }
        size_t cols = std::max<size_t>(1, b.t.Columns());
        for (auto& row : b.t.rows) {
            s += L"\xFFF9\r";
            for (size_t c = 0; c < cols; ++c) {
                if (c < row.size()) for (size_t k = 0; k < row[c].size(); ++k) { if (k) s += L'\r'; para(row[c][k]); }
                s += L'\x7';
            }
            s += L"\xFFFB\r";
        }
    }
    return s;
}
static struct DocText : TextSource {
    static constexpr size_t kMost = 4000000;  // selected letters that are told to a screen reader
    std::wstring t, raw;
    std::vector<size_t> begin;  // of each page in t, and the end
    int page = -1;
    long session = -1;
    size_t len = 0;             // of the page in the editor
    unsigned long version = 0;  // of the editor's text in t
    struct Asked { unsigned long version = 0; size_t at, to, end; TextFace f; } faces[256];  // a screen reader asks for every look of a piece one by one
    struct Row { unsigned long version = 0; size_t at, a, b; } rows[8];
    int nextRow = 0;
    // The mark before a row belongs to its first cell and the one after it to the last cell: they are no paragraphs to stop at.
    static void Plain(std::wstring& s) {
        for (size_t i = 0; i < s.size(); ++i) {
            wchar_t& c = s[i];
            if (c == 0xFFF9) { c = L' '; if (i + 1 < s.size()) s[i + 1] = L' '; }
            else if (c == 7) c = i + 1 < s.size() && s[i + 1] == 0xFFFB ? L' ' : L'\r';
            else if (c == 0xFFFB || c == L'\v' || c == L'\f') c = L' ';
        }
    }
    // a page that ends with its last paragraph has an end sign more; one that goes on with this paragraph has none
    static bool EndSign(int p) { return p + 1 < g_doc.PageCount() && !g_doc.blocks[g_doc.PageBegin(p + 1)].First().cont; }
    const std::wstring& Text() override {
        int pages = g_doc.PageCount();
        unsigned long now = TextVersion();
        if (now && now == version && page == g_page && session == (long)g_session && (int)begin.size() == pages + 1) return t;
        raw = RawText(g_edit);
        Plain(raw);
        version = now;
        for (auto& f : faces) f.version = 0;
        for (auto& r : rows) r.version = 0;
        if (page != g_page || session != (long)g_session || (int)begin.size() != pages + 1) {
            t.clear();
            begin.clear();
            for (int p = 0; p < pages; ++p) {
                begin.push_back(t.size());
                if (p == g_page) t += raw;
                else { std::wstring s = PageText(p); Plain(s); t += s; }
                if (EndSign(p)) t += L'\r';
            }
            begin.push_back(t.size());
            page = g_page;
            session = (long)g_session;
            len = raw.size();
        } else if (raw.size() != len || t.compare(begin[page], len, raw)) {
            t.replace(begin[page], len, raw);
            for (size_t i = page + 1; i < begin.size(); ++i) begin[i] = begin[i] - len + raw.size();
            len = raw.size();
        }
        return t;
    }
    // The end of a page is also the beginning of the next one when a paragraph goes on there: then it is that.
    bool Here(size_t at) { return at >= begin[page] && (at < begin[page] + len || (at == begin[page] + len && (EndSign(page) || page + 1 >= g_doc.PageCount()))); }
    int PageAt(size_t at) {
        if (Here(at)) return page;
        int p = (int)(std::upper_bound(begin.begin(), begin.end() - 1, at) - begin.begin()) - 1;
        return std::max(0, p);
    }
    LONG InPage(int p, size_t at) { return (LONG)(at - begin[p]); }
    size_t Global(const Spot& s) { int p = g_doc.PageOfBlock(s.block); return begin[p] + Layout(p).blockStart[s.block - g_doc.PageBegin(p)] + s.off; }
    void Shown(size_t& a, size_t& b) override { Text(); a = begin[page]; b = a + len; }
    void Selection(size_t& a, size_t& b) override {
        Text();
        CHARRANGE r{0, 0};
        CallWindowProcW(g_editProc, g_edit, EM_EXGETSEL, 0, (LPARAM)&r);
        a = begin[page] + std::min(len, (size_t)r.cpMin);
        b = begin[page] + std::min(len, (size_t)r.cpMax);  // a Rich Edit can select one sign more than the text has
        if (!g_all.on) return;
        size_t at = a;
        if (!g_all.part) { a = 0; b = t.size(); }
        else {
            size_t from = Global(g_all.from), to = at = begin[page] + g_all.caret;
            a = std::min(from, to);
            b = std::max(from, to);
        }
        // Windows does not pass on so long a text, and the screen reader would ask for it again with every key. Doc says what is selected, see TellsSelected.
        if (b - a > kMost) a = b = at;
    }
    void Select(size_t a, size_t b) override {
        Text();
        if (!Here(a) || !Here(b)) {  // the page is turned
            FlushBackspace();
            if (g_fill.over) SettlePage();
            Text();
            b = std::min(b, t.size());
            a = std::min(a, b);
        }
        int p = PageAt(a), q = PageAt(b);
        LONG x = InPage(p, a), y = InPage(q, b);
        if (p != q) { SelectBetween(p, x, q, y); return; }
        if (g_all.on) EndAllPages(false);
        bool key = GetAsyncKeyState(VK_CONTROL) < 0;  // Ctrl+Down: one wants to hear of a new page and a table; reading on with NVDA+Down goes on without a word
        if (p != g_page) { if (key) TurnPage(p, x); else ShowPage(p, x, 0); }
        if (x == y) {  // into a cell and not at the mark of a row
            std::wstring s = RawText(g_edit);
            if (x < (LONG)s.size() && s[x] == 0xFFF9) x += 2;
            else if (x > 0 && x < (LONG)s.size() && s[x - 1] == 0xFFF9) ++x;
            else if (x > 0 && x < (LONG)s.size() && s[x] == 0xFFFB) --x;
            else if (x > 1 && x <= (LONG)s.size() && s[x - 1] == 0xFFFB) x -= 2;
            y = x;
        }
        CHARRANGE r{x, y};
        g_arrowKey = key;
        g_cellQuiet = !key;
        CallWindowProcW(g_editProc, g_edit, EM_EXSETSEL, 0, (LPARAM)&r);
        CallWindowProcW(g_editProc, g_edit, EM_SCROLLCARET, 0, 0);
        g_arrowKey = g_cellQuiet = false;
        if (!key) SyncTableState();
    }
    void Line(size_t at, size_t& a, size_t& b) override {
        Text();
        for (auto& r : rows) if (version && r.version == version && r.at == at) { a = r.a; b = r.b; return; }
        FindLine(at, a, b);
        rows[nextRow++ % 8] = {version, at, a, b};
    }
    void FindLine(size_t at, size_t& a, size_t& b) {
        const std::wstring& s = Text();
        at = std::min(at, s.size());
        if (!Here(at)) {  // nobody knows yet where its lines will be: pieces of about that length
            size_t e = s.find(L'\r', at), from = at;
            while (from > 0 && s[from - 1] != L'\r') --from;
            from = std::max(from, begin[PageAt(at)]);
            e = e == std::wstring::npos ? s.size() : e + 1;
            for (a = from;; a = b) {
                b = a + 90 >= e ? e : s.rfind(L' ', a + 90);
                if (b != e) b = b == std::wstring::npos || b <= a ? std::min(e, a + 90) : b + 1;
                if (at < b || b >= e) return;
            }
        }
        size_t base = begin[page], i = at;
        LONG c = (LONG)(at - base);
        LONG n = (LONG)SendMessageW(g_edit, EM_EXLINEFROMCHAR, 0, c), x = (LONG)EditLineIndex(g_edit, n), y = (LONG)EditLineIndex(g_edit, n + 1);
        a = base + (x < 0 ? 0 : (size_t)x);
        b = y <= x ? base + len + (EndSign(page) ? 1 : 0) : base + (size_t)y;
        while (i > a && s[i - 1] != L'\r') --i;
        a = std::max(a, i);
        for (i = at; i < b && s[i] != L'\r';) ++i;
        b = std::min(b, i + 1);
    }
    // The paragraph with this place on a page that is not in the editor, and where it begins
    const Para* ParaOf(size_t at, size_t& from, int* block = nullptr) {
        int p = PageAt(at), b0 = g_doc.PageBegin(p);
        PageLayout L = Layout(p);
        LONG c = InPage(p, at);
        int i = 0;
        while (i + 1 < (int)L.blockStart.size() && L.blockStart[i + 1] <= c) ++i;
        if (block) *block = b0 + i;
        const Block& b = g_doc.blocks[b0 + i];
        LONG pos = L.blockStart[i];
        from = begin[p] + pos;
        if (!b.isTable) return &b.p;
        size_t cols = std::max<size_t>(1, b.t.Columns());
        for (auto& row : b.t.rows) {
            pos += 2;
            for (size_t k = 0; k < cols; ++k) {
                if (k < row.size()) for (size_t j = 0; j < row[k].size(); ++j) {
                    LONG n = ParaLength(g_doc, row[k][j], g_nums);
                    if (c >= pos && c <= pos + n) { from = begin[p] + pos; return &row[k][j]; }
                    pos += n + (j + 1 < row[k].size());
                }
                ++pos;
            }
            pos += 2;
        }
        return nullptr;
    }
    TextFace FaceElsewhere(size_t at, size_t to, size_t& end) {
        TextFace f;
        end = std::min(to, at + 1);
        size_t pos;
        const Para* p = ParaOf(at, pos);
        if (!p) return f;
        f.heading = p->heading;
        f.align = p->align;
        f.font = g_doc.displayFont;
        for (auto& r : p->runs) {
            size_t n = 0;
            if (r.kind != RK_TEXT) n = MarkerText(g_doc, r, g_nums).size();
            else for (wchar_t c : r.text) n += c != L'\r' && (c >= 32 || c == L'\t' || c == L'\v' || c == L'\n');
            if (at >= pos + n) { pos += n; continue; }
            end = std::min(to, pos + n);
            if (r.font >= 0 && r.font < (int)g_doc.fonts.size()) f.font = g_doc.fonts[r.font];
            f.size = r.halfPts / 2.0;
            if (r.kind != RK_TEXT) return f;
            f.link = !r.link.empty();
            f.effects = (r.flags & RF_BOLD && !p->heading ? CFE_BOLD : 0) | (r.flags & RF_ITALIC ? CFE_ITALIC : 0) | (r.flags & RF_UNDERLINE || f.link ? CFE_UNDERLINE : 0) |
                        (r.flags & RF_STRIKE ? CFE_STRIKEOUT : 0) | (r.flags & RF_SUPER ? CFE_SUPERSCRIPT : r.flags & RF_SUB ? CFE_SUBSCRIPT : 0);
            if (r.color != kAutoColor) f.color = (LONG)RGB((r.color >> 16) & 0xFF, (r.color >> 8) & 0xFF, r.color & 0xFF);
            return f;
        }
        return f;
    }
    TextFace Face(size_t at, size_t to, size_t& end) override {
        Asked& k = faces[at % 256];
        if (version && k.version == version && k.at == at && (k.end < k.to || to <= k.to)) { end = std::min(k.end, to); return k.f; }
        TextFace f = FindFace(at, to, end);
        k = {version, at, to, end, f};
        return f;
    }
    TextFace FindFace(size_t at, size_t to, size_t& end) {
        if (!Here(at)) return FaceElsewhere(at, to, end);
        size_t base = begin[page];
        TextFace f = FaceHere(at - base, std::min(to, base + len) - base, end);
        end += base;
        return f;
    }
    TextFace FaceHere(size_t at, size_t to, size_t& end) {
        TextFace f;
        DWORD fx = CFE_AUTOCOLOR;
        COLORREF color = 0;
        LONG before = 0;
        end = to;
        if (IsOwnEditor(g_edit)) {
            CHARFORMAT2W c{};
            PARAFORMAT2 p{};
            end = (size_t)OwnLook(g_edit, (LONG)at, (LONG)to, fx, color);
            OwnFormat(g_edit, (LONG)at, c, p);
            f.font = c.szFaceName;
            f.size = c.yHeight / 20.0;
            before = p.dySpaceBefore;
            f.align = p.wAlignment == PFA_CENTER ? 1 : p.wAlignment == PFA_RIGHT ? 2 : p.wAlignment == PFA_JUSTIFY ? 3 : 0;
        } else {
            ITextDocument* doc = Tom();
            ITextRange* r = nullptr;
            ITextFont* k = nullptr;
            ITextPara* p = nullptr;
            if (!doc || FAILED(doc->Range((LONG)at, (LONG)at + 1, &r)) || !r) return f;
            LONG v = 0;
            if (SUCCEEDED(r->GetPara(&p)) && p) {
                float space = 0;
                if (SUCCEEDED(p->GetSpaceBefore(&space))) before = (LONG)(space * 20 + 0.5f);
                if (SUCCEEDED(p->GetAlignment(&v))) f.align = v == tomAlignCenter ? 1 : v == tomAlignRight ? 2 : v == tomAlignJustify ? 3 : 0;
                p->Release();
            }
            if (SUCCEEDED(r->GetFont(&k)) && k) {
                auto flag = [&](HRESULT hr, DWORD bit) { if (SUCCEEDED(hr) && v != tomUndefined && v) fx |= bit; };
                flag(k->GetBold(&v), CFE_BOLD);
                flag(k->GetItalic(&v), CFE_ITALIC);
                flag(k->GetStrikeThrough(&v), CFE_STRIKEOUT);
                flag(k->GetUnderline(&v), CFE_UNDERLINE);
                flag(k->GetSuperscript(&v), CFE_SUPERSCRIPT);
                flag(k->GetSubscript(&v), CFE_SUBSCRIPT);
                flag(k->GetProtected(&v), CFE_PROTECTED);
                if (SUCCEEDED(k->GetForeColor(&v)) && v >= 0) { fx &= ~CFE_AUTOCOLOR; color = (COLORREF)v; }
                float size = 0;
                if (SUCCEEDED(k->GetSize(&size)) && size > 0) f.size = size;
                BSTR name = nullptr;
                if (SUCCEEDED(k->GetName(&name)) && name) { f.font = name; SysFreeString(name); }
                k->Release();
            }
            LONG moved = 0, e = (LONG)at + 1;
            end = SUCCEEDED(r->Expand(tomCharFormat, &moved)) && SUCCEEDED(r->GetEnd(&e)) && e > (LONG)at ? std::min(to, (size_t)e) : std::min(to, at + 1);
            r->Release();
        }
        f.heading = before >= 241 && before <= 249 ? (int)before - 240 : 0;
        if (fx & CFE_PROTECTED) return f;  // the mark of a note or picture says what it is
        f.link = IsLinkLook(fx, color);
        f.effects = fx & kSaidLooks;
        if (f.heading) f.effects &= ~CFE_BOLD;  // Doc shows every heading in bold letters
        if (!(fx & CFE_AUTOCOLOR)) f.color = (LONG)color;
        return f;
    }
    std::wstring Mark(size_t paragraph) override {
        if (!Here(paragraph)) {
            size_t from;
            int b = 0;
            const Para* p = ParaOf(paragraph, from, &b);
            if (!p || p->cont || p->list == LT_NONE) return L"";
            if (p->list == LT_BULLET) return L"\x2022 ";
            int n = ItemNumberOf(b);
            return n ? std::to_wstring(n) + L". " : L"item ";
        }
        paragraph -= begin[page];
        WORD kind = 0;
        if (IsOwnEditor(g_edit)) {
            CHARFORMAT2W c{};
            PARAFORMAT2 p{};
            OwnFormat(g_edit, (LONG)paragraph, c, p);
            kind = p.wNumbering;
        } else {
            ITextDocument* doc = Tom();
            ITextRange* r = nullptr;
            ITextPara* p = nullptr;
            LONG v = 0;
            if (!doc || FAILED(doc->Range((LONG)paragraph, (LONG)paragraph + 1, &r)) || !r) return L"";
            if (SUCCEEDED(r->GetPara(&p)) && p) {
                if (SUCCEEDED(p->GetListType(&v)) && v != tomUndefined) kind = (v & 0xFFFF) == tomListBullet ? PFN_BULLET : (v & 0xFFFF) == tomListNumberAsArabic ? PFN_ARABIC : 0;
                p->Release();
            }
            r->Release();
        }
        if (kind == PFN_BULLET) return L"\x2022 ";
        if (kind != PFN_ARABIC) return L"";
        int n = EditorModified() ? 0 : ItemNumber((LONG)paragraph);  // it is known again when the page has been taken over
        return n ? std::to_wstring(n) + L". " : L"item ";
    }
    POINT Where(size_t at) override {
        POINTL p{0, 0};
        if (at < begin[page] || at > begin[page] + len) return {0, at < begin[page] ? -30000 : 30000};
        at -= begin[page];
        if (!IsOwnEditor(g_edit)) { SendMessageW(g_edit, EM_POSFROMCHAR, (WPARAM)&p, (LPARAM)at); return {p.x, p.y}; }
        return OwnWhere(g_edit, (LONG)at);
    }
    size_t At(POINT q) override {
        Text();
        if (IsOwnEditor(g_edit)) return begin[page] + (size_t)OwnAt(g_edit, q);
        POINTL p{q.x, q.y};
        return begin[page] + (size_t)SendMessageW(g_edit, EM_CHARFROMPOS, 0, (LPARAM)&p);
    }
} g_docText;
static bool TellsSelected() {
    size_t a, b;
    if (!ReadsLooks(g_edit)) return false;
    g_docText.Selection(a, b);
    return b > a;
}

// To hear how a letter looks, NVDA selects it, asks for the format of the selection and selects again what was
// selected before. It does so after each word that is typed. A letter that the user types in between would
// take the place of the selected one, and the cursor would go back: "typed here" became "typer hee". So a
// screen reader that selects one letter gets the answer about that letter, and the real selection stays.
// Only when it does not ask for the format, it did want to select the letter.
static struct { bool on, asked; ULONGLONG when; CHARRANGE r; } g_look;
static const UINT_PTR kLookTimer = 0xB7;

static bool FormatOf(LONG at, CHARFORMAT2W* f) {
    ITextDocument* doc = Tom();
    ITextRange* r = nullptr;
    ITextFont* t = nullptr;
    if (!doc || f->cbSize != sizeof(CHARFORMAT2W) || FAILED(doc->Range(at, at + 1, &r)) || !r) return false;
    bool ok = SUCCEEDED(r->GetFont(&t)) && t;
    if (ok) {
        memset((char*)f + sizeof(f->cbSize), 0, sizeof(*f) - sizeof(f->cbSize));
        LONG v = 0;
        auto flag = [&](HRESULT hr, DWORD bit) { if (SUCCEEDED(hr) && v != tomUndefined) { f->dwMask |= bit; if (v) f->dwEffects |= bit; } };
        flag(t->GetBold(&v), CFM_BOLD);
        flag(t->GetItalic(&v), CFM_ITALIC);
        flag(t->GetStrikeThrough(&v), CFM_STRIKEOUT);
        flag(t->GetProtected(&v), CFM_PROTECTED);
        flag(t->GetHidden(&v), CFM_HIDDEN);
        flag(t->GetUnderline(&v), CFM_UNDERLINE);
        if (f->dwEffects & CFE_UNDERLINE) { f->dwMask |= CFM_UNDERLINETYPE; f->bUnderlineType = (BYTE)v; }
        f->dwMask |= CFM_SUBSCRIPT;  // the same bits as CFM_SUPERSCRIPT
        if (SUCCEEDED(t->GetSubscript(&v)) && v == tomTrue) f->dwEffects |= CFE_SUBSCRIPT;
        if (SUCCEEDED(t->GetSuperscript(&v)) && v == tomTrue) f->dwEffects |= CFE_SUPERSCRIPT;
        float size = 0;
        if (SUCCEEDED(t->GetSize(&size)) && size > 0) { f->dwMask |= CFM_SIZE; f->yHeight = (LONG)(size * 20 + 0.5f); }
        if (SUCCEEDED(t->GetWeight(&v)) && v > 0) { f->dwMask |= CFM_WEIGHT; f->wWeight = (WORD)v; }
        if (SUCCEEDED(t->GetForeColor(&v))) { f->dwMask |= CFM_COLOR; if (v < 0) f->dwEffects |= CFE_AUTOCOLOR; else f->crTextColor = (COLORREF)v; }
        if (SUCCEEDED(t->GetBackColor(&v))) { f->dwMask |= CFM_BACKCOLOR; if (v < 0) f->dwEffects |= CFE_AUTOBACKCOLOR; else f->crBackColor = (COLORREF)v; }
        BSTR n = nullptr;
        if (SUCCEEDED(t->GetName(&n)) && n) { f->dwMask |= CFM_FACE; wcsncpy(f->szFaceName, n, LF_FACESIZE - 1); SysFreeString(n); }
        f->dwMask |= CFM_CHARSET;
        f->bCharSet = DEFAULT_CHARSET;
        t->Release();
    }
    r->Release();
    return ok;
}

static void LookEnd(HWND h, bool select) {
    KillTimer(h, kLookTimer);
    bool now = g_look.on && !g_look.asked && select;
    g_look.on = false;
    if (now) CallWindowProcW(g_editProc, h, EM_EXSETSEL, 0, (LPARAM)&g_look.r);
}

// true: answered here
static bool LookMessage(HWND h, UINT m, WPARAM w, LPARAM l, LRESULT& r) {
    if (m == WM_TIMER && w == kLookTimer) { LookEnd(h, true); r = 0; return true; }
    // the user goes on: a letter selected a while ago was meant to be selected
    if (g_look.on && !g_look.asked && (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || m == WM_COMMAND) && GetTickCount64() - g_look.when > 100) LookEnd(h, true);
    if (m != EM_EXSETSEL && m != EM_EXGETSEL && m != EM_GETCHARFORMAT && m != EM_SCROLLCARET) return false;
    if (!(InSendMessageEx(nullptr) & ISMEX_SEND) || IsOwnEditor(h)) return false;  // the program itself
    if (m == EM_EXSETSEL) {
        CHARRANGE c = *(const CHARRANGE*)l, real;
        if (g_look.on && g_look.asked) { LookEnd(h, false); r = c.cpMax; return true; }  // back to what was selected before
        LookEnd(h, false);
        CallWindowProcW(g_editProc, h, EM_EXGETSEL, 0, (LPARAM)&real);
        if (c.cpMin < 0 || c.cpMax != c.cpMin + 1 || (real.cpMin == c.cpMin && real.cpMax == c.cpMax) || !Tom()) return false;
        g_look.on = true;
        g_look.asked = false;
        g_look.when = GetTickCount64();
        g_look.r = c;
        SetTimer(h, kLookTimer, 300, nullptr);
        r = c.cpMax;
        return true;
    }
    if (!g_look.on) return false;
    if (m == EM_EXGETSEL) { if (g_look.asked) return false; *(CHARRANGE*)l = g_look.r; r = 0; return true; }
    if (m == EM_SCROLLCARET) { r = 0; return true; }
    if (!(w & SCF_SELECTION)) return false;
    g_look.asked = true;
    SetTimer(h, kLookTimer, 3000, nullptr);
    auto* f = (CHARFORMAT2W*)l;
    if (!FormatOf(g_look.r.cpMin, f)) return false;
    r = f->dwMask;
    return true;
}

// The keys that move the caret: NVDA reads the line, paragraph, word or letter they go to, and Doc reads it in its
// place when there is a heading, a link, a bold word ... to tell.
struct KeyPlace { LONG caret = 0, para = 0; int page = 0, spoken = 0; LetterLook look; };
static KeyPlace PlaceBeforeKey() {
    KeyPlace p;
    p.caret = Caret();
    p.para = ParagraphStart();
    p.page = g_page;
    p.spoken = g_spoken;
    LONG e;
    int level = HeadingAtCaret();
    if (p.caret < TextLength() && TextAround(p.caret, p.caret + 1)[p.caret] != L'\r') p.look = LookAt(p.caret, p.caret + 1, e, level > 0);
    return p;
}
static void ReadAfterKey(WPARAM w, const KeyPlace& was) {
    if (ReadsLooks(g_edit)) return;  // NVDA tells how it looks
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (g_page != was.page || cr.cpMin != cr.cpMax) return;
    LONG c = cr.cpMax, n = TextLength(), para = ParagraphStart();
    std::wstring before;  // "Out of table."; anything else that was said is the cell
    if (g_spoken != was.spoken) { if (g_lastSpoken != L"Out of table.") return; before = g_lastSpoken + L" "; }
    bool any = false, other = para != was.para || c == was.caret;
    std::wstring s;
    if (((w == VK_UP || w == VK_DOWN || w == VK_PRIOR || w == VK_NEXT) && !ctrl) || ((w == VK_HOME || w == VK_END) && ctrl)) {
        LONG a = (LONG)EditLineIndex(g_edit, CaretLine());
        if (a < 0) return;
        s = Reading(a, a + (LONG)EditLineLength(g_edit, a), other, other ? LetterLook() : was.look, any);
    } else if ((w == VK_UP || w == VK_DOWN) && ctrl) {
        LONG b = c;
        for (bool found = false; b < n && !found;) {
            LONG to = std::min<LONG>(n, b + 400);
            std::wstring t = TextAround(b, to);
            for (; b < to; ++b) if (t[b] == L'\r') { found = true; break; }
        }
        s = Reading(c, b, true, LetterLook(), any);
    } else {
        if (c >= n) return;
        LONG a = std::max<LONG>(0, c - 40), b = std::min<LONG>(n, c + 80), e = c;
        std::wstring t = TextAround(a, b);
        if (t[c] == L'\r') return;
        if (ctrl && (w == VK_LEFT || w == VK_RIGHT)) while (e < b && t[e] > L' ') ++e;
        else { std::vector<char> st = LetterStops(t, a, b); do ++e; while (e < b && !st[e - a]); }
        int level = 0;
        std::wstring p = ParagraphWords(&level);
        LONG x;
        LetterLook now = LookAt(c, c + 1, x, level > 0);
        s = LookChange(was.look, now);
        if (para != was.para && !p.empty()) s = p + (s.empty() ? L"" : L" ") + s;
        any = !s.empty();
        // a sign or a space has a name that only the screen reader knows: it says it, and Doc adds how it looks
        if (any && e > c && NvdaReads() && !g_autoTest && !iswalnum(t[c]) && t[c] < 0x250) { Speak(before + s, false); return; }
        if (any && NvdaReads()) s += L"  " + t.substr(c, std::max<LONG>(e, c + 1) - c);
    }
    if (any) Speak(before + s, NvdaReads());
}

static void RemoveMarkerText(LONG a, LONG b) {
    std::wstring tok = RawText(g_edit).substr(a, b - a);
    CHARRANGE sel{a, b};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&sel);
    g_allowProtected = true;
    SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)L"");
    g_allowProtected = false;
    Speak(tok + L" removed. Ctrl+Z brings it back.");
}

// The Applications key or the right mouse button. What fits the place comes first: the right spelling, the footnote, chart,
// comment or link there, the cell. at: where the mouse is, or nullptr.
void WordMenu(const POINT* at) {
    FlushBackspace();
    bool all = g_all.on;
    CHARRANGE cr;
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (at && !all) {
        LONG c = g_docText.InPage(g_page, g_docText.At(*at));
        if (cr.cpMin == cr.cpMax || c < cr.cpMin || c >= cr.cpMax) { Select(c, c); UpdateStatus(); SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr); }
    }
    if (!all) CommitPage();
    bool some = cr.cpMin != cr.cpMax;
    std::wstring raw = RawText(g_edit);
    PageLayout L = Layout(g_page);
    const RunPos* rp = some ? nullptr : MarkerAtCaret(L);
    ContextSpelling word(all || rp ? L"" : EditorSearchText(), cr.cpMin, cr.cpMax);
    ContextMenu m;
    word.AddTo(m);
    if (rp) {
        bool note = rp->run->kind == RK_NOTE;
        int kind = note ? -1 : g_doc.objs[rp->run->ref].kind;
        std::wstring what = note ? (g_doc.notes[rp->run->ref].endnote ? L"Endnote" : L"Footnote") : ObjKindName(g_doc.objs[rp->run->ref].kind);
        m.Add(IDM_REF_READ, L"&Read the " + what + L"\tF8");
        if (note || kind == OK_COMMENT || kind == OK_CHART) m.Add(IDM_REF_EDIT, L"&Edit the " + what + L"...\tShift+F8");
        if (kind == OK_PICTURE) m.Add(IDM_REF_EDIT, L"&Description of the Picture...\tShift+F8");
        if (kind == OK_CHART) m.Add({IDM_REF_CHARTDATA});
        m.Add(IDM_REF_DELETE, L"De&lete the " + what);
        m.Line();
    }
    if (!all && !rp && !LinkAtCaret(L).empty()) { m.Add({IDM_REF_OPENLINK, IDM_REF_COPYLINK}); m.Line(); }
    if (some) m.Add({IDM_EDIT_CUT, IDM_EDIT_COPY});
    if (IsClipboardFormatAvailable(CF_UNICODETEXT)) m.Add({IDM_EDIT_PASTE, IDM_EDIT_PASTEPLAIN});
    m.Add({IDM_EDIT_SELALL});
    m.Line();
    bool cell = !all && raw.find((wchar_t)0xFFF9) != std::wstring::npos && CellAt(raw, cr.cpMin).table >= 0;
    if (cell) {
        m.Sub(L"&Table", {IDM_TAB_ROWABOVE, IDM_TAB_ROWBELOW, IDM_TAB_COLLEFT, IDM_TAB_COLRIGHT, 0, IDM_TAB_DELROW, IDM_TAB_DELCOL, IDM_TAB_DELETE, 0, IDM_FMT_MERGE, IDM_FMT_SPLIT});
        m.Line();
    }
    if (some) m.Add({IDM_FMT_BOLD, IDM_FMT_ITALIC, IDM_FMT_UNDERLINE, IDM_FMT_FONT});
    int head = HeadingAtCaret();
    if (cell) m.Sub(L"P&aragraph", {IDM_FMT_ALIGN_L, IDM_FMT_ALIGN_C, IDM_FMT_ALIGN_R, IDM_FMT_ALIGN_J});
    else m.Sub(L"P&aragraph", {IDM_FMT_NORMAL, IDM_FMT_H1, IDM_FMT_H1 + 1, IDM_FMT_H1 + 2, IDM_FMT_H1 + 3, IDM_FMT_H1 + 4, IDM_FMT_H1 + 5, 0, IDM_FMT_BULLETS, IDM_FMT_NUMBERING, IDM_FMT_INDENT, IDM_FMT_OUTDENT, 0,
                             IDM_FMT_ALIGN_L, IDM_FMT_ALIGN_C, IDM_FMT_ALIGN_R, IDM_FMT_ALIGN_J}, all ? 0 : head ? IDM_FMT_H1 + head - 1 : IDM_FMT_NORMAL);
    m.Line();
    if (!all) m.Add({IDM_INS_COMMENT, IDM_INS_LINK, IDM_INS_FOOTNOTE});
    m.Line();
    m.Add({IDM_NAV_WHERE, IDG_COMMANDS});
    POINT p;
    if (at) { p = *at; ClientToScreen(g_edit, &p); } else p = BelowInBox(g_edit, g_docText.Where(g_docText.begin[g_page] + cr.cpMax));
    int id = m.Show(g_main, p);
    std::wstring with = word.Chosen(id);
    if (!with.empty()) {
        Select((LONG)word.a, (LONG)word.b);
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)with.c_str());
        UpdateStatus();
        UpdateTitle();
        SpeakAfterDialog(L"Changed to " + with);
    }
    if (id == CX_LEARN) { SpellLearn(word.word); SpeakAfterDialog(word.word + L" is in the dictionary."); }
}

// Messages that only ask or move the caret. Any other one may change the text (TextMayChange).
static bool OnlyAsks(UINT m, WPARAM w) {
    switch (m) {
    case WM_KEYDOWN: return w >= VK_PRIOR && w <= VK_DOWN;
    case WM_KEYUP: case WM_SYSKEYUP: case WM_GETTEXT: case WM_GETTEXTLENGTH: case WM_GETOBJECT: case WM_GETDLGCODE: case WM_GETFONT: case WM_PAINT: case WM_NCPAINT: case WM_ERASEBKGND:
    case WM_NCHITTEST: case WM_SETCURSOR: case WM_MOUSEMOVE: case WM_MOUSEACTIVATE: case WM_MOUSEWHEEL: case WM_VSCROLL: case WM_HSCROLL:
    case EM_GETSEL: case EM_SETSEL: case EM_EXGETSEL: case EM_EXSETSEL: case EM_SCROLLCARET: case EM_GETTEXTLENGTHEX: case EM_GETTEXTEX: case EM_GETTEXTRANGE: case EM_GETSELTEXT:
    case EM_LINEFROMCHAR: case EM_EXLINEFROMCHAR: case EM_LINEINDEX: case EM_LINELENGTH: case EM_GETLINE: case EM_GETLINECOUNT: case EM_POSFROMCHAR: case EM_CHARFROMPOS: case EM_FINDWORDBREAK:
    case EM_GETCHARFORMAT: case EM_GETPARAFORMAT: case EM_GETMODIFY: case EM_GETFIRSTVISIBLELINE: case EM_GETEVENTMASK: case EM_CANUNDO: case EM_CANREDO: case EM_GETRECT: case EM_GETSCROLLPOS:
    case EM_GETOPTIONS: case EM_GETOLEINTERFACE: case EM_SELECTIONTYPE: case EM_GETLIMITTEXT: return true;
    }
    return false;
}
static LRESULT EditBox(HWND h, UINT m, WPARAM w, LPARAM l);
static LRESULT CALLBACK EditSubclass(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (OnlyAsks(m, w)) return EditBox(h, m, w, l);
    TextMayChange change(h);
    return EditBox(h, m, w, l);
}
static LRESULT EditBox(HWND h, UINT m, WPARAM w, LPARAM l) {
    LRESULT looked;
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) WordMenu(ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    if (TextMessage(h, m, w, l, looked)) return looked;
    if (LookMessage(h, m, w, l, looked)) return looked;
    if (g_all.on && AllPagesMessage(m, w)) return 0;
    if (m == WM_PASTE || (m == WM_KEYDOWN && (w == 'V' || w == VK_INSERT) && GetKeyState(VK_MENU) >= 0 &&
                          (GetKeyState(VK_CONTROL) < 0) == (w == 'V') && (GetKeyState(VK_SHIFT) < 0) == (w == VK_INSERT))) {
        if (PasteOwn()) return 0;
    }
    if (m == WM_TIMER && w == kFillTimer) { KillTimer(h, kFillTimer); FillCheck(true); KeepWhileTyping(); return 0; }
    if (m == WM_IME_STARTCOMPOSITION) g_fill.composing = true;
    if (m == WM_IME_ENDCOMPOSITION) g_fill.composing = false;
    if (m == WM_TIMER && w == kSayTimer) {
        KillTimer(h, kSayTimer);
        if (!g_sayLater.empty()) Speak(std::wstring(g_sayLater));
        return 0;
    }
    bool move = m == WM_KEYDOWN && w >= VK_PRIOR && w <= VK_DOWN && GetKeyState(VK_SHIFT) >= 0;
    if (!move) return EditMessage(h, m, w, l);
    KeyPlace was = PlaceBeforeKey();
    LooksKey(h);
    g_arrowKey = true;
    LRESULT r = EditMessage(h, m, w, l);
    g_arrowKey = false;
    ReadAfterKey(w, was);
    return r;
}

// Enter in an empty item: a sublist goes on one level higher, and the list itself ends, as in Word.
static bool EndList() {
    PARAFORMAT2 pf = GetParaFormat();
    if (!pf.wNumbering || HasSelection()) return false;
    std::wstring t = RawText(g_edit);
    LONG c = Caret();
    auto end = [&](LONG k) { return k < 0 || k >= (LONG)t.size() || t[k] == L'\r' || t[k] == 7; };
    if (!end(c) || !end(c - 1)) return false;
    if (pf.dxStartIndent + pf.dxOffset > 720) { Indent(-1); return true; }
    ToggleList(pf.wNumbering, true);
    Speak(L"End of the list");
    return true;
}

// The one editor makes the new paragraph when the key is pressed, the other when its character comes.
static LRESULT EnterKey(HWND h, UINT m, LPARAM l) {
    PARAFORMAT2 pf = GetParaFormat();
    LONG n = TextLength();
    LRESULT r = CallWindowProcW(g_editProc, h, m, VK_RETURN, l);
    if (pf.dySpaceBefore < 241 || pf.dySpaceBefore > 249 || TextLength() <= n) return r;
    // a new paragraph after a heading is normal text, as in Word
    std::wstring t = RawText(h);
    LONG c = Caret();
    if (c < (LONG)t.size() && t[c] != L'\r') return r;
    PARAFORMAT2 np{};
    np.cbSize = sizeof(np);
    np.dwMask = PFM_SPACEBEFORE | PFM_SPACEAFTER;
    SendMessageW(h, EM_SETPARAFORMAT, 0, (LPARAM)&np);
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_BOLD | CFM_SIZE;
    cf.yHeight = g_opt.halfPts * 10;
    SendMessageW(h, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
    return r;
}

static LRESULT EditMessage(HWND h, UINT m, WPARAM w, LPARAM l) {
    // NVDA reads a rich edit through TOM, which moves one code point at a time, so it
    // said ಕ of ಕಾ before the app said ಕಾ: heard as "ಕ್ಕಾ". Without TOM NVDA reads the
    // editor through its window messages and Uniscribe, whole letters, and the app
    // says nothing more on Left and Right.
    if (m == WM_GETOBJECT && (LONG)(DWORD)l == OBJID_NATIVEOM && !g_autoTest && FindWindowW(L"wxWindowClassNR", L"NVDA")) {
        g_tomHidden = true;
        return 0;
    }
    if (m == WM_SETFOCUS && !g_autoTest && (IsOwnEditor(h) || WillReadLooks(h))) g_tomHidden = FindWindowW(L"wxWindowClassNR", L"NVDA") != nullptr;  // NVDA reads letters there itself
    if (m == WM_TIMER && w == kBackspaceTimer) { FlushBackspace(); return 0; }
    if (g_bs.on && (m == WM_KEYDOWN || m == WM_SYSKEYDOWN || (m == WM_CHAR && w != VK_BACK) || m == WM_LBUTTONDOWN ||
                    m == WM_KILLFOCUS || m == EM_REPLACESEL || m == EM_UNDO || m == WM_UNDO || m == WM_CUT || m == WM_PASTE))
        FlushBackspace();
    static bool eatTab = false;  // the Tab went to another cell, its character is not typed
    if (m == WM_CHAR && w == VK_TAB && eatTab) { eatTab = false; return 0; }
    static bool eatEnter = false;  // Enter ended a list
    if (m == WM_KEYDOWN) eatEnter = false;
    if (m == WM_CHAR && w == VK_RETURN && eatEnter) { eatEnter = false; return 0; }
    if (m == WM_KEYDOWN) {
        bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
        bool none = !ctrl && !shift && !alt;
        eatTab = w == VK_TAB && !ctrl && !alt && TableTab(shift);
        if (eatTab) return 0;
        if (g_fill.over && !shift && (w == VK_UP || w == VK_DOWN || w == VK_PRIOR || w == VK_NEXT || (ctrl && (w == VK_HOME || w == VK_END)))) SettlePage();
        if ((w == VK_LEFT || w == VK_RIGHT) && none && TableArrow(w == VK_RIGHT)) return 0;
        if ((w == VK_LEFT || w == VK_RIGHT) && none && LetterArrow(w == VK_RIGHT)) return 0;
        if ((w == VK_DOWN || w == VK_UP) && none && TableUpDown(w == VK_DOWN)) return 0;
        if ((w == VK_DOWN || w == VK_UP) && none && g_set.arrowTurn) {
            CHARRANGE cr;
            SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&cr);
            LONG line = (LONG)SendMessageW(h, EM_EXLINEFROMCHAR, 0, cr.cpMax);
            LONG lines = (LONG)SendMessageW(h, EM_GETLINECOUNT, 0, 0);
            if (w == VK_DOWN && line >= lines - 1 && g_page + 1 < g_doc.PageCount()) { TurnPage(g_page + 1, 0); return 0; }
            if (w == VK_UP && g_page > 0 && AtTop(RawText(h), cr.cpMax, true)) { TurnPage(g_page - 1, -2); return 0; }
        }
        // the page ends, the document goes on
        if (w >= VK_PRIOR && w <= VK_DOWN && !shift && !alt) {
            CHARRANGE cr;
            SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&cr);
            int last = g_doc.PageCount() - 1;
            LONG n = TextLength(), c = cr.cpMax;
            if (ctrl && w == VK_HOME && g_page > 0) { TurnPage(0, 0); return 0; }
            if (ctrl && w == VK_END && g_page < last) { TurnPage(last, -1); return 0; }
            if (cr.cpMin == cr.cpMax && g_set.arrowTurn) {
                std::wstring t = RawText(h);
                LONG line = (LONG)SendMessageW(h, EM_EXLINEFROMCHAR, 0, c), lines = (LONG)SendMessageW(h, EM_GETLINECOUNT, 0, 0);
                if (g_page < last && ((w == VK_NEXT && !ctrl && line >= lines - 1) || (w == VK_DOWN && ctrl && InLastParagraph(t, c)) || (w == VK_RIGHT && c >= n))) { TurnPage(g_page + 1, 0); return 0; }
                if (g_page > 0 && w == VK_PRIOR && !ctrl && AtTop(t, c, true)) { TurnPage(g_page - 1, -2); return 0; }
                if (g_page > 0 && w == VK_UP && ctrl && AtTop(t, c, false)) { TurnPage(g_page - 1, -3); return 0; }
                if (g_page > 0 && w == VK_LEFT && AtTop(t, c, false)) {
                    // Where a paragraph goes on, the end of the page before is the same place: on to the letter or word before it.
                    if (!SoftPart(g_page)) { TurnPage(g_page - 1, -1); return 0; }
                    bool reads = ReadsLooks(h);
                    if (reads) Speak(PageWord(g_page - 1), false);
                    ShowPage(g_page - 1, -1, 0);
                    if (ctrl || !LetterArrow(false)) CallWindowProcW(g_editProc, h, m, w, l);
                    if (!reads) SayPageAndLine();
                    return 0;
                }
                if (w == VK_RIGHT && g_page < last && SoftPart(g_page + 1)) {
                    if (ctrl || !LetterArrow(true)) CallWindowProcW(g_editProc, h, m, w, l);
                    if (Caret() >= TextLength()) TurnPage(g_page + 1, 0);
                    return 0;
                }
            }
        }
        if (w >= VK_PRIOR && w <= VK_DOWN && shift && !alt && SelectOverEdge(w, ctrl)) return 0;
        if ((w == VK_DOWN || w == VK_UP) && ctrl && !shift && !alt && !IsOwnEditor(h) && TableParagraph(w == VK_DOWN)) return 0;
        if ((w == VK_BACK || w == VK_DELETE) && !alt && !ctrl) {
            CHARRANGE cr;
            SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&cr);
            if (cr.cpMin == cr.cpMax) {
                if (w == VK_BACK && cr.cpMin == 0 && g_page > 0) { JoinWithPreviousPage(); return 0; }
                if (w == VK_DELETE && !shift && SoftBreak(g_doc, g_page + 1) && cr.cpMin >= TextLength()) { JoinSoft(false); return 0; }
                LONG a, b;
                if (MarkerRangeAt(cr.cpMin, w == VK_BACK, a, b)) {
                    RemoveMarkerText(a, b);
                    return 0;
                }
                if (w == VK_BACK && BackspaceLetter(h, m, w, l)) return 0;
            }
        }
        if (w == VK_RETURN && none && EndList()) { eatEnter = true; return 0; }
        if ((w == VK_NEXT || w == VK_PRIOR) && !ctrl && !alt && IsOwnEditor(h)) {  // an edit box stays where it is when it shows the whole page
            CHARRANGE was, now;
            SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&was);
            LRESULT r = CallWindowProcW(g_editProc, h, m, w, l);
            SendMessageW(h, EM_EXGETSEL, 0, (LPARAM)&now);
            if (now.cpMin != was.cpMin || now.cpMax != was.cpMax) return r;
            LONG to = w == VK_PRIOR ? 0 : (LONG)EditLineIndex(h, std::max<LONG>(0, (LONG)SendMessageW(h, EM_GETLINECOUNT, 0, 0) - 1));
            LONG at = shift ? ActiveEnd(now) : now.cpMax;
            if (w == VK_PRIOR ? to >= at : to <= at) return r;
            if (shift) SelectTo(g_all.on && g_all.part ? g_all.edge : g_selFrom, to); else SetCaret(to);
            return 0;
        }
    }
    if ((m == WM_KEYDOWN || m == WM_CHAR) && w == VK_RETURN && GetKeyState(VK_SHIFT) >= 0 && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0) return EnterKey(h, m, l);
    return CallWindowProcW(g_editProc, h, m, w, l);
}

// ---------------------------------------------------------------- main window
// The look: a white sheet on a soft blue-grey desk, with room around the text,
// and a title bar of the desk colour (Windows 11). With high contrast on, the
// editor fills the window in the system colours, as before.
static const COLORREF kDesk = RGB(234, 238, 245), kSheetEdge = RGB(208, 215, 226), kShadow = RGB(220, 226, 235);
static HBRUSH g_deskBrush;
static RECT g_sheet;  // the editor's place in the client area, when the sheet look is on

bool IsHighContrast() {
    HIGHCONTRASTW hc{sizeof(hc)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}

static int Scaled(int px) {
    typedef UINT(WINAPI * DpiFn)(HWND);
    static DpiFn fn = (DpiFn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT dpi = fn && g_main ? fn(g_main) : 96;
    return MulDiv(px, dpi ? dpi : 96, 96);
}

static void ApplyTitleBarColour() {
    HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dwm) return;
    typedef HRESULT(WINAPI * SetAttr)(HWND, DWORD, LPCVOID, DWORD);
    SetAttr set = (SetAttr)(void*)GetProcAddress(dwm, "DwmSetWindowAttribute");
    if (set) {
        const DWORD kCaption = 35, kBorder = 34, kCorner = 33;  // DWMWA_CAPTION_COLOR, _BORDER_COLOR, _WINDOW_CORNER_PREFERENCE
        COLORREF caption = IsHighContrast() ? 0xFFFFFFFF : kDesk, border = IsHighContrast() ? 0xFFFFFFFF : kSheetEdge;  // DWMWA_COLOR_DEFAULT
        DWORD round = 2;  // DWMWCP_ROUND
        set(g_main, kCaption, &caption, sizeof(caption));
        set(g_main, kBorder, &border, sizeof(border));
        set(g_main, kCorner, &round, sizeof(round));
    }
    FreeLibrary(dwm);
}

static void LayoutWindow() {
    RECT rc;
    GetClientRect(g_main, &rc);
    int sh = 0;
    ShowWindow(g_status, g_statusVisible ? SW_SHOW : SW_HIDE);
    if (g_statusVisible) {
        SendMessageW(g_status, WM_SIZE, 0, 0);
        RECT sr;
        GetWindowRect(g_status, &sr);
        sh = sr.bottom - sr.top;
        int parts[2] = {rc.right / 2, -1};
        SendMessageW(g_status, SB_SETPARTS, 2, (LPARAM)parts);
    }
    int h = std::max(0, (int)rc.bottom - sh);
    RECT ed{0, 0, rc.right, h};
    bool sheet = !IsHighContrast() && rc.right > Scaled(360);
    if (sheet) {
        int gap = rc.right > Scaled(700) ? Scaled(28) : Scaled(10);
        int w = std::min<int>(rc.right - 2 * gap, Scaled(860));
        ed.left = (rc.right - w) / 2;
        ed.right = ed.left + w;
        ed.top = Scaled(14);
        ed.bottom = std::max<int>(ed.top, h);
    }
    g_sheet = sheet ? ed : RECT{0, 0, 0, 0};
    MoveWindow(g_edit, ed.left, ed.top, ed.right - ed.left, ed.bottom - ed.top, TRUE);
    // room around the text inside the sheet
    RECT in{0, 0, ed.right - ed.left, ed.bottom - ed.top};
    if (sheet) {
        int side = in.right > Scaled(600) ? Scaled(56) : Scaled(18);
        InflateRect(&in, -side, 0);
        in.top += Scaled(28);
    } else {
        InflateRect(&in, -Scaled(4), 0);
        in.top += Scaled(2);
    }
    if (in.right > in.left && in.bottom > in.top) SendMessageW(g_edit, EM_SETRECT, 0, (LPARAM)&in);
    InvalidateRect(g_main, nullptr, TRUE);
}

static void PaintDesk(HDC dc) {
    RECT rc;
    GetClientRect(g_main, &rc);
    if (IsRectEmpty(&g_sheet)) {
        FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
        return;
    }
    FillRect(dc, &rc, g_deskBrush);
    // a soft shadow and a thin edge around the sheet
    RECT s = g_sheet;
    HBRUSH shadow = CreateSolidBrush(kShadow), edge = CreateSolidBrush(kSheetEdge);
    RECT sh{s.left - 1, s.top + 2, s.right + 3, s.bottom};
    FillRect(dc, &sh, shadow);
    RECT e{s.left - 1, s.top - 1, s.right + 1, s.bottom};
    FrameRect(dc, &e, edge);
    DeleteObject(shadow);
    DeleteObject(edge);
}

static bool ProtectedEditAllowed(const ENPROTECTED* ep) {
    if (g_allowProtected || g_busy) return true;
    // allow changes that cover whole markers; refuse changes inside a marker
    std::wstring t = RawText(g_edit);
    LONG a = ep->chrg.cpMin, b = ep->chrg.cpMax;
    for (auto& mk : g_map.markers) {
        size_t p = 0;
        while ((p = t.find(mk.text, p)) != std::wstring::npos) {
            LONG ms = (LONG)p, me = (LONG)(p + mk.text.size());
            bool insideA = a > ms && a < me, insideB = b > ms && b < me;
            if (insideA || insideB) return false;
            p = me;
        }
    }
    return true;
}

static const UINT_PTR kGuardTimer = 0xB7;
// Windows is closing, or an installer asks to. No questions now: the copies are made (WM_QUERYENDSESSION),
// and the next start offers them.
void EndSession() {
    RememberPosition();
    SaveSettings();
    ExitProcess(0);
}

// ---------------------------------------------------------------- which page editor
// Doc's own one (ownedit.cpp) is the usual one since 3.7.0: with a screen reader it turns a page and opens a document in less than
// half the time, and no update of Windows changes it. Windows' Rich Edit shows fonts, sizes and bold on the screen and can be chosen
// in Preferences. It is tried with a small page first (EditorWorks); when it is missing, gives something else back, or stopped the
// program the last time, the pages are in the own editor all the same.
std::wstring g_editorWhy;           // why the own editor is in use; empty when the user chose it or it is not in use
std::wstring g_editorChoice;        // --editor own / windows, for the self-test

static HMODULE SystemLibrary(const wchar_t* name) {
    HMODULE m = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return m ? m : LoadLibraryW(name);
}

static void MakeEditors(bool again) {
    if (again) {
        DestroyWindow(g_edit);
        DestroyWindow(g_hidden);
    }
    g_edit = g_hidden = nullptr;
    g_editorWhy.clear();
    bool own = g_editorChoice == L"own" || (g_editorChoice.empty() && g_set.ownEditor);
    if (!own) {
        if (!again && !g_autoTest && IniGet(L"Editor", L"Trying", L"0") == L"1") {
            g_editorWhy = L"it stopped the program the last time";
            IniSet(L"Editor", L"Trying", L"0");  // the next start tries it again
            own = true;
        }
    }
    if (!own) {
        if (!g_autoTest) IniSet(L"Editor", L"Trying", L"1");
        SystemLibrary(L"Msftedit.dll");
        g_edit = CreateWindowExW(0, TextClass(MSFTEDIT_CLASS), L"",
                                 WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_NOHIDESEL | ES_SAVESEL | WS_TABSTOP,
                                 0, 0, 900, 600, g_main, (HMENU)(UINT_PTR)IDC_EDIT, g_inst, nullptr);  // wide enough for the test page
        g_hidden = CreateWindowExW(0, MSFTEDIT_CLASS, L"", WS_CHILD | ES_MULTILINE, 0, 0, 600, 400, g_main,
                                   (HMENU)(UINT_PTR)IDC_HIDDEN, g_inst, nullptr);
        if (g_edit) PrepareRich(g_edit);
        if (g_hidden) PrepareRich(g_hidden);
        if (!EditorWorks(g_edit, g_hidden, g_editorWhy)) {
            if (g_edit) DestroyWindow(g_edit);
            if (g_hidden) DestroyWindow(g_hidden);
            g_edit = g_hidden = nullptr;
            own = true;
        }
        if (!g_autoTest) IniSet(L"Editor", L"Trying", L"0");
    }
    if (own) {
        g_edit = CreateOwnEditor(g_main, IDC_EDIT, true, g_inst);
        g_hidden = CreateOwnEditor(g_main, IDC_HIDDEN, false, g_inst);
    }
    SendMessageW(g_edit, EM_SETUNDOLIMIT, 200, 0);
    SendMessageW(g_edit, EM_SETEVENTMASK, 0, g_eventMask);
    SendMessageW(g_edit, EM_SETTARGETDEVICE, 0, 0);
    g_editProc = (WNDPROC)SetWindowLongPtrW(g_edit, GWLP_WNDPROC, (LONG_PTR)EditSubclass);
    SetTextSource(g_edit, &g_docText);
    g_tomHidden = false;
}

static void SwitchEditor() {
    LONG caret = Caret();
    CommitPage();
    MakeEditors(true);
    LayoutWindow();
    if (g_zoom != 100) SendMessageW(g_edit, EM_SETZOOM, g_zoom, 100);
    ShowPage(g_page, caret, 0);
    SetFocus(g_edit);
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        g_main = hwnd;
        MakeEditors(false);
        g_status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, hwnd,
                                   (HMENU)(UINT_PTR)IDC_STATUS, g_inst, nullptr);
        CheckMenuItem(GetMenu(hwnd), IDM_VIEW_STATUS, g_statusVisible ? MF_CHECKED : MF_UNCHECKED);
        RefreshRecentMenu();
        g_deskBrush = CreateSolidBrush(kDesk);
        ApplyTitleBarColour();
        LayoutWindow();
        ResetDocument();
        return 0;
    }
    case WM_SIZE: LayoutWindow(); return 0;
    case WM_ERASEBKGND: PaintDesk((HDC)wp); return 1;
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED:
        ApplyTitleBarColour();
        LayoutWindow();
        break;
    case WM_DPICHANGED: {
        RECT* r = (RECT*)lp;
        SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        LayoutWindow();
        return 0;
    }
    case WM_SETFOCUS: SetFocus(g_edit); return 0;
    case WM_ACTIVATE:
        if (LOWORD(wp) != WA_INACTIVE) {
            if (WantsTextClass(g_edit) && g_doc.PageCount() > 0) SwitchEditor();  // NVDA was started after this program
            SetFocus(g_edit);
        }
        return 0;
    case WM_COMMAND:
        if ((HWND)lp == g_edit) {
            if (HIWORD(wp) == EN_CHANGE) TextMayChange changed(g_edit);
            if (HIWORD(wp) == EN_CHANGE && !g_busy) {
                if (!g_partOfStep) g_undoing = false;
                EndAllPages(false);
                UpdateTitle();
                TextWasChanged(g_edit);
                if (!g_autoTest) { PostMessageW(hwnd, WM_PAGEFILLS, 0, 0); SetTimer(g_edit, kFillTimer, 600, nullptr); }
            }
            return 0;
        }
        HandleCommand(LOWORD(wp));
        return 0;
    case WM_NOTIFY: {
        NMHDR* nh = (NMHDR*)lp;
        if (nh->hwndFrom != g_edit) break;
        if (nh->code == EN_PROTECTED) return ProtectedEditAllowed((ENPROTECTED*)lp) ? 0 : 1;
        if (nh->code == EN_SELCHANGE && !g_busy) {
            SELCHANGE* sc = (SELCHANGE*)lp;
            if (sc->chrg.cpMin != g_all.shown.cpMin || sc->chrg.cpMax != g_all.shown.cpMax) {
                if (g_all.part && (AtEdge(sc->chrg.cpMin) || AtEdge(sc->chrg.cpMax))) { g_all.caret = ActiveEnd(sc->chrg); g_all.shown = sc->chrg; }
                else EndAllPages(false);
            }
            if (sc->chrg.cpMin == sc->chrg.cpMax) {
                // never type into a marker's protected, superscript format
                CHARFORMAT2W cf{};
                cf.cbSize = sizeof(cf);
                SendMessageW(g_edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&cf);
                if (cf.dwEffects & CFE_PROTECTED) {
                    CHARFORMAT2W nf{};
                    nf.cbSize = sizeof(nf);
                    nf.dwMask = CFM_PROTECTED | CFM_SUPERSCRIPT;
                    nf.dwEffects = 0;
                    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&nf);
                }
            }
            ReportTableMove();
            UpdateStatus();
            TextSelectionMoved(g_edit);
        }
        return 0;
    }
    case WM_TIMER:
        if (wp == kGuardTimer) { GuardTimer(); return 0; }
        break;
    case WM_PAGEFILLS: FillCheck(false); return 0;
    case WM_WORDKEPT: GuardWordKept(wp, lp); return 0;
    case WM_QUERYENDSESSION: GuardKeepAll(); return TRUE;  // nothing is lost, so an update need not wait
    case WM_ENDSESSION: if (wp) EndSession(); return 0;
    case WM_CLOSE:
        if (ConfirmDiscard()) {
            RememberPosition();
            SaveSettings();
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    g_inst = inst;
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    OleInitialize(nullptr);
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring testLog, testDir, openFile, newFrom, newSay;
    bool restarted = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--selftest" && i + 2 < argc) { testLog = argv[i + 1]; testDir = argv[i + 2]; i += 2; g_autoTest = true; }
        else if (a == L"--restarted") restarted = true;  // by Windows, see GuardStart
        else if (a == L"--editor" && i + 1 < argc) g_editorChoice = argv[++i];
        else if (a == L"--test-microphone" && i + 1 < argc) snd::g_testMicrophone = argv[++i];
        else if (a == L"--new-from" && i + 2 < argc) { newFrom = argv[i + 1]; newSay = argv[i + 2]; i += 2; }  // from PDF, see TakeHandedOver
        else openFile = a;
    }
    LocalFree(argv);
    if (!openFile.empty() && !g_autoTest && !OwnFile(openFile)) return StartApp(AppFor(openFile), L"\"" + openFile + L"\"") ? 0 : 1;
    if (ThisApp() != APP_DOC && !g_autoTest) g_editorChoice = L"own";  // its page editor is never seen here, so nothing of Windows is needed for it
    LoadSettings();
    LoadNvda();
    StartSpeechThread();
    ListMenus();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXICON),
                                 GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"AccessibleOfficeDoc";
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
    RegisterClassExW(&wc);
    HWND hwnd = CreateWindowExW(0, L"AccessibleOfficeDoc", AppTitle(APP_DOC).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                1000, 760, nullptr, nullptr, inst, nullptr);
    if (!hwnd) return 1;
    FilesStart(SpeakNow);
    GuardStart(restarted);
    if (restarted && !GuardHasOffer()) { GuardEnd(); return 0; }  // nothing to bring back
    if (g_autoTest) {
        int rc = RunSelfTest(testLog, testDir);
        DestroyWindow(hwnd);
        OleUninitialize();
        return rc;
    }
    if (ThisApp() == APP_DOC) {
        // The window comes when the document is in it. While a file is read the program could not answer a screen reader that asks about the page.
        if (show == SW_SHOWMAXIMIZED) g_showHow = show;
        bool minimized = show == SW_SHOWMINIMIZED || show == SW_MINIMIZE || show == SW_SHOWMINNOACTIVE;
        if (minimized) ShowWindow(hwnd, show);
        LayoutWindow();
        if (!newFrom.empty()) TakeHandedOver(newFrom, newSay);
        else if (!openFile.empty()) OpenPath(openFile, false);
        if (!minimized && !IsWindowVisible(hwnd)) ShowWordWindow();
    } else if (openFile.empty() || !OpenPath(openFile, false)) {
        if (ThisApp() == APP_SHEET) NewWorkbook(); else if (ThisApp() == APP_SLIDE) NewDeck(); else EmptyPdf();
    }
    SetTimer(g_main, kGuardTimer, 5000, nullptr);
    GuardOffer();
    if (!g_editorWhy.empty() && IniGet(L"Editor", L"Told", L"") != g_editorWhy) {
        IniSet(L"Editor", L"Told", g_editorWhy);
        Msg(L"The page editor of Windows does not work here as Doc needs it (" + g_editorWhy +
            L"). Doc uses its own page editor now. Everything can be written and saved as before; fonts, sizes and bold are kept and spoken, but not shown on the screen.", MB_ICONINFORMATION);
    }
    HACCEL accel = LoadAcceleratorsW(inst, MAKEINTRESOURCEW(IDR_ACCEL));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN || msg.message == WM_CHAR || msg.message == WM_COMMAND) GuardKey();
        if (BackspaceWaiting() && (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN)) FlushBackspace();
        bool book = WorkbookOpen() && (msg.hwnd == g_book || IsChild(g_book, msg.hwnd));
        bool deck = DeckOpen() && (msg.hwnd == g_slideWin || IsChild(g_slideWin, msg.hwnd) || msg.hwnd == SlideShowWindow());
        bool pdf = PdfOpen() && (msg.hwnd == g_pdfWin || IsChild(g_pdfWin, msg.hwnd));
        if (QuickKeys(&msg)) continue;
        if (pdf ? !PdfKeys(&msg) : deck ? !SlideKeys(&msg) : book ? !SheetKeys(&msg) : !TranslateAcceleratorW(hwnd, accel, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    PrintWait();
    GuardEnd();
    OleUninitialize();
    return (int)msg.wParam;
}
