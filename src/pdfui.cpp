// The PDF window: the whole text of the file in one read-only Rich Edit, so the screen reader can read on from page to page.
// The file is read in a thread of its own; the window never waits for it. See HANDOFF.md, "PDF files".

#include "pdfui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <richedit.h>
#include <richole.h>
#include <shellapi.h>
#include <tom.h>

#include <algorithm>
#include <cwctype>
#include <memory>

#include "app.h"
#include "looks.h"
#include "textacc.h"
#include "apps.h"
#include "context.h"
#include "quick.h"
#include "docx.h"
#include "pdfres.h"
#include "quickres.h"
#include "sheetres.h"
#include "xml.h"

using namespace pdf;

HWND g_pdfWin, g_pdfText;

// ---------------------------------------------------------------- reading the file in the background
namespace {
enum JobState { J_OPENING, J_PAGES, J_DONE, J_FAILED, J_PASSWORD, J_LOCKED, J_NOFILE };
struct Facts {
    std::wstring title, author, language;
    std::string version;
    int count = 0;
    bool tagged = false, mayCopy = true, form = false, oldFont = false, repaired = false, locked = false;
    std::vector<std::wstring> labels;
    std::vector<Mark> marks;
};
struct Job {  // the thread and the window both hold it, so that neither waits for the other to end
    std::wstring path;
    std::string password;
    Reader reader;                 // only the thread uses it, but for "stop"
    CRITICAL_SECTION lock;
    HANDLE changed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    JobState state = J_OPENING;
    std::vector<Page> pages;       // new ones, taken by the window
    Facts facts;
    int read = 0;
    Job() { InitializeCriticalSection(&lock); }
    ~Job() { DeleteCriticalSection(&lock); CloseHandle(changed); }
    void Set(JobState s) { EnterCriticalSection(&lock); state = s; LeaveCriticalSection(&lock); SetEvent(changed); }
    JobState State() { EnterCriticalSection(&lock); JobState s = state; LeaveCriticalSection(&lock); return s; }
};
}  // namespace
static const UINT kMorePages = WM_APP + 7;

static bool ReadFileBytes(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER z;
    bool ok = GetFileSizeEx(h, &z) && z.QuadPart < (3ll << 30);
    if (ok) {
        try { out.resize((size_t)z.QuadPart); } catch (const std::bad_alloc&) { ok = false; }
        size_t at = 0;
        DWORD got = 1;
        while (ok && at < out.size() && got) { ok = ReadFile(h, &out[at], (DWORD)std::min<size_t>(out.size() - at, 1 << 24), &got, nullptr); at += got; }
        if (ok) out.resize(at);
    }
    CloseHandle(h);
    return ok;
}
static DWORD WINAPI ReadPdf(LPVOID p) {
    std::shared_ptr<Job> job = *(std::shared_ptr<Job>*)p;
    delete (std::shared_ptr<Job>*)p;
    Job& j = *job;
    try {
        std::string data;
        if (!ReadFileBytes(j.path, data)) { j.Set(J_NOFILE); return 0; }
        OpenResult r = j.reader.Open(std::move(data), j.password);
        if (r != OPEN_OK) { j.Set(r == OPEN_PASSWORD ? J_PASSWORD : r == OPEN_UNKNOWN_LOCK ? J_LOCKED : J_FAILED); return 0; }
        Facts f;
        f.count = j.reader.Count();
        f.title = j.reader.Info("Title");
        f.author = j.reader.Info("Author");
        f.language = j.reader.Language();
        f.version = j.reader.f.version;
        f.tagged = j.reader.Tagged();
        f.mayCopy = j.reader.MayCopy();
        f.locked = j.reader.f.locked;
        f.form = j.reader.HasForm();
        for (int i = 0; i < f.count; ++i) f.labels.push_back(j.reader.Label(i));
        f.marks = j.reader.Marks();
        EnterCriticalSection(&j.lock);
        j.facts = f;
        j.state = J_PAGES;
        LeaveCriticalSection(&j.lock);
        ULONGLONG told = GetTickCount64();
        for (int i = 0; i < f.count && !j.reader.stop; ++i) {
            Page pg = j.reader.Read(i);
            EnterCriticalSection(&j.lock);
            j.pages.push_back(std::move(pg));
            j.read = i + 1;
            j.facts.oldFont = j.reader.oldFont;
            j.facts.repaired = j.reader.f.repaired;
            if (i + 1 == f.count) j.state = J_DONE;
            LeaveCriticalSection(&j.lock);
            ULONGLONG now = GetTickCount64();
            if (i + 1 == f.count) SetEvent(j.changed);
            else if (now - told > 400) { told = now; if (HWND w = g_pdfWin) PostMessageW(w, kMorePages, 0, 0); }
        }
        if (!f.count) j.Set(J_DONE);
    } catch (const std::exception&) { j.Set(j.State() == J_OPENING ? J_FAILED : J_DONE); }
    if (HWND w = g_pdfWin) PostMessageW(w, kMorePages, 0, 0);
    return 0;
}

// ---------------------------------------------------------------- what is shown
static HWND g_bar;
static HACCEL g_keys;
static WNDPROC g_textProc;
static std::shared_ptr<Job> g_job;
static std::wstring g_path;
static Facts g_facts;
static std::vector<Page> g_pages;          // all that were read
static size_t g_added;                     // how many of them are in the text
static bool g_whole;                       // every page is there
static View g_view;
static ViewOptions g_look;
static bool g_filling, g_waited;           // waited: the first text was shown before the file was read to its end
static int g_zoom = 100, g_pageShown = -1;
static std::vector<LONG> g_back;           // where the links were followed from
static std::wstring g_what;

const View& PdfView() { return g_view; }
const std::vector<Page>& PdfPages() { return g_pages; }
bool PdfOpen() { return g_pdfWin != nullptr; }

// ---------------------------------------------------------------- speech
static bool g_fromMenu, g_afterDialog;
static std::wstring g_later;
static const UINT_PTR kLater = 1;

static void Status(const std::wstring& s) { if (g_bar) SendMessageW(g_bar, SB_SETTEXTW, 1, (LPARAM)s.c_str()); }
static void SayAfter(const std::wstring& s) {
    if (s.empty()) return;
    Status(s);
    if (g_autoTest) { g_lastSpoken = s; return; }
    g_later = s;
    SetTimer(g_pdfWin, kLater, 500, nullptr);
}
static void Say(const std::wstring& s, bool interrupt = true) {
    if (s.empty()) return;
    if (g_fromMenu || g_afterDialog) { SayAfter(s); return; }  // a menu or dialog that closes stops the speech
    if (g_pdfWin) KillTimer(g_pdfWin, kLater);
    g_later.clear();
    Status(s);
    SendSpeech(s, interrupt);
}
static int Ask(const std::wstring& t, UINT flags) { g_afterDialog = true; return Msg(t, flags, g_pdfWin ? g_pdfWin : g_main); }
static std::wstring Many(int n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); }
static std::wstring FileName(const std::wstring& p) { size_t s = p.find_last_of(L"\\/"); return s == std::wstring::npos ? p : p.substr(s + 1); }
static std::wstring Short(std::wstring s, size_t n) {
    for (auto& c : s) if (c == L'\r' || c == L'\t') c = L' ';
    if (s.size() > n) { size_t e = s.rfind(L' ', n); s.resize(e == std::wstring::npos || e < n / 2 ? n : e); s += L" ..."; }
    return s;
}
static std::wstring Low(std::wstring s) { if (!s.empty()) CharLowerBuffW(&s[0], (DWORD)s.size()); return s; }

// ---------------------------------------------------------------- the cursor
// If Windows has no Rich Edit, an ordinary edit box shows the text. There a paragraph ends with two characters.
bool g_pdfPlainBox;
static std::vector<LONG> g_ends;                 // of the paragraphs in the text, only kept for the edit box
static LONG ToBox(LONG c) { return c + (LONG)(std::lower_bound(g_ends.begin(), g_ends.end(), c) - g_ends.begin()); }
static LONG FromBox(LONG s) {
    size_t lo = 0, hi = g_ends.size();           // ends whose first character is before s
    while (lo < hi) { size_t m = (lo + hi) / 2; if (g_ends[m] + (LONG)m < s) lo = m + 1; else hi = m; }
    return s - (LONG)lo;
}
static CHARRANGE Sel() {
    CHARRANGE c{0, 0};
    if (!g_pdfPlainBox) { SendMessageW(g_pdfText, EM_EXGETSEL, 0, (LPARAM)&c); return c; }
    DWORD a = 0, b = 0;
    SendMessageW(g_pdfText, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
    return {FromBox((LONG)a), FromBox((LONG)b)};
}
static LONG CaretAt() { return Sel().cpMax; }
static void Put(LONG a, LONG b) {
    CHARRANGE c{a, b};
    if (g_pdfPlainBox) SendMessageW(g_pdfText, EM_SETSEL, (WPARAM)ToBox(a), (LPARAM)ToBox(b));
    else SendMessageW(g_pdfText, EM_EXSETSEL, 0, (LPARAM)&c);
    SendMessageW(g_pdfText, EM_SCROLLCARET, 0, 0);
}
static void Put(LONG a) { Put(a, a); }
static int PageAt(size_t c) {
    auto it = std::upper_bound(g_view.pageStart.begin(), g_view.pageStart.end(), c);
    return std::max(0, (int)(it - g_view.pageStart.begin()) - 1);
}
int PdfPageNow() { return PageAt((size_t)CaretAt()); }
static std::wstring Label(int p) { return p >= 0 && p < (int)g_facts.labels.size() ? g_facts.labels[p] : L""; }
static std::wstring PageWord(int p) { std::wstring l = Label(p); return l.empty() ? L"Page " + std::to_wstring(p + 1) : L"Page " + l + L" (" + std::to_wstring(p + 1) + L" in the file)"; }
static std::wstring ParagraphAt(size_t c, size_t* from = nullptr) {
    const std::wstring& t = g_view.text;
    if (t.empty()) return L"";
    c = std::min(c, t.size());
    size_t a = c ? t.rfind(L'\r', c - 1) : std::wstring::npos, b = t.find(L'\r', c);
    a = a == std::wstring::npos ? 0 : a + 1;
    if (b == std::wstring::npos) b = t.size();
    if (from) *from = a;
    return t.substr(a, b - a);
}
static const View::Item* HeadingOf(size_t c) {  // the heading this place is under
    const View::Item* h = nullptr;
    for (auto& i : g_view.items) { if (i.at > c) break; if (IsHeading(i)) h = &i; }
    return h;
}
static const View::Item* ItemAt(size_t c, int kind) {
    for (auto& i : g_view.items) { if (i.at > c) break; if (i.kind == kind && c < i.end + (kind == 100 ? 0 : 1)) return &i; }
    return nullptr;
}
static void ShowPlace() {
    int p = PdfPageNow();
    if (p == g_pageShown || !g_bar) return;
    g_pageShown = p;
    std::wstring s = L"Page " + std::to_wstring(p + 1) + L" of " + std::to_wstring(g_facts.count);
    if (!g_whole) s += L", reading page " + std::to_wstring(g_pages.size()) + L"...";
    SendMessageW(g_bar, SB_SETTEXTW, 0, (LPARAM)s.c_str());
}

static int Scale(int px) {
    typedef UINT(WINAPI * Fn)(HWND);
    static Fn fn = (Fn)(void*)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT d = fn && g_pdfWin ? fn(g_pdfWin) : 96;
    return MulDiv(px, d ? d : 96, 96);
}

// ---------------------------------------------------------------- filling the text
static ITextDocument* Tom() {
    static const IID iid = {0x8CC497C0, 0xA1DF, 0x11CE, {0x80, 0x98, 0x00, 0xAA, 0x00, 0x47, 0xBE, 0x5D}};
    IRichEditOle* ole = nullptr;
    SendMessageW(g_pdfText, EM_GETOLEINTERFACE, 0, (LPARAM)&ole);
    if (!ole) return nullptr;
    ITextDocument* d = nullptr;
    ole->QueryInterface(iid, (void**)&d);
    ole->Release();
    return d;
}
static std::wstring ForBox(const std::wstring& t, size_t at) {  // "at": where t is in the whole text
    std::wstring s;
    s.reserve(t.size() + t.size() / 40);
    for (size_t i = 0; i < t.size(); ++i) { s += t[i]; if (t[i] == L'\r') { s += L'\n'; g_ends.push_back((LONG)(at + i)); } }
    return s;
}
static void SetFont() {
    if (g_pdfPlainBox) {
        static HFONT font;
        if (!font) font = CreateFontW(-MulDiv(g_opt.halfPts, Scale(96), 144), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, g_opt.font.c_str());
        SendMessageW(g_pdfText, WM_SETFONT, (WPARAM)font, 0);
        return;
    }
    CHARFORMAT2W f{};
    f.cbSize = sizeof f;
    f.dwMask = CFM_FACE | CFM_SIZE | CFM_CHARSET;
    f.yHeight = g_opt.halfPts * 10;
    f.bCharSet = DEFAULT_CHARSET;
    wcsncpy(f.szFaceName, g_opt.font.c_str(), LF_FACESIZE - 1);
    SendMessageW(g_pdfText, EM_SETCHARFORMAT, SCF_DEFAULT, (LPARAM)&f);
    SendMessageW(g_pdfText, EM_SETCHARFORMAT, SCF_ALL, (LPARAM)&f);
}
// The first text, or all of it again
static void SetAll(const std::wstring& t) {
    g_filling = true;
    SendMessageW(g_pdfText, WM_SETREDRAW, FALSE, 0);
    SETTEXTEX st{ST_DEFAULT, 1200};
    g_ends.clear();
    if (g_pdfPlainBox) SetWindowTextW(g_pdfText, ForBox(t, 0).c_str());
    else SendMessageW(g_pdfText, EM_SETTEXTEX, (WPARAM)&st, (LPARAM)t.c_str());
    SetFont();
    SendMessageW(g_pdfText, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_pdfText, nullptr, TRUE);
    g_filling = false;
}
// More pages at the end, while the screen reader may be reading: the cursor and the selection stay as they are
static void AddText(const std::wstring& t) {
    if (t.empty()) return;
    g_filling = true;
    bool done = false;
    if (g_pdfPlainBox) {
        CHARRANGE c = Sel();
        LONG end = GetWindowTextLengthW(g_pdfText);
        SendMessageW(g_pdfText, WM_SETREDRAW, FALSE, 0);
        SendMessageW(g_pdfText, EM_SETSEL, end, end);
        SendMessageW(g_pdfText, EM_REPLACESEL, FALSE, (LPARAM)ForBox(t, g_view.text.size() - t.size()).c_str());
        SendMessageW(g_pdfText, EM_SETSEL, ToBox(c.cpMin), ToBox(c.cpMax));
        SendMessageW(g_pdfText, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(g_pdfText, nullptr, TRUE);
        g_filling = false;
        return;
    }
    if (ITextDocument* d = Tom()) {
        ITextRange* r = nullptr;
        GETTEXTLENGTHEX gl{GTL_DEFAULT | GTL_NUMCHARS, 1200};
        LONG end = (LONG)SendMessageW(g_pdfText, EM_GETTEXTLENGTHEX, (WPARAM)&gl, 0);
        SendMessageW(g_pdfText, EM_SETREADONLY, FALSE, 0);
        if (d->Range(end, end, &r) == S_OK && r) {
            if (BSTR b = SysAllocStringLen(t.data(), (UINT)t.size())) { done = SUCCEEDED(r->SetText(b)); SysFreeString(b); }
            r->Release();
        }
        SendMessageW(g_pdfText, EM_SETREADONLY, TRUE, 0);
        d->Release();
    }
    if (!done) { CHARRANGE c = Sel(); SetAll(g_view.text); Put(c.cpMin, c.cpMax); }
    g_filling = false;
}
static void Compose(size_t p) {
    std::vector<const Page*> around;
    for (int k : {-2, -1, 1, 2}) { long q = (long)p + k; if (q >= 0 && q < (long)g_pages.size()) around.push_back(&g_pages[q]); }
    FindEdges(g_pages[p], around);
    AddPage(g_view, g_pages[p], (int)p, g_look);
}
// Takes the pages the thread has read. A page is shown when the two after it are known, for its header and footer.
static bool TakePages(bool first) {
    if (!g_job) return false;
    std::vector<Page> more;
    EnterCriticalSection(&g_job->lock);
    more.swap(g_job->pages);
    g_facts.oldFont = g_job->facts.oldFont;
    g_facts.repaired = g_job->facts.repaired;
    bool done = g_job->state == J_DONE;
    LeaveCriticalSection(&g_job->lock);
    for (auto& p : more) g_pages.push_back(std::move(p));
    size_t to = done ? g_pages.size() : g_pages.size() > 2 ? g_pages.size() - 2 : 0, was = g_view.text.size();
    for (; g_added < to; ++g_added) Compose(g_added);
    if (done && !g_whole) { g_whole = true; g_job.reset(); }
    if (g_view.text.size() == was && !first) { g_pageShown = -1; ShowPlace(); return false; }
    if (first || was == 0) { FindHeadings(g_view, g_pages); SetAll(g_view.text); }
    else AddText(g_view.text.substr(was));
    if (g_whole) FindHeadings(g_view, g_pages);
    g_pageShown = -1;
    ShowPlace();
    return true;
}
static void BuildAgain(const std::wstring& say) {  // after a change of the view: stay in the same paragraph
    int page = PdfPageNow();
    size_t from;
    std::wstring key = ParagraphAt((size_t)CaretAt(), &from).substr(0, 60);
    size_t in = (size_t)CaretAt() - from;
    g_view = View();
    for (size_t i = 0; i < g_added; ++i) AddPage(g_view, g_pages[i], (int)i, g_look);
    FindHeadings(g_view, g_pages);
    SetAll(g_view.text);
    size_t a = page < (int)g_view.pageStart.size() ? g_view.pageStart[page] : 0, e = page + 1 < (int)g_view.pageStart.size() ? g_view.pageStart[page + 1] : g_view.text.size();
    size_t at = key.empty() ? std::wstring::npos : g_view.text.find(key, a);
    if (at == std::wstring::npos || at >= e) at = a; else at += std::min(in, key.size());
    Put((LONG)at);
    g_pageShown = -1;
    ShowPlace();
    Say(say);
}

// ---------------------------------------------------------------- facts about the file
static void CountPages(int& pictures, int& unreadable, int& broken, std::wstring* list = nullptr) {
    pictures = unreadable = broken = 0;
    std::vector<int> v;
    for (size_t i = 0; i < g_pages.size(); ++i) {
        const Page& p = g_pages[i];
        if (p.failed) ++broken;
        else if (p.letters < 10 && p.pictures) { ++pictures; v.push_back((int)i + 1); }
        else if (p.letters > 20 && p.unknown * 4 > p.letters) ++unreadable;
    }
    if (!list) return;
    for (size_t i = 0; i < v.size();) {
        size_t e = i;
        while (e + 1 < v.size() && v[e + 1] == v[e] + 1) ++e;
        *list += (list->empty() ? L"" : L", ") + std::to_wstring(v[i]) + (e > i ? L" to " + std::to_wstring(v[e]) : L"");
        i = e + 1;
    }
}
static std::wstring Warnings() {
    int pic, bad, broken;
    CountPages(pic, bad, broken);
    std::wstring s;
    int n = (int)g_pages.size();
    if (pic && pic == n) s += L" It is a scan: its pages are pictures and have no text. A program with OCR is needed, such as Sharada Reader.";
    else if (pic) s += L" " + Many(pic, L"page is a picture", L"pages are pictures") + L" without text; F8 lists them.";
    if (g_facts.oldFont) s += L" It uses an old Nudi or Baraha font, from before Unicode: its Kannada comes out as Latin letters.";
    else if (bad) s += L" The letters of " + Many(bad, L"page", L"pages") + L" cannot be read: the file does not say what they mean.";
    if (broken) s += L" " + Many(broken, L"page", L"pages") + L" could not be read.";
    return s;
}
static void AboutFile() {
    int pic, bad, broken;
    std::wstring list, s = L"File: " + g_path + L"\r\n";
    CountPages(pic, bad, broken, &list);
    if (!g_facts.title.empty()) s += L"Title: " + g_facts.title + L"\r\n";
    if (!g_facts.author.empty()) s += L"Author: " + g_facts.author + L"\r\n";
    s += L"Pages: " + std::to_wstring(g_facts.count) + (g_whole ? L"" : L", " + std::to_wstring(g_pages.size()) + L" read so far") + L"\r\n";
    int head = 0, link = 0, tab = 0, picture = 0, field = 0, note = 0;
    for (auto& i : g_view.items) { head += IsHeading(i); link += i.kind == 100; tab += i.kind == K_ROW; picture += i.kind == K_PICTURE; field += i.kind == K_FIELD; note += i.kind == K_COMMENT; }
    s += L"Headings: " + std::to_wstring(head) + (g_facts.tagged || !head ? L"" : L", found by the size of the letters") + L"\r\n";
    s += L"Bookmarks: " + std::to_wstring(g_facts.marks.size()) + L"\r\nLinks: " + std::to_wstring(link) + L"\r\nTables: " + std::to_wstring(tab) + L"\r\nPictures in the text: " + std::to_wstring(picture) + L"\r\n";
    if (field) s += L"Form fields: " + std::to_wstring(field) + L", they can be read here, not filled in\r\n";
    if (note) s += L"Comments: " + std::to_wstring(note) + L"\r\n";
    size_t words = 0;
    bool in = false;
    for (wchar_t c : g_view.text) { bool w = !iswspace(c); if (w && !in) ++words; in = w; }
    s += L"Words: about " + std::to_wstring(words) + L"\r\n";
    s += g_facts.tagged ? L"Made for screen readers: yes, the file has tags for headings, lists and tables\r\n" : L"Made for screen readers: no tags. The order of the text comes from its places on the page\r\n";
    if (g_view.edges) s += L"Headers and footers: " + std::to_wstring(g_view.edges) + L" lines are left out. Ctrl+Shift+H shows them\r\n";
    if (pic) s += L"Pages that are pictures, without text: " + list + L"\r\n";
    if (bad || g_facts.oldFont) s += L"Letters:" + Warnings() + L"\r\n";
    if (broken) s += L"Pages that could not be read: " + std::to_wstring(broken) + L"\r\n";
    if (g_facts.repaired) s += L"The file is damaged. What could be found in it is shown\r\n";
    if (g_facts.locked) s += g_facts.mayCopy ? L"The file is encrypted\r\n" : L"The file is encrypted, and its maker does not allow copying\r\n";
    s += L"PDF version: " + Utf8ToWide(g_facts.version) + L"\r\n";
    if (g_autoTest) { g_lastSpoken = s; return; }
    g_afterDialog = true;
    ShowText(L"About This File", s, g_pdfWin);
}
static void WhereAmI() {
    int p = PdfPageNow();
    std::wstring s = PageWord(p) + L" of " + std::to_wstring(g_facts.count);
    size_t c = (size_t)CaretAt();
    if (const View::Item* t = ItemAt(c, K_ROW)) s += L". In a table with " + Many(t->level, L"row", L"rows");
    if (const View::Item* h = HeadingOf(c)) s += L". Under the heading " + Short(g_view.text.substr(h->at, h->end - h->at), 120);
    if (!g_whole) s += L". The file is still being read, " + std::to_wstring(g_pages.size()) + L" pages so far";
    Say(s + L".");
}

// ---------------------------------------------------------------- going to places
static void GoTo(size_t at, const std::wstring& say) { Put((LONG)std::min(at, g_view.text.size())); Say(say); }
static std::wstring StartWords(size_t a) {  // the paragraph that begins there, a heading with its level
    std::wstring s = Short(ParagraphAt(a), 300);
    if (!ReadsLooks(g_pdfText) || LooksWanted(g_pdfText).headings) for (auto& i : g_view.items) if (i.at == a && IsHeading(i)) return L"Heading level " + std::to_wstring(std::max(1, i.level)) + L"  " + s;
    return s;
}
static void GoToPage(int p) {
    if (p >= (int)g_view.pageStart.size() && g_whole && !g_view.pageStart.empty()) {
        size_t e = g_view.text.size();
        while (e > 0 && g_view.text[e - 1] == L'\r') --e;
        GoTo(e, L"Last page, the end of the file. " + Short(ParagraphAt(e), 300));
        return;
    }
    if (p >= (int)g_view.pageStart.size()) { Say(g_whole ? L"Last page" : L"That page is not read yet. " + std::to_wstring(g_view.pageStart.size()) + L" pages are ready."); return; }
    if (p < 0) { GoTo(0, L"First page, the beginning of the file. " + StartWords(0)); return; }
    size_t a = g_view.pageStart[p];
    GoTo(a, PageWord(p) + L". " + StartWords(a));
}
// where on the page: the first paragraph under this height
static size_t PlaceOnPage(int p, double y) {
    if (p < 0 || p >= (int)g_view.pageStart.size()) return 0;
    size_t at = g_view.pageStart[p];
    if (y < 0) return at;
    for (auto& q : g_pages[p].paras) {
        if (q.kind == K_EDGE && !g_look.edges) continue;
        if (q.top != 0 && q.bottom < y + 2 && q.top <= y + 14) return std::min(at, g_view.text.size());
        at += q.text.size() + 1;
    }
    return g_view.pageStart[p];
}
static std::wstring ItemWords(const View::Item& i) {
    std::wstring t = Short(g_view.text.substr(i.at, i.end - i.at), 300);
    if (i.kind == 100) return t + L", link";
    if (IsHeading(i)) return t + L", heading level " + std::to_wstring(std::max(1, i.level));
    if (i.kind == K_ROW) return L"Table, " + Many(i.level, L"row", L"rows") + L". " + ParagraphAt(i.at);
    return t;
}
static void NextItem(bool back, const wchar_t* none, bool (*is)(const View::Item&, int), int arg = 0) {
    size_t c = (size_t)(back ? Sel().cpMin : CaretAt());
    const View::Item* found = nullptr;
    for (auto& i : g_view.items) {
        if (!is(i, arg)) continue;
        if (back) { if (i.at < c) found = &i; }
        else if (i.at > c) { found = &i; break; }
    }
    if (!found) { Say(std::wstring(back ? L"No previous " : L"No next ") + none + (g_whole || back ? L"" : L" so far, the file is still being read")); return; }
    int was = PdfPageNow();
    size_t at = found->at;
    std::wstring s = ItemWords(*found);
    Put((LONG)at);
    if (PdfPageNow() != was) s += L". " + PageWord(PdfPageNow());
    Say(s);
}
static const View::Item* LinkHere(int& n) {
    size_t c = (size_t)CaretAt();
    n = 1;
    if (const View::Item* l = ItemAt(c, 100)) return l;
    const View::Item* l = nullptr;  // the only link of the line will do
    size_t from;
    size_t len = ParagraphAt(c, &from).size();
    n = 0;
    for (auto& i : g_view.items) if (i.kind == 100 && i.at >= from && i.at < from + len) { l = &i; ++n; }
    return n == 1 ? l : nullptr;
}
static void Follow(bool copy = false) {
    size_t c = (size_t)CaretAt();
    int n;
    const View::Item* l = LinkHere(n);
    if (!l) { Say(n ? L"There are several links here. K goes to the next one." : L"No link here. K goes to the next link."); return; }
    if (copy) {
        const std::wstring& to = g_view.links[l->link].url;
        if (to.empty()) Say(L"This link goes to a page of this file."); else Say(PutOnClipboard(g_pdfWin, to) ? L"Copied: " + to : L"The clipboard is in use by another program.");
        return;
    }
    const Link& k = g_view.links[l->link];
    if (k.page >= 0) {
        if (k.page >= (int)g_view.pageStart.size()) { GoToPage(k.page); return; }
        g_back.push_back((LONG)c);
        size_t at = PlaceOnPage(k.page, k.y);
        GoTo(at, PageWord(k.page) + L". " + Short(ParagraphAt(at), 300));
        return;
    }
    std::wstring u = Low(k.url);
    if (u.compare(0, 7, L"http://") && u.compare(0, 8, L"https://") && u.compare(0, 7, L"mailto:")) { Say(L"This link is not opened: " + k.url); return; }
    if (g_autoTest) { g_lastSpoken = L"open " + k.url; return; }
    if (Ask(L"Open this address in your browser?\n" + k.url, MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    ShellExecuteW(g_pdfWin, L"open", k.url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
static void GoToPagePrompt() {
    std::wstring v;
    bool labels = false;
    for (auto& l : g_facts.labels) labels |= !l.empty();
    if (!TestInput(v)) { g_afterDialog = true; v = std::to_wstring(PdfPageNow() + 1); if (!Prompt(L"Go to Page", labels ? L"Page, as it is printed or its number in the file:" : L"Page (1 to " + std::to_wstring(g_facts.count) + L"):", v, g_pdfWin)) return; }
    while (!v.empty() && iswspace(v[0])) v.erase(0, 1);
    while (!v.empty() && iswspace(v.back())) v.pop_back();
    if (v.empty()) return;
    for (size_t i = 0; i < g_facts.labels.size(); ++i) if (!g_facts.labels[i].empty() && Low(g_facts.labels[i]) == Low(v)) { GoToPage((int)i); return; }
    int n = 0;
    for (wchar_t c : v) { int d = c >= L'0' && c <= L'9' ? c - L'0' : IsIndic(c) && (c - 0x900) % 0x80 >= 0x66 && (c - 0x900) % 0x80 <= 0x6F ? (c - 0x900) % 0x80 - 0x66 : -1; if (d < 0 || n > 1000000) { n = 0; break; } n = n * 10 + d; }
    if (n < 1 || n > g_facts.count) { Say(L"There is no page " + v + L". The file has " + Many(g_facts.count, L"page.", L"pages.")); return; }
    GoToPage(n - 1);
}

// ---------------------------------------------------------------- cells of a table
static void Cell(int dr, int dc) {
    size_t c = (size_t)CaretAt(), from;
    const View::Item* t = ItemAt(c, K_ROW);
    if (!t) { Say(L"Not in a table. T goes to the next one."); return; }
    std::vector<std::vector<size_t>> rows(1, {t->at});  // starts of the cells
    for (size_t i = t->at; i < t->end; ++i) { if (g_view.text[i] == L'\r') rows.push_back({i + 1}); else if (g_view.text[i] == L'\t') rows.back().push_back(i + 1); }
    ParagraphAt(c, &from);
    int r = 0, k = 0;
    for (size_t i = 0; i < rows.size(); ++i) if (rows[i][0] == from) r = (int)i;
    for (size_t i = 0; i < rows[r].size(); ++i) if (rows[r][i] <= c) k = (int)i;
    int nr = r + dr, nc = k + dc;
    if (nr < 0) { Say(L"First row"); return; }
    if (nr >= (int)rows.size()) { Say(L"Last row"); return; }
    if (nc < 0) { Say(L"First column"); return; }
    if (nc >= (int)rows[nr].size()) { if (dc) { Say(L"Last column"); return; } nc = (int)rows[nr].size() - 1; }
    auto cell = [&](int i, int j) { size_t a = rows[i][j], e = a; while (e < t->end && g_view.text[e] != L'\t' && g_view.text[e] != L'\r') ++e; return g_view.text.substr(a, e - a); };
    std::wstring text = cell(nr, nc), head = nr > 0 && nc < (int)rows[0].size() ? cell(0, nc) : L"";
    if (text.empty()) text = L"blank";
    Put((LONG)rows[nr][nc]);
    Say(dr ? text + L". Row " + std::to_wstring(nr + 1) : text + (head.empty() ? L"" : L". " + head) + L". Column " + std::to_wstring(nc + 1));
}

// ---------------------------------------------------------------- find
static std::wstring Plain(std::wstring s) { s = Low(std::move(s)); for (auto& c : s) if (c == L'\r' || c == L'\t' || c == 0xA0) c = L' '; return s; }
static void FindNext(bool back) {
    if (g_what.empty()) { Say(L"Nothing to find. Press Ctrl+F."); return; }
    std::wstring hay = Plain(g_view.text), n = Plain(g_what);
    CHARRANGE c = Sel();
    size_t p = back ? (c.cpMin ? hay.rfind(n, (size_t)c.cpMin - 1) : std::wstring::npos) : hay.find(n, (size_t)c.cpMax);
    std::wstring s;
    if (p == std::wstring::npos) { p = back ? hay.rfind(n) : hay.find(n); s = back ? L"From the end: " : L"From the beginning: "; }
    if (p == std::wstring::npos) { Say(L"Not found: " + g_what + (g_whole ? L"" : L". The file is still being read.")); return; }
    int was = PdfPageNow();
    Put((LONG)p, (LONG)(p + n.size()));
    // the words around it
    size_t from;
    std::wstring para = ParagraphAt(p, &from);
    size_t in = p - from, a = 0;
    if (in > 80) { a = para.rfind(L' ', in - 60); a = a == std::wstring::npos ? in - 60 : a + 1; }
    int page = PageAt(p);
    Say(s + Short(para.substr(a), 260) + (page != was || !s.empty() ? L". " + PageWord(page) : L""));
}
static void Find() {
    std::wstring v = g_what;
    if (!TestInput(v)) { g_afterDialog = true; if (!Prompt(L"Find", L"Find what:", v, g_pdfWin)) return; }
    if (v.empty()) return;
    g_what = v;
    FindNext(false);
}

// ---------------------------------------------------------------- contents and lists
enum { L_MARKS, L_HEADS, L_LINKS, L_TABLES, L_PICTURES, L_FIELDS, L_KINDS };
static const wchar_t* kLists[L_KINDS] = {L"Bookmarks", L"Headings", L"Links", L"Tables", L"Pictures", L"Form fields and comments"};
struct ListLine { std::wstring text; size_t at; };
struct ListData { std::vector<ListLine> v; int kind; long chosen = -1; };
static std::vector<ListLine> ListOf(int kind) {
    std::vector<ListLine> v;
    if (kind == L_MARKS) {
        for (auto& m : g_facts.marks) if (m.page < (int)g_view.pageStart.size()) v.push_back({std::wstring((size_t)std::max(0, m.level - 1) * 2, L' ') + Short(m.title, 200) + (m.page >= 0 ? L", page " + (Label(m.page).empty() ? std::to_wstring(m.page + 1) : Label(m.page)) : L""), PlaceOnPage(m.page, m.y)});
        return v;
    }
    for (auto& i : g_view.items) {
        bool in = kind == L_HEADS ? IsHeading(i) : kind == L_LINKS ? i.kind == 100 : kind == L_TABLES ? i.kind == K_ROW : kind == L_PICTURES ? i.kind == K_PICTURE : i.kind == K_FIELD || i.kind == K_COMMENT;
        if (!in) continue;
        std::wstring t = Short(kind == L_TABLES ? ParagraphAt(i.at) + L", " + Many(i.level, L"row", L"rows") : g_view.text.substr(i.at, i.end - i.at), 200);
        if (kind == L_HEADS) t = std::wstring((size_t)std::max(0, i.level - 1) * 2, L' ') + t + L", level " + std::to_wstring(std::max(1, i.level));
        v.push_back({t + L", page " + (Label(i.page).empty() ? std::to_wstring(i.page + 1) : Label(i.page)), i.at});
    }
    return v;
}
static void FillLines(HWND h, ListData& d) {
    HWND l = GetDlgItem(h, IDC_VL_ITEMS);
    d.v = ListOf(d.kind);
    SendMessageW(l, WM_SETREDRAW, FALSE, 0);
    SendMessageW(l, LB_RESETCONTENT, 0, 0);
    long now = 0, c = CaretAt();
    for (size_t i = 0; i < d.v.size() && i < 60000; ++i) { SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)d.v[i].text.c_str()); if ((long)d.v[i].at <= c) now = (long)i; }
    if (d.v.empty()) SendMessageW(l, LB_ADDSTRING, 0, (LPARAM)L"(none)");
    SendMessageW(l, LB_SETCURSEL, now, 0);
    SendMessageW(l, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(l, nullptr, TRUE);
    EnableWindow(GetDlgItem(h, IDOK), !d.v.empty());
}
static INT_PTR CALLBACK ListProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static ListData* d;
    switch (m) {
    case WM_INITDIALOG:
        d = (ListData*)l;
        for (auto k : kLists) SendDlgItemMessageW(h, IDC_VL_KIND, CB_ADDSTRING, 0, (LPARAM)k);
        SendDlgItemMessageW(h, IDC_VL_KIND, CB_SETCURSEL, d->kind, 0);
        FillLines(h, *d);
        SetFocus(GetDlgItem(h, IDC_VL_ITEMS));
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_VL_KIND && HIWORD(w) == CBN_SELCHANGE) { d->kind = (int)SendDlgItemMessageW(h, IDC_VL_KIND, CB_GETCURSEL, 0, 0); FillLines(h, *d); return TRUE; }
        if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
        if (LOWORD(w) == IDOK || (LOWORD(w) == IDC_VL_ITEMS && HIWORD(w) == LBN_DBLCLK)) {
            d->chosen = (long)SendDlgItemMessageW(h, IDC_VL_ITEMS, LB_GETCURSEL, 0, 0);
            if (d->v.empty()) return TRUE;
            EndDialog(h, IDOK);
            return TRUE;
        }
        break;
    }
    return FALSE;
}
static void Lists() {
    static int last = -1;
    ListData d;
    d.kind = last >= 0 ? last : !g_facts.marks.empty() ? L_MARKS : L_HEADS;
    if (ListOf(d.kind).empty()) for (int k = 0; k < L_KINDS; ++k) if (!ListOf(k).empty()) { d.kind = k; break; }
    std::wstring t;
    if (TestInput(t)) { d.kind = _wtoi(t.c_str()); d.v = ListOf(d.kind); d.chosen = _wtoi(t.c_str() + 2); if (d.chosen >= (long)d.v.size()) { g_lastSpoken = L"(none)"; return; } }
    else { g_afterDialog = true; if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_VLIST), g_pdfWin, ListProc, (LPARAM)&d) != IDOK) return; last = d.kind; }
    if (d.chosen < 0 || d.chosen >= (long)d.v.size()) return;
    g_back.push_back(CaretAt());
    size_t at = d.v[d.chosen].at;
    GoTo(at, Short(ParagraphAt(at), 300) + L". " + PageWord(PageAt(at)));
}

// ---------------------------------------------------------------- saving the text, and editing it as a document
void DocumentFromPdf(const std::vector<Page>& pages, Document& d) {
    NewDocument(d);
    d.blocks.clear();
    View v;
    ViewOptions all;
    for (size_t i = 0; i < pages.size(); ++i) AddPage(v, pages[i], (int)i, all);
    FindHeadings(v, pages);
    size_t item = 0;
    std::vector<int> level;  // of the headings, in the order of the paragraphs
    std::map<size_t, int> at;
    for (; item < v.items.size(); ++item) if (IsHeading(v.items[item])) at[v.items[item].at] = std::max(1, std::min(6, v.items[item].level));
    size_t pos = 0;
    for (size_t i = 0; i < pages.size(); ++i) {
        const Page& p = pages[i];
        size_t start = v.pageStart[i];
        pos = start;
        auto runs = [&](const std::wstring& t, size_t from, size_t to, const std::vector<Span>& spans) {
            std::vector<Run> out;
            auto add = [&](size_t a, size_t b, const std::wstring& link) { if (a >= b) return; Run r; r.text = t.substr(a, b - a); r.link = link; out.push_back(r); };
            size_t c = from;
            for (auto& s : spans) if (s.from >= c && s.to <= to && s.link < (int)p.links.size() && !p.links[s.link].url.empty()) { add(c, s.from, L""); add(s.from, s.to, p.links[s.link].url); c = s.to; }
            add(c, to, L"");
            return out;
        };
        for (size_t k = 0; k < p.paras.size(); ++k) {
            const pdf::Para& q = p.paras[k];
            if (q.kind == K_EDGE) continue;
            if (q.kind == K_ROW && q.table >= 0) {
                Block b;
                b.isTable = true;
                size_t cols = 1, e = k;
                for (; e < p.paras.size() && p.paras[e].kind == K_ROW && p.paras[e].table == q.table; ++e) cols = std::max<size_t>(cols, (size_t)std::count(p.paras[e].text.begin(), p.paras[e].text.end(), L'\t') + 1);
                for (; k < e; ++k) {
                    const pdf::Para& r = p.paras[k];
                    b.t.rows.emplace_back();
                    size_t a = 0;
                    for (size_t c = 0; c < cols; ++c) {
                        size_t z = a > r.text.size() ? a : r.text.find(L'\t', a);
                        if (z == std::wstring::npos) z = r.text.size();
                        ::Para cell;
                        if (a < r.text.size()) cell.runs = runs(r.text, a, z, r.spans);
                        b.t.rows.back().push_back({cell});
                        a = z + 1;
                    }
                    pos += r.text.size() + 1;
                }
                --k;
                d.blocks.push_back(std::move(b));
                d.blocks.emplace_back();  // a table is followed by a paragraph
                continue;
            }
            Block b;
            b.p.runs = runs(q.text, 0, q.text.size(), q.spans);
            auto h = at.find(pos);
            if (h != at.end()) b.p.heading = (uint8_t)h->second;
            pos += q.text.size() + 1;
            d.blocks.push_back(std::move(b));
        }
        // the last paragraph of a page often goes on on the next one; there is no page break between them
        if (p.paras.empty() && p.pictures) { Block b; Run r; r.text = L"[Page " + std::to_wstring(i + 1) + L" is a picture without text]"; b.p.runs.push_back(r); d.blocks.push_back(std::move(b)); }
    }
    if (d.blocks.empty()) d.blocks.emplace_back();
    Paginate(d, false);
    d.modified = true;
}
static bool MayTake() {
    if (!g_whole) { Say(L"The file is still being read. Please wait a moment."); return false; }
    if (!g_facts.mayCopy) { Ask(L"The maker of this file does not allow copying its text.", MB_ICONINFORMATION); return false; }
    return true;
}
bool SavePdfTextTo(const std::wstring& path) {
    size_t dot = path.find_last_of(L'.');
    std::wstring err;
    bool ok;
    if (dot != std::wstring::npos && Low(path.substr(dot)) == L".docx") { Document d; DocumentFromPdf(g_pages, d); ok = SaveDocx(d, path, err); }
    else {
        std::wstring t;
        for (size_t i = 0, p = 0; i < g_view.text.size(); ++i) {
            while (p + 1 < g_view.pageStart.size() && g_view.pageStart[p + 1] == i) { t += L'\f'; ++p; }
            t += g_view.text[i];
            if (g_view.text[i] == L'\r') t += L'\n';
        }
        std::string b = "\xEF\xBB\xBF" + WideToUtf8(t);
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD w = 0;
        ok = h != INVALID_HANDLE_VALUE && WriteFile(h, b.data(), (DWORD)b.size(), &w, nullptr) && w == b.size();
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        if (!ok) err = L"The file could not be written.";
    }
    if (!ok) Ask(L"Could not save " + path + L".\n" + err, MB_ICONERROR);
    return ok;
}
static void SaveAs() {
    if (!MayTake() || g_autoTest) return;
    wchar_t buf[MAX_PATH * 4] = {0};
    std::wstring base = g_path.substr(0, g_path.find_last_of(L'.'));
    wcsncpy(buf, base.c_str(), MAX_PATH * 4 - 1);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = g_pdfWin;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    o.lpstrFilter = L"Word Document (*.docx)\0*.docx\0Plain Text (*.txt)\0*.txt\0";
    o.lpstrDefExt = L"docx";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    g_afterDialog = true;
    if (!FileDialog(&o, true)) return;
    std::wstring p = buf, e = Low(p.size() > 4 ? p.substr(p.find_last_of(L'.') == std::wstring::npos ? p.size() : p.find_last_of(L'.')) : L"");
    if (e != L".docx" && e != L".txt") p += o.nFilterIndex == 2 ? L".txt" : L".docx";
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    bool ok = SavePdfTextTo(p);
    SetCursor(old);
    if (ok) Say(L"Saved as " + FileName(p) + L".");
}
static void EditInWord() {
    if (!MayTake()) return;
    Document d;
    DocumentFromPdf(g_pages, d);
    std::wstring say = L"The text of " + FileName(g_path) + L" as a new document. The PDF file itself stays as it is.";
    if (g_autoTest && !g_testApart) { TakeDocument(std::move(d), say); return; }
    // Doc is a program of its own: it gets the text as a file, which it takes away again
    wchar_t dir[MAX_PATH + 1];
    if (!GetTempPathW(MAX_PATH + 1, dir)) return;
    std::wstring file = std::wstring(dir) + L"AccessibleOffice-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".docx", err;
    if (!SaveDocx(d, file, err)) { Ask(L"The text could not be given to Doc.\n" + err, MB_ICONERROR); return; }
    if (!StartApp(APP_DOC, L"--new-from \"" + file + L"\" \"" + say + L"\"")) DeleteFileW(file.c_str());
}

// ---------------------------------------------------------------- opening
bool IsPdfPath(const std::wstring& path) { return path.size() > 4 && Low(path.substr(path.size() - 4)) == L".pdf"; }

static void Remember() {
    if (g_path.empty() || g_autoTest || !g_pdfText || g_view.text.empty()) return;
    int p = PdfPageNow();
    KeepPosition(g_path, std::to_wstring(p) + L"," + std::to_wstring(CaretAt() - (LONG)g_view.pageStart[p]));
}
static void StopReading() { if (g_job) { g_job->reader.stop = true; g_job.reset(); } }

static bool MakeWindow();
static std::shared_ptr<Job> Start(const std::wstring& path, const std::string& password) {
    auto job = std::make_shared<Job>();
    job->path = path;
    job->password = password;
    auto* p = new std::shared_ptr<Job>(job);
    HANDLE t = CreateThread(nullptr, 16 << 20, ReadPdf, p, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) { delete p; job->state = J_FAILED; SetEvent(job->changed); } else CloseHandle(t);
    return job;
}
static LONG g_wanted[2] = {-1, 0};  // page and place in it to go to, when it is there
static void TryWanted() {
    if (g_wanted[0] < 0 || g_wanted[0] >= (LONG)g_view.pageStart.size()) return;
    size_t a = g_view.pageStart[g_wanted[0]] + (size_t)std::max<LONG>(0, g_wanted[1]);
    if (CaretAt() == 0) Put((LONG)std::min(a, g_view.text.size()));
    g_wanted[0] = -1;
}
static std::wstring OpenedWords() {
    std::wstring s = Many(g_facts.count, L"page", L"pages") + L".";
    if (g_whole) s += Warnings();
    else s += L" " + std::to_wstring(g_added) + L" are ready, the others follow.";
    if (!WillReadLooks(g_pdfText) && !g_view.items.empty() && g_view.items[0].at == 0 && IsHeading(g_view.items[0])) s = L"Heading level " + std::to_wstring(std::max(1, g_view.items[0].level)) + L". " + s;
    if (g_view.edges && g_whole) s += L" Headers and footers are left out.";
    return s;
}
bool OpenPdf(const std::wstring& path, bool quiet) {
    std::shared_ptr<Job> job = Start(path, "");
    HCURSOR old = SetCursor(LoadCursor(nullptr, IDC_WAIT));
    bool tried = false;
    for (ULONGLONG begin = GetTickCount64();;) {
        // most files are read at once; a large one is shown as soon as it is open
        DWORD r = WaitForSingleObject(job->changed, g_autoTest ? 60000 : 900);
        JobState s = job->State();
        if (s == J_PASSWORD) {
            SetCursor(old);
            std::wstring pw;
            if (!TestInput(pw)) {
                if (g_autoTest) { g_lastSpoken = L"password"; return false; }
                if (!Prompt(L"Password", tried ? L"That was not the password. Password of the file:" : L"This file is locked. Its password:", pw, g_pdfWin ? g_pdfWin : g_main)) return false;
            } else if (tried) { g_lastSpoken = L"wrong password"; return false; }
            tried = true;
            job = Start(path, WideToUtf8(pw));
            continue;
        }
        if (s == J_FAILED || s == J_LOCKED || s == J_NOFILE) {
            SetCursor(old);
            Ask(L"Could not open " + path + L".\n" + (s == J_NOFILE ? L"The file could not be read." : s == J_LOCKED ? L"It is locked in a way this program does not know." : L"It is not a PDF file, or it is too damaged."), MB_ICONERROR);
            g_afterDialog = false;
            return false;
        }
        if (s == J_DONE || (r == WAIT_TIMEOUT && (s == J_PAGES || GetTickCount64() - begin > 20000))) break;
    }
    SetCursor(old);
    if (job->State() == J_OPENING) { job->reader.stop = true; Ask(L"Could not open " + path + L".\nThe file does not answer.", MB_ICONERROR); return false; }
    Remember();
    StopReading();
    if (!MakeWindow()) return false;
    g_job = job;
    g_path = path;
    EnterCriticalSection(&job->lock);
    g_facts = job->facts;
    LeaveCriticalSection(&job->lock);
    g_pages.clear();
    g_view = View();
    g_added = 0;
    g_whole = false;
    g_back.clear();
    TakePages(true);
    g_waited = !g_whole;
    Put(0);
    SetWindowTextW(g_pdfWin, (FileName(path) + L" - " + AppTitle(APP_PDF)).c_str());
    AddRecent(path);
    RefreshRecentMenu();
    g_wanted[0] = -1;
    std::wstring pos = g_autoTest ? L"" : KeptPosition(path);
    if (!pos.empty()) { g_wanted[0] = _wtoi(pos.c_str()); size_t c = pos.find(L','); g_wanted[1] = c == std::wstring::npos ? 0 : _wtoi(pos.c_str() + c + 1); }
    LONG want = g_wanted[0];
    TryWanted();
    if (!g_autoTest) ShowPdf();
    SetFocus(g_pdfText);
    std::wstring s = OpenedWords();
    if (want > 0 && g_wanted[0] < 0) s += L" You are on page " + std::to_wstring(PdfPageNow() + 1) + L", where you stopped.";
    g_afterDialog = false;
    if (!quiet) SayAfter(s); else g_lastSpoken = s;
    return true;
}
// The window without a file, when the program is started by itself.
void EmptyPdf() {
    if (!MakeWindow()) return;
    SetWindowTextW(g_pdfText, L"No file is open. Ctrl+O opens a PDF file. Ctrl+Shift+O lists the files you had before.");
    SetWindowTextW(g_pdfWin, AppTitle(APP_PDF).c_str());
    ShowPdf();
    SetFocus(g_pdfText);
}
void AskPdf() {
    wchar_t buf[MAX_PATH * 4] = {0};
    if (g_autoTest) return;
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = g_pdfWin ? g_pdfWin : g_main;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    o.lpstrFilter = OpenFilter();
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    g_afterDialog = true;
    if (FileDialog(&o, false)) OpenPdf(buf, false);
    g_afterDialog = false;
}

// ---------------------------------------------------------------- commands
static const wchar_t* kPdfKeys =
    L"Reading\r\n"
    L"Arrows, Page Down, Ctrl+Home ...: as in any text. NVDA+Down reads on, over all pages\r\n"
    L"Ctrl+Page Down, Ctrl+Page Up: next or previous page.  Ctrl+G: go to a page.  Alt+Home, Alt+End: first, last page\r\n"
    L"Ctrl+Shift+W: where am I.  F8: about this file\r\n\r\n"
    L"Going to places. With Shift: backwards\r\n"
    L"H: next heading.  1 to 6: next heading of that level\r\n"
    L"K or Tab: next link.  Enter: follow the link.  Backspace: back to where you were\r\n"
    L"T: next table.  Ctrl+Alt+arrows: from cell to cell\r\n"
    L"G: next picture.  F: next form field or comment\r\n"
    L"F7: contents: bookmarks, headings, links, tables, pictures\r\n\r\n"
    L"Finding and taking text\r\n"
    L"Ctrl+F: find.  F3, Shift+F3: next, previous\r\n"
    L"Shift+arrows: select.  Ctrl+A: select all.  Ctrl+C: copy\r\n"
    L"Ctrl+S: save as a Word document or a text file.  Ctrl+E: edit the text in Doc\r\n\r\n"
    L"The view\r\n"
    L"Ctrl+Shift+H: headers and footers in the text, or left out\r\n"
    L"Ctrl+L: lines as on the page (for poems), or whole paragraphs\r\n"
    L"Ctrl+Plus, Ctrl+Minus, Ctrl+0: larger, smaller, normal letters\r\n\r\n"
    L"Files\r\n"
    L"Alt+Q: find a command by what it does.  Ctrl+Shift+O: recent files\r\n"
    L"Applications key, Shift+F10 or the right mouse button: a menu of what can be done at the cursor\r\n"
    L"Ctrl+O: open a file.  Ctrl+F4: close\r\n\r\n"
    L"To make a PDF file, open the document, workbook or presentation and choose File, Save As PDF.\r\n";

static void Zoom(int z) {
    if (g_pdfPlainBox) { Say(L"The size of the text cannot be changed here"); return; }
    g_zoom = std::max(50, std::min(400, z));
    SendMessageW(g_pdfText, EM_SETZOOM, g_zoom == 100 ? 0 : g_zoom, g_zoom == 100 ? 0 : 100);
    Say(L"Text size " + std::to_wstring(g_zoom) + L" percent");
}
static void Checks() {
    CheckMenuItem(GetMenu(g_pdfWin), IDV_EDGES, g_look.edges ? MF_CHECKED : MF_UNCHECKED);
    CheckMenuItem(GetMenu(g_pdfWin), IDV_LINES, g_look.printedLines ? MF_CHECKED : MF_UNCHECKED);
}
void PdfCommand(int id) {
    if (!g_pdfWin || QuickCommand(QW_PDF, g_pdfWin, id)) return;
    if (g_path.empty() && id != IDV_OPEN && id != IDV_CLOSE && id != IDV_KEYS && id != IDV_ABOUT && id != IDV_COPY && id != IDV_SELALL) { Say(L"No file is open. Ctrl+O opens a PDF file."); return; }
    auto heading = [](const View::Item& i, int level) { return IsHeading(i) && (!level || std::max(1, i.level) == level); };
    auto kind = [](const View::Item& i, int k) { return i.kind == k; };
    auto field = [](const View::Item& i, int) { return i.kind == K_FIELD || i.kind == K_COMMENT; };
    static const wchar_t* levels[] = {L"heading level 1", L"heading level 2", L"heading level 3", L"heading level 4", L"heading level 5", L"heading level 6"};
    if (id >= IDV_HEAD1 && id <= IDV_HEAD6) NextItem(false, levels[id - IDV_HEAD1], heading, id - IDV_HEAD1 + 1);
    if (id >= IDV_PREV1 && id <= IDV_PREV6) NextItem(true, levels[id - IDV_PREV1], heading, id - IDV_PREV1 + 1);
    switch (id) {
    case IDV_OPEN: AskPdf(); break;
    case IDV_SAVEAS: SaveAs(); break;
    case IDV_EDIT: EditInWord(); break;
    case IDV_INFO: AboutFile(); break;
    case IDV_OUTSIDE:  // from the Store this program can be the one of Windows for PDF files: then Windows asks which other one
        if ((INT_PTR)ShellExecuteW(g_pdfWin, FromStore() ? L"openas" : L"open", g_path.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) Say(L"No other program for PDF files was found.");
        break;
    case IDV_CLOSE: ClosePdfWindow(); return;
    case IDV_COPY:
        if (!g_facts.mayCopy) { Say(L"The maker of this file does not allow copying."); break; }
        if (Sel().cpMin == Sel().cpMax) { Say(L"Nothing is selected"); break; }
        SendMessageW(g_pdfText, WM_COPY, 0, 0);
        Say(L"Copied");
        break;
    case IDV_SELALL: { SendMessageW(g_pdfText, EM_SETSEL, 0, -1); Say(L"All the text is selected, " + Many(g_facts.count, L"page", L"pages")); break; }
    case IDV_FIND: Find(); break;
    case IDV_FINDNEXT: FindNext(false); break;
    case IDV_FINDPREV: FindNext(true); break;
    case IDV_EDGES: g_look.edges = !g_look.edges; Checks(); BuildAgain(g_look.edges ? L"Headers and footers are in the text" : L"Headers and footers are left out"); break;
    case IDV_LINES: g_look.printedLines = !g_look.printedLines; Checks(); BuildAgain(g_look.printedLines ? L"Lines as on the page" : L"Whole paragraphs"); break;
    case IDV_LARGER: Zoom(g_zoom + 25); break;
    case IDV_SMALLER: Zoom(g_zoom - 25); break;
    case IDV_NORMAL: Zoom(100); break;
    case IDV_NEXTPAGE: GoToPage(PdfPageNow() + 1); break;
    case IDV_PREVPAGE: GoToPage(PdfPageNow() - 1); break;
    case IDV_FIRSTPAGE: GoToPage(0); break;
    case IDV_LASTPAGE: GoToPage(std::max(0, (int)g_view.pageStart.size() - 1)); break;
    case IDV_GOTO: GoToPagePrompt(); break;
    case IDV_LIST: Lists(); break;
    case IDV_WHERE: WhereAmI(); break;
    case IDV_FOLLOW: Follow(); break;
    case IDV_COPYLINK: Follow(true); break;
    case IDV_BACK:
        if (g_back.empty()) { Say(L"Nothing to go back to"); break; }
        { LONG c = g_back.back(); g_back.pop_back(); GoTo((size_t)c, PageWord(PageAt((size_t)c)) + L". " + Short(ParagraphAt((size_t)c), 300)); }
        break;
    case IDV_NEXTHEAD: NextItem(false, L"heading", heading); break;
    case IDV_PREVHEAD: NextItem(true, L"heading", heading); break;
    case IDV_NEXTLINK: NextItem(false, L"link", kind, 100); break;
    case IDV_PREVLINK: NextItem(true, L"link", kind, 100); break;
    case IDV_NEXTTABLE: NextItem(false, L"table", kind, K_ROW); break;
    case IDV_PREVTABLE: NextItem(true, L"table", kind, K_ROW); break;
    case IDV_NEXTPIC: NextItem(false, L"picture", kind, K_PICTURE); break;
    case IDV_PREVPIC: NextItem(true, L"picture", kind, K_PICTURE); break;
    case IDV_NEXTFIELD: NextItem(false, L"form field or comment", field); break;
    case IDV_PREVFIELD: NextItem(true, L"form field or comment", field); break;
    case IDV_CELLLEFT: Cell(0, -1); break;
    case IDV_CELLRIGHT: Cell(0, 1); break;
    case IDV_CELLUP: Cell(-1, 0); break;
    case IDV_CELLDOWN: Cell(1, 0); break;
    case IDV_KEYS: if (g_autoTest) g_lastSpoken = kPdfKeys; else { g_afterDialog = true; ShowText(L"Keyboard Shortcuts for PDF Files", kPdfKeys, g_pdfWin); } break;
    case IDV_ABOUT: g_afterDialog = true; ShowAbout(g_pdfWin); break;
    }
    g_afterDialog = false;
}

// ---------------------------------------------------------------- the window
// The screen reader reads the line the arrows go to. The app knows more: a new page, a heading, where a link begins and
// ends. A line with a heading or a link is read by the app in its place.
static std::vector<const View::Item*> LinksIn(size_t a, size_t b) {
    std::vector<const View::Item*> v;
    for (auto& i : g_view.items) if (i.kind == 100 && i.at < b && i.end > a) v.push_back(&i);
    return v;
}
static LetterLook LookAt(const std::vector<const View::Item*>& links, size_t at, size_t to, size_t* end = nullptr) {
    LetterLook k;
    if (end) *end = to;
    for (auto i : links) {
        if (i->end <= at) continue;
        if (i->at <= at) { k.link = true; if (end) *end = std::min(to, i->end); return k; }
        if (end) *end = std::min(*end, i->at);
    }
    return k;
}
static void TellMove(size_t before, WPARAM w) {
    size_t now = (size_t)CaretAt(), a, b;
    int page = PageAt(now);
    std::wstring s, heading, line = ParagraphAt(now, &a);
    ParagraphAt(before, &b);
    if (a != b) {
        for (auto& i : g_view.items) if (i.at == a && IsHeading(i)) s = L"Heading level " + std::to_wstring(std::max(1, i.level));
        heading = s;
        s.clear();
        const View::Item *t = ItemAt(now, K_ROW), *u = ItemAt(before, K_ROW);
        if (t != u) s += (s.empty() ? L"" : L", ") + (t ? L"table with " + Many(t->level, L"row", L"rows") : std::wstring(L"out of the table"));
    }
    if (page != PageAt(before)) s += (s.empty() ? L"" : L". ") + PageWord(page);
    bool ctrl = GetKeyState(VK_CONTROL) < 0, any = false;
    std::wstring read, only;
    if ((w == VK_LEFT || w == VK_RIGHT || w == VK_HOME || w == VK_END) && !(ctrl && (w == VK_HOME || w == VK_END))) {
        auto links = LinksIn(std::min(before, now), std::max(before, now) + 1);
        LetterLook k = LookAt(links, before, before + 1), n = LookAt(links, now, now + 1);
        if (ReadsLooks(g_pdfText)) { if (!s.empty()) Say(s, false); return; }
        if (heading.empty() && s.empty()) { if (now != before) SayPiece(g_view.text, now, ctrl, k, n, [](const std::wstring& t, bool first) { Say(t, first); }); return; }
        if (!(k == n)) s = LookChange(k, n) + (s.empty() ? L"" : L", ") + s;
        if (!heading.empty()) s = heading + (s.empty() ? L"" : L", ") + s;
        Say(s, false);
        return;
    }
    if (ReadsLooks(g_pdfText)) { if (!s.empty()) Say(s, false); return; }  // NVDA reads the line with its heading and links
    if (now != before) {
        size_t from = now, to = a + line.size();
        if (!(ctrl && (w == VK_UP || w == VK_DOWN))) {
            LRESULT n = SendMessageW(g_pdfText, EM_EXLINEFROMCHAR, 0, (LPARAM)now), start = 0;
            if (g_pdfPlainBox) n = SendMessageW(g_pdfText, EM_LINEFROMCHAR, (WPARAM)-1, 0);
            start = std::max<LRESULT>(0, SendMessageW(g_pdfText, EM_LINEINDEX, n, 0));
            LRESULT end = start + SendMessageW(g_pdfText, EM_LINELENGTH, start, 0);
            from = g_pdfPlainBox ? (size_t)FromBox((LONG)start) : (size_t)start;
            to = std::min(to, g_pdfPlainBox ? (size_t)FromBox((LONG)end) : (size_t)end);
        }
        auto links = LinksIn(from, to);
        if (to > from) read = TextWithLooks(g_view.text.substr(from, to - from), from, LetterLook(), [&](size_t at, size_t end, size_t& stop) { return LookAt(links, at, end, &stop); }, any, &only);
    }
    if (any || !heading.empty()) {
        if (!NvdaReads()) read = only;
        read = heading + (heading.empty() || read.empty() ? L"" : L"  ") + read;
        Say(read + (s.empty() ? L"" : L".  " + s), NvdaReads());
    } else if (!s.empty()) Say(s, false);
}
// The text for a screen reader that asks for headings and links itself (textacc.h)
static struct PdfText : TextSource {
    std::wstring other;
    const std::wstring& Text() override {
        if (!g_view.text.empty()) return g_view.text;
        other.resize(GetWindowTextLengthW(g_pdfText) + 1);  // "No file is open"
        other.resize(GetWindowTextW(g_pdfText, &other[0], (int)other.size()));
        return other;
    }
    void Selection(size_t& a, size_t& b) override { CHARRANGE c = Sel(); a = c.cpMin; b = c.cpMax; }
    void Select(size_t a, size_t b) override { Put((LONG)a, (LONG)b); }
    void Line(size_t at, size_t& a, size_t& b) override {
        LRESULT n = g_pdfPlainBox ? SendMessageW(g_pdfText, EM_LINEFROMCHAR, ToBox((LONG)at), 0) : SendMessageW(g_pdfText, EM_EXLINEFROMCHAR, 0, (LPARAM)at);
        LONG x = (LONG)SendMessageW(g_pdfText, EM_LINEINDEX, n, 0), y = (LONG)SendMessageW(g_pdfText, EM_LINEINDEX, n + 1, 0);
        if (g_pdfPlainBox) { x = FromBox(std::max<LONG>(0, x)); if (y > 0) y = FromBox(y); }
        a = (size_t)std::max<LONG>(0, x);
        b = y <= x ? Text().size() : (size_t)y;
    }
    TextFace Face(size_t at, size_t to, size_t& end) override {
        TextFace f;
        end = to;
        f.font = g_opt.font;
        f.size = g_opt.halfPts / 2.0;
        for (auto& i : g_view.items) {
            if (i.at >= to) break;
            if (IsHeading(i) && i.at <= at && at < std::max(i.end, i.at + 1)) f.heading = std::min(9, std::max(1, i.level));
            if (i.kind != 100 || i.end <= at) continue;
            if (i.at <= at) { f.link = true; end = std::min(end, i.end); } else end = std::min(end, i.at);
        }
        return f;
    }
    std::vector<std::pair<size_t, size_t>> Links(size_t a, size_t b) override {
        std::vector<std::pair<size_t, size_t>> v;
        for (auto i : LinksIn(a ? a - 1 : 0, b + 1)) v.push_back({i->at, i->end});
        return v;
    }
    bool ReadOnly() override { return true; }
    POINT Where(size_t at) override {
        POINTL p{0, 0};
        if (g_pdfPlainBox) { LRESULT r = SendMessageW(g_pdfText, EM_POSFROMCHAR, ToBox((LONG)at), 0); return {(short)LOWORD(r), (short)HIWORD(r)}; }
        SendMessageW(g_pdfText, EM_POSFROMCHAR, (WPARAM)&p, (LPARAM)at);
        return {p.x, p.y};
    }
    size_t At(POINT q) override {
        POINTL p{q.x, q.y};
        return g_pdfPlainBox ? 0 : (size_t)SendMessageW(g_pdfText, EM_CHARFROMPOS, 0, (LPARAM)&p);
    }
} g_pdfSource;
// The Applications key or the right mouse button. at: where the mouse is, or nullptr.
void PdfMenu(const POINT* at) {
    ContextMenu m;
    CHARRANGE c = Sel();
    if (g_path.empty()) m.Add({IDV_OPEN, IDG_RECENT, IDV_KEYS});
    else {
        if (at && !g_pdfPlainBox) { LONG k = (LONG)g_pdfSource.At(*at); if (c.cpMin == c.cpMax || k < c.cpMin || k >= c.cpMax) { Put(k, k); c = {k, k}; } }
        int n;
        if (const View::Item* l = LinkHere(n)) { m.Add({IDV_FOLLOW}); if (!g_view.links[l->link].url.empty()) m.Add({IDV_COPYLINK}); m.Line(); }
        if (!g_back.empty()) { m.Add({IDV_BACK}); m.Line(); }
        if (g_facts.mayCopy && c.cpMin != c.cpMax) m.Add({IDV_COPY});
        m.Add({IDV_SELALL});
        m.Line();
        m.Add({IDV_FIND, IDV_GOTO, IDV_LIST, IDV_WHERE});
        m.Sub(L"Go to the Ne&xt", {IDV_NEXTPAGE, IDV_NEXTHEAD, IDV_NEXTLINK, IDV_NEXTTABLE, IDV_NEXTPIC, IDV_NEXTFIELD});
        m.Line();
        m.Sub(L"&View", {IDV_LARGER, IDV_SMALLER, IDV_NORMAL, 0, IDV_EDGES, IDV_LINES});
        m.Add({IDV_EDIT, IDV_SAVEAS, IDV_OUTSIDE, IDV_INFO});
    }
    m.Line();
    m.Add({IDG_COMMANDS});
    POINT p;
    if (at) { p = *at; ClientToScreen(g_pdfText, &p); } else p = BelowInBox(g_pdfText, g_pdfSource.Where((size_t)c.cpMax));
    m.Show(g_pdfWin, p);
}
static LRESULT CALLBACK TextProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    POINT mouse;
    if (ContextAsk ask = AsksMenu(h, m, w, l, mouse)) { if (ask != CA_MINE) PdfMenu(ask == CA_MOUSE ? &mouse : nullptr); return 0; }
    LRESULT answer;
    if (TextMessage(h, m, w, l, answer)) return answer;
    // As in the Word window: without this object model NVDA reads whole letters of Indian scripts
    if (m == WM_GETOBJECT && (LONG)(DWORD)l == OBJID_NATIVEOM && !g_autoTest && FindWindowW(L"wxWindowClassNR", L"NVDA")) return 0;
    if (m == WM_COPY && !g_facts.mayCopy) return 0;
    if (m == WM_KEYDOWN && w >= VK_PRIOR && w <= VK_DOWN && GetKeyState(VK_SHIFT) >= 0) {
        size_t c = (size_t)CaretAt();
        LooksKey(h);
        LRESULT r = CallWindowProcW(g_textProc, h, m, w, l);
        TellMove(c, w);
        return r;
    }
    if (m == WM_CHAR && w >= 32) return 0;  // nothing can be typed, and it does not beep
    return CallWindowProcW(g_textProc, h, m, w, l);
}
static void Layout() {
    if (!g_pdfText) return;
    RECT rc, sr;
    GetClientRect(g_pdfWin, &rc);
    SendMessageW(g_bar, WM_SIZE, 0, 0);
    GetWindowRect(g_bar, &sr);
    int parts[2] = {std::min<int>(rc.right / 3, Scale(320)), -1};
    SendMessageW(g_bar, SB_SETPARTS, 2, (LPARAM)parts);
    int h = std::max(0, (int)(rc.bottom - (sr.bottom - sr.top)));
    MoveWindow(g_pdfText, 0, 0, rc.right, h, TRUE);
    int side = std::max(Scale(12), ((int)rc.right - Scale(820)) / 2);  // lines that are not too long to read
    RECT in{side, Scale(10), std::max<LONG>(side + 50, rc.right - side), h};
    SendMessageW(g_pdfText, EM_SETRECT, 0, (LPARAM)&in);
}
static bool MakeText() {
    const DWORD style = WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP | ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | ES_NOHIDESEL;
    g_pdfText = g_pdfPlainBox ? nullptr : CreateWindowExW(0, TextClass(MSFTEDIT_CLASS), L"", style | ES_SAVESEL, 0, 0, 0, 0, g_pdfWin, (HMENU)(UINT_PTR)901, g_inst, nullptr);
    if (!g_pdfText) { g_pdfPlainBox = true; g_pdfText = CreateWindowExW(0, TextClass(L"EDIT"), L"", style, 0, 0, 0, 0, g_pdfWin, (HMENU)(UINT_PTR)901, g_inst, nullptr); }
    if (!g_pdfText) return false;
    SendMessageW(g_pdfText, EM_EXLIMITTEXT, 0, 0x7FFFFFF0);
    SendMessageW(g_pdfText, EM_SETUNDOLIMIT, 0, 0);
    SendMessageW(g_pdfText, EM_SETTEXTMODE, TM_PLAINTEXT, 0);
    LRESULT lang = SendMessageW(g_pdfText, EM_GETLANGOPTIONS, 0, 0);
    SendMessageW(g_pdfText, EM_SETLANGOPTIONS, 0, lang & ~(IMF_AUTOFONTSIZEADJUST | IMF_DUALFONT));
    SendMessageW(g_pdfText, EM_SETTYPOGRAPHYOPTIONS, TO_ADVANCEDTYPOGRAPHY, TO_ADVANCEDTYPOGRAPHY);
    SendMessageW(g_pdfText, EM_SETTARGETDEVICE, 0, 0);
    SendMessageW(g_pdfText, EM_SETEVENTMASK, 0, ENM_SELCHANGE);
    SendMessageW(g_pdfText, EM_SETBKGNDCOLOR, 1, 0);
    g_textProc = (WNDPROC)SetWindowLongPtrW(g_pdfText, GWLP_WNDPROC, (LONG_PTR)TextProc);
    SetTextSource(g_pdfText, &g_pdfSource);
    return true;
}
// NVDA was started after the window: the text goes into a box that it reads with its headings and links
static void NewText() {
    CHARRANGE c = Sel();
    std::wstring t = g_pdfSource.Text();
    g_filling = true;
    HWND old = g_pdfText;
    g_pdfText = nullptr;
    DestroyWindow(old);
    if (!MakeText()) return;
    if (g_zoom != 100) SendMessageW(g_pdfText, EM_SETZOOM, g_zoom, 100);
    SetAll(t);
    Layout();
    Put(c.cpMin, c.cpMax);
}
static LRESULT CALLBACK PdfProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: {
        g_pdfWin = h;
        if (!MakeText()) return -1;
        g_bar = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, h, nullptr, g_inst, nullptr);
        Layout();
        return 0;
    }
    case WM_SIZE: Layout(); return 0;
    case WM_DPICHANGED: { RECT* r = (RECT*)l; SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); Layout(); return 0; }
    case WM_SETFOCUS: SetFocus(g_pdfText); return 0;
    case WM_ACTIVATE:
        if (LOWORD(w) != WA_INACTIVE) { if (WantsTextClass(g_pdfText) && !g_filling) NewText(); SetFocus(g_pdfText); }
        return 0;
    case WM_TIMER: if (w == kLater) { KillTimer(h, kLater); std::wstring s; s.swap(g_later); if (!s.empty()) SendSpeech(s, false); } return 0;
    case WM_NOTIFY: if (((NMHDR*)l)->hwndFrom == g_pdfText && ((NMHDR*)l)->code == EN_SELCHANGE && !g_filling) { ShowPlace(); TextSelectionMoved(g_pdfText); } return 0;
    case WM_COMMAND:
        if (l) return 0;
        g_fromMenu = HIWORD(w) == 0;
        PdfCommand(LOWORD(w));
        g_fromMenu = false;
        return 0;
    case kMorePages:
        if (g_job) {
            TakePages(false);
            TryWanted();
            if (g_whole && g_waited) { g_waited = false; Say(L"All " + std::to_wstring(g_facts.count) + L" pages are ready." + Warnings(), false); }
        }
        return 0;
    case WM_CLOSE: ClosePdfWindow(); return 0;
    case WM_QUERYENDSESSION: Remember(); return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}
static bool MakeWindow() {
    if (g_pdfWin) return true;
    static bool done;
    if (!done) {
        done = true;
        LoadLibraryW(L"Msftedit.dll");
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = PdfProc;
        wc.hInstance = g_inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = (HICON)GetClassLongPtrW(g_main, GCLP_HICON);
        wc.hIconSm = (HICON)GetClassLongPtrW(g_main, GCLP_HICONSM);
        wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
        wc.lpszClassName = L"AccessibleOfficePdf";
        wc.lpszMenuName = MAKEINTRESOURCEW(IDR_PDFMENU);
        RegisterClassExW(&wc);
        g_keys = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_PDFACCEL));
    }
    CreateWindowExW(0, L"AccessibleOfficePdf", AppTitle(APP_PDF).c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1000, 760, nullptr, nullptr, g_inst, nullptr);
    if (g_pdfWin) Checks();
    return g_pdfWin != nullptr;
}
void ShowPdf() {
    if (!g_pdfWin) return;
    ShowWindow(g_pdfWin, IsIconic(g_pdfWin) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(g_pdfWin);
}
void ClosePdfWindow() {
    Remember();
    StopReading();
    HWND h = g_pdfWin;
    KillTimer(h, kLater);
    g_later.clear();
    g_filling = true;
    g_pdfWin = g_pdfText = g_bar = nullptr;
    DestroyWindow(h);
    g_filling = false;
    g_pages.clear();
    g_view = View();
    g_path.clear();
    WindowClosed();
}
bool PdfKeys(MSG* msg) {
    if (!g_pdfWin || (msg->hwnd != g_pdfWin && !IsChild(g_pdfWin, msg->hwnd))) return false;
    if ((msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) && GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) < 0 && !(msg->wParam >= VK_LEFT && msg->wParam <= VK_DOWN)) return false;
    return TranslateAcceleratorW(g_pdfWin, g_keys, msg) != 0;
}
