// The Excel workbook window: Access Sheet, part of Access Office. The Word window stays the main one; a workbook has a
// window of its own next to it.
#pragma once
#include <windows.h>
#include <string>

#include "workbook.h"

extern HWND g_book, g_grid;       // the workbook window and its cells
extern xl::Workbook g_wb;

bool IsWorkbookPath(const std::wstring& path);
bool OpenWorkbook(const std::wstring& path, bool quiet);  // false: could not be opened, or cancelled
void NewWorkbook();
void AskWorkbook();               // Open Excel Workbook...
bool WorkbookOpen();
void WorkbookWasKept(const std::wstring& path);  // the open one is a copy of unsaved work
void ShowWorkbook();              // brings its window to the front
bool SheetKeys(MSG* msg);         // the message loop: shortcuts of the workbook window

// for the self-test
void SheetCommand(int id);
bool SaveWorkbookTo(const std::wstring& path);
void CloseWorkbookWindow();
int SheetNow();
xl::Area SheetSelection();
bool SheetEditing();
HWND SheetEditBox();
void TestWorkbooks(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // sheettest.cpp
