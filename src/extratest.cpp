// Self-test of what does not lean on Windows (the alphabet, the own page editor), of comments, pictures, charts,
// .csv files and printing.
#include <windows.h>

#include <cmath>
#include <functional>

#include "app.h"
#include "chart.h"
#include "check.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "print.h"
#include "resource.h"
#include "scripts.h"
#include "sheetres.h"
#include "sheetui.h"
#include "slideres.h"
#include "slideui.h"
#include "slidedraw.h"

void TestQuick(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // quicktest.cpp
void TestMenus(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // menutest.cpp
void TestFlow(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // flowtest.cpp
void TestEdges(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // edgetest.cpp
void TestWork(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // worktest.cpp
static void (*Check)(bool, const std::wstring&);
static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) {
    Check(got == want, what + (got == want ? L"" : L": expected \"" + want + L"\", got \"" + got + L"\""));
}
static void Has(const std::wstring& in, const std::wstring& what, const std::wstring& name) {
    Check(in.find(what) != std::wstring::npos, name + (in.find(what) != std::wstring::npos ? L"" : L": \"" + what + L"\" is not in \"" + in.substr(0, 600) + L"\""));
}

static void TestScripts() {
    static const wchar_t* sorted[] = {L"apple", L"Banana", L"\x00E9" L"clair", L"file 2", L"file 10", L"zebra",
                                      L"\x0905\x092E\x0930", L"\x0915\x092E\x0932", L"\x0915\x093E\x092E", L"\x0915\x094D\x0937\x092E\x093E", L"\x0916\x0917",       // अमर कमल काम क्षमा खग
                                      L"\x0C85\x0CAE\x0CB0", L"\x0C86\x0CA8\x0CC6", L"\x0C95\x0CAE\x0CB2", L"\x0C95\x0CBE\x0C97\x0CC6", L"\x0C96\x0C97", L"\x0CB9\x0CC2"};  // ಅಮರ ಆನೆ ಕಮಲ ಕಾಗೆ ಖಗ ಹೂ
    size_t n = sizeof(sorted) / sizeof(*sorted);
    bool ok = true;
    std::wstring bad;
    for (size_t i = 0; i < n; ++i) for (size_t j = 0; j < n; ++j) {
        int c = CompareAlphabet(sorted[i], sorted[j]);
        if ((c < 0) != (i < j) || (c == 0) != (i == j)) { ok = false; bad = std::wstring(sorted[i]) + L" / " + sorted[j]; }
    }
    Check(ok, L"own alphabet order of Latin, Hindi and Kannada words " + bad);
    auto stops = LetterStops(L"\x0C95\x0CCD\x0CB7\x0CC6 a", 0, 6);  // ಕ್ಷೆ a: one letter, a space, one letter
    Check(stops.size() >= 6 && stops[0] && !stops[1] && !stops[2] && !stops[3] && stops[4] && stops[5], L"\x0C95\x0CCD\x0CB7\x0CC6 is one letter");
    HWND a = CreateOwnEditor(g_main, 0, true, g_inst), b = CreateOwnEditor(g_main, 0, false, g_inst);
    std::wstring why;
    bool works = a && b && EditorWorks(a, b, why);
    Check(works, L"Doc's own page editor passes the trial " + why);
    if (a) DestroyWindow(a);
    if (b) DestroyWindow(b);
}

static void TestFiles(const std::wstring& dir) {
    std::string big(300000, 'x'), back;
    std::wstring p = dir + L"\\files.bin";
    Check(WriteWhole(p, {&big}) && ReadWhole(p, back) && back == big, L"a file is written and read on the other thread");
    HANDLE hold = CreateFileW((dir + L"\\held.txt").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    ULONGLONG t = GetTickCount64();
    bool took = TakePlace(p, dir + L"\\held.txt");
    CloseHandle(hold);
    Check(!took && GetTickCount64() - t < 5000, L"a file that another program holds is given up after a moment");
    Check(TakePlace(p, dir + L"\\held.txt"), L"and is replaced when it is free");
    Check(!ReadWhole(dir + L"\\there is none.txt", back), L"a file that is not there is not read");
    DeleteFileW((dir + L"\\held.txt").c_str());
}

static std::wstring Enter(int r, int c, const std::wstring& f) {
    std::wstring note;
    g_wb.Begin(L"");
    std::wstring no = g_wb.Enter(0, r, c, f, note);
    g_wb.End();
    return no.empty() ? g_wb.Shown(0, r, c) : no;
}
static void TestBook(const std::wstring& dir) {
    g_wb.New();
    static const wchar_t* t[4][3] = {{L"Month", L"Income", L"Cost"}, {L"January", L"100", L"40"}, {L"February", L"150", L"60"}, {L"March", L"90", L"45"}};
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 3; ++c) Enter(r, c, t[r][c]);
    Is(Enter(0, 6, L"=OFFSET(A1,2,1)"), L"150", L"OFFSET");
    Is(Enter(1, 6, L"=SUM(OFFSET(B1,1,0,3,1))"), L"340", L"OFFSET of several cells");
    Is(Enter(2, 6, L"=INDIRECT(\"B\"&2)"), L"100", L"INDIRECT");
    Is(Enter(3, 6, L"=SUM(INDIRECT(\"Sheet1!C2:C4\"))"), L"145", L"INDIRECT with a sheet");
    Is(Enter(4, 6, L"=INDIRECT(\"R2C3\",FALSE)"), L"40", L"INDIRECT with R2C3");
    Is(Enter(5, 6, L"=SUM(B2:INDEX(B1:B4,3))"), L"250", L"a range that ends at INDEX");
    Is(Enter(6, 6, L"=INDIRECT(\"nonsense here\")"), L"#REF!", L"INDIRECT of no address");
    Is(Enter(4, 1, L"=SUM(B2:OFFSET(B5,-1,0))"), L"340", L"a total up to the row above");
    // a cell that INDIRECT reads through another formula, calculated later
    Enter(8, 6, L"=INDIRECT(\"G10\")*2");
    Enter(9, 6, L"=B2+1");
    Enter(1, 1, L"200");
    Is(g_wb.Shown(0, 8, 6), L"402", L"a change goes through INDIRECT");
    Enter(1, 1, L"100");
    // comments
    std::wstring no;
    auto comment = [&](int r, int c, const wchar_t* text) { g_wb.Begin(L"comment", true); no = g_wb.SetComment(0, r, c, text); if (no.empty()) g_wb.End(); else g_wb.Cancel(); return no; };
    Is(comment(1, 1, L"Check \x0CB2\x0CC6\x0C95\x0CCD\x0C95 & <this>\nsecond line"), L"", L"a comment is written");
    Is(comment(2, 1, L"Another"), L"", L"a second comment");
    Is(comment(3, 1, L"Goes away"), L"", L"a third comment");
    Is(comment(3, 1, L""), L"", L"which is deleted");
    // a chart
    xl::Area a{0, 0, 3, 2};
    g_wb.Begin(L"chart", true);
    no = g_wb.AddChart(0, a, CT_COLUMN, L"Money & more");
    g_wb.End();
    Is(no, L"", L"a chart is added");
    auto v = g_wb.Charts(0);
    Check(v.size() == 1 && v[0].data.series.size() == 2 && v[0].data.cats.size() == 3 && v[0].data.series[1].name == L"Cost" && v[0].data.series[0].vals[1] == 150, L"its series and categories");
    Enter(2, 1, L"175");
    v = g_wb.Charts(0);
    Check(v.size() == 1 && v[0].data.series[0].vals[1] == 175, L"the chart follows the cells");
    std::wstring err, p = dir + L"\\extra.xlsx";
    Check(g_wb.Save(p, err), L"the workbook is saved " + err);
    xl::Workbook w;
    Check(w.Load(p, err), L"and opened again " + err);
    Is(w.CommentAt(0, 1, 1), L"Check \x0CB2\x0CC6\x0C95\x0CCD\x0C95 & <this>\nsecond line", L"the comment is in the file");
    Is(w.CommentAt(0, 3, 1), L"", L"the deleted one is not");
    v = w.Charts(0);
    Check(v.size() == 1 && v[0].data.title == L"Money & more" && v[0].data.series[0].vals[1] == 175, L"the chart is in the file");
    w.Begin(L"", true);
    no = w.SetComment(0, 1, 1, L"New words");
    std::wstring no2 = v.empty() ? L"none" : w.DeleteChart(0, v[0].part);
    w.End();
    Check(no.empty() && no2.empty() && w.CommentAt(0, 1, 1) == L"New words" && w.Charts(0).empty(), L"a comment of a file is changed, its chart deleted " + no + no2);
    std::wstring what;
    int s;
    xl::Area at;
    w.Undo(what, s, at);
    Check(w.Charts(0).size() == 1 && w.CommentAt(0, 1, 1).find(L"Check") == 0, L"undo brings both back");
    w.Redo(what, s, at);
    Check(w.Save(dir + L"\\extra2.xlsx", err), L"saved again");
    // rows above: the chart and the comment move with their cells
    g_wb.Begin(L"rows", true);
    g_wb.InsertDelete(0, true, 0, 2);
    g_wb.End();
    v = g_wb.Charts(0);
    Check(v.size() == 1 && v[0].data.series[0].vals.size() == 3 && v[0].data.series[0].vals[1] == 175 && !g_wb.CommentAt(0, 3, 1).empty(), L"the chart and the comments move with inserted rows");

    // .csv
    std::string csv = "\xEF\xBB\xBFName,Marks,Note\r\n\"Rao, K\",45,\"said \"\"yes\"\"\"\r\n00123,3.5,=1+1\r\n25-12-2026,12%,\xE0\xB2\x95\r\n";
    WriteWhole(dir + L"\\list.csv", {&csv});
    xl::Workbook c;
    Check(c.LoadCsv(dir + L"\\list.csv", err), L"a .csv file is opened");
    Is(c.Shown(0, 1, 0) + L"|" + c.Shown(0, 1, 2) + L"|" + c.Shown(0, 2, 0) + L"|" + c.Shown(0, 2, 2) + L"|" + c.Shown(0, 3, 1) + L"|" + c.Shown(0, 3, 2), L"Rao, K|said \"yes\"|00123|=1+1|12%|\x0C95", L"its cells");
    Check(c.ValueOf(0, 1, 1).t == xl::V_NUM && !c.At(0, 2, 2)->f && c.sheets[0].name == L"list", L"numbers are numbers, a formula is only text");
    Check(c.SaveCsv(0, dir + L"\\list2.csv", err), L"and saved");
    std::string back;
    ReadWhole(dir + L"\\list2.csv", back);
    Check(back.find("\"Rao, K\",45,\"said \"\"yes\"\"\"\r\n00123,3.5,=1+1\r\n") != std::string::npos, L"with the same cells");
    std::string semi = "a;b;c\n1;2;3\n";
    WriteWhole(dir + L"\\semi.csv", {&semi});
    Check(c.LoadCsv(dir + L"\\semi.csv", err) && c.Shown(0, 1, 2) == L"3", L"a file with semicolons");

    // on paper
    int pages = 0;
    PrintJob j = SheetJob(g_wb, 0, {0, 0, 5, 2});
    auto text = PrintWords(j, pages);
    Check(pages == 1, L"the sheet is one page");
    if (pages == 1) { Has(text[0], L"February", L"with its cells"); Has(text[0], L"Page 1 of 1", L"and a page number"); }
    xl::Workbook many;
    many.New();
    many.Begin(L"");
    std::wstring note;
    many.Enter(0, 0, 0, L"Number", note);
    many.Enter(0, 0, 1, L"Word", note);
    for (int r = 1; r < 200; ++r) { many.Enter(0, r, 0, std::to_wstring(r), note); many.Enter(0, r, 1, L"row" + std::to_wstring(r) + L"x", note); }
    many.End();
    j = SheetJob(many, 0, {0, 0, 199, 1});
    text = PrintWords(j, pages);
    int with = 0;
    for (auto& x : text) with += x.find(L"Word") != std::wstring::npos;
    Check(pages > 2 && with == pages && text.back().find(L"row199x") != std::wstring::npos, L"200 rows on " + std::to_wstring(pages) + L" pages, each with the headings");
}

static void TestWord(const std::wstring& dir) {
    ResetDocument();
    SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)L"Some words to comment on.");
    SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    SetCaret(7);
    g_testInputs = {L"Is this right?"};
    HandleCommand(IDM_INS_COMMENT);
    Is(g_lastSpoken, L"Comment inserted.", L"Shift+F2 in a document");
    std::wstring t = RawText(g_edit);
    Check(t.compare(0, 11, L"Some words[") == 0, L"the comment stands after the word at the cursor: " + t.substr(0, 60));
    SetCaret(0);
    HandleCommand(IDM_NAV_NEXTCOMMENT);
    Has(g_lastSpoken, L"Is this right?", L"Alt+Shift+M reads it");
    g_testInputs = {L"Changed now\nin two lines"};
    HandleCommand(IDM_INS_COMMENT);
    Is(g_lastSpoken, L"Comment changed.", L"Shift+F2 on a comment changes it");
    // a small picture
    unsigned char bmp[58] = {'B', 'M', 58, 0, 0, 0, 0, 0, 0, 0, 54, 0, 0, 0, 40, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 24, 0};
    bmp[56] = 0xFF;
    std::string pic((char*)bmp, sizeof(bmp)), saved;
    WriteWhole(dir + L"\\dot.bmp", {&pic});
    SetCaret((LONG)RawText(g_edit).size());
    g_testInputs = {dir + L"\\dot.bmp", L"A red dot"};
    HandleCommand(IDM_INS_PICTURE);
    Is(g_lastSpoken, L"Picture inserted: A red dot", L"a picture is put in a document");
    std::wstring p = dir + L"\\extra.docx", err;
    Check(SaveTo(p), L"the document is saved");
    Document d;
    d.displayFont = g_doc.displayFont;
    Check(LoadDocx(p, d, err), L"and opened again " + err);
    std::wstring comment, alt;
    std::string raw;
    for (auto& o : d.objs) { if (o.kind == OK_COMMENT) comment = o.alt + L": " + o.text; if (o.kind == OK_PICTURE) { alt = o.alt; raw = o.raw; } }
    Is(comment, L"Tester: Changed now\r\nin two lines", L"the comment is in the file");
    Is(alt, L"A red dot", L"the picture and its description too");
    size_t e = raw.find("r:embed=\"");
    std::string rid = e == std::string::npos ? "" : raw.substr(e + 9, raw.find('"', e + 9) - e - 9);
    Check(d.pkg && d.relTargets.count(rid) && d.pkg->Read(d.relTargets[rid], saved) && saved == pic, L"with the bytes of the picture");
    // the comment is changed in the opened file, then deleted
    for (auto& o : d.objs) if (o.kind == OK_COMMENT) { o.text = L"Again"; o.dirty = true; }
    Check(SaveDocx(d, dir + L"\\extra2.docx", err), L"a changed comment is saved");
    Document f;
    LoadDocx(dir + L"\\extra2.docx", f, err);
    comment.clear();
    for (auto& o : f.objs) if (o.kind == OK_COMMENT) comment += o.text;
    Is(comment, L"Again", L"once");
    for (auto& b : f.blocks) { auto& r = b.p.runs; for (size_t i = r.size(); i-- > 0;) if (r[i].kind == RK_OBJECT && f.objs[r[i].ref].kind == OK_COMMENT) { r.erase(r.begin() + i); b.dirty = true; } }
    SaveDocx(f, dir + L"\\extra3.docx", err);
    std::string x;
    Check(f.pkg->Read(f.commentsPart, x) && x.find("<w:comment ") == std::string::npos, L"a deleted comment leaves the file");
    // on paper
    int pages = 0;
    PrintJob j = WordJob(g_doc, g_opt);
    auto text = PrintWords(j, pages);
    Check(pages == 1 && text[0].find(L"Some words to comment on.") != std::wstring::npos, L"the document on paper, without the comment");
    if (OpenPath(dir + L"\\word_sample.docx", true)) {
        j = WordJob(g_doc, g_opt);
        text = PrintWords(j, pages);
        std::wstring all;
        for (auto& s : text) all += s + L"\f";
        Check(pages >= 3, L"the sample is " + std::to_wstring(pages) + L" pages");
        Has(all, L"Word sample", L"with its heading");
        Has(all, L"January", L"its table");
        size_t notes = 0;
        for (auto& n : g_doc.notes) if (!n.endnote && !n.paras.empty() && !n.paras[0].runs.empty()) { std::wstring w = n.Text(); size_t s = w.find_first_not_of(L' '); w = s == std::wstring::npos ? L"" : w.substr(s, w.find(L' ', s) - s); if (!w.empty() && all.find(w) != std::wstring::npos) ++notes; }
        Check(notes > 0, L"and its notes");
    }
    ResetDocument();
    // a long paragraph of one word, a wide table and long cells do not stop the layout
    Document q;
    q.displayFont = g_doc.displayFont;
    NewDocument(q);
    q.blocks.clear();
    Block b;
    Run r;
    r.text = std::wstring(3000, L'\x0C95');
    b.p.runs.push_back(r);
    b.p.align = AL_JUSTIFY;
    q.blocks.push_back(b);
    Block tb;
    tb.isTable = true;
    tb.t.rows.assign(3, std::vector<std::vector<Para>>(12, std::vector<Para>(1)));
    r.text = std::wstring();
    for (int i = 0; i < 900; ++i) r.text += L"cell ";
    tb.t.rows[1][3][0].runs.push_back(r);
    q.blocks.push_back(tb);
    Paginate(q, false);
    j = WordJob(q, g_opt);
    text = PrintWords(j, pages);
    size_t count = 0;
    for (auto& s : text) for (size_t i = 0; (i = s.find(L"cell", i)) != std::wstring::npos; ++i) ++count;
    Check(pages > 2 && count == 900, L"a word of 3000 letters and a cell of 900 words: " + std::to_wstring(pages) + L" pages, " + std::to_wstring(count) + L" words");
}

namespace pp {
struct DeckTest {
    static void Timing(Deck& d, int s, const std::string& xml) {
        Node* n = d.Edit(d.slides_[s].part);
        n->Drop("p:timing");
        n->Place(xd::Fragment(xml), {"p:cSld", "p:clrMapOvr", "mc:AlternateContent", "p:transition", "p:timing", "p:extLst"});
    }
    static bool Has(const Deck& d, int s, const char* name) {
        bool any = false;
        xd::Look(*d.SlideDom(s), [&](const Node& k) { any |= k.Is(name); return true; });
        return any;
    }
};
}  // namespace pp

static void TestDeck(const std::wstring& dir) {
    NewDeck();
    std::wstring err, p = dir + L"\\extra.pptx";
    // a slide with a title, three points and a chart
    SlideCommand(IDP_NEWSLIDE);
    auto objs = g_deck.Objects(SlideNow());
    int s = SlideNow(), text = -1;
    for (size_t i = 0; i < objs.size(); ++i) if (objs[i].kind == pp::OB_TEXT && !objs[i].IsTitle() && !objs[i].IsFooter()) { text = (int)i; break; }
    Check(text >= 0, L"the slide has a place for text");
    if (text < 0) return;
    pp::TextAt a{s, 0}, b{s, text};
    g_deck.Begin(L"test", pp::Where());
    g_deck.Replace(a, 0, 0, L"Plan");
    g_deck.Replace(b, 0, 0, L"First point\nSecond point\nThird point");
    g_deck.End(pp::Where());
    GoToObject(s, text);
    g_testInputs = {L"Each point"};
    SlideCommand(IDP_APPEAR);
    Has(g_lastSpoken, L"3 presses", L"three points appear one after another");
    auto steps = g_deck.Steps(s);
    Check(steps.size() == 4 && steps[0].paras.size() == 1 && steps[0].paras.begin()->second.size() == 3 && g_deck.AppearOf(s, g_deck.Objects(s)[text]) == 2, L"each on its own press");
    SlideCommand(IDP_SHOWHERE);
    Has(g_lastSpoken, L"3 points to come", L"the slide show starts without them");
    Check(g_lastSpoken.find(L"First point") == std::wstring::npos, L"and does not read them yet");
    ShowKey(VK_SPACE);
    Is(g_lastSpoken, L"First point", L"the space bar shows the first");
    ShowKey(VK_SPACE);
    ShowKey(VK_SPACE);
    Is(g_lastSpoken, L"Third point", L"the third");
    ShowKey(VK_BACK);
    Has(g_lastSpoken, L"Second point", L"Backspace goes back one");
    ShowKey(VK_SPACE);
    ShowKey(VK_SPACE);
    Has(g_lastSpoken, L"last slide", L"after them comes the next slide");
    ShowKey(VK_ESCAPE);
    // hidden points are not drawn
    auto ink = [&](const pp::Unseen* u) {
        HDC dc0 = GetDC(nullptr), dc = CreateCompatibleDC(dc0);
        HBITMAP bm = CreateCompatibleBitmap(dc0, 480, 270), old = (HBITMAP)SelectObject(dc, bm);
        RECT r{0, 0, 480, 270};
        pp::DrawSlide(dc, r, g_deck, s, -1, u);
        int n = 0;
        COLORREF paper = GetPixel(dc, 2, 2);
        for (int y = 0; y < 270; y += 1) for (int x = 0; x < 480; x += 1) n += GetPixel(dc, x, y) != paper;
        SelectObject(dc, old);
        DeleteObject(bm);
        DeleteDC(dc);
        ReleaseDC(nullptr, dc0);
        return n;
    };
    int all = ink(nullptr), none = ink(&steps[0]);
    Check(none > 0 && all > none * 3 / 2, L"what has not appeared is not drawn: " + std::to_wstring(none) + L" of " + std::to_wstring(all) + L" dots");
    // comments
    g_testInputs = {L"Is the plan ready?\nAsk Ravi"};
    SlideCommand(IDP_COMMENT);
    Has(g_lastSpoken, L"Comment added", L"Shift+F2 on a slide");
    g_testInputs = {L"To delete"};
    SlideCommand(IDP_COMMENT);
    auto r = g_deck.Remarks(s);
    Check(r.size() == 2 && r[0].who == L"Tester" && r[0].text == L"Is the plan ready?\nAsk Ravi", L"with its writer and text");
    g_testInputs = {L"Slide " + std::to_wstring(s + 1) + L". Comment by Tester, " + DateToday() + L": To delete", L"Delete it"};
    SlideCommand(IDP_COMMENTS);
    Check(g_deck.Remarks(s).size() == 1, L"one is deleted from the list");
    // the data of a chart
    Chart c;
    c.type = CT_COLUMN;
    c.cats = {L"a", L"b"};
    c.series = {{L"One", {1, 2}}};
    ChartRefs none2;
    g_deck.Begin(L"chart", pp::Where());
    int at = g_deck.AddChart(s, ChartXmlFor(c, none2), "", L"", -1);
    g_deck.End(pp::Where());
    c.cats.push_back(L"c");
    c.series[0].vals = {5, 6, 7};
    c.series.push_back({L"Two", {8, 9, 10}});
    c.title = L"Marks";
    g_deck.Begin(L"chart", pp::Where());
    std::wstring no = g_deck.SetChart(s, at, c, ChartXmlFor(c, none2), "not really a workbook");
    g_deck.End(pp::Where());
    Chart d;
    Check(no.empty() && g_deck.ChartData(s, g_deck.Objects(s)[at], d) && d.series.size() == 2 && d.series[1].vals.size() == 3 && d.series[1].vals[2] == 10 && d.series[1].name == L"Two" && d.title == L"Marks", L"the data of a chart is changed " + no);
    Is(g_deck.Check(), L"", L"the presentation is whole");
    Check(SaveDeckTo(p), L"it is saved");
    pp::Deck e;
    Check(e.Load(p, err), L"and opened again " + err);
    Check(e.Remarks(s).size() == 1 && e.Steps(s).size() == 4, L"with its comment and its points one after another");
    // deleting a point takes its press with it
    g_deck.Begin(L"test", pp::Where());
    g_deck.Replace(b, 0, 12, L"");
    g_deck.End(pp::Where());
    Check(g_deck.Steps(s).size() == 3, L"a deleted point takes its press with it");
    // a slide with a video keeps it when its text gets an effect
    int title = g_deck.Objects(s)[0].id;
    g_deck.Begin(L"test", pp::Where());
    g_deck.SetAppear(s, text, 0);
    pp::DeckTest::Timing(g_deck, s, "<p:timing><p:tnLst><p:par><p:cTn id=\"1\" dur=\"indefinite\" restart=\"never\" nodeType=\"tmRoot\"><p:childTnLst><p:video><p:cMediaNode vol=\"80000\"><p:cTn id=\"2\" fill=\"hold\" display=\"0\">"
                        "<p:stCondLst><p:cond delay=\"indefinite\"/></p:stCondLst></p:cTn><p:tgtEl><p:spTgt spid=\"" + std::to_string(title) + "\"/></p:tgtEl></p:cMediaNode></p:video></p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>");
    std::wstring how = g_deck.SetAppear(s, text, 1);
    g_deck.End(pp::Where());
    Check(g_deck.SetAppear(s, 0, 1).find(L"video") != std::wstring::npos, L"the video itself is left alone");
    Check(how.empty() && g_deck.Steps(s).size() == 2 && pp::DeckTest::Has(g_deck, s, "p:video"), L"a video keeps its timing when the text gets an effect");
    // on paper
    for (int k : {HO_SLIDES, HO_NOTES, HO_TWO, HO_SIX, HO_OUTLINE}) {
        PrintJob j = DeckJob(g_deck, k, true, g_opt);
        int pages = 0;
        auto w = PrintWords(j, pages);
        std::wstring t;
        for (auto& x : w) t += x;
        for (auto& ch : t) if (ch == L'\x1F') ch = L' ';
        Check(pages >= 1 && t.find(L"Plan") != std::wstring::npos, L"printing kind " + std::to_wstring(k) + L": " + std::to_wstring(pages) + L" pages");
    }
    g_deck.New();
    CloseDeckWindow();
}

// Another program, as a screen reader is; its messages are answered while it runs.
static void Other(const std::function<void()>& work) {
    HANDLE t = CreateThread(nullptr, 0, [](LPVOID p) -> DWORD { (*(const std::function<void()>*)p)(); return 0; }, (LPVOID)&work, 0, nullptr);
    while (MsgWaitForMultipleObjects(1, &t, FALSE, INFINITE, QS_SENDMESSAGE) != WAIT_OBJECT_0) { MSG m; PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); }
    CloseHandle(t);
}

// NVDA selects a letter for a moment to hear how it looks. What is typed in between must not suffer.
// (NVDA does this only with the editor of Windows; the own one is a plain edit box for it.)
static void TestLooking() {
    if (IsOwnEditor(g_edit)) return;
    ResetDocument();
    auto type = [](const wchar_t* t) { for (; *t; ++t) SendMessageW(g_edit, WM_CHAR, *t, 0); };
    auto sel = [](LONG a, LONG b) { CHARRANGE c{a, b}; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&c); };
    auto now = []() { CHARRANGE c; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&c); return std::to_wstring(c.cpMin) + L" " + std::to_wstring(c.cpMax); };
    auto text = []() { int n = GetWindowTextLengthW(g_edit); std::wstring s(n + 1, L'\0'); GetWindowTextW(g_edit, &s[0], n + 1); s.resize(n); while (!s.empty() && (s.back() == L'\r' || s.back() == L'\n')) s.pop_back(); return s; };
    type(L"type");
    sel(1, 3);
    CHARFORMAT2W bold{};
    bold.cbSize = sizeof(bold);
    bold.dwMask = CFM_BOLD;
    bold.dwEffects = CFE_BOLD;
    SendMessageW(g_edit, EM_SETCHARFORMAT, SCF_SELECTION, (LPARAM)&bold);
    sel(4, 4);
    CHARFORMAT2W f{};
    f.cbSize = sizeof(f);
    Other([&] { sel(2, 3); });
    type(L"d ");
    Other([&] { SendMessageW(g_edit, EM_GETCHARFORMAT, SCF_SELECTION, (LPARAM)&f); });
    type(L"h");
    Other([&] { sel(4, 4); });
    type(L"ere");
    Is(text(), L"typed here", L"letters typed while NVDA looks at a letter stay where they belong");
    Is(now(), L"10 10", L"and the cursor stays at the end");
    Check(((f.dwEffects & CFE_BOLD) && f.yHeight > 0 && f.szFaceName[0]) != 0, L"NVDA hears that the letter is bold");
    std::wstring at;
    Other([&] { sel(3, 3); at = now(); });
    Is(at, L"3 3", L"NVDA can move the cursor");
    Other([&] { sel(5, 6); at = now(); });
    Is(at, L"5 6", L"and select one letter");
    ULONGLONG end = GetTickCount64() + 600;
    while (GetTickCount64() < end) { MSG m; while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m); Sleep(10); }
    Is(now(), L"5 6", L"which stays selected");
    ResetDocument();
}

static void TestSamples(const std::wstring& dir) {
    std::wstring err;
    xl::Workbook w;
    if (w.Load(dir + L"\\excel_sample.xlsx", err)) {
        Chart c;
        ChartRefs refs;
        std::wstring names;
        if (xl::Workbook::ChartRange(w, 0, {0, 0, 5, 5}, c, refs)) for (auto& q : c.series) names += q.name + L" ";
        Is(names, L"Qty Rate Amount ", L"a chart of a table leaves out its dates and words");
    }
    pp::Deck k;
    if (k.Load(dir + L"\\powerpoint_sample.pptx", err)) {
        PrintJob j = DeckJob(k, HO_OUTLINE, true, g_opt);
        int pages = 0;
        bool sign = false;
        for (auto& t : PrintWords(j, pages)) sign |= t.find(L'\xFFFC') != std::wstring::npos;
        Check(!sign, L"an equation is written as words in the outline");
    }
}

// Real pages through the printer driver of Windows that writes a PDF; left out where it is not installed.
static void TestPrinter(const std::wstring& dir) {
    const std::wstring printer = L"Microsoft Print to PDF";
    HANDLE h = nullptr;
    if (!OpenPrinterW((LPWSTR)printer.c_str(), &h, nullptr)) return;
    ClosePrinter(h);
    auto send = [&](const wchar_t* name, PrintJob job, int least) {
        std::wstring file = dir + L"\\print_" + name + L".pdf";
        DeleteFileW(file.c_str());
        int n = PrintTo(printer, file, job);
        DWORD size = 0;
        for (int i = 0; i < 100 && size < 1000; ++i) {  // the driver writes it a little later
            Sleep(100);
            WIN32_FILE_ATTRIBUTE_DATA a;
            if (GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &a)) size = a.nFileSizeLow;
        }
        Check(n >= least && size > 1000, std::wstring(L"printed: ") + name + L", " + std::to_wstring(n) + L" pages, " + std::to_wstring(size) + L" bytes");
    };
    std::wstring err;
    Document d;
    if (LoadDocx(dir + L"\\word_sample.docx", d, err)) send(L"document", WordJob(d, g_opt), 2);
    xl::Workbook w;
    if (w.Load(dir + L"\\excel_sample.xlsx", err)) send(L"sheet", SheetJob(w, 0, {0, 0, 40, 8}), 1);
    pp::Deck k;
    if (k.Load(dir + L"\\powerpoint_sample.pptx", err)) {
        send(L"slides", DeckJob(k, HO_SLIDES, false, g_opt), 4);
        send(L"notes", DeckJob(k, HO_NOTES, false, g_opt), 4);
        send(L"handout", DeckJob(k, HO_SIX, true, g_opt), 1);
        send(L"outline", DeckJob(k, HO_OUTLINE, true, g_opt), 1);
    }
}

void TestExtras(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestScripts();
    TestFiles(dir);
    TestBook(dir);
    TestWord(dir);
    TestLooking();
    TestDeck(dir);
    TestSamples(dir);
    TestQuick(dir, check);
    TestMenus(dir, check);
    TestFlow(dir, check);
    TestEdges(dir, check);
    TestWork(dir, check);
    TestPrinter(dir);
}
