// What a screen reader sees of the cells: each cell the cursor goes to is an object of its own
// (MSAA, role "cell"), so NVDA, JAWS and Narrator read it, show it in braille and can review it.
#pragma once
#include <windows.h>
#include <string>

LRESULT GridObject(HWND grid, WPARAM w, LPARAM l);      // WM_GETOBJECT
void GridFocus(HWND grid, const std::wstring& text);    // the cursor is on a cell now; text is what is read
void GridTell(HWND grid);                               // the same cell again: its window has the focus now
void GridText(const std::wstring& text);                // another text for the same cell, not read now
void GridAccInit(void (*place)(RECT& screen));          // gives the place of the cursor's cell on the screen
