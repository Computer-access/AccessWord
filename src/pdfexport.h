// Saving as PDF from the three editors. The parts they share are here too.
#pragma once
#include <windows.h>
#include <functional>
#include <string>

#include "pdfwrite.h"

// Without "to" the user is asked for the name. They give what to say at the end, "" when nothing was done.
std::wstring SaveDocumentAsPdf(const std::wstring* to = nullptr);                   // the Word window (pdfexport.cpp)
std::wstring SaveWorkbookAsPdf(const std::wstring* to = nullptr, bool all = true);  // pdfsheet.cpp
std::wstring SaveDeckAsPdf(const std::wstring* to = nullptr, bool notes = false);   // pdfslides.cpp

namespace xl { class Workbook; }
std::wstring CellLookWords(const xl::Workbook& b, int style);  // "red text, yellow cell, borders on all sides"; "" for a plain cell
bool AskPdfName(HWND owner, const std::wstring& document, std::wstring& out);

// Long work on the thread of the windows: between two pages the windows answer the screen reader, the keys are
// taken away, and Escape stops the work.
class LongWork {
public:
    LongWork(HWND owner, const std::wstring& what);
    ~LongWork();
    bool Go(int done, int all);       // false: the user pressed Escape
    bool stopped = false;
private:
    std::wstring what_;
    ULONGLONG began_, looked_, told_;
    HCURSOR old_;
};
bool FinishPdf(pdfw::Writer& w, LongWork& work, HWND owner, const std::wstring& path, std::wstring& said);  // writes the file; what to say

std::wstring LanguageOf(const std::wstring& text);   // "kn-IN" from the letters, "" when there are none
