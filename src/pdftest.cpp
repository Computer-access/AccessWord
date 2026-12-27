// Self-test of the PDF files: reading, and saving from the three editors. Part of --selftest, see selftest.cpp.
#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "app.h"
#include "quickres.h"
#include "docx.h"
#include "pdfexport.h"
#include "pdfres.h"
#include "pdfui.h"
#include "sheetui.h"
#include "slideui.h"
#include "xml.h"

using namespace pdf;

static void (*Check)(bool, const std::wstring&);
static std::wstring g_dir;
static bool Has(const std::wstring& s, const std::wstring& part) { return s.find(part) != std::wstring::npos; }
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::wstring Said(int cmd) { g_lastSpoken.clear(); PdfCommand(cmd); return g_lastSpoken; }
static std::wstring Said(int cmd, const std::wstring& answer) { g_testInputs.assign(1, answer); std::wstring s = Said(cmd); g_testInputs.clear(); return s; }
static void Says(int cmd, const std::wstring& part, const std::wstring& what) { std::wstring s = Said(cmd); Check(Has(s, part), what + L": " + s.substr(0, 160)); }
static std::wstring Sum() {
    int k[101] = {0};
    for (auto& i : PdfView().items) { if (IsHeading(i)) ++k[1]; else if (i.kind <= 100) ++k[i.kind]; }
    return std::to_wstring(PdfPages().size()) + L" pages, " + std::to_wstring(PdfView().text.size()) + L" letters, " + std::to_wstring(k[1]) + L" headings, " + std::to_wstring(k[100]) + L" links, " + std::to_wstring(k[K_ROW]) + L" tables, " + std::to_wstring(k[K_PICTURE]) + L" pictures";
}
static ULONGLONG Now() { return GetTickCount64(); }

// Two commands with the same shortcut, or a menu that promises another shortcut than there is
static void TestKeys() {
    HACCEL a = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_PDFACCEL));
    ACCEL k[200];
    int n = CopyAcceleratorTableW(a, k, 200), alt = 0;
    std::set<int> seen, ids;
    bool twice = false;
    for (int i = 0; i < n; ++i) {
        if (!seen.insert((k[i].fVirt & (FSHIFT | FCONTROL | FALT)) << 16 | k[i].key).second) twice = true;
        if ((k[i].fVirt & FCONTROL) && (k[i].fVirt & FALT) && (k[i].key < VK_LEFT || k[i].key > VK_DOWN)) ++alt;
        ids.insert(k[i].cmd);
    }
    ACCEL q[50];
    for (int i = CopyAcceleratorTableW(LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_QUICKACCEL)), q, 50); i-- > 0;) { if (seen.count((q[i].fVirt & (FSHIFT | FCONTROL | FALT)) << 16 | q[i].key)) twice = true; ids.insert(q[i].cmd); }
    Check(n > 60 && !twice && !alt, L"PDF window: " + std::to_wstring(n) + L" shortcuts, none twice, none with Ctrl+Alt but the arrows");
    std::wstring bad;
    std::function<void(HMENU, bool)> look = [&](HMENU x, bool all) {
        std::map<wchar_t, int> letters;
        for (int i = 0; i < GetMenuItemCount(x); ++i) {
            wchar_t t[200] = L"";
            GetMenuStringW(x, i, t, 200, MF_BYPOSITION);
            std::wstring s = t;
            size_t p = s.find(L'&');
            if (!s.empty() && p != std::wstring::npos && letters[(wchar_t)towlower(s[p + 1])]++) bad += s + L"; ";
            if (HMENU sub = GetSubMenu(x, i)) { look(sub, all); continue; }
            if (all && s.find(L'\t') != std::wstring::npos && !ids.count(GetMenuItemID(x, i))) bad += s + L"; ";
        }
    };
    HMENU m = LoadMenuW(g_inst, MAKEINTRESOURCEW(IDR_PDFMENU));
    look(m, true);
    DestroyMenu(m);
    look(GetSubMenu(GetMenu(g_main), 0), false);
    Check(bad.empty(), L"PDF window: menu letters and shortcuts " + (bad.empty() ? L"are right" : bad));
}

// Vowel signs and conjuncts that a font draws in another order than they are written
static void TestOrder() {
    typedef std::vector<Token> T;
    auto tok = [](std::initializer_list<const wchar_t*> l) { T t; for (auto s : l) { Token k; k.u = s; t.push_back(k); } return t; };
    struct { T in; const wchar_t* out; const wchar_t* what; } v[] = {
        {tok({L"\x0C95", L"\x0CBF"}), L"\x0C95\x0CBF", L"Kannada, already in order"},
        {tok({L"\x093F", L"\x0915"}), L"\x0915\x093F", L"Hindi short i before its letter"},
        {tok({L"\x0BC6", L"\x0B95"}), L"\x0B95\x0BC6", L"Tamil e before its letter"},
        {tok({L"\x0D46", L"\x0D15", L"\x0D3E"}), L"\x0D15\x0D4A", L"Malayalam o around its letter"},
    };
    for (auto& x : v) { std::wstring s = InOrder(x.in, true); Check(s == x.out, std::wstring(L"order of letters, ") + x.what); }
}

static std::wstring Heads() { std::wstring s; for (auto& i : PdfView().items) if (IsHeading(i)) s += std::to_wstring(i.level) + L":" + PdfView().text.substr(i.at, i.end - i.at) + L"|"; return s; }

// A document made here, as PDF, and read again: nothing may be lost
static const wchar_t* kKn = L"\x0CA8\x0CCD\x0CAF\x0CBE\x0CAF\x0CB6\x0CBE\x0CB8\x0CCD\x0CA4\x0CCD\x0CB0\x0CA6\x0CB2\x0CCD\x0CB2\x0CBF \x0CAA\x0CCD\x0CB0\x0CA4\x0CCD\x0CAF\x0C95\x0CCD\x0CB7, \x0C85\x0CA8\x0CC1\x0CAE\x0CBE\x0CA8, \x0C89\x0CAA\x0CAE\x0CBE\x0CA8 \x0CAE\x0CA4\x0CCD\x0CA4\x0CC1 \x0CB6\x0CAC\x0CCD\x0CA6 \x0C8E\x0C82\x0CAC \x0CA8\x0CBE\x0CB2\x0CCD\x0C95\x0CC1 \x0CAA\x0CCD\x0CB0\x0CAE\x0CBE\x0CA3\x0C97\x0CB3\x0CBF\x0CB5\x0CC6. \x0C95\x0CCB\x0CB5\x0CBF\x0CA6\x0CB0\x0CC1, \x0CA6\x0CC8\x0CB5, \x0CB8\x0CCC\x0C96\x0CCD\x0CAF, \x0C85\x0CB0\x0CCD\x0CA5, \x0C95\x0CC3\x0CB7\x0CCD\x0CA3.";
static const wchar_t* kHi = L"\x0928\x094D\x092F\x093E\x092F \x0926\x0930\x094D\x0936\x0928 \x092E\x0947\x0902 \x091A\x093E\x0930 \x092A\x094D\x0930\x092E\x093E\x0923 \x0939\x0948\x0902, \x0915\x093F\x0928\x094D\x0924\x0941 \x092C\x094C\x0926\x094D\x0927 \x0926\x094B \x092E\x093E\x0928\x0924\x0947 \x0939\x0948\x0902\x0964";
static ::Para Line(const std::wstring& t, int heading = 0, int list = 0, int level = 0) { ::Para p; Run r; r.text = t; p.runs.push_back(r); p.heading = (uint8_t)heading; p.list = (uint8_t)list; p.listLevel = (uint8_t)level; return p; }

static void TestOwn() {
    if (PdfOpen()) ClosePdfWindow();
    ResetDocument();
    Document d;
    NewDocument(d);
    d.blocks.clear();
    auto add = [&](const ::Para& p) { Block b; b.p = p; d.blocks.push_back(b); };
    add(Line(L"\x0CAA\x0CCD\x0CB0\x0CAE\x0CBE\x0CA3\x0C97\x0CB3\x0CC1 and Logic", 1));
    ::Para p = Line(kKn);
    Note n;
    n.paras.push_back(Line(L"A note under the line, in \x0C95\x0CA8\x0CCD\x0CA8\x0CA1 too."));
    d.notes.push_back(n);
    Run r;
    r.kind = RK_NOTE;
    r.ref = 0;
    p.runs.push_back(r);
    add(p);
    p = Line(kHi);
    r = Run();
    r.text = L" A link";
    r.link = L"https://www.example.org/a?b=1&c=(2)";
    p.runs.push_back(r);
    r = Run();
    r.text = L" and bold, italic words with an office: fi fl ffi.";
    r.flags = RF_BOLD | RF_ITALIC;
    p.runs.push_back(r);
    add(p);
    add(Line(L"The points", 2));
    add(Line(L"First point", 0, LT_BULLET));
    add(Line(L"\x0C8E\x0CB0\x0CA1\x0CA8\x0CC6\x0CAF \x0C85\x0C82\x0CB6", 0, LT_BULLET));
    add(Line(L"Counted", 0, LT_NUMBER));
    add(Line(L"Counted too", 0, LT_NUMBER));
    Block b;
    b.isTable = true;
    const wchar_t* cells[3][3] = {{L"\x0CB9\x0CC6\x0CB8\x0CB0\x0CC1", L"Marks", L"Place"}, {L"Ravi", L"71", L"Mysuru"}, {L"Sita", L"", L"Udupi"}};
    for (auto& row : cells) { b.t.rows.emplace_back(); for (auto c : row) b.t.rows.back().push_back({*c ? Line(c) : ::Para()}); }
    d.blocks.push_back(b);
    add(Line(L"After the table"));
    p = Line(L"On a new page", 2);
    p.brBefore = true;
    add(p);
    std::wstring word;
    for (int i = 0; i < 400; ++i) word += L"Words of a paragraph that is longer than a page number " + std::to_wstring(i) + L". ";
    add(Line(word));
    Paginate(d, false);
    TakeDocument(std::move(d), L"");
    std::wstring out = g_dir + L"own.pdf", said = SaveDocumentAsPdf(&out);
    Check(Has(said, L"Saved as own.pdf"), L"a new document as PDF: " + said);
    if (!OpenPath(out, true)) { Check(false, L"own.pdf opens"); return; }
    const std::wstring& t = PdfView().text;
    Check(Has(t, kKn), L"Kannada comes back letter by letter");
    Check(Has(t, kHi), L"Hindi comes back letter by letter");
    if (!Has(t, kKn)) Check(false, t.substr(0, 400));
    Check(Heads() == L"1:\x0CAA\x0CCD\x0CB0\x0CAE\x0CBE\x0CA3\x0C97\x0CB3\x0CC1 and Logic|2:The points|2:On a new page|", L"headings come back with their levels: " + Heads());
    Check(Has(t, L"First point") && Has(t, L"2. Counted too") && Has(t, L"office: fi fl ffi."), L"lists with their signs");
    Check(Has(t, L"\x0CB9\x0CC6\x0CB8\x0CB0\x0CC1\tMarks\tPlace\rRavi\t71\tMysuru\rSita\t\tUdupi\r"), L"a table comes back in rows and cells, an empty cell too");
    bool web = false;
    for (auto& l : PdfView().links) web |= l.url == L"https://www.example.org/a?b=1&c=(2)";
    Check(web, L"the web link comes back");
    Check(Has(t, word.substr(0, 1500)), L"a long paragraph is not broken in its lines");
    // the window: from place to place
    PdfCommand(IDV_FIRSTPAGE);
    Says(IDV_NEXTHEAD, L"The points, heading level 2", L"H");
    Says(IDV_PREVHEAD, L"heading level 1", L"Shift+H");
    Says(IDV_PREVHEAD, L"No previous heading", L"Shift+H at the first one");
    Says(IDV_NEXTLINK, L"1, link", L"K goes to the mark of the note");
    Says(IDV_FOLLOW, L"A note under the line", L"Enter goes to the note");
    Says(IDV_BACK, L"Page 1", L"Backspace goes back");
    Says(IDV_NEXTLINK, L"1, link", L"the note itself, with its way back");
    Says(IDV_NEXTLINK, L"A link, link", L"the next link");
    Says(IDV_FOLLOW, L"open https://www.example.org", L"Enter on a web link");
    Says(IDV_NEXTTABLE, L"Table, 3 rows", L"T");
    Says(IDV_CELLDOWN, L"Ravi. Row 2", L"Ctrl+Alt+Down");
    Says(IDV_CELLRIGHT, L"71. Marks. Column 2", L"Ctrl+Alt+Right says the heading of the column");
    Says(IDV_CELLDOWN, L"blank. Row 3", L"an empty cell");
    Says(IDV_CELLDOWN, L"Last row", L"the last row");
    Says(IDV_WHERE, L"In a table with 3 rows. Under the heading The points", L"where am I");
    Says(IDV_NEXTPAGE, L"Page 2. Heading level 2  On a new page", L"Ctrl+Page Down");
    Check(Has(Said(IDV_LIST, L"1 1"), L"The points"), L"the list of headings: " + g_lastSpoken);
    Check(Has(Said(IDV_LIST, L"0 2"), L"On a new page"), L"the list of bookmarks: " + g_lastSpoken);
    Check(Has(Said(IDV_FIND, L"\x0C95\x0CC3\x0CB7\x0CCD\x0CA3"), L"\x0C95\x0CC3\x0CB7\x0CCD\x0CA3"), L"find a Kannada word: " + g_lastSpoken.substr(0, 80));
    Says(IDV_INFO, L"Made for screen readers: yes", L"about this file");
    // reading: a heading and a link by the arrows
    auto key = [](WPARAM k) { g_lastSpoken.clear(); SendMessageW(g_pdfText, WM_KEYDOWN, k, 0); return g_lastSpoken; };
    PdfCommand(IDV_FIRSTPAGE);
    PdfCommand(IDV_NEXTHEAD);
    std::wstring s = key(VK_UP);
    for (int i = 0; i < 5 && !Has(s, L"link  A link out of link"); ++i) s = key(VK_UP);
    Check(Has(s, L"link  A link out of link  and bold"), L"a line with a link: " + s);
    PdfCommand(IDV_NEXTHEAD);
    key(VK_UP);
    s = key(VK_DOWN);
    Check(s == L"Heading level 2  The points", L"Down to a heading: " + s);
    // the text as a document
    std::wstring dx = g_dir + L"from_pdf.docx", tx = g_dir + L"from_pdf.txt";
    Check(SavePdfTextTo(dx) && SavePdfTextTo(tx), L"the text of a PDF file as .docx and .txt");
    PdfCommand(IDV_EDIT);
    std::wstring all;
    int heads = 0, tables = 0, links = 0;
    for (auto& k : g_doc.blocks) { if (k.isTable) { ++tables; continue; } all += k.p.Text() + L"\n"; heads += k.p.heading > 0; for (auto& q : k.p.runs) links += !q.link.empty(); }
    Check(Has(all, kKn) && heads == 3 && tables == 1 && links == 1 && g_doc.path.empty() && g_doc.modified, L"Edit in Doc: a new document with 3 headings, a table and a link");
    ResetDocument();
    Check(OpenPath(dx, true) && Has(g_doc.blocks[0].p.Text(), L"and Logic"), L"the .docx opens again");
}

static void TestOthers() {
    if (!There(g_dir + L"pdf_journal.pdf")) { Check(false, L"pdf_journal.pdf is missing: run tests\\make_pdf_like.py"); return; }
    Check(OpenPath(g_dir + L"pdf_journal.pdf", false), L"a file without tags opens: " + g_lastSpoken + L" " + Sum());
    const std::wstring& t = PdfView().text;
    Check(!Has(t, L"The Journal of Reasoning") && PdfView().edges == 12, L"headers and footers are left out: " + std::to_wstring(PdfView().edges));
    Check(Has(t, L"The first is perception, which comes from the contact of a sense with its object."), L"lines are joined to paragraphs, a divided word too");
    size_t a = t.find(L"column 1, part 3"), b = t.find(L"column 2, part 1");
    Check(a != std::wstring::npos && a < b, L"the first column comes before the second");
    Check(Has(Heads(), L"On the Means of Knowing") && Has(Heads(), L"2. Inference"), L"headings by the size of the letters: " + Heads());
    Check(Has(t, L"Name\tMarks\tPlace\rRavi\t71\tMysuru"), L"a table by its lines");
    Says(IDV_LASTPAGE, L"Page 4 (6 in the file)", L"the printed page number");
    Check(Has(Said(IDV_GOTO, L"ii"), L"Page ii (2 in the file)"), L"go to page ii: " + g_lastSpoken.substr(0, 60));
    Check(Has(Said(IDV_GOTO, L"9"), L"There is no page 9"), L"go to a page that is not there: " + g_lastSpoken);
    Says(IDV_NEXTFIELD, L"Check this source", L"a comment");
    Says(IDV_NEXTFIELD, L"Your name, Ravi", L"a form field with its value");
    PdfCommand(IDV_EDGES);
    Check(Has(PdfView().text, L"The Journal of Reasoning"), L"headers and footers on: " + g_lastSpoken);
    PdfCommand(IDV_LINES);
    Check(Has(PdfView().text, L"\rhas its own"), L"lines as on the page: " + g_lastSpoken);
    PdfCommand(IDV_LINES);
    PdfCommand(IDV_EDGES);
    std::wstring whole = PdfView().text;

    Check(OpenPath(g_dir + L"pdf_damaged.pdf", false) && PdfView().text == whole, L"a damaged file gives the same text: " + g_lastSpoken);
    g_testInputs.clear();
    g_lastSpoken.clear();
    Check(!OpenPath(g_dir + L"pdf_locked.pdf", false) && g_lastSpoken == L"password", L"a file with a password asks for it");
    g_testInputs = {L"no", L"nyaya"};
    bool twice = OpenPath(g_dir + L"pdf_locked.pdf", false);
    Check(!twice, L"a wrong password does not open it");
    g_testInputs = {L"nyaya"};
    Check(OpenPath(g_dir + L"pdf_locked.pdf", false) && PdfView().text == whole, L"the right password opens it");
    g_testInputs.clear();
    Check(OpenPath(g_dir + L"pdf_nocopy.pdf", false) && PdfView().text == whole, L"a file that may not be copied from can be read");
    PdfCommand(IDV_SELALL);
    Says(IDV_COPY, L"does not allow", L"its text is not copied");
    Says(IDV_EDIT, L"does not allow", L"nor taken as a document");
    Check(OpenPath(g_dir + L"pdf_scan.pdf", false) && Has(g_lastSpoken, L"OCR"), L"a scanned file: " + g_lastSpoken);
    Check(OpenPath(g_dir + L"pdf_oldfont.pdf", false) && Has(g_lastSpoken, L"Nudi"), L"an old Nudi font: " + g_lastSpoken);
    std::wstring no = g_dir + L"not_a.pdf";
    HANDLE h = CreateFileW(no.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD w;
    WriteFile(h, "This is a text", 14, &w, nullptr);
    CloseHandle(h);
    Check(!OpenPath(no, false) && Has(g_lastSpoken, L"not a PDF"), L"a file that is no PDF: " + g_lastSpoken);
    Check(PdfOpen() && !PdfView().text.empty(), L"the file that was open stays open");

    // the same in an ordinary edit box
    ClosePdfWindow();
    g_pdfPlainBox = true;
    Check(OpenPath(g_dir + L"pdf_journal.pdf", true), L"without Rich Edit the file opens too");
    PdfCommand(IDV_LASTPAGE);
    Check(PdfPageNow() == 5, L"and its pages are found");
    Says(IDV_PREVHEAD, L"2. Inference", L"and its headings");
    ClosePdfWindow();
    g_pdfPlainBox = false;
}

static void TestLarge() {
    Document d;
    NewDocument(d);
    d.blocks.clear();
    for (int i = 0; i < 12000; ++i) {
        Block b;
        b.p = Line((i % 3 ? std::wstring(L"Paragraph ") : std::wstring(kKn) + L" ") + std::to_wstring(i) + L". The quick brown fox jumps over the lazy dog, again and again, until the line is full and a second one begins.", i % 100 ? 0 : 1);
        d.blocks.push_back(b);
    }
    Paginate(d, false);
    ResetDocument();
    TakeDocument(std::move(d), L"");
    std::wstring out = g_dir + L"large.pdf";
    ULONGLONG a = Now();
    std::wstring said = SaveDocumentAsPdf(&out);
    ULONGLONG b = Now();
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    GetFileAttributesExW(out.c_str(), GetFileExInfoStandard, &fa);
    Check(Has(said, L"Saved"), L"a large document as PDF: " + said + L" " + std::to_wstring(b - a) + L" ms, " + std::to_wstring(fa.nFileSizeLow / 1024) + L" KB");
    ResetDocument();
    a = Now();
    bool ok = OpenPath(out, true);
    b = Now();
    Check(ok && PdfPages().size() > 500, L"and it opens: " + std::to_wstring(b - a) + L" ms, " + Sum());
    a = Now();
    PdfCommand(IDV_LASTPAGE);
    PdfCommand(IDV_PREVHEAD);
    b = Now();
    Check(Has(g_lastSpoken, L"11900") && b - a < 3000, L"to its last heading: " + std::to_wstring(b - a) + L" ms");
    Check(Has(Said(IDV_FIND, L"Paragraph 11999"), L"11999"), L"find near its end");
    ClosePdfWindow();
}

void TestPdf(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    g_dir = dir + L"\\";
    TestKeys();
    TestOrder();
    // the samples of the three editors
    struct { const wchar_t *file, *out, *text; } v[] = {
        {L"word_sample.docx", L"from_word.pdf", L"The first footnote from Word."},
        {L"excel_sample.xlsx", L"from_sheet.pdf", L"Item\tQty\tRate\tAmount\tDate\tPaid"},
        {L"powerpoint_sample.pptx", L"from_slides.pdf", L"Name\tMarks\tPlace"}};
    for (auto& x : v) {
        std::wstring in = g_dir + x.file, out = g_dir + x.out, said;
        if (!There(in)) { Check(false, in + L" is missing"); continue; }
        DeleteFileW(out.c_str());
        OpenPath(in, true);
        ULONGLONG t = Now();
        said = IsWorkbookPath(in) ? SaveWorkbookAsPdf(&out) : IsDeckPath(in) ? SaveDeckAsPdf(&out, true) : SaveDocumentAsPdf(&out);
        Check(Has(said, L"Saved as") && There(out), std::wstring(x.out) + L": " + said + L" " + std::to_wstring(Now() - t) + L" ms");
        bool ok = OpenPath(out, true) && PdfOpen();
        Check(ok && Has(PdfView().text, x.text), std::wstring(x.out) + L" opens again: " + Sum());
        if (IsDeckPath(in)) Check(Has(Heads(), L"1:Marks|"), L"titles of slides are headings: " + Heads());
    }
    if (WorkbookOpen()) CloseWorkbookWindow();
    if (DeckOpen()) CloseDeckWindow();
    TestOwn();
    TestOthers();
    TestLarge();
    if (PdfOpen()) ClosePdfWindow();
    ResetDocument();
}
