// Printing. The pages are laid out and sent to the printer on a thread of their own, from a copy of the
// document, so a slow printer or network never stops the window.
#pragma once
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "model.h"
#include "render.h"

struct Paper {                    // in dots of the printer
    int w = 0, h = 0;             // the whole sheet
    int dx = 1, dy = 1;           // dots to the inch
    int offX = 0, offY = 0;       // where its printable part begins; drawing starts there
    int X(double twips) const { return (int)(twips * dx / 1440 + (twips < 0 ? -0.5 : 0.5)); }
    int Y(double twips) const { return (int)(twips * dy / 1440 + (twips < 0 ? -0.5 : 0.5)); }
};

struct PrintJob {
    std::wstring name;                                    // in the list of the printer
    int width = 0, height = 0;                            // the wanted sheet in twips, 0: as the printer has it
    std::function<int(HDC, const Paper&)> layout;         // gives the number of pages
    std::function<void(HDC, const Paper&, int)> draw;     // one page; the corner of the sheet is 0, 0
};
// Windows' print dialog, then the job. Speaks how many pages went to the printer.
void StartPrint(HWND owner, PrintJob job);
void PrintWait();                                         // before the program ends
// Without a dialog: "file" for a printer that writes one (Microsoft Print to PDF). Gives the pages, or -1.
int PrintTo(const std::wstring& printer, const std::wstring& file, PrintJob& job);
std::vector<std::wstring> PrintWords(PrintJob& job, int& pages);  // self-test: the texts drawn on each page

std::vector<std::wstring> WrapText(HDC dc, const std::wstring& t, int width);  // in the font of the DC

namespace xl { class Workbook; struct Area; }
namespace pp { class Deck; }
PrintJob SheetJob(const xl::Workbook& w, int sheet, const xl::Area& a);       // sheetprint.cpp
enum HandoutKind { HO_SLIDES, HO_NOTES, HO_TWO, HO_SIX, HO_OUTLINE };
PrintJob DeckJob(const pp::Deck& d, int kind, bool hidden, const RenderOptions& o);  // slideprint.cpp
PrintJob WordJob(const Document& d, const RenderOptions& o);      // wordprint.cpp
