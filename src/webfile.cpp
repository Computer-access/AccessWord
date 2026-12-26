// Files that call themselves .xls or .doc and are web pages or XML inside: many offices and programs make them.
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>

#include "oldfile.h"
#include "xml.h"

namespace old {
namespace {
std::string Low(std::string s) { for (auto& c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
std::string AsUtf8(const std::string& d) {
    if (d.compare(0, 2, "\xFF\xFE") == 0) return From16(Bytes(d), 2, (d.size() - 2) / 2);
    if (d.size() > 4 && d[1] == 0 && d[3] == 0) return From16(Bytes(d), 0, d.size() / 2);
    size_t from = d.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
    std::string head = Low(d.substr(0, 3000));
    bool good = true;                                      // is it UTF-8 as a whole?
    for (size_t i = from; i < d.size() && good;) {
        unsigned char c = d[i];
        int n = c < 0x80 ? 0 : c >= 0xC2 && c < 0xE0 ? 1 : c >= 0xE0 && c < 0xF0 ? 2 : c >= 0xF0 && c < 0xF5 ? 3 : -1;
        if (n < 0) good = false;
        for (++i; n > 0; --n, ++i) if (i >= d.size() || (d[i] & 0xC0) != 0x80) { good = false; break; }
    }
    if (good) return d.substr(from);
    return FromCode(d.substr(from), head.find("1251") != std::string::npos ? 1251 : 1252);
}
std::string Entities(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '&') { o += s[i]; continue; }
        size_t e = s.find(';', i);
        if (e == std::string::npos || e - i > 10) { o += '&'; continue; }
        std::string n = s.substr(i + 1, e - i - 1);
        static const std::map<std::string, uint32_t> k = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}, {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE}, {"deg", 0xB0}, {"plusmn", 0xB1}, {"pound", 0xA3}, {"euro", 0x20AC}, {"ndash", 0x2013}, {"mdash", 0x2014}, {"lsquo", 0x2018}, {"rsquo", 0x2019}, {"ldquo", 0x201C}, {"rdquo", 0x201D}, {"bull", 0x2022}, {"hellip", 0x2026}, {"times", 0xD7}, {"middot", 0xB7}};
        uint32_t c = 0;
        if (n[0] == '#') c = n.size() > 1 && (n[1] == 'x' || n[1] == 'X') ? (uint32_t)strtoul(n.c_str() + 2, nullptr, 16) : (uint32_t)strtoul(n.c_str() + 1, nullptr, 10);
        else { auto f = k.find(n); if (f != k.end()) c = f->second; }
        if (!c || c > 0x10FFFF) { o += '&'; continue; }
        Utf8(o, c);
        i = e;
    }
    return o;
}
std::string Tidy(const std::string& s) {                   // spaces as a web page shows them; \n stays
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = s[i];
        if (c == 0xC2 && i + 1 < s.size() && (unsigned char)s[i + 1] == 0xA0) { c = ' '; ++i; }
        if (c == '\t' || c == '\r') c = ' ';
        if (c == '\n') { while (!o.empty() && o.back() == ' ') o.pop_back(); o += '\n'; }
        else if (c == ' ') { if (!o.empty() && o.back() != ' ' && o.back() != '\n') o += ' '; }
        else o += (char)c;
    }
    while (!o.empty() && (o.back() == ' ' || o.back() == '\n')) o.pop_back();
    size_t b = o.find_first_not_of(" \n");
    return b == std::string::npos ? "" : o.substr(b);
}
struct Tag { std::string name; bool close = false; std::string raw; };
// goes through a web page: text(words) and tag(tag) are called in their order
template <class T, class G> void Walk(const std::string& s, T text, G tag) {
    std::string hold;
    for (size_t i = 0; i < s.size();) {
        if (s[i] != '<') { size_t e = s.find('<', i); if (e == std::string::npos) e = s.size(); text(s.substr(i, e - i)); i = e; continue; }
        if (s.compare(i, 4, "<!--") == 0) { size_t e = s.find("-->", i); i = e == std::string::npos ? s.size() : e + 3; continue; }
        size_t e = i + 1;
        char q = 0;
        for (; e < s.size() && (q || s[e] != '>'); ++e) { if (q) { if (s[e] == q) q = 0; } else if ((s[e] == '"' || s[e] == '\'') && s[e - 1] == '=') q = s[e]; }
        Tag t;
        size_t p = i + 1;
        if (p < s.size() && s[p] == '/') { t.close = true; ++p; }
        while (p < e && (isalnum((unsigned char)s[p]) || s[p] == ':')) t.name += s[p++];
        t.name = Low(t.name);
        t.raw = s.substr(i, e - i);
        i = e < s.size() ? e + 1 : s.size();
        if (!t.close && (t.name == "script" || t.name == "style" || t.name == "title")) { std::string end = "</" + t.name; size_t k = i; while (k < s.size() && Low(s.substr(k, end.size())) != end) { k = s.find('<', k + 1); if (k == std::string::npos) k = s.size(); } i = k; continue; }
        tag(t);
    }
}
int Attr(const std::string& raw, const char* name) {
    std::string l = Low(raw);
    size_t p = l.find(std::string(" ") + name + "=");
    if (p == std::string::npos) return 1;
    p += strlen(name) + 2;
    while (p < l.size() && (l[p] == '"' || l[p] == '\'' || l[p] == ' ')) ++p;
    return std::max(1, std::min(1000, atoi(l.c_str() + p)));
}
struct Sheet { std::string name, rows; std::vector<std::string> merges; int r = 0; };
std::string Name(int r, int c) { std::string s; for (++c; c > 0; c = (c - 1) / 26) s.insert(s.begin(), (char)('A' + (c - 1) % 26)); return s + N(r + 1); }
bool Number(const std::string& t, double& v) {  // only what is surely meant as one: 0012 and long numbers of cards stay texts
    if (t.empty() || t.size() > 16) return false;
    size_t i = t[0] == '-' ? 1 : 0, digits = 0, dots = 0;
    if (i < t.size() - 1 && t[i] == '0' && t[i + 1] != '.') return false;
    for (size_t k = i; k < t.size(); ++k) { if (t[k] >= '0' && t[k] <= '9') ++digits; else if (t[k] == '.') ++dots; else return false; }
    if (!digits || digits > 15 || dots > 1 || t.back() == '.' || t[i] == '.') return false;
    v = strtod(t.c_str(), nullptr);
    return true;
}
std::string Cell(int r, int c, const std::string& t, bool head) {
    if (t.empty()) return "";
    double v;
    std::string s = head ? " s=\"1\"" : "";
    if (Number(t, v)) return "<c r=\"" + Name(r, c) + "\"" + s + "><v>" + Real(v) + "</v></c>";
    return "<c r=\"" + Name(r, c) + "\"" + s + " t=\"inlineStr\"><is><t xml:space=\"preserve\">" + Esc(t.size() > 32767 ? t.substr(0, 32000) : t) + "</t></is></c>";
}
void Finish(std::vector<Sheet>& v, Result& r) {
    const char* head = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
    const std::string rel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships", main = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
    std::string types, sheets, rels;
    std::set<std::string> used;
    for (size_t i = 0; i < v.size(); ++i) {
        std::string n = Clean(v[i].name), m;
        for (auto& c : n) if (strchr("\\/?*[]:", c)) c = ' ';
        if (n.empty()) n = "Sheet" + N(i + 1);
        while (To16(n).size() > 62) { while ((n.back() & 0xC0) == 0x80) n.pop_back(); n.pop_back(); }
        while (!used.insert(Low(n)).second) n = "Sheet" + N(i + 1) + "_" + N(used.size());
        for (auto& x : v[i].merges) m += "<mergeCell ref=\"" + x + "\"/>";
        r.Add("xl/worksheets/sheet" + N(i + 1) + ".xml", std::string(head) + "<worksheet xmlns=\"" + main + "\"><sheetData>" + v[i].rows + "</sheetData>" + (m.empty() ? "" : "<mergeCells>" + m + "</mergeCells>") + "</worksheet>");
        types += "<Override PartName=\"/xl/worksheets/sheet" + N(i + 1) + ".xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>";
        sheets += "<sheet name=\"" + Esc(n) + "\" sheetId=\"" + N(i + 1) + "\" r:id=\"rId" + N(i + 2) + "\"/>";
        rels += "<Relationship Id=\"rId" + N(i + 2) + "\" Type=\"" + rel + "/worksheet\" Target=\"worksheets/sheet" + N(i + 1) + ".xml\"/>";
    }
    r.Add("[Content_Types].xml", std::string(head) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>" + types + "</Types>");
    r.Add("_rels/.rels", std::string(head) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + rel + "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
    r.Add("xl/workbook.xml", std::string(head) + "<workbook xmlns=\"" + main + "\" xmlns:r=\"" + rel + "\"><sheets>" + sheets + "</sheets></workbook>");
    r.Add("xl/_rels/workbook.xml.rels", std::string(head) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + rel + "/styles\" Target=\"styles.xml\"/>" + rels + "</Relationships>");
    r.Add("xl/styles.xml", std::string(head) + "<styleSheet xmlns=\"" + main + "\"><fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts><fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills><borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs><cellXfs count=\"3\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/><xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/><xf numFmtId=\"14\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/></cellXfs></styleSheet>");
}
double Day(const std::string& t) {  // 2026-12-26T00:00:00.000 as Excel counts days
    int y = 0, m = 0, d = 0, h = 0, n = 0;
    double s = 0;
    if (sscanf(t.c_str(), "%d-%d-%dT%d:%d:%lf", &y, &m, &d, &h, &n, &s) < 3 || y < 1900 || y > 9999) return -1;
    int a = (14 - m) / 12, yy = y + 4800 - a, mm = m + 12 * a - 3;
    long j = d + (153 * mm + 2) / 5 + 365L * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
    double v = (double)(j - 2415019);
    if (v <= 60) v -= 1;
    return v + (h * 3600 + n * 60 + s) / 86400;
}
bool Xml2003(const std::string& s, Result& r) {
    std::vector<Sheet> v;
    XmlReader x(s);
    XTok t;
    int row = -1, col = -1, across = 0, down = 0;
    bool data = false, formulas = false;
    std::string type, text, line;
    auto name = [](std::string_view n) { size_t c = n.find(':'); return std::string(c == std::string_view::npos ? n : n.substr(c + 1)); };
    auto at = [&](const char* a) { std::string q = XmlUnescape(t.Attr((std::string("ss:") + a).c_str())); return q; };
    while (x.Next(t)) {
        if (t.type == XTok::TEXT) { if (data) text += XmlUnescape(t.text); continue; }
        std::string n = name(t.name);
        if (t.type == XTok::START) {
            if (n == "Worksheet") { v.emplace_back(); v.back().name = at("Name"); row = -1; }
            else if (v.empty()) continue;
            else if (n == "Row") { std::string i = at("Index"); row = i.empty() ? row + 1 : std::max(row + 1, atoi(i.c_str()) - 1); col = -1; line.clear(); }
            else if (n == "Cell") {
                std::string i = at("Index"), a = at("MergeAcross"), d = at("MergeDown");
                col = i.empty() ? col + 1 : std::max(col + 1, atoi(i.c_str()) - 1);
                across = std::max(0, atoi(a.c_str())); down = std::max(0, atoi(d.c_str()));
                if (!at("Formula").empty()) formulas = true;
                if (across || down) v.back().merges.push_back(Name(row, col) + ":" + Name(row + down, col + across));
                if (t.selfClose) col += across;
            } else if (n == "Data") { data = !t.selfClose; type = at("Type"); text.clear(); }
        } else if (t.type == XTok::END) {
            if (v.empty()) continue;
            if (n == "Data") {
                data = false;
                if (row < 0 || row >= 1048576 || col < 0 || col >= 16384) continue;
                if (type == "Number") line += "<c r=\"" + Name(row, col) + "\"><v>" + Real(strtod(text.c_str(), nullptr)) + "</v></c>";
                else if (type == "Boolean") line += "<c r=\"" + Name(row, col) + "\" t=\"b\"><v>" + (text == "1" ? "1" : "0") + "</v></c>";
                else if (type == "DateTime" && Day(text) >= 0) line += "<c r=\"" + Name(row, col) + "\" s=\"2\"><v>" + Real(Day(text)) + "</v></c>";
                else if (!text.empty()) line += "<c r=\"" + Name(row, col) + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">" + Esc(text) + "</t></is></c>";
            } else if (n == "Cell") col += across, across = 0;
            else if (n == "Row") { if (!line.empty() && row < 1048576) v.back().rows += "<row r=\"" + N(row + 1) + "\">" + line + "</row>"; line.clear(); }
        }
    }
    if (v.empty()) { r.error = "No table could be found in it."; return false; }
    if (formulas) r.Lose("formulas (their last results stay)");
    r.Lose("colors, fonts and widths");
    Finish(v, r);
    return true;
}
}  // namespace

bool FromWeb(const std::string& data, Result& r) {
    std::string s = AsUtf8(data);
    if (s.find("urn:schemas-microsoft-com:office:spreadsheet") != std::string::npos && s.find("<Workbook") != std::string::npos) return Xml2003(s, r);
    // all tables of the page under each other, with the words between them
    Sheet sh;
    std::string words, line, before;
    std::map<int, std::pair<int, int>> down;               // column: rows still covered from above, and how wide
    int depth = 0, col = 0, wide = 1, high = 1;
    bool cell = false, head = false, row = false;
    auto put = [&](const std::string& l) { if (!l.empty() && sh.r < 1048576) sh.rows += "<row r=\"" + N(sh.r + 1) + "\">" + l + "</row>"; ++sh.r; };
    auto endCell = [&]() {
        if (!cell) return;
        cell = false;
        if (col < 16384) line += Cell(sh.r, col, Tidy(Entities(words)), head);
        if (wide > 1 || high > 1) sh.merges.push_back(Name(sh.r, col) + ":" + Name(sh.r + high - 1, col + wide - 1));
        if (high > 1) for (int i = 0; i < wide; ++i) down[col + i] = {high, 1};
        col += wide;
        words.clear();
    };
    auto endRow = [&]() { endCell(); if (!row) return; row = false; put(line); line.clear(); for (auto i = down.begin(); i != down.end();) { if (--i->second.first <= 0) i = down.erase(i); else ++i; } };
    auto loose = [&]() { std::string t = Tidy(Entities(words)); words.clear(); if (!t.empty()) { size_t a = 0; while (a <= t.size()) { size_t e = t.find('\n', a); if (e == std::string::npos) e = t.size(); if (e > a) put(Cell(sh.r, 0, t.substr(a, e - a), false)); a = e + 1; } } };
    bool table = false;
    Walk(s, [&](const std::string& t) { std::string u = t; for (auto& c : u) if (c == '\n' || c == '\r') c = ' '; if (cell || !depth) words += u; }, [&](const Tag& t) {
        if (t.name == "table") {
            if (!t.close) { if (!depth) loose(); ++depth; table = true; if (depth > 1 && cell) words += ' '; }
            else if (depth) { if (depth == 1) { endRow(); down.clear(); } --depth; }
        } else if (depth > 1) { if (t.name == "tr" || t.name == "td" || t.name == "br") words += ' '; }
        else if (t.name == "tr") { endRow(); if (!t.close && depth) { row = true; col = 0; line.clear(); } }
        else if (t.name == "td" || t.name == "th") {
            endCell();
            if (t.close || !depth) return;
            if (!row) { row = true; col = 0; line.clear(); }
            while (down.count(col)) ++col;
            cell = true; head = t.name == "th";
            wide = Attr(t.raw, "colspan"); high = Attr(t.raw, "rowspan");
            words.clear();
        } else if (t.name == "br" || ((t.name == "p" || t.name == "div" || t.name == "li" || (t.name.size() == 2 && t.name[0] == 'h')) && t.close)) words += '\n';
    });
    endRow();
    loose();
    if (!table) { r.error = "No table could be found in it."; return false; }
    r.Lose("colors, fonts and widths");
    std::vector<Sheet> v{sh};
    Finish(v, r);
    return true;
}
std::string WebText(const std::string& data) {
    std::string s = AsUtf8(data), o;
    Walk(s, [&](const std::string& t) { std::string u = t; for (auto& c : u) if (c == '\n' || c == '\r') c = ' '; o += u; }, [&](const Tag& t) {
        if (t.name == "br" || ((t.name == "p" || t.name == "div" || t.name == "li" || t.name == "tr" || (t.name.size() == 2 && t.name[0] == 'h')) && t.close)) o += '\n';
        else if ((t.name == "td" || t.name == "th") && t.close) o += "\x01";
    });
    o = Tidy(Entities(o));
    for (auto& c : o) if (c == '\x01') c = '\t';
    return o;
}

}  // namespace old
