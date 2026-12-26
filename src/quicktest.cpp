// Self-test of the old files (.doc, .xls, .ppt), of passwords, and of what makes everyday work quick.
#include <windows.h>

#include <functional>

#include "app.h"
#include "docx.h"
#include "files.h"
#include "oldfile.h"
#include "oldopen.h"
#include "sheetui.h"
#include "slideui.h"
#include "xml.h"

extern std::vector<std::wstring> g_testInputs;

static void (*Check)(bool, const std::wstring&);
static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) {
    Check(got == want, what + (got == want ? L"" : L": expected \"" + want + L"\", got \"" + got + L"\""));
}
static void Has(const std::wstring& in, const std::wstring& what, const std::wstring& name) {
    Check(in.find(what) != std::wstring::npos, name + (in.find(what) != std::wstring::npos ? L"" : L": \"" + what + L"\" is not in \"" + in.substr(0, 600) + L"\""));
}
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

static std::wstring Words(const Document& d) {
    std::wstring s;
    for (auto& b : d.blocks) {
        if (!b.isTable) { if (b.p.heading) s += L"H" + std::to_wstring(b.p.heading) + L" "; if (b.p.list != LT_NONE) s += L"* "; for (auto& r : b.p.runs) s += (r.flags & RF_BOLD && !b.p.heading ? L"<b>" : L"") + r.text; s += L"\n"; continue; }
        for (auto& r : b.t.rows) { for (auto& c : r) { for (auto& p : c) for (auto& q : p.runs) s += q.text; s += L"|"; } s += L"\n"; }
    }
    return s;
}
static void TestOld(const std::wstring& dir) {
    if (!There(dir + L"\\sample.doc")) return;
    std::wstring err;
    Document d;
    bool ok = LoadDocx(dir + L"\\sample.doc", d, err);
    Check(ok && d.origin.old && d.origin.password.empty(), L"an old Word file (.doc) opens " + err);
    std::wstring w = Words(d);
    Has(w, L"H1 \x0CAE\x0CCA\x0CA6\x0CB2 \x0C85\x0CA7\x0CCD\x0CAF\x0CBE\x0CAF\n", L"its heading in Kannada");   // ಮೊದಲ ಅಧ್ಯಾಯ
    Has(w, L"This is <b>bold and italic text.", L"its bold letters");
    Has(w, L"* First point\n* Second point\n", L"its list");
    Has(w, L"Name|Place|Marks|\n\x0CB0\x0CBE\x0CAE|Ankola|45|\nSita|Sirsi|50|\n", L"its table");
    Has(w, L"H1 Second chapter\nThe end.\n", L"its last page");
    std::wstring to = dir + L"\\from_old.docx";
    d.origin.password = "\xE0\xB2\x97\xE0\xB3\x81\xE0\xB2\x9F\xE0\xB3\x8D\xE0\xB2\x9F\xE0\xB3\x81 9";                // ಗುಟ್ಟು 9
    Check(ok && SaveDocx(d, to, err), L"it is saved as a new file with a password " + err);
    std::string head;
    ReadWhole(to, head);
    Check(head.compare(0, 4, "\xD0\xCF\x11\xE0") == 0, L"the saved file is locked");
    Document e;
    g_testInputs = {L"wrong", L"\x0C97\x0CC1\x0C9F\x0CCD\x0C9F\x0CC1 9"};
    ok = LoadDocx(to, e, err);
    Check(ok && !e.origin.old && !e.origin.password.empty() && Words(e) == w, L"it opens with its password, after a wrong one " + err);
    g_testInputs.clear();

    xl::Workbook b;
    ok = b.Load(dir + L"\\sample.xls", err);
    Check(ok && b.origin.old && b.sheets.size() == 2, L"an old Excel file (.xls) opens " + err);
    if (ok) {
        Is(b.sheets[0].name + L" " + b.sheets[1].name, L"Marks Second", L"its sheets");
        Is(b.Shown(0, 1, 0) + L" " + b.Shown(0, 1, 1) + L" " + b.Shown(0, 1, 3), L"\x0CB0\x0CBE\x0CAE 45.00 95.5", L"its values and formats");
        Is(b.EditText(0, 1, 3) + L" " + b.EditText(0, 3, 3), L"=SUM(B2:C2) =INDEX(A2:A3,MATCH(MAX(D2:D3),D2:D3,0))", L"its formulas");
        Is(b.EditText(1, 0, 0) + L" " + b.Shown(1, 0, 0), L"=Marks!D3*2 260", L"a formula to another sheet");
        Is(b.Shown(0, 5, 0), L"26-12-2026", L"its date");
        Check(b.MergeAt(0, 6, 1) != nullptr, L"its joined cells");
        Has(b.CommentAt(0, 1, 1), L"Checked", L"its comment");
        to = dir + L"\\from_old.xlsx";
        b.origin.password = "abc";
        Check(b.Save(to, err), L"it is saved as a new workbook with a password " + err);
        xl::Workbook c;
        g_testInputs = {L"abc"};
        Check(c.Load(to, err) && c.Shown(0, 1, 3) == L"95.5", L"which opens again " + err);
        g_testInputs.clear();
    }
    pp::Deck k;
    ok = k.Load(dir + L"\\sample.ppt", err);
    Check(ok && k.origin.old && k.Count() == 3, L"an old PowerPoint file (.ppt) opens " + err);
    if (ok) {
        Is(k.Title(0) + L", " + k.Title(1), L"\x0CA8\x0CAE\x0CCD\x0CAE \x0CB6\x0CBE\x0CB2\x0CC6, Results", L"the titles of its slides");     // ನಮ್ಮ ಶಾಲೆ
        to = dir + L"\\from_old.pptx";
        Check(k.Save(to, err), L"it is saved as a new presentation " + err);
        pp::Deck c;
        Check(c.Load(to, err) && c.Count() == 3 && !c.origin.old, L"which opens again " + err);
    }
    // files that only call themselves so
    std::string page = "<html><body><table><tr><th>Name<th>Marks</tr><tr><td>Sita</td><td>50</td></tr></table></body></html>", tabs = "Name\tMarks\r\nSita\t50\r\n";
    WriteWhole(dir + L"\\web.xls", {&page});
    WriteWhole(dir + L"\\tabs.xls", {&tabs});
    for (auto n : {L"\\web.xls", L"\\tabs.xls"}) {
        xl::Workbook c;
        Check(c.Load(dir + n, err) && c.origin.old && c.Shown(0, 1, 0) == L"Sita" && c.Shown(0, 1, 1) == L"50", std::wstring(L"a table that calls itself .xls opens: ") + n + err);
    }
    // broken files end with words, not with a hang
    std::string bad;
    ReadWhole(dir + L"\\sample.doc", bad);
    for (size_t i = 600; i < bad.size(); i += 7) bad[i] = (char)(bad[i] ^ 0x55);
    WriteWhole(dir + L"\\bad.doc", {&bad});
    Document f;
    err.clear();
    ok = LoadDocx(dir + L"\\bad.doc", f, err);
    Check(ok || !err.empty(), L"a broken old file is refused with words");
}

void TestQuick(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestOld(dir);
}
