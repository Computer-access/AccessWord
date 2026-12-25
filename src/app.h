// Shared declarations between main.cpp and selftest.cpp.
#pragma once
#include <windows.h>
#include <richedit.h>
#include <string>
#include <vector>

#include "model.h"
#include "render.h"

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
