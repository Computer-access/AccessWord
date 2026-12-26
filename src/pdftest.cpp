// Self-test of the PDF files: reading, and saving from the three editors. Part of --selftest, see selftest.cpp.
#include <algorithm>
#include <functional>
#include <map>
#include <set>

#include "app.h"
#include "pdfexport.h"
#include "pdfres.h"
#include "pdfui.h"
#include "sheetui.h"
#include "slideui.h"

using namespace pdf;

static void (*Check)(bool, const std::wstring&);
static std::wstring g_dir;
static bool Has(const std::wstring& s, const std::wstring& part) { return s.find(part) != std::wstring::npos; }
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static std::wstring Said(int cmd) { g_lastSpoken.clear(); PdfCommand(cmd); return g_lastSpoken; }
static std::wstring Sum() {
    int k[101] = {0};
    for (auto& i : PdfView().items) { if (IsHeading(i)) ++k[1]; else if (i.kind <= 100) ++k[i.kind]; }
    return std::to_wstring(PdfPages().size()) + L" pages, " + std::to_wstring(PdfView().text.size()) + L" letters, " + std::to_wstring(k[1]) + L" headings, " + std::to_wstring(k[100]) + L" links, " + std::to_wstring(k[K_ROW]) + L" tables, " + std::to_wstring(k[K_PICTURE]) + L" pictures";
}

void TestPdf(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    g_dir = dir + L"\\";
    // from the editors
    struct { const wchar_t *file, *out; } v[] = {{L"word_sample.docx", L"from_word.pdf"}, {L"excel_sample.xlsx", L"from_sheet.pdf"}, {L"powerpoint_sample.pptx", L"from_slides.pdf"}};
    for (auto& x : v) {
        std::wstring in = g_dir + x.file, out = g_dir + x.out, said;
        if (!There(in)) { Check(false, in + L" is missing"); continue; }
        DeleteFileW(out.c_str());
        OpenPath(in, true);
        ULONGLONG t = GetTickCount64();
        said = IsWorkbookPath(in) ? SaveWorkbookAsPdf(&out) : IsDeckPath(in) ? SaveDeckAsPdf(&out, true) : SaveDocumentAsPdf(&out);
        Check(Has(said, L"Saved as") && There(out), std::wstring(x.out) + L": " + said + L" " + std::to_wstring(GetTickCount64() - t) + L" ms");
        Check(OpenPath(out, true) && PdfOpen(), std::wstring(x.out) + L" opens again: " + Sum());
    }
    if (WorkbookOpen()) CloseWorkbookWindow();
    if (DeckOpen()) CloseDeckWindow();
    if (PdfOpen()) ClosePdfWindow();
}
