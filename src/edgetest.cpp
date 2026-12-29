// Self-test of the keys at the edge of a page: the document goes on, for the program's own keys and for a screen reader that
// moves the cursor itself.
#include <windows.h>
#include <ole2.h>
#include <uiautomationcore.h>

#include <algorithm>
#include <set>

#include "app.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "resource.h"
#include "textacc.h"

static void (*Check)(bool, const std::wstring&);
static std::wstring N(double n) { return std::to_wstring((long)n); }
static FILE* g_tr;
static LONG WINAPI Crash(EXCEPTION_POINTERS* e) {
    auto name = [](ULONG_PTR a) {
        HMODULE m = nullptr; wchar_t f[400] = L"?";
        GetModuleHandleExW(6, (LPCWSTR)a, &m);
        if (m) GetModuleFileNameW(m, f, 400);
        wchar_t* b = wcsrchr(f, L'\\');
        fprintf(g_tr, "%ls+%llx\n", b ? b + 1 : f, (unsigned long long)(a - (ULONG_PTR)m));
        return m;
    };
    fprintf(g_tr, "CRASH %lx sp %llx\n", e->ExceptionRecord->ExceptionCode, (unsigned long long)e->ContextRecord->Rsp);
    name((ULONG_PTR)e->ExceptionRecord->ExceptionAddress);
    CONTEXT c = *e->ContextRecord;
    for (int i = 0; i < 40 && c.Rip; ++i) {
        DWORD64 base; void* d; DWORD64 f;
        PRUNTIME_FUNCTION r = RtlLookupFunctionEntry(c.Rip, &base, nullptr);
        if (!r) { c.Rip = *(DWORD64*)c.Rsp; c.Rsp += 8; } else RtlVirtualUnwind(0, base, c.Rip, r, &c, &d, &f, nullptr);
        if (c.Rip) name(c.Rip);
    }
    fflush(g_tr);
    return EXCEPTION_CONTINUE_SEARCH;
}
static void Key(WPARAM k, bool ctrl = false, bool shift = false) {
    if (!g_tr) { g_tr = _wfopen(L"trace.txt", L"w"); SetUnhandledExceptionFilter(Crash); }
    CHARRANGE cr{}; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    if (shift) { fprintf(g_tr, "key %d ctrl %d shift %d page %d sel %ld %ld\n", (int)k, ctrl, shift, g_page, cr.cpMin, cr.cpMax); fflush(g_tr); }
    BYTE old[256], st[256];
    GetKeyboardState(old);
    memcpy(st, old, sizeof st);
    st[VK_SHIFT] = shift ? 0x80 : 0;
    st[VK_CONTROL] = ctrl ? 0x80 : 0;
    st[VK_MENU] = 0;
    SetKeyboardState(st);
    SendMessageW(g_edit, WM_KEYDOWN, k, 1);
    SetKeyboardState(old);
}
static std::wstring Short(std::wstring s) {
    for (auto& c : s) if (c == L'\r') c = L'/';
    return s.size() > 60 ? s.substr(0, 30) + L"..." + s.substr(s.size() - 25) : s;
}

// ---- what a screen reader does, with the interface of Windows
static ITextProvider* Box() {
    ITextProvider* t = nullptr;
    if (IRawElementProviderSimple* e = TextElement(g_edit)) { e->GetPatternProvider(10014, (IUnknown**)&t); e->Release(); }
    return t;
}
static std::wstring TextOf(ITextRangeProvider* r) {
    BSTR b = nullptr;
    std::wstring s;
    if (SUCCEEDED(r->GetText(-1, &b)) && b) s.assign(b, SysStringLen(b));
    SysFreeString(b);
    return s;
}
static std::wstring Whole() {
    ITextProvider* t = Box();
    ITextRangeProvider* r = nullptr;
    t->get_DocumentRange(&r);
    std::wstring s = TextOf(r);
    r->Release();
    t->Release();
    return s;
}
static ITextRangeProvider* Selected() {
    ITextProvider* t = Box();
    SAFEARRAY* a = nullptr;
    ITextRangeProvider* r = nullptr;
    LONG i = 0;
    if (SUCCEEDED(t->GetSelection(&a)) && a) { SafeArrayGetElement(a, &i, &r); SafeArrayDestroy(a); }
    t->Release();
    return r;
}
static size_t Before(ITextRangeProvider* r, TextPatternRangeEndpoint which) {  // the letters before it in the whole text
    ITextProvider* t = Box();
    ITextRangeProvider* d = nullptr;
    t->get_DocumentRange(&d);
    d->MoveEndpointByRange(TextPatternRangeEndpoint_End, r, which);
    size_t n = TextOf(d).size();
    d->Release();
    t->Release();
    return n;
}
static void Place(size_t& a, size_t& b) { ITextRangeProvider* r = Selected(); a = Before(r, TextPatternRangeEndpoint_Start); b = Before(r, TextPatternRangeEndpoint_End); r->Release(); }

// NVDA with its "Paragraph style: Single line break": lines up to one with an end sign, then the cursor goes to the next one.
static bool NextParagraph(std::wstring& read) {
    ITextRangeProvider* r = Selected();
    int moved = 0;
    bool ok = false;
    for (int n = 0; n < 250; ++n) {
        ITextRangeProvider* l = nullptr;
        r->Clone(&l);
        l->ExpandToEnclosingUnit(TextUnit_Line);
        std::wstring s = TextOf(l);
        l->Release();
        r->Move(TextUnit_Line, 1, &moved);
        if (!moved) break;
        if (!s.empty() && s.back() == L'\r') { ok = true; break; }
    }
    if (ok) {
        r->Select();
        r->ExpandToEnclosingUnit(TextUnit_Paragraph);
        read = TextOf(r);
    }
    r->Release();
    return ok;
}

// The document of the tests: also a page that begins with a table, and a paragraph that goes on on the next page.
static void Open(const std::wstring& dir) {
    OpenPath(dir + L"\\page_edges.docx", true);
    auto cut = [](int block) { auto& v = g_doc.pageStart; v.insert(std::upper_bound(v.begin(), v.end(), block), block); };
    for (int b = 0, tables = 0; b < (int)g_doc.blocks.size(); ++b) {
        Block& k = g_doc.blocks[b];
        if (k.isTable && ++tables == 3) cut(b);
        if (k.isTable || k.p.runs.size() != 1 || k.p.runs[0].text.find(L"Seven begins") != 0) continue;
        size_t half = k.p.runs[0].text.find(L"word450 ");
        Block rest = k;
        rest.p.runs[0].text.erase(0, half);
        rest.p.cont = true;
        rest.p.brBefore = false;
        k.p.runs[0].text.resize(half);
        k.dirty = rest.dirty = true;
        for (int& x : g_doc.pageStart) x += x > b;
        g_doc.blocks.insert(g_doc.blocks.begin() + b + 1, rest);
        if (std::find(g_doc.pageStart.begin(), g_doc.pageStart.end(), b + 1) == g_doc.pageStart.end()) cut(b + 1);
        ++b;
    }
    g_doc.wordPage.clear();
    ShowPage(0, 0, 0);
}
// In a page some edit boxes do not go on (that of Wine at a table, or by words at the beginning of a line): one letter more, then.
static bool InPage() { LONG c = Caret(), n = (LONG)SendMessageW(g_edit, WM_GETTEXTLENGTH, 0, 0); return c > 0 && c < n; }

// the place is in this text: at its beginning, or after the mark before a row
static bool Within(const std::wstring& all, size_t at, const std::wstring& s) { return !all.compare(at, s.size(), s) || (at > 1 && !all.compare(at - 2, s.size(), s)); }

static void TestTexts(const std::wstring& dir) {
    for (const wchar_t* name : {L"page_edges.docx", L"word_sample.docx", L"test_big.docx", L"merged_cells.docx", L"reading.docx", L"test_all.docx"}) {
        if (GetFileAttributesW((dir + L"\\" + name).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        if (name[4] == L'_' && name[5] == L'e') Open(dir); else OpenPath(dir + L"\\" + name, true);
        std::wstring first = Whole(), bad;
        for (int p = 1; p < std::min(g_doc.PageCount(), 12) && bad.empty(); ++p) {
            ShowPage(p, 0, 0);
            std::wstring s = Whole();
            if (s == first) continue;
            size_t i = 0;
            while (i < std::min(s.size(), first.size()) && s[i] == first[i]) ++i;
            bad = L"with page " + N(p + 1) + L" shown, at " + N(i) + L": \"" + Short(first.substr(i > 10 ? i - 10 : 0, 40)) + L"\" and \"" + Short(s.substr(i > 10 ? i - 10 : 0, 40)) + L"\"";
        }
        Check(bad.empty() && !first.empty(), std::wstring(name) + L": a screen reader gets the same " + N(first.size()) + L" letters of " + N(g_doc.PageCount()) + L" pages on every page " + bad);
    }
}

// A very long document: a page is turned, and asked for, without a wait that one notices.
static void TestSpeed(const std::wstring& dir) {
    if (!OpenPath(dir + L"\\test_big.docx", true)) return;
    Whole();
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&a);
    for (int i = 1; i <= 10; ++i) {
        ShowPage(i, 0, 0);
        ITextRangeProvider* r = Selected();
        r->ExpandToEnclosingUnit(TextUnit_Line);
        TextOf(r);
        r->Release();
    }
    QueryPerformanceCounter(&b);
    double ms = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart / 10;
    std::wstring s;
    QueryPerformanceCounter(&a);
    int n = 0;
    while (n < 100 && NextParagraph(s)) ++n;
    QueryPerformanceCounter(&b);
    double each = 1000.0 * (b.QuadPart - a.QuadPart) / f.QuadPart / 100;
    Check(ms < 400 && each < 150, N(g_doc.PageCount()) + L" pages: " + N(ms) + L" ms to turn a page and read its line, " + N(each) + L" ms for a paragraph");
}

static void TestReader(const std::wstring& dir) {
    Open(dir);
    std::wstring all = Whole(), got, s;
    size_t ends = std::count(all.begin(), all.end(), L'\r');
    // by paragraph
    int n = 0, pages = g_doc.PageCount();
    bool fits = true;
    got = all.substr(0, all.find(L'\r') + 1);
    while (n < 2000 && NextParagraph(s)) {
        ++n;
        got += s;
        size_t a, b;
        Place(a, b);
        fits = fits && a == b && Within(all, a, s);
    }
    Check(got == all && n == (int)ends && fits && g_page == pages - 1 && pages > 6, L"a screen reader goes from paragraph to paragraph over " + N(pages) + L" pages: " + N(n) + L" of " + N(ends));
    // a text that is read on and on: the cursor follows some lines behind
    ShowPage(0, 0, 0);
    ITextRangeProvider* r = Selected();
    std::vector<ITextRangeProvider*> ahead;
    got.clear();
    int turned = 0, was = 0;
    g_lastSpoken.clear();
    for (int moved = 1, k = 0; k < 3000; ++k) {
        r->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Line, 1, &moved);
        if (!moved) break;
        ITextRangeProvider* l = nullptr;
        r->Clone(&l);
        got += TextOf(l);
        ahead.push_back(l);
        r->MoveEndpointByRange(TextPatternRangeEndpoint_Start, r, TextPatternRangeEndpoint_End);
        if (ahead.size() > 5) {
            std::wstring want = TextOf(ahead[0]);
            ahead[0]->MoveEndpointByRange(TextPatternRangeEndpoint_End, ahead[0], TextPatternRangeEndpoint_Start);
            ahead[0]->Select();
            ahead[0]->Release();
            ahead.erase(ahead.begin());
            size_t a, b;
            Place(a, b);
            if (!Within(all, a, want)) { Check(false, L"the cursor is in the line that is read: " + Short(want)); break; }
            if (g_page != was) { was = g_page; ++turned; }
        }
    }
    for (auto* l : ahead) l->Release();
    r->Release();
    Check(got == all && turned >= pages - 2, L"reading on and on goes over all pages, nothing is left out or read twice: " + N(got.size()) + L" of " + N(all.size()) + L", " + N(turned) + L" pages turned");
    Check(g_lastSpoken.empty(), L"and the program does not talk in between: " + g_lastSpoken);
    // how text looks on a page that is not shown
    ShowPage(0, 0, 0);
    r = Selected();
    ITextRangeProvider* d = nullptr;
    ITextProvider* t = Box();
    t->get_DocumentRange(&d);
    std::wstring looks;
    for (int page : {0, 6}) {
        ShowPage(page, 0, 0);
        for (const wchar_t* w : {L"Six heading", L"Six ", L"bold", L"Seven"}) {
            BSTR b = SysAllocString(w);
            ITextRangeProvider* f = nullptr;
            d->FindText(b, w[4] == 0, FALSE, &f);
            SysFreeString(b);
            if (!f) { looks += L"?"; continue; }
            for (int id : {40034, 40007}) { VARIANT v; VariantInit(&v); f->GetAttributeValue(id, &v); looks += v.vt == VT_I4 ? N(v.lVal) + L" " : L"- "; VariantClear(&v); }
            f->Release();
        }
        looks += L"| ";
    }
    size_t half = looks.find(L"| ");
    Check(looks.substr(0, half + 2) + looks.substr(0, half + 2) == looks && looks.find(L"70001 400 70010 400 70010 700 70010 400") == 0, L"a page that is not shown tells how its text looks: " + looks);
    d->Release();
    t->Release();
    r->Release();
}

// Shift and an arrow again and again: the selection grows to the end of the document and goes back to nothing.
static void TestShift(const std::wstring& dir) {
    Open(dir);
    std::wstring all = Whole();
    struct { WPARAM go, back; bool ctrl; const wchar_t* name; } keys[] = {{VK_DOWN, VK_UP, false, L"Shift+Down"}, {VK_DOWN, VK_UP, true, L"Ctrl+Shift+Down"}, {VK_NEXT, VK_PRIOR, false, L"Shift+Page Down"}, {VK_RIGHT, VK_LEFT, true, L"Ctrl+Shift+Right"}};
    for (auto& k : keys) {
        ShowPage(0, 4, 0);
        size_t a = 4, b = 4, last = 4;
        std::wstring bad;
        int n = 0;
        for (int still = 0; n < 6000 && still < 3 && bad.empty(); ++n) {
            Key(k.go, k.ctrl, true);
            Place(a, b);
            if (b == last && InPage()) { Key(VK_RIGHT, false, true); Place(a, b); }
            if (a != 4 || b < last) bad = N(a) + L" to " + N(b) + L" after " + N(last) + L" on page " + N(g_page + 1);
            still = b == last ? still + 1 : 0;
            last = b;
        }
        Check(bad.empty() && b == all.size() && g_page == g_doc.PageCount() - 1, std::wstring(k.name) + L" goes on to the end of the document, " + N(n) + L" times, " + N(b) + L" of " + N(all.size()) + L" letters " + bad);
        for (n = 0; n < 6000 && bad.empty() && b > 4; ++n) {
            Key(k.back, k.ctrl, true);
            Place(a, b);
            if (a < 4 || b > last) bad = N(a) + L" to " + N(b) + L" after " + N(last) + L" on page " + N(g_page + 1);
            if (a < 4) break;
            if (b == last && InPage()) { Key(VK_LEFT, false, true); Place(a, b); }
            if (b == last && n > 5 && b > 4) { bad = L"stays at " + N(b) + L" on page " + N(g_page + 1); }
            last = b;
        }
        Check((b == 4 || a < 4) && g_page == 0, std::wstring(k.name) + L": and back again, " + N(n) + L" times " + bad);
    }
}

// Every key that moves the cursor, from the beginning to the end and back: always on, and no paragraph is left out.
static void TestMoves(const std::wstring& dir) {
    Open(dir);
    std::wstring all = Whole();
    struct { WPARAM go, back; bool ctrl; const wchar_t* name; } keys[] = {{VK_DOWN, VK_UP, false, L"Down"}, {VK_DOWN, VK_UP, true, L"Ctrl+Down"}, {VK_NEXT, VK_PRIOR, false, L"Page Down"}, {VK_RIGHT, VK_LEFT, true, L"Ctrl+Right"}, {VK_RIGHT, VK_LEFT, false, L"Right"}};
    for (auto& k : keys) for (bool down : {true, false}) {
        ShowPage(down ? 0 : g_doc.PageCount() - 1, down ? 0 : -1, 0);
        size_t a, b, last;
        Place(a, last);
        std::wstring bad;
        std::set<size_t> at{last};
        int n = 0;
        b = last;
        for (int still = 0; n < 12000 && still < 3 && bad.empty(); ++n) {
            Key(down ? k.go : k.back, k.ctrl);
            Place(a, b);
            if (b == last && InPage()) { Key(down ? VK_RIGHT : VK_LEFT); Place(a, b); }
            if (a != b || (down ? b < last : b > last)) bad = N(a) + L" to " + N(b) + L" after " + N(last) + L" on page " + N(g_page + 1);
            still = b == last ? still + 1 : 0;
            last = b;
            at.insert(b);
        }
        std::wstring left;
        if (k.go != VK_NEXT) for (size_t i = 0; i < all.size() && left.empty(); ) {  // each paragraph was visited
            size_t e = std::min(all.find(L'\r', i), all.size());
            auto x = at.lower_bound(i);
            if ((x == at.end() || *x > e) && all.compare(i, 1, L" ") && all.compare(i, 5, L"cell ") && !(e == i && i > 3 && !all.compare(i - 3, 2, L"  "))) left = L"left out: \"" + Short(all.substr(i, e - i)) + L"\" at " + N(i);  // " ": the edge of a table row; a cell is passed over by lines; the empty line after a table at the end of a page is no paragraph
            i = e + 1;
        }
        bool there = down ? b + 12 >= all.size() && g_page == g_doc.PageCount() - 1 : b == 0 && g_page == 0;
        Check(bad.empty() && left.empty() && there, std::wstring(k.name) + (down ? L", to the end: " : L", back to the beginning: ") + N(n) + L" times, " + N(b) + L" " + bad + left);
    }
}

void TestEdges(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestTexts(dir);
    TestReader(dir);
    TestSpeed(dir);
    ShowWindow(g_main, SW_SHOWNOACTIVATE);  // an edit box moves by what it shows
    UpdateWindow(g_main);
    TestShift(dir);
    TestMoves(dir);
    ShowWindow(g_main, SW_HIDE);
    ResetDocument();
}
