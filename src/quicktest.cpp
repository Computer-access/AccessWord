// Self-test of the old files (.doc, .xls, .ppt), of passwords, and of what makes everyday work quick.
#include <windows.h>

#include <functional>

#include "app.h"
#include "docx.h"
#include "files.h"
#include "oldfile.h"
#include "oldopen.h"
#include "pdfui.h"
#include "quick.h"
#include "quickres.h"
#include "resource.h"
#include "sheetres.h"
#include "sheetui.h"
#include "slideres.h"
#include "slideui.h"
#include "wordmore.h"
#include "xml.h"

extern std::vector<std::wstring> g_testInputs;

static void (*Check)(bool, const std::wstring&);
static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) {
    Check(got == want, what + (got == want ? L"" : L": expected \"" + want + L"\", got \"" + got + L"\""));
}
static void Has(const std::wstring& in, const std::wstring& what, const std::wstring& name) {
    Check(in.find(what) != std::wstring::npos, name + (in.find(what) != std::wstring::npos ? L"" : L": \"" + what + L"\" is not in \"" + in.substr(0, 600) + L"\""));
}
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static std::wstring Words(const Document& d) {
    std::wstring s;
    for (auto& b : d.blocks) {
        if (!b.isTable) { if (b.p.heading) s += L"H" + std::to_wstring(b.p.heading) + L" "; if (b.p.list != LT_NONE) s += L"* "; for (auto& r : b.p.runs) s += (r.flags & RF_BOLD && !b.p.heading ? L"<b>" : L"") + r.text; s += L"\n"; continue; }
        for (auto& r : b.t.rows) { for (auto& c : r) { for (auto& p : c) for (auto& q : p.runs) s += q.text; s += L"|"; } s += L"\n"; }
    }
    return s;
}
static void TestOld(const std::wstring& dir) {
    if (!There(dir + L"\\sample.doc")) return;
    std::wstring err;
    Document d;
    bool ok = LoadDocx(dir + L"\\sample.doc", d, err);
    Check(ok && d.origin.old && d.origin.password.empty(), L"an old Word file (.doc) opens " + err);
    std::wstring w = Words(d);
    Has(w, L"H1 \x0CAE\x0CCA\x0CA6\x0CB2 \x0C85\x0CA7\x0CCD\x0CAF\x0CBE\x0CAF\n", L"its heading in Kannada");   // ಮೊದಲ ಅಧ್ಯಾಯ
    Has(w, L"This is <b>bold and italic text.", L"its bold letters");
    Has(w, L"* First point\n* Second point\n", L"its list");
    Has(w, L"Name|Place|Marks|\n\x0CB0\x0CBE\x0CAE|Ankola|45|\nSita|Sirsi|50|\n", L"its table");
    Has(w, L"H1 Second chapter\nThe end.\n", L"its last page");
    std::wstring to = dir + L"\\from_old.docx";
    d.origin.password = "\xE0\xB2\x97\xE0\xB3\x81\xE0\xB2\x9F\xE0\xB3\x8D\xE0\xB2\x9F\xE0\xB3\x81 9";                // ಗುಟ್ಟು 9
    Check(ok && SaveDocx(d, to, err), L"it is saved as a new file with a password " + err);
    std::string head;
    ReadWhole(to, head);
    Check(head.compare(0, 4, "\xD0\xCF\x11\xE0") == 0, L"the saved file is locked");
    Document e;
    g_testInputs = {L"wrong", L"\x0C97\x0CC1\x0C9F\x0CCD\x0C9F\x0CC1 9"};
    ok = LoadDocx(to, e, err);
    Check(ok && !e.origin.old && !e.origin.password.empty() && Words(e) == w, L"it opens with its password, after a wrong one " + err);
    g_testInputs.clear();

    if (LoadDocx(dir + L"\\sample.doc", d, err)) Check(SaveDocx(d, dir + L"\\old_plain.docx", err), L"an old Word file is saved without a password too " + err);
    xl::Workbook b;
    ok = b.Load(dir + L"\\sample.xls", err);
    Check(ok && b.origin.old && b.sheets.size() == 2, L"an old Excel file (.xls) opens " + err);
    if (ok) {
        Is(b.sheets[0].name + L" " + b.sheets[1].name, L"Marks Second", L"its sheets");
        Is(b.Shown(0, 1, 0) + L" " + b.Shown(0, 1, 1) + L" " + b.Shown(0, 1, 3), L"\x0CB0\x0CBE\x0CAE 45.00 95.5", L"its values and formats");
        Is(b.EditText(0, 1, 3) + L" " + b.EditText(0, 3, 3), L"=SUM(B2:C2) =INDEX(A2:A3,MATCH(MAX(D2:D3),D2:D3,0))", L"its formulas");
        Is(b.EditText(1, 0, 0) + L" " + b.Shown(1, 0, 0), L"=Marks!D3*2 260", L"a formula to another sheet");
        Is(b.Shown(0, 5, 0), L"26-12-2026", L"its date");
        Check(b.MergeAt(0, 6, 1) != nullptr, L"its joined cells");
        Has(b.CommentAt(0, 1, 1), L"Checked", L"its comment");
        to = dir + L"\\from_old.xlsx";
        b.origin.password = "abc";
        Check(b.Save(to, err), L"it is saved as a new workbook with a password " + err);
        xl::Workbook c;
        g_testInputs = {L"abc"};
        Check(c.Load(to, err) && c.Shown(0, 1, 3) == L"95.5", L"which opens again " + err);
        g_testInputs.clear();
        b.origin.password.clear();
        Check(b.Save(dir + L"\\old_plain.xlsx", err), L"and without one " + err);
    }
    pp::Deck k;
    ok = k.Load(dir + L"\\sample.ppt", err);
    Check(ok && k.origin.old && k.Count() == 3, L"an old PowerPoint file (.ppt) opens " + err);
    if (ok) {
        Is(k.Title(0) + L", " + k.Title(1), L"\x0CA8\x0CAE\x0CCD\x0CAE \x0CB6\x0CBE\x0CB2\x0CC6, Results", L"the titles of its slides");     // ನಮ್ಮ ಶಾಲೆ
        to = dir + L"\\from_old.pptx";
        Check(k.Save(to, err), L"it is saved as a new presentation " + err);
        pp::Deck c;
        Check(c.Load(to, err) && c.Count() == 3 && !c.origin.old, L"which opens again " + err);
    }
    // files that only call themselves so
    std::string page = "<html><body><table><tr><th>Name<th>Marks</tr><tr><td>Sita</td><td>50</td></tr></table></body></html>", tabs = "Name\tMarks\r\nSita\t50\r\n";
    WriteWhole(dir + L"\\web.xls", {&page});
    WriteWhole(dir + L"\\tabs.xls", {&tabs});
    for (auto n : {L"\\web.xls", L"\\tabs.xls"}) {
        xl::Workbook c;
        Check(c.Load(dir + n, err) && c.origin.old && c.Shown(0, 1, 0) == L"Sita" && c.Shown(0, 1, 1) == L"50", std::wstring(L"a table that calls itself .xls opens: ") + n + err);
    }
    // broken files end with words, not with a hang
    std::string bad;
    ReadWhole(dir + L"\\sample.doc", bad);
    for (size_t i = 600; i < bad.size(); i += 7) bad[i] = (char)(bad[i] ^ 0x55);
    WriteWhole(dir + L"\\bad.doc", {&bad});
    Document f;
    err.clear();
    ok = LoadDocx(dir + L"\\bad.doc", f, err);
    Check(ok || !err.empty(), L"a broken old file is refused with words");
}

static std::wstring WordHeard(int id) { g_lastSpoken.clear(); HandleCommand(id); return g_lastSpoken; }
static std::wstring SheetHeard(int id) { g_lastSpoken.clear(); SheetCommand(id); return g_lastSpoken; }
static std::wstring SlideHeard(int id) { g_lastSpoken.clear(); SlideCommand(id); return g_lastSpoken; }
static std::wstring Best(HWND w, const std::wstring& typed) {
    auto v = CommandsOf(w);
    auto k = QuickMatch(v, typed);
    return k.empty() ? L"" : v[k[0]].text;
}
static void Go(const std::wstring& cell) { g_testInputs = {cell}; SheetCommand(IDX_GOTO); g_testInputs.clear(); }
static void Type(const std::vector<std::vector<std::wstring>>& rows) {
    std::wstring note;
    g_wb.Begin(L"test");
    for (size_t r = 0; r < rows.size(); ++r) for (size_t c = 0; c < rows[r].size(); ++c) if (!rows[r][c].empty()) g_wb.Enter(0, (int)r, (int)c, rows[r][c], note);
    g_wb.End();
}

static void TestTools(const std::wstring& dir) {
    // finding a command
    Is(Best(g_main, L"bold"), L"Bold, Ctrl+B, Format menu", L"a command is found by its name");
    Has(Best(g_main, L"\x0CAE\x0CC1\x0CA6\x0CCD\x0CB0"), L"Print", L"a command is found in Kannada");      // ಮುದ್ರ
    Has(Best(g_main, L"tab ins"), L"Insert menu", L"several beginnings of words, in any order");
    Check(QuickMatch(CommandsOf(g_main), L"qqzz").empty(), L"nothing fits a word without sense");
    ResetDocument();
    SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)L"Helo world. Teh cat sat, helo COVID 19 a@b.com teh");
    CommitPage();
    SetCaret(0);
    // spelling
    g_spellTest = [](const std::wstring& w, std::vector<std::wstring>& v) {
        if (w == L"Helo") v = {L"Hello", L"Help"}; else if (w == L"Teh" || w == L"teh") v = {w == L"Teh" ? L"The" : L"the"}; else return w == L"helo" || w == L"COVID" || w == L"com" || w == L"Wrng";
        return true;
    };
    g_testInputs = {L"change", L"all", L"skip", L"change"};
    std::wstring say = WordHeard(IDG_SPELLING);
    CommitPage();
    Is(Words(g_doc), L"Hello world. The cat sat, helo COVID 19 a@b.com the\n", L"spelling: change, change all, leave");
    Has(say, L"3 words changed", L"what spelling says at the end");
    SetCaret(20);
    g_testInputs = {L"skip"};
    Has(WordHeard(IDG_SPELLING), L"The spelling is checked.", L"spelling from the middle goes round to the beginning");
    Check(g_testInputs.empty(), L"and finds the word that is left");
    // the whole text, and going to a place in it
    ResetDocument();
    for (int i = 0; i < 40; ++i) { Block b; Run r; r.text = L"Paragraph number " + std::to_wstring(i + 1) + L" of the text"; b.p.runs = {r}; if (i == 0) g_doc.blocks.clear(); g_doc.blocks.push_back(b); }
    ShowPage(0, 0, 0);
    g_testInputs = {L"number 33 "};
    Has(WordHeard(IDG_READTEXT), L"number 33 of", L"Enter in the whole text goes to the paragraph");
    g_testInputs.clear();
    {
        std::wstring big;
        std::vector<ReadPlace> at;
        for (int i = 0; i < 30000; ++i) { at.push_back({big.size(), i, 0}); big += L"Line " + std::to_wstring(i) + L" of a very long text.\r\n"; }
        g_testInputs = {L"Line 15100 "};
        Is(std::to_wstring(ReadWholeText(g_main, L"Test", big, at, at[15000].at)), L"15100", L"a place in a very long text");
        g_testInputs = {L"The text goes on"};
        int k = ReadWholeText(g_main, L"Test", big, at, at[15000].at);
        Check(k > 20000 && k < 29000, L"where a very long text goes on: " + std::to_wstring(k));
    }
    // password by the menu
    g_testInputs = {L"one", L"two"};
    WordHeard(IDG_PASSWORD);
    Check(g_doc.origin.password.empty(), L"two different passwords change nothing");
    g_testInputs = {L"one", L"one"};
    Has(WordHeard(IDG_PASSWORD), L"password is set", L"a password by the menu");
    std::wstring to = dir + L"\\locked_menu.docx", err;
    Check(g_doc.modified && SaveTo(to), L"it is saved with the password");
    Document e;
    g_testInputs = {L"one"};
    Check(LoadDocx(to, e, err) && Words(e) == Words(g_doc), L"and opens with it " + err);
    g_testInputs = {L""};
    Has(WordHeard(IDG_PASSWORD), L"No password", L"and is taken away again");
    g_testInputs.clear();
    ResetDocument();

    // ---- the sheet
    SheetCommand(IDX_CLOSE);
    g_wb.modified = false;
    CloseWorkbookWindow();
    NewWorkbook();
    Type({{L"School list"}, {}, {L"Name", L"Class", L"Marks"}, {L"Ravi", L"5", L"40"}, {L"Sita", L"6", L"50"}, {L"Ravi", L"5", L"40"}, {L"Gopal", L"5", L"30.5"}});
    Go(L"A3");
    Is(SheetHeard(IDX_HEADS).substr(0, 17), L"Headings are read", L"headings are turned on");
    Go(L"C4");
    Is(g_lastSpoken, L"Marks, Ravi: 40  C4", L"the headings of a cell elsewhere");
    Go(L"C5");
    Is(g_lastSpoken, L"Sita: 50  C5", L"only the row is another one");
    Go(L"B5");
    Is(g_lastSpoken, L"Class: 6  B5", L"only the column is another one");
    SheetCommand(IDX_HEADS);
    g_testInputs = {L"Row 6"};
    std::wstring all = SheetHeard(IDG_READTEXT);
    Is(std::to_wstring(SheetNow()) + L" " + std::to_wstring(SheetSelection().r1), L"0 5", L"from the whole sheet to a row");
    g_testInputs.clear();
    g_testInputs = {L"44", L"<next>", L"Uma", L"<next>", L"7", L"<next>", L"<up>", L"<end>"};
    Go(L"C7");
    g_testInputs = {L"44", L"<next>", L"Uma", L"<next>", L"7", L"<next>", L"35", L"<end>"};
    SheetCommand(IDX_ROWFORM);
    g_testInputs.clear();
    Is(g_wb.Shown(0, 6, 2) + L" " + g_wb.Shown(0, 7, 0) + L" " + g_wb.Shown(0, 7, 1) + L" " + g_wb.Shown(0, 7, 2), L"44 Uma 7 35", L"a row as a form: a value is changed and a new row is filled");
    Go(L"C8");
    g_testInputs = {L"=5+*", L"<end>"};
    SheetCommand(IDX_ROWFORM);
    g_testInputs.clear();
    Is(g_wb.EditText(0, 7, 2), L"35", L"Escape leaves the form after a mistake, with the old value");
    Go(L"B4");
    g_testInputs = {L"Class"};
    Has(SheetHeard(IDX_GROUPS), L"3 groups", L"totals for each group");
    g_testInputs.clear();
    Is(g_wb.sheets[SheetNow()].name, L"Totals by Class", L"they have a sheet");
    { std::wstring t; for (int r = 0; r < 5; ++r) for (int c = 0; c < 3; ++c) t += g_wb.Shown(1, r, c) + L" "; Is(t, L"Class Rows Marks 5 3 124 6 1 50 7 1 35 Total 5 209 ", L"the totals"); }
    Is(g_wb.EditText(1, 1, 2), L"=SUMIF('Sheet1'!$B$4:$B$8,$A2,'Sheet1'!$C$4:$C$8)" == g_wb.EditText(1, 1, 2) ? g_wb.EditText(1, 1, 2) : L"=SUMIF(Sheet1!$B$4:$B$8,$A2,Sheet1!$C$4:$C$8)", L"which are formulas");
    SheetCommand(IDX_PREVSHEET);
    Type({{}, {}, {}, {}, {}, {}, {L"", L"", L"40"}});                 // Gopal gets 40; the two Ravis are the same
    Go(L"A4");
    g_testInputs = {L"All", L"yes"};
    Has(SheetHeard(IDX_REPEATED), L"1 row removed", L"repeated rows");
    g_testInputs.clear();
    Is(g_wb.Shown(0, 5, 0) + L" " + g_wb.Shown(0, 6, 0) + L"|" + g_wb.Shown(0, 7, 0), L"Gopal Uma|", L"the rows under it move up");
    SheetCommand(IDX_UNDO);
    Is(g_wb.Shown(0, 5, 0) + L" " + g_wb.Shown(0, 7, 0), L"Ravi Uma", L"and come back");
    Type({{L"", L"", L"", L"", L"Joshi, Anant, 012", L"next"}, {L"", L"", L"", L"", L"\"Rao, S\",Uma"}});
    Go(L"E1");
    SheetCommand(IDX_SELCOL);
    g_testInputs = {L"Comma"};
    Has(SheetHeard(IDX_SPLITCOL), L"Split into 3 columns. 2 new columns", L"one column into several");
    g_testInputs.clear();
    Is(g_wb.Shown(0, 0, 4) + L"|" + g_wb.Shown(0, 0, 5) + L"|" + g_wb.Shown(0, 0, 6) + L"|" + g_wb.Shown(0, 0, 7) + L"|" + g_wb.Shown(0, 1, 4) + L"|" + g_wb.Shown(0, 1, 5), L"Joshi|Anant|012|next|Rao, S|Uma", L"the parts");
    Type({{L"", L"", L"", L"", L"", L"", L"", L"", L"=1/0"}, {L"", L"", L"", L"", L"", L"", L"", L"", L"'55"}, {L"", L"", L"", L"", L"", L"", L"", L"", L"5"}, {L"", L"", L"", L"", L"", L"", L"", L"", L"6"}});
    g_testInputs = {L"I2"};
    Has(SheetHeard(IDX_PROBLEMS), L"I2", L"a number that is a text is found, and Enter goes there");
    g_testInputs.clear();
    Type({{L"Wrng list"}});
    Go(L"A1");
    g_testInputs = {L"skip"};
    Has(SheetHeard(IDG_SPELLING), L"spelling is checked", L"spelling in a sheet");
    g_testInputs.clear();
    g_wb.modified = false;
    CloseWorkbookWindow();

    // ---- slides
    if (OpenDeck(dir + L"\\from_old.pptx", true)) {
        g_testInputs = {L"Slide 2"};
        SlideHeard(IDG_READTEXT);
        Check(SlideNow() == 1, L"from all text to a slide");
        g_spellTest = [](const std::wstring& w, std::vector<std::wstring>& v) { v = {L"Marks"}; return w == L"Results"; };
        g_testInputs = {L"change"};
        Has(SlideHeard(IDG_SPELLING), L"1 word changed", L"spelling on slides");
        Is(g_deck.Title(1), L"Marks", L"the word is changed on the slide");
        g_testInputs.clear();
        CloseDeckWindow();
    }
    g_spellTest = nullptr;
}

// ---- a document's own XML: tracked changes, headers, letters
static bool WithBody(const std::string& body, const std::wstring& path) {
    ResetDocument();
    std::string data;
    std::wstring err;
    wm::Parts p;
    if (!SaveDocxData(g_doc, data, err) || !p.Open(data)) return false;
    std::string x;
    p.Read(p.doc, x);
    size_t a = x.find("<w:body>") + 8, b = x.find("</w:body>"), s = x.rfind("<w:sectPr", b);
    x.replace(a, s - a, body);
    p.now[p.doc] = x;
    data = p.Bytes();
    WriteWhole(path, {&data});
    return OpenPath(path, true);
}
static std::string Part(const std::string& name) {
    std::string data, x;
    std::wstring err;
    wm::Parts p;
    if (SaveDocxData(g_doc, data, err) && p.Open(data)) p.Read(name, x);
    return x;
}
static size_t Times(const std::string& x, const std::string& what) { size_t n = 0; for (size_t a = 0; (a = x.find(what, a)) != std::string::npos; ++a) ++n; return n; }

static void TestWords(const std::wstring& dir) {
    const std::string by = " w:author=\"Sita\" w:date=\"2026-12-20T10:00:00Z\"";
    std::string body =
        "<w:p><w:r><w:t xml:space=\"preserve\">One </w:t></w:r><w:ins w:id=\"1\"" + by + "><w:r><w:t xml:space=\"preserve\">new </w:t></w:r></w:ins><w:del w:id=\"2\"" + by + "><w:r><w:delText xml:space=\"preserve\">old </w:delText></w:r></w:del><w:r><w:t>word</w:t></w:r></w:p>"
        "<w:p><w:pPr><w:rPr><w:del w:id=\"3\"" + by + "/></w:rPr></w:pPr><w:r><w:t xml:space=\"preserve\">Two </w:t></w:r></w:p><w:p><w:r><w:rPr><w:b/><w:rPrChange w:id=\"4\"" + by + "><w:rPr/></w:rPrChange></w:rPr><w:t>three</w:t></w:r></w:p>"
        "<w:p><w:pPr><w:rPr><w:ins w:id=\"5\"" + by + "/></w:rPr></w:pPr><w:ins w:id=\"6\"" + by + "><w:r><w:t>A whole line</w:t></w:r></w:ins></w:p><w:p><w:r><w:sym w:font=\"Wingdings\" w:char=\"F0FC\"/><w:t> end</w:t></w:r></w:p>";
    std::wstring file = dir + L"\\tracked.docx";
    Check(WithBody(body, file), L"a document with tracked changes opens");
    Is(Words(g_doc), L"One new word\nTwo \n<b>three\nA whole line\n\x2713 end\n", L"it is shown with the new text");
    auto v = wm::TrackedIn(g_doc);
    Check(v.size() == 6, L"6 tracked changes: " + std::to_wstring(v.size()));
    if (v.size() == 6) Is(v[0].Words() + L"|" + v[1].Words() + L"|" + v[3].Words(), L"Added: new , by Sita, 2026-12-20|Removed: old , by Sita, 2026-12-20|Other format: three, by Sita, 2026-12-20", L"in words");
    g_testInputs = {L"Reject all"};
    Has(WordHeard(IDM_TOOLS_CHANGES), L"Rejected 6 changes", L"reject all");
    Is(Words(g_doc), L"One old word\nTwo \nthree\n\x2713 end\n", L"the old text is back");
    HandleCommand(IDM_EDIT_UNDO);
    Check(wm::TrackedIn(g_doc).size() == 6 && Words(g_doc).compare(0, 12, L"One new word") == 0, L"and undo brings the changes back");
    g_testInputs = {L"Removed: old", L"Reject"};
    WordHeard(IDM_TOOLS_CHANGES);
    Is(Words(g_doc).substr(0, 17) + std::to_wstring(wm::TrackedIn(g_doc).size()), L"One new old word\n5", L"one change alone");
    g_testInputs = {L"Accept all"};
    WordHeard(IDM_TOOLS_CHANGES);
    Is(Words(g_doc), L"One new old word\nTwo <b>three\nA whole line\n\x2713 end\n", L"accept all, with a paragraph that ends no more");
    { std::string x = Part("word/document.xml"); Check(x.find("w:ins") == std::string::npos && x.find("w:del") == std::string::npos && x.find("Change") == std::string::npos && !wm::HasTracked(g_doc), L"no mark stays in the file"); }
    g_testInputs.clear();

    // headers and footers
    g_testInputs = {L"Header", L"My Book\t{page}"};
    Has(WordHeard(IDM_INS_EDGES), L"header is changed", L"a new header");
    g_testInputs = {L"Footer", L"Page {page} of {pages}\r\nSringeri"};
    Has(WordHeard(IDM_INS_EDGES), L"footer is changed", L"a new footer");
    std::wstring to = dir + L"\\edges.docx", err;
    Check(SaveTo(to), L"saved");
    Document e;
    Check(LoadDocx(to, e, err), L"opens " + err);
    { std::string data; SaveDocxData(e, data, err); wm::Parts p; p.Open(data); auto w = wm::Edges(p); Is(w.size() == 2 ? w[0].text + L"|" + w[1].text : std::to_wstring(w.size()), L"My Book\t{page}|Page {page} of {pages}\nSringeri", L"the header and the footer are in the file"); }
    g_testInputs = {L"Footer", L"Page {page}"};
    WordHeard(IDM_INS_EDGES);
    g_testInputs = {L"Page {page}"};
    { std::string data; SaveDocxData(g_doc, data, err); wm::Parts p; p.Open(data); auto w = wm::Edges(p); Is(w.size() == 2 ? w[1].text : L"", L"Page {page}", L"a footer with a line less"); }
    g_testInputs.clear();

    // letters
    std::string csv = "\xEF\xBB\xBFName,Town,Amount\r\n\xE0\xB2\xB0\xE0\xB2\xBE\xE0\xB2\xAE,Sirsi,100\r\nSita & Co,\"Old Street\nAnkola\",250\r\n,,\r\nUma,Kumta,7\r\n";
    WriteWhole(dir + L"\\people.csv", {&csv});
    body = "<w:p><w:r><w:t>Dear \xC2\xAB</w:t></w:r><w:r><w:rPr><w:b/></w:rPr><w:t>Name\xC2\xBB,</w:t></w:r></w:p><w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"4000\"/></w:tblGrid><w:tr><w:tc><w:tcPr/><w:p><w:r><w:t>\xC2\xABTown\xC2\xBB: </w:t></w:r>"
           "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText> MERGEFIELD Amount </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r><w:r><w:t>\xC2\xAB" "Amount\xC2\xBB</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/></w:r></w:p></w:tc></w:tr></w:tbl><w:p><w:r><w:t>Thank you</w:t></w:r></w:p>";
    Check(WithBody(body, dir + L"\\letter.docx"), L"a letter opens");
    g_testInputs = {dir + L"\\people.csv", L"Make"};
    Has(WordHeard(IDM_TOOLS_LETTERS), L"3 letters are ready", L"letters from a list");
    g_testInputs.clear();
    Is(Words(g_doc), L"Dear \x0CB0\x0CBE\x0CAE<b>,\nSirsi: 100|\nThank you\nDear Sita & Co<b>,\nOld Street\vAnkola: 250|\nThank you\nDear Uma<b>,\nKumta: 7|\nThank you\n", L"each with its own texts");
    Check(g_doc.path.empty() && g_doc.modified && g_doc.PageCount() == 3, L"a new document, a page for each letter: " + std::to_wstring(g_doc.PageCount()));
    { std::string x = Part("word/document.xml"); Check(Times(x, "<w:sectPr") == 3 && Times(x, "MERGEFIELD") == 0, L"with a section each"); }
    SaveTo(dir + L"\\letters.docx");
    // checking a document
    body = "<w:p><w:pPr><w:pStyle w:val=\"Heading1\"/></w:pPr><w:r><w:t>Top</w:t></w:r></w:p><w:p><w:pPr><w:pStyle w:val=\"Heading3\"/></w:pPr><w:r><w:t>Too deep</w:t></w:r></w:p>";
    if (WithBody(body, dir + L"\\check.docx")) {
        auto f = wm::CheckWords(g_doc);
        Is(f.empty() ? L"" : f[0].text, L"Heading level 3 comes after level 1: Too deep", L"a heading level left out");
    }
    ResetDocument();
}

void TestQuick(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestOld(dir);
    TestTools(dir);
    TestWords(dir);
}
