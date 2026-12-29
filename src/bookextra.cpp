// More of a workbook: writing comments, the charts of a sheet, and .csv files.
#include "workbook.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "files.h"
#include "xdom.h"
#include "xml.h"

namespace xl {

typedef xd::Node Xn;
using xd::P;

static const char* kRel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char* kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";

static std::string_view Loc(std::string_view n) { size_t c = n.find(':'); return c == std::string_view::npos ? n : n.substr(c + 1); }
static std::string Pre(std::string_view n) { size_t c = n.find(':'); return c == std::string_view::npos ? "" : std::string(n.substr(0, c + 1)); }
static bool Ends(const std::string& s, const char* e) { size_t n = strlen(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }
static std::string RelsOf(const std::string& part) {
    size_t p = part.rfind('/');
    return p == std::string::npos ? "_rels/" + part + ".rels" : part.substr(0, p + 1) + "_rels/" + part.substr(p + 1) + ".rels";
}
static std::string_view LocAttr(const Xn& n, std::string_view name) {
    for (auto& a : n.attrs) if (Loc(a.first) == name) return a.second;
    return {};
}
static bool AtCell(const Xn& n, int r, int c) {
    int rr, cc;
    return ParseAddr(Utf8ToWide(n.Attr("ref")), rr, cc) && rr == r && cc == c;
}

bool Workbook::Strict() const {
    std::string x;
    return ReadPart(RelsOf(wbPart_), x) && x.find("purl.oclc.org") != std::string::npos;
}
std::string Workbook::FreePart(const std::string& before, const std::string& after) const {
    auto names = PartNames();
    for (int i = 1;; ++i) {
        std::string p = before + std::to_string(i) + after;
        bool used = removed_.count(p) > 0;
        for (auto& n : names) used |= _stricmp(n.c_str(), p.c_str()) == 0;
        if (!used) return p;
    }
}
std::string Workbook::AddRel(const std::string& part, const std::string& type, const std::string& target, bool outside) {
    std::string x, name = RelsOf(part);
    if (!ReadPart(name, x) || x.rfind("</") == std::string::npos)
        x = std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"></Relationships>";
    auto rels = Rels(part);
    std::string rid;
    for (int i = 1;; ++i) { rid = "rId" + std::to_string(i); if (!rels.count(rid)) break; }
    std::string pre;
    XmlReader q(x);
    XTok t;
    while (q.Next(t)) if (t.type == XTok::START && Loc(t.name) == "Relationships") { pre = Pre(t.name); break; }
    x.insert(x.rfind("</"), "<" + pre + "Relationship Id=\"" + rid + "\" Type=\"" + kRel + "/" + type + "\" Target=\"" + (outside ? XmlEscape(target, true) + "\" TargetMode=\"External" : "/" + target) + "\"/>");
    SetPart(name, x);
    return rid;
}
void Workbook::DropRel(const std::string& part, const std::string& target) {
    std::string x;
    if (!ReadPart(RelsOf(part), x)) return;
    std::set<std::string> ids;
    for (auto& r : Rels(part)) if (r.second.second == target) ids.insert(r.first);
    P d = xd::Parse(x);
    if (!d) return;
    auto& k = d->kids;
    k.erase(std::remove_if(k.begin(), k.end(), [&](const P& n) { return ids.count(std::string(n->Attr("Id"))) > 0; }), k.end());
    SetPart(RelsOf(part), xd::Document(*d));
}
void Workbook::AddDefaultType(const std::string& ext, const std::string& type) {
    std::string x;
    if (!ReadPart("[Content_Types].xml", x)) return;
    XmlReader q(x);
    XTok t;
    std::string pre;
    size_t at = 0;
    while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        if (Loc(t.name) == "Types") { pre = Pre(t.name); at = t.end; }
        if (Loc(t.name) == "Default" && _stricmp(std::string(t.Attr("Extension")).c_str(), ext.c_str()) == 0) return;
    }
    x.insert(at, "<" + pre + "Default Extension=\"" + ext + "\" ContentType=\"" + type + "\"/>");
    SetPart("[Content_Types].xml", x);
}

// An element that names a part, at its place in the order that the file format fixes.
void Workbook::TailElement(Sheet& sh, const std::string& name, const std::string& rid) {
    static const std::vector<std::string> order = {"drawing", "drawingHF", "legacyDrawing", "legacyDrawingHF", "picture", "oleObjects", "controls", "webPublishItems", "tableParts", "extLst"};
    size_t mine = std::find(order.begin(), order.end(), name) - order.begin();
    size_t at = sh.tail.rfind("</");
    XmlReader q(sh.tail);
    XTok t;
    while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        size_t k = std::find(order.begin(), order.end(), std::string(Loc(t.name))) - order.begin();
        // oleObjects and controls stand in mc:AlternateContent in newer files
        if ((k < order.size() && k > mine) || Loc(t.name) == "AlternateContent") { at = t.begin; break; }
        q.SkipElement(t);
    }
    if (at == std::string::npos) return;
    sh.tail.insert(at, "<" + sh.pre + name + " xmlns:r=\"" + kRel + "\" r:id=\"" + rid + "\"/>");
    sh.dirty = modified = true;
}

// ---------------------------------------------------------------- comments
bool Workbook::ThreadAt(int s, int r, int c) const {
    for (auto& rel : Rels(sheets[s].part)) {
        std::string x;
        if (rel.second.first.find("threadedComment") == std::string::npos || !ReadPart(rel.second.second, x)) continue;
        XmlReader q(x);
        XTok t;
        int rr, cc;
        while (q.Next(t)) if (t.type == XTok::START && Loc(t.name) == "threadedComment" && ParseAddr(Utf8ToWide(t.Attr("ref")), rr, cc) && rr == r && cc == c) return true;
    }
    return false;
}

static std::string NoteShape(int id, int r, int c) {
    char b[1500];
    snprintf(b, sizeof(b),
        "<v:shape id=\"_x0000_s%d\" type=\"#_x0000_t202\" style=\"position:absolute;margin-left:60pt;margin-top:1.5pt;width:144pt;height:79pt;z-index:%d;visibility:hidden\" "
        "fillcolor=\"#ffffe1\" o:insetmode=\"auto\"><v:fill color2=\"#ffffe1\"/><v:shadow on=\"t\" color=\"black\" obscured=\"t\"/><v:path o:connecttype=\"none\"/>"
        "<v:textbox style=\"mso-direction-alt:auto\"><div style=\"text-align:left\"></div></v:textbox><x:ClientData ObjectType=\"Note\"><x:MoveWithCells/><x:SizeWithCells/>"
        "<x:Anchor>%d, 15, %d, 10, %d, 15, %d, 4</x:Anchor><x:AutoFill>False</x:AutoFill><x:Row>%d</x:Row><x:Column>%d</x:Column></x:ClientData></v:shape>",
        id, id % 1024, c + 1, r > 0 ? r - 1 : 0, c + 3, (r > 0 ? r - 1 : 0) + 5, r, c);
    return b;
}
static int NumberIn(const Xn& n, const char* name) {
    int v = -1;
    xd::Look(n, [&](const Xn& k) { if (k.Is(name)) v = atoi(k.Text().c_str()); return true; });
    return v;
}

std::wstring Workbook::SetComment(int s, int r, int c, const std::wstring& text) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so comments cannot be changed.";
    bool have = sh.comments.count({r, c}) > 0, thread = have && ThreadAt(s, r, c);
    if (text.empty() && !have) return L"This cell has no comment.";
    if (Strict()) return L"This workbook is in the strict form of Excel's file format. Its comments can only be changed in Excel.";
    if (thread && !text.empty()) return L"This comment is a conversation made in a newer Excel. It can be read and deleted here, but only Excel can add to it.";
    if (text.size() > 32000) return L"A comment holds up to 32000 characters.";
    std::string part, vml;
    std::vector<std::string> threads;
    for (auto& rel : Rels(sh.part)) {
        if (Ends(rel.second.first, "/comments")) part = rel.second.second;
        else if (Ends(rel.second.first, "/vmlDrawing")) {
            // the picture of the page heading is another one
            size_t at = sh.tail.find("legacyDrawing ");
            if (at != std::string::npos && sh.tail.find("\"" + rel.first + "\"", at) < sh.tail.find('>', at)) vml = rel.second.second;
        } else if (rel.second.first.find("threadedComment") != std::string::npos) threads.push_back(rel.second.second);
    }
    std::string x;
    std::wstring body;
    for (wchar_t ch : text) if (ch != L'\r') body += ch;
    if (thread) for (auto& t : threads) {
        if (!ReadPart(t, x)) continue;
        P d = xd::Parse(x);
        if (!d) continue;
        auto& k = d->kids;
        size_t n = k.size();
        k.erase(std::remove_if(k.begin(), k.end(), [&](const P& e) { return Loc(e->name) == "threadedComment" && AtCell(*e, r, c); }), k.end());
        if (k.size() != n) SetPart(t, xd::Document(*d));
    }
    // the text
    if (part.empty() || !ReadPart(part, x)) {
        part = FreePart("xl/comments", ".xml");
        x = std::string(kHead) + "<comments xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><authors><author></author></authors><commentList></commentList></comments>";
        AddRel(sh.part, "comments", part);
        AddContentType(part, "application/vnd.openxmlformats-officedocument.spreadsheetml.comments+xml");
    }
    P d = xd::Parse(x);
    Xn* list = nullptr;
    if (d) for (auto& k : d->kids) if (Loc(k->name) == "commentList") list = k.get();
    if (!list) return L"The comments of this sheet are damaged.";
    std::string pre = Pre(d->name);
    P mine;
    size_t before = 0;
    for (size_t i = 0; i < list->kids.size(); ++i) {
        Xn& k = *list->kids[i];
        if (Loc(k.name) != "comment") continue;
        if (AtCell(k, r, c)) { mine = list->kids[i]; if (body.empty()) list->kids.erase(list->kids.begin() + i); break; }
        int rr, cc;
        if (ParseAddr(Utf8ToWide(k.Attr("ref")), rr, cc) && (cc < c || (cc == c && rr < r))) before = i + 1;
    }
    if (!body.empty()) {
        if (!mine) {
            mine = xd::Make(pre + "comment", {{"ref", WideToUtf8(Addr(r, c))}, {"authorId", "0"}, {"shapeId", "0"}});
            list->kids.insert(list->kids.begin() + before, mine);
        }
        for (size_t i = mine->kids.size(); i-- > 0;) if (Loc(mine->kids[i]->name) == "text") mine->kids.erase(mine->kids.begin() + i);
        P tx = xd::Make(pre + "text"), run = xd::Make(pre + "r"), look = xd::Make(pre + "rPr"), t = xd::Make(pre + "t", {{"xml:space", "preserve"}});
        look->Add(xd::Make(pre + "sz", {{"val", "9"}}));
        look->Add(xd::Make(pre + "color", {{"indexed", "81"}}));
        look->Add(xd::Make(pre + "rFont", {{"val", "Tahoma"}}));
        look->Add(xd::Make(pre + "family", {{"val", "2"}}));
        t->SetText(WideToUtf8(body));
        run->Add(look);
        run->Add(t);
        tx->Add(run);
        mine->kids.insert(mine->kids.begin(), tx);
    }
    SetPart(part, xd::Document(*d));
    // the box in which Excel shows it
    bool fresh = vml.empty() || !ReadPart(vml, x);
    if (fresh && !body.empty()) {
        vml = FreePart("xl/drawings/vmlDrawing", ".vml");
        x = "<xml xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\" xmlns:x=\"urn:schemas-microsoft-com:office:excel\">"
            "<o:shapelayout v:ext=\"edit\"><o:idmap v:ext=\"edit\" data=\"" + std::to_string(s + 1) + "\"/></o:shapelayout>"
            "<v:shapetype id=\"_x0000_t202\" coordsize=\"21600,21600\" o:spt=\"202\" path=\"m,l,21600r21600,l21600,xe\"><v:stroke joinstyle=\"miter\"/>"
            "<v:path gradientshapeok=\"t\" o:connecttype=\"rect\"/></v:shapetype></xml>";
        AddDefaultType("vml", "application/vnd.openxmlformats-officedocument.vmlDrawing");
        TailElement(sh, "legacyDrawing", AddRel(sh.part, "vmlDrawing", vml));
    }
    if (!vml.empty()) {
        // read piece by piece: such a part is not always well formed XML
        size_t from = std::string::npos, to = 0, end = x.rfind("</");
        int most = (s + 1) * 1024, id;
        XmlReader q(x);
        XTok t;
        while (q.Next(t)) {
            if (t.type == XTok::START && Loc(t.name) == "idmap") most = std::max(most, atoi(std::string(t.Attr("data")).c_str()) * 1024);
            if (t.type != XTok::START || Loc(t.name) != "shape") continue;
            if (sscanf(std::string(t.Attr("id")).c_str(), "_x0000_s%d", &id) == 1) most = std::max(most, id);
            size_t b = t.begin, e = q.SkipElement(t);
            P k = xd::Fragment(x.substr(b, e - b));
            if (k && NumberIn(*k, "x:Row") == r && NumberIn(*k, "x:Column") == c) { from = b; to = e; }
        }
        if (body.empty() && from != std::string::npos) SetPart(vml, x.erase(from, to - from));
        else if (!body.empty() && from == std::string::npos && end != std::string::npos) SetPart(vml, x.insert(end, NoteShape(most + 1, r, c)));
    }
    if (body.empty()) sh.comments.erase({r, c}); else sh.comments[{r, c}] = body;
    if (std::find(sh.rels.begin(), sh.rels.end(), part) == sh.rels.end()) sh.rels.push_back(part);
    sh.dirty = modified = true;
    return L"";
}

// ---------------------------------------------------------------- charts
std::vector<Workbook::ChartOf> Workbook::Charts(int s) const {
    std::vector<ChartOf> v;
    if (s < 0 || s >= (int)sheets.size()) return v;
    for (auto& rel : Rels(sheets[s].part)) {
        std::string x;
        if (!Ends(rel.second.first, "/drawing") || !ReadPart(rel.second.second, x)) continue;
        P d = xd::Parse(x);
        if (!d) continue;
        auto rels = Rels(rel.second.second);
        for (auto& anchor : d->kids) {
            if (anchor->name.empty()) continue;
            Area a;
            for (auto& e : anchor->kids) if (Loc(e->name) == "from" || Loc(e->name) == "to") for (auto& f : e->kids) {
                int n = atoi(f->Text().c_str());
                bool to = Loc(e->name) == "to";
                if (Loc(f->name) == "row") (to ? a.r2 : a.r1) = n;
                if (Loc(f->name) == "col") (to ? a.c2 : a.c1) = n;
            }
            std::wstring name;
            xd::Look(*anchor, [&](const Xn& k) {
                if (Loc(k.name) == "cNvPr") { name = Utf8ToWide(XmlUnescape(k.Attr("descr"))); if (name.empty()) name = Utf8ToWide(XmlUnescape(k.Attr("name"))); }
                if (Loc(k.name) != "chart") return true;
                auto it = rels.find(std::string(LocAttr(k, "id")));
                if (it == rels.end()) return false;
                ChartOf c;
                c.part = it->second.second;
                c.drawing = rel.second.second;
                c.rid = it->first;
                c.name = name;
                c.place = a;
                std::string cx;
                if (!ReadPart(c.part, cx)) return false;
                P t = xd::Parse(cx);
                if (!t) return false;
                // the values in the file may be older than the cells
                xd::Walk(*t, [&](Xn& n) {
                    if (!n.Is("c:strRef") && !n.Is("c:numRef")) return true;
                    Xn *f = n.Kid("c:f"), *cache = n.Kid(n.Is("c:strRef") ? "c:strCache" : "c:numCache");
                    if (!f || !cache) return false;
                    auto k = Compile(Utf8ToWide(f->Text()), s, *this);
                    if (!k->root || k->refs.size() != 1 || !k->cannot.empty()) return false;
                    Ref q = k->refs[0];
                    int rows, cols;
                    Used(q.sheet, rows, cols);
                    q.r2 = std::min(q.r2, std::max(q.r1, rows - 1));
                    q.c2 = std::min(q.c2, std::max(q.c1, cols - 1));
                    if ((double)(q.r2 - q.r1 + 1) * (q.c2 - q.c1 + 1) > 20000) return false;
                    cache->Drop("c:pt");
                    int i = 0;
                    for (int r = q.r1; r <= q.r2; ++r) for (int col = q.c1; col <= q.c2; ++col) {
                        if (RowHidden(q.sheet, r) || ColHidden(q.sheet, col)) continue;  // a chart leaves them out too
                        Value w = ValueOf(q.sheet, r, col);
                        if (w.t != V_EMPTY) {
                            P pt = xd::Make("c:pt", {{"idx", std::to_string(i)}}), val = xd::Make("c:v");
                            val->SetText(n.Is("c:numRef") && w.t == V_NUM ? WideToUtf8(FullNumber(w.n)) : WideToUtf8(Shown(q.sheet, r, col)));
                            pt->Add(val);
                            cache->Add(pt);
                        }
                        ++i;
                    }
                    if (Xn* cnt = cache->Kid("c:ptCount")) cnt->Set("val", std::to_string(i));
                    return false;
                });
                if (ParseChartXml(xd::Document(*t), c.data)) v.push_back(c);
                return false;
            });
        }
    }
    std::stable_sort(v.begin(), v.end(), [](const ChartOf& a, const ChartOf& b) { return a.place.r1 != b.place.r1 ? a.place.r1 < b.place.r1 : a.place.c1 < b.place.c1; });
    return v;
}

static std::string RefText(const std::wstring& sheet, int r1, int c1, int r2, int c2) {
    auto one = [](int r, int c) { return L"$" + ColName(c) + L"$" + std::to_wstring(r + 1); };
    return WideToUtf8(QuoteSheet(sheet) + L"!" + one(r1, c1) + (r1 == r2 && c1 == c2 ? L"" : L":" + one(r2, c2)));
}

// The first row and column are headings when they hold texts, or dates over numbers. More rows than columns:
// each column is a series, as in Excel.
bool Workbook::ChartRange(const Workbook& w, int s, const Area& a, Chart& c, ChartRefs& refs) {
    auto text = [&](int r, int col) { Value v = w.ValueOf(s, r, col); return v.t == V_STR || v.t == V_EMPTY || (v.t == V_NUM && IsDateFormat(w.FormatCode(w.StyleAt(s, r, col)))); };
    int rows = a.r2 - a.r1 + 1, cols = a.c2 - a.c1 + 1;
    bool head = rows > 1, side = cols > 1;
    for (int col = a.c1 + (cols > 1); col <= a.c2 && head; ++col) head = text(a.r1, col);
    for (int r = a.r1 + (rows > 1); r <= a.r2 && side; ++r) side = text(r, a.c1);
    int r1 = a.r1 + head, c1 = a.c1 + side, n = 0;
    for (int r = r1; r <= a.r2; ++r) for (int col = c1; col <= a.c2; ++col) n += w.ValueOf(s, r, col).t == V_NUM;
    if (!n) return false;
    bool down = a.r2 - r1 + 1 >= a.c2 - c1 + 1;  // series in columns
    const std::wstring& name = w.sheets[s].name;
    auto shown = [&](int r, int col) { std::wstring t = w.Shown(s, r, col); while (!t.empty() && iswspace(t.back())) t.pop_back(); while (!t.empty() && iswspace(t[0])) t.erase(0, 1); return t; };
    int most = down ? a.r2 - r1 + 1 : a.c2 - c1 + 1, many = down ? a.c2 - c1 + 1 : a.r2 - r1 + 1;
    c.series.clear();
    c.cats.clear();
    refs = ChartRefs();
    // a column of dates or words next to the numbers is no series
    std::vector<int> use;
    for (int j = 0; j < many; ++j) {
        bool any = false;
        for (int i = 0; i < most && !any; ++i) { int r = down ? r1 + i : r1 + j, col = down ? c1 + j : c1 + i; any = w.ValueOf(s, r, col).t == V_NUM && !text(r, col); }
        if (any) use.push_back(j);
    }
    if (use.empty()) for (int j = 0; j < many; ++j) use.push_back(j);
    bool cats = down ? side : head, names = down ? head : side;
    for (int i = 0; i < most; ++i) c.cats.push_back(cats ? (down ? shown(r1 + i, a.c1) : shown(a.r1, c1 + i)) : std::to_wstring(i + 1));
    if (cats) refs.cats = down ? RefText(name, r1, a.c1, a.r2, a.c1) : RefText(name, a.r1, c1, a.r1, a.c2);
    for (int j : use) {
        Chart::Series q;
        q.name = names ? (down ? shown(a.r1, c1 + j) : shown(r1 + j, a.c1)) : L"";
        refs.names.push_back(q.name.empty() ? "" : down ? RefText(name, a.r1, c1 + j, a.r1, c1 + j) : RefText(name, r1 + j, a.c1, r1 + j, a.c1));
        if (q.name.empty()) q.name = L"Series " + std::to_wstring(c.series.size() + 1);
        for (int i = 0; i < most; ++i) { Value v = down ? w.ValueOf(s, r1 + i, c1 + j) : w.ValueOf(s, r1 + j, c1 + i); q.vals.push_back(v.t == V_NUM ? v.n : 0); }
        refs.vals.push_back(down ? RefText(name, r1, c1 + j, a.r2, c1 + j) : RefText(name, r1 + j, c1, r1 + j, a.c2));
        c.series.push_back(q);
    }
    return true;
}

std::wstring Workbook::AddChart(int s, const Area& a, int type, const std::wstring& title) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so a chart cannot be added.";
    if (Strict()) return L"This workbook is in the strict form of Excel's file format. Charts can only be added in Excel.";
    if ((double)(a.r2 - a.r1 + 1) * (a.c2 - a.c1 + 1) > 100000 || a.c2 - a.c1 > 255) return L"These are too many cells for a chart.";
    Chart c;
    ChartRefs refs;
    if (!ChartRange(*this, s, a, c, refs)) return L"There are no numbers in the selected cells. Select the cells with the numbers and their headings first.";
    c.type = type;
    c.title = title;
    std::string part = FreePart("xl/charts/chart", ".xml"), drawing, x;
    SetPart(part, ChartXmlFor(c, refs));
    AddContentType(part, "application/vnd.openxmlformats-officedocument.drawingml.chart+xml");
    for (auto& rel : Rels(sh.part)) if (Ends(rel.second.first, "/drawing")) drawing = rel.second.second;
    if (drawing.empty() || !ReadPart(drawing, x)) {
        drawing = FreePart("xl/drawings/drawing", ".xml");
        x = std::string(kHead) + "<xdr:wsDr xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"></xdr:wsDr>";
        SetPart(drawing, x);
        AddContentType(drawing, "application/vnd.openxmlformats-officedocument.drawing+xml");
        TailElement(sh, "drawing", AddRel(sh.part, "drawing", drawing));
    }
    std::string rid = AddRel(drawing, "chart", part);
    int id = 1;
    XmlReader q(x);
    XTok t;
    while (q.Next(t)) if (t.type == XTok::START && Loc(t.name) == "cNvPr") id = std::max(id, ToInt(t.Attr("id")));
    ++id;
    int col = std::min(a.c2 + 2, kMaxCol - 10), row = std::min(a.r1, kMaxRow - 20);
    for (auto& o : Charts(s)) if (o.place.c1 < col + 8 && o.place.c2 >= col && o.place.r1 < row + 16 && o.place.r2 >= row) row = std::min(o.place.r2 + 2, kMaxRow - 20);
    auto corner = [&](const char* n, int rr, int cc) { return std::string("<xdr:") + n + "><xdr:col>" + std::to_string(cc) + "</xdr:col><xdr:colOff>0</xdr:colOff><xdr:row>" + std::to_string(rr) + "</xdr:row><xdr:rowOff>0</xdr:rowOff></xdr:" + n + ">"; };
    std::string el = "<xdr:twoCellAnchor xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">" +
        corner("from", row, col) + corner("to", row + 16, col + 8) +
        "<xdr:graphicFrame macro=\"\"><xdr:nvGraphicFramePr><xdr:cNvPr id=\"" + std::to_string(id) + "\" name=\"Chart " + std::to_string(id - 1) + "\" descr=\"" + XmlEscapeW(ChartShortDescription(c), true) +
        "\"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr><xdr:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/></xdr:xfrm><a:graphic>"
        "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"><c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:r=\"" + kRel + "\" r:id=\"" + rid +
        "\"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:twoCellAnchor>";
    size_t at = x.rfind("</");
    XmlReader z(x);
    while (z.Next(t)) if (t.type == XTok::START) { if (t.selfClose) { std::string root = x.substr(t.begin, t.end - t.begin); root.replace(root.rfind("/>"), 2, "></" + std::string(t.name) + ">"); x.replace(t.begin, t.end - t.begin, root); at = x.rfind("</"); } break; }
    if (at == std::string::npos) return L"The drawings of this sheet are damaged.";
    SetPart(drawing, x.insert(at, el));
    ++sh.charts;
    sh.rels.push_back(drawing);
    sh.dirty = modified = true;
    return L"";
}

std::wstring Workbook::DeleteChart(int s, const std::string& part) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so the chart cannot be deleted.";
    for (auto& c : Charts(s)) {
        if (c.part != part) continue;
        std::string x;
        ReadPart(c.drawing, x);
        P d = xd::Parse(x);
        if (!d) break;
        for (size_t i = 0; i < d->kids.size(); ++i) {
            bool here = false;
            xd::Look(*d->kids[i], [&](const Xn& k) { if (Loc(k.name) == "chart" && LocAttr(k, "id") == c.rid) here = true; return true; });
            if (!here) continue;
            auto before = Reachable();
            d->kids.erase(d->kids.begin() + i);
            SetPart(c.drawing, xd::Document(*d));
            DropRel(c.drawing, part);
            DropUnreachable(before);
            --sh.charts;
            sh.dirty = modified = true;
            return L"";
        }
    }
    return L"The chart could not be found in the file.";
}

// ---------------------------------------------------------------- .csv
static std::wstring Decode(const std::string& d) {
    if (d.size() >= 3 && !d.compare(0, 3, "\xEF\xBB\xBF")) return Utf8ToWide(std::string_view(d).substr(3));
    if (d.size() >= 2 && (unsigned char)d[0] == 0xFF && (unsigned char)d[1] == 0xFE) return std::wstring((const wchar_t*)(d.data() + 2), (d.size() - 2) / 2);
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, d.data(), (int)d.size(), nullptr, 0);
    UINT cp = n || d.empty() ? CP_UTF8 : CP_ACP;
    n = MultiByteToWideChar(cp, 0, d.data(), (int)d.size(), nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(cp, 0, d.data(), (int)d.size(), w.data(), n);
    return w;
}

bool Workbook::LoadCsv(const std::wstring& p, std::wstring& err) {
    std::string data;
    if (!ReadWhole(p, data)) { err = L"The file could not be read."; return false; }
    std::wstring t = Decode(data);
    // what separates the cells: the sign that is there most often in the first lines
    wchar_t sep = L',';
    if (t.compare(0, 4, L"sep=") == 0 && t.size() > 4) { sep = t[4]; size_t e = t.find(L'\n'); t.erase(0, e == std::wstring::npos ? t.size() : e + 1); }
    else {
        size_t best = 0;
        for (wchar_t c : {L',', L';', L'\t', L'|'}) {
            size_t n = 0, lines = 0;
            bool q = false;
            for (size_t i = 0; i < t.size() && lines < 20; ++i) { if (t[i] == L'"') q = !q; else if (!q && t[i] == L'\n') ++lines; else if (!q && t[i] == c) ++n; }
            if (n > best) { best = n; sep = c; }
        }
    }
    New();
    path = p;
    std::wstring name = p.substr(p.find_last_of(L"\\/") + 1);
    size_t dot = name.find_last_of(L'.');
    if (dot != std::wstring::npos) name.erase(dot);
    for (auto& c : name) if (wcschr(L"\\/?*[]:'", c)) c = L' ';
    if (name.size() > 31) name.resize(31);
    if (!name.empty()) RenameSheet(0, name);
    SYSTEMTIME st;
    GetLocalTime(&st);
    year_ = fixedNow ? 2026 : st.wYear;
    int r = 0, c = 0;
    std::wstring cell;
    bool q = false, was = false, lost = false;
    std::map<std::wstring, int> styles;
    auto put = [&]() {
        if (r >= kMaxRow || c >= kMaxCol) { lost = true; cell.clear(); return; }
        std::wstring fmt;
        // a formula in such a file is a text here: it may come from anywhere
        Value v = cell.empty() ? Value() : cell[0] == L'=' || cell[0] == L'\'' ? Value::Str(cell) : ParseEntry(cell, fmt, false, year_);
        if (v.t == V_STR && v.s.size() > 32767) { v.s.resize(32767); lost = true; }
        if (v.t != V_EMPTY) {
            Cell x;
            x.changed = true;
            x.t = v.t;
            x.n = v.n;
            if (v.t == V_STR) { x.str = Text(v.s); if (fmt.empty() && v.s.find(L'\n') != std::wstring::npos) fmt = L"\n"; }
            if (!fmt.empty()) {
                auto it = styles.find(fmt);
                if (it == styles.end()) it = styles.emplace(fmt, fmt == L"\n" ? StyleWith(0, ST_WRAP, 1, L"") : XfWithFormat(0, fmt)).first;
                x.style = it->second;
            }
            // 1.50, 2026-12-01, 1,25,000: as long as the cell is not changed it is written again just so
            if (v.t == V_NUM && CsvText(x, x.style) != cell) x.str = Text(cell);
            SetCell(0, r, c, x);
        }
        cell.clear();
    };
    for (size_t i = 0; i < t.size(); ++i) {
        wchar_t ch = t[i];
        if (q) {
            if (ch != L'"') { if (ch != L'\r') cell += ch; continue; }
            if (i + 1 < t.size() && t[i + 1] == L'"') { cell += ch; ++i; } else q = false;
        } else if (ch == L'"' && cell.empty() && !was) { q = was = true; }
        else if (ch == sep) { put(); ++c; was = false; }
        else if (ch == L'\n' || ch == L'\r') {
            put();
            if (ch == L'\r' && i + 1 < t.size() && t[i + 1] == L'\n') ++i;
            ++r;
            c = 0;
            was = false;
        } else cell += ch;
    }
    put();
    undo_.clear();
    redo_.clear();
    modified = false;
    if (lost) { err = L"The file has more than Excel can hold. What did not fit is left out."; }
    return true;
}

bool Workbook::OnlyValues(int s) const {
    if (sheets.size() > 1 || !sheets[s].comments.empty() || sheets[s].charts || sheets[s].pictures || !sheets[s].merges.empty()) return false;
    for (auto& r : sheets[s].rows) for (auto& c : r.second.cells) if (c.second.f || Font(c.second.style).b || Font(c.second.style).i || Font(c.second.style).u) return false;
    return true;
}
// numbers with all their digits, dates and percentages as they are shown
std::wstring Workbook::CsvText(const Cell& x, int style) const {
    std::wstring f = FormatCode(style);
    if (!x.f && x.str >= 0) {
        std::wstring was;
        Value v = ParseEntry(Text(x.str), was, false, year_);
        if (v.t == V_NUM && v.n == x.n && (was.empty() ? L"General" : was) == f) return Text(x.str);
    }
    return !IsDateFormat(f) && f.find(L'%') == std::wstring::npos ? FullNumber(x.n) : FormatValue(Value::Num(x.n), f, date1904);
}
bool Workbook::SaveCsv(int s, const std::wstring& p, std::wstring& err) const {
    int rows, cols;
    Extent(s, rows, cols);
    bool tab = p.size() > 4 && SameText(p.substr(p.size() - 4), L".tsv");
    wchar_t sep = tab ? L'\t' : L',';
    std::wstring o;
    for (int r = 0; r < rows; ++r) {
        int last = -1;
        for (int c = 0; c < cols; ++c) if (const Cell* x = At(s, r, c); x && x->t != V_EMPTY) last = c;
        for (int c = 0; c <= last; ++c) {
            if (c) o += sep;
            const Cell* x = At(s, r, c);
            if (!x || x->t == V_EMPTY) continue;
            std::wstring t = x->t == V_NUM ? CsvText(*x, StyleAt(s, r, c)) : Shown(s, r, c);
            if (t.find_first_of(std::wstring(L"\"\r\n") + sep) == std::wstring::npos) { o += t; continue; }
            o += L'"';
            for (wchar_t ch : t) { if (ch == L'"') o += ch; if (ch == L'\n') o += L'\r'; o += ch; }
            o += L'"';
        }
        o += L"\r\n";
    }
    std::string d = "\xEF\xBB\xBF" + WideToUtf8(o);
    std::wstring tmp = p + L".tmp";
    if (!WriteWhole(tmp, {&d}) || !TakePlace(tmp, p)) { DeleteFileW(tmp.c_str()); err = L"The file could not be written."; return false; }
    return true;
}

}  // namespace xl
