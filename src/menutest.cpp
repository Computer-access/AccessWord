// Self-test of the menu of the Applications key: what is in it at each place, and what an item does.
#include <windows.h>

#include "app.h"
#include "context.h"
#include "pdfres.h"
#include "pdfui.h"
#include "quick.h"
#include "quickres.h"
#include "resource.h"
#include "sheetres.h"
#include "sheetui.h"
#include "slideres.h"
#include "slideui.h"

static void (*Check)(bool, const std::wstring&);
static std::wstring Asked(HWND box, int pick = 0, UINT m = WM_KEYUP, WPARAM w = VK_APPS, LPARAM l = 0) {
    g_contextPick = pick;
    g_contextShown.clear();
    g_lastSpoken.clear();
    SendMessageW(box, m, w, l);
    std::wstring s = L"|";
    for (auto t : g_contextShown) {
        t = t.substr(0, t.find(L'\t'));
        for (wchar_t c : t) if (c != L'&') s += c;
        s += L"|";
    }
    return s;
}
// has: words that are there, separated by |; not: words that are not
static void Menu(const std::wstring& got, const std::wstring& has, const std::wstring& no, const std::wstring& what) {
    std::wstring bad;
    auto each = [](const std::wstring& s, auto f) { size_t p = 0; while (p < s.size()) { size_t e = std::min(s.find(L'|', p), s.size()); f(s.substr(p, e - p)); p = e + 1; } };
    each(has, [&](const std::wstring& x) { if (got.find(L"|" + x + L"|") == std::wstring::npos) bad += L" without \"" + x + L"\""; });
    each(no, [&](const std::wstring& x) { if (got.find(L"|" + x + L"|") != std::wstring::npos) bad += L" with \"" + x + L"\""; });
    if (got.find(L"?") != std::wstring::npos) bad += L" an item without words";
    Check(bad.empty() && got.size() > 1, L"menu " + what + bad + (bad.empty() ? L"" : L": " + got));
}
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static void InDoc(const std::wstring& dir) {
    ResetDocument();
    PutOnClipboard(g_main, L"clip");
    SendMessageW(g_edit, EM_REPLACESEL, FALSE, (LPARAM)L"Helo world and more\rsecond");
    SetCaret(2);
    std::wstring s = Asked(g_edit);
    Menu(s, L"Hello|Help|Add \"Helo\" to the Dictionary|Paste|Select All...|Paragraph > Heading 1|Comment...|Where Am I|Find a Command...", L"Cut|Copy|Open the Link|Merge Table Cells...", L"on a misspelled word");
    Check(s.find(L"|Hello|") == 0, L"the right spelling comes first");
    Asked(g_edit, CX_BETTER);
    Check(GetWindowTextLengthW(g_edit) > 0 && g_lastSpoken == L"Changed to Hello", L"the word is changed: " + g_lastSpoken);
    SetCaret(2);
    Menu(Asked(g_edit), L"Paste", L"Hello|Help", L"on a right word");
    SendMessageW(g_edit, EM_SETSEL, 6, 11);
    Menu(Asked(g_edit), L"Cut|Copy|Bold|Font...|Hyperlink...", L"", L"on selected text");
    Asked(g_edit, IDM_FMT_BOLD);
    Check(g_lastSpoken.find(L"bold") != std::wstring::npos, L"an item does its command: " + g_lastSpoken);
    Menu(Asked(g_edit, 0, WM_CONTEXTMENU, (WPARAM)g_edit, -1), L"Cut", L"", L"asked for by another program");
    // the mouse: on the selection it stays, elsewhere the cursor goes there
    Menu(Asked(g_edit, 0, WM_RBUTTONUP, 0, MAKELPARAM(3, 300)), L"Paste", L"Cut", L"with the mouse away from the selection");
    SetCaret(8);
    HandleCommand(IDM_FMT_H1 + 1);
    Asked(g_edit);
    SetCaret(3);
    g_testInputs = {L"A note."};
    HandleCommand(IDM_INS_FOOTNOTE);
    s = Asked(g_edit);
    Menu(s, L"Read the Footnote|Edit the Footnote...|Delete the Footnote", L"Chart Data...", L"on a footnote");
    Asked(g_edit, IDM_REF_READ);
    Check(g_lastSpoken.find(L"A note.") != std::wstring::npos, L"and it reads the note: " + g_lastSpoken);
    Asked(g_edit, IDM_REF_DELETE);
    Check(g_lastSpoken.find(L"removed") != std::wstring::npos, L"and deletes it: " + g_lastSpoken);
    Menu(Asked(g_edit), L"Paste", L"Read the Footnote", L"after that");
    SetCaret(-1);
    g_testInputs = {L"our site", L"https://example.org/a"};
    HandleCommand(IDM_INS_LINK);
    SetCaret(Caret() - 3);
    Menu(Asked(g_edit), L"Open the Link|Copy the Address of the Link", L"", L"on a link");
    Asked(g_edit, IDM_REF_OPENLINK);
    Check(g_lastSpoken == L"open https://example.org/a", L"the link opens: " + g_lastSpoken);
    HandleCommand(IDM_EDIT_SELALL);
    g_testInputs.clear();
    if (There(dir + L"\\word_sample.docx") && OpenPath(dir + L"\\word_sample.docx", true)) {
        HandleCommand(IDM_NAV_NEXTTABLE);
        Menu(Asked(g_edit), L"Table > Merge Table Cells...|Table > Split Merged Cell|Table > Insert Row Below|Table > Delete Column|Paragraph > Center", L"Paragraph > Heading 1", L"in a table");
    }
    ResetDocument();
}
static void InSheet(const std::wstring& dir) {
    if (!There(dir + L"\\excel_sample.xlsx") || !OpenPath(dir + L"\\excel_sample.xlsx", true) || !WorkbookOpen()) return;
    auto go = [](const wchar_t* c) { g_testInputs = {c}; SheetCommand(IDX_GOTO); };
    go(L"C2");
    Menu(Asked(g_grid), L"Cut|Copy|Paste|Clear|Edit Cell|Choose a Formula...|Comment...|Rows or Columns...|Number Format...|Format > Bold|This Sheet > Rename This Sheet...|All About This Cell...", L"Open the Link of This Cell|Delete Comment|Merge Cells", L"on a cell");
    go(L"C4");
    Menu(Asked(g_grid), L"Edit the Comment...|Delete Comment", L"", L"on a cell with a comment");
    go(L"A7");
    Menu(Asked(g_grid), L"Open the Link of This Cell", L"", L"on a cell with a link");
    Asked(g_grid, IDX_OPENLINK);
    Check(g_lastSpoken.find(L"open https://example.org/list") != std::wstring::npos, L"the link of the cell opens: " + g_lastSpoken);
    go(L"A2:B4");
    Menu(Asked(g_grid), L"Merge Cells|Sum|Chart of the Selected Cells...", L"Edit Cell", L"on several cells");
    SheetCommand(IDX_SELROW);
    Menu(Asked(g_grid), L"Rows Above|Delete Rows", L"Columns to the Left|Rows or Columns...", L"on whole rows");
    go(L"A2");
    SheetCommand(IDX_SELCOL);
    Menu(Asked(g_grid), L"Columns to the Left|Delete Columns|Column Width...", L"Rows Above", L"on whole columns");
    go(L"B2");
    SheetCommand(IDX_EDITCELL);
    SendMessageW(SheetEditBox(), EM_SETSEL, 0, -1);
    Menu(Asked(SheetEditBox()), L"Cut|Copy|Paste|Choose a Formula...", L"Delete Rows", L"while a cell is written");
    SendMessageW(SheetEditBox(), WM_KEYDOWN, VK_ESCAPE, 0);
    g_testInputs.clear();
    CloseWorkbookWindow();
}
static void InSlide(const std::wstring& dir) {
    if (!There(dir + L"\\powerpoint_sample.pptx") || !OpenPath(dir + L"\\powerpoint_sample.pptx", true) || !DeckOpen()) return;
    SetFocus(g_slideList);
    Menu(Asked(g_slideList), L"New Slide|Duplicate Slide|Delete Slide|Hide in the Slide Show|From This Slide|Record Narration...|Make a Video...", L"Edit Text", L"on a slide");
    GoToObject(1, 1);
    SetFocus(g_objList);
    Menu(Asked(g_objList), L"Edit Text|Description...|Place and Size...|Duplicate Object|Delete|Text > Bold|About This...", L"Chart Data...|New Slide", L"on a text");
    GoToObject(3, 1);
    SetFocus(g_objList);
    Menu(Asked(g_objList), L"Chart Data...", L"Edit Text", L"on a chart");
    GoToObject(1, 1);
    GoToText();
    SendMessageW(g_slideText, EM_SETSEL, 0, 5);
    Menu(Asked(g_slideText), L"Cut|Copy|Select All|Bold|Color...|Link...|Paragraph > Bullets", L"Row Above", L"in the text of a slide");
    SendMessageW(g_slideText, EM_SETSEL, 17, 17);
    Menu(Asked(g_slideText), L"Change the Link...", L"Cut", L"on a link of a slide");
    GoToObject(2, 1);
    GoToText();
    Menu(Asked(g_slideText), L"Table > Row Above|Table > Delete Column", L"", L"in a cell of a slide");
    CloseDeckWindow();
}
static void InPdf(const std::wstring& dir) {
    if (!There(dir + L"\\pdf_journal.pdf") || !OpenPath(dir + L"\\pdf_journal.pdf", true) || !PdfOpen()) return;
    SendMessageW(g_pdfText, EM_SETSEL, 0, 0);
    Menu(Asked(g_pdfText), L"Select All|Find...|Go to Page...|Contents and Lists...|Go to the Next > Next Heading|Edit the Text in Doc|Find a Command...", L"Copy|Follow the Link", L"in a PDF");
    SendMessageW(g_pdfText, EM_SETSEL, 0, 5);
    Menu(Asked(g_pdfText), L"Copy", L"", L"on selected text of a PDF");
    PdfCommand(IDV_NEXTLINK);
    Menu(Asked(g_pdfText), L"Follow the Link|Copy the Address of the Link", L"", L"on a link of a PDF");
    ClosePdfWindow();
}

void TestMenus(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    g_spellTest = [](const std::wstring& w, std::vector<std::wstring>& v) { if (w != L"Helo") return false; v = {L"Hello", L"Help"}; return true; };
    InDoc(dir);
    InSheet(dir);
    InSlide(dir);
    InPdf(dir);
    g_spellTest = nullptr;
}
