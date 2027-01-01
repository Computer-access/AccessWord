#include "apps.h"

#include <windows.h>
#include <objbase.h>

#include <vector>

#include "app.h"
#include "files.h"
#include "pdfui.h"
#include "resource.h"
#include "sheetui.h"
#include "slideui.h"

std::wstring AppFolder();  // main.cpp

std::wstring g_started;
bool g_testApart = false;

static const struct { const wchar_t *name, *exe, *settings; } kApps[] = {
    {L"Doc", L"AccessibleDoc.exe", L"settings.ini"},
    {L"Sheet", L"AccessibleSheet.exe", L"sheet.ini"},
    {L"Slide", L"AccessibleSlide.exe", L"slide.ini"},
    {L"PDF", L"AccessiblePDF.exe", L"pdf.ini"},
};

static int g_this = -1;
App ThisApp() {
    if (g_this < 0) {
        g_this = APP_DOC;
        HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_APPKIND), (LPCWSTR)RT_RCDATA);
        HGLOBAL g = r ? LoadResource(nullptr, r) : nullptr;
        const WORD* k = g ? (const WORD*)LockResource(g) : nullptr;
        if (k && SizeofResource(nullptr, r) >= sizeof(WORD) && *k <= APP_PDF) g_this = *k;
    }
    return (App)g_this;
}
void SetThisApp(App a) { g_this = a; }
const wchar_t* AppName(App a) { return kApps[a].name; }
std::wstring AppTitle(App a) { return std::wstring(L"Accessible Office ") + kApps[a].name; }

std::wstring AppExe(App a) {
    wchar_t exe[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 4);
    std::wstring dir(exe, n);
    return dir.substr(0, dir.find_last_of(L"\\/") + 1) + kApps[a].exe;
}

App AppFor(const std::wstring& path) { return IsWorkbookPath(path) ? APP_SHEET : IsDeckPath(path) ? APP_SLIDE : IsPdfPath(path) ? APP_PDF : APP_DOC; }
void Trace(const wchar_t* w) {
    static FILE* f = _wfopen(L"trace.txt", L"a");
    static LARGE_INTEGER q; if (!q.QuadPart) QueryPerformanceFrequency(&q);
    SYSTEMTIME t; GetLocalTime(&t); FILETIME a, b, k, u; GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u);
    if (f) { fwprintf(f, L"%02d:%02d:%02d.%03d cpu %llu ms  %ls\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, (((ULONGLONG)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((ULONGLONG)u.dwHighDateTime << 32 | u.dwLowDateTime)) / 10000, w); fflush(f); }
}
void ComeForward(HWND h, int how) {
    if (!IsWindowVisible(h)) {
        Trace(L"show");
        ShowWindow(h, how);
        Trace(L"shown");
        RedrawWindow(h, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
        Trace(L"drawn");
    } else if (IsIconic(h)) ShowWindow(h, SW_RESTORE);
    SetForegroundWindow(h);
    Trace(L"in front");
    if (GetForegroundWindow() != h) ShowWindow(h, SW_SHOW);
}

bool OwnFile(const std::wstring& path) { return (g_autoTest && !g_testApart) || AppFor(path) == ThisApp(); }

// From the Microsoft Store the four are parts of one package, and Windows itself starts another part: started directly
// it would be the same program as this one for the taskbar. False when this is no package.
static bool StartInPackage(App a, const std::wstring& arguments) {
    static const wchar_t* ids[] = {L"App", L"Sheet", L"Slide", L"PDF"};  // store/make_msix.py
    typedef LONG(WINAPI * Family)(UINT32*, PWSTR);
    Family family = (Family)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetCurrentPackageFamilyName");
    wchar_t name[200];
    UINT32 n = 200;
    if (!family || family(&n, name) != ERROR_SUCCESS) return false;
    // IApplicationActivationManager, called by its place in the table: MinGW does not know it, and of an interface written
    // here GCC would think that nobody implements it, and leave the call out
    typedef HRESULT(STDMETHODCALLTYPE * Activate)(IUnknown*, LPCWSTR, LPCWSTR, int, DWORD*);
    static const GUID cls = {0x45BA127D, 0x10A8, 0x46EA, {0x8A, 0xB7, 0x56, 0xEA, 0x90, 0x78, 0x94, 0x3C}}, iid = {0x2E941141, 0x7F97, 0x4756, {0xBA, 0x1D, 0x9D, 0xEC, 0xDE, 0x89, 0x4A, 0x3D}};
    IUnknown* x = nullptr;
    if (FAILED(CoCreateInstance(cls, nullptr, CLSCTX_LOCAL_SERVER, iid, (void**)&x)) || !x) return false;
    CoAllowSetForegroundWindow(x, nullptr);
    DWORD pid = 0;
    HRESULT hr = (*(Activate**)x)[3](x, (std::wstring(name) + L"!" + ids[a]).c_str(), arguments.c_str(), 0, &pid);
    x->Release();
    if (SUCCEEDED(hr) && pid) AllowSetForegroundWindow(pid);
    return SUCCEEDED(hr);
}

bool StartApp(App a, const std::wstring& arguments) {
    if (g_autoTest) { g_started = std::wstring(AppName(a)) + L" " + arguments; return true; }
    if (StartInPackage(a, arguments)) return true;
    std::wstring exe = AppExe(a), line = L"\"" + exe + L"\" " + arguments;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &line[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Msg(L"The program " + AppTitle(a) + L" could not be started. It belongs in the same folder as this one:\n" + exe + L"\n\nInstalling Accessible Office again brings it back.", MB_ICONERROR);
        return false;
    }
    AllowSetForegroundWindow(pi.dwProcessId);  // its window comes to the front
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool OpenElsewhere(const std::wstring& path) {
    if (OwnFile(path)) return false;
    App a = AppFor(path);
    size_t cut = path.find_last_of(L"\\/");
    if (StartApp(a, L"\"" + path + L"\"")) SendSpeech(path.substr(cut == std::wstring::npos ? 0 : cut + 1) + L" opens in " + AppTitle(a) + L".", true);
    return true;
}

static bool There(const std::wstring& path) { return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::vector<std::wstring> FilesIn(const std::wstring& dir) {
    std::vector<std::wstring> v;
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return v;
    do if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) v.push_back(f.cFileName);
    while (FindNextFileW(h, &f));
    FindClose(h);
    return v;
}

void TakeOverFolder(const std::wstring& old, const std::wstring& now, bool copy) {
    if (!There(old)) return;
    if (copy ? There(now) : MoveFileExW(old.c_str(), now.c_str(), 0) != 0) return;
    // the folder is in use, perhaps by the old version that still runs, or was so the last time: one file after the other
    CreateDirectoryW(now.c_str(), nullptr);
    for (auto& f : FilesIn(old)) CopyFileW((old + L"\\" + f).c_str(), (now + L"\\" + f).c_str(), TRUE);
    std::wstring from = old + L"\\Recovery", to = now + L"\\Recovery";
    CreateDirectoryW(to.c_str(), nullptr);
    std::vector<std::wstring> kept = FilesIn(from);
    for (auto& f : kept)  // a program that runs holds its .lock, see recover.cpp; its copies stay with it
        if (f.size() > 5 && f.compare(f.size() - 5, 5, L".lock") == 0 && !DeleteFileW((from + L"\\" + f).c_str())) return;
    for (auto& f : FilesIn(from)) CopyFileW((from + L"\\" + f).c_str(), (to + L"\\" + f).c_str(), TRUE);
    if (copy) return;
    for (auto& f : FilesIn(from)) if (There(to + L"\\" + f)) DeleteFileW((from + L"\\" + f).c_str());
    for (auto& f : FilesIn(old)) if (There(now + L"\\" + f)) DeleteFileW((old + L"\\" + f).c_str());
    RemoveDirectoryW(from.c_str());
    RemoveDirectoryW(old.c_str());
}

// Windows keeps an .ini file in the letters of one country, and names of files in Kannada came back as question marks. It keeps
// every letter when the file begins as UTF-16.
static void AllLetters(const std::wstring& path) {
    std::string old;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && !ReadWhole(path, old)) return;
    if (old.size() >= 2 && old[0] == '\xFF' && old[1] == '\xFE') return;
    std::wstring w(1, L'\xFEFF');
    if (!old.empty()) {
        std::wstring x(old.size(), L'\0');
        x.resize((size_t)std::max(0, MultiByteToWideChar(CP_ACP, 0, old.data(), (int)old.size(), &x[0], (int)x.size())));
        w += x;
    }
    HANDLE h = CreateFileW((path + L".new").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD n = 0, all = (DWORD)(w.size() * sizeof(wchar_t));
    bool ok = WriteFile(h, w.data(), all, &n, nullptr) && n == all;
    CloseHandle(h);
    if (!ok || !MoveFileExW((path + L".new").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW((path + L".new").c_str());
}

// Each program has settings of its own, also the recent files and the places in them. The first time they begin with
// what version 3.0, one program for all kinds, had written.
std::wstring SettingsFile() {
    std::wstring own = AppFolder() + L"\\" + kApps[ThisApp()].settings;
    static bool looked;
    if (!looked && !g_autoTest) {
        looked = true;
        if (ThisApp() != APP_DOC && GetFileAttributesW(own.c_str()) == INVALID_FILE_ATTRIBUTES)
            CopyFileW((AppFolder() + L"\\" + kApps[APP_DOC].settings).c_str(), own.c_str(), TRUE);
        AllLetters(own);
    }
    return own;
}

const wchar_t* OpenFilter() {
    switch (ThisApp()) {
    case APP_SHEET: return L"Excel workbooks (*.xlsx;*.xls;*.csv)\0*.xlsx;*.xls;*.xlsm;*.xltx;*.xltm;*.xlt;*.csv;*.tsv\0";
    case APP_SLIDE: return L"PowerPoint presentations (*.pptx;*.ppt)\0*.pptx;*.ppt;*.pptm;*.ppsx;*.pps;*.ppsm;*.potx;*.potm;*.pot\0";
    case APP_PDF: return L"PDF files (*.pdf)\0*.pdf\0";
    default: return L"Word documents and texts (*.docx;*.doc;*.rtf;*.txt)\0*.docx;*.doc;*.dotx;*.docm;*.dot;*.rtf;*.txt;*.md;*.htm;*.html\0All other files (*.*)\0*.*\0";
    }
}
