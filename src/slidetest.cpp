// Self-test of PowerPoint presentations: opens the sample, works in the real window, saves and opens again.

#include "slideui.h"

#include <random>
#include <algorithm>

#include "app.h"
#include "quickres.h"
#include "slidedraw.h"
#include "slideres.h"
#include "xml.h"
#include "zip.h"

using namespace pp;

static void (*Check)(bool, const std::wstring&);

static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) {
    Check(got == want, what + (got == want ? L": " + got : L": expected \"" + want + L"\", got \"" + got + L"\""));
}
static void Has(const std::wstring& got, const std::wstring& part, const std::wstring& what) {
    Check(got.find(part) != std::wstring::npos, what + (got.find(part) != std::wstring::npos ? L": " + got : L": \"" + part + L"\" is not in \"" + got + L"\""));
}
static void Keys(bool ctrl, bool shift) {
    BYTE k[256] = {};
    if (ctrl) k[VK_CONTROL] = 0x80;
    if (shift) k[VK_SHIFT] = 0x80;
    SetKeyboardState(k);
}
static void Key(int vk, bool ctrl = false, bool shift = false) {
    Keys(ctrl, shift);
    HWND h = GetFocus();
    g_lastSpoken.clear();
    SendMessageW(h, WM_KEYDOWN, vk, 0);
    if (!ctrl && (vk == VK_RETURN || vk == VK_BACK)) SendMessageW(h, WM_CHAR, vk, 0);
    Keys(false, false);
}
static void Type(const std::wstring& s) { for (wchar_t c : s) SendMessageW(g_slideText, WM_CHAR, c == L'\n' ? L'\r' : c, 0); }
static std::wstring Heard(int id) { g_lastSpoken.clear(); SlideCommand(id); return g_lastSpoken; }
static std::wstring Now() { TextAt a{SlideNow(), ObjectNow()}; return g_deck.Text(a); }
static std::wstring InBox() { int n = GetWindowTextLengthW(g_slideText); std::wstring s(n + 1, L'\0'); GetWindowTextW(g_slideText, &s[0], n + 1); s.resize(n); return s; }
static void Sel(int a, int b) { SendMessageW(g_slideText, EM_SETSEL, a, b); }
static std::wstring Item(HWND list, int i) { std::wstring s(SendMessageW(list, LB_GETTEXTLEN, i, 0) + 1, L'\0'); SendMessageW(list, LB_GETTEXT, i, (LPARAM)&s[0]); s.pop_back(); return s; }
static std::vector<std::wstring> Words() {  // everything there is to read, for comparing two files
    std::vector<std::wstring> v;
    for (int s = 0; s < g_deck.Count(); ++s) {
        v.push_back(g_deck.LayoutName(s) + L"|" + g_deck.Section(s) + L"|" + g_deck.Transition(s) + L"|" + std::to_wstring(g_deck.Animations(s)) + (g_deck.Hidden(s) ? L"|hidden" : L""));
        for (auto& o : g_deck.Objects(s)) v.push_back(g_deck.ObjWords(s, o));
        v.push_back(g_deck.Notes(s));
    }
    return v;
}
static bool SavePicture(const std::wstring& path, int s, int w, int h, int& colors) {  // a .bmp of a slide
    HDC dc0 = GetDC(nullptr), dc = CreateCompatibleDC(dc0);
    BITMAPINFO b{};
    b.bmiHeader.biSize = sizeof(b.bmiHeader);
    b.bmiHeader.biWidth = w;
    b.bmiHeader.biHeight = h;
    b.bmiHeader.biPlanes = 1;
    b.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bm = CreateDIBSection(dc, &b, DIB_RGB_COLORS, &bits, nullptr, 0), old = (HBITMAP)SelectObject(dc, bm);
    RECT rc{0, 0, w, h};
    DrawSlide(dc, rc, g_deck, s);
    GdiFlush();
    std::set<DWORD> seen;
    for (int i = 0; i < w * h && seen.size() < 500; ++i) seen.insert(((DWORD*)bits)[i] & 0xFFFFFF);
    colors = (int)seen.size();
    BITMAPFILEHEADER f{};
    f.bfType = 0x4D42;
    f.bfOffBits = sizeof(f) + sizeof(b.bmiHeader);
    f.bfSize = f.bfOffBits + w * h * 4;
    HANDLE o = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD n;
    bool ok = o != INVALID_HANDLE_VALUE && WriteFile(o, &f, sizeof(f), &n, nullptr) && WriteFile(o, &b.bmiHeader, sizeof(b.bmiHeader), &n, nullptr) && WriteFile(o, bits, w * h * 4, &n, nullptr);
    if (o != INVALID_HANDLE_VALUE) CloseHandle(o);
    SelectObject(dc, old);
    DeleteObject(bm);
    DeleteDC(dc);
    ReleaseDC(nullptr, dc0);
    return ok;
}

// Two commands with the same shortcut, or a menu that promises another shortcut than there is
static void TestKeys() {
    HACCEL a = LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_SLIDEACCEL));
    ACCEL k[200];
    int n = CopyAcceleratorTableW(a, k, 200);
    std::set<int> seen, ids;
    bool twice = false;
    for (int i = 0; i < n; ++i) { if (!seen.insert((k[i].fVirt & (FSHIFT | FCONTROL | FALT)) << 16 | k[i].key).second) twice = true; ids.insert(k[i].cmd); }
    ACCEL q[50];
    for (int i = CopyAcceleratorTableW(LoadAcceleratorsW(g_inst, MAKEINTRESOURCEW(IDR_QUICKACCEL)), q, 50); i-- > 0;) { if (seen.count((q[i].fVirt & (FSHIFT | FCONTROL | FALT)) << 16 | q[i].key)) twice = true; ids.insert(q[i].cmd); }
    Check(n > 60 && !twice, L"presentation: " + std::to_wstring(n) + L" shortcuts, none twice");
    HMENU m = LoadMenuW(g_inst, MAKEINTRESOURCEW(IDR_SLIDEMENU));
    std::wstring bad;
    std::function<void(HMENU)> look = [&](HMENU x) {
        std::map<wchar_t, int> letters;
        for (int i = 0; i < GetMenuItemCount(x); ++i) {
            wchar_t t[200] = L"";
            GetMenuStringW(x, i, t, 200, MF_BYPOSITION);
            std::wstring s = t;
            size_t p = s.find(L'&');
            if (!s.empty() && p != std::wstring::npos && letters[(wchar_t)towlower(s[p + 1])]++) bad += s + L"; ";
            if (HMENU sub = GetSubMenu(x, i)) { look(sub); continue; }
            size_t tab = s.find(L'\t');
            std::wstring key = tab == std::wstring::npos ? L"" : s.substr(tab + 1);
            if (!key.empty() && key != L"Delete" && key != L"Tab" && key != L"Shift+Tab" && !ids.count(GetMenuItemID(x, i))) bad += s + L"; ";
        }
    };
    look(m);
    Check(bad.empty(), L"presentation: menu letters and shortcuts " + (bad.empty() ? L"are right" : bad));
    DestroyMenu(m);
}

static void TestSample(const std::wstring& dir) {
    std::wstring file = dir + L"\\powerpoint_sample.pptx";
    if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) { Check(false, L"powerpoint_sample.pptx is missing: run tests\\make_powerpoint_like.py"); return; }
    Check(OpenPath(file, false) && DeckOpen(), L"presentation opens");
    Has(g_lastSpoken, L"5 slides. 1 comment. Alt+Shift+M lists them. 4 animation effects. In the slide show", L"what is said on opening");
    Is(std::to_wstring(SendMessageW(g_slideList, LB_GETCOUNT, 0, 0)), L"5", L"slides in the list");
    Is(Item(g_slideList, 4), L"5. Parts of an argument, hidden", L"hidden slide in the list");
    Is(Item(g_objList, 0), L"Title: ನ್ಯಾಯಶಾಸ್ತ್ರ & Logic", L"first object");
    Is(Item(g_objList, (int)SendMessageW(g_objList, LB_GETCOUNT, 0, 0) - 1), L"Speaker notes: Welcome everyone. Speak slowly.", L"notes in the list");
    std::vector<std::wstring> all = Words();
    SetFocus(g_slideList);
    Key(VK_DOWN);
    Is(g_lastSpoken, L"2. Four ways of knowing", L"Down in the slides");
    Key(VK_RETURN);
    Is(g_lastSpoken, L"Title: Four ways of knowing", L"Enter to the objects");
    Key(VK_DOWN);
    Is(g_lastSpoken, L"Text, 3 paragraphs: Perception and inference. ಪ್ರತ್ಯಕ್ಷ ಅನುಮಾನ. Comparison and testimony, has a link", L"Down in the objects");
    Key(VK_RETURN);
    Is(InBox(), L"Perception and inference\r\nಪ್ರತ್ಯಕ್ಷ\r\nಅನುಮಾನ\r\nComparison and testimony", L"Enter: the text in the box");
    Sel(0, 0);
    Key(VK_DOWN, true);
    Is(g_lastSpoken, L"Level 2", L"Ctrl+Down to a paragraph of another level");
    Key(VK_UP);
    Is(g_lastSpoken, L"Level 1  bold  Perception not bold  and link  inference out of link", L"Up to a line with a bold word and a link");
    Key(VK_HOME);
    Key(VK_RIGHT, true);
    Is(g_lastSpoken, L"not bold  and", L"Ctrl+Right out of the bold word");
    Key(VK_RIGHT, true);
    Is(g_lastSpoken, L"link  inference", L"Ctrl+Right into the link");
    struct { int from, to; WPARAM key; bool ctrl, shift; int a, b; const wchar_t* what; } moves[] = {
        {0, 0, VK_DOWN, true, true, 0, 26, L"Ctrl+Shift+Down takes a paragraph"}, {-1, 0, VK_DOWN, true, true, 0, 45, L"the next one too"},
        {-1, 0, VK_DOWN, true, true, 0, 69, L"and the last one"}, {-1, 0, VK_DOWN, true, true, 0, 69, L"and stays there"},
        {-1, 0, VK_UP, true, true, 0, 45, L"Ctrl+Shift+Up gives it back"}, {50, 50, VK_UP, true, true, 45, 50, L"Ctrl+Shift+Up to the beginning of the paragraph"},
        {-1, 0, VK_UP, true, true, 26, 50, L"and to the one before"}, {-1, 0, VK_DOWN, true, true, 45, 50, L"and back"},
        {50, 50, VK_DOWN, false, true, 50, 69, L"Shift+Down in the last line"}, {5, 5, VK_UP, false, true, 0, 5, L"Shift+Up in the first line"},
        {3, 3, VK_NEXT, false, false, 45, 45, L"Page Down in a text that is shown as a whole"}, {50, 50, VK_PRIOR, false, false, 0, 0, L"Page Up"},
        {0, 0, VK_NEXT, false, true, 0, 45, L"Shift+Page Down"}, {-1, 0, VK_NEXT, false, true, 0, 69, L"Shift+Page Down in the last line"}, {69, 69, VK_PRIOR, false, true, 0, 69, L"Shift+Page Up"}};
    for (auto& t : moves) {
        if (t.from >= 0) Sel(t.from, t.to);
        Key((int)t.key, t.ctrl, t.shift);
        DWORD x = 0, y = 0;
        SendMessageW(g_slideText, EM_GETSEL, (WPARAM)&x, (LPARAM)&y);
        Is(std::to_wstring(x) + L"-" + std::to_wstring(y), std::to_wstring(t.a) + L"-" + std::to_wstring(t.b), std::wstring(L"keys in a text: ") + t.what);
    }
    Sel(0, 0);
    Key(VK_DOWN, true);
    Has(Heard(IDP_WHERE), L"Slide 2 of 5, section Start, Four ways of knowing. Object 2 of 3, Text. Paragraph 2 of 3, level 2, bullet.", L"where am I");
    Has(Heard(IDP_DETAILS), L"level 2, bullet", L"F8 in the text");
    Is(Heard(IDP_NEXTSLIDE), L"Slide 3, Marks. Title: Marks", L"Ctrl+Page Down");
    SetFocus(g_objList);
    Key(VK_DOWN);
    Is(g_lastSpoken, L"Table, 3 rows, 3 columns: Name, Marks, Place", L"table in the list");
    Key(VK_RETURN);
    Is(InBox(), L"Name", L"first cell");
    Key(VK_TAB);
    Is(g_lastSpoken, L"Column 2, Marks", L"Tab to the next cell");
    Is(Heard(IDP_CELLDOWN), L"Row 2, 80", L"Ctrl+Alt+Down");
    Key(VK_DOWN);
    Is(g_lastSpoken, L"Row 3, merged", L"Down to a merged cell");
    Key(VK_TAB);
    Is(g_lastSpoken, L"Column 3, Place, Udupi", L"Tab after a merged cell");
    Key(VK_TAB);
    Has(g_lastSpoken, L"Row inserted. Row 4, column 1, blank", L"Tab in the last cell makes a row");
    Is(Heard(IDP_UNDO), L"Undone: inserting a row. Udupi", L"undo of the row");
    Is(Heard(IDP_READSLIDE), L"Marks. Table: Name, Marks, Place. Ravi, 80, Mysuru. All three, Udupi. Back to the ways of knowing", L"read the slide");
    Is(Heard(IDP_NEXTSLIDE), L"Slide 4, Growth. Title: Growth", L"next slide");
    Has(g_deck.ObjWords(3, g_deck.Objects(3)[1]), L"Column chart: Students. 3 categories, 1 series.", L"chart in words");
    GoToObject(3, 6);
    GoToText();
    Sel(2, 2);
    Key(VK_RIGHT);
    Is(g_lastSpoken, L" equation p=q ", L"the caret on an equation");
    Has(Heard(IDP_CHECK), L"", L"check slides opens");
    SetFocus(g_slideList);
    GoToObject(1, 0);
    Has(Heard(IDP_DETAILS), L"1 comment:\r\nAdd an example here", L"F8 on a slide with a comment");
    Has(Heard(IDP_INFO), L"5 slides, 1 of them hidden", L"information");
    Has(Heard(IDP_READALL), L"Notes: Welcome everyone.", L"all text");
    // the slide show
    Has(Heard(IDP_SHOW), L"Slide 1. ನ್ಯಾಯಶಾಸ್ತ್ರ & Logic. An introduction", L"slide show");
    Check(SlideShowWindow() != nullptr, L"the slide show has its window");
    ShowKey(VK_SPACE);
    Has(g_lastSpoken, L"Slide 2. Four ways of knowing. 4 points to come.", L"next in the slide show");
    ShowKey(VK_SPACE);
    Is(g_lastSpoken, L"Perception and inference", L"the first point of a slide made in PowerPoint");
    ShowKey(VK_DOWN);
    ShowKey(VK_DOWN);
    Is(g_lastSpoken, L"Perception and inference", L"line by line in the slide show");
    ShowKey('4');
    ShowKey(VK_RETURN);
    Has(g_lastSpoken, L"Slide 4. Growth", L"4 and Enter in the slide show");
    ShowKey(VK_SPACE);
    Has(g_lastSpoken, L"This is the last slide.", L"the hidden slide is left out");
    ShowKey(VK_HOME);
    ShowKey('N');
    Has(g_lastSpoken, L"Welcome everyone.", L"notes in the slide show");
    ShowKey(VK_ESCAPE);
    // a new table where there is no empty place for it
    GoToObject(3, 0);
    g_testInputs = {L"2 x 2"};
    std::wstring put = Heard(IDP_TABLE);
    Check(put.find(L"Table, 2 rows, 2 columns, inserted.") == 0 && put.find(L"lies on") == std::wstring::npos, L"a table goes where there is room: " + put);
    Heard(IDP_UNDO);
    GoToObject(0, 0);
    Check(!SlideShowWindow() && SlideNow() == 0, L"Escape ends the slide show at its slide");
    // nothing was changed: undo is back at the beginning
    Check(Words() == all, L"looking at the presentation changed nothing in it");
    // find and replace
    g_testInputs = {L"testimony"};
    Is(Heard(IDP_FIND), L"Slide 2, Text: Comparison and testimony", L"find");
    g_testInputs = {L"r", L"RR"};
    Has(Heard(IDP_REPLACE), L" places replaced on ", L"replace all");
    Heard(IDP_UNDO);
    Check(Words() == all, L"undo of replace");
    // everything stays when a file is saved after one small change
    GoToObject(1, 0);
    GoToText();
    Sel(0, 0);
    Type(L"The ");
    Is(Now(), L"The Four ways of knowing", L"typing in a title");
    std::wstring out = dir + L"\\ppt_sample_saved.pptx";
    Check(SaveDeckTo(out), L"saved");
    std::map<std::string, std::string> a, b;
    auto read = [](const std::wstring& p, std::map<std::string, std::string>& m) { zipx::Reader z; std::string t; if (z.Open(p)) for (auto& e : z.Entries()) if (z.Read(e.name, t)) m[e.name] = t; };
    read(file, a);
    read(out, b);
    std::string other;
    for (auto& x : a) if (!b.count(x.first)) other += x.first + " is gone; "; else if (b[x.first] != x.second) other += x.first + "; ";
    Is(Utf8ToWide(other), L"ppt/slides/slide2.xml; ", L"parts that are not the same after typing in one title");
    CloseDeckWindow();
    Check(OpenPath(out, false), L"the saved file opens");
    std::vector<std::wstring> now = Words();
    int diff = 0;
    for (size_t i = 0; i < now.size() && i < all.size(); ++i) diff += now[i] != all[i];
    Check(now.size() == all.size() && diff == 1, L"only the title is different in the saved file");
    Is(g_deck.Check(), L"", L"the package is whole");
    // changes of every kind on it
    SetFocus(g_objList);
    GoToObject(1, 1);
    GoToText();
    Sel(0, 0);
    Is(Heard(IDP_LATER), L"Moved down: Perception and inference", L"a paragraph moves down");
    Is(Heard(IDP_EARLIER), L"Moved up: Perception and inference", L"and up");
    Check(g_deck.Animations(1) == 4, L"the effects of the paragraphs stay");
    SetFocus(g_slideList);
    Has(Heard(IDP_DUPSLIDE), L"Duplicated as slide 3. The Four ways of knowing", L"duplicate a slide");
    Has(Heard(IDP_LATER), L"Moved to place 4 of 6", L"move a slide");
    Heard(IDP_COPY);
    Is(Heard(IDP_PASTE), L"Pasted slide 5. The Four ways of knowing", L"copy and paste a slide");
    Has(Heard(IDP_HIDE), L"left out of the slide show", L"hide a slide");
    GoToObject(3, 2);
    SetFocus(g_objList);
    Heard(IDP_COPY);
    GoToObject(0, 0);
    Is(Heard(IDP_PASTE), L"Pasted Picture: A red box", L"a picture goes to another slide");
    Is(Heard(IDP_LATER), L"It is the last object already.", L"the last object stays last");
    Has(Heard(IDP_EARLIER), L"Moved earlier. Picture: A red box", L"an object moves earlier");
    Has(Heard(IDP_UNDO), L"Undone: moving an object. Picture: A red box", L"undo of moving");
    g_testInputs = {L"A red square"};
    Is(Heard(IDP_ALT), L"Description: A red square", L"description");
    g_testInputs = {L"Right half"};
    Has(Heard(IDP_PLACE), L"right", L"place and size");
    Has(Heard(IDP_DELETE), L"Deleted Picture", L"delete an object");
    g_testInputs = {L"Two Content"};
    GoToObject(1, 0);
    Has(Heard(IDP_LAYOUT), L"Layout: Two Content.", L"change the layout");
    GoToObject(5, 0);
    SetFocus(g_slideList);
    Has(Heard(IDP_DELSLIDE), L"Deleted slide 6. Growth", L"delete a slide");
    Is(g_deck.Check(), L"", L"the package is whole after many changes");
    Check(SaveDeckTo(dir + L"\\ppt_sample_changed.pptx"), L"saved with many changes");
    int steps = 0;
    while (Heard(IDP_UNDO) != L"Nothing to undo." && steps < 100) ++steps;
    Check(Words() == now, L"undo of " + std::to_wstring(steps) + L" steps gives the first state back");
    for (int s = 0; s < g_deck.Count(); ++s) {
        int c = 0;
        std::wstring p = dir + L"\\ppt_slide" + std::to_wstring(s + 1) + L".bmp";
        bool ok = SavePicture(p, s, 960, 540, c);
        Check(ok && c > 20, L"slide " + std::to_wstring(s + 1) + L" is drawn, " + std::to_wstring(c) + L" colors");
    }
    CloseDeckWindow();
    Check(!DeckOpen(), L"the presentation window closes");
}

static void TestMake(const std::wstring& dir) {
    NewDeck();
    Check(DeckOpen() && g_deck.Count() == 1 && !g_deck.Modified(), L"new presentation with a title slide");
    Check(GetFocus() == g_slideText, L"the caret is in the title");
    Type(L"ನ್ಯಾಯಶಾಸ್ತ್ರ ಪರಿಚಯ");
    Is(Now(), L"ನ್ಯಾಯಶಾಸ್ತ್ರ ಪರಿಚಯ", L"Kannada in the title");
    Type(L"ಕಾ");
    Key(VK_BACK);
    Is(g_lastSpoken, L"ಆ", L"Backspace takes one sign of a letter and says it");
    Key(VK_BACK);
    Is(Now(), L"ನ್ಯಾಯಶಾಸ್ತ್ರ ಪರಿಚಯ", L"and then the rest of it");
    Has(Heard(IDP_NEXTBOX), L"Subtitle", L"Ctrl+Enter to the subtitle");
    Type(L"Lesson 1");
    Is(Heard(IDP_NEXTBOX), L"Slide 2, new, Title and Content. Title: empty", L"Ctrl+Enter makes the next slide");
    Type(L"Means of knowledge");
    Heard(IDP_NEXTBOX);
    Type(L"Perception");
    Key(VK_RETURN);
    Key(VK_TAB);
    Is(g_lastSpoken, L"Level 2", L"Tab: lower level");
    Type(L"by the senses");
    Key(VK_RETURN);
    Key(VK_TAB, false, true);
    Is(g_lastSpoken, L"Level 1", L"Shift+Tab: higher level");
    Heard(IDP_BOLD);
    Is(g_lastSpoken, L"bold on", L"bold for what comes");
    Type(L"Inference");
    Is(Heard(IDP_BOLD), L"bold off", L"bold off");
    Type(L" by a sign");
    Key(VK_RETURN, false, true);
    Type(L"as smoke");
    Is(Now(), L"Perception\nby the senses\nInference by a sign\vas smoke", L"paragraphs and a line break");
    TextAt body{1, 1};
    Check(g_deck.LookAt(body, 27).b && !g_deck.LookAt(body, 36).b, L"only the word is bold");
    Check(g_deck.ParaLooks(body)[1].level == 1 && g_deck.ParaLooks(body)[2].level == 0, L"levels are in the text");
    Has(Heard(IDP_UNDO), L"Undone: typing", L"undo of typing");
    Heard(IDP_REDO);
    Is(Now(), L"Perception\nby the senses\nInference by a sign\vas smoke", L"redo of typing");
    Sel(0, 10);
    Is(Heard(IDP_ITALIC), L"Selected text is italic", L"italic");
    Has(Heard(IDP_LARGER), L"Font size 32", L"larger letters");
    g_testInputs = {L"Dark red"};
    Is(Heard(IDP_COLOR), L"Selected text in dark red", L"color");
    g_testInputs = {L"slide 1"};
    Is(Heard(IDP_LINK), L"Link to slide 1", L"link to a slide");
    Is(Heard(IDP_NUMBERING), L"Numbering on", L"numbering");
    Is(Heard(IDP_CENTER), L"Centered", L"centered");
    Sel(3, 3);
    Has(Heard(IDP_DETAILS), L"italic", L"F8 says the look");
    Has(g_lastSpoken, L"Link: slide 1", L"F8 says the link");
    // table
    Has(Heard(IDP_NEWSLIDE), L"Slide 3, new", L"new slide");
    Type(L"Marks");
    g_testInputs = {L"2 x 3"};
    Is(Heard(IDP_TABLE), L"Table, 2 rows, 3 columns, inserted. Row 1, column 1", L"insert a table");
    for (auto t : {L"Name", L"First", L"Second", L"Ravi", L"40", L"45"}) { Type(t); if (std::wstring(t) != L"45") Key(VK_TAB); }
    Is(g_deck.ObjWords(2, g_deck.Objects(2)[1]), L"Table, 2 rows, 3 columns: Name, First, Second", L"the table took the empty place");
    Check(g_deck.ParaLooks({2, 1, 1, 1})[0].bullet == 0, L"cells have no bullets");
    Has(Heard(IDP_ROWBELOW), L"Row inserted. Row 3, column 3", L"a row below");
    Has(Heard(IDP_COLLEFT), L"Column inserted. Row 3, column 3", L"a column to the left");
    Has(Heard(IDP_DELCOL), L"Column deleted.", L"delete a column");
    SetFocus(g_objList);
    // chart from the table, on a new slide
    Has(Heard(IDP_NEWSLIDE), L"Slide 4, new", L"new slide");
    Type(L"Growth");
    g_testInputs = {L"Year, Students\n2024, 30\n2025, 45"};
    Has(Heard(IDP_CHART), L"Chart inserted. Chart: Column chart.", L"insert a chart");
    // picture, text box, shape, notes, look of the slides
    Heard(IDP_NEWSLIDE);
    Type(L"Picture");
    g_testInputs = {dir + L"\\picture.png", L"A mark"};
    Is(Heard(IDP_PICTURE), L"Picture inserted. Picture: A mark", L"insert a picture");
    Heard(IDP_TEXTBOX);
    Check(GetFocus() == g_slideText, L"a text box takes typing at once");
    Type(L"In a box");
    g_testInputs = {L"Oval"};
    Has(Heard(IDP_SHAPE), L"Oval inserted.", L"insert a shape");
    Type(L"Fire");
    Has(Heard(IDP_NOTES), L"Speaker notes: empty", L"F4 to the notes");
    Type(L"Tell the story.");
    Is(g_deck.Notes(4), L"Tell the story.", L"notes");
    Has(Heard(IDP_NOTES), L"Oval: Fire", L"F4 back to the object");
    g_testInputs = {L"Fade, all"};
    Is(Heard(IDP_TRANSITION), L"Transition: Fade, all slides", L"transition");
    g_testInputs = {kSchemes[1].name};
    Has(Heard(IDP_COLORS), L"Colors: ", L"colors of the presentation");
    g_testInputs = {L"Cream"};
    Has(Heard(IDP_BACKGROUND), L"Background ", L"background");
    g_testInputs = {L"Fallacies\n\nReason\nThe sign\n- its place\n- its kind\nThe thing proved\n\nThe end"};
    Has(Heard(IDP_FROMTEXT), L"3 slides added.", L"slides from text");
    Is(g_deck.Text({6, 1}), L"The sign\nits place\nits kind\nThe thing proved", L"text of a slide made from text");
    Check(g_deck.ParaLooks({6, 1})[1].level == 1, L"a hyphen is one level lower");
    // a long text shrinks and says so
    GoToObject(6, 1);
    GoToText();
    Sel(1000, 1000);
    std::wstring heard;
    for (int i = 0; i < 14; ++i) { Key(VK_RETURN); Type(L"One more thing to say here"); if (g_lastSpoken.find(L"percent") != std::wstring::npos) heard = g_lastSpoken; }
    Check(g_deck.Frame({6, 1}).scale < 0.9, L"a long text is made smaller to fit, " + std::to_wstring((int)(g_deck.Frame({6, 1}).scale * 100)) + L" percent");
    Has(heard, L"so that the text fits", L"and that is said");
    auto found = CheckSlides(g_deck);
    std::wstring f;
    for (auto& x : found) f += L"[" + std::to_wstring(x.slide + 1) + L"] " + x.text + L" ";
    Has(f, L"Chart without a description", L"check slides");
    Is(g_deck.Check(), L"", L"the package is whole");
    Check(SaveDeckTo(dir + L"\\ppt_new.pptx") && !g_deck.Modified(), L"new presentation saved");
    std::vector<std::wstring> w = Words();
    for (int s = 0; s < g_deck.Count(); ++s) { int c; SavePicture(dir + L"\\ppt_new" + std::to_wstring(s + 1) + L".bmp", s, 960, 540, c); }
    CloseDeckWindow();
    Check(OpenPath(dir + L"\\ppt_new.pptx", false) && Words() == w, L"it opens again as it was");
    CloseDeckWindow();
}

static void TestFeet(const std::wstring& dir) {
    CloseDeckWindow();
    NewDeck();
    Type(L"Logic");
    Key(VK_TAB);
    Check(ObjectNow() == 1, L"Tab goes from the title to the text: " + g_lastSpoken);
    Key(VK_TAB);
    for (auto t : {L"One", L"Two", L"Three"}) { SlideCommand(IDP_NEWSLIDE); Type(t); }
    std::vector<std::wstring> before = Words();
    g_testInputs = {L"number date notfirst text=ಶೃಂಗೇರಿ & co"};
    Is(Heard(IDP_FOOTERS), L"Now slide numbers, the date, the text ಶೃಂಗೇರಿ & co on all slides but the first", L"numbers and footer");
    auto feet = [](int s) { std::wstring t; for (auto& o : g_deck.Objects(s)) if (o.IsFooter() && o.ph != "dt") t += g_deck.KindName(o) + L"=" + PlainText(o.node->Kid("p:txBody")) + L";"; return t; };
    Is(feet(0) + L"|" + feet(2), L"|Footer=ಶೃಂಗೇರಿ & co;Slide number=3;", L"they are on the slides");
    GoToObject(2, 0);
    SetFocus(g_slideList);
    SlideCommand(IDP_EARLIER);
    Is(feet(1) + feet(2), L"Footer=ಶೃಂಗೇರಿ & co;Slide number=2;Footer=ಶೃಂಗೇರಿ & co;Slide number=3;", L"a moved slide gets its new number");
    SlideCommand(IDP_NEWSLIDE);
    Is(feet(2), L"Footer=ಶೃಂಗೇರಿ & co;Slide number=3;", L"a new slide has them too");
    SlideCommand(IDP_UNDO);
    SlideCommand(IDP_UNDO);
    g_testInputs = {L"number"};
    SlideCommand(IDP_FOOTERS);
    Is(feet(0) + feet(3), L"Slide number=1;Slide number=4;", L"only numbers now");
    g_testInputs = {L"none"};
    SlideCommand(IDP_FOOTERS);
    Check(Words() == before, L"and nothing at all again");
    SlideCommand(IDP_UNDO);
    Is(feet(3), L"Slide number=4;", L"undo of the footer");
    GoToObject(1, 0);
    SetFocus(g_objList);
    g_testInputs = {L"Oval"};
    SlideCommand(IDP_SHAPE);
    g_testInputs = {L"Yellow"};
    Has(Heard(IDP_FILL), L"Now yellow", L"color of a shape");
    int n = ObjectNow();
    Is(Utf8ToWide(g_deck.FillOf(1, g_deck.Objects(1)[n])), L"FFFF00", L"the shape has it");
    std::wstring p = dir + L"\\ppt_feet.pptx";
    Check(SaveDeckTo(p) && g_deck.Check().empty(), L"saving numbers and colors");
    CloseDeckWindow();
    Check(OpenPath(p, false) && feet(3) == L"Slide number=4;" && g_deck.FillOf(1, g_deck.Objects(1)[n]) == "FFFF00", L"they are in the file");
    CloseDeckWindow();
}

static std::wstring Deck1() {
    std::wstring o;
    for (int s = 0; s < g_deck.Count(); ++s) {
        o += L"\n#" + g_deck.LayoutName(s) + (g_deck.Hidden(s) ? L" hidden" : L"") + L" " + g_deck.Transition(s) + L": ";
        int i = 0;
        for (auto& x : g_deck.Objects(s)) {
            Box b = g_deck.Place(s, x);
            o += g_deck.ObjWords(s, x) + L"/" + Utf8ToWide(x.kind == OB_TEXT ? g_deck.FillOf(s, x) : "") + L"/" + std::to_wstring((long long)b.x) + L"," + std::to_wstring((long long)b.y) + L"/";
            if (x.kind == OB_TEXT) for (auto& p : g_deck.ParaLooks({s, i})) o += std::to_wstring(p.level) + L"." + std::to_wstring(p.bullet) + L" ";
            o += L"|";
            ++i;
        }
        o += L" N:" + g_deck.Notes(s);
    }
    return o;
}
static std::wstring Differs(const std::wstring& a, const std::wstring& b) {
    size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) ++i;
    size_t f = i > 60 ? i - 60 : 0;
    return a == b ? L"" : L" ..." + a.substr(f, 200) + L" <> ..." + b.substr(f, 200);
}
// Everyday commands one after another in any order: undo goes back over all of them, redo does them again, and the file has it all.
static void TestAnyOrder(const std::wstring& dir) {
    std::mt19937 rnd(35);
    auto pick = [&](int n) { return (int)(rnd() % (unsigned)n); };
    for (int round = 0; round < 5; ++round) {
        CloseDeckWindow();
        NewDeck();
        std::vector<std::wstring> was{Deck1()}, done;
        std::wstring wrong, broken;
        for (int i = 0; i < 50; ++i) {
            int s = pick(g_deck.Count()), n = (int)g_deck.Objects(s).size();
            GoToObject(s, n ? pick(n) : 0);
            g_testInputs.clear();
            std::wstring what;
            int k = pick(10);
            if (k < 4) {
                GoToText();
                if (GetFocus() == g_slideText) {
                    Sel(1000, 1000);
                    static const wchar_t* words[] = {L"Point", L"ಅಂಶ ಒಂದು", L"More text here"};
                    Type(words[pick(3)]);
                    if (pick(2)) { Key(VK_RETURN); Type(L"next"); }
                    if (pick(3) == 0) SlideCommand(pick(2) ? IDP_LOWER : IDP_HIGHER);
                    if (pick(4) == 0) SlideCommand(pick(2) ? IDP_BULLETS : IDP_NUMBERING);
                    if (pick(4) == 0) { Sel(0, 3); SlideCommand(IDP_BOLD); }
                    what = L"typing";
                }
            } else {
                static const int ids[] = {IDP_NEWSLIDE, IDP_DUPSLIDE, IDP_DELSLIDE, IDP_EARLIER, IDP_LATER, IDP_HIDE, IDP_TEXTBOX, IDP_SHAPE, IDP_TABLE, IDP_DUPLICATE, IDP_DELETE, IDP_FILL, IDP_FOOTERS, IDP_BACKGROUND, IDP_ROWBELOW, IDP_COLRIGHT, IDP_DELROW, IDP_LAYOUT, IDP_PLACE, IDP_TRANSITION};
                int id = ids[pick(20)];
                if (id == IDP_DELSLIDE && g_deck.Count() < 3) continue;
                static const wchar_t* feet[] = {L"number", L"number date text=Sringeri", L"none", L"text=A & B notfirst"};
                if (id == IDP_SHAPE) g_testInputs = {L"Oval"};
                if (id == IDP_TABLE) g_testInputs = {L"2 x 3"};
                if (id == IDP_FILL || id == IDP_BACKGROUND) g_testInputs = {pick(2) ? L"Yellow" : L"Blue"};
                if (id == IDP_FOOTERS) g_testInputs = {feet[pick(4)]};
                if (id == IDP_LAYOUT) g_testInputs = {pick(2) ? L"Title Only" : L"Title and Content"};
                if (id == IDP_TRANSITION) g_testInputs = {L"Fade"};
                SetFocus(pick(2) ? g_slideList : g_objList);
                SlideCommand(id);
                what = L"command " + std::to_wstring(id);
            }
            std::wstring now = Deck1();
            if (now != was.back()) { was.push_back(now); done.push_back(what); }
            std::wstring bad = g_deck.Check();
            if (!bad.empty() && broken.empty()) broken = what + L": " + bad;
        }
        Check(broken.empty(), L"the package is whole after each step " + broken);
        std::wstring all = was.back();
        // typing may be several steps of undo; all the same every kept state must come by, in order
        int at = (int)was.size() - 1, steps = 0;
        while (g_deck.CanUndo() && steps++ < 1000) {
            SlideCommand(IDP_UNDO);
            std::wstring now = Deck1();
            if (at && now == was[at - 1]) --at;
        }
        Check(at == 0 && Deck1() == was[0], L"slides, round " + std::to_wstring(round + 1) + L": undo goes back over " + std::to_wstring(done.size()) + L" steps" + (at ? L", but not before " + done[at - 1] : L"") + Differs(Deck1(), was[0]));
        steps = 0;
        while (g_deck.CanRedo() && steps++ < 1000) SlideCommand(IDP_REDO);
        std::wstring now = Deck1(), file = dir + L"\\ppt_any.pptx";
        Check(now == all, L"and redo does them again" + Differs(now, all));
        bool ok = SaveDeckTo(file);
        CloseDeckWindow();
        ok = ok && OpenPath(file, false);
        now = Deck1();
        Check(ok && now == all, L"and the file has it all" + Differs(now, all));
    }
    CloseDeckWindow();
}

static void TestTrouble(const std::wstring& dir) {
    auto write = [&](const wchar_t* name, const std::string& data) {
        std::wstring p = dir + L"\\" + name;
        HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD n;
        WriteFile(h, data.data(), (DWORD)data.size(), &n, nullptr);
        CloseHandle(h);
        return p;
    };
    for (int i = 0; i < 2; ++i) {
        std::wstring p = write(i ? L"broken.pptx" : L"old.ppt", i ? "PK\x03\x04 broken" : "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1 old");
        bool opened = OpenPath(p, false);
        Check(!opened && !DeckOpen() && g_lastSpoken.find(L"Could not open") == 0, (i ? L"a broken file is refused: " : L"an old .ppt is refused: ") + g_lastSpoken);
        DeleteFileW(p.c_str());
    }
    // 200 slides
    NewDeck();
    std::wstring t;
    for (int i = 0; i < 200; ++i) t += L"Title " + std::to_wstring(i) + L"\nFirst point\nSecond point\n\n";
    ULONGLONG t0 = GetTickCount64();
    g_testInputs = {t};
    Heard(IDP_FROMTEXT);
    ULONGLONG t1 = GetTickCount64();
    GoToObject(150, 1);
    GoToText();
    Sel(5, 5);
    for (int i = 0; i < 40; ++i) Type(L"a");
    ULONGLONG t2 = GetTickCount64();
    for (int i = 0; i < 20; ++i) SlideCommand(IDP_PREVSLIDE);
    ULONGLONG t3 = GetTickCount64();
    Check(g_deck.Count() == 201 && t2 - t1 < 4000 && t3 - t2 < 3000, L"201 slides: made in " + std::to_wstring(t1 - t0) + L" ms, 40 letters typed in " + std::to_wstring(t2 - t1) + L" ms, 20 slides passed in " + std::to_wstring(t3 - t2) + L" ms");
    CloseDeckWindow();
}

void TestSlides(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestKeys();
    TestSample(dir);
    TestMake(dir);
    TestFeet(dir);
    TestAnyOrder(dir);
    TestTrouble(dir);
}
