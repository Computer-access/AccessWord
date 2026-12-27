#include "guard.h"

#include <algorithm>
#include <exception>
#include <memory>

#include "app.h"
#include "apps.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "recover.h"
#include "resource.h"
#include "sheetui.h"
#include "slideui.h"
#include "xml.h"

std::wstring AppFolder();                             // main.cpp: the folder Accessible Office in %APPDATA%
bool OpenKept(const Kept& k);
void SpeakNow(const std::wstring& s);                 // from any thread
std::wstring SpeechState();
extern std::wstring g_editorWhy;

namespace {

ULONGLONG g_lastKey, g_lastCopy[3];
DWORD g_cost[3];                  // how long a copy took
bool g_writing = false;           // a document is being copied by the other thread
WPARAM g_generation = 1;          // copies begun before a save or a close do not count
bool g_busy = false;
HANDLE g_watchEnd;

std::wstring LogPath() { return AppFolder() + L"\\problems.txt"; }

// A line in problems.txt. Only functions that work even when the program is damaged.
void Note(const wchar_t* line) {
    static wchar_t path[MAX_PATH * 2];
    if (!path[0]) wcsncpy(path, LogPath().c_str(), MAX_PATH * 2 - 1);
    HANDLE h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size;
    if (GetFileSizeEx(h, &size) && size.QuadPart > 200000) {
        CloseHandle(h);
        h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    static wchar_t w[1200];
    static char u[3600];
    int n = swprintf(w, 1200, L"%04d-%02d-%02d %02d:%02d  " APP_VERSION_W L"  %ls\r\n", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, line);
    if (n > 0) {
        int b = WideCharToMultiByte(CP_UTF8, 0, w, n, u, sizeof u, nullptr, nullptr);
        DWORD done;
        WriteFile(h, u, (DWORD)b, &done, nullptr);
    }
    CloseHandle(h);
}

void WhereIs(void* at, wchar_t* out, size_t n) {
    HMODULE m = nullptr;
    wchar_t name[MAX_PATH] = L"?";
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)at, &m)) GetModuleFileNameW(m, name, MAX_PATH);
    const wchar_t* s = wcsrchr(name, L'\\');
    swprintf(out, n, L"%ls+%llx", s ? s + 1 : name, (unsigned long long)((char*)at - (char*)m));
}

LONG WINAPI Crashed(EXCEPTION_POINTERS* e) {
    static LONG once;
    if (InterlockedExchange(&once, 1)) return EXCEPTION_CONTINUE_SEARCH;
    static wchar_t where[400], line[600];
    WhereIs(e->ExceptionRecord->ExceptionAddress, where, 400);
    swprintf(line, 600, L"The program stopped: %08lx in %ls", e->ExceptionRecord->ExceptionCode, where);
    Note(line);
    // when the page editor of Windows is to blame, the next start uses the own one
    if (_wcsnicmp(where, L"msftedit", 8) == 0) WritePrivateProfileStringW(L"Editor", L"Trying", L"1", SettingsFile().c_str());
    return EXCEPTION_CONTINUE_SEARCH;  // Windows Error Reporting, and the restart that was asked for
}

void Ended() {
    Note(L"The program stopped: an error that nothing handled");
    RaiseException(0xE0AC0001, EXCEPTION_NONCONTINUABLE, 0, nullptr);
}

// The window should answer at any time. When it does not, a blind user hears nothing at all, so this thread
// says it. Copies of the work are at most a minute old.
DWORD WINAPI Watch(LPVOID) {
    int silent = 0;
    bool told = false;
    ULONGLONG since = 0;
    while (WaitForSingleObject(g_watchEnd, 1000) == WAIT_TIMEOUT) {
        DWORD_PTR r;
        ULONGLONG t = GetTickCount64();
        if (SendMessageTimeoutW(g_main, WM_NULL, 0, 0, SMTO_BLOCK, 4000, &r)) {
            if (told) {
                SpeakNow(L"Accessible Office is ready again.");
                wchar_t b[100];
                swprintf(b, 100, L"The window did not answer for %llu seconds", (GetTickCount64() - since) / 1000);
                Note(b);
            }
            silent = 0;
            told = false;
            continue;
        }
        if (!IsWindow(g_main)) return 0;
        if (!silent++) since = t;
        if (IsDebuggerPresent()) continue;
        ULONGLONG s = (GetTickCount64() - since) / 1000;
        if (silent == 1) { SpeakNow(L"Accessible Office is working. Please wait."); told = true; }
        else if (s >= 60 && silent % 12 == 0) {
            SpeakNow(L"Accessible Office still does not answer. If it goes on, close it with Alt+F4 and start it again: it will offer the copy it keeps of your work.");
            if (silent == 12) Note(L"The window has not answered for a minute");
        } else if (silent % 4 == 0) SpeakNow(L"Still working.");
    }
    return 0;
}

std::wstring Ext(const std::wstring& p, const wchar_t* def) {
    size_t dot = p.find_last_of(L'.');
    if (dot == std::wstring::npos || p.find(L'\\', dot) != std::wstring::npos) return def;
    std::wstring e = p.substr(dot);
    for (auto& c : e) c = (wchar_t)towlower(c);
    return e;
}

struct WordJob { Document d; std::wstring to; WPARAM generation; };
DWORD WINAPI WriteWord(LPVOID p) {
    std::unique_ptr<WordJob> j((WordJob*)p);
    std::wstring err;
    bool ok = SaveDocx(j->d, j->to, err);
    PostMessageW(g_main, WM_WORDKEPT, j->generation, ok);
    return 0;
}

bool Changed(int kind) {
    if (kind == KEPT_WORD) return g_doc.modified || SendMessageW(g_edit, EM_GETMODIFY, 0, 0);
    return kind == KEPT_SHEET ? WorkbookOpen() && g_wb.modified : DeckOpen() && g_deck.Modified();
}

void Copy(int kind, bool now) {
    ULONGLONG t = GetTickCount64();
    if (kind == KEPT_WORD) {
        if (g_writing && !now) return;
        CommitPage();
        std::wstring to = KeepFile(kind, now ? L".now.docx" : L".docx");
        if (now) {
            Document d = g_doc;
            std::wstring err;
            if (SaveDocx(d, to, err)) KeepDone(kind, g_doc.path, g_page);
            ++g_generation;
        } else {
            auto* j = new WordJob{g_doc, to, g_generation};
            HANDLE h = CreateThread(nullptr, 0, WriteWord, j, 0, nullptr);
            if (h) { g_writing = true; SetThreadPriority(h, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(h); } else delete j;
        }
    } else {
        std::wstring err;
        bool sheet = kind == KEPT_SHEET;
        const std::wstring& path = sheet ? g_wb.path : g_deck.path;
        std::wstring to = KeepFile(kind, Ext(path, sheet ? (g_wb.macros ? L".xlsm" : L".xlsx") : (g_deck.macros ? L".pptm" : L".pptx")));
        if (sheet ? g_wb.Save(to, err, true) : g_deck.Save(to, err, true)) KeepDone(kind, path, sheet ? SheetNow() : SlideNow());
    }
    g_lastCopy[kind] = GetTickCount64();
    g_cost[kind] = (DWORD)(g_lastCopy[kind] - t);
}

std::wstring FileVersion(const wchar_t* module) {
    wchar_t path[MAX_PATH];
    HMODULE m = GetModuleHandleW(module);
    if (!m || !GetModuleFileNameW(m, path, MAX_PATH)) return L"";
    DWORD h, n = GetFileVersionInfoSizeW(path, &h);
    std::vector<char> b(n);
    VS_FIXEDFILEINFO* v = nullptr;
    UINT len = 0;
    if (!n || !GetFileVersionInfoW(path, 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&v, &len) || !v) return L"";
    return std::to_wstring(HIWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(HIWORD(v->dwFileVersionLS)) + L"." +
           std::to_wstring(LOWORD(v->dwFileVersionLS));
}

}  // namespace

void GuardStart(bool) {
    if (g_autoTest) return;
    KeepStart(AppFolder() + L"\\Recovery");
    SetUnhandledExceptionFilter(Crashed);
    std::set_terminate(Ended);
    // After an update that restarts Windows, or after a crash, the program is started again with this word;
    // it then offers the work that was not saved.
    typedef HRESULT(WINAPI * Reg)(PCWSTR, DWORD);
    if (Reg reg = (Reg)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "RegisterApplicationRestart")) reg(L"--restarted", 0);
    g_watchEnd = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE t = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    g_lastKey = GetTickCount64();
}

void GuardKey() { g_lastKey = GetTickCount64(); }

void GuardTimer() {
    if (g_autoTest || g_busy) return;
    g_busy = true;
    ULONGLONG now = GetTickCount64();
    for (int k = 0; k < 3; ++k) {
        if (!Changed(k)) continue;
        if (g_lastKey < g_lastCopy[k]) continue;  // nothing new since the last copy
        ULONGLONG age = now - g_lastCopy[k], wait = std::max<ULONGLONG>(60000, (ULONGLONG)g_cost[k] * 100);
        // in a pause of the typing; after three times as long also without one
        if (age < wait || (now - g_lastKey < 1500 && age < 3 * wait)) continue;
        Copy(k, false);
    }
    g_busy = false;
}

void GuardWordKept(WPARAM generation, LPARAM ok) {
    g_writing = false;
    if (generation == g_generation && ok) KeepDone(KEPT_WORD, g_doc.path, g_page);
}

void GuardKeepAll() {
    if (g_autoTest || g_busy) return;
    g_busy = true;
    for (int k = 0; k < 3; ++k) if (Changed(k)) Copy(k, true);
    g_busy = false;
}

void GuardSaved(int kind) {
    if (g_autoTest) return;
    if (kind == KEPT_WORD) ++g_generation;
    KeepForget(kind);
    g_lastCopy[kind] = GetTickCount64();
}

static bool Ours(const Kept& k) { return ThisApp() == (k.kind == KEPT_SHEET ? APP_SHEET : k.kind == KEPT_SLIDES ? APP_SLIDE : APP_DOC); }
bool GuardHasOffer() {
    for (auto& k : KeptFound()) if (Ours(k)) return true;
    return false;
}
void GuardOffer() {
    for (auto& k : KeptFound()) {
        if (!Ours(k)) continue;
        size_t cut = k.path.find_last_of(L"\\/");
        static const wchar_t* what[] = {L"a new document", L"a new workbook", L"a new presentation"};
        std::wstring name = k.path.empty() ? what[k.kind] : k.path.substr(cut == std::wstring::npos ? 0 : cut + 1);
        int r = Msg(L"Accessible Office ended before " + name + L" was saved. A copy of your work was kept (" + k.when +
                    L").\n\nOpen the copy? Your file itself stays as it is until you save.\n\nYes opens the copy. No deletes the copy. Cancel asks again the next time.",
                    MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) continue;
        if (r == IDNO) { KeptDrop(k); continue; }
        if (!OpenKept(k)) continue;
        Copy(k.kind, true);  // this run's own copy, before the old one goes
        KeptDrop(k);
    }
}

void GuardEnd() {
    if (g_autoTest) return;
    if (g_watchEnd) SetEvent(g_watchEnd);
    KeepEnd();
}

std::wstring GuardReport() {
    std::wstring s = L"Accessible Office " APP_VERSION_W L"\r\n";
    // the version that programs are told may be an older one; ntdll knows the real one
    typedef LONG(WINAPI * Ver)(OSVERSIONINFOW*);
    OSVERSIONINFOW o{};
    o.dwOSVersionInfoSize = sizeof(o);
    if (Ver v = (Ver)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) v(&o);
    s += std::wstring(L"Windows ") + (o.dwMajorVersion == 10 && o.dwBuildNumber >= 22000 ? L"11" : std::to_wstring(o.dwMajorVersion)) + L", build " + std::to_wstring(o.dwBuildNumber) + L"\r\n\r\n";
    if (ThisApp() != APP_DOC) {}
    else if (!IsOwnEditor(g_edit)) s += L"Page editor of Doc: the one in Windows (Rich Edit " + FileVersion(L"msftedit.dll") + L"). It was tried at the start and works as it should.\r\n";
    else if (g_editorWhy.empty()) s += L"Page editor of Doc: its own, as chosen in Preferences.\r\n";
    else s += L"Page editor of Doc: its own, because the one in Windows did not pass the trial (" + g_editorWhy + L").\r\n";
    s += SpeechState() + L"\r\n";
    s += L"Letters and alphabetical order of the Indian scripts: Accessible Office's own.\r\n";
    s += L"Files (docx, xlsx, pptx) and formulas: Accessible Office's own.\r\n\r\n";
    std::wstring kept;
    static const wchar_t* what[] = {L"document", L"workbook", L"presentation"};
    for (int k = 0; k < 3; ++k) if (!KeepTime(k).empty()) kept += std::wstring(kept.empty() ? L"" : L"; ") + what[k] + L" at " + KeepTime(k);
    s += L"Copies of unsaved work: " + (kept.empty() ? std::wstring(L"none needed now") : kept) + L".\r\n\r\n";
    std::string log;
    if (ReadWhole(LogPath(), log) && !log.empty()) {
        if (log.size() > 3000) log = log.substr(log.find('\n', log.size() - 3000) + 1);
        s += L"Problems noted before:\r\n" + Utf8ToWide(log);
    } else s += L"No problems were noted.\r\n";
    return s;
}
