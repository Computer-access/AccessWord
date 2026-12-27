#include "apps.h"

#include <windows.h>
#include <objbase.h>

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
    // the program for documents keeps the file names of the time when it was the only one: an update takes their place
    {L"Doc", L"AccessWord.exe", L"settings.ini"},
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

std::wstring AppExe(App a) {
    wchar_t exe[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, exe, MAX_PATH * 4);
    std::wstring dir(exe, n);
    return dir.substr(0, dir.find_last_of(L"\\/") + 1) + kApps[a].exe;
}

App AppFor(const std::wstring& path) { return IsWorkbookPath(path) ? APP_SHEET : IsDeckPath(path) ? APP_SLIDE : IsPdfPath(path) ? APP_PDF : APP_DOC; }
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
        Msg(std::wstring(L"The program ") + AppName(a) + L" could not be started. It belongs in the same folder as this one:\n" + exe + L"\n\nInstalling Accessible Office again brings it back.", MB_ICONERROR);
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
    if (StartApp(a, L"\"" + path + L"\"")) SendSpeech(path.substr(cut == std::wstring::npos ? 0 : cut + 1) + L" opens in " + AppName(a) + L".", true);
    return true;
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
