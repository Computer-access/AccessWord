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
    SetWindowTextW(g_edit, L"");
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
    // the whole text, and going to a place in it
    ResetDocument();
    for (int i = 0; i < 40; ++i) { Block b; Run r; r.text = L"Paragraph number " + std::to_wstring(i + 1) + L" of the text"; b.p.runs = {r}; if (i == 0) g_doc.blocks.clear(); g_doc.blocks.push_back(b); }
    ShowPage(0, 0, 0);
    g_testInputs = {L"number 33 "};
    Has(WordHeard(IDG_READTEXT), L"number 33 of", L"Enter in the whole text goes to the paragraph");
    g_testInputs.clear();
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
    Has(SheetHeard(IDG_SPELLING), L"checked up to the end", L"spelling in a sheet");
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

void TestQuick(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestOld(dir);
    TestTools(dir);
}
