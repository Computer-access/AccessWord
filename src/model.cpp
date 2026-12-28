#include "model.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <set>

#include "chart.h"
#include "scripts.h"
#include "table.h"

bool SameFormat(const Run& a, const Run& b) {
    return a.kind == b.kind && a.flags == b.flags && a.halfPts == b.halfPts && a.font == b.font &&
           a.color == b.color && a.link == b.link;
}

uint16_t StepSize(uint16_t halfPts, int step) {
    static const int sizes[] = {8, 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 36, 48, 72};
    int hp = halfPts, n = hp;
    if (step == 2 || step == -2) n = hp + step;
    else if (step == 1) {
        n = (hp / 20 + 1) * 20;  // above 72: 80, 90, 100 ...
        for (int s : sizes) if (s * 2 > hp) { n = s * 2; break; }
    } else if (step == -1) {
        n = hp > 160 ? ((hp + 19) / 20 - 1) * 20 : hp - 2;
        if (hp > 16 && hp <= 160) for (int s : sizes) if (s * 2 < hp) n = s * 2;
    }
    return (uint16_t)std::max(2, std::min(3276, n));  // Word's limits: 1 to 1638 points
}

std::wstring Para::Text() const {
    std::wstring s;
    for (auto& r : runs) if (r.kind == RK_TEXT) s += r.text;
    return s;
}

bool Para::HasContent() const {
    for (auto& r : runs) if (r.kind != RK_TEXT || !r.text.empty()) return true;
    return false;
}

size_t Table::Columns() const {
    size_t c = 0;
    for (auto& r : rows) c = std::max(c, r.size());
    return c;
}

const Para& Block::First() const {
    static const Para empty;
    if (!isTable) return p;
    if (t.rows.empty() || t.rows[0].empty() || t.rows[0][0].empty()) return empty;
    return t.rows[0][0][0];
}

std::wstring Note::Text() const {
    std::wstring s;
    for (size_t i = 0; i < paras.size(); ++i) {
        if (i) s += L"\r\n";
        s += paras[i].Text();
    }
    size_t a = s.find_first_not_of(L" \t");
    return a == std::wstring::npos ? L"" : s.substr(a);
}

int Document::PageOfBlock(int b) const {
    auto it = std::upper_bound(pageStart.begin(), pageStart.end(), b);
    int p = (int)(it - pageStart.begin()) - 1;
    return p < 0 ? 0 : p;
}

uint8_t Document::LookOfPara(const std::string& styleId) const {
    const std::string& id = styleId.empty() ? normalStyle : styleId;
    if (headingStyles.count(id)) return 0;
    auto it = styleLook.find(id);
    return it == styleLook.end() || it->second.character ? 0 : it->second.on;
}

int Document::FontIndex(const std::wstring& name) {
    for (size_t i = 0; i < fonts.size(); ++i)
        if (_wcsicmp(fonts[i].c_str(), name.c_str()) == 0) return (int)i;
    fonts.push_back(name);
    return (int)fonts.size() - 1;
}

// ---------------------------------------------------------------- keeping details of edited parts
void KeepParaDetails(const Document& d, Para& n, const Para& o) {
    if (n.heading == o.heading) n.styleId = o.styleId;
    else if (!o.heading && !d.headingStyles.count(o.styleId) && !n.heading) n.styleId = o.styleId;
    if (n.list == o.list && n.listLevel == o.listLevel) n.numId = o.numId;
    n.extra = o.extra;
}

static bool CellEmpty(const std::vector<Para>& cell) {
    for (auto& p : cell) if (p.HasContent()) return false;
    return true;
}

// The text of a row, for comparing. The editor shows a row with merged cells filled up with
// empty cells, so empty cells at the end do not count.
static std::wstring RowText(const std::vector<std::vector<Para>>& row) {
    std::wstring s;
    for (auto& cell : row) {
        for (auto& p : cell) {
            for (auto& r : p.runs)
                s += r.kind == RK_TEXT ? r.text : L"\x01" + std::to_wstring(r.kind) + L"," + std::to_wstring(r.ref) + L"\x01";
            s += L'\r';
        }
        s += L'\x07';
    }
    while (!s.empty() && (s.back() == L'\r' || s.back() == L'\x07')) s.pop_back();
    return s;
}

int SameRows(const Table& a, const Table& b) {
    std::set<std::wstring> have;
    for (auto& r : b.rows) have.insert(RowText(r));
    int n = 0;
    for (auto& r : a.rows) n += (int)have.count(RowText(r));
    return n;
}

void KeepTableDetails(const Document& d, Table& n, const Table& o) {
    std::vector<std::pair<int, int>> typed;  // cells that were empty
    n.tblPr = o.tblPr;
    n.tblGrid = o.tblGrid;
    n.props.clear();
    // which old row each row comes from: the same rows at the start and the end, the rest in order
    int nn = (int)n.rows.size(), on = (int)o.rows.size(), pre = 0, suf = 0;
    while (pre < nn && pre < on && RowText(n.rows[pre]) == RowText(o.rows[pre])) ++pre;
    while (suf < nn - pre && suf < on - pre && RowText(n.rows[nn - 1 - suf]) == RowText(o.rows[on - 1 - suf])) ++suf;
    bool props = o.props.size() == o.rows.size();
    if (props) n.props.resize(nn);
    for (int i = 0; i < nn; ++i) {
        int q = i < pre ? i : i >= nn - suf ? i - nn + on : i < on - suf ? i : -1;
        if (q < 0) continue;  // a new row
        auto& row = n.rows[i];
        const auto& was = o.rows[q];
        for (size_t c = 0; c < row.size() && c < was.size(); ++c)
            for (size_t k = 0; k < row[c].size() && k < was[c].size(); ++k) KeepParaDetails(d, row[c][k], was[c][k]);
        if (!props || o.props[q].tc.size() != was.size() || row.size() < was.size()) continue;
        // the cells the editor added to fill the row go away again, unless something was typed there
        bool fill = true;
        for (size_t c = was.size(); c < row.size(); ++c) fill = fill && CellEmpty(row[c]);
        if (!fill) continue;  // then the merged cells of this row are divided, and nothing is lost
        row.resize(was.size());
        n.props[i] = o.props[q];
        for (size_t c = 0; c < row.size(); ++c)
            if (!CellEmpty(row[c]) && CellEmpty(was[c])) typed.push_back({i, (int)c});
    }
    // Word does not show the text of a cell that is merged with the one above or before it
    int textWidth = std::max(1440, d.page.width - d.page.left - d.page.right);
    for (auto& at : typed) {
        CellRegion g = RegionAt(n, at.first, at.second);
        bool left = RowHasProps(n, at.first) && n.props[at.first].covered[at.second];
        if (left || g.r1 != at.first) ShowHiddenCell(n, at.first, at.second, textWidth);
    }
    // the places a merged cell covers have no format of their own
    for (int r = 0; r < nn; ++r)
        for (size_t c = 0; c < n.rows[r].size(); ++c)
            if (RowHasProps(n, r) && n.props[r].covered[c]) n.rows[r][c].assign(1, Para());
}

// ---------------------------------------------------------------- numbering
template <class F>
static void ForEachPara(const Block& b, F f) {
    if (!b.isTable) { f(b.p); return; }
    for (auto& row : b.t.rows)
        for (auto& cell : row)
            for (auto& p : cell) f(p);
}

Numbers ComputeNumbers(const Document& d) {
    Numbers n;
    n.note.assign(d.notes.size(), 0);
    n.obj.assign(d.objs.size(), 0);
    int fn = 0, en = 0;
    int objCount[OK_KINDS] = {};
    for (int pg = 0; pg < d.PageCount(); ++pg) {
        if (d.fnSet.restart == 1) fn = 0;
        for (int b = d.PageBegin(pg); b < d.PageEnd(pg); ++b) {
            ForEachPara(d.blocks[b], [&](const Para& p) {
                for (auto& r : p.runs) {
                    if (r.kind == RK_NOTE && r.ref >= 0 && r.ref < (int)d.notes.size()) {
                        if (n.note[r.ref] == 0) n.note[r.ref] = d.notes[r.ref].endnote ? ++en : ++fn;
                    } else if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)d.objs.size()) {
                        if (n.obj[r.ref] == 0) n.obj[r.ref] = ++objCount[d.objs[r.ref].kind];
                    }
                }
            });
        }
    }
    return n;
}

static std::wstring Roman(int n, bool upper) {
    static const int val[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
    static const wchar_t* sym[] = {L"m", L"cm", L"d", L"cd", L"c", L"xc", L"l", L"xl", L"x", L"ix", L"v", L"iv", L"i"};
    std::wstring s;
    for (int i = 0; i < 13 && n > 0; ++i)
        while (n >= val[i]) { s += sym[i]; n -= val[i]; }
    if (upper) for (auto& c : s) c = (wchar_t)towupper(c);
    return s;
}

std::wstring NoteLabel(const Document& d, int number, bool endnote) {
    if (number <= 0) return L"?";
    if (endnote) return L"E" + std::to_wstring(number);
    switch (d.fnSet.format) {
    case 1: return Roman(number, false);
    case 2: return Roman(number, true);
    case 3:
    case 4: {
        std::wstring s;
        int k = number;
        while (k > 0) { --k; s.insert(s.begin(), (wchar_t)((d.fnSet.format == 3 ? L'a' : L'A') + k % 26)); k /= 26; }
        return s;
    }
    case 5:
        if (number <= 10) return std::wstring(number, L'*');
        return std::to_wstring(number);
    }
    return std::to_wstring(number);
}

std::wstring ObjKindName(ObjKind k) {
    switch (k) {
    case OK_CHART: return L"Chart";
    case OK_PICTURE: return L"Picture";
    case OK_COMMENT: return L"Comment";
    case OK_EQUATION: return L"Equation";
    case OK_TEXTBOX: return L"Text box";
    default: return L"Object";
    }
}

static std::wstring Clean(std::wstring s, size_t maxLen) {
    for (auto& c : s) {
        if (c == L'[') c = L'(';
        else if (c == L']') c = L')';
        else if (c < 32) c = L' ';
    }
    size_t a = s.find_first_not_of(L' ');
    s = a == std::wstring::npos ? L"" : s.substr(a);
    while (!s.empty() && s.back() == L' ') s.pop_back();
    if (s.size() > maxLen) s = s.substr(0, maxLen) + L"...";
    return s;
}

std::wstring MarkerText(const Document& d, const Run& r, const Numbers& n) {
    if (r.kind == RK_NOTE) {
        int num = (r.ref >= 0 && r.ref < (int)n.note.size()) ? n.note[r.ref] : 0;
        bool en = r.ref >= 0 && r.ref < (int)d.notes.size() && d.notes[r.ref].endnote;
        return L"[" + NoteLabel(d, num, en) + L"]";
    }
    if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)d.objs.size()) {
        const Obj& o = d.objs[r.ref];
        std::wstring s = L"[" + ObjKindName(o.kind) + L" " + std::to_wstring(n.obj[r.ref]);
        std::wstring what;
        if (o.kind == OK_COMMENT) what = o.text;
        else if (o.kind == OK_CHART) what = o.chart.title.empty() ? ChartTypeName(o.chart.type) : o.chart.title;
        else if (o.kind == OK_EQUATION || o.kind == OK_TEXTBOX) what = o.text;
        else what = o.alt;
        what = Clean(what, 60);
        if (!what.empty()) s += L": " + what;
        return s + L"]";
    }
    return L"[?]";
}

std::wstring ObjDescription(const Document& d, int i, int number) {
    const Obj& o = d.objs[i];
    std::wstring head = ObjKindName(o.kind) + L" " + std::to_wstring(number);
    switch (o.kind) {
    case OK_CHART: return head + L". " + ChartSummary(o.chart);
    case OK_PICTURE:
        return head + L": " + (o.alt.empty() ? std::wstring(L"no description. Shift+F8 adds one.") : Clean(o.alt, 2000));
    case OK_COMMENT:
        return head + (o.alt.empty() ? L"" : L" by " + Clean(o.alt, 100)) + (o.when.empty() ? L"" : L", " + o.when) + L": " + (o.text.empty() ? std::wstring(L"empty") : Clean(o.text, 4000));
    case OK_EQUATION:
    case OK_TEXTBOX: return head + L": " + (o.text.empty() ? std::wstring(L"empty") : Clean(o.text, 4000));
    default: return head + (o.alt.empty() ? L"" : L": " + Clean(o.alt, 2000));
    }
}

// ---------------------------------------------------------------- pagination
// Letters larger than usual take more room in both directions.
static double SizeOf(const Run& r) { return r.halfPts > 24 ? r.halfPts / 24.0 : 1.0; }
static double LineFactor(const Para& p) {
    double f = 1;
    for (auto& r : p.runs) if (r.kind == RK_TEXT) f = std::max(f, SizeOf(r));
    if (p.line > 0) f *= p.line / 240.0;
    return p.heading ? f * 1.5 : f;
}
static double ParaLines(const Para& p, int cpl) {
    double chars = 0, extra = 0;
    for (auto& r : p.runs) {
        if (r.kind == RK_TEXT) {
            chars += r.text.size() * SizeOf(r);
            for (wchar_t c : r.text) if (c == L'\v') extra += 1;
        } else if (r.kind == RK_OBJECT) {
            extra += 14;
        }
    }
    double lines = std::max(1.0, std::ceil(chars / cpl)) + extra;
    lines *= LineFactor(p);
    if (p.heading) lines += 1.0;
    return lines + 0.35;  // space after a paragraph
}

static int CharsPerLine(const Document& d) { return std::max(20, std::max(1440, d.page.width - d.page.left - d.page.right) / 125); }
double LinesPerPage(const Document& d) { return std::max(10.0, std::max(1440, d.page.height - d.page.top - d.page.bottom) / 290.0); }
static double BlockLines(const Block& b, int cpl) {
    if (!b.isTable) return ParaLines(b.p, cpl);
    double lines = 0;
    for (auto& row : b.t.rows) {
        double rowMax = 1;
        size_t cols = std::max<size_t>(1, row.size());
        for (auto& cell : row) {
            double c = 0;
            for (auto& p : cell) c += ParaLines(p, std::max(8, (int)(cpl / cols)));
            rowMax = std::max(rowMax, c);
        }
        lines += rowMax;
    }
    return lines + 0.5;
}
double PageLines(const Document& d, int page) {
    double n = 0;
    int cpl = CharsPerLine(d);
    for (int i = d.PageBegin(page); i < d.PageEnd(page); ++i) n += BlockLines(d.blocks[i], cpl);
    return n;
}
double LinesOf(const std::wstring& t, const Document& d) {
    double n = 0;
    size_t cpl = CharsPerLine(d);
    for (size_t a = 0; a <= t.size();) {
        size_t e = std::min(t.find(L'\r', a), t.size());
        n += std::max<size_t>(1, (e - a + cpl - 1) / cpl) + 0.35;
        for (size_t i = a; i < e; ++i) if (t[i] == L'\v') n += 1;
        a = e + 1;
    }
    return n;
}

static long TextLength(const std::wstring& t) {
    long n = 0;
    for (wchar_t c : t) if (c >= 32 || c == L'\t' || c == L'\v' || c == L'\n') ++n;
    return n;
}
long ParaLength(const Document& d, const Para& p, const Numbers& n) {
    long len = 0;
    for (auto& r : p.runs) len += r.kind == RK_TEXT ? TextLength(r.text) : (long)MarkerText(d, r, n).size();
    return len;
}
static bool HardAfter(const Block& b) { return !b.isTable && (b.p.brAfter || (!b.p.sectPr.empty() && b.p.sectNewPage)); }
bool SoftBreak(const Document& d, int page) {
    if (page <= 0 || page >= d.PageCount()) return false;
    int b = d.PageBegin(page);
    return !d.blocks[b].First().brBefore && !HardAfter(d.blocks[b - 1]);
}

// ---- a paragraph on two pages
void JoinPara(Para& a, const Para& b) {
    for (auto& r : b.runs) {
        if (!a.runs.empty() && a.runs.back().kind == RK_TEXT && r.kind == RK_TEXT && a.runs.back().link == r.link && SameFormat(a.runs.back(), r)) a.runs.back().text += r.text;
        else a.runs.push_back(r);
    }
    a.brAfter = b.brAfter;
    a.sectPr = b.sectPr;
    a.sectNewPage = b.sectNewPage;
    a.rbInside += b.rbInside;
}
static bool IsPart(const Document& d, size_t i) { return i > 0 && !d.blocks[i].isTable && d.blocks[i].p.cont && !d.blocks[i - 1].isTable; }
bool AnyParts(const Document& d) {
    for (int p = 1; p < d.PageCount(); ++p) if (IsPart(d, d.PageBegin(p))) return true;
    return false;
}
static void Rewrite(Block& b) { b.dirty = true; b.raw.clear(); b.runChanges.clear(); b.paraChanged = false; }
// Block i becomes the end of the one before it. The page starts are for the caller.
static void JoinAt(Document& d, int i, const std::vector<Spot*>& keep) {
    for (Spot* s : keep) {
        if (s->block < i) continue;
        if (s->block == i) s->off += ParaLength(d, d.blocks[i - 1].p, ComputeNumbers(d));
        --s->block;
    }
    JoinPara(d.blocks[i - 1].p, d.blocks[i].p);
    Rewrite(d.blocks[i - 1]);
    d.blocks.erase(d.blocks.begin() + i);
}
static void DropEmptyPages(Document& d) {
    for (int p = d.PageCount() - 1; p > 0; --p)
        if (d.PageBegin(p) >= d.PageEnd(p)) { d.pageStart.erase(d.pageStart.begin() + p); d.wordPage.erase(d.wordPage.begin() + p); }
}
void JoinParts(Document& d, const std::vector<Spot*>& keep) {
    if (!AnyParts(d)) return;
    for (int p = d.PageCount() - 1; p > 0; --p) {
        int b = d.PageBegin(p);
        if (!IsPart(d, b)) continue;
        JoinAt(d, b, keep);
        for (int q = p + 1; q < d.PageCount(); ++q) --d.pageStart[q];  // this page begins with what came after the part
    }
    DropEmptyPages(d);
}

// Where p is full after some lines: the run and the place in it, after a space if there is one near, else between two letters.
static bool CutPara(const Para& p, double room, int cpl, size_t& run, size_t& at) {
    double lines = std::floor((room - 0.35) / LineFactor(p) + 1e-6), chars = 0, extra = 0;
    if (lines < 1) return false;
    std::wstring t;
    std::vector<std::pair<size_t, size_t>> from;  // the place of each letter of t; a note or an object is one letter
    bool full = false;
    for (size_t k = 0; k < p.runs.size() && !full; ++k) {
        const Run& r = p.runs[k];
        if (r.kind != RK_TEXT) {
            if (r.kind == RK_OBJECT) extra += 14;
            full = std::ceil(chars / cpl) + extra > lines;
            t += L'\xFFFC';
            from.push_back({k, 0});
            continue;
        }
        for (size_t i = 0; i < r.text.size(); ++i) {
            chars += SizeOf(r);
            if (r.text[i] == L'\v') extra += 1;
            if (std::ceil(chars / cpl) + extra > lines) { full = true; from.push_back({k, i}); break; }
            t += r.text[i];
            from.push_back({k, i});
        }
        if (full) t += r.text.substr(from.back().second, 40);
    }
    if (!full) return false;
    size_t n = from.size() - 1, c = n;  // the first letter without room
    while (c > 0 && n - c < 300 && t[c - 1] != L' ' && t[c - 1] != L'\t' && t[c - 1] != L'\v') --c;
    if (c == 0 || n - c >= 300) {
        long a = (long)(n > 40 ? n - 40 : 0), b = (long)std::min(t.size(), n + 40);
        std::vector<char> st = LetterStops(t, a, b);
        for (c = n; c > (size_t)a && !st[c - a]; --c) {}
        if (c == 0) return false;
    }
    run = from[c].first;
    at = from[c].second;
    return true;
}
struct PageCut { int block = 0; size_t run = 0, at = 0; bool inside = false; };  // the next page begins with this block, or inside it
static bool CutOf(const Document& d, int page, double limit, PageCut& cut) {
    int a = d.PageBegin(page), b = d.PageEnd(page), cpl = CharsPerLine(d);
    double used = 0, all = LinesPerPage(d);
    for (int k = a; k < b; ++k) {
        const Block& q = d.blocks[k];
        double n = BlockLines(q, cpl), room = limit - used;
        used += n;
        if (used <= limit + 1e-6) continue;
        cut.block = k;
        // Only a long paragraph is divided, and only one that is written again anyway: the original of the others stays as it is.
        if (q.dirty && !q.isTable && !q.p.heading && n > all / 2 && (k == a || room > 2.5) && CutPara(q.p, room, cpl, cut.run, cut.at)) { cut.inside = true; return true; }
        if (k > a) return true;
        if (k + 1 >= b) return false;
        cut.block = k + 1;
        return true;
    }
    return false;
}
static long OffsetOf(const Document& d, const Para& p, size_t run, size_t at) {
    Para q;
    q.runs.assign(p.runs.begin(), p.runs.begin() + run);
    return ParaLength(d, q, ComputeNumbers(d)) + (at ? TextLength(p.runs[run].text.substr(0, at)) : 0);
}
bool FindCut(const Document& d, int page, double limit, Spot& s) {
    PageCut c;
    if (!CutOf(d, page, limit, c)) return false;
    s = {c.block, c.inside ? OffsetOf(d, d.blocks[c.block].p, c.run, c.at) : 0};
    return true;
}
void FlowPages(Document& d, int page, double limit, Spot* keep) {
    std::vector<Spot*> spots;
    if (keep) spots.push_back(keep);
    for (int p = page; p < d.PageCount(); ++p) {
        PageCut c;
        if (!CutOf(d, p, limit, c)) return;
        if (c.inside) {
            Block& x = d.blocks[c.block];
            long off = OffsetOf(d, x.p, c.run, c.at);
            Block y;
            y.p = x.p;
            y.p.runs.assign(x.p.runs.begin() + c.run, x.p.runs.end());
            if (c.at) y.p.runs[0].text.erase(0, c.at);
            y.p.cont = true;
            y.p.brBefore = y.p.rbAtStart = false;
            y.p.list = LT_NONE;  // no second sign or number
            y.p.numId = 0;
            y.p.indFirst = 0;
            y.p.spBefore = 0;
            y.p.rbInside = 0;
            x.p.runs.resize(c.run + (c.at ? 1 : 0));
            if (c.at) x.p.runs.back().text.resize(c.at);
            x.p.brAfter = x.p.sectNewPage = false;
            x.p.sectPr.clear();
            x.p.rbInside = 0;
            Rewrite(x);
            for (Spot* s : spots) {
                if (s->block > c.block) ++s->block;
                else if (s->block == c.block && s->off >= off) { ++s->block; s->off -= off; }
            }
            d.blocks.insert(d.blocks.begin() + ++c.block, std::move(y));
            for (int q = p + 1; q < d.PageCount(); ++q) ++d.pageStart[q];
        }
        d.modified = true;
        if (p + 1 >= d.PageCount() || !SoftBreak(d, p + 1)) {
            d.pageStart.insert(d.pageStart.begin() + p + 1, c.block);
            d.wordPage.insert(d.wordPage.begin() + p + 1, d.wordPage[p] + 1);
            for (int q = p + 2; q < d.PageCount(); ++q) d.wordPage[q] = std::max(d.wordPage[q], d.wordPage[q - 1] + 1);
            limit = LinesPerPage(d);
            continue;
        }
        limit = std::max(LinesPerPage(d), PageLines(d, p + 1));  // a page from Word can have a little more than the estimate
        int was = d.PageBegin(p + 1);
        d.pageStart[p + 1] = c.block;
        if (IsPart(d, was) && was > c.block) {  // the rest of a paragraph whose beginning came along
            JoinAt(d, was, spots);
            for (int q = p + 2; q < d.PageCount(); ++q) --d.pageStart[q];
        }
    }
}

void Paginate(Document& d, bool useWord, Spot* keep) {
    if (keep) JoinParts(d, {keep}); else JoinParts(d);
    if (!d.blocks.empty()) d.blocks[0].p.cont = false;
    d.pageStart.clear();
    d.wordPage.clear();
    if (d.blocks.empty()) { d.blocks.emplace_back(); d.blocks.back().dirty = true; }
    d.pageStart.push_back(0);
    d.wordPage.push_back(1);
    if (useWord && d.hasWordPages) {
        int printed = 1, pending = 0;
        for (size_t i = 0; i < d.blocks.size(); ++i) {
            const Block& b = d.blocks[i];
            const Para& f = b.First();
            int start = f.rbAtStart ? 1 : 0;
            if (i > 0 && (start || pending)) {
                printed += pending + start;
                d.pageStart.push_back((int)i);
                d.wordPage.push_back(printed);
                pending = 0;
            }
            int inside = 0;
            ForEachPara(b, [&](const Para& p) { inside += p.rbInside; if (&p != &f && p.rbAtStart) ++inside; });
            pending += inside;
        }
        return;
    }
    int cpl = CharsPerLine(d);
    double perPage = LinesPerPage(d);
    double used = 0;
    bool forceNext = false;
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        const Block& b = d.blocks[i];
        double lines = BlockLines(b, cpl);
        bool hard = forceNext || b.First().brBefore;
        if (i > 0 && (hard || (used > 0 && used + lines > perPage))) {
            d.pageStart.push_back((int)i);
            d.wordPage.push_back((int)d.pageStart.size());
            used = 0;
        }
        used += lines;
        forceNext = HardAfter(b);
    }
    bool changed = d.modified;
    for (int p = 0; p < d.PageCount(); ++p) FlowPages(d, p, perPage, keep);  // paragraphs longer than a page
    d.modified = changed;
}
