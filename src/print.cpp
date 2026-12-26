#include "print.h"

#include <commdlg.h>

#include <algorithm>

#include "app.h"
#include "guard.h"

static HANDLE g_printing;

static Paper PaperOf(HDC dc) {
    Paper p;
    p.dx = std::max(1, GetDeviceCaps(dc, LOGPIXELSX));
    p.dy = std::max(1, GetDeviceCaps(dc, LOGPIXELSY));
    p.w = GetDeviceCaps(dc, PHYSICALWIDTH);
    p.h = GetDeviceCaps(dc, PHYSICALHEIGHT);
    p.offX = GetDeviceCaps(dc, PHYSICALOFFSETX);
    p.offY = GetDeviceCaps(dc, PHYSICALOFFSETY);
    if (p.w <= 0 || p.h <= 0) { p.w = GetDeviceCaps(dc, HORZRES); p.h = GetDeviceCaps(dc, VERTRES); p.offX = p.offY = 0; }
    return p;
}

static void DrawPage(HDC dc, const Paper& p, PrintJob& job, int page) {
    int saved = SaveDC(dc);
    SetViewportOrgEx(dc, -p.offX, -p.offY, nullptr);
    SetBkMode(dc, TRANSPARENT);
    job.draw(dc, p, page);
    RestoreDC(dc, saved);
}

struct Run2 { HDC dc; PrintJob job; int from = 0, to = 0, copies = 1; std::wstring file; };

static int Print(Run2& r) {  // pages, or -1
    Paper p = PaperOf(r.dc);
    int n = r.job.layout(r.dc, p);
    int a = r.from > 0 ? r.from - 1 : 0, b = r.to > 0 ? std::min(r.to, n) : n;
    if (a >= b) return 0;
    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = r.job.name.c_str();
    if (!r.file.empty()) di.lpszOutput = r.file.c_str();
    if (StartDocW(r.dc, &di) <= 0) return -1;
    int done = 0;
    for (int c = 0; c < std::max(1, r.copies); ++c)
        for (int i = a; i < b; ++i) {
            if (StartPage(r.dc) <= 0) { AbortDoc(r.dc); return -1; }
            DrawPage(r.dc, p, r.job, i);
            if (EndPage(r.dc) <= 0) { AbortDoc(r.dc); return -1; }
            ++done;
        }
    return EndDoc(r.dc) > 0 ? done : -1;
}

static DWORD WINAPI PrintThread(LPVOID l) {
    std::unique_ptr<Run2> r((Run2*)l);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int n = Print(*r);
    DeleteDC(r->dc);
    SpeakNow(n < 0 ? std::wstring(L"The printer did not take the pages, or printing was cancelled.") : n == 0 ? std::wstring(L"There are no such pages. Nothing was printed.")
             : std::to_wstring(n) + (n == 1 ? L" page" : L" pages") + L" sent to the printer.");
    CoUninitialize();
    return 0;
}

static void Want(HGLOBAL mode, const PrintJob& job) {  // the sheet of the document as the first choice
    if (!mode || !job.width || !job.height) return;
    DEVMODEW* m = (DEVMODEW*)GlobalLock(mode);
    if (!m) return;
    int w = std::min(job.width, job.height), h = std::max(job.width, job.height);
    m->dmFields |= DM_ORIENTATION;
    m->dmOrientation = job.width > job.height ? DMORIENT_LANDSCAPE : DMORIENT_PORTRAIT;
    static const struct { int w, h; short id; } kinds[] = {{11906, 16838, DMPAPER_A4}, {12240, 15840, DMPAPER_LETTER}, {12240, 20160, DMPAPER_LEGAL}, {8391, 11906, DMPAPER_A5}, {16838, 23811, DMPAPER_A3}};
    for (auto& k : kinds) if (std::abs(k.w - w) < 60 && std::abs(k.h - h) < 60) { m->dmFields |= DM_PAPERSIZE; m->dmPaperSize = k.id; }
    GlobalUnlock(mode);
}

void StartPrint(HWND owner, PrintJob job) {
    if (g_printing && WaitForSingleObject(g_printing, 0) == WAIT_TIMEOUT) { Msg(L"The pages before are still on their way to the printer. Try again in a moment.", MB_ICONINFORMATION, owner); return; }
    if (g_printing) { CloseHandle(g_printing); g_printing = nullptr; }
    if (g_autoTest) {
        int n = 0;
        auto w = PrintWords(job, n);
        g_lastSpoken = std::to_wstring(n) + L" pages. ";
        for (auto& t : w) g_lastSpoken += t + L" | ";
        return;
    }
    static HGLOBAL mode, names;  // the printer that was chosen before
    if (!mode) {
        PRINTDLGW d{};
        d.lStructSize = sizeof(d);
        d.Flags = PD_RETURNDEFAULT;
        if (PrintDlgW(&d)) { mode = d.hDevMode; names = d.hDevNames; }
    }
    Want(mode, job);
    PRINTDLGW d{};
    d.lStructSize = sizeof(d);
    d.hwndOwner = owner;
    d.hDevMode = mode;
    d.hDevNames = names;
    d.Flags = PD_RETURNDC | PD_NOSELECTION;
    d.nFromPage = d.nToPage = 1;
    d.nMinPage = 1;
    d.nMaxPage = 9999;
    d.nCopies = 1;
    BOOL ok = PrintDlgW(&d);
    mode = d.hDevMode;
    names = d.hDevNames;
    if (!ok || !d.hDC) {
        DWORD e = CommDlgExtendedError();
        if (e || ok) Msg(e == PDERR_NODEFAULTPRN || e == PDERR_NODEVICES ? L"No printer is set up in Windows. Add one in Windows Settings, Bluetooth and devices, Printers and scanners. \"Microsoft Print to PDF\" there makes a PDF file."
                                                                          : L"Windows could not open the printer.", MB_ICONERROR, owner);
        return;
    }
    auto* r = new Run2{d.hDC, std::move(job)};
    if (d.Flags & PD_PAGENUMS) { r->from = d.nFromPage; r->to = d.nToPage; }
    r->copies = d.nCopies;
    SendSpeech(L"Printing...", true);
    g_printing = CreateThread(nullptr, 8 << 20, PrintThread, r, 0, nullptr);
    if (!g_printing) { DeleteDC(r->dc); delete r; }
}

void PrintWait() {
    if (!g_printing) return;
    if (WaitForSingleObject(g_printing, 500) == WAIT_TIMEOUT) { SpeakNow(L"Finishing the printing..."); WaitForSingleObject(g_printing, 120000); }
}

int PrintTo(const std::wstring& printer, const std::wstring& file, PrintJob& job) {
    HANDLE h = nullptr;
    HGLOBAL g = nullptr;
    if (OpenPrinterW((LPWSTR)printer.c_str(), &h, nullptr)) {
        LONG n = DocumentPropertiesW(nullptr, h, (LPWSTR)printer.c_str(), nullptr, nullptr, 0);
        if (n > 0 && (g = GlobalAlloc(GHND, n))) { DocumentPropertiesW(nullptr, h, (LPWSTR)printer.c_str(), (DEVMODEW*)GlobalLock(g), nullptr, DM_OUT_BUFFER); GlobalUnlock(g); }
        ClosePrinter(h);
    }
    Want(g, job);
    HDC dc = CreateDCW(L"WINSPOOL", printer.c_str(), nullptr, g ? (DEVMODEW*)GlobalLock(g) : nullptr);
    if (g) { GlobalUnlock(g); GlobalFree(g); }
    if (!dc) return -1;
    Run2 r{dc, job};
    r.file = file;
    int n = Print(r);
    DeleteDC(dc);
    return n;
}

std::vector<std::wstring> WrapText(HDC dc, const std::wstring& t, int width) {
    std::vector<std::wstring> v;
    auto wide = [&](const std::wstring& s) { SIZE z{0, 0}; GetTextExtentPoint32W(dc, s.c_str(), (int)s.size(), &z); return z.cx; };
    std::wstring line;
    for (size_t i = 0; i <= t.size();) {
        if (i == t.size() || t[i] == L'\n' || t[i] == L'\v') { v.push_back(line); line.clear(); ++i; continue; }
        if (t[i] == L'\r') { ++i; continue; }
        size_t e = i;
        while (e < t.size() && t[e] == L' ') ++e;
        while (e < t.size() && t[e] != L' ' && t[e] != L'\n' && t[e] != L'\v' && t[e] != L'\r') ++e;
        std::wstring word = t.substr(i, e - i);
        if (!line.empty() && wide(line + word) > width) { v.push_back(line); line.clear(); word.erase(0, word.find_first_not_of(L' ') == std::wstring::npos ? word.size() : word.find_first_not_of(L' ')); }
        while (word.size() > 1 && wide(word) > width) {
            int fit = 1;
            SIZE z;
            GetTextExtentExPointW(dc, word.c_str(), (int)word.size(), width, &fit, nullptr, &z);
            auto stops = LetterStops(word, 0, (long)word.size());
            fit = std::max(1, std::min(fit, (int)word.size() - 1));
            while (fit > 1 && !stops[fit]) --fit;
            v.push_back(word.substr(0, fit));
            word.erase(0, fit);
        }
        line += word;
        i = e;
    }
    return v;
}

static int CALLBACK Gather(HDC, HANDLETABLE*, const ENHMETARECORD* e, int, LPARAM l) {
    if (e->iType == EMR_EXTTEXTOUTW) {
        auto* t = (const EMREXTTEXTOUTW*)e;
        if (!(t->emrtext.fOptions & ETO_GLYPH_INDEX)) *(std::wstring*)l += std::wstring((const wchar_t*)((const char*)e + t->emrtext.offString), t->emrtext.nChars) + L"\x1F";
    }
    return 1;
}
std::vector<std::wstring> PrintWords(PrintJob& job, int& pages) {
    std::vector<std::wstring> v;
    HDC ref = GetDC(nullptr);
    Paper p;
    p.dx = p.dy = 96;
    p.w = p.X(job.width ? job.width : 11906);
    p.h = p.Y(job.height ? job.height : 16838);
    pages = job.layout(ref, p);
    for (int i = 0; i < pages; ++i) {
        HDC m = CreateEnhMetaFileW(ref, nullptr, nullptr, nullptr);
        DrawPage(m, p, job, i);
        HENHMETAFILE f = CloseEnhMetaFile(m);
        std::wstring t;
        EnumEnhMetaFile(nullptr, f, Gather, &t, nullptr);
        DeleteEnhMetaFile(f);
        v.push_back(t);
    }
    ReleaseDC(nullptr, ref);
    return v;
}
