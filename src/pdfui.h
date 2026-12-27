// The PDF window: PDF, part of Accessible Office. It reads PDF files; saving as PDF is in pdfexport.
#pragma once
#include <windows.h>
#include <string>

#include "model.h"
#include "pdftext.h"

extern HWND g_pdfWin, g_pdfText;

bool IsPdfPath(const std::wstring& path);
bool OpenPdf(const std::wstring& path, bool quiet);  // false: could not be opened, or cancelled
void AskPdf();                     // Open PDF File...
void EmptyPdf();                   // the window without a file
bool PdfOpen();
void ShowPdf();                    // brings its window to the front
bool PdfKeys(MSG* msg);            // the message loop: shortcuts of this window
void DocumentFromPdf(const std::vector<pdf::Page>& pages, Document& d);  // to be edited in Doc

// for the self-test
void PdfCommand(int id);
void ClosePdfWindow();
extern bool g_pdfPlainBox;         // an ordinary edit box instead of Rich Edit
bool SavePdfTextTo(const std::wstring& path);
const pdf::View& PdfView();
const std::vector<pdf::Page>& PdfPages();
int PdfPageNow();
void TestPdf(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // pdftest.cpp
