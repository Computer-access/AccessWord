// Self-test of pages that get full while one writes: nothing is lost, the caret goes along, and a paragraph on two pages is one in the file.
#include <windows.h>

#include <algorithm>
#include <random>

#include "app.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "resource.h"

static void (*Check)(bool, const std::wstring&);
static std::wstring N(double n) { return std::to_wstring((long)n); }
static void Letter(wchar_t c) { SendMessageW(g_edit, WM_CHAR, c == L'\n' ? L'\r' : c, 1); }
static void Key(WPARAM k) { SendMessageW(g_edit, WM_KEYDOWN, k, 1); }
static void Type(const std::wstring& s) { for (wchar_t c : s) { if (c == L'\n') Key(VK_RETURN); Letter(c); FillCheck(false); } }

// the whole document as one text, and where the caret is in it
static std::wstring All(LONG* caret = nullptr) {
    CommitPage();
    Numbers n = ComputeNumbers(g_doc);
    std::wstring s;
    for (int p = 0; p < g_doc.PageCount(); ++p)
        for (int b = g_doc.PageBegin(p), first = b; b < g_doc.PageEnd(p); ++b) {
            if (b && !g_doc.blocks[b].p.cont) s += L'\r';
            if (b == first && p == g_page && caret) *caret = (LONG)s.size() + Caret();
            s += PlainBlockText(g_doc, g_doc.blocks[b], n);
        }
    return s;
}
static std::wstring Differ(const std::wstring& a, const std::wstring& b) {
    if (a == b) return L"";
    size_t i = 0;
    while (i < std::min(a.size(), b.size()) && a[i] == b[i]) ++i;
    return L": other at " + N((double)i) + L" of " + N((double)a.size()) + L" and " + N((double)b.size()) + L": \"" + a.substr(i > 10 ? i - 10 : 0, 30) + L"\" and \"" + b.substr(i > 10 ? i - 10 : 0, 30) + L"\"";
}
static double Fullest() { double m = 0; for (int p = 0; p < g_doc.PageCount(); ++p) m = std::max(m, PageLines(g_doc, p)); return m; }

static void TestLines() {
    ResetDocument();
    std::wstring want;
    int turned = 0, page = 0;
    for (int i = 1; i <= 100; ++i) {
        std::wstring s = L"Line " + N(i) + L" of the text.";
        Type(s + (i < 100 ? L"\n" : L""));
        want += s + (i < 100 ? L"\r" : L"");
        if (g_page != page) { page = g_page; if (g_lastSpoken == L"Page " + N(page + 1)) ++turned; }
    }
    LONG c = 0;
    std::wstring got = All(&c);
    Check(got == want && c == (LONG)want.size(), L"100 lines are all there, and the caret is after the last" + Differ(got, want));
    Check(g_doc.PageCount() >= 3 && g_page == g_doc.PageCount() - 1 && turned == g_page, L"they are on " + N(g_doc.PageCount()) + L" pages, and each new page is said: " + N(turned));
    Check(Fullest() <= LinesPerPage(g_doc) + 0.01, L"no page is too long: " + N(Fullest()));
    // Backspace at the top of the last page: the two lines are one
    SetCaret(0);
    int pages = g_doc.PageCount();
    LONG at = 0;
    All(&at);
    want.erase(at - 1, 1);
    Key(VK_BACK);
    got = All(&c);
    Check(got == want && c == at - 1 && g_page == pages - 2, L"Backspace at the top of a page joins the lines" + Differ(got, want));
    HandleCommand(IDM_EDIT_UNDO);
    want.insert(at - 1, 1, L'\r');
    got = All(&c);
    Check(got == want && g_page == pages - 1, L"Ctrl+Z divides them again" + Differ(got, want));
    // Delete at the end of the first page
    ShowPage(0, -1, 0);
    All(&at);
    want.erase(at, 1);
    Key(VK_DELETE);
    got = All(&c);
    Check(got == want && c == at, L"Delete at the end of a page brings the next line" + Differ(got, want));
    ShowWindow(g_main, SW_SHOWNOACTIVATE);  // an edit box moves by what it shows
    UpdateWindow(g_main);
    ShowPage(1, 0, 0);
    std::wstring rows;
    LONG row = 0;
    bool each = true;
    for (int i = 0; i < 5; ++i) {
        Key(VK_UP);
        LONG now = (LONG)SendMessageW(g_edit, EM_EXLINEFROMCHAR, 0, Caret());
        each = each && g_page == 0 && (i == 0 || now == row - 1);
        row = now;
        rows += L" " + N(now + 1);
    }
    Check(each, L"Up goes line by line over the edge of a page: lines" + rows);
    ShowWindow(g_main, SW_HIDE);
    // text put in at the top: the caret stays, and the page is set right when it leaves the line
    ShowPage(0, 0, 0);
    Type(L"New.\nAnd new.\nAnd again.\n");
    want = L"New.\rAnd new.\rAnd again.\r" + want;
    Check(g_page == 0, L"writing at the top stays on the page");
    FillCheck(true);
    Key(VK_DOWN);
    got = All(&c);
    Check(got == want && g_page == 0 && Fullest() <= LinesPerPage(g_doc) + 1.4, L"and the lines below go on to the next pages: " + N(Fullest()) + Differ(got, want));
    // a page break put in the middle of a line, or before it, takes nothing away
    for (int where : {0, 6, 10, 21}) {
        ResetDocument();
        Type(L"First\nSecond chapter");
        SetCaret(where);
        HandleCommand(IDM_INS_PAGEBREAK);
        got = All();
        got.erase(std::remove(got.begin(), got.end(), L'\r'), got.end());
        Check(got == L"FirstSecond chapter", L"a page break at " + N(where) + L": " + got);
    }
    // a hard page break stays where it is
    ResetDocument();
    Type(L"First\nSecond chapter");
    SetCaret(6);
    HandleCommand(IDM_INS_PAGEBREAK);
    ShowPage(0, -1, 0);
    Type(L"\n");
    for (int i = 1; i <= 60; ++i) { Type(L"First chapter " + N(i) + L"\n"); }
    ShowPage(g_doc.PageCount() - 1, 0, 0);
    Check(g_doc.PageCount() == 3 && RawText(g_edit) == L"Second chapter", L"a page break stays: " + N(g_doc.PageCount()) + L" pages, the last: " + RawText(g_edit));
}

static void TestLong(const std::wstring& dir) {
    // one paragraph without Enter, longer than two pages
    for (int kind = 0; kind < 3; ++kind) {
        ResetDocument();
        std::wstring want, word = kind == 0 ? L"dummy text " : kind == 1 ? L"\x0CB6\x0CCD\x0CB0\x0CC0 \x0C95\x0CCD\x0CB7\x0CAE\x0CC6 " : L"abcdefghij";
        const wchar_t* name = kind == 0 ? L"English" : kind == 1 ? L"Kannada" : L"without a space";
        while (want.size() < 9000) { Type(word); want += word; if (kind == 2 && want.size() % 200 == 0) FillCheck(true); }
        LONG c = 0;
        std::wstring got = All(&c);
        int pages = g_doc.PageCount();
        Check(got == want && c == (LONG)want.size() && pages == 3 && g_page == 2 && AnyParts(g_doc), std::wstring(L"a long paragraph, ") + name + L", goes on over " + N(pages) + L" pages" + Differ(got, want));
        bool whole = true;
        if (kind == 0) for (int p = 0; p + 1 < pages; ++p) { auto& r = g_doc.blocks[g_doc.PageEnd(p) - 1].p; whole = whole && r.Text().back() == L' '; }
        Check(whole && Fullest() <= LinesPerPage(g_doc) + 0.01, L"it is divided between words, and no page is too long: " + N(Fullest()));
        std::wstring file = dir + L"\\flow" + N(kind) + L".docx", err;
        Check(SaveTo(file) && AnyParts(g_doc) && All() == want, L"it is saved and stays on its pages");
        Document d;
        Check(LoadDocx(file, d, err), L"the file opens " + err);
        JoinParts(d);
        Check(d.blocks.size() == 1 && d.blocks[0].p.Text() == want, L"it is one paragraph in the file" + Differ(d.blocks[0].p.Text(), want));
        Check(OpenPath(file, true) && g_doc.PageCount() == pages && All() == want && !g_doc.modified, L"opened again it is on " + N(g_doc.PageCount()) + L" pages");
        // saved again without a change, and with one
        std::wstring again = dir + L"\\flow_again.docx";
        std::string a, b;
        Check(SaveTo(again) && OpenPath(again, true) && All() == want, L"and saved again it is the same");
        ShowPage(1, 5, 0);
        Letter(L'X');
        std::wstring now = All();
        Check(now.size() == want.size() + 1 && SaveTo(again) && OpenPath(again, true) && All() == now && g_doc.PageCount() == pages, L"a letter on page 2 is saved" + Differ(All(), now));
        SaveTo(dir + L"\\flow.txt");
        std::string t;
        ReadWhole(dir + L"\\flow.txt", t);
        Check(std::count(t.begin(), t.end(), '\n') <= 1, L"in a text file it is one line");
        if (kind) continue;
        // Backspace at the top of the page: a letter goes, no line is joined
        OpenPath(file, true);
        ShowPage(1, 0, 0);
        LONG at = 0;
        All(&at);
        Key(VK_BACK);
        now = want;
        now.erase(at - 1, 1);
        got = All(&c);
        Check(got == now && c == at - 1 && g_page == 0, L"Backspace at the top of the page takes the letter before" + Differ(got, now));
        Type(L"and more words ");
        now.insert(at - 1, L"and more words ");
        FillCheck(true);
        got = All(&c);
        Check(got == now && c == at + 14 && Fullest() <= LinesPerPage(g_doc) + 1.4, L"and writing goes on to the next page: page " + N(g_page + 1) + Differ(got, now));
        HandleCommand(IDM_TOOLS_REPAGINATE);
        Check(All(&c) == now && c == at + 14, L"Repaginate keeps the text and the place");
    }
}

// Anything anywhere: the document must always be what a plain text would be after the same keys.
static void TestAny() {
    ResetDocument();
    std::mt19937 r(7);
    std::wstring want;
    LONG at = 0;
    std::wstring bad;
    int most = 0, steps = 0;
    auto say = [&](const wchar_t* what) {
        LONG c = 0;
        std::wstring got = All(&c);
        if (got != want || c != at) bad = std::wstring(what) + L" in step " + N(steps) + L", page " + N(g_page + 1) + L", caret " + N(c) + L" and " + N(at) + Differ(got, want);
        return bad.empty();
    };
    ULONGLONG until = GetTickCount64() + 9000;
    for (; steps < 700 && bad.empty() && GetTickCount64() < until; ++steps) {
        int k = r() % 20;
        if (k < 7) {
            std::wstring s;
            for (int n = 1 + r() % 60; n > 0; --n) s += L"word" + N(r() % 100) + L" ";
            SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)s.c_str());
            want.insert(at, s);
            at += (LONG)s.size();
            FillCheck(r() % 2);
            say(L"words");
        } else if (k < 11) {
            for (int n = 1 + r() % 8; n > 0; --n) { Key(VK_RETURN); Letter(L'\r'); want.insert(at++, 1, L'\r'); FillCheck(false); }
            say(L"Enter");
        } else if (k < 14) {
            for (int n = 1 + r() % 4; n > 0 && at > 0; --n) { Key(VK_BACK); want.erase(--at, 1); }
            say(L"Backspace");
        } else if (k < 15) {
            if (at < (LONG)want.size()) { Key(VK_DELETE); want.erase(at, 1); }
            say(L"Delete");
        } else {
            CommitPage();
            int p = r() % 3 == 0 ? g_doc.PageCount() - 1 : r() % g_doc.PageCount();
            ShowPage(p, 0, 0);
            LONG len = (LONG)RawText(g_edit).size();
            SetCaret(k == 15 ? 0 : k == 16 ? -1 : r() % (len + 1));
            All(&at);
        }
        most = std::max(most, g_doc.PageCount());
    }
    Check(bad.empty() && most > 3, L"any keys at any place, " + N(steps) + L" steps, up to " + N(most) + L" pages: " + (bad.empty() ? std::wstring(L"nothing is lost") : bad));
    ResetDocument();
}

void TestFlow(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestLines();
    TestLong(dir);
    TestAny();
}
