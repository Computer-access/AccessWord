// Self-test of everyday work in Doc: selecting over pages, rows and columns of a table, lists, what an edited paragraph of a Word file keeps.
#include <windows.h>

#include <algorithm>
#include <random>

#include "app.h"
#include "contents.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "resource.h"
#include "table.h"
#include "zip.h"

static void (*Check)(bool, const std::wstring&);
static std::wstring N(double n) { return std::to_wstring((long)n); }
static void Key(WPARAM k) { SendMessageW(g_edit, WM_KEYDOWN, k, 1); }
static void Letters(const std::wstring& s) { for (wchar_t c : s) SendMessageW(g_edit, WM_CHAR, c, 1); }
static void Enter() { Key(VK_RETURN); SendMessageW(g_edit, WM_CHAR, L'\r', 1); }
static std::wstring Said(int id) { g_lastSpoken.clear(); HandleCommand(id); return g_lastSpoken; }
static void Shift(WPARAM k, bool ctrl = false) {
    BYTE old[256], st[256];
    GetKeyboardState(old);
    memcpy(st, old, sizeof st);
    st[VK_SHIFT] = 0x80;
    st[VK_CONTROL] = ctrl ? 0x80 : 0;
    st[VK_MENU] = 0;
    SetKeyboardState(st);
    Key(k);
    SetKeyboardState(old);
}
static void Reset() { SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0); ResetDocument(); }

// the whole document as one text, a page break as U+000C
static std::wstring All() {
    CommitPage();
    Numbers n = ComputeNumbers(g_doc);
    std::wstring s;
    for (size_t b = 0; b < g_doc.blocks.size(); ++b) {
        if (b && !g_doc.blocks[b].p.cont) s += L'\r';
        s += PlainBlockText(g_doc, g_doc.blocks[b], n);
    }
    return s;
}
static LONG PlaceOf(int page, LONG off) {  // in All()
    Numbers n = ComputeNumbers(g_doc);
    LONG at = 0;
    for (int b = 0; b < g_doc.PageBegin(page); ++b) at += (LONG)PlainBlockText(g_doc, g_doc.blocks[b], n).size() + (g_doc.blocks[b + 1].p.cont ? 0 : 1);
    return at + off;
}
static void Fill(int lines) {
    std::wstring s;
    for (int i = 1; i <= lines; ++i) s += L"Line " + N(i) + (i % 7 ? L" of the text" : L" is a longer one, so that some of them need more than one row on the page, as in a real document") + (i < lines ? L"\r" : L"");
    SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)s.c_str());
    CommitPage();
    HandleCommand(IDM_TOOLS_REPAGINATE);
}

static void TestSelect() {
    Reset();
    Fill(150);
    int pages = g_doc.PageCount();
    // line by line over the edge
    ShowPage(0, -1, 0);
    SetCaret((LONG)EditLineIndex(g_edit, (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0) - 1));
    LONG from = PlaceOf(0, Caret());
    std::wstring all = All();
    Shift(VK_DOWN);
    std::wstring line = all.substr(from, all.find(L'\r', from) - from);
    Check(g_page == 1 && AllPagesSelected() && g_lastSpoken == line + L" selected. Page 2.", L"Shift+Down goes over the edge of a page: " + g_lastSpoken);
    Shift(VK_UP);
    Check(g_page == 0 && !AllPagesSelected() && g_lastSpoken == line + L" unselected. Page 1.", L"and Shift+Up back: " + g_lastSpoken);
    SetCaret(0);
    Shift(VK_END, true);
    Check(g_page == pages - 1 && AllPagesSelected() && g_lastSpoken == L"Selected to the end of the document, pages 1 to " + N(pages) + L".", L"Ctrl+Shift+End: " + g_lastSpoken);
    Shift(VK_LEFT);
    Check(AllPagesSelected(), L"the selection goes on on that page");
    HandleCommand(IDM_FMT_BOLD);
    int bold = 0;
    for (auto& b : g_doc.blocks) for (auto& r : b.p.runs) if (r.flags & RF_BOLD) bold += (int)r.text.size();
    CommitPage();
    int letters = 0;
    for (auto& b : g_doc.blocks) letters += (int)b.p.Text().size();
    Check(bold == letters - 1 && All() == all, L"bold on all but the last letter: " + N(bold) + L" of " + N(letters));
    Said(IDM_EDIT_UNDO);
    // any part, as with a plain text
    std::mt19937 r(11);
    std::wstring bad;
    int steps = 0, over = 0;
    ULONGLONG until = GetTickCount64() + 7000;
    for (; steps < 80 && bad.empty() && GetTickCount64() < until; ++steps) {
        std::wstring want = All();
        if (g_doc.PageCount() < 3) { SetCaret(-1); Fill(90); want = All(); }
        auto any = [&](int& p, LONG& c) { p = r() % g_doc.PageCount(); ShowPage(p, 0, 0); LONG n = (LONG)RawText(g_edit).size(); c = r() % 4 == 0 ? 0 : r() % 5 == 0 ? n : r() % (n + 1); };
        int p1, p2;
        LONG c1, c2;
        any(p1, c1);
        any(p2, c2);
        if (std::abs(p1 - p2) > 2) p2 = p1 > 0 ? p1 - 1 : p1 + 1, c2 = r() % 30;
        LONG a = PlaceOf(p1, c1), b = PlaceOf(p2, c2);
        if (a > b) std::swap(a, b);
        SelectBetween(p1, c1, p2, c2);
        over += AllPagesSelected();
        int what = r() % 4;
        LONG put = 0;
        std::wstring part = want.substr(a, b - a), now;
        if (a == b) continue;
        if (what == 0) { SendMessageW(g_edit, WM_CLEAR, 0, 0); want.erase(a, b - a); }
        else if (what == 1) { SendMessageW(g_edit, WM_CHAR, L'X', 1); want.replace(a, b - a, L"X"); }
        else if (what == 2) {
            SendMessageW(g_edit, WM_COPY, 0, 0);
            any(p1, c1);
            LONG at = put = PlaceOf(p1, c1);
            SetCaret(c1);
            SendMessageW(g_edit, WM_PASTE, 0, 0);
            want.insert(at, part);
        } else {
            HandleCommand(IDM_FMT_ITALIC);
        }
        now = All();
        if (now != want) {
            size_t i = 0;
            while (i < std::min(now.size(), want.size()) && now[i] == want[i]) ++i;
            bad = L" in step " + N(steps) + L", kind " + N(what) + L", " + N(a) + L" to " + N(b) + L": other at " + N(i) + L", " + N(now.size()) + L" and " + N(want.size()) + L" letters: \"" + now.substr(i > 20 ? i - 20 : 0, 60) + L"\" and \"" + want.substr(i > 20 ? i - 20 : 0, 60) + L"\"; pasted at " + N(put) + L" \"" + part.substr(0, 20) + L"..." + part.substr(part.size() > 20 ? part.size() - 20 : 0) + L"\"";
            for (auto& c : bad) if (c == L'\r') c = L'/';
        }
        if (bad.empty() && r() % 3 == 0) {
            HandleCommand(IDM_EDIT_UNDO);
            if (what != 3 && All().size() == want.size() && part.size() != 1) bad = L"undo in step " + N(steps) + L", kind " + N(what);
        }
    }
    Check(bad.empty() && over > 10, L"any part selected, deleted, typed over, copied and made italic, " + N(steps) + L" times, " + N(over) + L" over pages" + bad);
    Reset();
}

// row, column from 1
static LONG Cell(int row, int col) {
    std::wstring t = RawText(g_edit);
    size_t p = std::wstring::npos;
    for (int i = 0; i < row; ++i) p = t.find((wchar_t)0xFFF9, p + 1);
    size_t q = p + 2;
    for (int c = 1; c < col; ++c) q = t.find((wchar_t)7, q) + 1;
    return (LONG)q;
}
static std::wstring Grid() {
    CommitPage();
    std::wstring s;
    for (auto& b : g_doc.blocks) if (b.isTable) for (auto& row : b.t.rows) { for (auto& c : row) s += c[0].Text() + L"|"; s += L"/"; }
    return s;
}

static void TestTable(const std::wstring& dir) {
    auto make = [] {
        Reset();
        Letters(L"Before");
        Enter();
        g_testInputs = {L"3x3"};
        HandleCommand(IDM_INS_TABLE);
        for (int r = 1; r <= 3; ++r) for (int c = 1; c <= 3; ++c) { SetCaret(Cell(r, c)); Letters(std::wstring(1, (wchar_t)(L'a' + r - 1)) + (wchar_t)(L'0' + c)); }
        CommitPage();
    };
    make();
    const std::wstring full = L"a1|a2|a3|/b1|b2|b3|/c1|c2|c3|/";
    Check(Grid() == full, L"a table is filled: " + Grid());
    SetCaret(Cell(2, 2));
    std::wstring said = Said(IDM_TAB_ROWABOVE);
    Check(Grid() == L"a1|a2|a3|/|||/b1|b2|b3|/c1|c2|c3|/" && said == L"Row inserted above. Row 2, column 2. blank", L"a row above: " + said);
    Letters(L"new");
    said = Said(IDM_TAB_ROWBELOW);
    Check(Grid() == L"a1|a2|a3|/|new||/|||/b1|b2|b3|/c1|c2|c3|/" && said == L"Row inserted below. Row 3, column 2. blank", L"a row below: " + said);
    HandleCommand(IDM_EDIT_UNDO);
    Check(Grid() == L"a1|a2|a3|/|new||/b1|b2|b3|/c1|c2|c3|/", L"Ctrl+Z: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_UNDO);
    HandleCommand(IDM_EDIT_UNDO);
    Check(Grid() == full, L"back to the table as it was: " + g_lastSpoken);
    SetCaret(Cell(3, 3));
    said = Said(IDM_TAB_COLRIGHT);
    Check(Grid() == L"a1|a2|a3||/b1|b2|b3||/c1|c2|c3||/" && said == L"Column inserted to the right. Row 3, column 4. blank", L"a column to the right: " + said);
    SetCaret(Cell(1, 1));
    said = Said(IDM_TAB_COLLEFT);
    Check(Grid() == L"|a1|a2|a3||/|b1|b2|b3||/|c1|c2|c3||/" && said == L"Column inserted to the left. Row 1, column 1. blank", L"a column to the left: " + said);
    said = Said(IDM_TAB_DELCOL);
    Check(Grid() == L"a1|a2|a3||/b1|b2|b3||/c1|c2|c3||/" && said == L"Column 1 deleted. Row 1, column 1. a1", L"a column deleted: " + said);
    SetCaret(Cell(2, 1));
    said = Said(IDM_TAB_DELROW);
    Check(Grid() == L"a1|a2|a3||/c1|c2|c3||/" && said == L"Row 2 deleted. Row 2, column 1. c1", L"a row deleted: " + said);
    std::wstring file = dir + L"\\rows.docx";
    std::wstring grid = Grid();
    Check(SaveTo(file) && OpenPath(file, true) && Grid() == grid, L"saved and opened again: " + Grid());
    // merged cells: they stay whole, and no text is lost
    make();
    SetCaret(Cell(1, 1));
    g_testInputs = {L"3,1"};
    HandleCommand(IDM_FMT_MERGE);  // a1 a2 a3 over the whole width
    SetCaret(Cell(2, 1));
    g_testInputs = {L"1,2"};
    HandleCommand(IDM_FMT_MERGE);  // b1 c1 one above the other
    SetCaret(Cell(2, 2));
    Said(IDM_TAB_COLLEFT);
    const Table* t = nullptr;
    auto table = [&] { CommitPage(); for (auto& b : g_doc.blocks) if (b.isTable) t = &b.t; return t; };
    Check(table() && t->Columns() == 4 && RegionAt(*t, 0, 0).c2 == 3 && RegionAt(*t, 1, 0).r2 == 2 && !RegionAt(*t, 1, 1).Merged(), L"a column inside a merged cell makes it wider");
    SetCaret(Cell(2, 2));
    Said(IDM_TAB_ROWBELOW);
    Check(table() && t->rows.size() == 4 && RegionAt(*t, 1, 0).r2 == 3, L"a row inside a merged cell makes it higher");
    SetCaret(Cell(2, 3));
    Said(IDM_TAB_DELROW);
    Check(table() && t->rows.size() == 3 && RegionAt(*t, 1, 0).r2 == 2 && t->rows[1][0][0].Text() == L"b1", L"a merged cell keeps its text when its first row goes: " + Grid());
    SetCaret(Cell(2, 2));
    Said(IDM_TAB_DELCOL);
    SetCaret(Cell(2, 1));
    Said(IDM_TAB_DELCOL);
    Check(table() && t->Columns() == 2 && RegionAt(*t, 0, 0).c2 == 1 && t->rows[0][0][0].Text() == L"a1", L"and when its first column goes: " + Grid());
    grid = Grid();
    Check(SaveTo(file) && OpenPath(file, true) && Grid() == grid && table() && RegionAt(*t, 0, 0).c2 == 1, L"saved and opened again: " + Grid());
    Said(IDM_TAB_DELETE);
    Check(g_lastSpoken.find(L"Not in a table") == 0, L"outside a table: " + g_lastSpoken);
    SetCaret(Cell(2, 1));
    said = Said(IDM_TAB_DELETE);
    Check(Grid().empty() && said.find(L"Table deleted.") == 0, L"the table deleted: " + said);
    said = Said(IDM_EDIT_UNDO);
    Check(Grid() == grid && said == L"The table is back.", L"and back: " + said);
    // a new table is entered, and none goes into another
    make();
    SetCaret(Cell(1, 2));
    g_testInputs = {L"2x2"};
    said = Said(IDM_INS_TABLE);
    g_testInputs.clear();
    Check(Grid() == full && said.find(L"The cursor is in a table.") == 0, L"no table in a table: " + said);
    Reset();
}

static void TestLists() {
    Reset();
    HandleCommand(IDM_FMT_BULLETS);
    Letters(L"one");
    Enter();
    Letters(L"two");
    Enter();
    HandleCommand(IDM_FMT_INDENT);
    Letters(L"under");
    Enter();
    Enter();
    CommitPage();
    int level = g_doc.blocks.back().p.listLevel, list = g_doc.blocks.back().p.list;
    Enter();
    Letters(L"after");
    CommitPage();
    auto& b = g_doc.blocks;
    Check(b.size() == 4 && b[0].p.list == LT_BULLET && b[2].p.list == LT_BULLET && b[2].p.listLevel == 1 && list == LT_BULLET && level == 0 && b[3].p.list == LT_NONE && b[3].p.Text() == L"after",
          L"Enter in an empty item goes one level up, then ends the list: " + N(b.size()) + L" paragraphs, level " + N(level) + L", " + g_lastSpoken);
    // Enter after a heading
    Reset();
    HandleCommand(IDM_FMT_H1 + 1);
    Letters(L"Title");
    Enter();
    Letters(L"text");
    CommitPage();
    Check(b.size() == 2 && b[0].p.heading == 2 && !b[1].p.heading && b[1].p.Text() == L"text" && b[1].p.runs[0].flags == 0 && b[1].p.runs[0].halfPts == 0,
          L"after a heading comes normal text: " + N(b[0].p.heading) + L", " + (b.size() > 1 ? N(b[1].p.heading) + L", flags " + N(b[1].p.runs[0].flags) + L", size " + N(b[1].p.runs[0].halfPts) : L""));
    SetCaret(2);
    Enter();
    CommitPage();
    Check(b.size() == 3 && b[0].p.heading == 2 && b[1].p.heading == 2, L"a heading divided in the middle stays a heading in both parts");
    SetCaret(0);
    Enter();
    CommitPage();
    Check(b.size() == 4 && b[1].p.heading == 2 && b[1].p.Text() == L"Ti", L"Enter before a heading keeps it");
    Reset();
}

static std::string XmlOf(const std::wstring& file) {
    zipx::Reader z;
    std::string x;
    if (z.Open(file)) z.Read("word/document.xml", x);
    return x;
}

// One letter typed in a paragraph of a Word file: all the rest of it is still there.
static void TestKept(const std::wstring& dir) {
    Document d;
    NewDocument(d);
    d.blocks.clear();
    const char* paras[] = {
        "<w:p><w:pPr><w:spacing w:before=\"60\" w:after=\"240\" w:line=\"300\" w:lineRule=\"exact\"/><w:ind w:left=\"300\" w:right=\"700\"/></w:pPr>"
        "<w:bookmarkStart w:id=\"5\" w:name=\"place\"/><w:r><w:t xml:space=\"preserve\">Some words </w:t></w:r><w:r><w:rPr><w:highlight w:val=\"yellow\"/></w:rPr><w:t>marked</w:t></w:r>"
        "<w:bookmarkEnd w:id=\"5\"/><w:r><w:rPr><w:smallCaps/><w:spacing w:val=\"20\"/></w:rPr><w:t xml:space=\"preserve\"> small caps</w:t></w:r></w:p>",
        "<w:p><w:r><w:t xml:space=\"preserve\">Figure </w:t></w:r><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> SEQ Figure </w:instrText></w:r>"
        "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>7</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r><w:r><w:t xml:space=\"preserve\"> of the book</w:t></w:r></w:p>",
        "<w:p><w:r><w:t xml:space=\"preserve\">Old and </w:t></w:r><w:del w:id=\"9\" w:author=\"A\" w:date=\"2026-01-01T00:00:00Z\"><w:r><w:delText>gone</w:delText></w:r></w:del><w:r><w:t xml:space=\"preserve\"> new</w:t></w:r></w:p>"};
    for (const char* x : paras) { Block b; b.raw = x; b.dirty = false; d.blocks.push_back(b); }
    std::wstring file = dir + L"\\kept.docx", err;
    Check(SaveDocx(d, file, err) && OpenPath(file, true), L"a file with much in it opens " + err);
    CommitPage();
    Check(g_doc.blocks.size() == 3 && RawText(g_edit).find(L"Some words marked small caps\rFigure 7 of the book\rOld and ") == 0, L"it shows: " + RawText(g_edit));
    for (const wchar_t* at : {L"words", L"ed small", L"book", L"new"}) { SetCaret((LONG)RawText(g_edit).find(at) + 1); Letters(L"q"); }
    Check(SaveTo(file), L"it is saved");
    std::string x = XmlOf(file);
    std::string missing;
    for (const char* k : {"w:highlight w:val=\"yellow\"", "<w:smallCaps/>", "w:name=\"place\"", "<w:bookmarkEnd w:id=\"5\"/>", "SEQ Figure", "<w:delText>gone</w:delText>", "w:right=\"700\"", "w:lineRule=\"exact\"", "w:after=\"240\"", "wqords", "bqook", "nqew"})
        if (x.find(k) == std::string::npos) missing += std::string(" ") + k;
    Check(missing.empty(), L"a letter typed in each paragraph changes nothing else:" + std::wstring(missing.begin(), missing.end()));
    Check(OpenPath(file, true) && RawText(g_edit).find(L"Some wqords markeqd small caps\rFigure 7 of the bqook\r") == 0, L"and opens: " + RawText(g_edit));
    Reset();
}

static std::wstring HereLine() {  // the paragraph of the cursor
    std::wstring t = RawText(g_edit);
    size_t c = std::min((size_t)Caret(), t.size()), a = c ? t.rfind(L'\r', c - 1) : std::wstring::npos;
    a = a == std::wstring::npos ? 0 : a + 1;
    return t.substr(a, t.find(L'\r', a) - a);
}
// The table of contents: its lines, "Two 5|Three 7|"
static std::wstring Toc() {
    CommitPage();
    toc::Range r = toc::Find(g_doc);
    std::wstring s;
    for (int i = r.from; i >= 0 && i < r.to; ++i) { std::wstring t = g_doc.blocks[i].p.Text(); std::replace(t.begin(), t.end(), L'\t', L' '); s += t + L"|"; }
    return s;
}
// and the pages the headings are on
static std::wstring Wanted() {
    std::wstring s;
    toc::Range r = toc::Find(g_doc);
    for (int p = 0; p < g_doc.PageCount(); ++p) for (int i = g_doc.PageBegin(p); i < g_doc.PageEnd(p); ++i) if (const Block& b = g_doc.blocks[i]; !b.isTable && b.p.heading && b.p.heading < 4 && !b.p.cont && (i < r.from || i >= r.to)) s += b.p.Text() + L" " + N(g_doc.wordPage[p]) + L"|";
    return s;
}
static void TestContents(const std::wstring& dir) {
    Reset();
    for (int i = 1; i <= 6; ++i) {
        HandleCommand(i % 3 ? IDM_FMT_H1 : IDM_FMT_H1 + 1);
        Letters(L"Part " + N(i));
        Enter();
        std::wstring t;
        for (int k = 0; k < 25; ++k) t += L"Some words of the text " + N(k) + L"\r";
        SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)t.c_str());
        CommitPage();
        HandleCommand(IDM_TOOLS_REPAGINATE);
        HandleCommand(IDM_NAV_LASTPAGE);
        SetCaret(1 << 30);
    }
    std::wstring all = All();
    int pages = g_doc.PageCount();
    HandleCommand(IDM_NAV_FIRSTPAGE);
    SetCaret(0);
    std::wstring s = Said(IDM_INS_TOC);
    Check(s.find(L"Table of contents inserted with 6 headings.") == 0 && Toc() == Wanted(), L"a table of contents on " + N(pages) + L" pages: " + s + L" " + Toc() + L" for " + Wanted());
    Check(RawText(g_edit).find(L"Contents\rPart 1\t") == 0, L"it stands where the cursor was: " + RawText(g_edit).substr(0, 60));
    // a line leads to its heading
    SetCaret((LONG)RawText(g_edit).find(L"Part 5") + 2);
    s = Said(IDM_REF_OPENLINK);
    Check(HereLine().find(L"Part 5") == 0 && g_page > 1, L"a line of it leads to the heading: " + s);
    // another page before the heading: the table says so, and is renewed
    HandleCommand(IDM_INS_PAGEBREAK);
    CommitPage();
    std::wstring old = Toc();
    g_testInputs.clear();
    Check(old != Wanted(), L"after a page break the numbers are old: " + old + L" for " + Wanted());
    s = Said(IDM_INS_TOC);
    Check(s.find(L"The table of contents is up to date, with 6 headings.") == 0 && Toc() == Wanted(), L"it is renewed: " + s + L" " + Toc() + L" for " + Wanted());
    int n = 0;
    for (auto& b : g_doc.blocks) n += !b.isTable && b.p.Text() == L"Contents";
    Check(n == 1, L"and not put in twice");
    std::wstring file = dir + L"\\contents.docx", want = Toc();
    Check(SaveTo(file), L"it is saved");
    std::string x = XmlOf(file);
    auto count = [&](const char* k) { int c = 0; for (size_t at = 0; (at = x.find(k, at)) != std::string::npos; ++at) ++c; return c; };
    Check(count("w:fldCharType=\"begin\"") == 1 && count("w:fldCharType=\"end\"") == 1 && count(" TOC \\o") == 1 && count("<w:bookmarkStart") == 6 && count("<w:hyperlink w:anchor=\"_Toc") == 6, L"as a field of Word, with a mark at each heading");
    Check(OpenPath(file, true) && Toc() == want, L"and opens again: " + Toc());
    // one that Word made: in a frame of its own, each line with fields inside, the end in an empty paragraph
    Document d;
    NewDocument(d);
    d.blocks.clear();
    auto entry = [](const std::string& head, int k) {
        std::string a = "_Toc10" + std::to_string(k);
        return "<w:p><w:pPr><w:pStyle w:val=\"TOC1\"/></w:pPr>" + head + "<w:hyperlink w:anchor=\"" + a + "\" w:history=\"1\"><w:r><w:t>Chapter " + std::to_string(k) + "</w:t></w:r><w:r><w:tab/></w:r><w:r><w:fldChar w:fldCharType=\"begin\"/></w:r>"
               "<w:r><w:instrText xml:space=\"preserve\"> PAGEREF " + a + " \\h </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>9</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:hyperlink></w:p>";
    };
    std::vector<std::string> xs = {
        "<w:p><w:r><w:t>Contents</w:t></w:r></w:p>",
        entry("<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> TOC \\o \"1-3\" \\h \\z \\u </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>", 1), entry("", 2),
        "<w:p><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p>"};
    for (int k = 1; k <= 3; ++k) {
        xs.push_back("<w:p><w:pPr><w:pStyle w:val=\"Heading1\"/></w:pPr>" + (k < 3 ? "<w:bookmarkStart w:id=\"" + std::to_string(k) + "\" w:name=\"_Toc10" + std::to_string(k) + "\"/>" : std::string()) + "<w:r><w:t>Chapter " + std::to_string(k) + "</w:t></w:r>" +
                     (k < 3 ? "<w:bookmarkEnd w:id=\"" + std::to_string(k) + "\"/>" : std::string()) + "</w:p>");
        xs.push_back("<w:p><w:r><w:t>Text</w:t></w:r><w:r><w:br w:type=\"page\"/></w:r></w:p>");
    }
    xs.push_back("<w:p><w:r><w:t>End</w:t></w:r></w:p>");
    for (auto& k : xs) { Block b; b.raw = k; b.dirty = false; d.blocks.push_back(b); }
    file = dir + L"\\contents_word.docx";
    std::wstring err;
    Check(SaveDocx(d, file, err) && OpenPath(file, true) && Toc() == L"Chapter 1 9|Chapter 2 9|", L"the table of contents of Word is known: " + Toc());
    SetCaret((LONG)RawText(g_edit).find(L"Chapter 2") + 2);
    s = Said(IDM_REF_OPENLINK);
    Check(HereLine().find(L"Chapter 2") == 0 && g_page == 1, L"its lines lead to the headings: " + s);
    s = Said(IDM_INS_TOC);
    Check(s.find(L"The table of contents is up to date, with 3 headings.") == 0 && Toc() == L"Chapter 1 1|Chapter 2 2|Chapter 3 3|", L"and it is renewed: " + s + L" " + Toc());
    Check(SaveTo(file), L"and saved");
    x = XmlOf(file);
    Check(count("w:fldCharType=\"begin\"") == 1 && count("w:fldCharType=\"end\"") == 1 && count("<w:bookmarkStart") == 3 && count("<w:bookmarkEnd") == 3, L"with one field and three marks");
    HandleCommand(IDM_EDIT_UNDO);
    Check(Toc() == L"Chapter 1 9|Chapter 2 9|", L"undo brings the old one back: " + Toc());
    Reset();
}

static void TestText(const std::wstring& dir) {
    // a text file stays a text file, whatever its name ends with
    std::wstring file = dir + L"\\notes.md", again;
    std::string was = "# Title\r\n\r\nಕನ್ನಡ text\r\n", now;
    WriteWhole(file, {&was});
    Check(OpenPath(file, true), L"a Markdown file opens");
    SetCaret(2);
    Letters(L"A");
    ReadWhole(file, now);
    bool saved = SaveTo(file);
    now.clear();
    ReadWhole(file, now);
    Check(saved && now == "# ATitle\r\n\r\nಕನ್ನಡ text\r\n", L"and is saved as text: " + std::wstring(now.begin(), now.end()).substr(0, 60));
    // a long one gets nothing between its pages
    file = dir + L"\\long.txt";
    was.clear();
    for (int i = 1; i <= 200; ++i) was += "Line " + std::to_string(i) + "\r\n";
    WriteWhole(file, {&was});
    Check(OpenPath(file, true) && g_doc.PageCount() > 3, L"a long text file is on " + N(g_doc.PageCount()) + L" pages");
    ShowPage(2, 0, 0);
    Letters(L"Q");
    CommitPage();
    now.clear();
    saved = SaveTo(file);
    ReadWhole(file, now);
    size_t q = now.find('Q');
    if (q != std::string::npos) now.erase(q, 1);
    Check(saved && q != std::string::npos && now == was, L"and is saved line by line as it was: " + N(now.size()) + L" of " + N(was.size()) + L" bytes");
    Reset();
}

void TestWork(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestSelect();
    TestTable(dir);
    TestLists();
    TestKept(dir);
    TestContents(dir);
    TestText(dir);
}
