// Shared declarations between main.cpp and selftest.cpp.
#pragma once
#include <windows.h>
#include <richedit.h>
#include <string>
#include <vector>

#include "model.h"
#include "render.h"
#include "scripts.h"

extern HINSTANCE g_inst;
extern HWND g_main, g_edit, g_hidden;
extern Document g_doc;
extern int g_page;
extern RenderMap g_map;
extern RenderOptions g_opt;
extern bool g_autoTest;
extern std::wstring g_lastSpoken;
extern std::vector<std::wstring> g_testInputs;  // answers for dialogs in the self-test

void ShowPage(int page, LONG caret, int announce);
bool CommitPage();
bool OpenPath(const std::wstring& path, bool quiet);
bool SaveTo(const std::wstring& path);
void HandleCommand(int id);
void ResetDocument();
LONG Caret();
bool AllPagesSelected();
void ForgetCopied();  // self-test: paste as if copied in another AccessWord window
void ApplyFont(const CHARFORMAT2W& nf);
extern bool g_tomHidden;
bool BackspaceWaiting();
void FlushBackspace();
void SetCaret(LONG c);
int RunSelfTest(const std::wstring& logPath, const std::wstring& workDir);

// whole letters of Indian scripts, for every text box
bool PlainLetter(wchar_t c);
std::wstring SignWord(wchar_t c);
UINT BackspaceWait();

// used by the workbook window (sheetui.cpp)
void SendSpeech(const std::wstring& s, bool interrupt);
void SpeakNow(const std::wstring& s);  // from any thread
int Msg(const std::wstring& text, UINT flags, HWND owner = nullptr);
bool Prompt(const std::wstring& title, const std::wstring& label, std::wstring& value, HWND owner = nullptr);
bool PromptPassword(const std::wstring& title, const std::wstring& label, std::wstring& value, HWND owner);  // the letters are not shown
bool AskLong(const std::wstring& title, const std::wstring& label, std::wstring& text, HWND owner = nullptr);  // several lines
std::wstring CommentName(HWND owner);  // who writes comments; asked once. "" when cancelled
std::wstring DateToday();              // 2026-12-26
bool AskPicture(HWND owner, std::string& data, std::string& ext, int& w, int& h);  // a picture file; false: cancelled or not a picture
void ShowText(const std::wstring& title, const std::wstring& body, HWND owner = nullptr);
bool TestInput(std::wstring& v);  // the next answer of the self-test
extern const wchar_t kOpenFilter[];  // of the Open windows
struct tagOFNW;
bool FileDialog(struct tagOFNW* o, bool save);  // Open or Save As; the name can be typed when Windows has no window
void AddRecent(const std::wstring& path);
void RefreshRecentMenu();
bool IsHighContrast();
void ShowAbout(HWND owner);
bool FromStore();  // installed from the Microsoft Store
void ShowWordWindow();
void KeepPosition(const std::wstring& path, const std::wstring& place);  // where the reader is in a file
std::wstring KeptPosition(const std::wstring& path);
void TakeDocument(Document&& d, const std::wstring& say);  // a new document made by another window
void WindowClosed();          // a workbook or presentation was closed: the program ends with its last window
void NextWindow(HWND from);  // Ctrl+F6
bool ChartDialog(const std::wstring& title, Chart& chart, HWND owner = nullptr);
