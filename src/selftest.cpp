// Self-test: AccessibleDoc.exe --selftest <log file> <work folder>
// Runs the real window and commands without showing dialogs, and writes the results to the log.

#include <windows.h>
#include <ole2.h>
#include <oleauto.h>
#include <richedit.h>
#include <uiautomationcore.h>

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include "pdfui.h"
#include "sheetui.h"
#include "slideui.h"
#include "app.h"
#include "apps.h"
#include "chart.h"
#include "docx.h"
#include "files.h"
#include "ownedit.h"
#include "textacc.h"

#include "render.h"
#include "resource.h"
#include "table.h"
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
    for (int i = 0; i < 200000; ++i) in += "Accessible " + std::to_string(i % 977) + (i % 3 ? " text\n" : " ");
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

// ---------------------------------------------------------------- Ctrl+A: this page or all pages
static std::wstring ParaInfo(const Para& p) {
    return L"(h" + std::to_wstring(p.heading) + L" a" + std::to_wstring(p.align) + L" l" + std::to_wstring(p.list) + L"/" +
           std::to_wstring(p.listLevel) + L" i" + std::to_wstring(p.indLeft) + L"/" + std::to_wstring(p.indFirst) + L" s" +
           std::to_wstring(p.line) + L" r" + std::to_wstring(p.runs.size()) + L")";
}

static std::wstring BlockInfo(const Block& b) {
    if (!b.isTable) return ParaInfo(b.p);
    std::wstring s;
    for (auto& r : b.t.rows) for (auto& c : r) for (auto& p : c) s += ParaInfo(p);
    return s;
}

static void Keys(bool ctrl, bool shift, WPARAM vk) {
    BYTE old[256], st[256];
    GetKeyboardState(old);
    memcpy(st, old, sizeof st);
    st[VK_CONTROL] = ctrl ? 0x80 : 0;
    st[VK_SHIFT] = shift ? 0x80 : 0;
    st[VK_MENU] = 0;
    SetKeyboardState(st);
    SendMessageW(g_edit, WM_KEYDOWN, vk, 1);
    SetKeyboardState(old);
}

static void SelectAllAs(const wchar_t* answer) {
    g_testInputs = {answer};
    HandleCommand(IDM_EDIT_SELALL);
}

static CHARRANGE Selection() {
    CHARRANGE cr{0, 0};
    SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&cr);
    return cr;
}

static std::string ClipboardData(UINT format) {
    std::string s;
    if (!OpenClipboard(g_main)) return s;
    if (HANDLE h = GetClipboardData(format)) {
        if (const char* p = (const char*)GlobalLock(h)) { s.assign(p, GlobalSize(h)); GlobalUnlock(h); }
    }
    CloseClipboard();
    return s;
}

static size_t CountOf(const std::string& s, const std::string& what) {
    size_t n = 0;
    for (size_t p = 0; (p = s.find(what, p)) != std::string::npos; p += what.size()) ++n;
    return n;
}

static int DifferentBlocks(const std::vector<Block>& a, const std::vector<Block>& b, std::wstring& first) {
    if (a.size() != b.size()) { first = std::to_wstring(a.size()) + L" and " + std::to_wstring(b.size()) + L" blocks"; return 1; }
    int bad = 0;
    for (size_t i = 0; i < a.size(); ++i)
        if (!SameBlock(a[i], b[i], g_opt.halfPts)) {
            if (!bad++) first = L"block " + std::to_wstring(i) + L" " + a[i].First().Text().substr(0, 20) + L" " + BlockInfo(a[i]) + L" and " + BlockInfo(b[i]);
        }
    return bad;
}

// four pages: headings, bold and larger words, a list, a footnote and a table
static void BuildSmallBook(const std::wstring& path) {
    Document d;
    NewDocument(d);
    d.blocks.clear();
    auto text = [](const std::wstring& t, uint8_t flags = 0, int halfPts = 0) {
        Run r;
        r.text = t;
        r.flags = flags;
        r.halfPts = (uint16_t)halfPts;
        return r;
    };
    for (int pg = 1; pg <= 4; ++pg) {
        std::wstring n = std::to_wstring(pg);
        Block b;
        b.p.runs = {text(L"Plain start of page " + n + L", ಕನ್ನಡ ಪಠ್ಯ. "), text(L"bold words", RF_BOLD), text(L" and "),
                    text(L"large", 0, 40), text(L" end.")};
        b.p.brBefore = pg > 1;
        d.blocks.push_back(b);
        Block h;
        h.p.heading = (uint8_t)(pg == 1 ? 1 : 2);
        h.p.runs = {text(L"Chapter " + n)};
        d.blocks.push_back(h);
        Block l;
        l.p.list = LT_BULLET;
        l.p.runs = {text(L"List item " + n)};
        d.blocks.push_back(l);
        Block f;
        f.p.align = AL_RIGHT;
        f.p.indLeft = 720;
        f.p.runs = {text(L"With a note")};
        Note note;
        note.paras.resize(1);
        note.paras[0].runs = {text(L"Note of page " + n)};
        d.notes.push_back(note);
        Run m;
        m.kind = RK_NOTE;
        m.ref = pg - 1;
        f.p.runs.push_back(m);
        d.blocks.push_back(f);
        Block t;
        t.isTable = true;
        for (int r = 0; r < 2; ++r) {
            std::vector<std::vector<Para>> row;
            for (int c = 0; c < 2; ++c) { Para p; p.runs = {text(L"Cell " + n + std::to_wstring(r) + std::to_wstring(c))}; row.push_back({p}); }
            t.t.rows.push_back(row);
        }
        d.blocks.push_back(t);
        Block e;
        e.p.runs = {text(L"End of page " + n + L".")};
        d.blocks.push_back(e);
    }
    Paginate(d, false);
    std::wstring err;
    SaveDocx(d, path, err);
}

static void TestSelectAll(const std::wstring& dir) {
    Log(L"== Ctrl+A: this page or all pages");
    std::wstring path = dir + L"\\test_all.docx", saved = dir + L"\\test_all_saved.docx";
    BuildSmallBook(path);
    Check(OpenPath(path, true) && g_doc.PageCount() == 4, L"a book of 4 pages");
    auto reopen = [&](int page) {
        SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
        OpenPath(path, true);
        ShowPage(page, 3, 0);
    };
    std::vector<Block> before = g_doc.blocks;
    std::wstring first, texts = BlockTexts();

    // the question
    reopen(1);
    SelectAllAs(L"cancel");
    CHARRANGE cr = Selection();
    Check(cr.cpMin == 3 && cr.cpMax == 3 && !AllPagesSelected(), L"Cancel leaves the cursor where it was");
    SelectAllAs(L"page");
    cr = Selection();
    LONG len = (LONG)EditorText().size();
    Check(cr.cpMin == 0 && cr.cpMax >= len && !AllPagesSelected(), L"This page: only the page is selected");
    Check(g_lastSpoken == L"Page 2 selected.", L"says: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_COPY);
    std::string clip = ClipboardData(CF_UNICODETEXT);
    std::wstring ct((const wchar_t*)clip.data(), clip.size() / 2);
    Check(ct.find(L"End of page 2.") != std::wstring::npos && ct.find(L"page 1") == std::wstring::npos &&
              ct.find(L"page 3") == std::wstring::npos, L"copy then takes this page only");
    SelectAllAs(L"all");
    Check(AllPagesSelected() && Selection().cpMin == 0 && Selection().cpMax >= len, L"All pages: selected");
    Check(g_lastSpoken == L"All 4 pages selected.", L"says: " + g_lastSpoken);

    // copy, by the key
    SetCaret(0);
    Check(!AllPagesSelected(), L"moving the cursor ends the selection of all pages");
    SelectAllAs(L"all");
    Keys(true, false, 'C');
    Check(g_lastSpoken == L"All 4 pages copied." && AllPagesSelected(), L"Ctrl+C says: " + g_lastSpoken);
    clip = ClipboardData(CF_UNICODETEXT);
    ct.assign((const wchar_t*)clip.data(), clip.size() / 2);
    bool all = true;
    for (int pg = 1; pg <= 4; ++pg)
        for (const wchar_t* w : {L"Plain start of page ", L"Chapter ", L"List item ", L"End of page "})
            all = all && ct.find(w + std::to_wstring(pg)) != std::wstring::npos;
    Check(all && ct.find(L"ಕನ್ನಡ ಪಠ್ಯ") != std::wstring::npos && ct.find(L"[4]") != std::wstring::npos && ct.find(L"Cell 411") != std::wstring::npos,
          L"the clipboard has the text of every page");
    std::string rtf = ClipboardData(RegisterClipboardFormatW(L"Rich Text Format"));
    Check(CountOf(rtf, "\\footnote") == 4 && CountOf(rtf, "\\page\r") == 3, L"rich text: 4 real footnotes and the 3 page breaks of the book");
    CommitPage();
    Check(!DifferentBlocks(before, g_doc.blocks, first), L"copying changes nothing " + first);
    ResetDocument();
    HandleCommand(IDM_EDIT_PASTE);
    CommitPage();
    Check(!DifferentBlocks(before, g_doc.blocks, first) && CountNotes(g_doc, false) == 4 && g_doc.PageCount() == 4,
          L"pasted in a new document: every page the same, with real footnotes. Says: " + g_lastSpoken + L" " + first);
    Check(SaveTo(saved) && OpenPath(saved, true) && CountNotes(g_doc, false) == 4 && g_doc.PageCount() == 4 &&
              !DifferentBlocks(before, g_doc.blocks, first), L"saved and opened again " + first);
    // into the middle of a document, then undo
    ShowPage(1, 0, 0);
    SetCaret((LONG)EditorText().find(L"start of page 2"));
    CommitPage();
    HandleCommand(IDM_EDIT_PASTE);
    CommitPage();
    Check(g_doc.blocks.size() == before.size() * 2 + 1 && CountNotes(g_doc, false) == 8 && g_doc.PageCount() == 9 &&
              g_doc.blocks[6].p.Text() == L"Plain " && g_doc.blocks[7].p.Text().find(L"Plain start of page 1") == 0 &&
              g_doc.blocks[7 + before.size()].p.Text().find(L"start of page 2") == 0,
          L"pasted inside page 2: " + std::to_wstring(g_doc.PageCount()) + L" pages, " + g_lastSpoken);
    HandleCommand(IDM_EDIT_UNDO);
    CommitPage();
    Check(!DifferentBlocks(before, g_doc.blocks, first) && g_doc.PageCount() == 4, L"Ctrl+Z: " + g_lastSpoken + L" " + first);
    // from another window of Doc
    ForgetCopied();
    ResetDocument();
    HandleCommand(IDM_EDIT_PASTE);
    CommitPage();
    std::wstring pasted = BlockTexts();
    Check(pasted.find(L"With a note[3]") != std::wstring::npos && pasted.find(L"[3] Note of page 3") != std::wstring::npos,
          L"with the footnotes as marks and their text at the end");
    Check(g_doc.PageCount() == 4, L"in pages again: " + std::to_wstring(g_doc.PageCount()) + L", says: " + g_lastSpoken);
    bool head = false;
    for (auto& b : g_doc.blocks) if (!b.isTable && b.p.heading == 2 && b.p.Text() == L"Chapter 3") head = true;
    Check(head, L"with the headings");
    HandleCommand(IDM_EDIT_UNDO);
    CommitPage();
    Check(BlockTexts() == L"|" && g_doc.PageCount() == 1, L"Ctrl+Z takes the paste away: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_PASTE);
    CommitPage();
    Check(pasted.find(L"Plain start of page 1") != std::wstring::npos && pasted.find(L"End of page 4.") != std::wstring::npos,
          L"pasting in a new document brings all pages");
    Log(L"  pasted: " + pasted);

    // delete, cut, type and paste over, with Ctrl+Z
    auto isBack = [&](const std::wstring& what) {
        for (int i = 0; i < 6 && g_doc.PageCount() < 4; ++i) HandleCommand(IDM_EDIT_UNDO);
        CommitPage();
        int bad = DifferentBlocks(before, g_doc.blocks, first);
        Check(!bad && g_doc.PageCount() == 4, L"Ctrl+Z after " + what + L" brings all pages back: " + g_lastSpoken + L" " + first);
    };
    reopen(2);
    SelectAllAs(L"all");
    Keys(false, false, VK_DELETE);
    CommitPage();
    Check(g_doc.PageCount() == 1 && BlockTexts() == L"|", L"Delete takes every page away: " + g_lastSpoken);
    isBack(L"Delete");
    Check(g_page == 2, L"on the page it was");
    SelectAllAs(L"all");
    Keys(true, false, 'X');
    CommitPage();
    clip = ClipboardData(CF_UNICODETEXT);
    ct.assign((const wchar_t*)clip.data(), clip.size() / 2);
    Check(BlockTexts() == L"|" && ct.find(L"End of page 4.") != std::wstring::npos, L"Ctrl+X: " + g_lastSpoken);
    isBack(L"Ctrl+X");
    SelectAllAs(L"all");
    SendMessageW(g_edit, WM_CHAR, 0x0C95, 1);
    SendMessageW(g_edit, WM_CHAR, 0x0CBE, 1);
    CommitPage();
    Check(BlockTexts() == L"ಕಾ|", L"typing comes in place of all pages: " + BlockTexts());
    isBack(L"typing");
    SelectAllAs(L"all");
    HandleCommand(IDM_EDIT_PASTEPLAIN);
    CommitPage();
    Check(BlockTexts().find(L"Plain start of page 1") == 0 && CountOf(WideToUtf8(BlockTexts()), "End of page 1.") == 1,
          L"pasting plain text comes in place of all pages");
    isBack(L"pasting");
    // saving after the change, then Ctrl+Z: the document counts as changed
    SelectAllAs(L"all");
    Keys(false, false, VK_BACK);
    SaveTo(saved);
    HandleCommand(IDM_EDIT_UNDO);
    Check(g_doc.modified, L"after saving and Ctrl+Z the document asks to be saved");
    Check(SaveTo(saved) && OpenPath(saved, true) && !DifferentBlocks(before, g_doc.blocks, first), L"and saves complete " + first);
    // another page edited since: the old document is not brought back over it
    reopen(0);
    SelectAllAs(L"all");
    HandleCommand(IDM_FMT_ALIGN_C);
    ShowPage(1, 0, 0);
    Type(L"NEW ");
    ShowPage(2, 0, 0);
    HandleCommand(IDM_EDIT_UNDO);
    Check(BlockTexts().find(L"NEW ") == std::wstring::npos && g_page == 1 && g_doc.blocks[0].p.align == AL_CENTER && g_lastSpoken.find(L"Undone. Page 2.") == 0,
          L"Ctrl+Z on another page takes the last edit away first: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_UNDO);
    Check(g_doc.blocks[0].p.align != AL_CENTER && !g_doc.modified, L"and then the change of all pages");
    HandleCommand(IDM_EDIT_UNDO);
    Check(g_lastSpoken == L"Nothing to undo.", L"and says when there is nothing more: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_REDO);
    HandleCommand(IDM_EDIT_REDO);
    Check(BlockTexts().find(L"NEW ") != std::wstring::npos && g_page == 1 && g_doc.blocks[0].p.align == AL_CENTER, L"Ctrl+Y brings both back: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_REDO);
    Check(g_lastSpoken == L"Nothing to redo.", L"and says when there is nothing more: " + g_lastSpoken);
    // steps of one page, some of them known to the editor only
    reopen(0);
    SetCaret(0);
    Type(L"one ");
    CommitPage();
    Type(L"two ");
    ShowPage(2, 0, 0);
    HandleCommand(IDM_EDIT_UNDO);
    Check(BlockTexts().find(L"one ") == 0 && BlockTexts().find(L"two ") == std::wstring::npos && Caret() == 4, L"Ctrl+Z goes back step by step: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_UNDO);
    Check(!DifferentBlocks(before, g_doc.blocks, first) && !g_doc.modified, L"to the document as it was " + first);
    // a page break can be undone and done again
    SetCaret(3);
    HandleCommand(IDM_INS_PAGEBREAK);
    int pages = g_doc.PageCount();
    HandleCommand(IDM_EDIT_UNDO);
    Check(g_doc.PageCount() == pages - 1 && g_page == 0 && Caret() == 3 && !DifferentBlocks(before, g_doc.blocks, first), L"Ctrl+Z after a page break: " + g_lastSpoken + first);
    HandleCommand(IDM_EDIT_REDO);
    Check(g_doc.PageCount() == pages && g_page == 1, L"Ctrl+Y sets it again: " + g_lastSpoken);
    // and so can Replace All
    reopen(0);
    g_testInputs = {L"page", L"leaf"};
    HandleCommand(IDM_EDIT_REPLACE);
    int many = _wtoi(g_lastSpoken.c_str());
    HandleCommand(IDM_EDIT_UNDO);
    Check(many > 5 && !DifferentBlocks(before, g_doc.blocks, first), L"Ctrl+Z after Replace All: " + std::to_wstring(many) + L" " + first);
    // another document opened since
    reopen(0);
    SelectAllAs(L"all");
    HandleCommand(IDM_FMT_ALIGN_C);
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    ResetDocument();
    HandleCommand(IDM_EDIT_UNDO);
    Check(BlockTexts() == L"|", L"Ctrl+Z in a new document does not bring in the old one");

    // inserting never takes the pages away
    reopen(1);
    SelectAllAs(L"all");
    g_testInputs = {L"Added note"};
    HandleCommand(IDM_INS_FOOTNOTE);
    SelectAllAs(L"all");
    g_testInputs = {L"2x2"};
    HandleCommand(IDM_INS_TABLE);
    CommitPage();
    std::wstring now = BlockTexts();
    Check(CountNotes(g_doc, false) == 5 && CountTables(g_doc) == 5 && now.find(L"End of page 1.") != std::wstring::npos &&
              now.find(L"End of page 2.") != std::wstring::npos && now.find(L"End of page 4.") != std::wstring::npos,
          L"a footnote and a table go in at the cursor and nothing is lost");

    // formats: the same result as giving the command on every page by itself
    struct { int id; const wchar_t* name; } cmds[] = {
        {IDM_FMT_BOLD, L"bold"}, {IDM_FMT_ITALIC, L"italic"}, {IDM_FMT_UNDERLINE, L"underline"}, {IDM_FMT_STRIKE, L"strikethrough"},
        {IDM_FMT_SUB, L"subscript"}, {IDM_FMT_LARGER, L"larger font"}, {IDM_FMT_SMALLER, L"smaller font"},
        {IDM_FMT_PLUS1, L"one point larger"}, {IDM_FMT_MINUS1, L"one point smaller"}, {0, L"font Nirmala UI 16"},
        {IDM_FMT_NORMAL, L"normal text"}, {IDM_FMT_H1 + 2, L"heading 3"}, {IDM_FMT_ALIGN_C, L"centre"},
        {IDM_FMT_ALIGN_J, L"justify"}, {IDM_FMT_BULLETS, L"bullets"}, {IDM_FMT_NUMBERING, L"numbering"},
        {IDM_FMT_INDENT, L"indent"}, {IDM_FMT_LS_15, L"line spacing 1.5"}};
    CHARFORMAT2W cf{};
    cf.cbSize = sizeof(cf);
    cf.dwMask = CFM_FACE | CFM_SIZE | CFM_BOLD | CFM_ITALIC | CFM_UNDERLINE | CFM_STRIKEOUT | CFM_COLOR;
    wcscpy(cf.szFaceName, L"Nirmala UI");
    cf.yHeight = 320;
    cf.dwEffects = CFE_ITALIC;
    cf.crTextColor = RGB(200, 0, 0);
    for (auto& c : cmds) {
        auto run = [&]() { if (c.id) HandleCommand(c.id); else ApplyFont(cf); };
        reopen(0);
        for (int pg = 0; pg < g_doc.PageCount(); ++pg) {
            ShowPage(pg, 0, 0);
            SendMessageW(g_edit, EM_SETSEL, 0, -1);
            run();
            CommitPage();
        }
        std::vector<Block> each = g_doc.blocks;
        std::vector<std::wstring> eachFonts = g_doc.fonts;
        reopen(2);
        SelectAllAs(L"all");
        run();
        bool still = AllPagesSelected();
        std::wstring said = g_lastSpoken;
        std::vector<Block> once = g_doc.blocks;
        // on one page the editor gives paragraph formats only to the text outside tables; on all pages
        // the cells get them too, as in Word
        bool para = c.id >= IDM_FMT_H1 && c.id <= IDM_FMT_LS_2, cells = true;
        for (size_t i = 0; para && i < each.size() && i < once.size(); ++i)
            if (each[i].isTable && once[i].isTable) {
                cells = cells && !SameBlock(once[i], before[i], g_opt.halfPts);
                each[i] = once[i];
            }
        Check(cells, L"  the table cells too");
        int bad = DifferentBlocks(each, once, first);
        Check(!bad && still && said.find(L"all 4 pages") != std::wstring::npos, std::wstring(c.name) + L" on all pages: " + said + (bad ? L" DIFFERENT " + first : L""));
        SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);  // read the page back: it must be the same
        CommitPage();
        bad = DifferentBlocks(once, g_doc.blocks, first);
        SaveTo(saved);
        OpenPath(saved, true);
        std::wstring f2;
        int bad2;
        for (auto& b : once) if (b.p.heading) b.p.list = LT_NONE;  // a heading in a list opens as a heading only
        bad2 = DifferentBlocks(once, g_doc.blocks, f2);
        Check(!bad && !bad2, std::wstring(L"  shown, saved and opened again the same") + (bad ? L" SHOWN " + first : L"") + (bad2 ? L" OPENED " + f2 : L""));
    }
    // a font without Kannada letters goes to all the text; Windows and Word show those letters in another font
    wcscpy(cf.szFaceName, L"Arial");
    reopen(0);
    SelectAllAs(L"all");
    ApplyFont(cf);
    size_t arial = 0, others = 0;
    for (auto& b : g_doc.blocks)
        if (!b.isTable) for (auto& r : b.p.runs) if (r.kind == RK_TEXT) (r.font >= 0 && g_doc.fonts[r.font] == L"Arial" ? arial : others)++;
    Check(arial > 0 && !others && g_lastSpoken == L"Font Arial, size 16, all 4 pages.", L"says: " + g_lastSpoken);
    // several commands one after the other, then Ctrl+Z for each
    reopen(3);
    SelectAllAs(L"all");
    HandleCommand(IDM_FMT_BOLD);
    Check(g_lastSpoken == L"Text is bold, all 4 pages.", L"says: " + g_lastSpoken);
    HandleCommand(IDM_FMT_BOLD);
    Check(g_lastSpoken == L"Text is not bold, all 4 pages.", L"again: " + g_lastSpoken);
    HandleCommand(IDM_FMT_ALIGN_J);
    HandleCommand(IDM_FMT_OUTDENT);
    for (int i = 0; i < 4; ++i) HandleCommand(IDM_EDIT_UNDO);
    bool clean = true;
    for (auto& b : g_doc.blocks) clean = clean && !b.dirty && b.runChanges.empty() && !b.paraChanged;
    Check(!DifferentBlocks(before, g_doc.blocks, first) && clean && !g_doc.modified, L"four times Ctrl+Z: the book as it was " + first);
    // sort with all pages selected
    SelectAllAs(L"all");
    g_testInputs = {L"0,1"};
    HandleCommand(IDM_TOOLS_SORT);
    Check(BlockTexts() != texts || g_lastSpoken.find(L"Already") == 0, L"sort takes the whole document: " + g_lastSpoken);
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;

    // a file made by Word: what Doc does not show must stay
    std::wstring word = dir + L"\\word_sample.docx", word2 = dir + L"\\word_sample_all.docx";
    if (OpenPath(word, true)) {
        SelectAllAs(L"all");
        HandleCommand(IDM_FMT_ITALIC);
        HandleCommand(IDM_FMT_LARGER);
        HandleCommand(IDM_FMT_ALIGN_J);
        std::vector<Block> want = g_doc.blocks;
        Check(SaveTo(word2), L"Word file: italic, larger and justified on all pages, saved");
        zipx::Reader z;
        std::string x;
        bool read = z.Open(word2) && z.Read("word/document.xml", x);
        for (const char* keep : {"<w:gridSpan w:val=\"2\"/>", "w:fill=\"FFCC00\"", "<w:tblHeader/>", "<w:highlight w:val=\"yellow\"/>",
                                 "<w:smallCaps/>", "<w:lang w:val=\"kn-IN\"/>", "w:name=\"here\"", "w:anchor=\"here\"", "<w:keepNext/>",
                                 "w14:paraId=", "wp:docPr", "c:chart"})
            Check(read && x.find(keep) != std::string::npos, L"  kept: " + Utf8ToWide(keep));
        Check(OpenPath(word2, true) && !DifferentBlocks(want, g_doc.blocks, first), L"Word file opens with the new format " + first);
        SelectAllAs(L"all");
        HandleCommand(IDM_EDIT_COPY);
        int charts = CountObjs(g_doc, OK_CHART), notes = CountNotes(g_doc, false);
        ResetDocument();
        HandleCommand(IDM_EDIT_PASTE);
        Check(SaveTo(dir + L"\\word_sample_pasted.docx") && OpenPath(dir + L"\\word_sample_pasted.docx", true) &&
                  CountObjs(g_doc, OK_CHART) == charts && CountNotes(g_doc, false) == notes,
              L"Word file pasted in a new document, saved and opened: chart and footnotes are there");
        OpenPath(word2, true);
        size_t plain = 0;
        for (auto& b : g_doc.blocks)
            if (!b.isTable) for (auto& r : b.p.runs) if (r.kind == RK_TEXT && !(r.flags & RF_ITALIC)) ++plain;
        Check(plain == 0 && g_doc.blocks.back().p.align == AL_JUSTIFY, L"every page has it, the last too");
    }

    // the big book
    std::wstring big = dir + L"\\test_big.docx";
    if (OpenPath(big, true)) {
        ULONGLONG t0 = Now();
        SelectAllAs(L"all");
        ULONGLONG t1 = Now();
        HandleCommand(IDM_EDIT_COPY);
        ULONGLONG t2 = Now();
        HandleCommand(IDM_FMT_BOLD);
        ULONGLONG t3 = Now();
        HandleCommand(IDM_EDIT_UNDO);
        ULONGLONG t4 = Now();
        Check(t4 - t0 < 15000, L"2000 pages: select " + std::to_wstring(t1 - t0) + L" ms, copy " + std::to_wstring(t2 - t1) +
                                   L" ms, bold " + std::to_wstring(t3 - t2) + L" ms, undo " + std::to_wstring(t4 - t3) + L" ms");
    }
    if (OpenPath(big, true)) {
        SelectAllAs(L"all");
        HandleCommand(IDM_EDIT_COPY);
        ResetDocument();
        ULONGLONG t0 = Now();
        HandleCommand(IDM_EDIT_PASTE);
        ULONGLONG t1 = Now();
        size_t blocks = g_doc.blocks.size();
        Check(blocks > 24000, L"2000 pages pasted in a new document in " + std::to_wstring(t1 - t0) + L" ms: " + std::to_wstring(blocks) +
                                  L" paragraphs, " + g_lastSpoken);
    }
    // a document of one page is selected without a question
    ResetDocument();
    Type(L"One page");
    HandleCommand(IDM_EDIT_SELALL);
    Check(Selection().cpMin == 0 && Selection().cpMax >= 8 && !AllPagesSelected(), L"one page: selected without asking");
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
}

// ---------------------------------------------------------------- what the format keys and headings say
static void TestAnnouncements() {
    Log(L"== Bold, font size and heading announcements");
    Check(StepSize(24, 1) == 28 && StepSize(28, -1) == 24 && StepSize(23, 1) == 24 && StepSize(144, 1) == 160 && StepSize(160, -1) == 144 &&
              StepSize(160, 1) == 180 && StepSize(200, -1) == 180 && StepSize(16, -1) == 14 && StepSize(14, 1) == 16 &&
              StepSize(24, 2) == 26 && StepSize(2, -2) == 2, L"font size steps");
    HACCEL h = LoadAcceleratorsW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDR_ACCEL));
    std::vector<ACCEL> a(h ? CopyAcceleratorTableW(h, nullptr, 0) : 0);
    if (!a.empty()) CopyAcceleratorTableW(h, a.data(), (int)a.size());
    auto has = [&](WORD key, bool shift, WORD cmd) {
        for (auto& x : a) if (x.key == key && x.cmd == cmd && (x.fVirt & FCONTROL) && !(x.fVirt & FALT) && !!(x.fVirt & FSHIFT) == shift) return true;
        return false;
    };
    Check(has(VK_OEM_PERIOD, true, IDM_FMT_LARGER) && has(VK_OEM_COMMA, true, IDM_FMT_SMALLER) && has(VK_OEM_6, false, IDM_FMT_PLUS1) &&
              has(VK_OEM_4, false, IDM_FMT_MINUS1), L"Ctrl+Shift+> and <, Ctrl+] and [");
    if (h) DestroyAcceleratorTable(h);

    ResetDocument();
    Type(L"First line\rChapter one\rText under it\rSection\rLast line");
    auto select = [](LONG x, LONG y) { CHARRANGE cr{x, y}; SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&cr); };
    auto says = [](int id, const wchar_t* want) { HandleCommand(id); Check(g_lastSpoken == want, L"says: " + g_lastSpoken); };
    select(0, 5);
    says(IDM_FMT_BOLD, L"Selected text is bold.");
    select(0, 10);  // partly bold
    says(IDM_FMT_BOLD, L"Selected text is bold.");
    says(IDM_FMT_BOLD, L"Selected text is not bold.");
    says(IDM_FMT_ITALIC, L"Selected text is italic.");
    says(IDM_FMT_UNDERLINE, L"Selected text is underlined.");
    says(IDM_FMT_LARGER, L"Font size 14");
    says(IDM_FMT_PLUS1, L"Font size 15");
    says(IDM_FMT_MINUS1, L"Font size 14");
    says(IDM_FMT_SMALLER, L"Font size 12");
    select(0, 5);
    HandleCommand(IDM_FMT_LARGER);
    HandleCommand(IDM_FMT_LARGER);
    select(0, 10);
    says(IDM_FMT_LARGER, L"Font size 14 to 18");
    CHARRANGE cr = Selection();
    Check(cr.cpMin == 0 && cr.cpMax == 10, L"the selection stays");
    HandleCommand(IDM_EDIT_UNDO);
    CommitPage();
    auto& runs = g_doc.blocks[0].p.runs;
    Check(runs.size() == 2 && runs[0].halfPts == 32 && runs[1].halfPts == 0, L"one Ctrl+Z takes the change of several sizes back");
    SetCaret(3);
    says(IDM_FMT_BOLD, L"Bold on");

    // headings on the arrows
    std::wstring t = EditorText();
    LONG chapter = (LONG)t.find(L"Chapter"), section = (LONG)t.find(L"Section");
    SetCaret(chapter);
    HandleCommand(IDM_FMT_H1);
    SetCaret(section);
    HandleCommand(IDM_FMT_H1 + 2);
    auto key = [](WPARAM k) { g_lastSpoken.clear(); SendMessageW(g_edit, WM_KEYDOWN, k, 0); return g_lastSpoken; };
    SetCaret(0);
    std::wstring s = key(VK_DOWN);
    Check(s == L"heading level 1  Chapter one", L"Down to a heading: " + s);
    s = key(VK_RIGHT);
    Check(s.empty(), L"moving inside the heading says nothing more " + s);
    s = key(VK_DOWN);
    Check(s.empty(), L"Down to normal text says nothing " + s);
    s = key(VK_DOWN);
    Check(s == L"heading level 3  Section", L"Down to the next heading: " + s);
    key(VK_DOWN);
    s = key(VK_UP);
    Check(s == L"heading level 3  Section", L"Up to a heading: " + s);
    SetCaret(chapter - 1);
    s = key(VK_RIGHT);
    Check(s == L"heading level 1  C", L"Right into a heading: " + s);
    // a page that starts with a heading
    CaretToEnd();
    HandleCommand(IDM_INS_PAGEBREAK);
    Type(L"Next chapter");
    HandleCommand(IDM_FMT_H1 + 1);
    HandleCommand(IDM_NAV_PREVPAGE);
    HandleCommand(IDM_NAV_NEXTPAGE);
    Check(g_lastSpoken == L"Page 2. Heading level 2  Next chapter", L"a page turn to a heading: " + g_lastSpoken);
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
}

// ---------------------------------------------------------------- headings, links and bold text while reading, and the keys through the document
static std::string TestDocx(const std::string& body) {
    const std::string head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n", ct = "application/vnd.openxmlformats-officedocument.wordprocessingml.",
                      rel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships", w = "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" xmlns:r=\"" + rel + "\"";
    auto style = [](const char* type, const char* id, const char* name, const std::string& in, bool def = false) {
        return std::string("<w:style w:type=\"") + type + "\"" + (def ? " w:default=\"1\"" : "") + " w:styleId=\"" + id + "\"><w:name w:val=\"" + name + "\"/>" + in + "</w:style>";
    };
    zipx::Writer z;
    z.Add("[Content_Types].xml", head + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
          "<Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/word/document.xml\" ContentType=\"" + ct + "document.main+xml\"/><Override PartName=\"/word/styles.xml\" ContentType=\"" + ct + "styles+xml\"/></Types>");
    z.Add("_rels/.rels", head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + rel + "/officeDocument\" Target=\"word/document.xml\"/></Relationships>");
    z.Add("word/_rels/document.xml.rels", head + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + rel + "/styles\" Target=\"styles.xml\"/>"
          "<Relationship Id=\"rId2\" Type=\"" + rel + "/hyperlink\" Target=\"https://example.org/\" TargetMode=\"External\"/></Relationships>");
    z.Add("word/styles.xml", head + "<w:styles " + w + ">" + style("paragraph", "Normal", "Normal", "", true) +
          style("paragraph", "Heading2", "heading 2", "<w:basedOn w:val=\"Normal\"/><w:pPr><w:outlineLvl w:val=\"1\"/></w:pPr><w:rPr><w:b/></w:rPr>") +
          style("paragraph", "MyHead", "My Head", "<w:basedOn w:val=\"Heading2\"/>") +
          style("paragraph", "TOCHead", "TOC Heading", "<w:basedOn w:val=\"Heading2\"/><w:pPr><w:outlineLvl w:val=\"9\"/></w:pPr>") +
          style("paragraph", "Quote", "Quote", "<w:basedOn w:val=\"Normal\"/><w:rPr><w:i/></w:rPr>") + style("paragraph", "Quote2", "Quote 2", "<w:basedOn w:val=\"Quote\"/><w:rPr><w:b/></w:rPr>") +
          style("character", "Strong", "Strong", "<w:rPr><w:b/></w:rPr>") + style("character", "Emphasis", "Emphasis", "<w:rPr><w:i/></w:rPr>") +
          style("character", "Hyperlink", "Hyperlink", "<w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr>") + "</w:styles>");
    z.Add("word/document.xml", head + "<w:document " + w + "><w:body>" + body + "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/></w:sectPr></w:body></w:document>");
    return z.Bytes();
}

// Each of the four programs opens only its own files.
static void TestApart(const std::wstring& dir) {
    Log(L"== Four programs");
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
    App real = ThisApp();
    static const wchar_t* files[] = {L"word_sample.docx", L"excel_sample.xlsx", L"powerpoint_sample.pptx", L"pdf_journal.pdf"};
    std::wstring wrong;
    g_testApart = true;
    for (int a = APP_DOC; a <= APP_PDF; ++a) {
        SetThisApp((App)a);
        for (int f = APP_DOC; f <= APP_PDF; ++f) {
            std::wstring path = dir + L"\\" + files[f], want = std::wstring(AppName((App)f)) + L" \"" + path + L"\"";
            g_started.clear();
            if (a == f) { if (!OwnFile(path) || OpenElsewhere(path)) wrong += std::wstring(L" own file of ") + AppName((App)a); continue; }
            if (!OpenPath(path, false) && g_started.empty()) wrong += std::wstring(L" ") + AppName((App)a) + L" with " + files[f] + L": nothing";
            else if (g_started != want) wrong += std::wstring(L" ") + AppName((App)a) + L": " + g_started;
        }
        if (DeckOpen() || PdfOpen() || WorkbookOpen()) wrong += std::wstring(L" a window in ") + AppName((App)a);
    }
    SetThisApp(APP_DOC);
    Check(wrong.empty(), L"a file of another kind goes to the program that is made for it" + wrong);
    g_testApart = false;
    SetThisApp(real);
}

// The folder with the settings had the name AccessWord up to version 3.0
static void TestOldFolder(const std::wstring& dir) {
    auto put = [](const std::wstring& path, const char* text) { std::string s = text; WriteWhole(path, {&s}); };
    auto text = [](const std::wstring& path) { std::string s; return ReadWhole(path, s) ? s : std::string("-"); };
    std::wstring old = dir + L"\\old name", now = dir + L"\\new name";
    auto fresh = [&](bool both) {
        for (auto& d : {old, now}) {
            for (auto f : {L"\\settings.ini", L"\\problems.txt", L"\\Recovery\\1-word.ini", L"\\Recovery\\1.lock"}) DeleteFileW((d + f).c_str());
            RemoveDirectoryW((d + L"\\Recovery").c_str());
            RemoveDirectoryW(d.c_str());
        }
        CreateDirectoryW(old.c_str(), nullptr);
        CreateDirectoryW((old + L"\\Recovery").c_str(), nullptr);
        put(old + L"\\settings.ini", "old");
        put(old + L"\\problems.txt", "old");
        put(old + L"\\Recovery\\1-word.ini", "copy");
        if (both) { CreateDirectoryW(now.c_str(), nullptr); put(now + L"\\settings.ini", "new"); }
    };
    auto gone = [&] { return GetFileAttributesW(old.c_str()) == INVALID_FILE_ATTRIBUTES; };
    fresh(false);
    TakeOverFolder(old, now, false);
    Check(gone() && text(now + L"\\settings.ini") == "old" && text(now + L"\\Recovery\\1-word.ini") == "copy", L"the settings folder of an old version gets the new name");
    fresh(true);
    TakeOverFolder(old, now, false);
    Check(gone() && text(now + L"\\settings.ini") == "new" && text(now + L"\\problems.txt") == "old" && text(now + L"\\Recovery\\1-word.ini") == "copy", L"settings that are there already stay, the rest comes along");
    fresh(true);
    HANDLE lock = CreateFileW((old + L"\\Recovery\\1.lock").c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    TakeOverFolder(old, now, false);
    Check(text(old + L"\\Recovery\\1-word.ini") == "copy" && text(now + L"\\Recovery\\1-word.ini") == "-", L"copies of unsaved work stay with an old version that still runs");
    CloseHandle(lock);
    TakeOverFolder(old, now, false);
    Check(gone() && text(now + L"\\Recovery\\1-word.ini") == "copy", L"and come along when it has ended");
    fresh(false);
    TakeOverFolder(old, now, true);
    Check(!gone() && text(now + L"\\settings.ini") == "old" && text(now + L"\\Recovery\\1-word.ini") == "copy", L"in a Store package they are copied");
}

// What a screen reader is told that asks how the text looks (textacc.cpp)
static std::wstring AskedText(ITextRangeProvider* r, int most = -1) {
    BSTR b = nullptr;
    std::wstring s;
    if (SUCCEEDED(r->GetText(most, &b)) && b) s.assign(b, SysStringLen(b));
    SysFreeString(b);
    for (auto& c : s) if (c == L'\r' || c == L'\n') c = L'/';
    return s;
}
static LONG AskedValue(ITextRangeProvider* r, int id) {
    VARIANT v;
    VariantInit(&v);
    r->GetAttributeValue(id, &v);
    LONG x = v.vt == VT_I4 ? v.lVal : v.vt == VT_BOOL ? v.boolVal != 0 : -1;  // -1: not all of it looks the same
    VariantClear(&v);
    return x;
}
static ITextProvider* AskedBox(HWND box) {
    ITextProvider* t = nullptr;
    if (IRawElementProviderSimple* e = TextElement(box)) { e->GetPatternProvider(10014, (IUnknown**)&t); e->Release(); }
    return t;
}
// The text from the cursor, piece by piece as it looks: "2:First head/ |Plain |b:bold"
static std::wstring AskedLooks(ITextRangeProvider* line) {
    std::wstring s;
    ITextRangeProvider* r = nullptr;
    line->Clone(&r);
    r->MoveEndpointByRange(TextPatternRangeEndpoint_End, line, TextPatternRangeEndpoint_Start);
    for (int n = 0; n < 50; ++n) {
        int moved = 0, past = 0;
        if (FAILED(r->MoveEndpointByUnit(TextPatternRangeEndpoint_End, TextUnit_Format, 1, &moved)) || !moved) break;
        r->CompareEndpoints(TextPatternRangeEndpoint_End, line, TextPatternRangeEndpoint_End, &past);
        if (past > 0) r->MoveEndpointByRange(TextPatternRangeEndpoint_End, line, TextPatternRangeEndpoint_End);
        std::wstring k;
        LONG style = AskedValue(r, 40034);
        if (style >= 70001 && style <= 70009) k += std::to_wstring(style - 70000);
        if (AskedValue(r, 40007) == 700) k += L"b";
        if (AskedValue(r, 40014) == 1) k += L"i";
        if (AskedValue(r, 40030) == 1) k += L"u";
        IRawElementProviderSimple* e = nullptr;
        VARIANT v;
        VariantInit(&v);
        if (SUCCEEDED(r->GetEnclosingElement(&e)) && e) { e->GetPropertyValue(30003, &v); if (v.vt == VT_I4 && v.lVal == 50005) k += L"l"; e->Release(); }
        s += (s.empty() ? L"" : L"|") + k + (k.empty() ? L"" : L":") + AskedText(r);
        if (past >= 0) break;
        r->MoveEndpointByRange(TextPatternRangeEndpoint_Start, r, TextPatternRangeEndpoint_End);
    }
    r->Release();
    return s;
}
static ITextRangeProvider* AskedCaret(ITextProvider* t, TextUnit u) {
    SAFEARRAY* a = nullptr;
    ITextRangeProvider* r = nullptr;
    LONG i = 0;
    if (SUCCEEDED(t->GetSelection(&a)) && a) { SafeArrayGetElement(a, &i, &r); SafeArrayDestroy(a); }
    if (r) r->ExpandToEnclosingUnit(u);
    return r;
}
static void TestAsked(const std::wstring& dir) {
    Log(L"== What a screen reader is told that asks how the text looks");
    auto is = [&](const std::wstring& got, const std::wstring& want, const wchar_t* what) { Check(got == want, std::wstring(what) + L": \"" + got + L"\"" + (got == want ? L"" : L", not \"" + want + L"\"")); };
    Check(OpenPath(dir + L"\\reading.docx", true), L"the document opens");
    ITextProvider* t = AskedBox(g_edit);
    Check(t != nullptr, L"the page answers");
    if (!t) return;
    auto at = [&](const wchar_t* what, TextUnit u, int more = 0) {
        SetCaret((LONG)EditorText().find(what) + more);
        ITextRangeProvider* r = AskedCaret(t, u);
        std::wstring s = AskedLooks(r);
        r->Release();
        return s;
    };
    is(at(L"First", TextUnit_Line), L"2:First head/", L"a heading");
    is(at(L"Plain start", TextUnit_Line), L"Plain start, then |b:bold words| and |i:italic| and |u:under|./", L"bold, italic and underlined");
    is(at(L"See ", TextUnit_Line), L"See |l:our site| for more./", L"a link");
    is(at(L"our site", TextUnit_Word, 5), L"l:site| ", L"a word of a link");
    is(at(L"then bold", TextUnit_Word), L"then ", L"a word");
    is(at(L"bold words", TextUnit_Character), L"b:b", L"a letter");
    is(at(L"Both", TextUnit_Paragraph), L"bi:Both/", L"a bold line has no other look at its end");
    // through the text by letters, words, lines
    SetCaret(0);
    ITextRangeProvider *r = AskedCaret(t, TextUnit_Line), *c = nullptr;
    int moved = 0;
    r->Move(TextUnit_Line, 2, &moved);
    Check(moved == 2 && AskedText(r).find(L"Plain start") == 0, L"two lines on: " + AskedText(r));
    r->Move(TextUnit_Line, -1, &moved);
    is(AskedText(r), L"Plain line/", L"and one back");
    r->ExpandToEnclosingUnit(TextUnit_Character);
    r->Move(TextUnit_Character, 10, &moved);
    is(AskedText(r), L"/", L"ten letters on is the end of the line");
    r->Move(TextUnit_Word, -1, &moved);
    is(AskedText(r), L"line", L"the word before it");
    r->Move(TextUnit_Character, -100, &moved);
    Check(moved == -17 && AskedText(r) == L"F", L"back to the first letter: " + std::to_wstring(moved) + L" " + AskedText(r));
    t->get_DocumentRange(&c);
    Check(AskedText(c).size() > EditorText().size() && AskedValue(c, 40007) == -1, L"the whole document, and not all of it looks the same");
    BSTR w = SysAllocString(L"OUR SITE");
    ITextRangeProvider* f = nullptr;
    c->FindText(w, FALSE, TRUE, &f);
    SysFreeString(w);
    is(f ? AskedText(f) : L"", L"our site", L"text that is looked for");
    if (f) { f->Select(); CHARRANGE s; SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&s); Check(s.cpMax - s.cpMin == 8, L"and selected"); f->Release(); }
    // the links are parts of the page
    SAFEARRAY* a = nullptr;
    LONG n = -1;
    c->GetChildren(&a);
    if (a) { SafeArrayGetUBound(a, 1, &n); }
    std::wstring names;
    for (LONG i = 0; i <= n; ++i) {
        IUnknown* k = nullptr;
        IRawElementProviderSimple* e = nullptr;
        ITextRangeProvider* x = nullptr;
        SafeArrayGetElement(a, &i, &k);
        static const IID kSimple = {0xd6dd68d1, 0x86fd, 0x4332, {0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c}};
        k->QueryInterface(kSimple, (void**)&e);
        t->RangeFromChild(e, &x);
        if (x) { names += AskedText(x) + L"."; x->Release(); }
        if (e) e->Release();
        k->Release();
    }
    if (a) SafeArrayDestroy(a);
    is(names, L"our site.old link.site.", L"the links of the document");
    c->Release();
    r->Release();
    // a table: the line at the cursor is the cell
    ShowPage(1, -1, 0);
    auto cell = [&](const wchar_t* what) { std::wstring s = at(what, TextUnit_Line); for (size_t i; (i = s.find(L"  ")) != std::wstring::npos;) s.erase(i, s.compare(i, 3, L"  |") ? 2 : 3); return s; };  // without the marks of the row
    is(cell(L"Head"), L"b:Head/", L"a cell");
    is(cell(L"See "), L"See |l:site|/", L"the cell beside it");
    // what the program itself says follows what was asked for
    LooksKey(g_edit);
    r = AskedCaret(t, TextUnit_Line);
    AskedText(r);
    AskedValue(r, 40034);
    LooksKey(g_edit);
    Check(!LooksWanted(g_edit).letters && LooksWanted(g_edit).headings, L"only headings were asked for");
    AskedText(r);
    AskedValue(r, 40007);
    LooksKey(g_edit);
    Check(LooksWanted(g_edit).letters && !LooksWanted(g_edit).headings, L"only bold was asked for");
    r->Release();
    // lists and letters of several signs
    ResetDocument();
    Type(L"\x0C95\x0CBE\x0CB2 \x0C95\x0CCD\x0CB7\x0CAE\x0CC6");
    SetCaret(0);
    r = AskedCaret(t, TextUnit_Character);
    is(AskedText(r), L"\x0C95\x0CBE", L"a letter with its vowel sign");
    r->Move(TextUnit_Character, 3, &moved);
    is(AskedText(r), L"\x0C95\x0CCD\x0CB7", L"a letter of two consonants");
    r->Release();
    HandleCommand(IDM_FMT_BULLETS);
    r = AskedCaret(t, TextUnit_Line);
    Check(AskedText(r).find(L"\x2022 \x0C95") == 0, L"a list has its bullet: " + AskedText(r));
    r->Release();
    t->Release();
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
    ResetDocument();
}

static void TestReading(const std::wstring& dir) {
    Log(L"== Headings, links and bold text while reading");
    auto run = [](const std::string& t, const std::string& pr = "") { return "<w:r>" + (pr.empty() ? "" : "<w:rPr>" + pr + "</w:rPr>") + "<w:t xml:space=\"preserve\">" + t + "</w:t></w:r>"; };
    auto para = [](const std::string& runs, const std::string& style = "") { return "<w:p>" + (style.empty() ? "" : "<w:pPr><w:pStyle w:val=\"" + style + "\"/></w:pPr>") + runs + "</w:p>"; };
    const std::string brk = "<w:p><w:r><w:br w:type=\"page\"/></w:r></w:p>";
    auto field = [&](const std::string& code, const std::string& text) {
        return "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\">" + code + "</w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>" + run(text) + "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
    };
    std::string data = TestDocx(
        para(run("First head"), "MyHead") + para(run("Plain line")) +
        para(run("Plain start, then ") + run("bold words", "<w:b/>") + run(" and ") + run("italic", "<w:i/>") + run(" and ") + run("under", "<w:u w:val=\"single\"/>") + run(".")) +
        para(run("See ") + "<w:hyperlink r:id=\"rId2\">" + run("our site", "<w:rStyle w:val=\"Hyperlink\"/>") + "</w:hyperlink>" + run(" for more.")) +
        para(run("Go to ") + field(" HYPERLINK &quot;https://example.org/old&quot; ", "old link") + run(" now")) +
        para(run("Quoted ") + run("strong", "<w:rStyle w:val=\"Strong\"/>") + run(" not", "<w:i w:val=\"0\"/>"), "Quote") + para(run("Both"), "Quote2") + para(run("Contents"), "TOCHead") + brk +
        para(run("Second page")) + "<w:tbl><w:tblPr/><w:tblGrid><w:gridCol w:w=\"2000\"/><w:gridCol w:w=\"2000\"/></w:tblGrid><w:tr><w:tc>" + para(run("Head", "<w:b/>")) + "</w:tc><w:tc>" +
        para(run("See ") + "<w:hyperlink r:id=\"rId2\">" + run("site") + "</w:hyperlink>") + "</w:tc></w:tr></w:tbl>" + para(run("Second page end")) + brk + para(run("Third page")) + para(run("Third ") + run("end", "<w:rStyle w:val=\"Strong\"/>")));
    std::wstring file = dir + L"\\reading.docx", saved = dir + L"\\reading_saved.docx";
    WriteWhole(file, {&data});
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    SayFormat(true);
    Check(OpenPath(file, false), L"the document opens");
    Check(g_lastSpoken.find(L"Heading level 2") != std::wstring::npos, L"opening a document that begins with a heading: " + g_lastSpoken);
    auto key = [](WPARAM k, bool ctrl = false) {
        g_lastSpoken.clear();
        BYTE was[256], now[256];
        GetKeyboardState(was);
        memcpy(now, was, sizeof now);
        if (ctrl) now[VK_CONTROL] = now[VK_LCONTROL] = 0x80;
        SetKeyboardState(now);
        SendMessageW(g_edit, WM_KEYDOWN, k, 0);
        SetKeyboardState(was);
        return g_lastSpoken;
    };
    auto is = [&](const std::wstring& got, const std::wstring& want, const wchar_t* what) { Check(got == want, std::wstring(what) + L": \"" + got + L"\"" + (got == want ? L"" : L", not \"" + want + L"\"")); };
    // by lines
    SetCaret(0);
    is(key(VK_DOWN), L"", L"a plain line is left to the screen reader");
    is(key(VK_DOWN), L"Plain start, then bold  bold words not bold  and italic  italic not italic  and underlined  under not underlined  .", L"bold, italic and underlined");
    is(key(VK_DOWN), L"See link  our site out of link  for more.", L"a link");
    is(key(VK_DOWN), L"Go to link  old link out of link  now", L"a link written as a field");
    is(key(VK_DOWN), L"italic  Quoted bold  strong not bold not italic  not", L"letters that get their look from styles");
    is(key(VK_DOWN), L"bold italic  Both", L"a style based on another");
    is(key(VK_DOWN), L"bold  Contents", L"the heading of a list of contents is no heading");
    is(key(VK_UP), L"bold italic  Both", L"and up again");
    SetCaret((LONG)EditorText().find(L"Plain line"));
    is(key(VK_UP), L"heading level 2  First head", L"a heading whose style is based on that of another");
    // by words and letters
    LONG at = (LONG)EditorText().find(L"then bold");
    SetCaret(at);
    is(key(VK_RIGHT, true), L"bold  bold", L"Ctrl+Right to a bold word");
    is(key(VK_RIGHT, true), L"", L"Ctrl+Right to the next bold word");
    is(key(VK_RIGHT, true), L"not bold  and", L"Ctrl+Right out of the bold words");
    SetCaret((LONG)EditorText().find(L"our site") - 1);
    is(key(VK_RIGHT), L"link  o", L"Right into a link");
    is(key(VK_RIGHT), L"", L"Right inside the link");
    SetCaret((LONG)EditorText().find(L" for more"));
    is(key(VK_LEFT), L"link  e", L"Left into a link");
    SetCaret(0);
    is(key(VK_DOWN, true), L"", L"Ctrl+Down to a plain paragraph");
    Check(Caret() == (LONG)EditorText().find(L"Plain line"), L"Ctrl+Down goes to the beginning of the next paragraph");
    key(VK_DOWN, true);
    Check(Caret() == (LONG)EditorText().find(L"Plain start") && g_lastSpoken.find(L"bold  bold words") != std::wstring::npos, L"Ctrl+Down says how the paragraph looks: " + g_lastSpoken);
    // without the formats, headings and links stay
    SayFormat(false);
    SetCaret((LONG)EditorText().find(L"Plain line"));
    is(key(VK_DOWN), L"", L"bold words, with the formats switched off in Preferences");
    is(key(VK_DOWN), L"See link  our site out of link  for more.", L"a link, with the formats switched off");
    SayFormat(true);
    // the keys through the document
    Check(g_doc.PageCount() == 3, L"three pages");
    is(key(VK_END, true), L"Page 3. Third bold  end", L"Ctrl+End");
    Check(g_page == 2 && Caret() == (LONG)EditorText().size(), L"Ctrl+End goes to the end of the document");
    key(VK_HOME, true);
    Check(g_page == 0 && Caret() == 0 && g_lastSpoken == L"Page 1. Heading level 2  First head", L"Ctrl+Home goes to the beginning of the document: " + g_lastSpoken);
    HandleCommand(IDM_NAV_NEXTPAGE);
    HandleCommand(IDM_NAV_NEXTPAGE);
    Check(g_page == 2 && Caret() == 0, L"Ctrl+Page Down goes from page to page: " + g_lastSpoken);
    HandleCommand(IDM_NAV_NEXTPAGE);
    Check(g_page == 2 && Caret() == (LONG)EditorText().size() && g_lastSpoken.find(L"the end of the document") != std::wstring::npos, L"Ctrl+Page Down on the last page goes to its end: " + g_lastSpoken);
    HandleCommand(IDM_NAV_PREVPAGE);
    HandleCommand(IDM_NAV_PREVPAGE);
    SetCaret(5);
    HandleCommand(IDM_NAV_PREVPAGE);
    Check(g_page == 0 && Caret() == 0 && g_lastSpoken.find(L"the beginning of the document") != std::wstring::npos, L"Ctrl+Page Up on the first page goes to its beginning: " + g_lastSpoken);
    auto end = [] { SetCaret((LONG)EditorText().size()); };
    auto on = [&](int page, bool atEnd, const wchar_t* what) { Check(g_page == page && Caret() == (atEnd ? (LONG)EditorText().size() : 0), std::wstring(what) + L": page " + std::to_wstring(g_page + 1) + L", " + std::to_wstring(Caret())); };
    end(); key(VK_RIGHT); on(1, false, L"Right at the end of a page");
    key(VK_LEFT); on(0, true, L"Left at the beginning of a page");
    key(VK_RIGHT, true); on(1, false, L"Ctrl+Right at the end of a page");
    key(VK_LEFT, true); on(0, true, L"Ctrl+Left at the beginning of a page");
    key(VK_NEXT); on(1, false, L"Page Down on the last line");
    key(VK_PRIOR); Check(g_page == 0 && Caret() > 0, L"Page Up on the first line");
    end(); key(VK_DOWN, true); on(1, false, L"Ctrl+Down in the last paragraph of a page");
    key(VK_UP, true); Check(g_page == 0 && Caret() > 0, L"Ctrl+Up at the beginning of a page: " + std::to_wstring(Caret()));
    key(VK_END, true); key(VK_RIGHT); on(2, true, L"the end of the document is the end");
    key(VK_HOME, true); key(VK_LEFT); on(0, false, L"the beginning is the beginning");
    // in a table
    HandleCommand(IDM_NAV_NEXTPAGE);
    HandleCommand(IDM_NAV_NEXTTABLE);
    HandleCommand(IDM_NAV_CELLRIGHT);
    Check(g_lastSpoken.find(L"See link  site out of link") != std::wstring::npos, L"a link in a cell: " + g_lastSpoken);
    HandleCommand(IDM_NAV_CELLLEFT);
    Check(g_lastSpoken.find(L"bold  Head") != std::wstring::npos, L"a bold cell: " + g_lastSpoken);
    ShowPage(0, 0, 0);
    // the looks from styles are not written into the file
    auto xml = [&] { std::string x; zipx::Reader z; return SaveTo(saved) && z.Open(saved) && z.Read("word/document.xml", x) ? x : std::string(); };
    std::string before, x = xml();
    { zipx::Reader z; if (z.Open(file)) z.Read("word/document.xml", before); }
    auto body = [](std::string s) {
        const std::string mark = "<w:r><w:lastRenderedPageBreak/></w:r>";  // where the pages begin, for the next opening
        for (size_t m; (m = s.find(mark)) != std::string::npos;) s.erase(m, mark.size());
        size_t a = s.find("<w:body>"), b = s.find("<w:sectPr"); return a == std::string::npos || b == std::string::npos ? s : s.substr(a, b - a);
    };
    Check(!x.empty() && body(x) == body(before), L"saved without a change, the text of the file is the same");
    SetCaret((LONG)EditorText().find(L"Quoted "));
    Type(L"X");
    x = xml();
    size_t p = x.find("XQuoted"), e = x.find("</w:p>", p == std::string::npos ? 0 : p);
    std::string q = p == std::string::npos ? "" : x.substr(p, e - p);
    Check(q.find("w:val=\"Strong\"") != std::string::npos && q.find("<w:i w:val=\"0\"/>") != std::string::npos && x.rfind("Quote\"", p) != std::string::npos, L"an edited paragraph keeps what differs from its style: " + Utf8ToWide(q));
    OpenPath(saved, true);
    SetCaret((LONG)EditorText().find(L"now"));
    is(key(VK_DOWN), L"italic  XQuoted bold  strong not bold not italic  not", L"and reads the same when it is opened again");
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
}

// ---------------------------------------------------------------- tables of a Word file, edited on their page
// The XML of the table that has this text.
static std::string TableWith(const std::string& doc, const std::string& text) {
    size_t at = doc.find(">" + text), a = at == std::string::npos ? at : doc.rfind("<w:tbl>", at);
    size_t e = at == std::string::npos ? at : doc.find("</w:tbl>", at);
    return a == std::string::npos || e == std::string::npos ? "" : doc.substr(a, e - a);
}

// The XML of the row that has this text.
static std::string RowWith(const std::string& table, const std::string& text) {
    size_t at = table.find(">" + text), a = std::string::npos;
    if (at == a) return "";
    for (size_t q = 0; (q = table.find("<w:tr", q)) != std::string::npos && q < at; ++q)
        if (table[q + 5] == '>' || table[q + 5] == ' ') a = q;
    return a == std::string::npos ? "" : table.substr(a, table.find("</w:tr>", at) - a);
}

static void TestTableEdit(const std::wstring& dir) {
    Log(L"== Editing a table with merged cells");
    std::wstring word = dir + L"\\word_sample.docx", saved = dir + L"\\word_table_edited.docx";
    if (GetFileAttributesW(word.c_str()) == INVALID_FILE_ATTRIBUTES) { Log(L"word_sample.docx not found, skipped"); return; }
    auto open = [&](const wchar_t* text) {  // the page with the text, the caret after it
        SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
        OpenPath(word, true);
        for (int pg = 0; pg < g_doc.PageCount(); ++pg)
            if (PageText(pg).find(text) != std::wstring::npos) { ShowPage(pg, 0, 0); break; }
        SetCaret((LONG)(EditorText().find(text) + wcslen(text)));
    };
    auto save = [&]() {
        std::string x;
        zipx::Reader z;
        if (!SaveTo(saved) || !z.Open(saved) || !z.Read("word/document.xml", x)) return std::string();
        return x;
    };
    auto reads = [&](const std::wstring& what) {  // opened again it is the same
        std::vector<Block> want = g_doc.blocks;
        std::wstring first;
        bool ok = OpenPath(saved, true) && !DifferentBlocks(want, g_doc.blocks, first);
        Check(ok, what + L": opens the same " + first);
    };
    auto has = [](const std::string& s, std::initializer_list<const char*> parts) {
        for (const char* p : parts) if (s.find(p) == std::string::npos) return false;
        return true;
    };

    // a cell changed, and a new paragraph above the table in the same visit
    open(L"Left");
    Type(L" EDITED");
    SetCaret((LONG)EditorText().find(L"Another table"));
    Type(L"New line\r");
    std::string t = TableWith(save(), "Merged heading");
    Check(has(t, {"Left EDITED"}) && has(RowWith(t, "Merged heading"), {"<w:tblHeader/>", "<w:gridSpan w:val=\"2\"/>", "w:fill=\"FFCC00\"", "w:w=\"9016\""}) &&
              CountOf(t, "<w:tc>") == 3, L"a cell edited: the merged heading, its shading and the repeated heading row stay");
    reads(L"a cell edited");

    // text in the merged cell itself, and cells merged down
    open(L"Wide");
    Type(L" EDITED");
    SetCaret((LONG)(EditorText().find(L"Three") + 5));
    Type(L" EDITED");
    t = TableWith(save(), "Wide EDITED");
    Check(has(RowWith(t, "Wide EDITED"), {"<w:gridSpan w:val=\"2\"/>"}) && has(t, {"<w:vMerge w:val=\"restart\"/>", "<w:vMerge/>", "<w:cantSplit/>",
              "w:fill=\"00CCFF\"", "Three EDITED", "<w:gridCol w:w=\"3006\"/>"}) && CountOf(t, "<w:tc>") == 8 && CountOf(t, "<w:keepNext/>") == 8,
          L"cells merged across and down stay, with the details of their paragraphs");
    reads(L"merged cells edited");

    // text put where Word would hide it: beside a merged cell, and under one. The caret does not
    // stop there, so the editor's messages are off for a moment.
    auto typeHidden = [&](LONG at, const wchar_t* s) {
        LRESULT mask = SendMessageW(g_edit, EM_SETEVENTMASK, 0, 0);
        SetCaret(at);
        Type(s);
        SendMessageW(g_edit, EM_SETEVENTMASK, 0, mask);
        SendMessageW(g_edit, EM_SETMODIFY, TRUE, 0);
    };
    open(L"Four");
    size_t four = EditorText().find(L"Four");
    typeHidden((LONG)four - 1, L"under");  // the empty cell under "Tall"
    t = TableWith(save(), "Tall");
    Check(has(t, {">under<", "<w:vMerge w:val=\"restart\"/>"}) && !has(t, {"<w:vMerge/>"}), L"text typed in a cell merged with the one above is not hidden");
    reads(L"typed under a merged cell");
    open(L"Merged heading");
    typeHidden(Caret() + 1, L"beside");  // the empty cell the editor shows beside it
    t = TableWith(save(), "Merged heading");
    Check(has(t, {">beside<"}) && !has(t, {"<w:gridSpan"}) && CountOf(t, "<w:tc>") == 4, L"text typed beside a merged cell gets its own cell");
    reads(L"typed beside a merged cell");

    // a new row at the end (Tab in the last cell)
    open(L"Five");
    size_t rows = 0;
    SendMessageW(g_edit, WM_KEYDOWN, VK_TAB, 0);
    SendMessageW(g_edit, WM_CHAR, VK_TAB, 0);
    CommitPage();
    for (auto& b : g_doc.blocks) if (b.isTable && b.First().Text() == L"Wide") rows = b.t.rows.size();
    t = TableWith(save(), "Wide");
    Check(rows == 4 && has(t, {"<w:gridSpan w:val=\"2\"/>", "<w:vMerge w:val=\"restart\"/>", "<w:vMerge/>"}) && CountOf(t, "<w:tc>") == 11,
          L"a new row (rows " + std::to_wstring(rows) + L") leaves the merged cells");
    reads(L"a new row");

    // changes to the whole document
    open(L"Left");
    g_testInputs = {L"Four", L"FOUR"};
    HandleCommand(IDM_EDIT_REPLACE);
    t = TableWith(save(), "Wide");
    Check(has(t, {"FOUR", "<w:gridSpan w:val=\"2\"/>", "<w:vMerge/>"}), L"replace all leaves the merged cells");
    open(L"Left");
    SelectAllAs(L"all");
    HandleCommand(IDM_EDIT_COPY);
    ResetDocument();
    HandleCommand(IDM_EDIT_PASTE);
    t = TableWith(save(), "Wide");
    Check(has(t, {"<w:gridSpan w:val=\"2\"/>", "<w:vMerge/>", "<w:gridCol w:w=\"3006\"/>"}), L"pasting all pages in a new document keeps merged cells");
    SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
    g_doc.modified = false;
}

// Where the text of a cell of the first table on the page starts (row and column from 1).
static LONG CellPlace(int row, int col, bool end = false) {
    std::wstring t = EditorText();
    size_t q = t.find((wchar_t)0xFFF9);
    for (int r = 1; r < row && q != std::wstring::npos; ++r) q = t.find((wchar_t)0xFFF9, q + 1);
    if (q == std::wstring::npos) return -1;
    q += 2;
    for (int c = 1; c < col; ++c) q = t.find((wchar_t)7, q) + 1;
    return (LONG)(end ? t.find((wchar_t)7, q) : q);
}

static void TestMergeCells(const std::wstring& dir) {
    Log(L"== Merging table cells");
    std::wstring file = dir + L"\\merged_cells.docx";
    auto make = [&]() {  // 3 rows of 4 cells: a1 ... c4
        SendMessageW(g_edit, EM_SETMODIFY, FALSE, 0);
        ResetDocument();
        Type(L"Before\r");
        g_testInputs = {L"3x4"};
        HandleCommand(IDM_INS_TABLE);
        for (int r = 1; r <= 3; ++r)
            for (int c = 1; c <= 4; ++c) {
                SetCaret(CellPlace(r, c));
                Type(std::wstring(1, (wchar_t)(L'a' + r - 1)) + (wchar_t)(L'0' + c));
            }
        CommitPage();
    };
    auto table = [&]() -> const Table& {
        static const Table none;
        CommitPage();
        for (auto& b : g_doc.blocks) if (b.isTable) return b.t;
        return none;
    };
    auto merge = [&](int row, int col, const wchar_t* answer) {
        SetCaret(CellPlace(row, col));
        g_testInputs = {answer};
        g_lastSpoken.clear();
        HandleCommand(IDM_FMT_MERGE);
        return g_lastSpoken;
    };
    auto save = [&]() {
        std::string x;
        zipx::Reader z;
        if (!SaveTo(file) || !z.Open(file) || !z.Read("word/document.xml", x)) return std::string();
        return TableWith(x, "a1");
    };
    auto key = [](WPARAM k) {
        g_lastSpoken.clear();
        SendMessageW(g_edit, WM_KEYDOWN, k, 0);
        if (k == VK_TAB) SendMessageW(g_edit, WM_CHAR, k, 0);
        return g_lastSpoken;
    };
    auto command = [](int id) { g_lastSpoken.clear(); HandleCommand(id); return g_lastSpoken; };
    auto is = [](const std::wstring& got, const wchar_t* want, const wchar_t* what) {
        Check(got == want, std::wstring(what) + L": " + got);
    };
    auto at = [](int r, int c) { return Caret() == CellPlace(r, c); };

    make();
    Check(table().rows.size() == 3 && table().Columns() == 4, L"a table of 3 rows and 4 columns");
    is(merge(1, 1, L"2,1"), L"Merged. Row 1, columns 1 to 2. a1 a2", L"merged across");
    is(merge(2, 1, L"1,2"), L"Merged. Rows 2 to 3, column 1. b1 c1", L"merged down");
    is(merge(2, 3, L"2,2"), L"Merged. Rows 2 to 3, columns 3 to 4. b3 b4 c3 c4", L"merged across and down");
    Check(at(2, 3), L"the caret is in the merged cell");
    std::string t = save();
    std::string row = RowWith(t, "a1");
    Check(CountOf(row, "<w:tc>") == 3 && CountOf(row, "<w:gridSpan w:val=\"2\"/>") == 1 && row.find(">a2<") != std::string::npos,
          L"saved across: one cell of two columns with both texts");
    Check(CountOf(t, "<w:vMerge w:val=\"restart\"/>") == 2 && CountOf(t, "<w:vMerge/>") == 2 && CountOf(t, "<w:tc>") == 9 &&
              CountOf(t, "<w:gridCol ") == 4 && CountOf(t, "<w:gridSpan w:val=\"2\"/>") == 3, L"saved down: cells merged with the one above");
    std::vector<Block> want = g_doc.blocks;
    auto regions = AllRegions(table());
    std::wstring first;
    bool same = OpenPath(file, true) && !DifferentBlocks(want, g_doc.blocks, first);
    Check(same && AllRegions(table()) == regions, L"opens the same, with the same merged cells " + first);

    // moving: a merged cell is one stop
    SetCaret(CellPlace(1, 1));
    is(command(IDM_NAV_WHERE), L"Page 1 of 1. Line 2. Table, 3 rows, 4 columns. Row 1, columns 1 to 2.", L"where am I");
    is(command(IDM_NAV_CELLRIGHT), L"Column 3, a3", L"right from a merged cell");
    is(command(IDM_NAV_CELLLEFT), L"Columns 1 to 2, a1 a2", L"left into it");
    is(command(IDM_NAV_CELLDOWN), L"Rows 2 to 3, column 1, b1 c1", L"down into cells merged down");
    is(command(IDM_NAV_CELLRIGHT), L"Row 2, column 2, b2", L"right from them");
    is(command(IDM_NAV_CELLDOWN), L"Row 3, c2", L"down beside them");
    is(command(IDM_NAV_CELLLEFT), L"Rows 2 to 3, column 1, b1 c1", L"left into them from the lower row");
    is(command(IDM_NAV_CELLDOWN), L"Last row.", L"down from the last row");
    SetCaret(CellPlace(1, 1, true));
    is(key(VK_RIGHT), L"Column 3, a3", L"Right arrow at the end of a merged cell");
    is(key(VK_LEFT), L"blank", L"Left arrow back to its end");
    Check(Caret() == CellPlace(1, 1, true), L"the caret is at the end of the merged cell");
    SetCaret(CellPlace(1, 1));
    is(key(VK_DOWN), L"Rows 2 to 3, column 1, b1 c1", L"Down arrow");
    key(VK_DOWN);
    Check(Caret() > CellPlace(3, 4), L"Down arrow leaves the table under a merged cell: " + g_lastSpoken);
    SetCaret(CellPlace(1, 2));  // a cell that is not shown, as with the mouse
    Check(at(1, 1), L"a click beside a merged cell goes into it: " + g_lastSpoken);
    SetCaret(CellPlace(1, 1));
    is(key(VK_TAB), L"Column 3, a3", L"Tab from a merged cell");
    is(command(IDM_NAV_CELLDOWN), L"Rows 2 to 3, columns 3 to 4, b3 b4 c3 c4", L"down into a cell merged both ways");

    // editing inside merged cells
    SetCaret(CellPlace(2, 3));
    Type(L"new ");
    t = save();
    Check(t.find(">new b3<") != std::string::npos && CountOf(t, "<w:tc>") == 9 && CountOf(t, "<w:vMerge/>") == 2, L"text typed in a merged cell");
    SetCaret(CellPlace(3, 2));  // the last cell that is shown
    key(VK_TAB);
    CommitPage();
    t = save();
    Check(table().rows.size() == 4 && CountOf(t, "<w:vMerge/>") == 2 && CountOf(t, "<w:tc>") == 13, L"Tab in the last cell adds a row, the merged cells stay");

    // splitting, and other sizes
    SetCaret(CellPlace(1, 1));
    is(command(IDM_FMT_SPLIT), L"Split into 2 cells. Row 1, column 1. a1 a2", L"split");
    is(command(IDM_FMT_SPLIT), L"This cell is not merged.", L"split a single cell");
    is(merge(2, 3, L"1,2"), L"Merged. Rows 2 to 3, column 3. new b3 b4 c3 c4", L"a merged cell made smaller");
    is(merge(2, 3, L"1,1"), L"Split into 2 cells. Row 2, column 3. new b3 b4 c3 c4", L"one row and one column splits it");
    t = save();
    Check(CountOf(t, "<w:tc>") == 16 && CountOf(t, "<w:gridSpan") == 0 && CountOf(t, "<w:vMerge/>") == 1, L"split cells are saved as cells");

    // undo
    make();
    merge(1, 1, L"2,1");
    merge(1, 1, L"3,2");
    is(command(IDM_EDIT_UNDO), L"Merge undone.", L"Ctrl+Z after a merge");
    CellRegion g = RegionAt(table(), 0, 0);
    Check(g.c2 == 1 && g.r2 == 0 && table().rows[1][1][0].Text() == L"b2", L"the merge before it is back, with the text of the cells");
    command(IDM_EDIT_UNDO);
    Check(!RegionAt(table(), 0, 0).Merged() && table().rows[0][1][0].Text() == L"a2", L"Ctrl+Z again: the first merge");

    // what the dialog starts with, what it leaves alone, and merged cells in the way
    make();
    auto mergeSelected = [&](LONG a, LONG b) {
        CHARRANGE sel{a, b};
        SendMessageW(g_edit, EM_EXSETSEL, 0, (LPARAM)&sel);
        SendMessageW(g_edit, EM_EXGETSEL, 0, (LPARAM)&sel);
        Log(L"  selected " + std::to_wstring(a) + L" to " + std::to_wstring(b) + L", the editor has " + std::to_wstring(sel.cpMin) +
            L" to " + std::to_wstring(sel.cpMax));
        g_testInputs = {L"as it is"};
        return command(IDM_FMT_MERGE);
    };
    // the editor takes whole rows when the selection goes over more than one row
    is(mergeSelected(CellPlace(1, 2), CellPlace(2, 3, true)), L"Merged. Rows 1 to 2, columns 1 to 4. a1 a2 a3 a4 b1 b2 b3 b4", L"selected rows are merged");
    make();
    is(mergeSelected(CellPlace(1, 2), CellPlace(1, 3, true)), L"Merged. Row 1, columns 2 to 3. a2 a3", L"selected cells of a row are merged");
    is(merge(1, 2, L"2,2"), L"Merged. Rows 1 to 2, columns 2 to 3. a2 a3 b2 b3", L"a merged cell made larger");
    is(merge(1, 1, L"2,1"), L"Merged. Rows 1 to 2, columns 1 to 3. a1 a2 a3 b2 b3 b1", L"a merged cell in the way is taken in whole");
    int modified = g_doc.modified;
    g_doc.modified = false;
    is(merge(1, 1, L"as it is"), L"Nothing changed.", L"OK without a change");
    SetCaret(CellPlace(1, 1));
    g_testInputs.clear();
    command(IDM_FMT_MERGE);
    Check(!g_doc.modified && modified, L"Cancel changes nothing");
    SetCaret(CellPlace(3, 4));
    is(command(IDM_FMT_MERGE), L"There is no cell to the right or below to merge with.", L"the last cell");
    SetCaret(0);
    is(command(IDM_FMT_MERGE), L"Not in a table. Alt+Shift+T goes to the next table.", L"outside a table");

    // rich text for other programs
    std::wstring rtf = dir + L"\\merged_cells.rtf";
    Check(SaveTo(rtf) && FileHas(rtf, "\\clvmgf") && FileHas(rtf, "\\clvmrg"), L"an RTF file has the merged cells");
    Check(OpenPath(rtf, true) && PageText(0).find(L"a1") != std::wstring::npos && PageText(0).find(L"c4") != std::wstring::npos, L"and opens");

    // a table of a Word file with its own merged cells
    std::wstring word = dir + L"\\word_sample.docx";
    if (GetFileAttributesW(word.c_str()) != INVALID_FILE_ATTRIBUTES) {
        OpenPath(word, true);
        for (int pg = 0; pg < g_doc.PageCount(); ++pg) if (PageText(pg).find(L"Wide") != std::wstring::npos) { ShowPage(pg, 0, 0); break; }
        SetCaret((LONG)EditorText().find(L"Two"));
        g_testInputs = {L"1,2"};
        is(command(IDM_FMT_MERGE), L"Merged. Rows 2 to 3, column 2. Two Four", L"cells of a Word table");
        std::string x;
        zipx::Reader z;
        if (SaveTo(file) && z.Open(file)) z.Read("word/document.xml", x);
        t = TableWith(x, "Wide");
        Check(CountOf(t, "<w:vMerge/>") == 2 && CountOf(t, "<w:gridSpan w:val=\"2\"/>") == 1 && t.find("<w:cantSplit/>") != std::string::npos &&
                  t.find("w:fill=\"00CCFF\"") != std::string::npos, L"its own merged cells and shading stay");
    }

    // Word often keeps columns that no cell uses, or edges that differ by a hair between rows
    Table u;
    u.tblGrid = "<w:tblGrid><w:gridCol w:w=\"3000\"/><w:gridCol w:w=\"40\"/><w:gridCol w:w=\"1000\"/><w:gridCol w:w=\"2000\"/></w:tblGrid>";
    auto tc = [](int n) { return "<w:tcPr><w:gridSpan w:val=\"" + std::to_string(n) + "\"/></w:tcPr>"; };
    u.rows.assign(2, std::vector<std::vector<Para>>(2, std::vector<Para>(1)));
    u.props.resize(2);
    u.props[0].tc = {tc(1), tc(3)};
    u.props[1].tc = {tc(2), tc(2)};
    NormalizeGrid(u);
    Check(u.Columns() == 2 && u.rows[0].size() == 2 && u.rows[1].size() == 2, L"uneven edges of a Word table: " + std::to_wstring(u.Columns()) + L" columns");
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
            LONG li = (LONG)EditLineIndex(g_edit, ln);
            LONG ll = (LONG)EditLineLength(g_edit, li);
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
    SetCaret((LONG)EditLineIndex(g_edit, lines - 1));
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
    Type(L"Added by Accessible Office. ");
    g_testInputs = {L"A footnote added by Accessible Office."};
    HandleCommand(IDM_INS_FOOTNOTE);
    Check(SaveTo(dir + L"\\word_sample_saved.docx"), L"saved the Word document with a new footnote");
}

static void Sweep(const wchar_t* state, std::function<void()> setup) {
    static const int ids[] = {
        IDM_FILE_NEW, IDM_FILE_OPEN, IDM_FILE_SAVEAS, IDM_FILE_PAGESETUP, IDM_EDIT_UNDO, IDM_EDIT_REDO, IDM_EDIT_SELALL,
        IDM_EDIT_FIND, IDM_EDIT_FINDNEXT, IDM_EDIT_FINDPREV, IDM_EDIT_REPLACE, IDM_EDIT_GOTOLINE, IDM_VIEW_STATUS,
        IDM_VIEW_STATUS, IDM_VIEW_ZOOMIN, IDM_VIEW_ZOOMOUT, IDM_VIEW_ZOOMRESET, IDM_INS_FOOTNOTE, IDM_INS_ENDNOTE,
        IDM_INS_CHART, IDM_INS_TABLE, IDM_INS_LINK, IDM_INS_DATETIME, IDM_INS_TOC, IDM_FMT_FONT, IDM_FMT_BOLD,
        IDM_FMT_ITALIC, IDM_FMT_UNDERLINE, IDM_FMT_STRIKE, IDM_FMT_LARGER, IDM_FMT_SMALLER, IDM_FMT_PLUS1, IDM_FMT_MINUS1, IDM_FMT_MERGE, IDM_FMT_SPLIT, IDM_FMT_SUPER, IDM_FMT_SUB, IDM_FMT_NORMAL, IDM_FMT_H1,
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
    Sweep(L"all pages of a small document selected", [&] { OpenPath(small, true); ShowPage(0, 3, 0); SelectAllAs(L"all"); });
    Sweep(L"the last page of a small document", [&] { OpenPath(small, true); ShowPage(g_doc.PageCount() - 1, -1, 0); });
    OpenPath(big, true);
    Sweep(L"the middle of the big document", [&] {
        if (g_doc.path != big || g_doc.PageCount() < 1000) OpenPath(big, true);
        ShowPage(777, 10, 0);
    });
}

void TestExtras(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // extratest.cpp
extern std::wstring g_editorWhy;
int RunSelfTest(const std::wstring& logPath, const std::wstring& workDir) {
    g_log = _wfopen(logPath.c_str(), L"w");
    if (!g_log) return 2;
    Log(L"Accessible Office " APP_VERSION_W L" self-test");
    Log(IsOwnEditor(g_edit) ? L"Page editor: Doc's own. " + g_editorWhy : std::wstring(L"Page editor: Windows' Rich Edit"));
    ULONGLONG t0 = Now();
    if (getenv("ONLYEDGE")) { void TestEdges(const std::wstring&, void (*)(bool, const std::wstring&)); TestEdges(workDir, Check); fclose(g_log); return 0; }
    TestZip();
    TestShortcuts();
    TestLetters();
    TestSort();
    TestAnnouncements();
    TestReading(workDir);
    TestAsked(workDir);
    TestApart(workDir);
    TestOldFolder(workDir);
    TestWorkbooks(workDir, Check);
    TestSlides(workDir, Check);
    TestPdf(workDir, Check);
    TestNewDocument(workDir);
    TestBigDocument(workDir);
    TestWordSample(workDir);
    TestSelectAll(workDir);
    TestTableEdit(workDir);
    TestMergeCells(workDir);
    TestCommands(workDir);
    Log(L"== Comments, pictures, charts, .csv, printing");
    TestExtras(workDir, Check);
    Log(L"== Done in " + std::to_wstring(Now() - t0) + L" ms: " + std::to_wstring(g_pass) + L" passed, " +
        std::to_wstring(g_fail) + L" failed");
    fclose(g_log);
    return g_fail ? 1 : 0;
}
