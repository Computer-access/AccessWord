// The menu of the Applications key, Shift+F10 and the right mouse button. Each window puts in what can be done with the
// thing at the cursor. The words and keys of a command come from the menu bar, so both always say the same, and choosing
// one does what the menu bar does.
#pragma once
#include <windows.h>

#include <initializer_list>
#include <string>
#include <vector>

struct ContextItem {
    int id = 0;                    // 0 without items of its own: a line between two groups
    std::wstring text;             // "": as in the menu bar
    std::vector<ContextItem> items;
    bool checked = false;
};
class ContextMenu {
public:
    void Add(std::initializer_list<int> ids) { for (int i : ids) items.push_back({i, L"", {}, false}); }
    void Add(int id, const std::wstring& text) { items.push_back({id, text, {}, false}); }
    void Line() { if (!items.empty() && (items.back().id || !items.back().items.empty())) items.push_back({}); }
    void Sub(const std::wstring& text, std::initializer_list<int> ids, int checked = 0);  // 0 among the ids: a line
    // Shows it. A command of the window is sent to it; the number of another one (CX_...) is given back, or 0.
    int Show(HWND window, POINT screen);
    std::vector<ContextItem> items;
};
// Does this message ask for the menu? Then nobody else gets it. mouse: where the mouse is, in the box. The messages of a
// box have to come here first: some boxes of Windows have a menu of their own and some say nothing.
enum ContextAsk { CA_NO, CA_MINE, CA_KEY, CA_MOUSE };  // CA_MINE: belongs to it, but does not open it
ContextAsk AsksMenu(HWND box, UINT m, WPARAM w, LPARAM l, POINT& mouse);
POINT BelowInBox(HWND box, POINT p);              // for a place in the box: just below it on the screen, and never outside the box
POINT ListPlace(HWND list);                       // for the chosen line of a list box
bool PutOnClipboard(HWND owner, const std::wstring& text);
std::wstring OpenAddress(HWND owner, const std::wstring& url);  // a web or mail address, after asking; gives what to say when it is not opened
const UINT kAskMenu = WM_APP + 0x51;               // sent to a dialog before its list gets this menu: 1 when there must be none now; of a box with text: 2 when it gets one too
void ListMenus();                                 // from now on the lists in our dialogs have a menu too: their buttons, and Copy

#define CX_BETTER   45101  /* to 45110: words in place of a misspelled one */
#define CX_LEARN    45111
#define CX_UNDO     45121  /* in an edit box */
#define CX_CUT      45122
#define CX_COPY     45123
#define CX_PASTE    45124
#define CX_ALL      45125
#define CX_FIRST    45101
#define CX_LAST     45199

// The word at the cursor, when it is misspelled: goes to the top of the menu.
struct ContextSpelling {
    size_t a = 0, b = 0;
    std::wstring word;
    std::vector<std::wstring> better;             // empty when the word is right or there is none
    bool wrong = false;
    ContextSpelling(const std::wstring& text, size_t a, size_t b);  // the cursor, or the selected word
    void AddTo(ContextMenu& m) const;
    std::wstring Chosen(int id) const { return id >= CX_BETTER && id < CX_BETTER + (int)better.size() ? better[id - CX_BETTER] : L""; }
};
extern std::vector<std::wstring> g_contextShown;  // self-test: the items that would have been shown
extern int g_contextPick;                         // self-test: the one to choose
