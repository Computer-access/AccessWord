// Self-test: AccessWord.exe --selftest <log file> <work folder>
// Runs the real window and commands without showing dialogs, and writes the results to the log.

#include <windows.h>
#include <richedit.h>

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "app.h"
#include "chart.h"
#include "docx.h"
#include "render.h"
#include "resource.h"
#include "xml.h"
#include "zip.h"

static FILE* g_log;
static int g_fail, g_pass;

static void Log(const std::wstring& s) {
    std::string u = WideToUtf8(s);
    fprintf(g_log, "%s\n", u.c_str());
    fflush(g_log);
}

static void Check(bool ok, const std::wstring& what) {
    (ok ? g_pass : g_fail)++;
    Log(std::wstring(ok ? L"PASS " : L"FAIL ") + what);
}

static ULONGLONG Now() { return GetTickCount64(); }

static std::wstring EditorText() {
    std::wstring t = RawText(g_edit);
    return t;
}

static void Type(const std::wstring& s) {
    SendMessageW(g_edit, EM_REPLACESEL, TRUE, (LPARAM)s.c_str());
}

static void CaretToEnd() { SetCaret(-1); }

static int CountNotes(const Document& d, bool endnote) {
    int n = 0;
    Numbers nums = ComputeNumbers(d);
    for (size_t i = 0; i < d.notes.size(); ++i) if (nums.note[i] && d.notes[i].endnote == endnote) ++n;
    return n;
}

static int CountObjs(const Document& d, ObjKind k) {
    int n = 0;
    Numbers nums = ComputeNumbers(d);
    for (size_t i = 0; i < d.objs.size(); ++i) if (nums.obj[i] && d.objs[i].kind == k) ++n;
    return n;
}

static int CountTables(const Document& d) {
    int n = 0;
    for (auto& b : d.blocks) if (b.isTable) ++n;
    return n;
}

static std::wstring PageText(int pg) {
    Numbers n = ComputeNumbers(g_doc);
    std::wstring s;
    for (int b = g_doc.PageBegin(pg); b < g_doc.PageEnd(pg); ++b) s += PlainBlockText(g_doc, g_doc.blocks[b], n) + L"\n";
    return s;
}

static bool FileHas(const std::wstring& path, const std::string& needle) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, nullptr), got = 0;
    std::string b(size, '\0');
    ReadFile(h, &b[0], size, &got, nullptr);
    CloseHandle(h);
    return b.find(needle) != std::string::npos;
}

// Shows the page, reads it back without changes and compares with the document.
static int RoundTripPage(int pg, std::wstring& detail) {
    ShowPage(pg, 0, 0);
    std::string rtf = StreamOutRtf(g_edit);
    StreamInRtf(g_hidden, rtf, false);
    std::vector<Block> nb = ReadBack(g_hidden, g_doc, g_map, g_opt);
    SetWindowTextW(g_hidden, L"");
    int b0 = g_doc.PageBegin(pg), b1 = g_doc.PageEnd(pg);
    if ((int)nb.size() != b1 - b0) {
        detail = L"block count " + std::to_wstring(nb.size()) + L" instead of " + std::to_wstring(b1 - b0);
        return 1;
    }
    int bad = 0;
    for (int i = b0; i < b1; ++i) {
        if (!SameBlock(nb[i - b0], g_doc.blocks[i], g_opt.halfPts)) {
            if (!bad) {
                Numbers n = ComputeNumbers(g_doc);
                detail = L"block " + std::to_wstring(i) + L": [" + PlainBlockText(g_doc, g_doc.blocks[i], n).substr(0, 80) +
                         L"] read back as [" + PlainBlockText(g_doc, nb[i - b0], n).substr(0, 80) + L"]";
            }
            ++bad;
        }
    }
    return bad;
}

// ---------------------------------------------------------------- tests
static void TestZip() {
    Log(L"== ZIP");
    std::string in;
    for (int i = 0; i < 200000; ++i) in += "AccessWord " + std::to_string(i % 977) + (i % 3 ? " text\n" : " ");
    std::string z = zipx::Deflate(in), out;
    bool ok = zipx::Inflate((const uint8_t*)z.data(), z.size(), out, in.size());
    Check(ok && out == in, L"deflate and inflate give back the same " + std::to_wstring(in.size()) + L" bytes (packed " +
                               std::to_wstring(z.size()) + L")");
}

// no shortcut may use Ctrl+Alt (NVDA and Windows take those keys), except the
// table arrows, which every screen reader user knows
static void TestShortcuts() {
    Log(L"== Shortcuts");
    HACCEL h = LoadAcceleratorsW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_ACCEL));
    int n = h ? CopyAcceleratorTableW(h, nullptr, 0) : 0;
    std::vector<ACCEL> a(n > 0 ? n : 1);
    if (n > 0) CopyAcceleratorTableW(h, a.data(), n);
    int bad = 0;
    for (int i = 0; i < n; ++i)
        if ((a[i].fVirt & FCONTROL) && (a[i].fVirt & FALT) &&
            !(a[i].key == VK_LEFT || a[i].key == VK_RIGHT || a[i].key == VK_UP || a[i].key == VK_DOWN)) ++bad;
    Check(n > 0 && bad == 0, L"shortcuts: " + std::to_wstring(n) + L", with Ctrl+Alt other than the table arrows: " + std::to_wstring(bad));
    if (h) DestroyAcceleratorTable(h);
}

std::vector<char> LetterStops(const std::wstring& t, LONG a, LONG b);  // main.cpp
std::wstring SignWord(wchar_t c);  // main.cpp

static void TestLetters() {
    Log(L"== Whole letters of Indian scripts");
    auto key = [](WPARAM k) { SendMessageW(g_edit, WM_KEYDOWN, k, 0); };
    auto letters = [](const std::wstring& s) {
        std::vector<char> st = LetterStops(s, 0, (LONG)s.size());
        std::wstring out;
        for (size_t i = 0; i < s.size(); ++i) { if (st[i] && i) out += L'|'; out += s[i]; }
        return out;
    };
    ResetDocument();
    const std::wstring kn = L"ಕಾರ್ಯ ಮಾಡು";  // ಕಾ ರ್ಯ (space) ಮಾ ಡು
    Type(kn);
    Log(L"  letters: " + letters(kn) + L"   " + letters(L"अद्ऋष्टाधीनकर्माणि क्षत्रिय"));
    SetCaret(0);
    g_lastSpoken.clear();
    key(VK_RIGHT);
    Check(Caret() == 2 && g_lastSpoken == L"ರ್ಯ", L"Right goes over ಕಾ and says the whole next letter: " + g_lastSpoken);
    key(VK_RIGHT);
    Check(Caret() == 5, L"Right goes over the whole conjunct ರ್ಯ");
    key(VK_RIGHT);
    Check(Caret() == 6 && g_lastSpoken == L"ಮಾ", L"Right says ಮಾ whole: " + g_lastSpoken);
    key(VK_RIGHT);
    Check(Caret() == 8 && g_lastSpoken == L"ಡು", L"Right says ಡು whole: " + g_lastSpoken);
    key(VK_LEFT);
    Check(Caret() == 6 && g_lastSpoken == L"ಮಾ", L"Left says ಮಾ whole: " + g_lastSpoken);
    g_lastSpoken.clear();
    key(VK_LEFT);
    Check(Caret() == 5 && g_lastSpoken.empty(), L"a one code point letter (the space) is left to the screen reader");
    key(VK_LEFT);
    Check(Caret() == 2 && g_lastSpoken == L"ರ್ಯ", L"Left says ರ್ಯ whole: " + g_lastSpoken);
    key(VK_LEFT);
    Check(Caret() == 0 && g_lastSpoken == L"ಕಾ", L"Left says ಕಾ whole: " + g_lastSpoken);
    g_lastSpoken.clear();
    key(VK_LEFT);
    Check(Caret() == 0 && g_lastSpoken.empty(), L"Left at the start of the page does nothing new");

    // Backspace removes one code point and says only the removed sign
    SetCaret(2);
    g_lastSpoken.clear();
    key(VK_BACK);
    Check(EditorText().substr(0, 2) == L"ಕರ" && Caret() == 1 && g_lastSpoken == L"ಆ",
          L"Backspace after ಕಾ leaves ಕ and says only the removed sign: " + g_lastSpoken);
    SetCaret(4);  // after ರ್ಯ
    key(VK_BACK);
    Check(Caret() == 3 && g_lastSpoken == L"ಯ", L"Backspace after ರ್ಯ: " + g_lastSpoken);
    Check(SignWord(L'ಿ') == L"ಇ" && SignWord(L'ೌ') == L"ಔ" && SignWord(L'ಂ') == L"ಅಂ" && SignWord(L'್') == L"halant" &&
              SignWord(L'ा') == L"आ" && SignWord(L'ॅ') == L"ऍ" && SignWord(L'ೄ') == L"ೠ" && SignWord(L'ு') == L"உ",
          L"signs are said as their vowels: ಿ ಇ, ೌ ಔ, ಂ ಅಂ, ಾ ಆ, ा आ, ு உ");
    SetCaret(4);  // after the space
    g_lastSpoken.clear();
    key(VK_BACK);
    Check(Caret() == 3 && g_lastSpoken.empty(), L"Backspace over a one code point letter is left to the screen reader");

    // With NVDA reading whole letters itself (TOM refused), the app moves by letters but says
    // nothing on Left / Right, and removes a sign only after NVDA's caret timeout, then says it.
    ResetDocument();
    Type(L"ಕಾರ್ಯ");
    g_tomHidden = true;
    SetCaret(0);
    g_lastSpoken.clear();
    key(VK_RIGHT);
    Check(Caret() == 2 && g_lastSpoken.empty(), L"NVDA reading letters: Right goes over ಕಾ and the app says nothing");
    key(VK_BACK);
    Check(EditorText().substr(0, 2) == L"ಕಾ" && BackspaceWaiting() && g_lastSpoken.empty(),
          L"NVDA reading letters: Backspace waits for NVDA's caret timeout");
    DWORD t0 = GetTickCount();
    MSG msg;
    while (BackspaceWaiting() && GetTickCount() - t0 < 2000) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(5);
    }
    DWORD waited = GetTickCount() - t0;
    Check(EditorText().substr(0, 2) == L"ಕರ" && Caret() == 1 && g_lastSpoken == L"ಆ" && waited >= 100 && waited < 600,
          L"NVDA reading letters: the sign goes after " + std::to_wstring(waited) + L" ms and ಆ is said: " + g_lastSpoken);
    ResetDocument();
    Type(L"ಕಾರ್ಯ");
    SetCaret(2);
    key(VK_BACK);
    g_lastSpoken.clear();
    SendMessageW(g_edit, WM_KEYDOWN, VK_END, 0);
    Check(!BackspaceWaiting() && EditorText().substr(0, 2) == L"ಕರ" && g_lastSpoken == L"ಆ",
          L"NVDA reading letters: the next key removes the waiting sign first");
    g_tomHidden = false;
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
}

static std::wstring BlockTexts() {
    std::wstring s;
    for (auto& b : g_doc.blocks) s += (b.isTable ? std::wstring(L"[table]") : b.p.Text()) + L"|";
    return s;
}

static void TestSort() {
    Log(L"== Sorting paragraphs");
    ResetDocument();
    Type(L"ಕನ್ನಡ ಶಬ್ದಕೋಶ\r"
         L"ಕಾಲ\rಅಮ್ಮ\r\rಳ\rಕಂಬ\rಆನೆ");
    SetCaret(0);
    HandleCommand(IDM_FMT_H1);
    CommitPage();
    std::wstring before = BlockTexts();
    g_testInputs = {L"2,0"};
    HandleCommand(IDM_TOOLS_SORT);
    CommitPage();
    std::wstring after = BlockTexts();
    // the heading stays first, the empty paragraph stays fourth, the rest goes in Kannada order
    const std::wstring want = L"ಕನ್ನಡ ಶಬ್ದಕೋಶ|"
                              L"ಅಮ್ಮ|ಆನೆ||"
                              L"ಕಂಬ|ಕಾಲ|ಳ|";
    Check(after == want, L"whole document A to Z: " + after + L"  said: " + g_lastSpoken);
    Check(g_doc.blocks[0].p.heading == 1, L"the heading stays a heading at the top");
    Check(g_lastSpoken.find(L"Kannada") != std::wstring::npos, L"says the order used: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_UNDO);
    CommitPage();
    Check(BlockTexts() == before, L"Ctrl+Z brings back the old order");
    g_testInputs = {L"1,1"};
    HandleCommand(IDM_TOOLS_SORT);
    CommitPage();
    std::wstring desc = BlockTexts();
    Check(desc.find(L"|ಳ|") < desc.find(L"|ಅಮ್ಮ|"), L"this page Z to A: " + desc);
    // only the selected paragraphs
    HandleCommand(IDM_EDIT_UNDO);
    std::wstring t = EditorText();
    LONG a = (LONG)t.find(L"ಕಾಲ"), b = (LONG)t.find(L"ಆನೆ");  // first to last entry
    CHARRANGE cr{a, b};
    SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr);
    g_testInputs = {L"0,0"};
    HandleCommand(IDM_TOOLS_SORT);
    CommitPage();
    std::wstring sel = BlockTexts();
    Check(sel.find(L"|ಅಮ್ಮ|") < sel.find(L"|ಕಾಲ|") &&
              sel.find(L"ಆನೆ|") == sel.size() - 4,
          L"selected paragraphs only (the last, not selected, stays last): " + sel);
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
}

static void TestNewDocument(const std::wstring& dir) {
    Log(L"== New document");
    ResetDocument();
    Check(g_doc.PageCount() == 1, L"new document has one page");
    Type(L"Hello world");
    CommitPage();
    Check(g_doc.blocks[0].p.Text() == L"Hello world", L"typed text reaches the document");

    g_testInputs = {L"First note text"};
    HandleCommand(IDM_INS_FOOTNOTE);
    Check(CountNotes(g_doc, false) == 1, L"footnote inserted");
    Check(EditorText().find(L"[1]") != std::wstring::npos, L"footnote marker [1] shown");
    HandleCommand(IDM_REF_READ);
    Check(g_lastSpoken.find(L"First note text") != std::wstring::npos, L"F8 reads the footnote: " + g_lastSpoken);

    SetCaret(0);
    HandleCommand(IDM_FMT_H1);
    CommitPage();
    Check(g_doc.blocks[0].p.heading == 1, L"Heading 1 applied");

    CaretToEnd();
    Type(L"\rSales table follows.");
    g_testInputs = {L"Month, Sales, Costs\r\nJanuary, 5, 3\r\nFebruary, 8, 4\r\nMarch, 2, 1"};
    HandleCommand(IDM_INS_CHART);
    Check(CountObjs(g_doc, OK_CHART) == 1, L"chart inserted: " + g_lastSpoken);
    HandleCommand(IDM_NAV_PREVCHART);
    HandleCommand(IDM_NAV_NEXTCHART);
    HandleCommand(IDM_REF_READ);
    Check(g_lastSpoken.find(L"Chart") != std::wstring::npos, L"F8 on chart: " + g_lastSpoken);

    CaretToEnd();
    Type(L"\rA table:");
    CaretToEnd();
    g_testInputs = {L"2x3"};
    HandleCommand(IDM_INS_TABLE);
    CommitPage();
    Check(CountTables(g_doc) == 1, L"table inserted");
    bool shape = false;
    for (auto& b : g_doc.blocks) if (b.isTable) shape = b.t.rows.size() == 2 && b.t.Columns() == 3;
    Check(shape, L"table has 2 rows and 3 columns");

    CaretToEnd();
    Type(L"\rEnd of page one.");
    CaretToEnd();
    HandleCommand(IDM_INS_PAGEBREAK);
    Check(g_doc.PageCount() == 2 && g_page == 1, L"page break makes page 2 and moves there");
    Type(L"Second page text.");
    g_testInputs = {L"An endnote"};
    HandleCommand(IDM_INS_ENDNOTE);
    Check(CountNotes(g_doc, true) == 1, L"endnote inserted");
    HandleCommand(IDM_NAV_PREVPAGE);
    Check(g_page == 0, L"Ctrl+Page Up goes to page 1");
    HandleCommand(IDM_NAV_NEXTPAGE);
    Check(g_page == 1, L"Ctrl+Page Down goes to page 2");

    std::wstring path = dir + L"\\test_new.docx";
    DeleteFileW(path.c_str());
    Check(SaveTo(path), L"saved " + path);
    ResetDocument();
    Check(OpenPath(path, true), L"opened it again");
    Check(g_doc.PageCount() == 2, L"2 pages after reopening (got " + std::to_wstring(g_doc.PageCount()) + L")");
    Check(CountNotes(g_doc, false) == 1 && CountNotes(g_doc, true) == 1, L"footnote and endnote kept");
    bool noteText = false;
    for (auto& n : g_doc.notes) if (n.Text() == L"First note text") noteText = true;
    Check(noteText, L"footnote text kept");
    Check(CountObjs(g_doc, OK_CHART) == 1, L"chart kept");
    for (auto& o : g_doc.objs)
        if (o.kind == OK_CHART)
            Check(o.chart.cats.size() == 3 && o.chart.series.size() == 2 && o.chart.series[0].vals.size() == 3 &&
                      o.chart.series[0].vals[1] == 8,
                  L"chart data kept (3 months, 2 series)");
    Check(!g_doc.blocks.empty() && g_doc.blocks[0].p.heading == 1, L"heading kept");
    Check(CountTables(g_doc) == 1, L"table kept");
    Check(PageText(1).find(L"Second page text.") != std::wstring::npos, L"text of page 2 kept");

    // Backspace at the top of page 2 removes the page break
    ShowPage(1, 0, 0);
    SendMessageW(g_edit, WM_KEYDOWN, VK_BACK, 0);
    Check(g_doc.PageCount() == 1, L"Backspace at the top of a page joins the pages");
    SendMessageW(g_edit, EM_UNDO, 0, 0);

    std::wstring rtf = dir + L"\\test_new.rtf", txt = dir + L"\\test_new.txt";
    Check(SaveTo(rtf) && FileHas(rtf, "\\footnote"), L"saved as RTF with real footnotes");
    Check(SaveTo(txt) && FileHas(txt, "First note text"), L"saved as text with notes at the end");
    Check(OpenPath(rtf, true) && CountNotes(g_doc, false) == 0, L"RTF opens (notes come in as text)");
    Check(OpenPath(txt, true) && g_doc.blocks.size() > 3, L"text file opens");
}

static void BuildBigDocument(Document& d, int pages) {
    NewDocument(d);
    d.blocks.clear();
    const std::wstring kn = L"ಕನ್ನಡ ಪುಸ್ತಕದ ಒಂದು ಸಾಲು, ಅಂಧ ಓದುಗರಿಗಾಗಿ ಸುಲಭ ಸಂಪಾದಕ. ";
    const std::wstring en = L"This is a line of a long book used to test how fast pages open. ";
    for (int pg = 0; pg < pages; ++pg) {
        for (int k = 0; k < 12; ++k) {
            Block b;
            if (k == 0 && pg % 10 == 0) {
                b.p.heading = pg % 50 == 0 ? 1 : 2;
                Run r;
                r.text = L"Chapter " + std::to_wstring(pg / 10 + 1);
                b.p.runs.push_back(r);
            } else {
                Run r;
                r.text = L"Page " + std::to_wstring(pg + 1) + L", paragraph " + std::to_wstring(k + 1) + L". " + kn + en;
                b.p.runs.push_back(r);
                if (k == 3) {
                    Run bold;
                    bold.flags = RF_BOLD;
                    bold.text = L" Bold words.";
                    b.p.runs.push_back(bold);
                }
                if (k == 5) {
                    Note n;
                    n.paras.resize(1);
                    Run nr;
                    nr.text = L"Footnote on page " + std::to_wstring(pg + 1) + L".";
                    n.paras[0].runs.push_back(nr);
                    d.notes.push_back(n);
                    Run m;
                    m.kind = RK_NOTE;
                    m.ref = (int)d.notes.size() - 1;
                    b.p.runs.push_back(m);
                }
            }
            if (k == 0 && pg > 0) b.p.brBefore = true;
            d.blocks.push_back(std::move(b));
        }
        if (pg % 50 == 25) {
            Block t;
            t.isTable = true;
            for (int r = 0; r < 3; ++r) {
                std::vector<std::vector<Para>> row;
                for (int c = 0; c < 3; ++c) {
                    Para p;
                    Run run;
                    run.text = r == 0 ? L"Head " + std::to_wstring(c + 1) : std::to_wstring(r * 10 + c);
                    p.runs.push_back(run);
                    row.push_back({p});
                }
                t.t.rows.push_back(row);
            }
            d.blocks.push_back(std::move(t));
            Block after;
            Run run;
            run.text = L"Text after the table.";
            after.p.runs.push_back(run);
            d.blocks.push_back(std::move(after));
        }
    }
    Paginate(d, false);
    d.modified = true;
}

static void TestBigDocument(const std::wstring& dir) {
    Log(L"== Big document");
    const int kPages = 2000;
    std::wstring path = dir + L"\\test_big.docx", path2 = dir + L"\\test_big_edited.docx";
    {
        Document d;
        BuildBigDocument(d, kPages);
        ULONGLONG t0 = Now();
        std::wstring err;
        bool ok = SaveDocx(d, path, err);
        Check(ok, L"built and saved " + std::to_wstring(d.PageCount()) + L" pages in " + std::to_wstring(Now() - t0) + L" ms " + err);
    }
    ULONGLONG t0 = Now();
    bool ok = OpenPath(path, true);
    ULONGLONG openMs = Now() - t0;
    Check(ok, L"opened the big document in " + std::to_wstring(openMs) + L" ms");
    Check(openMs < 15000, L"opening took less than 15 seconds");
    Check(g_doc.PageCount() == kPages, L"page count " + std::to_wstring(g_doc.PageCount()));
    Check(CountNotes(g_doc, false) == kPages, L"footnotes " + std::to_wstring(CountNotes(g_doc, false)));

    t0 = Now();
    ShowPage(1000, 0, 0);
    Check(Now() - t0 < 1000, L"page 1001 shown in " + std::to_wstring(Now() - t0) + L" ms");
    {
        // page turns with the window on screen, so drawing is counted too
        LARGE_INTEGER f, a, b;
        QueryPerformanceFrequency(&f);
        auto ms = [&]() { return (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)f.QuadPart; };
        ShowWindow(g_main, SW_SHOWNOACTIVATE);
        UpdateWindow(g_main);
        double worst = 0, total = 0;
        for (int k = 0; k < 10; ++k) {
            QueryPerformanceCounter(&a);
            ShowPage(1001 + k, 0, 2);
            UpdateWindow(g_edit);
            QueryPerformanceCounter(&b);
            worst = std::max(worst, ms());
            total += ms();
        }
        {
            std::wstring said = g_lastSpoken.substr(0, 40);
            wchar_t title[256] = L"";
            GetWindowTextW(g_main, title, 256);
            Check(said.rfind(L"Page 1011", 0) == 0 && said.find(L" of ") == std::wstring::npos,
                  L"a page turn says only the page number: " + said);
            Check(std::wstring(title).find(L"Page 1011 of 2000") != std::wstring::npos, L"the title has the page and the count: " + std::wstring(title));
        }
        Check(worst < 250, L"page turns on screen: average " + std::to_wstring((int)(total / 10)) + L" ms, slowest " +
                               std::to_wstring((int)worst) + L" ms");
        Type(L"x");
        QueryPerformanceCounter(&a);
        ShowPage(g_page + 1, 0, 2);
        UpdateWindow(g_edit);
        QueryPerformanceCounter(&b);
        Check(ms() < 250, L"page turn after an edit on screen: " + std::to_wstring((int)ms()) + L" ms");
        {
            // typing: each key goes through the editor, its notifications and drawing
            const std::wstring word = L"ಕಾರ್ಯ ";
            double kworst = 0, ktotal = 0;
            int keys = 0;
            for (int r = 0; r < 20; ++r)
                for (wchar_t ch : word) {
                    QueryPerformanceCounter(&a);
                    SendMessageW(g_edit, WM_CHAR, ch, 1);
                    UpdateWindow(g_edit);
                    QueryPerformanceCounter(&b);
                    kworst = std::max(kworst, ms());
                    ktotal += ms();
                    ++keys;
                }
            wchar_t kb[160];
            swprintf(kb, 160, L"typing on screen: %d keys, average %.2f ms, slowest %.1f ms", keys, ktotal / keys, kworst);
            Check(kworst < 50, kb);
        }
        ShowWindow(g_main, SW_HIDE);
        SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
        OpenPath(path, true);
    }

    int badPages = 0;
    std::wstring firstBad;
    t0 = Now();
    int tested = 0;
    for (int pg = 0; pg < g_doc.PageCount(); pg += 37) {
        std::wstring detail;
        if (RoundTripPage(pg, detail)) {
            if (!badPages) firstBad = L"page " + std::to_wstring(pg + 1) + L": " + detail;
            ++badPages;
        }
        ++tested;
    }
    Check(badPages == 0, L"pages read back unchanged: " + std::to_wstring(tested - badPages) + L" of " + std::to_wstring(tested) +
                             L" (" + std::to_wstring(Now() - t0) + L" ms) " + firstBad);

    // navigation
    ShowPage(0, 0, 0);
    HandleCommand(IDM_NAV_NEXTNOTE);
    Check(g_lastSpoken.find(L"Footnote 1:") == 0, L"next footnote: " + g_lastSpoken);
    HandleCommand(IDM_NAV_NEXTNOTE);
    Check(g_page == 1 && g_lastSpoken.find(L"Footnote") != std::wstring::npos, L"next footnote on the next page: " + g_lastSpoken);
    HandleCommand(IDM_NAV_PREVNOTE);
    Check(g_page == 0, L"previous footnote goes back to page 1");
    HandleCommand(IDM_NAV_NEXTHEAD);
    Check(g_lastSpoken.find(L"Heading level") != std::wstring::npos && g_page == 10, L"next heading: " + g_lastSpoken);
    HandleCommand(IDM_NAV_NEXTTABLE);
    Check(g_lastSpoken.find(L"Table, 3 rows") != std::wstring::npos, L"next table: " + g_lastSpoken);
    HandleCommand(IDM_NAV_CELLRIGHT);
    Check(g_lastSpoken == L"Column 2, Head 2", L"Ctrl+Alt+Right says only the new column and its cell: " + g_lastSpoken);
    HandleCommand(IDM_NAV_CELLDOWN);
    Check(g_lastSpoken == L"Row 2, 11", L"Ctrl+Alt+Down says only the new row and its cell: " + g_lastSpoken);
    HandleCommand(IDM_NAV_WHERE);
    Check(g_lastSpoken.find(L"Table, 3 rows, 3 columns. Row 2, column 2.") != std::wstring::npos, L"where am I in a table: " + g_lastSpoken);
    {
        // the table position is spoken when the caret moves
        std::wstring t = RawText(g_edit);
        size_t ft = t.find((wchar_t)0xFFF9);
        size_t c2 = t.find((wchar_t)7, ft) + 1;
        SetCaret(0);
        Check(ft > 0 && g_lastSpoken == L"Out of table.", L"leaving a table is spoken: " + g_lastSpoken);
        SetCaret((LONG)ft + 2);
        Check(g_lastSpoken == L"Table, 3 rows, 3 columns. Row 1, column 1. Head 1", L"going into a table is spoken: " + g_lastSpoken);
        SetCaret((LONG)c2);
        Check(g_lastSpoken == L"Row 1, column 2. Head 2", L"another cell is spoken: " + g_lastSpoken);
        SetCaret((LONG)c2 + 1);
        Check(g_lastSpoken == L"Row 1, column 2. Head 2", L"moving inside a cell says nothing new");
        {
            LONG ln = (LONG)SendMessageW(g_edit, EM_EXLINEFROMCHAR, 0, (LONG)c2);
            LONG li = (LONG)SendMessageW(g_edit, EM_LINEINDEX, ln, 0);
            LONG ll = (LONG)SendMessageW(g_edit, EM_LINELENGTH, li, 0);
            std::wstring line = t.substr(li, ll);
            for (auto& ch : line) if (ch < 32 || ch >= 0xFFF0) ch = L'|';
            Log(L"  editor line in cell 2 (what a screen reader reads as the line): " + line);
        }
        // arrow keys: blank between cells, the cell text on going in
        auto key = [](WPARAM k) { SendMessageW(g_edit, WM_KEYDOWN, k, 0); };
        SetCaret((LONG)c2);
        key(VK_LEFT);
        Check(g_lastSpoken == L"blank" && Caret() == (LONG)c2 - 1, L"Left at the start of a cell: " + g_lastSpoken);
        key(VK_LEFT);
        Check(g_lastSpoken == L"Head 1", L"Left again goes into the cell and says its text: " + g_lastSpoken);
        key(VK_RIGHT);
        Check(g_lastSpoken == L"blank", L"Right at the end of the text: " + g_lastSpoken);
        key(VK_RIGHT);
        Check(g_lastSpoken == L"Column 2, Head 2" && Caret() == (LONG)c2, L"Right again goes into the next cell: " + g_lastSpoken);
        key(VK_DOWN);
        Check(g_lastSpoken == L"Row 2, 11", L"Down arrow goes to the cell below only: " + g_lastSpoken);
        key(VK_UP);
        Check(g_lastSpoken == L"Row 1, Head 2", L"Up arrow goes to the cell above only: " + g_lastSpoken);
        // Alt+Down / Alt+Up repeat the last kind (table)
        int pg = g_page;
        HandleCommand(IDM_NAV_NEXTKIND);
        Check(g_page > pg && g_lastSpoken.find(L"Table") != std::wstring::npos, L"Alt+Down goes to the next table: " + g_lastSpoken);
        HandleCommand(IDM_NAV_PREVKIND);
        Check(g_page == pg && g_lastSpoken.find(L"Table") != std::wstring::npos, L"Alt+Up goes back to the table: " + g_lastSpoken);
        HandleCommand(IDM_NAV_NEXTNOTE);
        HandleCommand(IDM_NAV_PREVKIND);
        Check(g_lastSpoken.find(L"Footnote") != std::wstring::npos, L"Alt+Up after a footnote jump goes to a footnote: " + g_lastSpoken);
    }
    HandleCommand(IDM_NAV_LASTPAGE);
    Check(g_page == g_doc.PageCount() - 1, L"last page");
    HandleCommand(IDM_NAV_FIRSTPAGE);
    Check(g_page == 0, L"first page");

    // arrow keys turn pages
    LONG lines = (LONG)SendMessageW(g_edit, EM_GETLINECOUNT, 0, 0);
    SetCaret((LONG)SendMessageW(g_edit, EM_LINEINDEX, lines - 1, 0));
    SendMessageW(g_edit, WM_KEYDOWN, VK_DOWN, 0);
    Check(g_page == 1, L"Down arrow on the last line goes to the next page");
    SendMessageW(g_edit, WM_KEYDOWN, VK_UP, 0);
    Check(g_page == 0, L"Up arrow on the first line goes to the previous page");

    // find goes across pages
    g_testInputs = {L"Page 1500, paragraph 2"};
    HandleCommand(IDM_EDIT_FIND);
    Check(g_page == 1499, L"find on another page: " + g_lastSpoken);

    // edit one page and save; the other pages stay byte for byte
    ShowPage(500, 0, 0);
    Type(L"EDITED ");
    t0 = Now();
    Check(SaveTo(path2), L"saved edited big document in " + std::to_wstring(Now() - t0) + L" ms");
    Document a, b;
    std::wstring err;
    LoadDocx(path, a, err);
    LoadDocx(path2, b, err);
    Check(a.blocks.size() == b.blocks.size(), L"same block count after the edit");
    int changed = 0;
    for (size_t i = 0; i < a.blocks.size() && i < b.blocks.size(); ++i) {
        // rendered page breaks may move; compare without them
        std::string ra = a.blocks[i].raw, rb = b.blocks[i].raw;
        for (std::string* r : {&ra, &rb}) {
            const std::string tag = "<w:lastRenderedPageBreak/>";
            for (size_t p; (p = r->find(tag)) != std::string::npos;) r->erase(p, tag.size());
        }
        if (ra != rb) ++changed;
    }
    Check(changed <= 2, L"blocks whose XML changed (not counting Word's page marks): " + std::to_wstring(changed));
    bool edited = false;
    for (int i = b.PageBegin(500); i < b.PageEnd(500); ++i)
        if (b.blocks[i].p.Text().find(L"EDITED ") == 0) edited = true;
    Check(edited, L"the edit is on page 501 after reopening");
    Check(CountNotes(b, false) == kPages, L"all footnotes still there");

    // replace all
    OpenPath(path2, true);
    g_testInputs = {L"Bold words.", L"Strong words."};
    HandleCommand(IDM_EDIT_REPLACE);
    Check(g_lastSpoken.find(std::to_wstring(kPages) + L" replaced") == 0, L"replace all: " + g_lastSpoken);
}

static void TestWordSample(const std::wstring& dir) {
    std::wstring path = dir + L"\\word_sample.docx";
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        Log(L"== Word sample: word_sample.docx not found, skipped");
        return;
    }
    Log(L"== Word sample");
    ULONGLONG t0 = Now();
    Check(OpenPath(path, true), L"opened a document made by Word in " + std::to_wstring(Now() - t0) + L" ms");
    Log(L"pages " + std::to_wstring(g_doc.PageCount()) + L", footnotes " + std::to_wstring(CountNotes(g_doc, false)) +
        L", endnotes " + std::to_wstring(CountNotes(g_doc, true)) + L", charts " + std::to_wstring(CountObjs(g_doc, OK_CHART)) +
        L", tables " + std::to_wstring(CountTables(g_doc)));
    Check(CountNotes(g_doc, false) >= 2, L"Word footnotes found");
    Check(CountObjs(g_doc, OK_CHART) >= 1, L"Word chart found");
    for (auto& o : g_doc.objs)
        if (o.kind == OK_CHART) Log(L"chart: " + ChartShortDescription(o.chart));
    HandleCommand(IDM_NAV_NEXTCHART);
    Log(L"next chart says: " + g_lastSpoken);
    int bad = 0;
    std::wstring first;
    for (int pg = 0; pg < g_doc.PageCount(); ++pg) {
        std::wstring detail;
        if (RoundTripPage(pg, detail)) { if (!bad) first = detail; ++bad; }
    }
    Check(bad == 0, L"all pages of the Word document read back unchanged " + first);
    ShowPage(0, 0, 0);
    Type(L"Added by AccessWord. ");
    g_testInputs = {L"A footnote added by AccessWord."};
    HandleCommand(IDM_INS_FOOTNOTE);
    Check(SaveTo(dir + L"\\word_sample_saved.docx"), L"saved the Word document with a new footnote");
}

static void Sweep(const wchar_t* state, std::function<void()> setup) {
    static const int ids[] = {
        IDM_FILE_NEW, IDM_FILE_OPEN, IDM_FILE_SAVEAS, IDM_FILE_PAGESETUP, IDM_EDIT_UNDO, IDM_EDIT_REDO, IDM_EDIT_SELALL,
        IDM_EDIT_FIND, IDM_EDIT_FINDNEXT, IDM_EDIT_FINDPREV, IDM_EDIT_REPLACE, IDM_EDIT_GOTOLINE, IDM_VIEW_STATUS,
        IDM_VIEW_STATUS, IDM_VIEW_ZOOMIN, IDM_VIEW_ZOOMOUT, IDM_VIEW_ZOOMRESET, IDM_INS_FOOTNOTE, IDM_INS_ENDNOTE,
        IDM_INS_CHART, IDM_INS_TABLE, IDM_INS_LINK, IDM_INS_DATETIME, IDM_INS_TOC, IDM_FMT_FONT, IDM_FMT_BOLD,
        IDM_FMT_ITALIC, IDM_FMT_UNDERLINE, IDM_FMT_STRIKE, IDM_FMT_SUPER, IDM_FMT_SUB, IDM_FMT_NORMAL, IDM_FMT_H1,
        IDM_FMT_H1 + 1, IDM_FMT_H1 + 2, IDM_FMT_H1 + 3, IDM_FMT_H1 + 4, IDM_FMT_H6, IDM_FMT_ALIGN_L, IDM_FMT_ALIGN_C,
        IDM_FMT_ALIGN_R, IDM_FMT_ALIGN_J, IDM_FMT_BULLETS, IDM_FMT_NUMBERING, IDM_FMT_INDENT, IDM_FMT_OUTDENT,
        IDM_FMT_LS_1, IDM_FMT_LS_115, IDM_FMT_LS_15, IDM_FMT_LS_2, IDM_REF_READ, IDM_REF_EDIT, IDM_REF_LIST,
        IDM_REF_OPTIONS, IDM_REF_CHARTDATA, IDM_REF_TOENDNOTES, IDM_REF_TOFOOTNOTES, IDM_NAV_NEXTPAGE,
        IDM_NAV_PREVPAGE, IDM_NAV_FIRSTPAGE, IDM_NAV_LASTPAGE, IDM_NAV_GOTOPAGE, IDM_NAV_NEXTHEAD, IDM_NAV_PREVHEAD,
        IDM_NAV_HEAD1, IDM_NAV_HEAD2, IDM_NAV_HEAD3, IDM_NAV_NEXTTABLE, IDM_NAV_PREVTABLE, IDM_NAV_CELLRIGHT,
        IDM_NAV_CELLLEFT, IDM_NAV_CELLDOWN, IDM_NAV_CELLUP, IDM_NAV_NEXTNOTE, IDM_NAV_PREVNOTE, IDM_NAV_NEXTCHART,
        IDM_NAV_PREVCHART, IDM_NAV_NEXTPIC, IDM_NAV_PREVPIC, IDM_NAV_NEXTKIND, IDM_NAV_PREVKIND, IDM_NAV_ELEMENTS,
        IDM_NAV_WHERE, IDM_TOOLS_WORDCOUNT, IDM_TOOLS_SORT,
        IDM_TOOLS_REPAGINATE, IDM_TOOLS_PREFS, IDM_HELP_KEYS, IDM_HELP_ABOUT, IDM_INS_PAGEBREAK, IDM_FILE_RECENT};
    int problems = 0;
    std::wstring first;
    ULONGLONG t0 = Now();
    for (int id : ids) {
        setup();
        g_testInputs.clear();
        HandleCommand(id);
        bool ok = g_doc.PageCount() >= 1 && g_page >= 0 && g_page < g_doc.PageCount() && IsWindow(g_edit) &&
                  g_doc.wordPage.size() == g_doc.pageStart.size();
        // the page in the editor must still read back as a valid page
        CommitPage();
        ok = ok && g_doc.PageEnd(g_page) > g_doc.PageBegin(g_page);
        if (!ok) {
            if (!problems) first = L"command " + std::to_wstring(id);
            ++problems;
        }
    }
    Check(problems == 0, std::wstring(L"all commands with ") + state + L" (" + std::to_wstring(Now() - t0) + L" ms) " + first);
}

static void TestCommands(const std::wstring& dir) {
    Log(L"== Every command in every state");
    std::wstring big = dir + L"\\test_big.docx", small = dir + L"\\test_new.docx";
    Sweep(L"a new empty document", [] { ResetDocument(); });
    Sweep(L"the cursor in text of a small document", [&] { OpenPath(small, true); ShowPage(0, 3, 0); });
    Sweep(L"the cursor on a footnote marker", [&] {
        OpenPath(small, true);
        ShowPage(0, 0, 0);
        HandleCommand(IDM_NAV_NEXTNOTE);
    });
    Sweep(L"the cursor on a chart", [&] {
        OpenPath(small, true);
        ShowPage(0, 0, 0);
        HandleCommand(IDM_NAV_NEXTCHART);
    });
    Sweep(L"the cursor in a table", [&] {
        OpenPath(small, true);
        ShowPage(0, 0, 0);
        HandleCommand(IDM_NAV_NEXTTABLE);
    });
    Sweep(L"the last page of a small document", [&] { OpenPath(small, true); ShowPage(g_doc.PageCount() - 1, -1, 0); });
    OpenPath(big, true);
    Sweep(L"the middle of the big document", [&] {
        if (g_doc.path != big || g_doc.PageCount() < 1000) OpenPath(big, true);
        ShowPage(777, 10, 0);
    });
}

int RunSelfTest(const std::wstring& logPath, const std::wstring& workDir) {
    g_log = _wfopen(logPath.c_str(), L"w");
    if (!g_log) return 2;
    Log(L"AccessWord " APP_VERSION_W L" self-test");
    ULONGLONG t0 = Now();
    TestZip();
    TestShortcuts();
    TestLetters();
    TestSort();
    TestNewDocument(workDir);
    TestBigDocument(workDir);
    TestWordSample(workDir);
    TestCommands(workDir);
    Log(L"== Done in " + std::to_wstring(Now() - t0) + L" ms: " + std::to_wstring(g_pass) + L" passed, " +
        std::to_wstring(g_fail) + L" failed");
    fclose(g_log);
    return g_fail ? 1 : 0;
}
