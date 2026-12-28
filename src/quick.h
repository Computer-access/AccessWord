// What makes everyday work quick and is the same in all windows: finding a command by its name (Alt+Q), the
// recent files (Ctrl+Shift+O), the whole text in one box (F11), spelling (Alt+F7), and the password of a file.
#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "zip.h"

enum QuickWindow { QW_WORD, QW_SHEET, QW_SLIDES, QW_PDF };

bool QuickKeys(MSG* m);                              // the message loop
bool QuickCommand(QuickWindow where, HWND w, int id);  // true: it was one of these

struct QuickItem { std::wstring text, more; int id = 0; };  // more: other words that find it
int QuickPick(HWND owner, const std::wstring& title, const std::wstring& label, const std::vector<QuickItem>& items, bool readFirst = true);  // -1: cancelled
std::vector<QuickItem> CommandsOf(HWND w);           // all commands of the menus of a window
std::vector<int> QuickMatch(const std::vector<QuickItem>& items, const std::wstring& typed);  // best first

// The whole text. places: where in it something begins, and what (counted by the window that made it).
struct ReadPlace { size_t at = 0; int a = 0, b = 0; };
int ReadWholeText(HWND owner, const std::wstring& title, const std::wstring& text, const std::vector<ReadPlace>& places, size_t start);  // the number of the place, or -1

// Spelling, with the dictionaries of Windows.
struct SpellPart { std::wstring text; size_t from = 0, to = (size_t)-1; };   // words before from and at or after to are passed over
struct SpellDoc {
    std::function<int()> parts;
    std::function<std::wstring(int)> look;                   // may be empty: the text without moving there; parts without mistakes are passed over
    std::function<SpellPart(int)> get;
    std::function<void(int, size_t, size_t)> show;           // selects the word in the window
    std::function<bool(int, size_t, size_t, const std::wstring&)> change;
};
std::wstring CheckSpelling(HWND owner, SpellDoc& d);         // what to say at the end
bool SpellWordAt(const std::wstring& text, size_t at, size_t& a, size_t& b);  // the word there, when it is one that is checked
bool SpellLook(const std::wstring& word, std::vector<std::wstring>& better);  // true: misspelled
void SpellLearn(const std::wstring& word);                   // into the user's dictionary of Windows
extern std::function<bool(const std::wstring&, std::vector<std::wstring>&)> g_spellTest;  // self-test: true when a word is wrong

// what each window gives
Origin* OriginOf(QuickWindow w);
void PasswordChanged(QuickWindow w);
bool OriginFor(const std::wstring& path);                    // can a file of this kind have a password? A new one can
bool MayLosePassword(const Origin& o, HWND owner);           // before saving in a kind that has none
void WordReadText();
void SheetReadText();
void SlidesReadText();
void WordSpelling();
void SheetSpelling();
void SlidesSpelling();
bool GetSetting(const wchar_t* key, bool usual);
void PutSetting(const wchar_t* key, bool on);
std::vector<std::wstring> RecentFiles();
void OpenRecent(const std::wstring& path);
