// Does the page editor of Windows (Rich Edit) still do what Access Word builds on? A small page with
// everything a page can have goes in, is read back and compared, before a document is opened.
#pragma once
#include <windows.h>
#include <string>

bool EditorWorks(HWND edit, HWND second, std::wstring& why);
