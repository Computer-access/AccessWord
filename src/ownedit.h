// Doc's own page editor. The page is normally in Windows' Rich Edit control. When that part of
// Windows is missing or does not behave as this program needs (EditorCheck in main.cpp), or when the
// user chooses so, the page is in this editor instead: the text, its formats, tables, rich text and
// undo are kept here, and an ordinary edit box only shows the text and takes the keys, so every
// screen reader reads it. It answers the Rich Edit messages that the program uses, with the same
// text positions, so the rest of Doc is the same for both.
#pragma once
#include <windows.h>
#include <richedit.h>
#include <string>

HWND CreateOwnEditor(HWND parent, int id, bool visible, HINSTANCE inst);
bool IsOwnEditor(HWND h);
// Messages that both controls know but that count characters differently: the app asks for text
// positions here, a screen reader asks the edit box itself.
LRESULT EditLineIndex(HWND h, LONG line);       // where a line begins
LRESULT EditLineLength(HWND h, LONG pos);       // length of the line that begins at pos
void OwnStreamIn(HWND h, const std::string& rtf, bool selection);
std::string OwnStreamOut(HWND h);
// The letters from at that look alike, at most up to end: their effects (CFE_...) and color. Returns where they stop.
LONG OwnLook(HWND h, LONG at, LONG end, DWORD& effects, COLORREF& color);
// The look of the letter and the paragraph at a place.
void OwnFormat(HWND h, LONG at, CHARFORMAT2W& f, PARAFORMAT2& p);
POINT OwnWhere(HWND h, LONG at);                // of the letter, in the window
LONG OwnAt(HWND h, POINT p);
void OwnSelect(HWND h, LONG from, LONG to);     // to: where the caret is, also before from
void OwnGroup(HWND h, bool on);                 // several changes between on and off are one step of undo
