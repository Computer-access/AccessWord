#include "workbook.h"
#include "oldopen.h"
#include "files.h"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cwctype>

#include "xml.h"

namespace xl {

static const size_t kNone = (size_t)-1;

// ---------------------------------------------------------------- XML helpers
static std::string_view Local(std::string_view n) {
    size_t p = n.find(':');
    return p == std::string_view::npos ? n : n.substr(p + 1);
}
static std::string Prefix(std::string_view n) {
    size_t p = n.find(':');
    return p == std::string_view::npos ? std::string() : std::string(n.substr(0, p + 1));
}
static std::string_view LocalAttr(const XTok& t, std::string_view n) {  // r:id whatever the prefix is
    for (auto& a : t.attrs) if (Local(a.name) == n) return a.value;
    return {};
}
static bool On(std::string_view v) { return v == "1" || v == "true" || v == "on"; }
static std::wstring W(std::string_view escaped) { return Utf8ToWide(XmlUnescape(escaped)); }

static std::string Quoted(std::string_view v) {  // an attribute value taken from the file
    std::string s;
    for (char c : v) { if (c == '"') s += "&quot;"; else s += c; }
    return s;
}
// The start tag again, with one attribute set or (value nullptr) removed.
static std::string WithAttr(const XTok& t, std::string_view name, const std::string* value) {
    std::string s = "<" + std::string(t.name);
    bool done = false;
    for (auto& a : t.attrs) {
        if (a.name == name) {
            if (value) s += " " + std::string(name) + "=\"" + *value + "\"";
            done = true;
        } else s += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
    }
    if (!done && value) s += " " + std::string(name) + "=\"" + *value + "\"";
    return s + (t.selfClose ? "/>" : ">");
}

// Text of a string item or comment; the reading aids (rPh) of Japanese files are left out.
static std::wstring ItemText(std::string_view xml, bool* rich) {
    XmlReader r(xml.data(), xml.size());
    XTok t;
    std::string out;
    int skip = 0, in = 0;
    if (rich) *rich = false;
    while (r.Next(t)) {
        std::string_view n = Local(t.name);
        if (t.type == XTok::START) {
            if (t.selfClose) continue;
            if (n == "rPh") ++skip;
            else if (n == "t") ++in;
            else if (n == "r" && rich) *rich = true;
        } else if (t.type == XTok::END) {
            if (n == "rPh") --skip;
            else if (n == "t") --in;
        } else if (t.type == XTok::TEXT && in > 0 && skip == 0) out += XmlUnescape(t.text);
    }
    return Utf8ToWide(out);
}
// Excel writes characters that XML does not allow as _x000D_
static std::wstring DecodeX(const std::wstring& s) {
    if (s.find(L"_x") == std::wstring::npos) return s;
    std::wstring o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'_' && i + 6 < s.size() && s[i + 1] == L'x' && s[i + 6] == L'_') {
            unsigned v = 0;
            bool ok = true;
            for (int k = 2; k < 6; ++k) { wchar_t c = s[i + k]; if (!iswxdigit(c)) ok = false; else v = v * 16 + (iswdigit(c) ? c - L'0' : towlower(c) - L'a' + 10); }
            if (ok) { o += (wchar_t)v; i += 6; continue; }
        }
        o += s[i];
    }
    return o;
}
static std::string EncodeX(const std::wstring& s) {
    std::wstring o;
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if ((c < 32 && c != L'\t' && c != L'\n') || c == 0xFFFE || c == 0xFFFF) {
            wchar_t b[10];
            swprintf(b, 10, L"_x%04X_", (unsigned)c);
            o += b;
        } else if (c == L'_' && i + 6 < s.size() && s[i + 1] == L'x' && s[i + 6] == L'_' && iswxdigit(s[i + 2]) && iswxdigit(s[i + 3]) &&
                   iswxdigit(s[i + 4]) && iswxdigit(s[i + 5])) o += L"_x005F_";
        else o += c;
    }
    return XmlEscape(WideToUtf8(o));
}

static std::string Num(double v) {
    char b[40];
    auto r = std::to_chars(b, b + sizeof(b), v);
    std::string s(b, r.ptr);
    for (auto& c : s) if (c == 'e') c = 'E';
    return s;
}

std::vector<Area> Areas(const std::wstring& sqref) {
    std::vector<Area> v;
    size_t i = 0;
    while (i < sqref.size()) {
        size_t e = sqref.find(L' ', i);
        if (e == std::wstring::npos) e = sqref.size();
        Area a;
        if (e > i && ParseRange(sqref.substr(i, e - i), a.r1, a.c1, a.r2, a.c2)) v.push_back(a);
        i = e + 1;
    }
    return v;
}
static std::string AreaText(const Area& a) {
    if (a.r1 == 0 && a.r2 == kMaxRow - 1) return WideToUtf8(ColName(a.c1) + L":" + ColName(a.c2));
    if (a.c1 == 0 && a.c2 == kMaxCol - 1) return std::to_string(a.r1 + 1) + ":" + std::to_string(a.r2 + 1);
    return WideToUtf8(RangeName(a.r1, a.c1, a.r2, a.c2));
}

// Copies XML and changes pieces of it.
struct Patch {
    const std::string& src;
    std::string out;
    size_t copied = 0;
    bool any = false;
    explicit Patch(const std::string& s) : src(s) {}
    void Put(size_t b, size_t e, const std::string& with) {
        out.append(src, copied, b - copied);
        out += with;
        copied = e;
        any = true;
    }
    std::string Done() { out.append(src, copied, std::string::npos); copied = src.size(); return std::move(out); }
};

static std::string Dir(const std::string& part) { size_t p = part.rfind('/'); return p == std::string::npos ? "" : part.substr(0, p + 1); }
static std::string RelsPath(const std::string& part) {
    size_t p = part.rfind('/');
    return p == std::string::npos ? "_rels/" + part + ".rels" : part.substr(0, p + 1) + "_rels/" + part.substr(p + 1) + ".rels";
}
static std::string Resolve(const std::string& part, const std::string& target) {
    std::string t = target;
    size_t h = t.find('#');
    if (h != std::string::npos) t = t.substr(0, h);
    if (!t.empty() && t[0] == '/') return t.substr(1);
    std::string d = Dir(part);
    while (t.compare(0, 3, "../") == 0 || t.compare(0, 2, "./") == 0) {
        if (t[1] == '/') { t = t.substr(2); continue; }
        t = t.substr(3);
        if (!d.empty()) { d.pop_back(); d = Dir(d); }
    }
    return d + t;
}
static bool EndsWith(const std::string& s, const char* e) { size_t n = strlen(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }

static long long Key(int s, int r, int c) { return ((long long)s << 36) | ((long long)r << 14) | c; }

// ---------------------------------------------------------------- parts
bool Workbook::ReadPart(const std::string& name, std::string& out) const {
    auto it = parts_.find(name);
    if (it != parts_.end()) { out = it->second; return true; }
    if (removed_.count(name) || !haveZip_) return false;
    return zip_.Read(name, out);
}
void Workbook::SetPart(const std::string& name, std::string data) {
    // the name as the file has it
    std::string n = name;
    if (haveZip_) if (const zipx::Entry* e = zip_.Find(name)) n = e->name;
    parts_[n] = std::move(data);
    removed_.erase(n);
}
std::vector<std::string> Workbook::PartNames() const {
    std::vector<std::string> v;
    if (haveZip_) for (auto& e : zip_.Entries()) if (!removed_.count(e.name)) v.push_back(e.name);
    for (auto& p : parts_) if (!haveZip_ || !zip_.Find(p.first)) v.push_back(p.first);
    return v;
}
std::map<std::string, std::pair<std::string, std::string>> Workbook::Rels(const std::string& part) const {
    std::map<std::string, std::pair<std::string, std::string>> m;
    std::string x;
    if (!ReadPart(RelsPath(part), x)) return m;
    XmlReader r(x);
    XTok t;
    while (r.Next(t))
        if (t.type == XTok::START && Local(t.name) == "Relationship") {
            bool ext = t.Attr("TargetMode") == "External";
            std::string target = XmlUnescape(t.Attr("Target"));
            m[std::string(t.Attr("Id"))] = {std::string(t.Attr("Type")) + (ext ? " external" : ""), ext ? target : Resolve(part, target)};
        }
    return m;
}

void Workbook::AddContentType(const std::string& part, const std::string& type) {
    std::string x;
    if (!ReadPart("[Content_Types].xml", x)) return;
    size_t p = x.rfind("</");
    if (p == std::string::npos) return;
    XmlReader r(x);
    XTok t;
    std::string pre;
    while (r.Next(t)) if (t.type == XTok::START && Local(t.name) == "Types") { pre = Prefix(t.name); break; }
    x.insert(p, "<" + pre + "Override PartName=\"/" + part + "\" ContentType=\"" + type + "\"/>");
    SetPart("[Content_Types].xml", x);
}

std::set<std::string> Workbook::Reachable() const {
    std::set<std::string> seen;
    std::vector<std::string> todo;
    for (auto& r : Rels("")) if (r.second.first.find(" external") == std::string::npos) todo.push_back(r.second.second);
    while (!todo.empty()) {
        std::string p = todo.back();
        todo.pop_back();
        if (!seen.insert(p).second) continue;
        for (auto& r : Rels(p)) if (r.second.first.find(" external") == std::string::npos) todo.push_back(r.second.second);
    }
    return seen;
}
// Parts that nothing in the workbook uses any more (after a sheet was deleted) leave the file.
void Workbook::DropUnreachable(const std::set<std::string>& before) {
    std::set<std::string> now = Reachable(), gone;
    for (auto& p : before) if (!now.count(p)) { gone.insert(p); gone.insert(RelsPath(p)); }
    if (gone.empty()) return;
    for (auto& p : gone) {
        std::string name = p;
        if (haveZip_) if (const zipx::Entry* e = zip_.Find(p)) name = e->name;
        parts_.erase(name);
        removed_.insert(name);
    }
    std::string x;
    if (!ReadPart("[Content_Types].xml", x)) return;
    Patch pt(x);
    XmlReader r(x);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START || Local(t.name) != "Override") continue;
        std::string n = XmlUnescape(t.Attr("PartName"));
        if (!n.empty() && n[0] == '/') n = n.substr(1);
        if (!gone.count(n)) continue;
        size_t b = t.begin, e = r.SkipElement(t);
        pt.Put(b, e, "");
    }
    if (pt.any) SetPart("[Content_Types].xml", pt.Done());
}

// ---------------------------------------------------------------- loading
static const char* kNs = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
static const char* kNsR = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char* kXmlHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";

static std::string EmptySheetXml() {
    return std::string(kXmlHead) + "<worksheet xmlns=\"" + kNs + "\" xmlns:r=\"" + kNsR +
           "\"><dimension ref=\"A1\"/><sheetViews><sheetView workbookViewId=\"0\"/></sheetViews><sheetFormatPr defaultRowHeight=\"15\"/>"
           "<sheetData/><pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" footer=\"0.3\"/></worksheet>";
}

void Workbook::New() {
    *this = Workbook();
    std::string h = kXmlHead, ns = kNs;
    parts_["[Content_Types].xml"] = h + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>";
    parts_["_rels/.rels"] = h + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" + kNsR + "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>";
    parts_["xl/workbook.xml"] = h + "<workbook xmlns=\"" + ns + "\" xmlns:r=\"" + kNsR + "\"><bookViews><workbookView xWindow=\"0\" yWindow=\"0\" "
        "windowWidth=\"22260\" windowHeight=\"12645\"/></bookViews><sheets><sheet name=\"Sheet1\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>";
    parts_["xl/_rels/workbook.xml.rels"] = h + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" + kNsR + "/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"" + kNsR + "/styles\" Target=\"styles.xml\"/></Relationships>";
    parts_["xl/styles.xml"] = h + "<styleSheet xmlns=\"" + ns + "\"><fonts count=\"1\"><font><sz val=\"11\"/><name val=\"Calibri\"/><family val=\"2\"/></font></fonts>"
        "<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
        "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/></cellXfs>"
        "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles></styleSheet>";
    parts_["xl/worksheets/sheet1.xml"] = EmptySheetXml();
    std::wstring err;
    LoadAll(err);
}

bool Workbook::Load(const std::wstring& p, std::wstring& err) {
    *this = Workbook();
    char b[9] = {0};
    unsigned got = 0;
    size_t dot = p.find_last_of(L'.');
    if (dot != std::wstring::npos && _wcsicmp(p.c_str() + dot, L".xls") == 0 && ReadStart(p, b, 8, got) && got >= 4 && memcmp(b, "PK", 2) != 0 && memcmp(b, "\xD0\xCF\x11\xE0", 4) != 0) {
        std::string all;                                   // values with tabs or commas that call themselves .xls
        if (ReadWhole(p, all) && all.substr(0, 4000).find('<') == std::string::npos) { bool ok = LoadCsv(p, err); origin.old = origin.web = true; return ok; }
    }
    if (!OpenOffice(p, OFFICE_SHEET, zip_, err, origin)) return false;
    haveZip_ = true;
    path = p;
    return LoadAll(err);
}

bool Workbook::LoadAll(std::wstring& err) {
    for (auto& r : Rels("")) {
        if (EndsWith(r.second.first, "/officeDocument")) wbPart_ = r.second.second;
        if (r.second.first.find("digital-signature/origin") != std::string::npos) isSigned = true;
    }
    if (!ReadPart(wbPart_, wbXml_)) { err = L"It is not an Excel workbook."; return false; }
    auto rels = Rels(wbPart_);
    int active = 0;
    {
        XmlReader r(wbXml_);
        XTok t;
        bool spread = false;
        while (r.Next(t)) {
            if (t.type != XTok::START) continue;
            std::string_view n = Local(t.name);
            if (n == "workbook") spread = true;
            else if (n == "workbookPr") date1904 = On(t.Attr("date1904"));
            else if (n == "workbookProtection") structureLocked = On(t.Attr("lockStructure"));
            else if (n == "workbookView") active = ToInt(t.Attr("activeTab"));
            else if (n == "calcPr") fullCalc_ = On(t.Attr("fullCalcOnLoad"));
            else if (n == "sheet") {
                Sheet s;
                s.name = W(t.Attr("name"));
                s.id = std::string(t.Attr("sheetId"));
                s.rid = std::string(LocalAttr(t, "id"));
                s.hidden = t.Attr("state") == "hidden" ? 1 : t.Attr("state") == "veryHidden" ? 2 : 0;
                auto it = rels.find(s.rid);
                if (it == rels.end()) { err = L"The sheet " + s.name + L" is missing in the file."; return false; }
                s.part = it->second.second;
                s.grid = EndsWith(it->second.first, "/worksheet");
                sheets.push_back(std::move(s));
            } else if (n == "definedName") {
                NameInfo d;
                d.name = W(t.Attr("name"));
                if (t.Has("localSheetId")) d.sheet = ToInt(t.Attr("localSheetId"), -1);
                d.hidden = On(t.Attr("hidden"));
                for (auto& a : t.attrs) if (a.name != "localSheetId") d.tag += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
                if (!t.selfClose) {
                    std::string text;
                    while (r.Next(t) && t.type != XTok::END) if (t.type == XTok::TEXT) text += XmlUnescape(t.text);
                    d.text = Utf8ToWide(text);
                }
                names_.push_back(std::move(d));
            }
        }
        if (!spread || sheets.empty()) { err = L"It is not an Excel workbook that Accessible Office can read."; return false; }
    }
    for (auto& r : rels) {
        if (EndsWith(r.second.first, "/styles")) stylesPart_ = r.second.second;
        else if (EndsWith(r.second.first, "/sharedStrings")) sstPart_ = r.second.second;
        else if (EndsWith(r.second.first, "/vbaProject")) macros = true;
    }
    LoadStyles();
    LoadStrings();
    bool any = false;
    for (auto& s : sheets) {
        if (!s.grid) continue;
        if (!LoadSheet(s, err)) return false;
        any = true;
    }
    if (!any) { err = L"The workbook has no sheet with cells."; return false; }
    firstSheet = std::max(0, std::min(active, (int)sheets.size() - 1));
    if (!sheets[firstSheet].grid || sheets[firstSheet].hidden)
        for (int i = 0; i < (int)sheets.size(); ++i) if (sheets[i].grid && !sheets[i].hidden) { firstSheet = i; break; }
    if (!sheets[firstSheet].grid) for (int i = 0; i < (int)sheets.size(); ++i) if (sheets[i].grid) { firstSheet = i; break; }
    // formulas without a saved value, and TODAY and the like
    BuildGraph();
    for (auto& n : nodes_) {
        Cell* c = Find(n.s, n.r, n.c);
        if (fullCalc_ || (c && c->t == V_EMPTY) || n.code->isVolatile) touched_.insert(Key(n.s, n.r, n.c));
    }
    Recalculate();
    modified = false;
    return true;
}

void Workbook::LoadStyles() {
    if (!stylesPart_.empty()) ReadPart(stylesPart_, stylesXml_);
    XmlReader r(stylesXml_);
    XTok t;
    std::string in;
    while (r.Next(t)) {
        std::string_view n = Local(t.name);
        if (t.type == XTok::END) { if (n == in) in.clear(); continue; }
        if (t.type != XTok::START) continue;
        if (in.empty() && (n == "numFmts" || n == "fonts" || n == "cellXfs")) { if (!t.selfClose) in = std::string(n); continue; }
        if (n == "numFmt" && in == "numFmts") numFmts_[ToInt(t.Attr("numFmtId"))] = W(t.Attr("formatCode"));
        else if (n == "font" && in == "fonts") {
            FontInfo f;
            size_t b = t.begin, e = r.SkipElement(t);
            f.raw = stylesXml_.substr(b, e - b);
            XmlReader q(f.raw);
            XTok u;
            while (q.Next(u)) {
                if (u.type != XTok::START) continue;
                std::string_view m = Local(u.name);
                bool on = !u.Has("val") || On(u.Attr("val"));
                if (m == "b") f.b = on;
                else if (m == "i") f.i = on;
                else if (m == "u") f.u = u.Attr("val") != "none";
                else if (m == "sz") f.size = strtod(std::string(u.Attr("val")).c_str(), nullptr);
            }
            fonts_.push_back(std::move(f));
        } else if (n == "xf" && in == "cellXfs") {
            XfInfo x;
            x.numFmt = ToInt(t.Attr("numFmtId"));
            x.font = ToInt(t.Attr("fontId"));
            x.quote = On(t.Attr("quotePrefix"));
            size_t b = t.begin, e = r.SkipElement(t);
            x.raw = stylesXml_.substr(b, e - b);
            XmlReader q(x.raw);
            XTok u;
            while (q.Next(u)) {
                if (u.type != XTok::START) continue;
                if (Local(u.name) == "alignment") {
                    std::string_view a = u.Attr("horizontal");
                    x.align = a == "left" ? 1 : a == "center" ? 2 : a == "right" ? 3 : 0;
                    x.wrap = On(u.Attr("wrapText"));
                } else if (Local(u.name) == "protection" && u.Has("locked")) x.locked = On(u.Attr("locked"));
            }
            xfs_.push_back(std::move(x));
        }
    }
    oldFonts_ = fonts_.size();
    oldXfs_ = xfs_.size();
    if (fonts_.empty()) fonts_.push_back(FontInfo());
    if (xfs_.empty()) xfs_.push_back(XfInfo());
}

int Workbook::Text(const std::wstring& t) {
    auto it = poolIndex_.find(t);
    if (it != poolIndex_.end()) return it->second;
    pool_.push_back(t);
    int i = (int)pool_.size() - 1;
    poolIndex_.emplace(t, i);
    return i;
}

void Workbook::LoadStrings() {
    std::string x;
    if (sstPart_.empty() || !ReadPart(sstPart_, x)) return;
    XmlReader r(x);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START || Local(t.name) != "si") continue;
        size_t b = t.begin, e = r.SkipElement(t);
        bool rich;
        sstText_.push_back(Text(DecodeX(ItemText(std::string_view(x).substr(b, e - b), &rich))));
        sstRich_.push_back(rich);
    }
    sstCount_ = (int)sstText_.size();
}

// 2026-12-25T10:30:00 of cells with t="d"
static bool IsoDate(const std::string& s, bool d1904, double& v) {
    int y = 0, m = 0, d = 0, h = 0, mi = 0;
    double sec = 0;
    int n = sscanf(s.c_str(), "%d-%d-%dT%d:%d:%lf", &y, &m, &d, &h, &mi, &sec);
    if (n < 3) return false;
    v = DateToSerial(y, m, d, d1904) + (h * 3600 + mi * 60 + sec) / 86400;
    return true;
}

bool Workbook::LoadSheet(Sheet& s, std::wstring& err) {
    auto data = std::make_shared<std::string>();
    if (!ReadPart(s.part, *data)) { err = L"The sheet " + s.name + L" is missing in the file."; return false; }
    s.xml = data;
    const std::string& x = *data;
    s.rows.clear();
    s.arrays.clear();
    s.usedR = s.usedC = 0;
    XmlReader r(x);
    XTok t;
    bool found = false;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = Local(t.name);
        if (n == "worksheet") s.pre = Prefix(t.name);
        else if (n == "sheetData") { found = true; break; }
        else if (n == "sheetFormatPr" && t.Has("defaultColWidth")) s.defWidth = strtod(std::string(t.Attr("defaultColWidth")).c_str(), nullptr);
        else if (n == "col") {
            ColInfo c;
            c.min = std::max(0, ToInt(t.Attr("min"), 1)) - 1;
            c.max = std::max(0, ToInt(t.Attr("max"), 1)) - 1;
            c.width = t.Has("width") ? strtod(std::string(t.Attr("width")).c_str(), nullptr) : -1;
            c.style = ToInt(t.Attr("style"), 0);
            c.hidden = On(t.Attr("hidden"));
            c.custom = On(t.Attr("customWidth"));
            for (auto& a : t.attrs)
                if (a.name != "min" && a.name != "max" && a.name != "width" && a.name != "style" && a.name != "hidden" && a.name != "customWidth")
                    c.rest += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
            if (c.min >= 0 && c.max < kMaxCol && c.min <= c.max) s.cols.push_back(c);
        }
    }
    if (!found) { err = L"The sheet " + s.name + L" could not be read."; return false; }
    s.head = x.substr(0, t.begin);
    if (t.selfClose) s.tail = x.substr(t.end);
    else {
        int row = -1;
        std::map<int, std::pair<std::pair<int, int>, std::wstring>> masters;
        bool closed = false;
        while (r.Next(t)) {
            if (t.type == XTok::END && Local(t.name) == "sheetData") { closed = true; break; }
            if (t.type != XTok::START || Local(t.name) != "row") continue;
            Row w;
            row = t.Has("r") ? std::max(0, ToInt(t.Attr("r"))) - 1 : row + 1;
            if (row < 0 || row >= kMaxRow) { err = L"The sheet " + s.name + L" has a row that Excel does not allow."; return false; }
            bool custom = On(t.Attr("customFormat"));
            w.hidden = On(t.Attr("hidden"));
            if (custom) w.style = ToInt(t.Attr("s"));
            for (auto& a : t.attrs)
                if (a.name != "r" && a.name != "spans" && !(custom && (a.name == "s" || a.name == "customFormat")))
                    w.tag += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
            int col = -1;
            if (!t.selfClose) {
                while (r.Next(t)) {
                    std::string_view n = Local(t.name);
                    if (t.type == XTok::END && n == "row") break;
                    if (t.type == XTok::END_OF_FILE) break;
                    if (t.type != XTok::START) continue;
                    if (n != "c") { size_t b = t.begin, e = r.SkipElement(t); w.extra += x.substr(b, e - b); continue; }
                    Cell c;
                    int cr = row, cc = col + 1;
                    if (t.Has("r")) {
                        if (!ParseAddr(Utf8ToWide(t.Attr("r")), cr, cc) || cr != row) { err = L"The sheet " + s.name + L" has a cell with a wrong place."; return false; }
                    } else c.retag = true;
                    if (cc >= kMaxCol) { err = L"The sheet " + s.name + L" has a cell with a wrong place."; return false; }
                    col = cc;
                    std::string type(t.Attr("t"));
                    c.style = ToInt(t.Attr("s"));
                    if (c.style < 0 || c.style >= (int)xfs_.size()) c.style = 0;
                    std::string extra;
                    for (auto& a : t.attrs)
                        if (a.name != "r" && a.name != "s" && a.name != "t") extra += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
                    c.rawB = t.begin;
                    std::string v;
                    bool hasV = false;
                    if (!t.selfClose) {
                        while (r.Next(t)) {
                            std::string_view m = Local(t.name);
                            if (t.type == XTok::END && m == "c") break;
                            if (t.type == XTok::END_OF_FILE) break;
                            if (t.type != XTok::START) continue;
                            if (m == "v") {
                                hasV = true;
                                if (!t.selfClose) while (r.Next(t) && t.type != XTok::END) if (t.type == XTok::TEXT) v += XmlUnescape(t.text);
                            } else if (m == "f") {
                                auto f = std::make_shared<CellFormula>();
                                std::string ft(t.Attr("t"));
                                f->kind = ft == "shared" ? F_SHARED : ft == "array" ? F_ARRAY : ft == "dataTable" ? F_TABLE : F_NORMAL;
                                f->si = f->kind == F_SHARED ? ToInt(t.Attr("si"), -1) : -1;
                                f->attrs = extra;
                                f->area = {cr, cc, cr, cc};
                                std::wstring ref = W(t.Attr("ref"));
                                size_t b = t.begin, e = t.end;
                                std::string text;
                                if (!t.selfClose) { while (r.Next(t) && t.type != XTok::END) if (t.type == XTok::TEXT) text += XmlUnescape(t.text); e = t.end; }
                                f->raw = x.substr(b, e - b);
                                f->text = Utf8ToWide(text);
                                if (f->kind == F_ARRAY || f->kind == F_TABLE) {
                                    if (!ref.empty()) ParseRange(ref, f->area.r1, f->area.c1, f->area.r2, f->area.c2);
                                    s.arrays.push_back(f->area);
                                }
                                if (f->kind == F_SHARED) {
                                    if (!f->text.empty()) masters[f->si] = {{cr, cc}, f->text};
                                    else {
                                        auto it = masters.find(f->si);
                                        if (it != masters.end()) f->text = MoveFormula(it->second.second, cr - it->second.first.first, cc - it->second.first.second);
                                    }
                                }
                                c.f = f;
                            } else if (m == "is") {
                                size_t b = t.begin, e = r.SkipElement(t);
                                c.t = V_STR;
                                c.str = Text(DecodeX(ItemText(std::string_view(x).substr(b, e - b), &c.rich)));
                            } else r.SkipElement(t);
                        }
                    }
                    c.rawE = r.Pos();
                    if (hasV && type != "inlineStr") {
                        if (type == "s") {
                            int i = ToInt(v, -1);
                            if (i >= 0 && i < sstCount_) { c.t = V_STR; c.sst = i; c.str = sstText_[i]; c.rich = sstRich_[i]; }
                        } else if (type == "str") { c.t = V_STR; c.str = Text(DecodeX(Utf8ToWide(v))); }
                        else if (type == "b") { c.t = V_BOOL; c.n = On(v) ? 1 : 0; }
                        else if (type == "e") { c.t = V_ERR; c.n = ErrFromText(Utf8ToWide(v)); if (!c.n) c.n = E_VALUE; }
                        else if (type == "d") { if (IsoDate(v, date1904, c.n)) c.t = V_NUM; else { c.t = V_STR; c.str = Text(Utf8ToWide(v)); } }
                        else if (!v.empty()) { c.t = V_NUM; c.n = strtod(v.c_str(), nullptr); }
                    }
                    if (c.t != V_EMPTY || c.f) { s.usedR = std::max(s.usedR, cr + 1); s.usedC = std::max(s.usedC, cc + 1); }
                    if (!w.cells.empty() && cc <= w.cells.back().first) { err = L"The sheet " + s.name + L" has cells in a wrong order."; return false; }
                    w.cells.emplace_back(cc, std::move(c));
                }
            }
            if (s.rows.count(row)) { err = L"The sheet " + s.name + L" has a row twice."; return false; }
            s.rows.emplace_hint(s.rows.end(), row, std::move(w));
        }
        if (!closed) { err = L"The sheet " + s.name + L" is damaged: its end is missing."; return false; }
        s.tail = x.substr(t.end);
    }
    LoadTail(s);
    return true;
}

static const std::set<std::string_view> kFormulaTags = {"f", "formula", "formula1", "formula2"};

// What stands after the cells: merged cells, links, checks, protection; and the parts of the sheet.
void Workbook::LoadTail(Sheet& s) {
    s.merges.clear();
    s.links.clear();
    s.checks.clear();
    s.tables.clear();
    s.comments.clear();
    s.pivotAreas.clear();
    s.rels.clear();
    s.isProtected = s.filtered = false;
    s.charts = s.pictures = s.pivots = 0;
    auto rels = Rels(s.part);
    XmlReader r(s.tail);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = Local(t.name);
        if (n == "sheetProtection") s.isProtected = On(t.Attr("sheet"));
        else if (n == "autoFilter") s.filtered = true;
        else if (n == "mergeCell") { for (auto& a : Areas(W(t.Attr("ref")))) s.merges.push_back(a); }
        else if (n == "hyperlink") {
            Link l;
            auto a = Areas(W(t.Attr("ref")));
            if (a.empty()) continue;
            l.a = a[0];
            auto it = rels.find(std::string(LocalAttr(t, "id")));
            if (it != rels.end()) l.target = Utf8ToWide(it->second.second);
            std::wstring loc = W(t.Attr("location"));
            if (!loc.empty()) l.target += (l.target.empty() ? L"" : L"#") + loc;
            s.links.push_back(l);
        } else if (n == "dataValidation") {
            Validation v;
            v.type = W(t.Attr("type"));
            v.list = v.type == L"list" && !On(t.Attr("showDropDown"));  // the attribute hides the list
            v.on = Areas(W(t.Attr("sqref")));
            v.op = W(t.Attr("operator"));
            v.prompt = W(t.Attr("prompt"));
            v.error = W(t.Attr("error"));
            v.title = W(t.Attr("promptTitle"));
            v.errorTitle = W(t.Attr("errorTitle"));
            v.tells = On(t.Attr("showInputMessage"));
            v.stop = t.Attr("errorStyle").empty() || t.Attr("errorStyle") == "stop";
            v.note = t.Attr("errorStyle") == "information";
            v.shown = On(t.Attr("showErrorMessage"));
            v.blank = On(t.Attr("allowBlank"));
            if (!t.selfClose) {
                size_t b = t.end, e = r.SkipElement(t);
                std::string in = s.tail.substr(b, e - b);
                XmlReader q(in);
                XTok u;
                std::string_view cur;
                int depth1 = 0, depth2 = 0;
                while (q.Next(u)) {
                    std::string_view m = Local(u.name);
                    if (u.type == XTok::START && !u.selfClose) { cur = m; if (m == "formula1") ++depth1; if (m == "formula2") ++depth2; }
                    else if (u.type == XTok::END) { cur = {}; if (m == "formula1") --depth1; if (m == "formula2") --depth2; }
                    else if (u.type == XTok::TEXT) {
                        if (depth1 > 0) v.f1 += Utf8ToWide(XmlUnescape(u.text));
                        else if (depth2 > 0) v.f2 += Utf8ToWide(XmlUnescape(u.text));
                        else if (cur == "sqref") v.on = Areas(W(u.text));
                    }
                }
            }
            s.checks.push_back(v);
        }
    }
    std::map<std::pair<int, int>, std::wstring> threads;
    for (auto& rel : rels) {
        const std::string &type = rel.second.first, &part = rel.second.second;
        if (type.find(" external") != std::string::npos) continue;
        s.rels.push_back(part);
        std::string x;
        if (EndsWith(type, "/comments")) {
            if (!ReadPart(part, x)) continue;
            XmlReader q(x);
            while (q.Next(t)) {
                if (t.type != XTok::START || Local(t.name) != "comment") continue;
                int rr, cc;
                bool ok = ParseAddr(W(t.Attr("ref")), rr, cc);
                size_t b = t.begin, e = q.SkipElement(t);
                if (ok) s.comments[{rr, cc}] = DecodeX(ItemText(std::string_view(x).substr(b, e - b), nullptr));
            }
        } else if (type.find("threadedComment") != std::string::npos) {
            if (!ReadPart(part, x)) continue;
            XmlReader q(x);
            while (q.Next(t)) {
                if (t.type != XTok::START || Local(t.name) != "threadedComment") continue;
                int rr, cc;
                bool ok = ParseAddr(W(t.Attr("ref")), rr, cc);
                size_t b = t.begin, e = q.SkipElement(t);
                std::string_view in = std::string_view(x).substr(b, e - b);
                std::string tag = "text";
                XmlReader z(in.data(), in.size());
                XTok u;
                while (z.Next(u)) if (u.type == XTok::START && Local(u.name) == "text") { tag = std::string(u.name); break; }
                std::wstring text = CollectText(in, tag);
                if (ok) { auto& w = threads[{rr, cc}]; w += (w.empty() ? L"" : L"\r\n") + text; }
            }
        } else if (EndsWith(type, "/table")) {
            if (!ReadPart(part, x)) continue;
            XmlReader q(x);
            while (q.Next(t)) {
                if (t.type != XTok::START || Local(t.name) != "table") continue;
                TableInfo i;
                i.part = part;
                i.name = W(t.Attr("displayName"));
                auto a = Areas(W(t.Attr("ref")));
                if (!a.empty()) i.a = a[0];
                i.totals = ToInt(t.Attr("totalsRowCount")) > 0;
                i.header = !t.Has("headerRowCount") || ToInt(t.Attr("headerRowCount")) > 0;
                if (x.find("filterColumn") != std::string::npos) s.filtered = true;
                s.tables.push_back(i);
                break;
            }
        } else if (EndsWith(type, "/pivotTable")) {
            ++s.pivots;
            if (!ReadPart(part, x)) continue;
            XmlReader q(x);
            while (q.Next(t)) if (t.type == XTok::START && Local(t.name) == "location") { for (auto& a : Areas(W(t.Attr("ref")))) s.pivotAreas.push_back(a); break; }
        } else if (EndsWith(type, "/drawing")) {
            if (!ReadPart(part, x)) continue;
            XmlReader q(x);
            while (q.Next(t)) {
                if (t.type != XTok::START) continue;
                if (Local(t.name) == "graphicFrame") ++s.charts;
                else if (Local(t.name) == "pic") ++s.pictures;
            }
        }
    }
    for (auto& w : threads) s.comments[w.first] = w.second;
}

// ---------------------------------------------------------------- reading cells
static bool ByCol(const std::pair<int, Cell>& a, int c) { return a.first < c; }

const Cell* Workbook::At(int s, int r, int c) const {
    if (s < 0 || s >= (int)sheets.size()) return nullptr;
    auto it = sheets[s].rows.find(r);
    if (it == sheets[s].rows.end()) return nullptr;
    auto& v = it->second.cells;
    auto p = std::lower_bound(v.begin(), v.end(), c, ByCol);
    return p != v.end() && p->first == c ? &p->second : nullptr;
}
Cell* Workbook::Find(int s, int r, int c) { return const_cast<Cell*>(At(s, r, c)); }

CV Workbook::Get(int s, int r, int c) const {
    CV v;
    const Cell* x = At(s, r, c);
    if (!x) return v;
    v.t = x->t;
    v.n = x->n;
    if (x->t == V_STR) v.s = &pool_[x->str];
    return v;
}
void Workbook::Each(const Ref& a, const std::function<void(int, int, const CV&)>& f) const {
    if (a.sheet < 0 || a.sheet >= (int)sheets.size()) return;
    auto& rows = sheets[a.sheet].rows;
    for (auto it = rows.lower_bound(a.r1); it != rows.end() && it->first <= a.r2; ++it) {
        auto& v = it->second.cells;
        for (auto p = std::lower_bound(v.begin(), v.end(), a.c1, ByCol); p != v.end() && p->first <= a.c2; ++p) {
            if (p->second.t == V_EMPTY) continue;
            CV x;
            x.t = p->second.t;
            x.n = p->second.n;
            if (x.t == V_STR) x.s = &pool_[p->second.str];
            f(it->first, p->first, x);
        }
    }
}
void Workbook::Used(int s, int& rows, int& cols) const { rows = sheets[s].usedR; cols = sheets[s].usedC; }
void Workbook::Extent(int s, int& rows, int& cols) const {
    rows = cols = 0;
    for (auto& r : sheets[s].rows)
        for (auto& c : r.second.cells) if (c.second.t != V_EMPTY || c.second.f) { rows = std::max(rows, r.first + 1); cols = std::max(cols, c.first + 1); }
}
int Workbook::SheetIndex(const std::wstring& name) const {
    for (size_t i = 0; i < sheets.size(); ++i) if (SameText(sheets[i].name, name)) return (int)i;
    return -1;
}
bool Workbook::NameText(const std::wstring& name, int sheet, std::wstring& to) const {
    const NameInfo* best = nullptr;
    for (auto& n : names_) if (SameText(n.name, name) && (n.sheet == sheet || (n.sheet < 0 && !best))) best = &n;
    if (!best) return false;
    to = best->text;
    return true;
}
bool Workbook::SkipInSubtotal(int s, int r, int c, bool skipHidden) const {
    if (RowHidden(s, r) && (skipHidden || sheets[s].filtered)) return true;
    const Cell* x = At(s, r, c);
    return x && x->f && x->f->text.find(L"SUBTOTAL(") != std::wstring::npos;
}

Value Workbook::ValueOf(int s, int r, int c) const {
    Value v;
    CV x = Get(s, r, c);
    v.t = x.t;
    v.n = x.n;
    if (x.s) v.s = *x.s;
    return v;
}
const XfInfo& Workbook::Xf(int style) const { return xfs_[style >= 0 && style < (int)xfs_.size() ? style : 0]; }
const FontInfo& Workbook::Font(int style) const { int f = Xf(style).font; return fonts_[f >= 0 && f < (int)fonts_.size() ? f : 0]; }
std::wstring Workbook::FormatCode(int style) const {
    int id = Xf(style).numFmt;
    auto it = numFmts_.find(id);
    if (it != numFmts_.end()) return it->second;
    const wchar_t* b = BuiltinFormat(id);
    return b ? b : L"General";
}
int Workbook::StyleAt(int s, int r, int c) const {
    const Cell* x = At(s, r, c);
    if (x) return x->style;
    auto it = sheets[s].rows.find(r);
    if (it != sheets[s].rows.end() && it->second.style >= 0) return it->second.style;
    for (auto& k : sheets[s].cols) if (c >= k.min && c <= k.max) return k.style;
    return 0;
}
std::wstring Workbook::Shown(int s, int r, int c) const {
    const Cell* x = At(s, r, c);
    if (!x || x->t == V_EMPTY) return L"";
    return FormatValue(ValueOf(s, r, c), FormatCode(x->style), date1904);
}
std::wstring Workbook::EditText(int s, int r, int c) const {
    const Cell* x = At(s, r, c);
    if (!x) return L"";
    if (x->f) return L"=" + ShownFormula(x->f->text);
    Value v = ValueOf(s, r, c);
    std::wstring code = FormatCode(x->style);
    switch (v.t) {
    case V_NUM: {
        if (IsDateFormat(code) && v.n >= 0 && v.n < 2958466) {
            double day = std::floor(v.n), part = v.n - day;
            std::wstring d = FormatValue(Value::Num(day), L"mm-dd-yy", date1904);
            std::wstring f = g_numLocale.shortDate;
            if (std::count(f.begin(), f.end(), L'y') == 2) {  // the whole year, so that nothing changes when it is entered again
                size_t p = f.find(L"yy");
                f.replace(p, 2, L"yyyy");
                d = FormatValue(Value::Num(day), f, date1904);
            }
            std::wstring tm = FormatValue(Value::Num(part), L"h:mm:ss", date1904);
            if (part == 0) return day == 0 ? tm : d;
            return day == 0 ? tm : d + L" " + tm;
        }
        if (code.find(L'%') != std::wstring::npos) return FullNumber(v.n * 100) + L"%";
        return FullNumber(v.n);
    }
    case V_STR: {
        if (code == L"@") return v.s;
        std::wstring f;
        if (v.s.empty()) return L"";
        Value p = ParseEntry(v.s, f, date1904, 2000);
        if (v.s[0] == L'=' || v.s[0] == L'\'' || p.t != V_STR) return L"'" + v.s;
        return v.s;
    }
    default: return FormatValue(v, L"General", date1904);
    }
}
const Area* Workbook::MergeAt(int s, int r, int c) const {
    for (auto& a : sheets[s].merges) if (a.Has(r, c)) return &a;
    return nullptr;
}
const Area* Workbook::ArrayAt(int s, int r, int c) const {
    for (auto& a : sheets[s].arrays) if (a.Has(r, c)) return &a;
    return nullptr;
}
const Validation* Workbook::CheckAt(int s, int r, int c) const {
    for (auto& v : sheets[s].checks) for (auto& a : v.on) if (a.Has(r, c)) return &v;
    return nullptr;
}
// The formula of a rule is written for the first cell of its range.
Value Workbook::RuleValue(const Validation& v, const std::wstring& f, int s, int r, int c) const {
    const Area* first = nullptr;
    for (auto& a : v.on) if (!first || a.r1 < first->r1 || (a.r1 == first->r1 && a.c1 < first->c1)) first = &a;
    auto code = Compile(first ? MoveFormula(f, r - first->r1, c - first->c1) : f, s, *this);
    if (!code->root || !code->cannot.empty()) return Value();
    return Evaluate(*code, EvalContext{this, s, r, c});
}
std::wstring Workbook::RuleText(int s, int r, int c) const {
    const Validation* v = CheckAt(s, r, c);
    if (!v || v->type.empty() || v->type == L"none" || v->type == L"list") return L"";
    auto moved = [&](const std::wstring& f) {  // as it counts for this cell
        const Area* first = nullptr;
        for (auto& a : v->on) if (!first || a.r1 < first->r1 || (a.r1 == first->r1 && a.c1 < first->c1)) first = &a;
        return L"=" + ShownFormula(first ? MoveFormula(f, r - first->r1, c - first->c1) : f);
    };
    if (v->type == L"custom") return moved(v->f1) + L" must be true";
    std::wstring o = v->type == L"whole" ? L"a whole number" : v->type == L"textLength" ? L"a text with a length" : v->type == L"date" ? L"a date" : v->type == L"time" ? L"a time" : L"a number";
    auto word = [&](const std::wstring& f) {
        Value x = RuleValue(*v, f, s, r, c);
        return x.t != V_NUM ? moved(f) : v->type == L"date" ? FormatValue(x, L"mm-dd-yy", date1904) : v->type == L"time" ? FormatValue(x, L"h:mm AM/PM", date1904) : GeneralNumber(x.n);
    };
    const std::wstring& p = v->op;
    std::wstring a = word(v->f1);
    if (p.empty() || p == L"between") return o + L" from " + a + L" to " + word(v->f2);
    if (p == L"notBetween") return o + L" not from " + a + L" to " + word(v->f2);
    if (p == L"equal") return o + L" equal to " + a;
    if (p == L"notEqual") return o + L" other than " + a;
    if (p == L"greaterThan") return o + L" greater than " + a;
    if (p == L"lessThan") return o + L" less than " + a;
    return o + (p == L"greaterThanOrEqual" ? L" of at least " : L" of at most ") + a;
}
std::wstring Workbook::RuleBroken(int s, int r, int c, bool& stop, bool typed) const {
    const Validation* v = CheckAt(s, r, c);
    const Cell* x = At(s, r, c);
    stop = v && v->stop;
    if (!v || !v->shown || v->type.empty() || v->type == L"none") return L"";
    std::wstring own = v->errorTitle + (v->errorTitle.empty() || v->error.empty() ? L"" : L". ") + v->error;
    if (!x || x->t == V_EMPTY) return !typed || v->blank ? L"" : !own.empty() ? own : L"This cell may not be empty.";
    bool ok = true;
    if (v->type == L"list") {
        auto list = Choices(s, r, c);
        ok = list.empty();
        std::wstring t = Shown(s, r, c), e = EditText(s, r, c);
        for (auto& i : list) ok |= SameText(i, t) || SameText(i, e);
        if (!ok) return !own.empty() ? own : L"This is not in the list of allowed values. Alt+Down shows them.";
        return L"";
    }
    if (v->type == L"custom") {
        Value t = RuleValue(*v, v->f1, s, r, c);
        ok = t.t == V_EMPTY || ((t.t == V_NUM || t.t == V_BOOL) && t.n != 0);
    } else {
        double n = v->type == L"textLength" ? (double)(x->t == V_STR ? EditText(s, r, c) : GeneralNumber(x->n)).size() : x->n;
        if (v->type != L"textLength" && x->t != V_NUM) ok = false;
        else if (v->type == L"whole" && n != std::floor(n)) ok = false;
        else {
            Value a = RuleValue(*v, v->f1, s, r, c), b = v->f2.empty() ? Value() : RuleValue(*v, v->f2, s, r, c);
            const std::wstring& p = v->op;
            bool two = p.empty() || p == L"between" || p == L"notBetween";
            if (a.t != V_NUM || (two && b.t != V_NUM)) return L"";  // a rule that cannot be calculated here
            if (two) ok = (n >= a.n && n <= b.n) == (p != L"notBetween");
            else ok = p == L"equal" ? n == a.n : p == L"notEqual" ? n != a.n : p == L"greaterThan" ? n > a.n : p == L"lessThan" ? n < a.n : p == L"greaterThanOrEqual" ? n >= a.n : n <= a.n;
        }
    }
    if (ok) return L"";
    return !own.empty() ? own : L"This cell takes only: " + RuleText(s, r, c) + L".";
}

std::vector<std::wstring> Workbook::Choices(int s, int r, int c) const {
    std::vector<std::wstring> o;
    const Validation* v = CheckAt(s, r, c);
    if (!v || v->type != L"list") return o;
    const std::wstring& f = v->f1;
    if (f.size() >= 2 && f[0] == L'"') {
        std::wstring in = f.substr(1, f.size() - 2), cur;
        for (wchar_t ch : in + L",") {
            if (ch != L',') { cur += ch; continue; }
            while (!cur.empty() && cur[0] == L' ') cur.erase(0, 1);
            while (!cur.empty() && cur.back() == L' ') cur.pop_back();
            if (!cur.empty()) o.push_back(cur);
            cur.clear();
        }
        return o;
    }
    // the formula is written for the first cell of the range
    const Area* first = nullptr;
    for (auto& a : v->on) if (!first || a.r1 < first->r1 || (a.r1 == first->r1 && a.c1 < first->c1)) first = &a;
    std::wstring text = first ? MoveFormula(f, r - first->r1, c - first->c1) : f;
    auto code = Compile(text, s, *this);
    Ref a;
    if (!code->root || !code->cannot.empty() || !EvaluateCells(*code, {this, s, r, c}, a)) return o;
    int rows, cols;
    Used(a.sheet, rows, cols);
    for (int i = a.r1; i <= std::min(a.r2, rows - 1); ++i)
        for (int k = a.c1; k <= std::min(a.c2, cols - 1); ++k) { std::wstring t = Shown(a.sheet, i, k); if (!t.empty()) o.push_back(t); }
    return o;
}
std::wstring Workbook::LinkAt(int s, int r, int c) const {
    for (auto& l : sheets[s].links) if (l.a.Has(r, c)) return l.target;
    return L"";
}
std::wstring Workbook::CommentAt(int s, int r, int c) const {
    auto it = sheets[s].comments.find({r, c});
    return it == sheets[s].comments.end() ? L"" : it->second;
}
bool Workbook::RowHidden(int s, int r) const {
    auto it = sheets[s].rows.find(r);
    return it != sheets[s].rows.end() && it->second.hidden;
}
bool Workbook::ColHidden(int s, int c) const {
    for (auto& k : sheets[s].cols) if (c >= k.min && c <= k.max) return k.hidden;
    return false;
}
double Workbook::ColWidth(int s, int c) const {
    for (auto& k : sheets[s].cols) if (c >= k.min && c <= k.max) return k.width >= 0 ? k.width : sheets[s].defWidth;
    return sheets[s].defWidth;
}
std::wstring Workbook::NotShown() const {
    int ch = 0, pic = 0, piv = 0;
    for (auto& s : sheets) { ch += s.grid ? 0 : 1; pic += s.pictures; piv += s.pivots; }
    std::vector<std::wstring> p;
    auto add = [&](int n, const wchar_t* w) { if (n) p.push_back(std::to_wstring(n) + L" " + w + (n == 1 ? L"" : L"s")); };
    add(ch, L"chart sheet");
    add(pic, L"picture");
    add(piv, L"pivot table");
    std::wstring o;
    for (size_t i = 0; i < p.size(); ++i) o += (i ? (i + 1 == p.size() ? L" and " : L", ") : L"") + p[i];
    return o;
}

// ---------------------------------------------------------------- changing cells, undo
Row& Workbook::MakeRow(int s, int r) {
    return sheets[s].rows[r];
}
void Workbook::Remember(int s, int r, int c) {
    if (!open_ || step_.all) return;
    if (!seen_.insert(Key(s, r, c)).second) return;
    const Cell* x = At(s, r, c);
    step_.cells.push_back({s, r, c, x != nullptr, x ? *x : Cell()});
}
void Workbook::SetCell(int s, int r, int c, Cell cell) {
    const Cell* old = At(s, r, c);
    if (old && old->f && old->f->kind == F_SHARED && old->f != cell.f) { BreakShared(s, old->f->si); }
    Remember(s, r, c);
    old = At(s, r, c);
    bool arrays = (old && old->f && (old->f->kind == F_ARRAY || old->f->kind == F_TABLE));
    if ((old && old->f) || cell.f) graphOld_ = true;
    Sheet& sh = sheets[s];
    if (cell.t != V_EMPTY || cell.f) { sh.usedR = std::max(sh.usedR, r + 1); sh.usedC = std::max(sh.usedC, c + 1); }
    auto& v = MakeRow(s, r).cells;
    auto p = std::lower_bound(v.begin(), v.end(), c, ByCol);
    if (p != v.end() && p->first == c) p->second = std::move(cell); else v.insert(p, {c, std::move(cell)});
    sh.dirty = true;
    modified = true;
    touched_.insert(Key(s, r, c));
    if (arrays) RefreshArrays(s);
}
void Workbook::MarkChanged(int s, int r, int c) { touched_.insert(Key(s, r, c)); }

void Workbook::RefreshArrays(int s) {
    sheets[s].arrays.clear();
    for (auto& r : sheets[s].rows) for (auto& c : r.second.cells)
        if (c.second.f && (c.second.f->kind == F_ARRAY || c.second.f->kind == F_TABLE)) sheets[s].arrays.push_back(c.second.f->area);
}

// The formulas of one shared group are written out one by one, because one of them changes.
void Workbook::BreakShared(int s, int si) {
    for (auto& r : sheets[s].rows) for (auto& c : r.second.cells) {
        Cell& x = c.second;
        if (!x.f || x.f->kind != F_SHARED || (si >= 0 && x.f->si != si)) continue;
        Remember(s, r.first, c.first);
        auto f = std::make_shared<CellFormula>();
        f->text = x.f->text;
        f->attrs = x.f->attrs;
        x.f = f;
        x.changed = true;
        graphOld_ = true;
    }
    sheets[s].dirty = true;
}
void Workbook::BreakAllShared(int s) { BreakShared(s, -1); }

void Workbook::Begin(const std::wstring& what, bool everything) {
    step_ = Step();
    step_.what = what;
    step_.modified = modified;
    seen_.clear();
    touched_.clear();
    open_ = true;
    if (everything) {
        step_.all = std::make_shared<State>();
        step_.all->sheets = sheets;
        step_.all->names = names_;
        step_.all->parts = parts_;
        step_.all->removed = removed_;
        step_.all->wbChanged = wbChanged_;
        step_.all->sheetsChanged = sheetsChanged_;
    }
}
void Workbook::End() {
    if (!open_) return;
    Recalculate();
    open_ = false;
    step_.sheet = stepSheet_;
    step_.area = stepArea_;
    if (step_.all || !step_.cells.empty()) {
        undo_.push_back(std::move(step_));
        redo_.clear();
        // memory: up to 100 steps, but few whole workbooks when they are large
        size_t whole = 0, cells = 0;
        for (auto& s : sheets) for (auto& r : s.rows) cells += r.second.cells.size();
        size_t most = cells > 300000 ? 2 : cells > 50000 ? 5 : 20;
        for (size_t i = undo_.size(); i-- > 0;) if (undo_[i].all && ++whole > most) { undo_.erase(undo_.begin(), undo_.begin() + i + 1); break; }
        if (undo_.size() > 100) undo_.erase(undo_.begin());
    }
    step_ = Step();
    seen_.clear();
}
void Workbook::Swap(Step& st) {
    bool m = modified;
    if (st.all) {
        std::swap(st.all->sheets, sheets);
        std::swap(st.all->names, names_);
        std::swap(st.all->parts, parts_);
        std::swap(st.all->removed, removed_);
        std::swap(st.all->wbChanged, wbChanged_);
        std::swap(st.all->sheetsChanged, sheetsChanged_);
        code_.clear();
    }
    for (auto& p : st.parts) {
        auto it = parts_.find(p.first);
        std::pair<bool, std::string> cur{it != parts_.end(), it != parts_.end() ? it->second : std::string()};
        if (p.second.first) parts_[p.first] = p.second.second; else parts_.erase(p.first);
        p.second = cur;
    }
    std::set<int> hit;
    for (auto& c : st.cells) {
        const Cell* x = At(c.s, c.r, c.c);
        bool had = x != nullptr;
        Cell now = x ? *x : Cell();
        auto& v = MakeRow(c.s, c.r).cells;
        auto p = std::lower_bound(v.begin(), v.end(), c.c, ByCol);
        bool there = p != v.end() && p->first == c.c;
        if (c.had) { if (there) p->second = c.cell; else v.insert(p, {c.c, c.cell}); }
        else if (there) v.erase(p);
        c.had = had;
        c.cell = now;
        sheets[c.s].dirty = true;
        sheets[c.s].usedR = std::max(sheets[c.s].usedR, c.r + 1);
        sheets[c.s].usedC = std::max(sheets[c.s].usedC, c.c + 1);
        hit.insert(c.s);
    }
    for (int s : hit) RefreshArrays(s);
    graphOld_ = true;
    touched_.clear();
    modified = st.modified;
    st.modified = m;
}
void Workbook::Cancel() {
    if (!open_) return;
    open_ = false;
    Swap(step_);
    step_ = Step();
    seen_.clear();
}
bool Workbook::Undo(std::wstring& what, int& s, Area& where) {
    if (undo_.empty()) return false;
    Step st = std::move(undo_.back());
    undo_.pop_back();
    Swap(st);
    what = st.what;
    s = st.sheet;
    where = st.area;
    redo_.push_back(std::move(st));
    return true;
}
bool Workbook::Redo(std::wstring& what, int& s, Area& where) {
    if (redo_.empty()) return false;
    Step st = std::move(redo_.back());
    redo_.pop_back();
    Swap(st);
    what = st.what;
    s = st.after >= 0 ? st.after : st.sheet;
    where = st.area;
    undo_.push_back(std::move(st));
    return true;
}

// ---------------------------------------------------------------- formulas: what depends on what
std::shared_ptr<Compiled> Workbook::CodeOf(const std::shared_ptr<const CellFormula>& f, int s) const {
    auto it = code_.find(f.get());
    if (it != code_.end()) return it->second.second;
    std::shared_ptr<Compiled> c;
    if (f->kind == F_TABLE) { c = std::make_shared<Compiled>(); c->cannot = L"what-if data tables"; }
    else c = Compile(f->text, s, *this);
    if (!c->root && c->cannot.empty()) c->cannot = L"this formula";
    if (f->kind == F_ARRAY && !f->area.One()) c->cannot = L"array formulas of several cells";
    code_[f.get()] = {f, c};
    return c;
}
std::shared_ptr<Compiled> Workbook::CompiledAt(int s, int r, int c) const {
    const Cell* x = At(s, r, c);
    return x && x->f ? CodeOf(x->f, s) : nullptr;
}
std::wstring Workbook::CannotAt(int s, int r, int c) const {
    auto k = CompiledAt(s, r, c);
    return k ? k->cannot : L"";
}
int Workbook::StaleCount() const {
    int n = 0;
    for (auto& s : sheets) for (auto& r : s.rows) for (auto& c : r.second.cells) n += c.second.stale;
    return n;
}

static const int kTileR = 128, kTileC = 8;
void Workbook::BuildGraph() {
    nodes_.clear();
    nodeAt_.clear();
    watch_.clear();
    tiles_.clear();
    big_.clear();
    struct H { size_t operator()(const std::tuple<int, int, int, int, int>& k) const {
        size_t h = 1469598103934665603ull;
        for (int v : {std::get<0>(k), std::get<1>(k), std::get<2>(k), std::get<3>(k), std::get<4>(k)}) { h ^= (size_t)v; h *= 1099511628211ull; }
        return h; } };
    std::unordered_map<std::tuple<int, int, int, int, int>, int, H> seen;
    for (int s = 0; s < (int)sheets.size(); ++s)
        for (auto& r : sheets[s].rows)
            for (auto& c : r.second.cells) {
                if (!c.second.f) continue;
                FNode n;
                n.s = s;
                n.r = r.first;
                n.c = c.first;
                n.f = c.second.f;
                n.code = CodeOf(c.second.f, s);
                n.cellStale = c.second.stale;
                int id = (int)nodes_.size();
                nodeAt_[Key(s, n.r, n.c)] = id;
                for (auto& a : n.code->refs) {
                    auto k = std::make_tuple(a.sheet, a.r1, a.c1, a.r2, a.c2);
                    auto it = seen.find(k);
                    if (it == seen.end()) {
                        it = seen.emplace(k, (int)watch_.size()).first;
                        watch_.push_back({a, {}});
                        long long tr = a.r2 / kTileR - a.r1 / kTileR + 1, tc = a.c2 / kTileC - a.c1 / kTileC + 1;
                        if (tr * tc > 2000) big_.push_back(it->second);
                        else for (int i = a.r1 / kTileR; i <= a.r2 / kTileR; ++i) for (int j = a.c1 / kTileC; j <= a.c2 / kTileC; ++j)
                            tiles_[Key(a.sheet, i, j)].push_back(it->second);
                    }
                    auto& who = watch_[it->second].who;
                    if (who.empty() || who.back() != id) who.push_back(id);
                }
                nodes_.push_back(std::move(n));
            }
    graphOld_ = false;
}

void Workbook::Recalculate(bool all) {
    if (graphOld_) BuildGraph();
    if (nodes_.empty()) { touched_.clear(); return; }
    if (fixedNow) now = fixedNow;
    else {
        SYSTEMTIME st;
        GetLocalTime(&st);
        now = DateToSerial(st.wYear, st.wMonth, st.wDay, date1904) + (st.wHour * 3600.0 + st.wMinute * 60 + st.wSecond) / 86400;
    }
    // Formulas with OFFSET or INDIRECT may read cells that are calculated after them. They are
    // calculated again until nothing changes.
    ULONGLONG since = GetTickCount64();
    for (int round = 0; round < 60 && (round < 2 || GetTickCount64() - since < 5000); ++round) {
        std::vector<int> marked;
        auto mark = [&](int id) { if (!nodes_[id].mark) { nodes_[id].mark = true; nodes_[id].in = 0; nodes_[id].stale = false; marked.push_back(id); } };
        auto dependents = [&](int s, int r, int c, const std::function<void(int)>& f) {
            auto look = [&](int w) {
                const Ref& a = watch_[w].a;
                if (a.sheet == s && r >= a.r1 && r <= a.r2 && c >= a.c1 && c <= a.c2) for (int id : watch_[w].who) f(id);
            };
            auto it = tiles_.find(Key(s, r / kTileR, c / kTileC));
            if (it != tiles_.end()) for (int w : it->second) look(w);
            for (int w : big_) look(w);
        };
        if (all && !round) for (int i = 0; i < (int)nodes_.size(); ++i) mark(i);
        if (!round) for (int i = 0; i < (int)nodes_.size(); ++i) if (nodes_[i].code->isVolatile) mark(i);
        for (long long k : touched_) {
            auto it = nodeAt_.find(k);
            if (it != nodeAt_.end()) mark(it->second);
            dependents((int)(k >> 36), (int)((k >> 14) & 0x3FFFFF), (int)(k & 0x3FFF), mark);
        }
        touched_.clear();
        // everything that depends on them; count for each how many it waits for
        for (size_t i = 0; i < marked.size(); ++i) dependents(nodes_[marked[i]].s, nodes_[marked[i]].r, nodes_[marked[i]].c, [&](int id) { mark(id); });
        for (int m : marked) dependents(nodes_[m].s, nodes_[m].r, nodes_[m].c, [&](int id) { ++nodes_[id].in; });
        // a cell that is out of date already, though nothing it reads has changed now
        for (size_t i = 0; i < nodes_.size(); ++i)
            if (nodes_[i].cellStale && !nodes_[i].mark) dependents(nodes_[i].s, nodes_[i].r, nodes_[i].c, [&](int id) { nodes_[id].stale = true; });
        std::vector<int> ready;
        for (int m : marked) if (!nodes_[m].in) ready.push_back(m);
        auto cache = NewLookupCache();
        size_t done = 0;
        auto put = [&](FNode& n, const Value& v, bool stale) {
            Cell* x = Find(n.s, n.r, n.c);
            if (!x) return;
            n.cellStale = stale;
            int str = v.t == V_STR ? Text(v.s) : -1;
            if (x->t == v.t && x->n == v.n && x->str == str && x->stale == stale) return;
            Remember(n.s, n.r, n.c);
            x = Find(n.s, n.r, n.c);
            if (x->t != v.t || x->n != v.n || x->str != str) { x->changed = true; sheets[n.s].dirty = true; }
            x->t = v.t;
            x->n = v.n;
            x->str = str;
            x->sst = -1;
            x->rich = false;
            x->stale = stale;
        };
        auto work = [&]() {
            for (; done < ready.size(); ++done) {
                FNode& n = nodes_[ready[done]];
                bool stale = n.stale;
                if (n.code->cannot.empty() && n.code->root) {
                    EvalContext cx{this, n.s, n.r, n.c, n.f->kind == F_ARRAY, cache.get()};
                    put(n, Evaluate(*n.code, cx), stale);
                } else {
                    stale = true;
                    Cell* x = Find(n.s, n.r, n.c);
                    if (x && !x->stale) { Remember(n.s, n.r, n.c); Find(n.s, n.r, n.c)->stale = true; }
                    n.cellStale = true;
                }
                dependents(n.s, n.r, n.c, [&](int id) {
                    if (stale) nodes_[id].stale = true;
                    if (--nodes_[id].in == 0) ready.push_back(id);
                });
            }
        };
        work();
        if (done < marked.size()) {
            // What is left waits for itself, or for cells that do. The cells of the circle are 0, as in
            // Excel; the ones that only read them are calculated.
            std::unordered_map<int, int> readers;
            std::unordered_map<int, std::vector<int>> reads;
            std::vector<int> left, ends;
            for (int m : marked) if (nodes_[m].in > 0) left.push_back(m);
            for (int m : left) dependents(nodes_[m].s, nodes_[m].r, nodes_[m].c, [&](int id) { ++readers[m]; reads[id].push_back(m); });
            for (int m : left) if (!readers[m]) ends.push_back(m);
            std::set<int> outside;
            for (size_t i = 0; i < ends.size(); ++i) {
                outside.insert(ends[i]);
                for (int m : reads[ends[i]]) if (--readers[m] == 0) ends.push_back(m);
            }
            for (int m : left) {
                if (outside.count(m)) continue;
                put(nodes_[m], Value::Num(0), true);
                nodes_[m].in = 0;
            }
            for (int m : left) if (!outside.count(m))
                dependents(nodes_[m].s, nodes_[m].r, nodes_[m].c, [&](int id) {
                    if (!outside.count(id)) return;
                    nodes_[id].stale = true;
                    if (--nodes_[id].in == 0) ready.push_back(id);
                });
            work();
        }
        for (int m : marked) nodes_[m].mark = false;
        for (auto& n : nodes_) {
            if (!n.code->dynamic || n.code->random || !n.code->root || !n.code->cannot.empty()) continue;
            Value v = Evaluate(*n.code, EvalContext{this, n.s, n.r, n.c, n.f->kind == F_ARRAY, cache.get()});
            const Cell* x = At(n.s, n.r, n.c);
            Value o = ValueOf(n.s, n.r, n.c);
            if (x && (o.t != v.t || o.n != v.n || o.s != v.s)) touched_.insert(Key(n.s, n.r, n.c));
        }
        if (touched_.empty()) break;
    }
    touched_.clear();
}

// ---------------------------------------------------------------- what may be changed
std::wstring Workbook::MayChange(int s, const Area& a) const {
    const Sheet& sh = sheets[s];
    if (sh.isProtected) {
        bool locked = ((double)a.r2 - a.r1 + 1) * ((double)a.c2 - a.c1 + 1) > 20000;
        for (int r = a.r1; r <= a.r2 && !locked; ++r) for (int c = a.c1; c <= a.c2 && !locked; ++c) locked = Xf(StyleAt(s, r, c)).locked;
        if (locked) return L"This cell is locked. The sheet is protected; it can be unprotected in Excel (Review, Unprotect Sheet).";
    }
    for (auto& x : sh.arrays) if (x.Meets(a) && !x.Inside(a)) return L"This cell belongs to an array formula, " + RangeName(x.r1, x.c1, x.r2, x.c2) + L". A part of it cannot be changed.";
    for (auto& x : sh.pivotAreas) if (x.Meets(a)) return L"This cell belongs to a pivot table. It can only be changed in Excel.";
    return L"";
}

// The heading cells of a table must say the same as the table's own list of columns, or Excel
// calls the file damaged. text nullptr only asks.
std::wstring Workbook::TableHeading(int s, int r, int c, const std::wstring* text) {
    for (auto& t : sheets[s].tables) {
        if (!t.a.Has(r, c)) continue;
        if (t.totals && r == t.a.r2) return L"This is the total row of the table " + t.name + L". It can only be changed in Excel.";
        if (!t.header || r != t.a.r1) return L"";
        if (!text) return L"This is a heading of the table " + t.name + L". A table needs all its headings.";
        std::wstring old = Shown(s, r, c);
        if (old == *text) return L"";
        if (text->empty()) return L"This is a heading of the table " + t.name + L". A table needs all its headings.";
        for (int k = t.a.c1; k <= t.a.c2; ++k) if (k != c && SameText(Shown(s, r, k), *text)) return L"The table " + t.name + L" already has a heading " + *text + L".";
        for (auto& sh : sheets) for (auto& w : sh.rows) for (auto& x : w.second.cells)
            if (x.second.f && x.second.f->text.find(L'[') != std::wstring::npos)
                return L"Formulas use the headings of the table " + t.name + L" by name, so this heading can only be changed in Excel.";
        std::string x;
        if (!ReadPart(t.part, x)) return L"The table could not be read.";
        Patch p(x);
        XmlReader q(x);
        XTok k;
        int i = 0;
        while (q.Next(k)) {
            if (k.type != XTok::START || Local(k.name) != "tableColumn") continue;
            if (i++ != c - t.a.c1) continue;
            std::string v = XmlEscapeW(*text, true);
            for (size_t z; (z = v.find('\n')) != std::string::npos;) v.replace(z, 1, "_x000a_");
            p.Put(k.begin, k.end, WithAttr(k, "name", &v));
        }
        if (open_ && !step_.all && !step_.parts.count(t.part)) {
            auto it = parts_.find(t.part);
            step_.parts[t.part] = {it != parts_.end(), it != parts_.end() ? it->second : std::string()};
        }
        SetPart(t.part, p.Done());
    }
    return L"";
}

std::wstring Workbook::Enter(int s, int r, int c, const std::wstring& typedIn, std::wstring& note) {
    note.clear();
    std::wstring typed;
    for (size_t i = 0; i < typedIn.size(); ++i) if (typedIn[i] != L'\r') typed += typedIn[i];
    Area a{r, c, r, c};
    std::wstring no = MayChange(s, a);
    if (!no.empty()) return no;
    if (typed.size() > 32767) return L"A cell holds up to 32767 characters.";
    const Cell* old = At(s, r, c);
    Cell x;
    x.style = StyleAt(s, r, c);
    x.changed = true;
    if (old && old->rich) note = L"The different formats inside this cell are gone; the whole text has one format now.";
    std::wstring code = FormatCode(x.style);
    if (typed.size() > 1 && typed[0] == L'=' && code != L"@") {
        if (std::wstring h = TableHeading(s, r, c, nullptr); !h.empty()) return h;
        std::wstring body = typed.substr(1);
        if (GivesSeveralCells(body)) return L"Formulas that fill several cells (FILTER, SORT, UNIQUE and the like) can only be entered in Excel.";
        auto k = Compile(body, s, *this);
        if (!k->problem.empty()) return k->problem;
        if (k->unknownName && !macros) return L"There is no " + (k->cannot.compare(0, 2, L"a ") == 0 ? k->cannot.substr(2) : k->cannot.compare(0, 4, L"the ") == 0 ? k->cannot.substr(4) : k->cannot) + L".";
        auto f = std::make_shared<CellFormula>();
        f->text = FileFormula(body);
        x.f = f;
        if (code == L"General") {
            std::wstring w = ResultFormat(*k, [&](int ss, int rr, int cc) { return FormatCode(StyleAt(ss, rr, cc)); });
            if (!w.empty()) x.style = XfWithFormat(x.style, w);
        }
        if (!k->cannot.empty()) note = L"Accessible Office cannot calculate " + k->cannot + L". Excel will do it when it opens the file.";
        SetCell(s, r, c, x);
        return L"";
    }
    std::wstring fmt;
    Value v;
    if (code == L"@") v = typed.empty() ? Value() : Value::Str(typed);
    else {
        SYSTEMTIME st;
        GetLocalTime(&st);
        v = ParseEntry(typed, fmt, date1904, fixedNow ? 2026 : st.wYear);
    }
    if (v.t == V_NUM && code.find(L'%') != std::wstring::npos && typed.find(L'%') == std::wstring::npos && fmt.empty()) v.n /= 100;
    std::wstring shown = v.t == V_STR ? v.s : v.t == V_EMPTY ? L"" : typed;
    if (std::wstring h = TableHeading(s, r, c, &shown); !h.empty()) return h;
    for (auto& t : sheets[s].tables) if (t.header && t.a.r1 == r && c >= t.a.c1 && c <= t.a.c2 && v.t != V_EMPTY) { v = Value::Str(shown); fmt.clear(); }
    if (!fmt.empty() && code == L"General") x.style = XfWithFormat(x.style, fmt);
    if (v.t == V_STR && v.s.find(L'\n') != std::wstring::npos && !Xf(x.style).wrap) x.style = StyleWith(x.style, ST_WRAP, 1, L"");
    x.t = v.t;
    x.n = v.n;
    if (v.t == V_STR) x.str = Text(v.s);
    SetCell(s, r, c, x);
    return L"";
}

std::wstring Workbook::Clear(int s, const Area& a) {
    std::wstring no = MayChange(s, a);
    if (!no.empty()) return no;
    for (auto& t : sheets[s].tables) {
        if (!t.a.Meets(a)) continue;
        if (t.header && a.r1 <= t.a.r1 && a.r2 >= t.a.r1) return L"The headings of the table " + t.name + L" cannot be cleared. Select only its other rows.";
        if (t.totals && a.r1 <= t.a.r2 && a.r2 >= t.a.r2) return L"The total row of the table " + t.name + L" can only be changed in Excel.";
    }
    std::vector<std::pair<int, int>> hit;
    auto& rows = sheets[s].rows;
    for (auto it = rows.lower_bound(a.r1); it != rows.end() && it->first <= a.r2; ++it)
        for (auto& c : it->second.cells) if (c.first >= a.c1 && c.first <= a.c2 && (c.second.t != V_EMPTY || c.second.f)) hit.push_back({it->first, c.first});
    for (auto& h : hit) {
        Cell x;
        x.style = At(s, h.first, h.second)->style;
        x.changed = true;
        SetCell(s, h.first, h.second, x);
    }
    return L"";
}

std::wstring Workbook::Put(int s, int r, int c, const Cell& from, int fromR, int fromC, bool moveRefs) {
    if (r >= kMaxRow || c >= kMaxCol) return L"The copied cells do not fit on the sheet.";
    std::wstring no = MayChange(s, {r, c, r, c});
    if (!no.empty()) return no;
    Cell x = from;
    x.changed = true;
    x.retag = false;
    x.rawB = x.rawE = 0;
    x.stale = false;
    if (x.f) {
        if (std::wstring h = TableHeading(s, r, c, nullptr); !h.empty()) return h;
        auto f = std::make_shared<CellFormula>();
        f->text = moveRefs ? MoveFormula(x.f->text, r - fromR, c - fromC) : x.f->text;
        x.f = f;
    } else {
        std::wstring shown = x.t == V_EMPTY ? L"" : x.t == V_STR ? pool_[x.str] : FormatValue(Value::Num(x.n), FormatCode(x.style), date1904);
        if (std::wstring h = TableHeading(s, r, c, &shown); !h.empty()) return h;
    }
    SetCell(s, r, c, x);
    return L"";
}

std::wstring Workbook::MoveCells(int s, const Area& a, int r, int c) {
    int dr = r - a.r1, dc = c - a.c1;
    if (!dr && !dc) return L"";
    Area to{r, c, a.r2 + dr, a.c2 + dc};
    if (to.r2 >= kMaxRow || to.c2 >= kMaxCol) return L"The cells do not fit there.";
    for (const Area& x : {a, to}) {
        std::wstring no = MayChange(s, x);
        if (!no.empty()) return no;
        for (auto& m : sheets[s].merges) if (m.Meets(x)) return L"There are merged cells here, " + RangeName(m.r1, m.c1, m.r2, m.c2) + L". Copy the cells instead of cutting them.";
        for (auto& m : sheets[s].arrays) if (m.Meets(x)) return L"There is an array formula here. It can only be moved in Excel.";
        for (auto& t : sheets[s].tables) if (t.a.Meets(x) && ((t.header && x.r1 <= t.a.r1 && x.r2 >= t.a.r1) || (t.totals && x.r1 <= t.a.r2 && x.r2 >= t.a.r2)))
            return L"The headings and totals of the table " + t.name + L" cannot be moved.";
    }
    for (auto& k : sheets[s].comments) if (a.Has(k.first.first, k.first.second)) return L"The cell " + Addr(k.first.first, k.first.second) + L" has a comment, which cannot be moved here. Copy the cells instead of cutting them.";
    std::vector<Validation> rules;  // what the cells take goes with them
    if (HasRules(s, a) || HasRules(s, to)) {
        rules = RulesOf(s, a);
        CutRules(sheets[s], {a, to});
        LoadTail(sheets[s]);
    }
    auto follow = [&](const std::wstring& t, int fs) { return FollowMove(t, fs == s, sheets[s].name, a.r1, a.c1, a.r2, a.c2, dr, dc); };
    RewriteFormulas(follow);
    for (auto& v : rules) {
        for (auto& x : v.on) { x.r1 += dr; x.r2 += dr; x.c1 += dc; x.c2 += dc; }
        for (std::wstring* f : {&v.f1, &v.f2}) if (!f->empty() && (*f)[0] != L'"') *f = follow(*f, s);
        AddRule(sheets[s], v);
    }
    if (!rules.empty()) LoadTail(sheets[s]);
    std::vector<std::pair<std::pair<int, int>, Cell>> moved;
    auto& rows = sheets[s].rows;
    for (auto it = rows.lower_bound(a.r1); it != rows.end() && it->first <= a.r2; ++it)
        for (auto& k : it->second.cells) if (k.first >= a.c1 && k.first <= a.c2) moved.push_back({{it->first, k.first}, k.second});
    for (auto& m : moved) { Cell x; x.changed = true; SetCell(s, m.first.first, m.first.second, x); }
    std::vector<std::pair<int, int>> old;
    for (auto it = rows.lower_bound(to.r1); it != rows.end() && it->first <= to.r2; ++it)
        for (auto& k : it->second.cells) if (k.first >= to.c1 && k.first <= to.c2) old.push_back({it->first, k.first});
    for (auto& o : old) { Cell x; x.changed = true; SetCell(s, o.first, o.second, x); }
    for (auto& m : moved) { std::wstring no = Put(s, m.first.first + dr, m.first.second + dc, m.second, 0, 0, false); if (!no.empty()) return no; }
    return L"";
}

// ---------------------------------------------------------------- formats
int Workbook::AddXf(XfInfo x) {
    for (size_t i = 0; i < xfs_.size(); ++i) if (xfs_[i].raw == x.raw) return (int)i;
    xfs_.push_back(std::move(x));
    stylesChanged_ = true;
    return (int)xfs_.size() - 1;
}

int Workbook::StyleWith(int style, StyleWhat what, int value, const std::wstring& code) {
    XfInfo x = Xf(style);
    if (x.raw.empty()) x.raw = "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>";
    XmlReader r(x.raw);
    XTok t;
    r.Next(t);
    std::string pre = Prefix(t.name);
    std::vector<std::pair<std::string, std::string>> at;
    for (auto& a : t.attrs) at.push_back({std::string(a.name), Quoted(a.value)});
    auto set = [&](const char* n, const std::string& v) { for (auto& a : at) if (a.first == n) { a.second = v; return; } at.push_back({n, v}); };
    std::vector<std::pair<std::string, std::string>> align;
    std::string rest;
    if (!t.selfClose) {
        while (r.Next(t)) {
            if (t.type != XTok::START) continue;
            if (Local(t.name) == "alignment") { for (auto& a : t.attrs) align.push_back({std::string(a.name), Quoted(a.value)}); r.SkipElement(t); continue; }
            size_t b = t.begin, e = r.SkipElement(t);
            rest += x.raw.substr(b, e - b);
        }
    }
    auto setAlign = [&](const char* n, const char* v) {
        for (size_t i = 0; i < align.size(); ++i) if (align[i].first == n) { if (v) align[i].second = v; else align.erase(align.begin() + i); return; }
        if (v) align.push_back({n, v});
    };
    if (what == ST_FORMAT) {
        int id = BuiltinFormatId(code);
        if (id < 0) for (auto& f : numFmts_) if (f.second == code) id = f.first;
        if (id < 0) {
            id = 164;
            for (auto& f : numFmts_) id = std::max(id, f.first + 1);
            numFmts_[id] = code;
            newFmts_.insert(id);
        }
        x.numFmt = id;
        set("numFmtId", std::to_string(id));
        set("applyNumberFormat", "1");
    } else if (what == ST_BOLD || what == ST_ITALIC || what == ST_UNDERLINE || what == ST_SIZE || what == ST_COLOR) {
        int id = FontWith(Font(style), what, value);
        x.font = id;
        set("fontId", std::to_string(id));
        set("applyFont", "1");
    } else if (what == ST_FILL) {
        set("fillId", std::to_string(FillWith(value)));
        set("applyFill", "1");
    } else if (what == ST_BORDER) {
        int now = 0;
        for (auto& a : at) if (a.first == "borderId") now = atoi(a.second.c_str());
        set("borderId", std::to_string(BorderWith(now, value)));
        set("applyBorder", "1");
    } else if (what == ST_ALIGN) {
        x.align = value;
        setAlign("horizontal", value == 1 ? "left" : value == 2 ? "center" : value == 3 ? "right" : nullptr);
        if (value != 1 && value != 3) setAlign("indent", nullptr);
        set("applyAlignment", "1");
    } else if (what == ST_WRAP) {
        x.wrap = value != 0;
        setAlign("wrapText", value ? "1" : nullptr);
        set("applyAlignment", "1");
    }
    std::string raw = "<" + pre + "xf";
    for (auto& a : at) raw += " " + a.first + "=\"" + a.second + "\"";
    std::string in;
    if (!align.empty()) { in = "<" + pre + "alignment"; for (auto& a : align) in += " " + a.first + "=\"" + a.second + "\""; in += "/>"; }
    in += rest;
    raw += in.empty() ? "/>" : ">" + in + "</" + pre + "xf>";
    x.raw = raw;
    return AddXf(x);
}

void Workbook::EditCols(int s, int c1, int c2, const std::function<void(ColInfo&)>& f) {
    std::vector<ColInfo> out;
    int at = c1;
    auto fresh = [&](int a, int b) { ColInfo n{a, b, -1, 0, false, false, ""}; f(n); out.push_back(n); };
    auto cols = sheets[s].cols;
    std::sort(cols.begin(), cols.end(), [](const ColInfo& a, const ColInfo& b) { return a.min < b.min; });
    for (auto& k : cols) {
        if (k.max < c1) { out.push_back(k); continue; }
        if (k.min > c2) { if (at <= c2) { fresh(at, c2); at = c2 + 1; } out.push_back(k); continue; }
        if (k.min > at) fresh(at, k.min - 1);
        if (k.min < c1) { ColInfo l = k; l.max = c1 - 1; out.push_back(l); }
        ColInfo m = k;
        m.min = std::max(k.min, c1);
        m.max = std::min(k.max, c2);
        f(m);
        out.push_back(m);
        if (k.max > c2) { ColInfo q = k; q.min = c2 + 1; out.push_back(q); }
        at = m.max + 1;
    }
    if (at <= c2) fresh(at, c2);
    sheets[s].cols = out;
    sheets[s].colsChanged = sheets[s].dirty = modified = true;
}

std::wstring Workbook::SetStyle(int s, const Area& a, StyleWhat what, int value, const std::wstring& code) {
    std::wstring no = sheets[s].isProtected ? MayChange(s, a) : L"";
    if (!no.empty()) return no;
    std::map<int, int> done;
    auto styled = [&](int old) { auto it = done.find(old); if (it == done.end()) it = done.emplace(old, StyleWith(old, what, value, code)).first; return it->second; };
    bool cols = a.r1 == 0 && a.r2 == kMaxRow - 1, rows = a.c1 == 0 && a.c2 == kMaxCol - 1;
    if (!cols && !rows && ((double)a.r2 - a.r1 + 1) * ((double)a.c2 - a.c1 + 1) > 300000) return L"That is too many cells at once. Select whole columns with Ctrl+Space.";
    auto restyle = [&](int r, int c) {
        const Cell* x = At(s, r, c);
        Cell n = x ? *x : Cell();
        int old = StyleAt(s, r, c);
        n.style = styled(old);
        n.retag = true;
        if (!x) n.changed = true;
        std::set<long long> keep = touched_;
        bool g = graphOld_;
        SetCell(s, r, c, n);  // the value stays: nothing to calculate
        touched_ = keep;
        graphOld_ = g;
    };
    if (cols || rows) {
        std::vector<std::pair<int, int>> hit;
        for (auto& r : sheets[s].rows) if (r.first >= a.r1 && r.first <= a.r2) {
            for (auto& c : r.second.cells) if (c.first >= a.c1 && c.first <= a.c2) hit.push_back({r.first, c.first});
        }
        if (cols) {
            // a row with its own format needs cells of its own
            for (auto& r : sheets[s].rows) if (r.second.style >= 0) for (int c = a.c1; c <= std::min(a.c2, a.c1 + 200); ++c) if (!At(s, r.first, c)) hit.push_back({r.first, c});
        }
        for (auto& h : hit) restyle(h.first, h.second);
        if (cols) EditCols(s, a.c1, a.c2, [&](ColInfo& k) { k.style = styled(k.style); });
        else {
            for (int r = a.r1; r <= a.r2; ++r) {
                // columns with their own format keep it, with the change
                for (auto& k : sheets[s].cols) if (k.style) for (int c = k.min; c <= std::min(k.max, k.min + 200); ++c) if (!At(s, r, c)) restyle(r, c);
                Row& w = MakeRow(s, r);
                w.style = styled(std::max(0, w.style));
            }
        }
        sheets[s].dirty = modified = true;
        return L"";
    }
    for (int r = a.r1; r <= a.r2; ++r) for (int c = a.c1; c <= a.c2; ++c) restyle(r, c);
    return L"";
}

std::wstring Workbook::SetColWidth(int s, int c1, int c2, double width) {
    if (sheets[s].isProtected) return L"The sheet is protected. Column widths can be changed after it is unprotected in Excel.";
    if (width > 0) { EditCols(s, c1, c2, [&](ColInfo& k) { k.width = width; k.custom = true; k.hidden = false; }); return L""; }
    for (int c = c1; c <= c2; ++c) {
        double w = 0;
        for (auto& r : sheets[s].rows) {
            const Cell* x = At(s, r.first, c);
            if (!x || x->t == V_EMPTY || (MergeAt(s, r.first, c))) continue;
            std::wstring t = Shown(s, r.first, c);
            double line = 0, most = 0;
            for (wchar_t ch : t) { if (ch == L'\n') { most = std::max(most, line); line = 0; } else line += ch < 0x250 ? (iswupper(ch) ? 1.25 : 1.0) : 1.45; }
            most = std::max(most, line) * Font(x->style).size / 11;
            if (Font(x->style).b) most *= 1.08;
            w = std::max(w, most);
        }
        if (w > 0) { w = std::min(100.0, std::max(4.0, w + 1.5)); EditCols(s, c, c, [&](ColInfo& k) { k.width = w; k.custom = true; k.hidden = false; }); }
    }
    return L"";
}

// ---------------------------------------------------------------- merged cells
void Workbook::WriteMerges(int s) {
    Sheet& sh = sheets[s];
    std::string p = sh.pre, el;
    if (!sh.merges.empty()) {
        el = "<" + p + "mergeCells count=\"" + std::to_string(sh.merges.size()) + "\">";
        for (auto& m : sh.merges) el += "<" + p + "mergeCell ref=\"" + AreaText(m) + "\"/>";
        el += "</" + p + "mergeCells>";
    }
    static const std::set<std::string_view> before = {"sheetCalcPr", "sheetProtection", "protectedRanges", "scenarios", "autoFilter", "sortState",
                                                      "dataConsolidate", "customSheetViews"};
    XmlReader r(sh.tail);
    XTok t;
    size_t at = 0;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = Local(t.name);
        size_t b = t.begin, e = r.SkipElement(t);
        if (n == "mergeCells") { sh.tail.replace(b, e - b, el); sh.dirty = modified = true; return; }
        if (before.count(n)) at = e; else break;
    }
    // an old mergeCells element cannot be further on: the order of the elements is fixed
    sh.tail.insert(at, el);
    sh.dirty = modified = true;
}
std::wstring Workbook::Merge(int s, const Area& a) {
    if (a.One()) return L"Select the cells to merge first, with Shift and the arrows.";
    std::wstring no = sheets[s].isProtected ? L"The sheet is protected, so cells cannot be merged." : MayChange(s, a);
    if (!no.empty()) return no;
    for (auto& t : sheets[s].tables) if (t.a.Meets(a)) return L"Cells of the table " + t.name + L" cannot be merged.";
    for (auto& m : sheets[s].merges) if (m.Meets(a) && !m.Inside(a)) return L"The selection cuts through merged cells, " + RangeName(m.r1, m.c1, m.r2, m.c2) + L".";
    // the first text goes to the first cell, as in Excel
    std::vector<std::pair<int, int>> full;
    for (auto it = sheets[s].rows.lower_bound(a.r1); it != sheets[s].rows.end() && it->first <= a.r2; ++it)
        for (auto& c : it->second.cells) if (c.first >= a.c1 && c.first <= a.c2 && (c.second.t != V_EMPTY || c.second.f)) full.push_back({it->first, c.first});
    if (!full.empty() && !(full[0].first == a.r1 && full[0].second == a.c1)) {
        Cell x = *At(s, full[0].first, full[0].second);
        x.style = StyleAt(s, a.r1, a.c1);
        Put(s, a.r1, a.c1, x, 0, 0, false);
    } else if (!full.empty()) full.erase(full.begin());
    for (auto& h : full) { Cell x; x.style = At(s, h.first, h.second)->style; x.changed = true; SetCell(s, h.first, h.second, x); }
    auto& v = sheets[s].merges;
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Area& m) { return m.Inside(a); }), v.end());
    v.push_back(a);
    WriteMerges(s);
    return L"";
}
std::wstring Workbook::Unmerge(int s, const Area& a) {
    if (sheets[s].isProtected) return L"The sheet is protected, so cells cannot be divided.";
    auto& v = sheets[s].merges;
    size_t n = v.size();
    v.erase(std::remove_if(v.begin(), v.end(), [&](const Area& m) { return m.Meets(a); }), v.end());
    if (v.size() == n) return L"There are no merged cells here.";
    WriteMerges(s);
    return L"";
}

// ---------------------------------------------------------------- moving references everywhere
void Workbook::RewriteFormulas(const std::function<std::wstring(const std::wstring&, int)>& change) {
    for (int s = 0; s < (int)sheets.size(); ++s) {
        // a shared group stays shared when none of its formulas changes
        std::set<int> breakThese;
        for (auto& r : sheets[s].rows) for (auto& c : r.second.cells) {
            auto& f = c.second.f;
            if (f && f->kind == F_SHARED && !breakThese.count(f->si) && change(f->text, s) != f->text) breakThese.insert(f->si);
        }
        for (int si : breakThese) BreakShared(s, si);
        for (auto& r : sheets[s].rows) for (auto& c : r.second.cells) {
            Cell& x = c.second;
            if (!x.f || x.f->text.empty()) continue;
            std::wstring n = change(x.f->text, s);
            if (n == x.f->text) continue;
            auto f = std::make_shared<CellFormula>(*x.f);
            f->text = n;
            if (f->kind == F_ARRAY) {
                XmlReader q(f->raw);
                XTok t;
                q.Next(t);
                t.selfClose = false;
                std::string name(t.name);
                f->raw = WithAttr(t, "zz", nullptr) + XmlEscapeW(n) + "</" + name + ">";
            } else f->raw.clear();
            x.f = f;
            x.changed = true;
            sheets[s].dirty = true;
        }
        // conditional formats, checks, links to places
        auto fix = [&](std::string& xml) {
            Patch p(xml);
            XmlReader q(xml);
            XTok t;
            bool in = false;
            while (q.Next(t)) {
                if (t.type == XTok::START) {
                    in = !t.selfClose && kFormulaTags.count(Local(t.name));
                    if (Local(t.name) == "hyperlink" && t.Has("location")) {
                        std::wstring o = W(t.Attr("location")), n = change(o, -1);
                        if (n != o) { std::string v = XmlEscapeW(n, true); p.Put(t.begin, t.end, WithAttr(t, "location", &v)); }
                    }
                } else if (t.type == XTok::END) in = false;
                else if (t.type == XTok::TEXT && in) {
                    std::wstring o = W(t.text), n = change(o, s);
                    if (n != o) p.Put(t.begin, t.end, XmlEscapeW(n));
                }
            }
            if (p.any) { xml = p.Done(); sheets[s].dirty = true; }
        };
        fix(sheets[s].tail);
    }
    for (auto& n : names_) {
        std::wstring t = change(n.text, -1);
        if (t != n.text) { n.text = t; wbChanged_ = true; }
    }
    // charts and the cells that shapes show
    for (auto& name : PartNames()) {
        bool chart = name.find("/charts/") != std::string::npos && EndsWith(name, ".xml") && name.find("/_rels/") == std::string::npos;
        bool drawing = name.find("/drawings/") != std::string::npos && EndsWith(name, ".xml");
        if (!chart && !drawing) continue;
        std::string x;
        if (!ReadPart(name, x)) continue;
        Patch p(x);
        XmlReader q(x);
        XTok t;
        bool in = false;
        while (q.Next(t)) {
            if (t.type == XTok::START) {
                in = chart && !t.selfClose && Local(t.name) == "f";
                if (drawing && t.Has("textlink") && !t.Attr("textlink").empty()) {
                    std::wstring o = W(t.Attr("textlink")), n = change(o, -1);
                    if (n != o) { std::string v = XmlEscapeW(n, true); p.Put(t.begin, t.end, WithAttr(t, "textlink", &v)); }
                }
            } else if (t.type == XTok::END) in = false;
            else if (t.type == XTok::TEXT && in) {
                std::wstring o = W(t.text), n = change(o, -1);
                if (n != o) p.Put(t.begin, t.end, XmlEscapeW(n));
            }
        }
        if (p.any) SetPart(name, p.Done());
    }
    code_.clear();
    graphOld_ = true;
}

static bool ShiftArea(Area& a, bool rows, int at, int count) {
    return rows ? ShiftSpan(a.r1, a.r2, at, count, kMaxRow) : ShiftSpan(a.c1, a.c2, at, count, kMaxCol);
}
static std::string ShiftList(const std::wstring& sqref, bool rows, int at, int count) {
    std::string o;
    for (auto a : Areas(sqref)) if (ShiftArea(a, rows, at, count)) o += (o.empty() ? "" : " ") + AreaText(a);
    return o;
}
static int ShiftPoint(int v, int at, int count) { return count > 0 ? (v >= at ? v + count : v) : v >= at - count ? v + count : v >= at ? at : v; }

// counts of the lists, and lists that are empty now
void TidyRules(std::string& xml) {
    for (bool again = true; again;) {
        again = false;
        XmlReader q(xml);
        XTok t;
        while (q.Next(t)) {
            if (t.type != XTok::START) continue;
            std::string_view n = Local(t.name);
            bool list = n == "mergeCells" || n == "hyperlinks" || n == "dataValidations" || n == "ignoredErrors" || n == "protectedRanges" ||
                        n == "rowBreaks" || n == "colBreaks" || n == "conditionalFormattings" || n == "sparklines";
            if (!list || t.selfClose) continue;
            XTok st = t;
            size_t b = t.begin, in = t.end, e = q.SkipElement(t);
            std::string body = xml.substr(in, e - in);
            XmlReader z(body);
            XTok k;
            int cnt = 0, man = 0;
            while (z.Next(k)) if (k.type == XTok::START) { ++cnt; man += On(k.Attr("man")); z.SkipElement(k); }
            if (!cnt) { xml.erase(b, e - b); again = true; break; }
            if (st.Has("count")) {
                std::string v = std::to_string(cnt), tag = WithAttr(st, "count", &v);
                if (st.Has("manualBreakCount")) { XmlReader y(tag); y.Next(k); v = std::to_string(man); tag = WithAttr(k, "manualBreakCount", &v); }
                if (tag != xml.substr(b, in - b)) { xml.replace(b, in - b, tag); again = true; break; }
            }
        }
    }
    for (const char* name : {"ext", "extLst"}) for (bool again = true; again;) {  // an extension that has nothing left
        again = false;
        XmlReader q(xml);
        XTok t;
        while (q.Next(t)) {
            if (t.type != XTok::START || t.selfClose || Local(t.name) != name) continue;
            size_t b = t.begin;
            XTok k;
            while (q.Next(k) && k.type == XTok::TEXT) {}
            if (k.type == XTok::END) { xml.erase(b, k.end - b); again = true; }
            break;
        }
    }
}

// The formulas of a conditional format or a check are written for the first cell of its range.
// When that cell is deleted, they are written again for the first cell that stays.
void Workbook::RebaseRules(int s, bool rows, int at, int n) {
    std::string& xml = sheets[s].tail;
    Patch p(xml);
    XmlReader q(xml);
    XTok t;
    while (q.Next(t)) {
        if (t.type != XTok::START || t.selfClose || (Local(t.name) != "conditionalFormatting" && Local(t.name) != "dataValidation")) continue;
        std::wstring sq = W(t.Attr("sqref"));
        size_t b = t.end, e = q.SkipElement(t);
        std::string body = xml.substr(b, e - b);
        if (sq.empty()) {  // in the extension list it is an element
            XmlReader z(body);
            XTok k;
            bool in = false;
            while (z.Next(k)) { if (k.type == XTok::START) in = Local(k.name) == "sqref"; else if (k.type == XTok::TEXT && in) { sq = W(k.text); break; } }
        }
        int first = kMaxRow;
        bool stays = false;
        for (auto& a : Areas(sq)) {
            int x = rows ? a.r1 : a.c1, y = rows ? a.r2 : a.c2;
            first = std::min(first, x);
            stays |= x < at || y >= at + n;
        }
        if (!stays || first < at || first >= at + n) continue;
        int by = at + n - first;
        Patch w(body);
        XmlReader z(body);
        XTok k;
        bool in = false;
        while (z.Next(k)) {
            if (k.type == XTok::START) in = !k.selfClose && kFormulaTags.count(Local(k.name));
            else if (k.type == XTok::END) in = false;
            else if (k.type == XTok::TEXT && in) w.Put(k.begin, k.end, XmlEscapeW(MoveFormula(W(k.text), rows ? by : 0, rows ? 0 : by)));
        }
        if (w.any) p.Put(b, e, w.Done());
    }
    if (p.any) xml = p.Done();
}

// The rest of the sheet's XML and its comments, drawings and tables.
std::wstring Workbook::ShiftParts(int s, bool rows, int at, int count) {
    Sheet& sh = sheets[s];
    // first and last part of the sheet
    for (std::string* xml : {&sh.head, &sh.tail}) {
        Patch p(*xml);
        XmlReader q(*xml);
        XTok t;
        std::vector<std::string> stack;
        while (q.Next(t)) {
            std::string_view n = Local(t.name);
            if (t.type == XTok::END) { if (!stack.empty()) stack.pop_back(); continue; }
            if (t.type == XTok::TEXT) {
                if (!stack.empty() && stack.back() == "sqref") {
                    std::string v = ShiftList(W(t.text), rows, at, count);
                    p.Put(t.begin, t.end, v.empty() ? "A1" : v);
                }
                continue;
            }
            if (t.type != XTok::START) continue;
            const char* key = t.Has("sqref") ? "sqref" : t.Has("ref") ? "ref" : nullptr;
            bool gone = false;
            if (n == "selection") {
                int r = 0, c = 0;
                ParseAddr(W(t.Attr("activeCell")), r, c);
                (rows ? r : c) = ShiftPoint(rows ? r : c, at, count);
                std::string v = WideToUtf8(Addr(r, c));
                XTok u = t;
                std::string one = WithAttr(u, "activeCell", &v);
                XmlReader z(one);
                XTok k;
                z.Next(k);
                p.Put(t.begin, t.end, WithAttr(k, "sqref", &v));
            } else if (n == "pane") {
                std::string_view split = rows ? "ySplit" : "xSplit";
                std::string tag = xml->substr(t.begin, t.end - t.begin);
                if (t.Attr("state") != "split" && t.Has(split)) {
                    int v = ToInt(t.Attr(split));
                    int w = at < v ? std::max(1, ShiftPoint(v, at, count)) : v;
                    std::string sv = std::to_string(w);
                    tag = WithAttr(t, split, &sv);
                }
                XmlReader z(tag);
                XTok k;
                z.Next(k);
                int r, c;
                if (ParseAddr(W(k.Attr("topLeftCell")), r, c)) {
                    int frozen = k.Attr("state") != "split" ? ToInt(k.Attr(split)) : 0;
                    (rows ? r : c) = std::max(frozen, ShiftPoint(rows ? r : c, at, count));
                    std::string v = WideToUtf8(Addr(r, c));
                    tag = WithAttr(k, "topLeftCell", &v);
                }
                p.Put(t.begin, t.end, tag);
            } else if (n == "brk" && !stack.empty() && stack.back() == (rows ? "rowBreaks" : "colBreaks")) {
                int id = ToInt(t.Attr("id"));  // the break is after this row
                if (count < 0 && id - 1 >= at && id - 1 < at - count) gone = true;
                else { std::string v = std::to_string(id > at ? id + count : id); p.Put(t.begin, t.end, WithAttr(t, "id", &v)); }
            } else if (key && n != "dimension") {
                std::string v = ShiftList(W(t.Attr(key)), rows, at, count);
                Area one;
                if (n == "mergeCell" && !v.empty()) { std::wstring w = Utf8ToWide(v); ParseRange(w, one.r1, one.c1, one.r2, one.c2); if (one.One()) v.clear(); }
                if (v.empty()) gone = true;
                else p.Put(t.begin, t.end, WithAttr(t, key, &v));
            }
            if (gone) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); continue; }
            if (!t.selfClose) stack.push_back(std::string(n));
        }
        *xml = p.Done();
    }
    TidyRules(sh.tail);
    if (!rows) {
        std::vector<ColInfo> n;
        for (auto k : sh.cols) if (ShiftSpan(k.min, k.max, at, count, kMaxCol)) n.push_back(k);
        sh.cols = n;
        sh.colsChanged = true;
    }
    for (auto& rel : Rels(sh.part)) {
        const std::string &type = rel.second.first, part = rel.second.second;
        if (type.find(" external") != std::string::npos) continue;
        std::string x;
        bool comments = EndsWith(type, "/comments") || type.find("threadedComment") != std::string::npos;
        bool vml = EndsWith(type, "/vmlDrawing"), drawing = EndsWith(type, "/drawing"), table = EndsWith(type, "/table");
        if ((!comments && !vml && !drawing && !table) || !ReadPart(part, x)) continue;
        Patch p(x);
        XmlReader q(x);
        XTok t;
        if (comments) {
            while (q.Next(t)) {
                if (t.type != XTok::START || (Local(t.name) != "comment" && Local(t.name) != "threadedComment")) continue;
                std::string v = ShiftList(W(t.Attr("ref")), rows, at, count);
                if (v.empty()) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); }
                else p.Put(t.begin, t.end, WithAttr(t, "ref", &v));
            }
        } else if (vml) {
            while (q.Next(t)) {
                if (t.type != XTok::START || Local(t.name) != "shape") continue;
                size_t b = t.begin, e = q.SkipElement(t);
                std::string body = x.substr(b, e - b);
                Patch z(body);
                XmlReader k(body);
                XTok u;
                std::string cur;
                bool gone = false;
                while (k.Next(u)) {
                    if (u.type == XTok::START) cur = std::string(Local(u.name));
                    else if (u.type == XTok::END) cur.clear();
                    else if (u.type == XTok::TEXT && cur == (rows ? "Row" : "Column")) {
                        int v = ToInt(u.text);
                        if (count < 0 && v >= at && v < at - count) gone = true;
                        z.Put(u.begin, u.end, std::to_string(ShiftPoint(v, at, count)));
                    } else if (u.type == XTok::TEXT && cur == "Anchor") {
                        std::vector<int> a;
                        std::string num;
                        for (char ch : std::string(u.text) + ",") { if (ch == ',') { a.push_back(atoi(num.c_str())); num.clear(); } else num += ch; }
                        if (a.size() >= 8) {
                            int i = rows ? 2 : 0;
                            int moved = ShiftPoint(a[i], at, count) - a[i];
                            a[i] += moved;
                            a[i + 4] += moved;
                            std::string o;
                            for (size_t m = 0; m < a.size(); ++m) o += (m ? ", " : "") + std::to_string(a[m]);
                            z.Put(u.begin, u.end, o);
                        }
                    }
                }
                p.Put(b, e, gone ? "" : z.Done());
            }
        } else if (drawing) {
            std::string cur;
            bool place = false, fixed = false;
            while (q.Next(t)) {
                std::string_view n = Local(t.name);
                if (t.type == XTok::START) {
                    if (n == "twoCellAnchor") fixed = t.Attr("editAs") == "absolute";
                    else if (n == "oneCellAnchor") fixed = false;
                    if (n == "from" || n == "to") place = !fixed;
                    cur = std::string(n);
                } else if (t.type == XTok::END) { if (n == "from" || n == "to") place = false; cur.clear(); }
                else if (t.type == XTok::TEXT && place && cur == (rows ? "row" : "col")) p.Put(t.begin, t.end, std::to_string(ShiftPoint(ToInt(t.text), at, count)));
            }
        } else {
            while (q.Next(t)) {
                if (t.type == XTok::START && t.Has("ref")) {
                    std::string v = ShiftList(W(t.Attr("ref")), rows, at, count);
                    if (!v.empty()) p.Put(t.begin, t.end, WithAttr(t, "ref", &v));
                }
            }
        }
        if (p.any) SetPart(part, p.Done());
    }
    return L"";
}

std::wstring Workbook::InsertDelete(int s, bool rows, int at, int count) {
    Sheet& sh = sheets[s];
    const wchar_t* w = rows ? L"rows" : L"columns";
    if (sh.isProtected) return std::wstring(L"The sheet is protected, so ") + w + L" cannot be inserted or deleted.";
    int limit = rows ? kMaxRow : kMaxCol, n = std::abs(count);
    if (Area fa; !rows && sh.tail.find("filterColumn") != std::string::npos) {  // the filter counts its columns
        int none;
        if (FilterAt(s, kMaxRow - 1, kMaxCol - 1, fa, none) && at <= fa.c2 && at + (count < 0 ? n - 1 : -1) >= fa.c1) return L"These columns have a filter. Show all rows first.";
    }
    for (auto& x : sheets) if (x.pivots) return std::wstring(L"This workbook has pivot tables, so ") + w + L" can only be inserted or deleted in Excel.";
    Area zone{rows ? at : 0, rows ? 0 : at, rows ? at + n - 1 : kMaxRow - 1, rows ? kMaxCol - 1 : at + n - 1};
    for (auto& a : sh.arrays) {
        int b = rows ? a.r1 : a.c1, e = rows ? a.r2 : a.c2;
        if (count > 0 ? (at > b && at <= e) : (a.Meets(zone) && !a.Inside(zone))) return L"This would cut the array formula in " + RangeName(a.r1, a.c1, a.r2, a.c2) + L".";
    }
    for (auto& r : sh.rows) for (auto& c : r.second.cells) if (c.second.f && c.second.f->kind == F_TABLE) return std::wstring(L"The sheet has a what-if data table, so ") + w + L" can only be inserted or deleted in Excel.";
    for (auto& t : sh.tables) {
        if (rows && count < 0 && t.a.Meets(zone)) {
            if (at <= t.a.r1 && t.header) return L"This would delete the headings of the table " + t.name + L". That can only be done in Excel.";
            if (t.totals && at + n > t.a.r2) return L"This would delete the total row of the table " + t.name + L". That can only be done in Excel.";
            if (std::min(at + n - 1, t.a.r2) - std::max(at, t.a.r1) + 1 >= t.a.r2 - t.a.r1 + 1 - (t.header ? 1 : 0) - (t.totals ? 1 : 0))
                return L"The table " + t.name + L" needs at least one row under its headings.";
        }
        if (!rows && (count > 0 ? at > t.a.c1 && at <= t.a.c2 : t.a.Meets(zone))) return L"This changes the columns of the table " + t.name + L". That can only be done in Excel.";
    }
    if (count > 0) {
        int er, ec;
        Extent(s, er, ec);
        if ((rows ? er : ec) + n > limit) return std::wstring(L"The last filled ") + w + L" would fall off the sheet.";
    }
    if (count < 0) RebaseRules(s, rows, at, n);
    sh.filters.clear();  // the filter stays in the file; its columns may have moved
    RewriteFormulas([&](const std::wstring& t, int fs) { return ShiftFormula(t, fs == s, sheets[s].name, rows, at, count); });
    // formats of new rows and columns come from the ones before them
    if (rows) {
        std::map<int, Row> out;
        for (auto& r : sh.rows) {
            int k = r.first;
            if (count < 0 && k >= at && k < at + n) continue;
            int to = k >= at ? k + count : k;
            if (to >= kMaxRow) continue;
            if (to != k) for (auto& c : r.second.cells) c.second.retag = true;
            out.emplace_hint(out.end(), to, std::move(r.second));
        }
        if (count > 0 && at > 0) {
            auto it = out.find(at - 1);
            if (it != out.end()) {
                Row base;
                base.style = it->second.style;
                for (auto& c : it->second.cells) if (c.second.style) { Cell x; x.style = c.second.style; x.changed = true; base.cells.push_back({c.first, x}); }
                if (base.style >= 0 || !base.cells.empty()) for (int i = 0; i < n; ++i) out[at + i] = base;
            }
        }
        sh.rows = std::move(out);
    } else {
        for (auto& r : sh.rows) {
            std::vector<std::pair<int, Cell>> v;
            const Cell* left = nullptr;
            for (auto& c : r.second.cells) if (c.first == at - 1) left = &c.second;
            int ls = left ? left->style : 0;
            bool put = count <= 0 || !ls;
            auto fresh = [&]() { for (int i = 0; i < n; ++i) { Cell x; x.style = ls; x.changed = true; v.push_back({at + i, x}); } put = true; };
            for (auto& c : r.second.cells) {
                if (count < 0 && c.first >= at && c.first < at + n) continue;
                if (c.first >= at && !put) fresh();
                int to = c.first >= at ? c.first + count : c.first;
                if (to >= kMaxCol) continue;
                if (to != c.first) c.second.retag = true;
                v.push_back({to, std::move(c.second)});
            }
            if (!put) fresh();
            r.second.cells = std::move(v);
        }
    }
    // array formulas know their own range
    for (auto& r : sh.rows) for (auto& c : r.second.cells) {
        Cell& x = c.second;
        if (!x.f || x.f->kind != F_ARRAY) continue;
        Area a = x.f->area;
        if (!ShiftArea(a, rows, at, count) || (a.r1 == x.f->area.r1 && a.c1 == x.f->area.c1 && a.r2 == x.f->area.r2 && a.c2 == x.f->area.c2)) continue;
        auto f = std::make_shared<CellFormula>(*x.f);
        f->area = a;
        XmlReader q(f->raw);
        XTok t;
        q.Next(t);
        std::string v = AreaText(a);
        f->raw = WithAttr(t, "ref", &v) + f->raw.substr(t.end);
        x.f = f;
        x.changed = true;
    }
    std::wstring no = ShiftParts(s, rows, at, count);
    if (!rows && count > 0 && at > 0) {  // the new columns are as wide as the one before
        for (auto k : sh.cols) if (at - 1 >= k.min && at - 1 <= k.max && !k.hidden) { EditCols(s, at, at + n - 1, [&](ColInfo& x) { x.width = k.width; x.custom = k.custom; x.style = k.style; }); break; }
    }
    LoadTail(sh);
    RefreshArrays(s);
    int er, ec;
    Extent(s, er, ec);
    sh.usedR = er;
    sh.usedC = ec;
    sh.dirty = modified = true;
    graphOld_ = true;
    code_.clear();
    Recalculate(true);
    return no;
}

// ---------------------------------------------------------------- sheets
std::wstring Workbook::NewSheetName() const {
    for (int i = (int)sheets.size() + 1;; ++i) { std::wstring n = L"Sheet" + std::to_wstring(i); if (SheetIndex(n) < 0) return n; }
}
static std::wstring BadSheetName(const std::wstring& n) {
    if (n.empty()) return L"The sheet needs a name.";
    if (n.size() > 31) return L"A sheet name has at most 31 characters.";
    if (n.find_first_of(L"\\/?*[]:") != std::wstring::npos) return L"A sheet name cannot have any of these: \\ / ? * [ ] :";
    if (n[0] == L'\'' || n.back() == L'\'') return L"A sheet name cannot start or end with an apostrophe.";
    if (SameText(n, L"History")) return L"Excel keeps the name History for itself.";
    return L"";
}
std::wstring Workbook::AddSheet(const std::wstring& name) {
    if (structureLocked) return L"The workbook is protected, so sheets cannot be added.";
    std::wstring no = BadSheetName(name);
    if (!no.empty()) return no;
    if (SheetIndex(name) >= 0) return L"There is already a sheet named " + name + L".";
    std::string dir = Dir(wbPart_), part;
    auto names = PartNames();
    for (int i = 1;; ++i) {
        part = dir + "worksheets/sheet" + std::to_string(i) + ".xml";
        bool used = removed_.count(part) > 0;
        for (auto& n : names) used |= _stricmp(n.c_str(), part.c_str()) == 0;
        if (!used) break;
    }
    SetPart(part, EmptySheetXml());
    AddContentType(part, "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml");
    auto rels = Rels(wbPart_);
    std::string rid;
    for (int i = 1;; ++i) { rid = "rId" + std::to_string(i); if (!rels.count(rid)) break; }
    std::string x;
    ReadPart(RelsPath(wbPart_), x);
    bool strict = x.find("purl.oclc.org") != std::string::npos;
    size_t at = x.rfind("</");
    XmlReader q(x);
    XTok t;
    std::string pre;
    while (q.Next(t)) if (t.type == XTok::START) { pre = Prefix(t.name); break; }
    if (at != std::string::npos) x.insert(at, "<" + pre + "Relationship Id=\"" + rid + "\" Type=\"" + (strict ? "http://purl.oclc.org/ooxml/officeDocument/relationships" : kNsR) + "/worksheet\" Target=\"" + part.substr(dir.size()) + "\"/>");
    SetPart(RelsPath(wbPart_), x);
    int id = 0;
    for (auto& s : sheets) id = std::max(id, atoi(s.id.c_str()));
    Sheet s;
    s.name = name;
    s.part = part;
    s.rid = rid;
    s.id = std::to_string(id + 1);
    std::wstring err;
    LoadSheet(s, err);
    sheets.push_back(std::move(s));
    sheetsChanged_ = wbChanged_ = modified = true;
    code_.clear();
    graphOld_ = true;
    return L"";
}
std::wstring Workbook::RenameSheet(int s, const std::wstring& name) {
    if (structureLocked) return L"The workbook is protected, so sheets cannot be renamed.";
    std::wstring no = BadSheetName(name);
    if (!no.empty()) return no;
    int o = SheetIndex(name);
    if (o >= 0 && o != s) return L"There is already a sheet named " + name + L".";
    std::wstring from = sheets[s].name;
    RewriteFormulas([&](const std::wstring& t, int) { return RenameSheetIn(t, from, name); });
    sheets[s].name = name;
    // pivot tables name their source sheet
    for (auto& n : PartNames()) {
        if (n.find("pivotCacheDefinition") == std::string::npos || !EndsWith(n, ".xml")) continue;
        std::string x;
        if (!ReadPart(n, x)) continue;
        Patch p(x);
        XmlReader q(x);
        XTok t;
        while (q.Next(t))
            if (t.type == XTok::START && Local(t.name) == "worksheetSource" && t.Has("sheet") && !LocalAttr(t, "id").size() && SameText(W(t.Attr("sheet")), from)) {
                std::string v = XmlEscapeW(name, true);
                p.Put(t.begin, t.end, WithAttr(t, "sheet", &v));
            }
        if (p.any) SetPart(n, p.Done());
    }
    sheetsChanged_ = wbChanged_ = modified = true;
    return L"";
}
std::wstring Workbook::DeleteSheet(int s) {
    if (structureLocked) return L"The workbook is protected, so sheets cannot be deleted.";
    int shown = 0;
    for (auto& x : sheets) if (!x.hidden) ++shown;
    if (shown < 2) return L"A workbook needs at least one sheet.";
    int grids = 0;
    for (auto& x : sheets) if (x.grid && !x.hidden) ++grids;
    if (grids < 2) return L"This is the only sheet with cells.";
    for (auto& x : sheets) if (x.pivots) return L"This workbook has pivot tables, so sheets can only be deleted in Excel.";
    std::set<std::string> before = Reachable();
    std::wstring name = sheets[s].name;
    RewriteFormulas([&](const std::wstring& t, int fs) { return fs == s ? t : RenameSheetIn(t, name, L""); });
    std::string x;
    ReadPart(RelsPath(wbPart_), x);
    {
        Patch p(x);
        XmlReader q(x);
        XTok t;
        while (q.Next(t)) if (t.type == XTok::START && Local(t.name) == "Relationship" && t.Attr("Id") == sheets[s].rid) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); }
        SetPart(RelsPath(wbPart_), p.Done());
    }
    sheets.erase(sheets.begin() + s);
    names_.erase(std::remove_if(names_.begin(), names_.end(), [&](const NameInfo& n) { return n.sheet == s; }), names_.end());
    for (auto& n : names_) if (n.sheet > s) --n.sheet;
    DropUnreachable(before);
    sheetsChanged_ = wbChanged_ = modified = true;
    code_.clear();
    graphOld_ = true;
    Recalculate(true);
    return L"";
}

// ---------------------------------------------------------------- saving
std::string Workbook::CellXml(const Sheet& s, int r, int c, const Cell& x, std::map<int, int>& newSst, std::vector<int>& added) const {
    if (x.rawE && !x.changed) {
        if (!x.retag) return s.xml->substr(x.rawB, x.rawE - x.rawB);
        XmlReader q(s.xml->data() + x.rawB, x.rawE - x.rawB);
        XTok t;
        q.Next(t);
        std::string v = WideToUtf8(Addr(r, c));
        std::string o = "<" + std::string(t.name) + " r=\"" + v + "\"";
        if (x.style) o += " s=\"" + std::to_string(x.style) + "\"";
        for (auto& a : t.attrs) if (a.name != "r" && a.name != "s") o += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
        return o + (t.selfClose ? "/>" : ">") + s.xml->substr(x.rawB + t.end, x.rawE - x.rawB - t.end);
    }
    const std::string& p = s.pre;
    std::string o = "<" + p + "c r=\"" + WideToUtf8(Addr(r, c)) + "\"";
    if (x.style) o += " s=\"" + std::to_string(x.style) + "\"";
    std::string body;
    if (x.f) {
        o += x.f->attrs;
        body = !x.f->raw.empty() ? x.f->raw : "<" + p + "f>" + XmlEscapeW(x.f->text) + "</" + p + "f>";
    }
    switch (x.t) {
    case V_NUM: body += "<" + p + "v>" + Num(x.n) + "</" + p + "v>"; break;
    case V_BOOL: o += " t=\"b\""; body += "<" + p + "v>" + (x.n ? "1" : "0") + "</" + p + "v>"; break;
    case V_ERR: o += " t=\"e\""; body += "<" + p + "v>" + WideToUtf8(ErrText((int)x.n)) + "</" + p + "v>"; break;
    case V_STR:
        if (x.f) { o += " t=\"str\""; body += "<" + p + "v>" + EncodeX(pool_[x.str]) + "</" + p + "v>"; }
        else {
            int i = x.sst;
            if (i < 0) {
                auto it = newSst.find(x.str);
                if (it == newSst.end()) { it = newSst.emplace(x.str, sstCount_ + (int)added.size()).first; added.push_back(x.str); }
                i = it->second;
            }
            o += " t=\"s\"";
            body += "<" + p + "v>" + std::to_string(i) + "</" + p + "v>";
        }
        break;
    default: break;
    }
    if (body.empty()) return o + "/>";
    return o + ">" + body + "</" + p + "c>";
}

std::string Workbook::SheetXml(const Sheet& s, std::map<int, int>& newSst, std::vector<int>& added) const {
    const std::string& p = s.pre;
    std::string head = s.head;
    {
        // the used range and the columns
        int r1 = kMaxRow, c1 = kMaxCol, r2 = -1, c2 = -1;
        for (auto& r : s.rows) if (!r.second.cells.empty()) {
            r1 = std::min(r1, r.first);
            r2 = std::max(r2, r.first);
            c1 = std::min(c1, r.second.cells.front().first);
            c2 = std::max(c2, r.second.cells.back().first);
        }
        std::string dim = r2 < 0 ? "A1" : WideToUtf8(RangeName(r1, c1, r2, c2)), cols;
        if (s.colsChanged) {
            for (auto& k : s.cols) {
                cols += "<" + p + "col min=\"" + std::to_string(k.min + 1) + "\" max=\"" + std::to_string(k.max + 1) + "\" width=\"" +
                        Num(k.width >= 0 ? k.width : s.defWidth > 0 ? s.defWidth : 9.140625) + "\"";
                if (k.style) cols += " style=\"" + std::to_string(k.style) + "\"";
                if (k.hidden) cols += " hidden=\"1\"";
                if (k.custom) cols += " customWidth=\"1\"";
                cols += k.rest + "/>";
            }
            if (!cols.empty()) cols = "<" + p + "cols>" + cols + "</" + p + "cols>";
        }
        Patch h(head);
        XmlReader q(head);
        XTok t;
        bool put = !s.colsChanged;
        while (q.Next(t)) {
            if (t.type != XTok::START) continue;
            if (Local(t.name) == "dimension") h.Put(t.begin, t.end, WithAttr(t, "ref", &dim));
            else if (Local(t.name) == "cols" && s.colsChanged) { size_t b = t.begin, e = q.SkipElement(t); h.Put(b, e, cols); put = true; }
        }
        head = h.Done();
        if (!put) head += cols;
    }
    std::string o = head + "<" + p + "sheetData>";
    for (auto& r : s.rows) {
        const Row& w = r.second;
        if (w.cells.empty() && w.tag.empty() && w.style < 0 && w.extra.empty()) continue;
        o += "<" + p + "row r=\"" + std::to_string(r.first + 1) + "\"";
        if (w.style >= 0) o += " s=\"" + std::to_string(w.style) + "\" customFormat=\"1\"";
        o += w.tag;
        if (w.cells.empty() && w.extra.empty()) { o += "/>"; continue; }
        o += ">";
        for (auto& c : w.cells) o += CellXml(s, r.first, c.first, c.second, newSst, added);
        o += w.extra + "</" + p + "row>";
    }
    return o + "</" + p + "sheetData>" + s.tail;
}

std::string Workbook::StylesXml() const {
    if (!stylesChanged_) return stylesXml_;
    std::string x = stylesXml_;
    Patch p(x);
    XmlReader q(x);
    XTok t;
    std::string pre, fmts;
    for (int id : newFmts_) fmts += "<@numFmt numFmtId=\"" + std::to_string(id) + "\" formatCode=\"" + XmlEscapeW(numFmts_.at(id), true) + "\"/>";
    bool haveFmts = false;
    size_t rootEnd = 0;
    while (q.Next(t)) if (t.type == XTok::START && Local(t.name) == "styleSheet") { pre = Prefix(t.name); rootEnd = t.end; break; }
    for (size_t at; (at = fmts.find("<@")) != std::string::npos;) fmts.replace(at, 2, "<" + pre);
    XmlReader look(x);
    while (look.Next(t)) if (t.type == XTok::START && Local(t.name) == "numFmts" ) haveFmts = true;
    if (!haveFmts && !fmts.empty()) p.Put(rootEnd, rootEnd, "<" + pre + "numFmts count=\"" + std::to_string(newFmts_.size()) + "\">" + fmts + "</" + pre + "numFmts>");
    auto grow = [&](size_t add, const std::string& more) {
        std::string v = std::to_string(add);
        XTok st = t;
        bool self = t.selfClose;
        st.selfClose = false;
        p.Put(t.begin, t.end, WithAttr(st, "count", &v));
        std::string name(t.name);
        if (self) { p.Put(t.end, t.end, more + "</" + name + ">"); return; }
        size_t e = q.SkipElement(t);
        size_t b = x.rfind("</", e - 1);
        p.Put(b, b, more);
    };
    while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = Local(t.name);
        if (n == "numFmts" && !fmts.empty()) grow(numFmts_.size(), fmts);
        else if (n == "fonts" && fonts_.size() > oldFonts_) {
            std::string more;
            for (size_t i = oldFonts_; i < fonts_.size(); ++i) more += fonts_[i].raw;
            grow(fonts_.size(), more);
        } else if ((n == "fills" && !fills_.empty()) || (n == "borders" && !borders_.empty())) {
            auto& all = n == "fills" ? fills_ : borders_;
            std::string more;
            for (size_t i = StyleParts(stylesXml_, n == "fills" ? "fills" : "borders", n == "fills" ? "fill" : "border").size(); i < all.size(); ++i) more += all[i];
            if (more.empty()) q.SkipElement(t); else grow(all.size(), more);
        } else if (n == "cellXfs" && xfs_.size() > oldXfs_) {
            std::string more;
            for (size_t i = oldXfs_; i < xfs_.size(); ++i) more += xfs_[i].raw;
            grow(xfs_.size(), more);
        } else if (n == "numFmts" || n == "fonts" || n == "fills" || n == "borders" || n == "cellStyleXfs" || n == "cellXfs" || n == "cellStyles" || n == "dxfs") q.SkipElement(t);
    }
    return p.Done();
}

bool Workbook::Save(const std::wstring& to, std::wstring& err, bool copy) {
    // Excel refuses a file whose name says another kind than its contents
    std::wstring ext = to.size() > 5 ? to.substr(to.size() - 5) : L"";
    bool wantMacros = SameText(ext, L".xlsm") || SameText(ext, L".xltm"), templ = SameText(ext, L".xltx") || SameText(ext, L".xltm");
    if (macros && !wantMacros) { err = L"This workbook has macros. Save it with a name that ends in .xlsm."; return false; }
    std::map<std::string, std::string> out = parts_;
    std::set<std::string> gone = removed_;
    auto read = [&](const std::string& n, std::string& x) {
        auto it = out.find(n);
        if (it != out.end()) { x = it->second; return true; }
        return ReadPart(n, x);
    };
    auto put = [&](const std::string& n, std::string x) {
        std::string k = n;
        if (haveZip_) if (const zipx::Entry* e = zip_.Find(n)) k = e->name;
        out[k] = std::move(x);
    };
    std::map<int, int> newSst;
    std::vector<int> added;
    bool cells = false;
    for (auto& s : sheets) if (s.grid && s.dirty) { put(s.part, SheetXml(s, newSst, added)); cells = true; }

    if (cells) {
        // shared strings: new ones at the end; ones that no cell uses any more are emptied, so
        // that deleted text does not stay in the file
        std::set<int> used;
        size_t count = 0;
        for (auto& s : sheets) for (auto& r : s.rows) for (auto& c : r.second.cells)
            if (c.second.t == V_STR && !c.second.f) { ++count; if (c.second.sst >= 0) used.insert(c.second.sst); }
        if (!added.empty() || (int)used.size() < sstCount_) {
            std::string x, part = sstPart_;
            bool fresh = part.empty() || !read(part, x);
            if (fresh) {
                part = Dir(wbPart_) + "sharedStrings.xml";
                x = std::string(kXmlHead) + "<sst xmlns=\"" + kNs + "\"></sst>";
            }
            Patch p(x);
            XmlReader q(x);
            XTok t;
            std::string pre;
            int i = 0;
            size_t end = kNone;
            while (q.Next(t)) {
                if (t.type == XTok::START && Local(t.name) == "sst") {
                    pre = Prefix(t.name);
                    std::string n1 = std::to_string(count), n2 = std::to_string(sstCount_ + added.size());
                    std::string tag = WithAttr(t, "count", &n1);
                    XmlReader z(tag);
                    XTok k;
                    z.Next(k);
                    k.selfClose = false;
                    p.Put(t.begin, t.end, WithAttr(k, "uniqueCount", &n2));
                    if (t.selfClose) end = t.end;
                } else if (t.type == XTok::START && Local(t.name) == "si") {
                    size_t b = t.begin, e = q.SkipElement(t);
                    if (!used.count(i)) p.Put(b, e, "<" + pre + "si><" + pre + "t/></" + pre + "si>");
                    ++i;
                } else if (t.type == XTok::END && Local(t.name) == "sst") { end = t.begin; break; }
            }
            if (end == kNone) { err = L"The texts of the workbook could not be written."; return false; }
            std::string more;
            for (int k : added) {
                const std::wstring& w = pool_[k];
                bool sp = !w.empty() && (iswspace(w[0]) || iswspace(w.back()) || w.find(L'\n') != std::wstring::npos || w.find(L"  ") != std::wstring::npos);
                more += "<" + pre + "si><" + pre + "t" + (sp ? " xml:space=\"preserve\"" : "") + ">" + EncodeX(w) + "</" + pre + "t></" + pre + "si>";
            }
            bool self = end == x.size() || x[end] != '<';
            p.Put(end, end, more + (self ? "</" + pre + "sst>" : ""));
            put(part, p.Done());
            if (fresh) {
                std::string y;
                read("[Content_Types].xml", y);
                size_t at = y.rfind("</");
                XmlReader z(y);
                std::string tp;
                while (z.Next(t)) if (t.type == XTok::START) { tp = Prefix(t.name); break; }
                y.insert(at, "<" + tp + "Override PartName=\"/" + part + "\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml\"/>");
                put("[Content_Types].xml", y);
                std::string rp = RelsPath(wbPart_);
                read(rp, y);
                at = y.rfind("</");
                auto rels = Rels(wbPart_);
                std::string rid = "rIdStrings";
                while (rels.count(rid)) rid += "1";
                XmlReader z2(y);
                while (z2.Next(t)) if (t.type == XTok::START) { tp = Prefix(t.name); break; }
                bool strict = y.find("purl.oclc.org") != std::string::npos;
                y.insert(at, "<" + tp + "Relationship Id=\"" + rid + "\" Type=\"" + (strict ? "http://purl.oclc.org/ooxml/officeDocument/relationships" : kNsR) + "/sharedStrings\" Target=\"" + part.substr(Dir(wbPart_).size()) + "\"/>");
                put(rp, y);
            }
        }
    }
    // formats
    if (stylesChanged_ && !stylesPart_.empty()) put(stylesPart_, StylesXml());
    // workbook.xml
    std::string chain;
    for (auto& r : Rels(wbPart_)) if (EndsWith(r.second.first, "/calcChain")) chain = r.second.second;
    if (cells || wbChanged_) {
        std::string x = wbXml_;
        Patch p(x);
        XmlReader q(x);
        XTok t;
        bool calc = false;
        std::string root;
        bool stale = StaleCount() > 0;
        bool formulas = !nodes_.empty();
        while (q.Next(t)) {
            if (t.type == XTok::END) { if (Local(t.name) == "workbook") root = Prefix(t.name); continue; }
            if (t.type != XTok::START) continue;
            std::string_view n = Local(t.name);
            if (n == "sheets" && sheetsChanged_) {
                std::string pre = Prefix(t.name), in, rp = "r:";
                size_t b = t.end, e = q.SkipElement(t);
                std::string old = x.substr(b, e - b);
                std::map<std::string, std::string> tags;  // the old entries keep what Sheet does not know
                XmlReader z(old);
                XTok k;
                while (z.Next(k)) if (k.type == XTok::START && Local(k.name) == "sheet") {
                    for (auto& a : k.attrs) if (Local(a.name) == "id" && a.name.size() > 2) rp = Prefix(a.name);
                    std::string rest;
                    for (auto& a : k.attrs) if (a.name != "name" && a.name != "state") rest += " " + std::string(a.name) + "=\"" + Quoted(a.value) + "\"";
                    tags[std::string(k.Attr("sheetId"))] = rest;
                }
                // some programs declare the prefix on each entry, not at the top
                std::string pn = rp.substr(0, rp.size() - 1), decl;
                size_t at = x.find("xmlns:" + pn + "=\"");
                decl = at == kNone ? kNsR : x.substr(at + 8 + pn.size(), x.find('"', at + 8 + pn.size()) - at - 8 - pn.size());
                for (auto& s : sheets) {
                    auto it = tags.find(s.id);
                    in += "<" + pre + "sheet name=\"" + XmlEscapeW(s.name, true) + "\"" +
                          (it != tags.end() ? it->second : " sheetId=\"" + s.id + "\" xmlns:" + pn + "=\"" + decl + "\" " + rp + "id=\"" + s.rid + "\"") + (s.hidden == 2 ? " state=\"veryHidden\"" : s.hidden ? " state=\"hidden\"" : "") + "/>";
                }
                size_t close = x.rfind("</", e - 1);
                p.Put(b, close, in);
            } else if (n == "workbookView" && sheetsChanged_) {
                std::string tag = x.substr(t.begin, t.end - t.begin);
                for (const char* a : {"activeTab", "firstSheet"}) {
                    XmlReader z(tag);
                    XTok k;
                    z.Next(k);
                    if (ToInt(k.Attr(a)) >= (int)sheets.size() || std::string(a) == "firstSheet") { std::string v = "0"; if (k.Has(a)) tag = WithAttr(k, a, &v); }
                }
                p.Put(t.begin, t.end, tag);
            } else if (n == "definedNames" && wbChanged_) {
                std::string pre = Prefix(t.name), in;
                size_t b = t.begin, e = q.SkipElement(t);
                for (auto& d : names_) in += "<" + pre + "definedName" + d.tag + (d.sheet >= 0 ? " localSheetId=\"" + std::to_string(d.sheet) + "\"" : "") + ">" + XmlEscapeW(d.text) + "</" + pre + "definedName>";
                p.Put(b, e, in.empty() ? "" : "<" + pre + "definedNames>" + in + "</" + pre + "definedNames>");
            } else if (n == "calcPr") {
                calc = true;
                if (!formulas) continue;
                // Excel calculates everything again when it opens the file
                std::string v = "0", one = "1", tag = WithAttr(t, "calcId", &v);
                XmlReader z(tag);
                XTok k;
                z.Next(k);
                if (stale || On(t.Attr("fullCalcOnLoad"))) tag = WithAttr(k, "fullCalcOnLoad", stale ? &one : nullptr);
                p.Put(t.begin, t.end, tag);
            }
        }
        x = p.Done();
        if (!calc && formulas) {
            // after definedNames, or externalReferences, functionGroups, sheets
            XmlReader z(x);
            size_t at = 0;
            std::string pre;
            while (z.Next(t)) {
                if (t.type != XTok::START) continue;
                std::string_view n = Local(t.name);
                if (n == "workbook") { pre = Prefix(t.name); continue; }
                size_t e = z.SkipElement(t);
                if (n == "sheets" || n == "functionGroups" || n == "externalReferences" || n == "definedNames") at = e;
            }
            if (at) x.insert(at, "<" + pre + "calcPr calcId=\"0\"" + (stale ? " fullCalcOnLoad=\"1\"" : "") + "/>");
        }
        put(wbPart_, x);
    }
    // the calculation order is made again by Excel; a digital signature is not valid any more
    std::vector<std::pair<std::string, std::string>> drop;  // rels part, relationship type ending
    if ((cells || wbChanged_) && !chain.empty()) { gone.insert(chain); drop.push_back({RelsPath(wbPart_), "/calcChain"}); }
    if (isSigned && modified) {
        for (auto& n : PartNames()) if (n.compare(0, 14, "_xmlsignatures") == 0) gone.insert(n);
        drop.push_back({RelsPath(""), "digital-signature/origin"});
    }
    for (auto& d : drop) {
        std::string x;
        if (!read(d.first, x)) continue;
        Patch p(x);
        XmlReader q(x);
        XTok t;
        while (q.Next(t)) if (t.type == XTok::START && Local(t.name) == "Relationship" && EndsWith(std::string(t.Attr("Type")), d.second.c_str())) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); }
        put(d.first, p.Done());
    }
    if (!drop.empty()) {
        std::string x;
        read("[Content_Types].xml", x);
        Patch p(x);
        XmlReader q(x);
        XTok t;
        while (q.Next(t)) if (t.type == XTok::START && Local(t.name) == "Override") {
            std::string n = XmlUnescape(t.Attr("PartName"));
            if (n.size() > 1 && (_stricmp(n.c_str() + 1, chain.c_str()) == 0 || (isSigned && modified && n.compare(0, 15, "/_xmlsignatures") == 0))) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); }
        }
        put("[Content_Types].xml", p.Done());
    }
    // sheet names in the file's properties
    if (sheetsChanged_) {
        std::string x;
        if (read("docProps/app.xml", x)) {
            Patch p(x);
            XmlReader q(x);
            XTok t;
            while (q.Next(t)) if (t.type == XTok::START && (Local(t.name) == "TitlesOfParts" || Local(t.name) == "HeadingPairs")) { size_t b = t.begin, e = q.SkipElement(t); p.Put(b, e, ""); }
            if (p.any) put("docProps/app.xml", p.Done());
        }
    }

    {
        std::string x, type = wantMacros ? std::string("application/vnd.ms-excel.") + (templ ? "template" : "sheet") + ".macroEnabled.main+xml"
                                         : std::string("application/vnd.openxmlformats-officedocument.spreadsheetml.") + (templ ? "template" : "sheet") + ".main+xml";
        read("[Content_Types].xml", x);
        Patch p(x);
        XmlReader q(x);
        XTok t;
        while (q.Next(t))
            if (t.type == XTok::START && Local(t.name) == "Override" && _stricmp(XmlUnescape(t.Attr("PartName")).c_str(), ("/" + wbPart_).c_str()) == 0 &&
                t.Attr("ContentType") != type) p.Put(t.begin, t.end, WithAttr(t, "ContentType", &type));
        if (p.any) put("[Content_Types].xml", p.Done());
    }

    zipx::Writer z;
    z.password = origin.password;
    if (haveZip_) for (auto& e : zip_.Entries()) {
        if (gone.count(e.name) && !out.count(e.name)) continue;
        if (gone.count(e.name) && e.name == chain) continue;
        auto it = out.find(e.name);
        if (it != out.end()) { z.Add(e.name, it->second); continue; }
        const uint8_t* d;
        if (!zip_.RawData(e, d)) { err = L"A part of the old file could not be read."; return false; }
        z.AddRaw(e, d);
    }
    for (auto& p : out) if (!haveZip_ || !zip_.Find(p.first)) z.Add(p.first, p.second);
    std::wstring tmp = to + L".awtmp";
    if (!z.Save(tmp)) { DeleteFileW(tmp.c_str()); err = L"The file could not be written. The disk may be full, or the folder is read only."; return false; }
    if (!TakePlace(tmp, to)) {
        DeleteFileW(tmp.c_str());
        err = L"The file could not be replaced. It may be open in Excel, or read only.";
        return false;
    }
    if (copy) return true;
    path = to;
    modified = false;
    origin.old = false;
    origin.lost.clear();
    for (auto& u : undo_) u.modified = true;
    for (auto& u : redo_) u.modified = true;
    return true;
}

// ---------------------------------------------------------------- filter and sort
// Hides or shows a row; the rest of its tag stays.
void Workbook::HideRow(int s, int r, bool hide) {
    if (RowHidden(s, r) == hide) return;
    Row& w = MakeRow(s, r);
    size_t p;
    for (const char* q : {" hidden=\"1\"", " hidden=\"true\"", " hidden=\"0\"", " hidden=\"false\""}) while ((p = w.tag.find(q)) != std::string::npos) w.tag.erase(p, strlen(q));
    if (hide) w.tag += " hidden=\"1\"";
    w.hidden = hide;
    sheets[s].dirty = modified = true;
}

// The rows with a filter: of the table at a cell, or of the sheet. table is -1 for the sheet.
bool Workbook::FilterAt(int s, int r, int c, Area& a, int& table) const {
    for (size_t i = 0; i < sheets[s].tables.size(); ++i) if (sheets[s].tables[i].a.Has(r, c) && sheets[s].tables[i].header) {
        a = sheets[s].tables[i].a;
        if (sheets[s].tables[i].totals) --a.r2;
        table = (int)i;
        return true;
    }
    table = -1;
    XmlReader q(sheets[s].tail);
    XTok t;
    while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        if (Local(t.name) == "autoFilter") { auto v = Areas(W(t.Attr("ref"))); if (v.empty()) return false; a = v[0]; return true; }
        q.SkipElement(t);
    }
    return false;
}

// Changes the columns of the filter's XML: colId -> element, "" takes it out. all: no column stays.
void Workbook::WriteFilter(int s, int table, const Area& a, int colId, const std::string& el, bool all) {
    std::string xml, pre;
    Sheet& sh = sheets[s];
    if (table >= 0) { if (!ReadPart(sh.tables[table].part, xml)) return; } else xml = sh.tail;
    XmlReader q(xml);
    XTok t;
    size_t b = std::string::npos, e = 0, at = 0;
    static const std::set<std::string_view> before = {"sheetCalcPr", "sheetProtection", "protectedRanges", "scenarios"};
    pre = table >= 0 ? "" : sh.pre;
    while (q.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = Local(t.name);
        if (n == "table") { at = t.end; pre = Prefix(t.name); continue; }
        size_t tb = t.begin, te = q.SkipElement(t);
        if (n == "autoFilter") { b = tb; e = te; break; }
        if (table >= 0 || !before.count(n)) break;
        at = te;
    }
    std::map<int, std::string> cols;
    std::string tag = "<" + pre + "autoFilter ref=\"" + AreaText(a) + "\"";
    if (b != std::string::npos) {
        std::string old = xml.substr(b, e - b);
        XmlReader z(old);
        XTok k;
        while (z.Next(k)) {
            if (k.type != XTok::START) continue;
            if (Local(k.name) == "autoFilter") {
                tag = "<" + std::string(k.name);
                for (auto& x : k.attrs) tag += " " + std::string(x.name) + "=\"" + Quoted(x.value) + "\"";
                continue;
            }
            size_t kb = k.begin, ke = z.SkipElement(k);
            if (Local(k.name) == "filterColumn" && !all) cols[ToInt(k.Attr("colId"))] = old.substr(kb, ke - kb);
        }
    } else b = e = at;
    if (colId >= 0) { if (el.empty()) cols.erase(colId); else cols[colId] = el; }
    std::string out = tag;
    if (cols.empty()) out += "/>";
    else { out += ">"; for (auto& c : cols) out += c.second; out += "</" + pre + "autoFilter>"; }
    xml.replace(b, e - b, out);
    if (table >= 0) SetPart(sh.tables[table].part, xml); else { sh.tail = xml; sh.dirty = true; }
    modified = true;
}

static const char* const kFilterOps[] = {"", "notEqual", "", "greaterThan", "lessThan", "", ""};

std::wstring Workbook::Filter(int s, const Area& where, int c, FilterOp op, const std::wstring& value, int& shown) {
    Sheet& sh = sheets[s];
    if (sh.isProtected) return L"The sheet is protected, so its rows cannot be filtered.";
    Area a;
    int table;
    bool had = FilterAt(s, where.r1, where.c1, a, table);
    if (table < 0 && had && !(a.r1 == where.r1 && a.c1 == where.c1 && a.c2 == where.c2)) {
        if (!sh.filters.empty() || sh.tail.find("filterColumn") != std::string::npos)
            return L"The sheet has a filter on " + RangeName(a.r1, a.c1, a.r2, a.c2) + L" already. Show all rows there first.";
        had = false;
        size_t p = sh.tail.find("autoFilter");  // an unused one makes room
        if (p != std::string::npos) { size_t b = sh.tail.rfind('<', p); XmlReader q(sh.tail); XTok t; while (q.Next(t)) if (t.type == XTok::START) { size_t tb = t.begin, te = q.SkipElement(t); if (tb == b) { sh.tail.erase(b, te - b); break; } } }
    }
    if (!had) a = where;
    if (a.r2 < where.r2 && table < 0) a.r2 = where.r2;
    double num = 0;
    std::wstring f;
    bool isNum = false;
    if (op == FO_MORE || op == FO_LESS) {
        Value v = ParseEntry(value, f, date1904, 2026);
        if (v.t != V_NUM) return L"Type a number or a date to compare with.";
        num = v.n;
        isNum = true;
    }
    bool again = false;
    for (auto& k : sh.filters) again |= k.table == table && k.c == c;
    if (!again && sh.filters.empty()) {  // conditions that came with the file
        std::string xml = sh.tail;
        if (table >= 0) ReadPart(sh.tables[table].part, xml);
        if (xml.find("colId=\"" + std::to_string(c - a.c1) + "\"") != std::string::npos) return L"This column has a filter from Excel already. Show all rows first.";
    }
    auto fits = [&](const FilterCond& k, int r) {
        std::wstring t = Shown(s, r, k.c);
        CV v = Get(s, r, k.c);
        switch (k.op) {
        case FO_IS: return SameText(t, k.value);
        case FO_NOT: return !SameText(t, k.value);
        case FO_HAS: { std::wstring x = t, y = k.value; for (auto& ch : x) ch = (wchar_t)towlower(ch); for (auto& ch : y) ch = (wchar_t)towlower(ch); return x.find(y) != std::wstring::npos; }
        case FO_MORE: return v.t == V_NUM && v.n > k.num;
        case FO_LESS: return v.t == V_NUM && v.n < k.num;
        case FO_EMPTY: return t.empty();
        default: return !t.empty();
        }
    };
    FilterCond now{table, c, op, value, num};
    std::vector<FilterCond> old = sh.filters;
    if (again) {
        // the column's old condition goes: its rows come back unless another condition hides them
        std::vector<FilterCond> others;
        for (auto& k : old) if (k.table == table && k.c != c) others.push_back(k);
        for (int r = a.r1 + 1; r <= a.r2; ++r) if (RowHidden(s, r)) { bool ok = true; for (auto& k : others) ok &= fits(k, r); if (ok) HideRow(s, r, false); }
        sh.filters.erase(std::remove_if(sh.filters.begin(), sh.filters.end(), [&](const FilterCond& k) { return k.table == table && k.c == c; }), sh.filters.end());
    }
    shown = 0;
    for (int r = a.r1 + 1; r <= a.r2; ++r) {
        if (RowHidden(s, r)) continue;
        if (fits(now, r)) ++shown; else HideRow(s, r, true);
    }
    sh.filters.push_back(now);
    sh.filtered = true;
    std::string p = sh.pre;
    if (table >= 0) p = "";
    std::string el = "<" + p + "filterColumn colId=\"" + std::to_string(c - a.c1) + "\">", v = XmlEscapeW(value, true);
    if (op == FO_IS && value.empty()) op = FO_EMPTY;
    if (op == FO_IS) el += "<" + p + "filters><" + p + "filter val=\"" + v + "\"/></" + p + "filters>";
    else if (op == FO_EMPTY) el += "<" + p + "filters blank=\"1\"/>";
    else {
        std::string val = op == FO_HAS ? "*" + v + "*" : op == FO_FILLED ? " " : isNum ? Num(num) : v;
        std::string name = op == FO_FILLED ? "notEqual" : kFilterOps[op];
        el += "<" + p + "customFilters><" + p + "customFilter" + (name.empty() ? "" : " operator=\"" + name + "\"") + " val=\"" + val + "\"/></" + p + "customFilters>";
    }
    el += "</" + p + "filterColumn>";
    WriteFilter(s, table, a, c - a.c1, el, false);
    if (table < 0) {
        std::wstring to = QuoteSheet(sh.name) + L"!$" + ColName(a.c1) + L"$" + std::to_wstring(a.r1 + 1) + L":$" + ColName(a.c2) + L"$" + std::to_wstring(a.r2 + 1);
        NameInfo* n = nullptr;
        for (auto& x : names_) if (x.sheet == s && SameText(x.name, L"_xlnm._FilterDatabase")) n = &x;
        if (!n) { names_.push_back({L"_xlnm._FilterDatabase", L"", s, " name=\"_xlnm._FilterDatabase\" hidden=\"1\"", true}); n = &names_.back(); }
        n->text = to;
        wbChanged_ = true;
    }
    TouchSubtotals();
    return L"";
}

// Takes every filter of the sheet off and shows the rows that were hidden, by a filter or by hand.
std::wstring Workbook::ShowAllRows(int s, int& back) {
    back = 0;
    Sheet& sh = sheets[s];
    std::vector<int> rows;
    for (auto& r : sh.rows) if (r.second.hidden) rows.push_back(r.first);
    bool any = !rows.empty();
    Area a;
    int table;
    if (sh.isProtected && any) return L"The sheet is protected, so its rows cannot be shown.";
    if (sh.tail.find("filterColumn") != std::string::npos && FilterAt(s, kMaxRow - 1, kMaxCol - 1, a, table)) { WriteFilter(s, -1, a, -1, "", true); any = true; }
    for (size_t i = 0; i < sh.tables.size(); ++i) {
        std::string x;
        if (!ReadPart(sh.tables[i].part, x) || x.find("filterColumn") == std::string::npos) continue;
        a = sh.tables[i].a;
        if (sh.tables[i].totals) --a.r2;
        WriteFilter(s, (int)i, a, -1, "", true);
        any = true;
    }
    if (!any) return L"No rows are hidden.";
    for (int r : rows) { HideRow(s, r, false); ++back; }
    sh.filters.clear();
    TouchSubtotals();
    return L"";
}

void Workbook::TouchSubtotals() {
    for (int s = 0; s < (int)sheets.size(); ++s)
        for (auto& r : sheets[s].rows) for (auto& c : r.second.cells)
            if (c.second.f && (c.second.f->text.find(L"SUBTOTAL(") != std::wstring::npos)) touched_.insert(Key(s, r.first, c.first));
}

// The filled cells around a cell, up to an empty row and column on each side. In a table: the table.
Area Workbook::Region(int s, int r, int c) const {
    Area a;
    int table;
    if (FilterAt(s, r, c, a, table) && table >= 0) return a;
    int rows, cols;
    Extent(s, rows, cols);
    auto any = [&](int r1, int c1, int r2, int c2) { bool f = false; if (r1 >= 0 && c1 >= 0) Each(Ref{s, r1, c1, r2, c2}, [&](int, int, const CV&) { f = true; }); return f; };
    a = {r, c, r, c};
    for (bool more = true; more;) {
        more = false;
        if (a.r1 > 0 && any(a.r1 - 1, a.c1, a.r1 - 1, a.c2)) { --a.r1; more = true; }
        if (a.r2 + 1 < rows && any(a.r2 + 1, a.c1, a.r2 + 1, a.c2)) { ++a.r2; more = true; }
        if (a.c1 > 0 && any(a.r1, a.c1 - 1, a.r2, a.c1 - 1)) { --a.c1; more = true; }
        if (a.c2 + 1 < cols && any(a.r1, a.c2 + 1, a.r2, a.c2 + 1)) { ++a.c2; more = true; }
    }
    return a;
}

std::wstring Workbook::Sort(int s, const Area& a, int c, bool down, const std::function<int(const std::wstring&, const std::wstring&)>& compare) {
    std::wstring no = MayChange(s, a);
    if (!no.empty()) return no;
    for (auto& m : sheets[s].merges) if (m.Meets(a)) return L"There are merged cells here, " + RangeName(m.r1, m.c1, m.r2, m.c2) + L". Split them first.";
    for (auto& k : sheets[s].comments) if (a.Has(k.first.first, k.first.second)) return Addr(k.first.first, k.first.second) + L" has a comment, and Accessible Office cannot move comments with their rows. Sort in Excel.";
    for (int r = a.r1; r <= a.r2; ++r) if (RowHidden(s, r)) return L"Some rows are hidden. Show all rows first.";
    if ((double)(a.r2 - a.r1 + 1) * (a.c2 - a.c1 + 1) > 2000000) return L"That is too many cells at once.";
    struct K { int r, rank; double n; std::wstring t; };
    std::vector<K> k;
    for (int r = a.r1; r <= a.r2; ++r) {  // numbers, texts, FALSE and TRUE, errors; empty cells are always last
        Value v = ValueOf(s, r, c);
        k.push_back({r, v.t == V_NUM ? 0 : v.t == V_STR ? 1 : v.t == V_BOOL ? 2 : v.t == V_ERR ? 3 : 4, v.n, v.t == V_STR ? v.s : L""});
    }
    std::stable_sort(k.begin(), k.end(), [&](const K& x, const K& y) {
        if (x.rank == 4 || y.rank == 4) return x.rank < y.rank;
        int d = x.rank != y.rank ? x.rank - y.rank : x.rank == 1 ? compare(x.t, y.t) : x.rank == 3 ? 0 : x.n < y.n ? -1 : x.n > y.n ? 1 : 0;
        return down ? d > 0 : d < 0;
    });
    std::vector<std::vector<std::pair<bool, Cell>>> old(k.size());
    for (size_t i = 0; i < k.size(); ++i) for (int x = a.c1; x <= a.c2; ++x) { const Cell* p = At(s, a.r1 + (int)i, x); old[i].push_back({p != nullptr, p ? *p : Cell()}); }
    for (size_t i = 0; i < k.size(); ++i) {
        int to = a.r1 + (int)i, from = k[i].r;
        if (to == from) continue;
        for (int x = a.c1; x <= a.c2; ++x) {
            auto& o = old[from - a.r1][x - a.c1];
            if (!o.first && !At(s, to, x)) continue;
            no = Put(s, to, x, o.second, from, x, true);
            if (!no.empty()) return no;
        }
    }
    // links go with their cells
    std::map<int, int> to;
    for (size_t i = 0; i < k.size(); ++i) to[k[i].r] = a.r1 + (int)i;
    auto moved = [&](const Area& l) { return l.One() && a.Has(l.r1, l.c1) && to[l.r1] != l.r1; };
    Patch p(sheets[s].tail);
    XmlReader q(sheets[s].tail);
    XTok t;
    bool any = false;
    while (q.Next(t)) {
        if (t.type != XTok::START || Local(t.name) != "hyperlink") continue;
        auto l = Areas(W(t.Attr("ref")));
        if (l.size() != 1 || !moved(l[0])) continue;
        std::string ref = WideToUtf8(Addr(to[l[0].r1], l[0].c1));
        p.Put(t.begin, t.end, WithAttr(t, "ref", &ref));
        any = true;
    }
    if (any) {
        sheets[s].tail = p.Done();
        for (auto& l : sheets[s].links) if (moved(l.a)) l.a.r1 = l.a.r2 = to[l.a.r1];
    }
    return L"";
}

}  // namespace xl
