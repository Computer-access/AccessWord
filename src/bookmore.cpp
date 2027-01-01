// More of a workbook: borders, colors and sizes of cells, links, lists of allowed values, hidden rows, columns and sheets, copies of a sheet.
#include "workbook.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "files.h"
#include "numfmt.h"
#include "xdom.h"
#include "xml.h"

namespace xl {

typedef xd::Node Xn;
using xd::P;

static const char* kRelNs = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static std::string_view Loc(std::string_view n) { size_t c = n.find(':'); return c == std::string_view::npos ? n : n.substr(c + 1); }
static std::string Pre(std::string_view n) { size_t c = n.find(':'); return c == std::string_view::npos ? "" : std::string(n.substr(0, c + 1)); }
static std::string AreaName(const Area& a) { return WideToUtf8(a.One() ? Addr(a.r1, a.c1) : RangeName(a.r1, a.c1, a.r2, a.c2)); }

// ---------------------------------------------------------------- looks
// The elements of <fonts>, <fills> and <borders>, as they are in the file.
std::vector<std::string> Workbook::StyleParts(const std::string& xml, const char* list, const char* one) {
    std::vector<std::string> v;
    XmlReader r(xml);
    XTok t;
    bool in = false;
    while (r.Next(t)) {
        if (t.type == XTok::END && Loc(t.name) == list) break;
        if (t.type != XTok::START) continue;
        if (Loc(t.name) == list) { in = !t.selfClose; if (!in) break; continue; }
        if (!in || Loc(t.name) != one) continue;
        size_t b = t.begin, e = r.SkipElement(t);
        v.push_back(xml.substr(b, e - b));
    }
    return v;
}
int Workbook::PartNumber(std::vector<std::string>& all, const std::string& raw) {
    for (size_t i = 0; i < all.size(); ++i) if (all[i] == raw) return (int)i;
    all.push_back(raw);
    stylesChanged_ = true;
    return (int)all.size() - 1;
}
static std::string Hex(int rgb) { char b[16]; snprintf(b, sizeof b, "FF%06X", rgb & 0xFFFFFF); return b; }

int Workbook::FontWith(const FontInfo& font, StyleWhat what, int value) {
    FontInfo f = font;
    if (f.raw.empty()) f.raw = "<font><sz val=\"11\"/><name val=\"Calibri\"/></font>";
    XmlReader q(f.raw);
    XTok u;
    q.Next(u);
    std::string p = Pre(u.name), el;
    const char* tag = what == ST_BOLD ? "b" : what == ST_ITALIC ? "i" : what == ST_UNDERLINE ? "u" : what == ST_SIZE ? "sz" : "color";
    if (what == ST_BOLD) f.b = value; else if (what == ST_ITALIC) f.i = value; else if (what == ST_UNDERLINE) f.u = value; else if (what == ST_SIZE) f.size = value / 10.0;
    if (what == ST_SIZE) el = "<" + p + "sz val=\"" + WideToUtf8(GeneralNumber(value / 10.0)) + "\"/>";
    else if (what == ST_COLOR) el = value < 0 ? "" : "<" + p + "color rgb=\"" + Hex(value) + "\"/>";
    else if (value) el = "<" + p + tag + "/>";
    static const std::vector<std::string_view> order = {"b", "i", "strike", "condense", "extend", "outline", "shadow", "u", "vertAlign", "sz", "color", "name", "family", "charset", "scheme"};
    auto place = [&](std::string_view n) { return std::find(order.begin(), order.end(), n) - order.begin(); };
    std::string inner;
    bool put = el.empty();
    if (!u.selfClose) while (q.Next(u)) {
        if (u.type != XTok::START) continue;
        std::string n(Loc(u.name));
        size_t b = u.begin, e = q.SkipElement(u);
        if (n == tag) continue;
        if (!put && place(n) > place(tag)) { inner += el; put = true; }
        inner += f.raw.substr(b, e - b);
    }
    if (!put) inner += el;
    f.raw = "<" + p + "font>" + inner + "</" + p + "font>";
    for (size_t i = 0; i < fonts_.size(); ++i) if (fonts_[i].raw == f.raw) return (int)i;
    fonts_.push_back(f);
    stylesChanged_ = true;
    return (int)fonts_.size() - 1;
}
// value: the color, or -1 for none
int Workbook::FillWith(int value) {
    if (fills_.empty()) fills_ = StyleParts(stylesXml_, "fills", "fill");
    std::string p = fills_.empty() ? "" : Pre(std::string_view(fills_[0]).substr(1, fills_[0].find_first_of(" />") - 1));
    return PartNumber(fills_, value < 0 ? fills_.empty() ? "<fill><patternFill patternType=\"none\"/></fill>" : fills_[0]
                                        : "<" + p + "fill><" + p + "patternFill patternType=\"solid\"><" + p + "fgColor rgb=\"" + Hex(value) + "\"/><" + p + "bgColor indexed=\"64\"/></" + p + "patternFill></" + p + "fill>");
}
// value: the lines that come (1 left, 2 right, 4 top, 8 bottom) and, 16 times as much, the ones that go
int Workbook::BorderWith(int border, int value) {
    if (borders_.empty()) borders_ = StyleParts(stylesXml_, "borders", "border");
    std::string raw = border >= 0 && border < (int)borders_.size() ? borders_[border] : "<border><left/><right/><top/><bottom/><diagonal/></border>";
    XmlReader q(raw);
    XTok t;
    q.Next(t);
    std::string p = Pre(t.name), head = raw.substr(0, t.end), side[4], rest;
    if (t.selfClose) head = "<" + p + "border>";
    else while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string n(Loc(t.name));
        size_t b = t.begin, e = q.SkipElement(t);
        int k = n == "left" || n == "start" ? 0 : n == "right" || n == "end" ? 1 : n == "top" ? 2 : n == "bottom" ? 3 : -1;
        (k < 0 ? rest : side[k]) += raw.substr(b, e - b);
    }
    static const char* names[] = {"left", "right", "top", "bottom"};
    std::string in;
    for (int k = 0; k < 4; ++k) {
        if (value >> k & 1) side[k] = "<" + p + names[k] + " style=\"thin\"><" + p + "color auto=\"1\"/></" + p + names[k] + ">";
        else if ((value >> 4) >> k & 1 || side[k].empty()) side[k] = "<" + p + names[k] + "/>";
        in += side[k];
    }
    return PartNumber(borders_, head + in + rest + "</" + p + "border>");
}
std::wstring Workbook::SetBorders(int s, const Area& a, int kind) {
    if (((double)a.r2 - a.r1 + 1) * ((double)a.c2 - a.c1 + 1) > 300000) return L"That is too many cells at once.";
    std::wstring no;
    for (int r = a.r1; r <= a.r2 && no.empty(); ++r) for (int c = a.c1; c <= a.c2 && no.empty(); ++c) {
        int edge = (c == a.c1 ? 1 : 0) | (c == a.c2 ? 2 : 0) | (r == a.r1 ? 4 : 0) | (r == a.r2 ? 8 : 0);
        int v = kind == 1 ? 15 : kind == 2 ? edge : 15 << 4;
        if (v) no = SetStyle(s, {r, c, r, c}, ST_BORDER, v);
    }
    if (kind == 0 && no.empty()) {  // the same line can belong to the cell beside
        auto one = [&](int r1, int c1, int r2, int c2, int v) {
            for (int r = std::max(0, r1); r <= std::min(kMaxRow - 1, r2) && no.empty(); ++r) for (int c = std::max(0, c1); c <= std::min(kMaxCol - 1, c2) && no.empty(); ++c)
                if (At(s, r, c) && MayChange(s, {r, c, r, c}).empty()) no = SetStyle(s, {r, c, r, c}, ST_BORDER, v << 4);
        };
        if (a.c1 > 0) one(a.r1, a.c1 - 1, a.r2, a.c1 - 1, 2);
        if (a.c2 < kMaxCol - 1) one(a.r1, a.c2 + 1, a.r2, a.c2 + 1, 1);
        if (a.r1 > 0) one(a.r1 - 1, a.c1, a.r1 - 1, a.c2, 8);
        if (a.r2 < kMaxRow - 1) one(a.r2 + 1, a.c1, a.r2 + 1, a.c2, 4);
    }
    return no;
}

// ---------------------------------------------------------------- parts of a sheet after its cells
// el in place of the elements with this name, or where the order of the elements wants it.
void Workbook::PutTail(Sheet& sh, const std::string& name, const std::string& el) {
    static const std::vector<std::string_view> order = {"sheetCalcPr", "sheetProtection", "protectedRanges", "scenarios", "autoFilter", "sortState", "dataConsolidate", "customSheetViews", "mergeCells",
        "phoneticPr", "conditionalFormatting", "dataValidations", "hyperlinks", "printOptions", "pageMargins", "pageSetup", "headerFooter", "rowBreaks", "colBreaks", "customProperties", "cellWatches",
        "ignoredErrors", "smartTags", "drawing", "legacyDrawing", "legacyDrawingHF", "picture", "oleObjects", "controls", "webPublishItems", "tableParts", "extLst"};
    auto place = [&](std::string_view n) { return std::find(order.begin(), order.end(), n) - order.begin(); };
    XmlReader r(sh.tail);
    XTok t;
    size_t at = 0;
    while (r.Next(t)) {
        if (t.type != XTok::START) { if (t.type == XTok::END) break; continue; }
        std::string n(Loc(t.name));
        size_t b = t.begin, e = r.SkipElement(t);
        if (n == name) { sh.tail.replace(b, e - b, el); sh.dirty = modified = true; return; }
        if (place(n) < place(name)) at = e; else break;
    }
    sh.tail.insert(at, el);
    sh.dirty = modified = true;
}
std::string Workbook::GetTail(const Sheet& sh, const std::string& name) const {
    XmlReader r(sh.tail);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        size_t b = t.begin, e = r.SkipElement(t);
        if (Loc(t.name) == name) return sh.tail.substr(b, e - b);
    }
    return "";
}

// ---------------------------------------------------------------- links
// target: a web address, an address for mail, a file, or a place in the workbook as #Sheet2!A1. "" takes the link away.
std::wstring Workbook::SetLink(int s, int r, int c, const std::wstring& target) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so links cannot be changed.";
    std::string old = GetTail(sh, "hyperlinks"), in, p = sh.pre;
    if (!old.empty()) {
        XmlReader q(old);
        XTok t;
        q.Next(t);
        while (q.Next(t)) {
            if (t.type != XTok::START) continue;
            size_t b = t.begin, e = q.SkipElement(t);
            int rr, cc;
            std::wstring ref = Utf8ToWide(XmlUnescape(t.Attr("ref")));
            if (Loc(t.name) == "hyperlink" && ParseAddr(ref, rr, cc) && rr == r && cc == c) continue;
            in += old.substr(b, e - b);
        }
    }
    if (!target.empty()) {
        in += "<" + p + "hyperlink xmlns:r=\"" + kRelNs + "\" ref=\"" + WideToUtf8(Addr(r, c)) + "\"";
        if (target[0] == L'#') in += " location=\"" + XmlEscapeW(target.substr(1), true) + "\" display=\"" + XmlEscapeW(target.substr(1), true) + "\"";
        else in += " r:id=\"" + AddRel(sh.part, "hyperlink", WideToUtf8(target), true) + "\"";
        in += "/>";
    }
    PutTail(sh, "hyperlinks", in.empty() ? "" : "<" + p + "hyperlinks>" + in + "</" + p + "hyperlinks>");
    LoadTail(sh);
    return L"";
}

// ---------------------------------------------------------------- lists of allowed values
static std::vector<Area> Without(const std::vector<Area>& all, const Area& a) {
    std::vector<Area> v;
    for (auto& x : all) {
        if (!x.Meets(a)) { v.push_back(x); continue; }
        if (x.r1 < a.r1) v.push_back({x.r1, x.c1, a.r1 - 1, x.c2});
        if (x.r2 > a.r2) v.push_back({a.r2 + 1, x.c1, x.r2, x.c2});
        int r1 = std::max(x.r1, a.r1), r2 = std::min(x.r2, a.r2);
        if (x.c1 < a.c1) v.push_back({r1, x.c1, r2, a.c1 - 1});
        if (x.c2 > a.c2) v.push_back({r1, a.c2 + 1, r2, x.c2});
    }
    return v;
}
// Takes the cells out of every rule, also of those that Excel keeps in its extension list (a list on another sheet).
void Workbook::CutRules(Sheet& sh, const std::vector<Area>& cells) {
    if (std::none_of(sh.checks.begin(), sh.checks.end(), [&](const Validation& v) { for (auto& x : v.on) for (auto& a : cells) if (x.Meets(a)) return true; return false; })) return;
    std::string out;
    size_t copied = 0;
    XmlReader q(sh.tail);
    XTok t;
    auto put = [&](size_t b, size_t e, const std::string& with) { out.append(sh.tail, copied, b - copied); out += with; copied = e; };
    while (q.Next(t)) {
        if (t.type != XTok::START || Loc(t.name) != "dataValidation") continue;
        size_t b = t.begin, end = t.end;
        bool alone = t.selfClose;
        std::string sq(t.Attr("sqref"));
        size_t e = alone ? end : q.SkipElement(t), x = 0, y = 0;  // where the cells are written
        std::string el = sh.tail.substr(b, e - b);
        if (!sq.empty()) { x = el.find("sqref="); if (x != std::string::npos) { x += 7; y = el.find(el[x - 1], x); } }
        else if ((x = el.find("sqref>")) != std::string::npos) { x += 6; y = el.find('<', x); sq = el.substr(x, y - x); }
        if (x == std::string::npos || y == std::string::npos) continue;
        std::vector<Area> on = Areas(Utf8ToWide(XmlUnescape(sq))), left = on;
        for (auto& a : cells) left = Without(left, a);
        bool same = left.size() == on.size();
        for (size_t i = 0; i < left.size() && same; ++i) same = !(left[i].r1 != on[i].r1 || left[i].r2 != on[i].r2 || left[i].c1 != on[i].c1 || left[i].c2 != on[i].c2);
        if (same) continue;
        if (left.empty()) { put(b, e, ""); continue; }
        // the formulas are written for the first cell: for another first cell they are written again
        auto first = [](const std::vector<Area>& v) { const Area* f = &v[0]; for (auto& a : v) if (a.r1 < f->r1 || (a.r1 == f->r1 && a.c1 < f->c1)) f = &a; return *f; };
        Area was = first(on), now = first(left);
        std::string ref;
        for (auto& a : left) ref += (ref.empty() ? "" : " ") + AreaName(a);
        el.replace(x, y - x, ref);
        if (now.r1 != was.r1 || now.c1 != was.c1) {
            std::string again;
            size_t done = 0;
            XmlReader z(el);
            XTok k;
            bool in = false;
            while (z.Next(k)) {
                if (k.type == XTok::START && !k.selfClose) in |= Loc(k.name) == "formula1" || Loc(k.name) == "formula2";
                else if (k.type == XTok::END) { if (Loc(k.name) == "formula1" || Loc(k.name) == "formula2") in = false; }
                else if (k.type == XTok::TEXT && in) { again.append(el, done, k.begin - done); again += XmlEscapeW(MoveFormula(Utf8ToWide(XmlUnescape(k.text)), now.r1 - was.r1, now.c1 - was.c1)); done = k.end; }
            }
            el = again + el.substr(done);
        }
        put(b, e, el);
    }
    out.append(sh.tail, copied, std::string::npos);
    sh.tail = out;
    sh.dirty = modified = true;
    TidyRules(sh.tail);
}
void Workbook::AddRule(Sheet& sh, const Validation& v) {
    std::string old = GetTail(sh, "dataValidations"), p = sh.pre, attrs, in, on, x;
    int count = 1;
    if (!old.empty()) {
        XmlReader q(old);
        XTok t;
        q.Next(t);
        for (auto& k : t.attrs) if (Loc(k.name) != "count") attrs += " " + std::string(k.name) + "=\"" + std::string(k.value) + "\"";
        while (q.Next(t)) if (t.type == XTok::START) { size_t b = t.begin, e = t.selfClose ? t.end : q.SkipElement(t); in += old.substr(b, e - b); ++count; }
    }
    for (auto& a : v.on) on += (on.empty() ? "" : " ") + AreaName(a);
    auto attr = [&](const char* name, const std::wstring& w) { if (!w.empty()) x += std::string(" ") + name + "=\"" + XmlEscapeW(w, true) + "\""; };
    bool two = v.type != L"list" && v.type != L"custom" && v.type != L"none";
    if (v.type != L"none") attr("type", v.type);
    if (!v.stop) x += v.note ? " errorStyle=\"information\"" : " errorStyle=\"warning\"";
    if (two && !v.op.empty() && v.op != L"between") attr("operator", v.op);
    if (v.blank) x += " allowBlank=\"1\"";
    if (v.type == L"list" && !v.list) x += " showDropDown=\"1\"";  // the attribute hides the list
    if (v.tells) x += " showInputMessage=\"1\"";
    if (v.shown) x += " showErrorMessage=\"1\"";
    attr("errorTitle", v.errorTitle);
    attr("error", v.error);
    attr("promptTitle", v.title);
    attr("prompt", v.prompt);
    std::string f;
    if (!v.f1.empty()) f += "<" + p + "formula1>" + XmlEscapeW(v.f1) + "</" + p + "formula1>";
    if (!v.f2.empty()) f += "<" + p + "formula2>" + XmlEscapeW(v.f2) + "</" + p + "formula2>";
    in += "<" + p + "dataValidation" + x + " sqref=\"" + on + "\"" + (f.empty() ? "/>" : ">" + f + "</" + p + "dataValidation>");
    PutTail(sh, "dataValidations", "<" + p + "dataValidations count=\"" + std::to_string(count) + "\"" + attrs + ">" + in + "</" + p + "dataValidations>");
}
static Area FirstOf(const std::vector<Area>& v) {
    Area f = v[0];
    for (auto& a : v) if (a.r1 < f.r1 || (a.r1 == f.r1 && a.c1 < f.c1)) f = a;
    return f;
}
std::wstring Workbook::SetRule(int s, const std::vector<Area>& on, const Validation* v, int r, int c) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so what its cells take cannot be changed.";
    if (on.empty()) return L"";
    CutRules(sh, on);
    if (v) {
        Validation n = *v;
        n.on = on;
        Area f = FirstOf(on);
        bool values = n.type == L"list" && !n.f1.empty() && n.f1[0] == L'"';
        if (!values && !n.f1.empty()) n.f1 = MoveFormula(n.f1, f.r1 - r, f.c1 - c);
        if (!n.f2.empty()) n.f2 = MoveFormula(n.f2, f.r1 - r, f.c1 - c);
        AddRule(sh, n);
    }
    LoadTail(sh);
    return L"";
}
void Workbook::SpreadRules(int s, const Area& from, const Area& to) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return;
    bool down = from.r1 == from.r2;
    std::vector<Validation> add;
    for (auto& v : sh.checks) {
        Validation n = v;
        n.on.clear();
        for (auto& x : v.on) if (x.Meets(from)) n.on.push_back(down ? Area{to.r1, std::max(x.c1, from.c1), to.r2, std::min(x.c2, from.c2)} : Area{std::max(x.r1, from.r1), to.c1, std::min(x.r2, from.r2), to.c2});
        if (n.on.empty()) continue;
        Area was = FirstOf(v.on), now = FirstOf(n.on);
        bool values = n.type == L"list" && !n.f1.empty() && n.f1[0] == L'"';
        if (!values && !n.f1.empty()) n.f1 = MoveFormula(n.f1, now.r1 - was.r1, now.c1 - was.c1);
        if (!n.f2.empty()) n.f2 = MoveFormula(n.f2, now.r1 - was.r1, now.c1 - was.c1);
        add.push_back(n);
    }
    CutRules(sh, {to});
    for (auto& n : add) AddRule(sh, n);
    LoadTail(sh);
}
std::vector<Validation> Workbook::RulesOf(int s, const Area& a) const {
    std::vector<Validation> all;
    for (auto& v : sheets[s].checks) {
        Validation n = v;
        n.on.clear();
        for (auto& x : v.on) if (x.Meets(a)) n.on.push_back({std::max(x.r1, a.r1), std::max(x.c1, a.c1), std::min(x.r2, a.r2), std::min(x.c2, a.c2)});
        if (n.on.empty()) continue;
        Area was = FirstOf(v.on), now = FirstOf(n.on);
        for (std::wstring* f : {&n.f1, &n.f2}) if (!f->empty() && (*f)[0] != L'"') *f = MoveFormula(*f, now.r1 - was.r1, now.c1 - was.c1);
        all.push_back(n);
    }
    return all;
}
std::wstring Workbook::CopyRules(int from, const Area& a, int to, int r, int c) {
    if (sheets[to].isProtected) return L"";
    int dr = r - a.r1, dc = c - a.c1;
    std::vector<Validation> add = RulesOf(from, a);
    Sheet& sh = sheets[to];
    CutRules(sh, {{r, c, a.r2 + dr, a.c2 + dc}});
    for (auto& v : add) {
        for (auto& x : v.on) { x.r1 += dr; x.r2 += dr; x.c1 += dc; x.c2 += dc; }
        for (std::wstring* f : {&v.f1, &v.f2}) if (!f->empty() && (*f)[0] != L'"') *f = MoveFormula(*f, dr, dc);
        AddRule(sh, v);
    }
    LoadTail(sh);
    return L"";
}

// ---------------------------------------------------------------- hidden rows, columns and sheets
std::wstring Workbook::Hide(int s, bool rows, int from, int to, bool hide) {
    if (sheets[s].isProtected) return L"The sheet is protected, so rows and columns cannot be hidden or shown.";
    if (rows) {
        if (hide && to - from > 100000) return L"Select fewer rows.";
        std::vector<int> hit;
        if (hide) for (int r = from; r <= to; ++r) hit.push_back(r);
        else for (auto& r : sheets[s].rows) if (r.first >= from && r.first <= to && r.second.hidden) hit.push_back(r.first);
        for (int r : hit) HideRow(s, r, hide);
        TouchSubtotals();
        return L"";
    }
    EditCols(s, from, to, [&](ColInfo& k) { k.hidden = hide; if (!hide && k.width == 0) k.width = -1; });
    return L"";
}
std::wstring Workbook::HideSheet(int s, bool hide) {
    if (structureLocked) return L"The workbook is protected, so sheets cannot be hidden or shown.";
    int shown = 0;
    for (auto& x : sheets) shown += !x.hidden;
    if (hide && shown < 2) return L"A workbook needs at least one sheet that is not hidden.";
    sheets[s].hidden = hide ? 1 : 0;
    sheetsChanged_ = wbChanged_ = modified = true;
    return L"";
}

// ---------------------------------------------------------------- order and copies of sheets
std::wstring Workbook::MoveSheet(int s, int to) {
    if (structureLocked) return L"The workbook is protected, so sheets cannot be moved.";
    if (s == to || to < 0 || to >= (int)sheets.size()) return L"";
    Sheet x = std::move(sheets[s]);
    sheets.erase(sheets.begin() + s);
    sheets.insert(sheets.begin() + to, std::move(x));
    for (auto& n : names_) {
        if (n.sheet < 0) continue;
        if (n.sheet == s) n.sheet = to;
        else if (s < to && n.sheet > s && n.sheet <= to) --n.sheet;
        else if (s > to && n.sheet >= to && n.sheet < s) ++n.sheet;
    }
    sheetsChanged_ = wbChanged_ = modified = true;
    code_.clear();
    graphOld_ = true;
    return L"";
}
// The copy stands after the sheet. left: what it does not have.
std::wstring Workbook::CopySheet(int s, const std::wstring& name, std::wstring& left) {
    if (sheets[s].pivots) return L"This sheet has a pivot table. It can only be copied in Excel.";
    std::wstring no = AddSheet(name);
    if (!no.empty()) return no;
    int n = (int)sheets.size() - 1;
    {
        const Sheet& a = sheets[s];
        Sheet& b = sheets[n];
        // the beginning (view, size of rows, columns) without what names another part
        std::string head = a.head;
        for (const char* gone : {"sheetPr"}) {
            XmlReader q(head);
            XTok t;
            while (q.Next(t)) if (t.type == XTok::START && Loc(t.name) == gone) { size_t x = t.begin, e = q.SkipElement(t); head.erase(x, e - x); break; }
        }
        for (size_t k; (k = head.find(" tabSelected=\"1\"")) != std::string::npos;) head.erase(k, 16);
        b.head = head;
        b.pre = a.pre;
        b.tail = "</" + a.pre + "worksheet>";
        b.cols = a.cols;
        b.colsChanged = true;
        b.defWidth = a.defWidth;
        for (const char* part : {"sheetProtection", "mergeCells", "phoneticPr", "conditionalFormatting", "dataValidations", "printOptions", "pageMargins", "pageSetup", "headerFooter", "rowBreaks", "colBreaks"}) {
            XmlReader q(a.tail);
            XTok t;
            std::string all;
            while (q.Next(t)) {
                if (t.type != XTok::START) continue;
                size_t x = t.begin, e = q.SkipElement(t);
                if (Loc(t.name) != part) continue;
                std::string el = a.tail.substr(x, e - x);
                if (std::string(part) == "pageSetup") if (size_t k = el.find("r:id=\""); k != std::string::npos) { size_t z = el.find('"', k + 6); if (z != std::string::npos) el.erase(k, z + 1 - k); }  // the settings of a printer
                all += el;
            }
            if (!all.empty()) PutTail(b, part, all);
        }
        LoadTail(b);
        bool was = b.isProtected;
        b.isProtected = false;
        for (auto& r : sheets[s].rows) {
            Row w;
            w.tag = r.second.tag;
            w.style = r.second.style;
            w.hidden = r.second.hidden;
            sheets[n].rows[r.first] = w;
        }
        std::vector<std::pair<std::pair<int, int>, Cell>> cells;
        for (auto& r : sheets[s].rows) for (auto& c : r.second.cells) cells.push_back({{r.first, c.first}, c.second});
        BreakAllShared(s);
        for (auto& c : cells) {
            Cell x = *At(s, c.first.first, c.first.second);
            if (x.rich) x.rich = false;
            no = Put(n, c.first.first, c.first.second, x, 0, 0, false);
            if (!no.empty()) return no;
        }
        for (auto& l : std::vector<Link>(sheets[s].links)) if (l.a.One()) SetLink(n, l.a.r1, l.a.c1, l.target);
        for (auto& c : std::map<std::pair<int, int>, std::wstring>(sheets[s].comments)) SetComment(n, c.first.first, c.first.second, c.second);
        sheets[n].isProtected = was;
        sheets[n].dirty = true;
    }
    std::wstring w;
    auto add = [&](int k, const wchar_t* one, const wchar_t* many) { if (k) w += (w.empty() ? L"" : L", ") + std::to_wstring(k) + (k == 1 ? one : many); };
    add(sheets[s].charts, L" chart", L" charts");
    add(sheets[s].pictures, L" picture", L" pictures");
    left = w;
    graphOld_ = true;
    code_.clear();
    MoveSheet(n, s + 1);
    Recalculate(true);
    return L"";
}

// ---------------------------------------------------------------- series
static int NameInList(const std::wstring& t, const std::vector<const wchar_t*>& v) {
    for (size_t i = 0; i < v.size(); ++i) if (_wcsicmp(t.c_str(), v[i]) == 0) return (int)i;
    return -1;
}
// The names that follow one another, in English and Kannada.
static const std::vector<std::vector<const wchar_t*>>& Lists() {
    static const std::vector<std::vector<const wchar_t*>> v = {
        {L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"},
        {L"Sun", L"Mon", L"Tue", L"Wed", L"Thu", L"Fri", L"Sat"},
        {L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December"},
        {L"Jan", L"Feb", L"Mar", L"Apr", L"May", L"Jun", L"Jul", L"Aug", L"Sep", L"Oct", L"Nov", L"Dec"},
        {L"ಭಾನುವಾರ", L"ಸೋಮವಾರ", L"ಮಂಗಳವಾರ", L"ಬುಧವಾರ", L"ಗುರುವಾರ", L"ಶುಕ್ರವಾರ", L"ಶನಿವಾರ"},
        {L"ಜನವರಿ", L"ಫೆಬ್ರವರಿ", L"ಮಾರ್ಚ್", L"ಏಪ್ರಿಲ್", L"ಮೇ", L"ಜೂನ್", L"ಜುಲೈ", L"ಆಗಸ್ಟ್", L"ಸೆಪ್ಟೆಂಬರ್", L"ಅಕ್ಟೋಬರ್", L"ನವೆಂಬರ್", L"ಡಿಸೆಂಬರ್"},
    };
    return v;
}
// Goes on with what the first cells of each row or column of the area have: 1, 2 ... or 5, 10 ..., dates, days, months, Item 1, Item 2.
std::wstring Workbook::Series(int s, const Area& a, bool down, int& filled) {
    filled = 0;
    std::wstring no = MayChange(s, a);
    if (!no.empty()) return no;
    int lines = down ? a.c2 - a.c1 + 1 : a.r2 - a.r1 + 1, n = down ? a.r2 - a.r1 + 1 : a.c2 - a.c1 + 1;
    for (int k = 0; k < lines; ++k) {
        auto row = [&](int i) { return down ? a.r1 + i : a.r1 + k; };
        auto col = [&](int i) { return down ? a.c1 + k : a.c1 + i; };
        int have = 0;
        while (have < n && At(s, row(have), col(have)) && At(s, row(have), col(have))->t != V_EMPTY) ++have;
        if (!have || have == n) { if (!have) continue; have = 1; }  // all filled: go on from the first one
        const Cell first = *At(s, row(0), col(0)), last = *At(s, row(have - 1), col(have - 1));
        if (first.f || last.f) {  // a formula is filled as Fill Down does
            for (int i = have; i < n; ++i) { no = Put(s, row(i), col(i), last, row(have - 1), col(have - 1), true); if (!no.empty()) return no; ++filled; }
            continue;
        }
        if (first.t == V_NUM && last.t == V_NUM) {
            double step = have > 1 ? (last.n - first.n) / (have - 1) : 1;
            for (int i = have; i < n; ++i) {
                Cell x = last;
                x.n = std::round((first.n + step * i) * 1e10) / 1e10;
                no = Put(s, row(i), col(i), x, 0, 0, false);
                if (!no.empty()) return no;
                ++filled;
            }
            continue;
        }
        if (last.t != V_STR) { for (int i = have; i < n; ++i) { no = Put(s, row(i), col(i), last, 0, 0, false); if (!no.empty()) return no; ++filled; } continue; }
        std::wstring t = Text(last.str), t0 = Text(first.t == V_STR ? first.str : last.str);
        int li = -1, at = -1, step = 1;
        for (size_t q = 0; q < Lists().size() && li < 0; ++q) if ((at = NameInList(t, Lists()[q])) >= 0) li = (int)q;
        if (li >= 0 && have > 1) { int z = NameInList(t0, Lists()[li]), m = (int)Lists()[li].size(); if (z >= 0) step = ((at - z) % m + m) % m / (have - 1); if (!step) step = 1; }
        // the last number of the text, also in Indian digits
        auto dig = [](wchar_t c) { if (c >= L'0' && c <= L'9') return c - L'0'; if (c >= 0x966 && c <= 0xD6F && (c & 0x7F) >= 0x66 && (c & 0x7F) <= 0x6F) return (c & 0x7F) - 0x66; return -1; };
        auto number = [&](const std::wstring& w, size_t from, size_t to) { long v = 0; for (size_t z = from; z < to && z < w.size() && dig(w[z]) >= 0; ++z) v = v * 10 + dig(w[z]); return v; };
        size_t e = t.size(), b;
        while (e && dig(t[e - 1]) < 0) --e;
        b = e;
        while (b && dig(t[b - 1]) >= 0 && e - b < 9) --b;
        long num = number(t, b, e), by = 1;
        if (b < e && have > 1) {
            std::wstring p = At(s, row(have - 2), col(have - 2))->t == V_STR ? Text(At(s, row(have - 2), col(have - 2))->str) : L"";
            if (p.size() > b && p.compare(0, b, t, 0, b) == 0 && dig(p[b]) >= 0) { long before = number(p, b, b + 9); if (before != num) by = num - before; }
        }
        for (int i = have; i < n; ++i) {
            Cell x = last;
            std::wstring now = t;
            if (li >= 0) { auto& v = Lists()[li]; now = v[(at + step * (i - have + 1)) % v.size()]; }
            else if (b < e) {
                std::wstring d = std::to_wstring(std::labs(num + by * (i - have + 1)));
                while (d.size() < e - b && dig(t[b]) == 0) d = L"0" + d;
                for (auto& c : d) c = (wchar_t)(c - L'0' + (t[b] - dig(t[b])));
                now = t.substr(0, b) + d + t.substr(e);
            }
            x.str = Text(now);
            x.sst = -1;
            x.rich = false;
            no = Put(s, row(i), col(i), x, 0, 0, false);
            if (!no.empty()) return no;
            ++filled;
        }
    }
    return L"";
}

}  // namespace xl
