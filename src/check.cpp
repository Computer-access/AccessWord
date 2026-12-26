#include "check.h"

#include <richedit.h>
#include <vector>

#include "ownedit.h"
#include "render.h"

namespace {

Run Words(const wchar_t* t, uint8_t flags = 0) {
    Run r;
    r.text = t;
    r.flags = flags;
    return r;
}

Block Paragraph(std::vector<Run> runs) {
    Block b;
    b.p.runs = std::move(runs);
    return b;
}

// A page with a heading, formats, Indian scripts, a footnote mark, lists, indents and a table.
Document TestPage(const RenderOptions& o) {
    Document d;
    d.displayFont = o.font;
    Block h = Paragraph({Words(L"Heading")});
    h.p.heading = 2;
    d.blocks.push_back(h);
    Run big = Words(L"big red");
    big.halfPts = (uint16_t)(o.halfPts + 12);
    big.color = 0xC00000;
    d.blocks.push_back(Paragraph({Words(L"Plain "), Words(L"bold", RF_BOLD), Words(L" and "), Words(L"slanted", RF_ITALIC), Words(L", "),
                                  Words(L"under", RF_UNDERLINE), Words(L" x"), Words(L"2", RF_SUPER), Words(L" "), big, Words(L"\tafter a tab\vnew line")}));
    Note n;
    n.paras.resize(1);
    d.notes.push_back(n);
    Run mark;
    mark.kind = RK_NOTE;
    mark.ref = 0;
    d.blocks.push_back(Paragraph({Words(L"\x0C95\x0CCD\x0CB7\x0CAE\x0CC6 \x0928\x092E\x0938\x094D\x0924\x0947"), mark, Words(L" end")}));
    Block c = Paragraph({Words(L"In the middle")});
    c.p.align = AL_CENTER;
    c.p.line = 360;
    c.p.spAfter = 160;
    d.blocks.push_back(c);
    Block l = Paragraph({Words(L"A point")});
    l.p.list = LT_BULLET;
    d.blocks.push_back(l);
    l = Paragraph({Words(L"A number")});
    l.p.list = LT_NUMBER;
    d.blocks.push_back(l);
    Block in = Paragraph({Words(L"Indented")});
    in.p.indLeft = 720;
    in.p.indFirst = -360;
    d.blocks.push_back(in);
    Block t;
    t.isTable = true;
    for (int r = 0; r < 2; ++r) {
        t.t.rows.emplace_back();
        for (int k = 0; k < 3; ++k) {
            Para p;
            if (r + k) p.runs.push_back(Words((std::wstring(L"cell ") + (wchar_t)(L'0' + r) + (wchar_t)(L'0' + k)).c_str()));
            t.t.rows.back().push_back({p});
        }
    }
    d.blocks.push_back(t);
    d.blocks.push_back(Paragraph({Words(L"Last words")}));
    d.pageStart = {0};
    d.wordPage = {1};
    return d;
}

}  // namespace

bool EditorWorks(HWND edit, HWND second, std::wstring& why) {
    if (!edit || !second) { why = L"the part is missing"; return false; }
    RenderOptions o;
    Document d = TestPage(o);
    RenderMap map;
    Numbers nums = ComputeNumbers(d);
    StreamInRtf(edit, RenderRtf(d, 0, (int)d.blocks.size(), nums, o, map), false);
    auto same = [&](HWND h, const wchar_t* what) {
        std::vector<Block> b = ReadBack(h, d, map, o);
        if (b.size() != d.blocks.size()) { why = std::wstring(what) + L": paragraphs or tables are lost"; return false; }
        for (size_t i = 0; i < b.size(); ++i)
            if (!SameBlock(b[i], d.blocks[i], o.halfPts)) { why = std::wstring(what) + L": part " + std::to_wstring(i + 1) + L" of the page is not the same"; return false; }
        return true;
    };
    bool ok = same(edit, L"showing a page");
    if (ok) {
        StreamInRtf(second, StreamOutRtf(edit), false);
        ok = same(second, L"reading a page");
    }
    if (ok) {
        // typing, places in the text and undo
        std::wstring t = RawText(edit);
        LONG at = (LONG)t.find(L"bold");
        CHARRANGE in{at, at}, now{-1, -1};
        SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
        SendMessageW(edit, EM_EXSETSEL, 0, (LPARAM)&in);
        SendMessageW(edit, EM_REPLACESEL, TRUE, (LPARAM)L"xy");
        SendMessageW(edit, EM_EXGETSEL, 0, (LPARAM)&now);
        std::wstring u = RawText(edit);
        if (u != t.substr(0, at) + L"xy" + t.substr(at) || now.cpMin != at + 2 || now.cpMax != at + 2) { why = L"typing: the text is in the wrong place"; ok = false; }
        SendMessageW(edit, EM_UNDO, 0, 0);
        if (ok && RawText(edit) != t) { why = L"undo does not bring the text back"; ok = false; }
        if (ok && (EditLineIndex(edit, 0) != 0 || EditLineIndex(edit, 1) != 8 || SendMessageW(edit, EM_EXLINEFROMCHAR, 0, 9) != 1)) { why = L"lines are counted in another way"; ok = false; }
    }
    SetWindowTextW(edit, L"");
    SetWindowTextW(second, L"");
    SendMessageW(edit, EM_EMPTYUNDOBUFFER, 0, 0);
    SendMessageW(edit, EM_SETMODIFY, FALSE, 0);
    return ok;
}
