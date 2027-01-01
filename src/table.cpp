#include "table.h"

#include <algorithm>
#include <cstring>

#include "xml.h"

// value of an attribute of the first element with this name, or def when there is none
static int ElementInt(const std::string& xml, const char* name, int def) {
    if (xml.empty()) return def;
    XmlReader r(xml);
    XTok t;
    while (r.Next(t)) if (t.type == XTok::START && t.name == name) return ToInt(t.Attr("w:val"), def);
    return def;
}

static const int kMaxCols = 63;  // Word's limit
static int TcSpan(const std::string& tcPr) { return std::max(1, std::min(kMaxCols, ElementInt(tcPr, "w:gridSpan", 1))); }

enum { VM_NONE, VM_START, VM_BELOW };

static int VMerge(const std::string& tcPr) {
    size_t a = tcPr.find("<w:vMerge");
    if (a == std::string::npos) return VM_NONE;
    size_t e = tcPr.find('>', a);
    return e != std::string::npos && tcPr.substr(a, e - a).find("restart") != std::string::npos ? VM_START : VM_BELOW;
}

// w:tcPr with this span, width (0: as it was) and vertical merge; everything else stays.
static std::string SetTc(const std::string& tcPr, int span, int width, int vm) {
    std::string head, rest, oldWidth, first;
    if (!tcPr.empty()) {
        XmlReader r(tcPr);
        XTok t;
        while (r.Next(t) && t.type != XTok::START) {}
        bool open = t.type == XTok::START && !t.selfClose;
        while (open && r.Next(t)) {
            if (t.type != XTok::START) continue;
            std::string name(t.name);
            size_t b = t.begin, e = r.SkipElement(t);
            std::string x = tcPr.substr(b, e - b);
            if (name == "w:cnfStyle") first = x;
            else if (name == "w:tcW") oldWidth = x;
            else if (name != "w:gridSpan" && name != "w:hMerge" && name != "w:vMerge") rest += x;
        }
    }
    std::string x = "<w:tcPr>" + first;
    x += width > 0 ? "<w:tcW w:w=\"" + std::to_string(width) + "\" w:type=\"dxa\"/>" : oldWidth;
    if (span > 1) x += "<w:gridSpan w:val=\"" + std::to_string(span) + "\"/>";
    if (vm == VM_START) x += "<w:vMerge w:val=\"restart\"/>";
    else if (vm == VM_BELOW) x += "<w:vMerge/>";
    return x + rest + "</w:tcPr>";
}

static std::vector<int> GridCols(const std::string& tblGrid) {
    std::vector<int> w;
    if (tblGrid.empty()) return w;
    XmlReader r(tblGrid);
    XTok k;
    while (r.Next(k)) {
        if (k.type != XTok::START) continue;
        if (k.name == "w:tblGridChange") r.SkipElement(k);
        else if (k.name == "w:gridCol") w.push_back(ToInt(k.Attr("w:w")));
    }
    return w;
}

static std::vector<int> GridWidths(const Table& t, int cols, int textWidth) {
    std::vector<int> w = GridCols(t.tblGrid);
    if ((int)w.size() != cols || std::find_if(w.begin(), w.end(), [](int v) { return v <= 0; }) != w.end())
        w.assign(cols, cols > 0 ? textWidth / cols : 0);
    return w;
}

// The number in <name w:val="n"/> of a w:trPr; 0 takes the element away.
static void SetTrInt(std::string& tr, const std::string& name, int n) {
    size_t a = tr.find("<" + name + " ");
    size_t e = a == std::string::npos ? a : tr.find('>', a);
    if (e == std::string::npos || tr[e - 1] != '/') return;
    tr.replace(a, e + 1 - a, n > 0 ? "<" + name + " w:val=\"" + std::to_string(n) + "\"/>" : "");
}

void NormalizeGrid(Table& t) {
    if (t.props.size() != t.rows.size()) return;
    std::vector<int> w = GridCols(t.tblGrid);
    // where the cells of each row start, in columns of the file's grid; the last one is the end
    std::vector<std::vector<int>> starts(t.rows.size());
    int grid = (int)w.size();
    for (size_t r = 0; r < t.rows.size(); ++r) {
        auto& p = t.props[r];
        if (p.tc.size() != t.rows[r].size()) continue;
        int at = std::max(0, std::min(kMaxCols, ElementInt(p.tr, "w:gridBefore", 0)));
        for (auto& tc : p.tc) { starts[r].push_back(at); at += TcSpan(tc); }
        starts[r].push_back(at);
        grid = std::max(grid, at);
    }
    std::vector<char> used(grid + 1, 0);
    used[0] = used[grid] = 1;
    for (auto& s : starts) for (int k : s) used[k] = 1;
    // edges closer than 2 mm are one edge, when no row has a cell between them
    bool widths = (int)w.size() == grid;
    std::vector<int> col(grid + 1, 0), place(grid + 1, 0);
    for (int k = 0; k < grid; ++k) place[k + 1] = place[k] + (widths ? std::max(0, w[k]) : 1000);
    std::vector<int> first(1, 0);  // the edge of the file each new edge starts at
    for (int k = 1; k <= grid; ++k) {
        col[k] = (int)first.size() - 1;
        if (!used[k]) continue;
        bool apart = place[k] - place[first.back()] >= 115 || first.size() == 1;
        for (auto& s : starts) {
            int n = 0;
            for (size_t q = 0; !apart && q < s.size(); ++q) n += s[q] >= first.back() && s[q] <= k;
            apart = apart || n > 1;
        }
        if (apart) { first.push_back(k); col[k] = (int)first.size() - 1; }
    }
    int cols = (int)first.size() - 1;
    if (cols < grid && widths) {
        t.tblGrid = "<w:tblGrid>";
        for (int c = 0; c < cols; ++c)
            t.tblGrid += "<w:gridCol w:w=\"" + std::to_string(place[c + 1 < cols ? first[c + 1] : grid] - place[first[c]]) + "\"/>";
        t.tblGrid += "</w:tblGrid>";
    }
    if (cols > kMaxCols) return;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        auto& p = t.props[r];
        auto& s = starts[r];
        p.covered.clear();
        if (s.empty()) continue;
        std::vector<std::vector<Para>> row;
        std::vector<std::string> tc, raw;
        p.raw.resize(p.tc.size());
        auto cover = [&](int n) { for (; n > 0; --n) { row.emplace_back(1); tc.emplace_back(); raw.emplace_back(); p.covered.push_back(1); } };
        cover(col[s[0]]);
        if (cols < grid) {
            SetTrInt(p.tr, "w:gridBefore", col[s[0]]);
            SetTrInt(p.tr, "w:gridAfter", cols - col[s.back()]);
        }
        for (size_t c = 0; c < t.rows[r].size(); ++c) {
            int span = col[s[c + 1]] - col[s[c]];
            row.push_back(std::move(t.rows[r][c]));
            tc.push_back(span == s[c + 1] - s[c] ? std::move(p.tc[c]) : SetTc(p.tc[c], span, 0, VMerge(p.tc[c])));
            raw.push_back(std::move(p.raw[c]));
            p.covered.push_back(0);
            cover(span - 1);
        }
        t.rows[r] = std::move(row);
        p.tc = std::move(tc);
        p.raw = std::move(raw);
    }
}

bool RowHasProps(const Table& t, int r) {
    return t.props.size() == t.rows.size() && r >= 0 && r < (int)t.rows.size() && t.props[r].tc.size() == t.rows[r].size() &&
           t.props[r].covered.size() == t.rows[r].size();
}

// first and last column of the cell at c in one row
static void Span(const Table& t, int r, int c, int& c1, int& c2) {
    c1 = c2 = c;
    if (!RowHasProps(t, r) || c < 0 || c >= (int)t.rows[r].size()) return;
    auto& cov = t.props[r].covered;
    while (c1 > 0 && cov[c1]) --c1;
    if (cov[c1]) { c1 = c; return; }  // columns left out at the start of the row
    while (c2 + 1 < (int)cov.size() && cov[c2 + 1]) ++c2;
}

CellRegion RegionAt(const Table& t, int r, int c) {
    CellRegion g{r, c, r, c};
    if (!RowHasProps(t, r) || c < 0 || c >= (int)t.rows[r].size()) return g;
    Span(t, r, c, g.c1, g.c2);
    auto vm = [&](int row) {
        int a, b;
        if (!RowHasProps(t, row) || g.c1 >= (int)t.rows[row].size()) return (int)VM_NONE;
        Span(t, row, g.c1, a, b);
        return a == g.c1 && b == g.c2 ? VMerge(t.props[row].tc[g.c1]) : (int)VM_NONE;
    };
    int here = vm(r);
    if (here == VM_NONE) return g;
    while (g.r1 > 0 && vm(g.r1) == VM_BELOW && vm(g.r1 - 1) != VM_NONE) --g.r1;
    while (vm(g.r2 + 1) == VM_BELOW) ++g.r2;
    return g;
}

std::vector<std::vector<CellRegion>> AllRegions(const Table& t) {
    std::vector<std::vector<CellRegion>> all(t.rows.size());
    for (int r = 0; r < (int)t.rows.size(); ++r) {
        int cols = (int)t.rows[r].size();
        all[r].resize(cols);
        for (int c = 0; c < cols; ++c) {
            CellRegion g{r, c, r, c};
            Span(t, r, c, g.c1, g.c2);
            all[r][c] = g;
        }
    }
    // cells merged down: from the bottom up each cell learns where its region ends, then its start
    auto vm = [&](int r, int c) { return RowHasProps(t, r) ? VMerge(t.props[r].tc[c]) : (int)VM_NONE; };
    auto joined = [&](int r, int c) {  // the cell that starts at r, c goes on from the row above
        if (r == 0 || c >= (int)all[r - 1].size() || vm(r, c) != VM_BELOW || vm(r - 1, c) == VM_NONE) return false;
        return all[r - 1][c].c1 == c && all[r - 1][c].c2 == all[r][c].c2;
    };
    for (int r = 1; r < (int)all.size(); ++r)
        for (int c = 0; c < (int)all[r].size(); ++c)
            if (all[r][c].c1 == c && joined(r, c))
                for (int k = c; k <= all[r][c].c2; ++k) all[r][k].r1 = all[r - 1][k].r1;
    for (int r = (int)all.size() - 1; r > 0; --r)
        for (int c = 0; c < (int)all[r].size(); ++c)
            if (all[r][c].r1 < r) all[r - 1][c].r2 = all[r][c].r2;
    return all;
}

CellRegion WholeRegion(const Table& t, CellRegion g) {
    for (bool more = true; more;) {
        more = false;
        CellRegion was = g;
        for (int r = was.r1; r <= was.r2; ++r)
            for (int c = was.c1; c <= was.c2; ++c) {
                CellRegion m = RegionAt(t, r, c);
                g.r1 = std::min(g.r1, m.r1);
                g.c1 = std::min(g.c1, m.c1);
                g.r2 = std::max(g.r2, m.r2);
                g.c2 = std::max(g.c2, m.c2);
            }
        more = !(g == was);
    }
    return g;
}

// Every row gets all the columns of the grid, and properties for each cell.
static void FillGrid(Table& t, const std::vector<int>& w) {
    if (t.props.size() != t.rows.size()) t.props.assign(t.rows.size(), {});
    for (size_t r = 0; r < t.rows.size(); ++r) {
        if (!RowHasProps(t, (int)r)) {
            t.props[r] = {};
            t.props[r].tc.resize(t.rows[r].size());
            t.props[r].covered.assign(t.rows[r].size(), 0);
            for (size_t c = 0; c < t.rows[r].size(); ++c) t.props[r].tc[c] = SetTc("", 1, w[c], VM_NONE);
        }
        while (t.rows[r].size() < w.size()) {
            t.props[r].tc.push_back(SetTc("", 1, w[t.rows[r].size()], VM_NONE));
            t.props[r].covered.push_back(0);
            t.rows[r].emplace_back(1);
            SetTrInt(t.props[r].tr, "w:gridAfter", 0);
        }
    }
}

static int Sum(const std::vector<int>& w, int c1, int c2) {
    int s = 0;
    for (int c = c1; c <= c2; ++c) s += w[c];
    return s;
}

bool MergeRegion(Table& t, CellRegion g, int textWidth) {
    int rows = (int)t.rows.size(), cols = (int)t.Columns();
    if (g.r1 < 0 || g.c1 < 0 || g.r2 >= rows || g.c2 >= cols) return false;
    std::vector<int> w = GridWidths(t, cols, textWidth);
    FillGrid(t, w);
    g = WholeRegion(t, g);
    for (int r = g.r1; r <= g.r2; ++r)  // not the columns a row leaves out at its start
        if (RowHasProps(t, r) && g.c1 < (int)t.rows[r].size() && t.props[r].covered[g.c1] && RegionAt(t, r, g.c1).c1 == g.c1) return false;
    if (!g.Merged() || RegionAt(t, g.r1, g.c1) == g) return false;
    std::vector<Para> all;
    for (int r = g.r1; r <= g.r2; ++r)
        for (int c = g.c1; c <= g.c2; ++c) {
            auto& cell = t.rows[r][c];
            bool text = false;
            for (auto& p : cell) text = text || p.HasContent();
            if (text) for (auto& p : cell) all.push_back(std::move(p));
            else if (r == g.r1 && c == g.c1) all = cell;  // its format, until there is text
            cell.assign(1, Para());
        }
    if (all.size() > 1 && !all[0].HasContent()) {
        size_t n = 0;
        while (n + 1 < all.size() && !all[n].HasContent()) ++n;
        all.erase(all.begin(), all.begin() + n);
    }
    t.rows[g.r1][g.c1] = std::move(all);
    for (int r = g.r1; r <= g.r2; ++r) {
        auto& p = t.props[r];
        int vm = g.r2 == g.r1 ? VM_NONE : r == g.r1 ? VM_START : VM_BELOW;
        p.tc[g.c1] = SetTc(p.tc[g.c1], g.c2 - g.c1 + 1, Sum(w, g.c1, g.c2), vm);
        for (int c = g.c1 + 1; c <= g.c2; ++c) { p.tc[c].clear(); p.covered[c] = 1; }
    }
    return true;
}

bool SplitRegion(Table& t, int r, int c, int textWidth) {
    CellRegion g = RegionAt(t, r, c);
    if (!g.Merged()) return false;
    std::vector<int> w = GridWidths(t, (int)t.Columns(), textWidth);
    for (int q = g.r1; q <= g.r2; ++q) {
        auto& p = t.props[q];
        std::string own = p.tc[g.c1];
        for (int k = g.c1; k <= g.c2; ++k) {
            p.tc[k] = SetTc(own, 1, w[k], VM_NONE);
            p.covered[k] = 0;
        }
    }
    return true;
}

void ShowHiddenCell(Table& t, int r, int c, int textWidth) {
    if (!RowHasProps(t, r) || c >= (int)t.rows[r].size()) return;
    CellRegion g = RegionAt(t, r, c);
    auto& p = t.props[r];
    if (g.c1 == c && !p.covered[c]) {  // under a cell it is merged with
        if (g.r1 < r) p.tc[c] = SetTc(p.tc[c], g.c2 - g.c1 + 1, 0, VM_NONE);
        return;
    }
    if (g.c1 == c) { p = {}; return; }  // a column left out at the start: the row gets plain cells
    if (g.r1 == r && g.r2 > r) { SplitRegion(t, r, c, textWidth); return; }
    std::vector<int> w = GridWidths(t, (int)t.Columns(), textWidth);
    std::string own = p.tc[g.c1];
    p.tc[g.c1] = SetTc(own, c - g.c1, Sum(w, g.c1, c - 1), VM_NONE);
    p.tc[c] = SetTc(own, g.c2 - c + 1, Sum(w, c, g.c2), VM_NONE);
    p.covered[c] = 0;
}

// ---------------------------------------------------------------- rows and columns
// An empty cell that looks like this one: the alignment and indents of its first paragraph.
static std::vector<Para> EmptyLike(const std::vector<Para>& cell) {
    std::vector<Para> v(1);
    if (cell.empty()) return v;
    const Para& p = cell[0];
    v[0].align = p.align;
    v[0].jc = p.jc;
    v[0].line = p.line;
    v[0].spacing = p.spacing;
    v[0].spBefore = p.spBefore;
    v[0].spAfter = p.spAfter;
    if (!p.heading) v[0].styleId = p.styleId;
    return v;
}
static void ClearRaw(Table::RowProps& p) { p.raw.assign(p.tc.size(), ""); p.sign.assign(p.tc.size(), 0); }

void InsertTableRow(Table& t, int at, int like, int textWidth) {
    int cols = (int)t.Columns(), rows = (int)t.rows.size();
    if (at < 0 || at > rows || like < 0 || like >= rows) return;
    bool props = t.props.size() == t.rows.size() && !t.props.empty();
    if (props) FillGrid(t, GridWidths(t, cols, textWidth));
    std::vector<std::vector<Para>> row;
    for (int c = 0; c < cols; ++c) row.push_back(c < (int)t.rows[like].size() ? EmptyLike(t.rows[like][c]) : std::vector<Para>(1));
    if (props) {
        Table::RowProps p;
        const Table::RowProps& from = t.props[like];
        p.tr = from.tr;
        SetTrInt(p.tr, "w:tblHeader", 0);
        for (const char* h : {"<w:tblHeader/>", "<w:tblHeader w:val=\"true\"/>", "<w:tblHeader w:val=\"1\"/>"}) { size_t k = p.tr.find(h); if (k != std::string::npos) p.tr.erase(k, strlen(h)); }
        p.covered = from.covered;
        for (int c = 0; c < cols; ++c) {
            if (from.covered[c]) { p.tc.emplace_back(); continue; }
            CellRegion g = RegionAt(t, like, c);
            bool through = g.r1 < at && at <= g.r2;  // a cell merged down over the place of the new row
            p.tc.push_back(SetTc(from.tc[c], g.c2 - g.c1 + 1, 0, through ? VM_BELOW : VM_NONE));
        }
        ClearRaw(p);
        t.props.insert(t.props.begin() + at, std::move(p));
    }
    t.rows.insert(t.rows.begin() + at, std::move(row));
}

void DeleteTableRows(Table& t, int from, int to) {
    int rows = (int)t.rows.size();
    from = std::max(0, from);
    to = std::min(to, rows - 1);
    if (from > to) return;
    bool props = t.props.size() == t.rows.size() && !t.props.empty();
    if (props && to + 1 < rows && RowHasProps(t, to + 1))
        for (int c = 0; c < (int)t.rows[to + 1].size(); ++c) {
            CellRegion g = RegionAt(t, to + 1, c);
            if (g.c1 != c || t.props[to + 1].covered[c] || g.r1 < from || g.r1 > to) continue;
            // the cell begins in a row that goes: its text and its beginning are in the next row now
            t.rows[to + 1][c] = std::move(t.rows[g.r1][c]);
            t.props[to + 1].tc[c] = SetTc(t.props[g.r1].tc[c], g.c2 - g.c1 + 1, 0, g.r2 > to + 1 ? VM_START : VM_NONE);
            if (c < (int)t.props[to + 1].raw.size()) t.props[to + 1].raw[c].clear();
        }
    t.rows.erase(t.rows.begin() + from, t.rows.begin() + to + 1);
    if (props) t.props.erase(t.props.begin() + from, t.props.begin() + to + 1);
}

// After columns came or went: the grid and the width of every cell. w: the widths, in twips.
static void SetWidths(Table& t, const std::vector<int>& w) {
    if (!t.tblGrid.empty() || !t.props.empty()) {
        t.tblGrid = "<w:tblGrid>";
        for (int x : w) t.tblGrid += "<w:gridCol w:w=\"" + std::to_string(x) + "\"/>";
        t.tblGrid += "</w:tblGrid>";
    }
    for (int r = 0; r < (int)t.props.size(); ++r) {
        auto& p = t.props[r];
        int before = 0;
        while (before < (int)p.covered.size() && p.covered[before]) ++before;
        for (int c = before; c < (int)p.tc.size(); ++c) {
            if (p.covered[c]) continue;
            int e = c;
            while (e + 1 < (int)p.covered.size() && p.covered[e + 1]) ++e;
            p.tc[c] = SetTc(p.tc[c], e - c + 1, Sum(w, c, e), VMerge(p.tc[c]));
        }
        SetTrInt(p.tr, "w:gridBefore", before);
        ClearRaw(p);
    }
}

void InsertTableColumn(Table& t, int at, int like, int textWidth) {
    int cols = (int)t.Columns();
    if (at < 0 || at > cols || cols >= kMaxCols || like < 0 || like >= cols) return;
    std::vector<int> w = GridWidths(t, cols, textWidth);
    bool props = t.props.size() == t.rows.size() && !t.props.empty();
    if (props) FillGrid(t, w);
    for (int r = 0; r < (int)t.rows.size(); ++r) {
        auto& row = t.rows[r];
        while ((int)row.size() < cols) row.emplace_back(1);
        std::vector<Para> cell = EmptyLike(row[like]);
        if (props) {
            auto& p = t.props[r];
            CellRegion g = RegionAt(t, r, like);
            bool through = at < cols && p.covered[at] && at > 0;  // inside a cell merged across, or in columns that the row leaves out
            if (through) cell.assign(1, Para());
            std::string own = p.tc[g.c1].empty() ? "" : SetTc(p.tc[g.c1], 1, 0, VM_NONE);
            p.tc.insert(p.tc.begin() + at, through ? "" : own.empty() ? SetTc("", 1, w[like], VM_NONE) : own);
            p.covered.insert(p.covered.begin() + at, through ? 1 : 0);
        }
        row.insert(row.begin() + at, std::move(cell));
    }
    int all = Sum(w, 0, cols - 1);  // the table stays as wide as it was
    w.insert(w.begin() + at, w[like]);
    int now = Sum(w, 0, cols), left = all;
    for (int c = 0; c <= cols; ++c) { w[c] = c < cols ? (int)((long long)w[c] * all / std::max(1, now)) : left; left -= w[c]; }
    SetWidths(t, w);
}

void DeleteTableColumns(Table& t, int from, int to, int textWidth) {
    int cols = (int)t.Columns();
    from = std::max(0, from);
    to = std::min(to, cols - 1);
    if (from > to || to - from + 1 >= cols) return;
    std::vector<int> w = GridWidths(t, cols, textWidth);
    bool props = t.props.size() == t.rows.size() && !t.props.empty();
    if (props) FillGrid(t, w);
    for (int r = 0; r < (int)t.rows.size(); ++r) {
        auto& row = t.rows[r];
        while ((int)row.size() < cols) row.emplace_back(1);
        if (props) {
            auto& p = t.props[r];
            int c1, c2;
            Span(t, r, to, c1, c2);
            if (c1 >= from && c1 <= to && c2 > to && !p.covered[c1]) {  // it goes on past the last column that goes
                row[to + 1] = std::move(row[c1]);
                p.tc[to + 1] = std::move(p.tc[c1]);
                p.covered[to + 1] = 0;
            }
            p.tc.erase(p.tc.begin() + from, p.tc.begin() + to + 1);
            p.covered.erase(p.covered.begin() + from, p.covered.begin() + to + 1);
        }
        row.erase(row.begin() + from, row.begin() + to + 1);
    }
    w.erase(w.begin() + from, w.begin() + to + 1);
    SetWidths(t, w);
}
