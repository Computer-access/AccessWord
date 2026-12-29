// .docx reading and writing. Paragraphs and tables keep their original XML until they are
// edited; edited ones are written again from the model.
#include "docx.h"
#include "files.h"

#include <windows.h>
#include <algorithm>
#include <climits>
#include <cstdio>
#include <functional>

#include "chart.h"
#include "oldfile.h"
#include "oldopen.h"
#include "table.h"
#include "render.h"
#include "xml.h"

namespace {

const char* kNsW = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
const char* kNsR = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
const char* kNsWP = "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing";
const std::string kRelType = "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
const char* kXmlHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";

// ---------------------------------------------------------------- package helpers
std::string PartDir(const std::string& part) {
    size_t p = part.rfind('/');
    return p == std::string::npos ? std::string() : part.substr(0, p + 1);
}

std::string RelsOf(const std::string& part) {
    size_t p = part.rfind('/');
    std::string dir = p == std::string::npos ? std::string() : part.substr(0, p + 1);
    std::string file = p == std::string::npos ? part : part.substr(p + 1);
    return dir + "_rels/" + file + ".rels";
}

std::string Resolve(const std::string& dir, const std::string& target) {
    if (!target.empty() && target[0] == '/') return target.substr(1);
    std::string path = dir + target;
    std::vector<std::string> parts;
    size_t s = 0;
    while (s <= path.size()) {
        size_t e = path.find('/', s);
        if (e == std::string::npos) e = path.size();
        std::string seg = path.substr(s, e - s);
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!seg.empty() && seg != ".") parts.push_back(seg);
        s = e + 1;
    }
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) { if (i) out += '/'; out += parts[i]; }
    return out;
}

struct Rel { std::string id, type, target; bool external = false; };

std::vector<Rel> ParseRels(const std::string& xml) {
    std::vector<Rel> out;
    XmlReader r(xml);
    XTok t;
    while (r.Next(t)) {
        if (t.type == XTok::START && t.name == "Relationship") {
            Rel rel;
            rel.id = XmlUnescape(t.Attr("Id"));
            rel.type = XmlUnescape(t.Attr("Type"));
            rel.target = XmlUnescape(t.Attr("Target"));
            rel.external = t.Attr("TargetMode") == "External";
            out.push_back(rel);
        }
    }
    return out;
}

bool EndsWith(const std::string& s, const std::string& e) {
    return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
    if (from.empty()) return;
    size_t p = 0;
    while ((p = s.find(from, p)) != std::string::npos) { s.replace(p, from.size(), to); p += to.size(); }
}

// Top level elements of a sequence of XML elements: (qualified name, xml).
std::vector<std::pair<std::string, std::string>> SplitSeq(std::string_view xml) {
    std::vector<std::pair<std::string, std::string>> out;
    XmlReader r(xml.data(), xml.size());
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string name(t.name);
        size_t b = t.begin;
        size_t e = r.SkipElement(t);
        out.emplace_back(name, std::string(xml.substr(b, e - b)));
    }
    return out;
}

// Children of one element; startTag receives its start tag (never self-closing).
std::vector<std::pair<std::string, std::string>> SplitElement(const std::string& xml, std::string& startTag) {
    XmlReader r(xml);
    XTok t;
    while (r.Next(t) && t.type != XTok::START) {}
    if (t.type != XTok::START) { startTag.clear(); return {}; }
    if (t.selfClose) {
        std::string s = xml.substr(t.begin, t.end - t.begin);
        size_t slash = s.rfind('/');
        startTag = s.substr(0, slash) + ">";
        return {};
    }
    startTag = xml.substr(t.begin, t.end - t.begin);
    size_t inner = t.end;
    size_t close = xml.rfind("</");
    if (close == std::string::npos || close < inner) close = xml.size();
    return SplitSeq(std::string_view(xml).substr(inner, close - inner));
}

std::string AttrOf(const std::string& elementXml, const char* name) {
    XmlReader r(elementXml);
    XTok t;
    if (r.Next(t) && t.type == XTok::START) return XmlUnescape(t.Attr(name));
    return {};
}

// ---------------------------------------------------------------- reading
struct Ctx {
    Document& d;
    const std::string& src;
    XmlReader r;
    std::map<int, int>* noteIndex;  // [2]
    const std::map<std::string, std::string>* rels;
    int rendered = 0;
    struct Field {
        bool result = false;      // or still in the code of the field
        std::wstring code;        // then where a HYPERLINK leads
        std::string raw;          // the code as it is in the file, for a field that is not a link
    };
    std::vector<Field> fields;
    std::string wrap;             // the w:ins that is open
    std::map<std::string, std::shared_ptr<const RunMore>> mores;
    uint8_t under = 0;        // the letter formats that the style of the paragraph gives
    Ctx(Document& doc, const std::string& s, std::map<int, int>* ni, const std::map<std::string, std::string>* rl)
        : d(doc), src(s), r(s), noteIndex(ni), rels(rl) {}
};

void AppendRun(Para& p, Run r) {
    if (r.kind == RK_TEXT && r.text.empty()) return;
    if (r.kind == RK_TEXT && !p.runs.empty() && p.runs.back().kind == RK_TEXT && SameFormat(p.runs.back(), r)) {
        p.runs.back().text += r.text;
        return;
    }
    p.runs.push_back(std::move(r));
}

// HYPERLINK "address" \l "place", as older files write a link
std::wstring FieldLink(const std::wstring& code) {
    size_t p = code.find_first_not_of(L" \t");
    if (p == std::wstring::npos || _wcsnicmp(code.c_str() + p, L"HYPERLINK", 9) != 0) return L"";
    p += 9;
    std::wstring url, place;
    bool local = false;
    while (p < code.size()) {
        if (code[p] == L' ' || code[p] == L'\t') { ++p; continue; }
        if (code[p] == L'\\' && p + 1 < code.size() && code[p + 1] != L'"') { local = code[p + 1] == L'l' || code[p + 1] == L'L'; p += 2; continue; }
        std::wstring v;
        if (code[p] == L'"') { size_t e = code.find(L'"', p + 1); if (e == std::wstring::npos) e = code.size(); v = code.substr(p + 1, e - p - 1); p = e + 1; }
        else { size_t e = code.find(L' ', p); if (e == std::wstring::npos) e = code.size(); v = code.substr(p, e - p); p = e; }
        if (local) place = v; else if (url.empty()) url = v;
        local = false;
    }
    if (url.empty()) return place.empty() ? L"" : L"#" + place;
    return place.empty() ? url : url + L"#" + place;
}

void Mark(Para& p, const std::string& xml) {
    int at = UnitsOf(p.runs);
    p.marks.push_back({at, xml});
}

void ParseRPr(Ctx& c, const XTok& start, Run& r) {
    if (start.selfClose) return;
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END && t.name == "w:rPr") return;
        if (t.type != XTok::START) continue;
        std::string_view n = t.name, v = t.Attr("w:val");
        bool on = v.empty() || !(v == "0" || v == "false" || v == "off" || v == "none");
        auto set = [&](uint8_t f) { if (on) r.flags |= f; else r.flags &= (uint8_t)~f; };
        if (n == "w:rStyle") {
            auto s = c.d.styleLook.find(XmlUnescape(v));
            if (s != c.d.styleLook.end() && s->second.character) {
                uint8_t on = s->second.on;
                if (!r.link.empty()) on &= (uint8_t)~RF_UNDERLINE;  // every link is shown underlined
                const uint8_t both = RF_BOLD | RF_ITALIC | RF_STRIKE;  // in the paragraph's style and in this one: neither
                r.flags = (uint8_t)((r.flags ^ (on & both)) | (on & ~both));
            }
        } else if (n == "w:b") set(RF_BOLD);
        else if (n == "w:i") set(RF_ITALIC);
        else if (n == "w:u") set(RF_UNDERLINE);
        else if (n == "w:strike" || n == "w:dstrike") set(RF_STRIKE);
        else if (n == "w:vertAlign") {
            r.flags &= (uint8_t)~(RF_SUPER | RF_SUB);
            if (v == "superscript") r.flags |= RF_SUPER;
            else if (v == "subscript") r.flags |= RF_SUB;
        } else if (n == "w:sz") r.halfPts = (uint16_t)ToInt(v, 0);
        else if (n == "w:rFonts") {
            std::string_view f = t.Attr("w:ascii");
            if (f.empty()) f = t.Attr("w:hAnsi");
            if (f.empty()) f = t.Attr("w:cs");
            if (!f.empty()) {
                std::wstring name = Utf8ToWide(XmlUnescape(f));
                r.font = _wcsicmp(name.c_str(), c.d.displayFont.c_str()) == 0 ? -1 : (int16_t)c.d.FontIndex(name);
            }
        } else if (n == "w:color") {
            if (v.size() == 6 && v != "auto") r.color = (uint32_t)strtoul(std::string(v).c_str(), nullptr, 16);
        }
        if (!t.selfClose) c.r.SkipElement(t);
    }
}

void ClassifyObject(Ctx& c, const std::string& xml, Obj& o) {
    XmlReader r(xml);
    XTok t;
    bool chart = false, pic = false, box = false, math = false;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        std::string_view n = t.name;
        if (n == "c:chart") {
            chart = true;
            o.rid = XmlUnescape(t.Attr("r:id"));
        } else if (n == "pic:pic" || n == "v:imagedata" || n == "wpg:wgp") pic = true;
        else if (n == "wps:txbx" || n == "v:textbox") box = true;
        else if (n == "m:oMath") math = true;
        else if (n == "wp:docPr" && o.alt.empty()) {
            o.alt = Utf8ToWide(XmlUnescape(t.Attr("descr")));
            if (o.alt.empty()) o.alt = Utf8ToWide(XmlUnescape(t.Attr("title")));
        } else if (n == "v:shape" && o.alt.empty()) o.alt = Utf8ToWide(XmlUnescape(t.Attr("alt")));
    }
    if (chart) {
        o.kind = OK_CHART;
        auto it = c.rels->find(o.rid);
        if (it != c.rels->end()) o.chartPart = it->second;
    } else if (box) {
        o.kind = OK_TEXTBOX;
        o.text = CollectText(xml, "w:t");
    } else if (pic) o.kind = OK_PICTURE;
    else if (math) { o.kind = OK_EQUATION; o.text = CollectText(xml, "m:t"); }
    else o.kind = OK_OTHER;
}

void AddObjRun(Ctx& c, Para& p, Obj o) {
    c.d.objs.push_back(std::move(o));
    Run r;
    r.kind = RK_OBJECT;
    r.ref = (int)c.d.objs.size() - 1;
    p.runs.push_back(r);
}

void ParseRun(Ctx& c, const XTok& start, Para& p, const std::wstring& link, bool& sawText) {
    if (start.selfClose) return;
    Run base;
    base.link = link;
    base.flags = c.under;
    std::wstring text;
    std::string rpr;
    bool hasObj = false;
    Obj obj;
    auto inCode = [&]() { for (auto& f : c.fields) if (!f.result) return true; return false; };
    // a part of a field: kept as it is, unless the field is a link, which is written as one
    auto part = [&](const XTok& t, size_t e) { return "<w:r>" + (rpr.empty() ? "" : "<w:rPr>" + rpr + "</w:rPr>") + c.src.substr(t.begin, e - t.begin) + "</w:r>"; };
    auto keepPart = [&](const std::string& x) {
        for (size_t i = c.fields.size(); i-- > 0;) if (!c.fields[i].result) { c.fields[i].raw += x; return; }
        Mark(p, x);
    };
    auto flush = [&]() {
        if (text.empty()) return;
        if (inCode()) { text.clear(); return; }
        Run r = base;
        for (size_t i = c.fields.size(); i-- > 0 && r.link.empty();) r.link = c.fields[i].code;
        r.text = text;
        if (!rpr.empty() || !c.wrap.empty()) {
            auto& m = c.mores[c.wrap + rpr];
            if (!m) m = std::make_shared<RunMore>(RunMore{rpr, c.wrap});
            r.more = m;
        }
        AppendRun(p, r);
        text.clear();
        sawText = true;
    };
    auto atStart = [&]() { return !sawText && text.empty() && !p.HasContent(); };
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END) { if (t.name == "w:r") break; continue; }
        if (t.type != XTok::START) continue;
        std::string_view n = t.name;
        if (n == "w:rPr") {
            size_t from = t.end;
            bool any = !t.selfClose;
            ParseRPr(c, t, base);
            if (any) rpr = c.src.substr(from, c.src.rfind("</", c.r.Pos() - 1) - from);
            continue;
        }
        if (n == "w:t") {
            if (t.selfClose) continue;
            XTok x;
            while (c.r.Next(x)) {
                if (x.type == XTok::TEXT) text += Utf8ToWide(XmlUnescape(x.text));
                else if (x.type == XTok::END) break;
            }
            continue;
        }
        if (n == "w:tab") { text += L'\t'; c.r.SkipElement(t); continue; }
        if (n == "w:br") {
            std::string_view ty = t.Attr("w:type");
            if (ty == "page") {
                bool first = atStart();
                flush();
                if (first) p.brBefore = true; else p.brAfter = true;
            } else text += L'\v';
            c.r.SkipElement(t);
            continue;
        }
        if (n == "w:cr") { text += L'\v'; c.r.SkipElement(t); continue; }
        if (n == "w:noBreakHyphen") { text += L'-'; c.r.SkipElement(t); continue; }
        if (n == "w:sym") {
            unsigned long ch = strtoul(std::string(t.Attr("w:char")).c_str(), nullptr, 16);
            uint32_t sign = old::SignOf(XmlUnescape(t.Attr("w:font")), (uint32_t)ch);  // as a sign that is read, not a letter
            if (!sign) sign = ch >= 0xF000 && ch <= 0xF0FF ? ch - 0xF000 : ch;
            if (sign) text += (wchar_t)sign;
            c.r.SkipElement(t);
            continue;
        }
        if (n == "w:lastRenderedPageBreak") {
            if (atStart()) p.rbAtStart = true; else p.rbInside++;
            c.rendered++;
            c.r.SkipElement(t);
            continue;
        }
        if (n == "w:footnoteReference" || n == "w:endnoteReference") {
            flush();
            int kind = n == "w:endnoteReference" ? 1 : 0;
            int id = ToInt(t.Attr("w:id"), INT_MIN);
            auto it = c.noteIndex[kind].find(id);
            if (it != c.noteIndex[kind].end()) {
                Run r;
                r.kind = RK_NOTE;
                r.ref = it->second;
                p.runs.push_back(r);
                sawText = true;
            }
            c.r.SkipElement(t);
            continue;
        }
        if (n == "w:commentReference" && !hasObj) {
            hasObj = true;
            obj.kind = OK_COMMENT;
            obj.comment = ToInt(t.Attr("w:id"), -1);
            c.r.SkipElement(t);
            continue;
        }
        if (n == "w:drawing" || n == "w:pict" || n == "w:object" || n == "mc:AlternateContent") {
            size_t e = c.r.SkipElement(t);
            if (!hasObj) {
                hasObj = true;
                ClassifyObject(c, c.src.substr(t.begin, e - t.begin), obj);
            }
            continue;
        }
        if (n == "w:fldChar") {
            std::string ty(t.Attr("w:fldCharType"));
            flush();
            size_t e = c.r.SkipElement(t);
            std::string x = part(t, e);
            if (ty == "begin") { c.fields.emplace_back(); c.fields.back().raw = x; }
            else if (c.fields.empty()) Mark(p, x);  // its beginning is in a paragraph before, or in none
            else if (ty == "separate") {
                Ctx::Field& f = c.fields.back();
                if (f.result) continue;
                f.raw += x;
                f.result = true;
                f.code = FieldLink(f.code);
                std::string raw = std::move(f.raw);
                f.raw.clear();
                if (f.code.empty()) keepPart(raw);
            } else if (ty == "end") {
                Ctx::Field f = std::move(c.fields.back());
                c.fields.pop_back();
                if (!f.result) keepPart(f.raw + x);  // a field without a result
                else if (f.code.empty()) keepPart(x);
            }
            continue;
        }
        if (n == "w:instrText" && !t.selfClose && !c.fields.empty() && !c.fields.back().result) {
            XTok x;
            size_t e = t.end;
            while (c.r.Next(x)) {
                e = x.end;
                if (x.type == XTok::TEXT) c.fields.back().code += Utf8ToWide(XmlUnescape(x.text));
                else if (x.type == XTok::END) break;
            }
            c.fields.back().raw += part(t, e);
            continue;
        }
        c.r.SkipElement(t);  // delText, footnoteRef, separator, ...
    }
    if (hasObj) {
        obj.raw = c.src.substr(start.begin, t.end - start.begin);
        AddObjRun(c, p, std::move(obj));
        sawText = true;
        return;
    }
    flush();
}

uint8_t AlignOfWord(std::string_view v) {
    return v == "center" ? AL_CENTER : v == "right" || v == "end" ? AL_RIGHT : v == "both" || v == "distribute" ? AL_JUSTIFY : AL_LEFT;
}
XTok FirstTag(const std::string& raw) {
    XmlReader r(raw);
    XTok t;
    while (r.Next(t) && t.type != XTok::START) {}
    return t;
}
void ReadInd(const std::string& raw, int& left, int& first) {
    XTok t = FirstTag(raw);
    std::string_view l = t.Attr("w:left");
    if (l.empty()) l = t.Attr("w:start");
    left = ToInt(l);
    first = t.Has("w:hanging") ? -ToInt(t.Attr("w:hanging")) : ToInt(t.Attr("w:firstLine"));
}
void ReadSpacing(const std::string& raw, int& line, int& before, int& after) {
    XTok t = FirstTag(raw);
    line = ToInt(t.Attr("w:line"));
    before = ToInt(t.Attr("w:before"));
    after = ToInt(t.Attr("w:after"));
}

void ParsePPr(Ctx& c, const XTok& start, Para& p, bool& numZero) {
    if (start.selfClose) return;
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END && t.name == "w:pPr") return;
        if (t.type != XTok::START) continue;
        std::string name(t.name);
        std::string v = XmlUnescape(t.Attr("w:val"));
        XTok head = t;
        size_t b = t.begin;
        size_t e = t.selfClose ? t.end : c.r.SkipElement(t);
        std::string raw = c.src.substr(b, e - b);
        if (name == "w:pStyle") {
            p.styleId = v;
            auto it = c.d.headingStyles.find(v);
            if (it != c.d.headingStyles.end()) p.heading = (uint8_t)it->second;
        } else if (name == "w:jc") {
            p.align = AlignOfWord(v);
            p.jc = raw;
        } else if (name == "w:numPr") {
            XmlReader sub(raw);
            XTok x;
            while (sub.Next(x)) {
                if (x.type != XTok::START) continue;
                if (x.name == "w:ilvl") p.listLevel = (uint8_t)std::min(8, std::max(0, ToInt(x.Attr("w:val"))));
                else if (x.name == "w:numId") { p.numId = ToInt(x.Attr("w:val")); if (p.numId == 0) numZero = true; }
            }
        } else if (name == "w:ind") {
            ReadInd(raw, p.indLeft, p.indFirst);
            p.ind = raw;
        } else if (name == "w:spacing") {
            std::string_view rule = head.Attr("w:lineRule");
            if (!rule.empty() && rule != "auto") { p.extra += raw; continue; }
            ReadSpacing(raw, p.line, p.spBefore, p.spAfter);
            p.spacing = raw;
        } else if (name == "w:pageBreakBefore") {
            if (!(v == "0" || v == "false")) p.brBefore = true;
        } else if (name == "w:sectPr") {
            p.sectPr = raw;
            p.sectNewPage = true;
            XmlReader sub(raw);
            XTok x;
            while (sub.Next(x))
                if (x.type == XTok::START && x.name == "w:type") p.sectNewPage = x.Attr("w:val") != "continuous";
        } else if (name == "w:outlineLvl") {
            int lv = ToInt(v, 9);
            if (lv < 9 && p.heading == 0) p.heading = (uint8_t)(lv + 1);
        } else if (name == "w:pPrChange") {
            // tracked formatting change: dropped
        } else {
            p.extra += raw;
        }
    }
}

void ParseInline(Ctx& c, std::string_view endName, Para& p, const std::wstring& link, bool& sawText, bool& numZero) {
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END) { if (t.name == endName) return; continue; }
        if (t.type != XTok::START) continue;
        std::string_view n = t.name;
        if (n == "w:pPr") {
            ParsePPr(c, t, p, numZero);
            c.under = p.heading ? 0 : c.d.LookOfPara(p.styleId);
            if (p.jc.empty()) p.align = c.d.AlignOf(p.styleId);
            continue;
        }
        if (n == "w:r") { ParseRun(c, t, p, link, sawText); continue; }
        if (n == "w:hyperlink") {
            if (t.selfClose) continue;
            std::wstring url;
            std::string id = XmlUnescape(t.Attr("r:id"));
            if (!id.empty()) {
                auto it = c.rels->find(id);
                if (it != c.rels->end()) url = Utf8ToWide(it->second);
            } else if (t.Has("w:anchor")) url = L"#" + Utf8ToWide(XmlUnescape(t.Attr("w:anchor")));
            std::string name(n);
            ParseInline(c, name, p, url.empty() ? link : url, sawText, numZero);
            continue;
        }
        if (n == "w:smartTag" || n == "w:customXml" || n == "w:sdt" || n == "w:sdtContent" || n == "w:ins" ||
            n == "w:moveTo" || n == "w:fldSimple" || n == "w:dir" || n == "w:bdo") {
            if (t.selfClose) continue;
            std::string name(n), was = c.wrap, end;
            std::wstring to;
            if (n == "w:ins") c.wrap = c.src.substr(t.begin, t.end - t.begin);
            if (n == "w:fldSimple") {
                std::string code = XmlUnescape(t.Attr("w:instr"));
                to = FieldLink(Utf8ToWide(code));
                if (to.empty()) {
                    Mark(p, "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\">" + XmlEscape(code) + "</w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>");
                    end = "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>";
                }
            }
            ParseInline(c, name, p, to.empty() ? link : to, sawText, numZero);
            if (!end.empty()) Mark(p, end);
            c.wrap = was;
            continue;
        }
        if (n == "m:oMathPara" || n == "m:oMath") {
            size_t e = c.r.SkipElement(t);
            Obj o;
            o.kind = OK_EQUATION;
            o.paraLevel = true;
            o.raw = c.src.substr(t.begin, e - t.begin);
            o.text = CollectText(o.raw, "m:t");
            AddObjRun(c, p, std::move(o));
            sawText = true;
            continue;
        }
        bool spelling = n == "w:proofErr" || n == "w:fldData";
        size_t b = t.begin, e = c.r.SkipElement(t);
        if (!spelling) Mark(p, c.src.substr(b, e - b));  // a bookmark, text deleted while changes were tracked ...
    }
}

void FinishPara(Document& d, Para& p, bool numZero) {
    if (numZero) { p.numId = 0; p.list = LT_NONE; }
    else if (p.numId > 0) {
        auto it = d.numFormats.find(p.numId);
        p.list = (it != d.numFormats.end() && p.listLevel < it->second.size()) ? it->second[p.listLevel] : LT_NUMBER;
    } else if (!p.styleId.empty()) {
        auto it = d.styleList.find(p.styleId);
        if (it != d.styleList.end()) p.list = (uint8_t)it->second;
    }
    if (p.heading) {
        p.list = LT_NONE;
        for (auto& r : p.runs) r.flags &= (uint8_t)~RF_BOLD;
    }
}

void ParsePara(Ctx& c, const XTok& start, Para& p) {
    bool sawText = false, numZero = false;
    c.under = c.d.LookOfPara("");
    p.align = c.d.AlignOf("");
    if (!start.selfClose) ParseInline(c, "w:p", p, L"", sawText, numZero);
    FinishPara(c.d, p, numZero);
}

void ParseTable(Ctx& c, const XTok& start, Table& tb) {
    if (start.selfClose) return;
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END) { if (t.name == "w:tbl") break; continue; }
        if (t.type != XTok::START) continue;
        if (t.name == "w:tblPr" || t.name == "w:tblGrid") {
            size_t e = c.r.SkipElement(t);
            (t.name == "w:tblPr" ? tb.tblPr : tb.tblGrid) = c.src.substr(t.begin, e - t.begin);
        } else if (t.name == "w:tr") {
            tb.rows.emplace_back();
            tb.props.emplace_back();
            auto& row = tb.rows.back();
            auto& props = tb.props.back();
            if (t.selfClose) continue;
            XTok u;
            while (c.r.Next(u)) {
                if (u.type == XTok::END) { if (u.name == "w:tr") break; continue; }
                if (u.type != XTok::START) continue;
                if (u.name == "w:trPr" || u.name == "w:tblPrEx") {
                    size_t e = c.r.SkipElement(u);
                    props.tr += c.src.substr(u.begin, e - u.begin);
                    continue;
                }
                if (u.name != "w:tc") continue;
                row.emplace_back();
                props.tc.emplace_back();
                props.raw.emplace_back();
                size_t cellAt = u.end;  // what follows the properties
                auto& cell = row.back();
                if (u.selfClose) continue;
                XTok v;
                while (c.r.Next(v)) {
                    if (v.type == XTok::END) { if (v.name == "w:tc") break; continue; }
                    if (v.type != XTok::START) continue;
                    if (v.name == "w:p") { cell.emplace_back(); ParsePara(c, v, cell.back()); }
                    else if (v.name == "w:tbl") {
                        Table nested;
                        ParseTable(c, v, nested);
                        for (auto& nr : nested.rows)
                            for (auto& nc : nr)
                                for (auto& np : nc) cell.push_back(std::move(np));
                    } else if (v.name == "w:tcPr") {
                        size_t e = c.r.SkipElement(v);
                        props.tc.back() = c.src.substr(v.begin, e - v.begin);
                        cellAt = e;
                    }
                }
                if (cell.empty()) cell.emplace_back();
                props.raw.back() = c.src.substr(cellAt, c.src.rfind("</", c.r.Pos() - 1) - cellAt);
            }
            if (row.empty()) { row.emplace_back(); row.back().emplace_back(); }
        }
    }
    if (tb.rows.empty()) { tb.rows.emplace_back(); tb.rows[0].emplace_back(); tb.rows[0][0].emplace_back(); }
}

void ParseBody(Ctx& c) {
    XTok t;
    while (c.r.Next(t)) {
        if (t.type == XTok::END) { if (t.name == "w:body") return; continue; }
        if (t.type != XTok::START) continue;
        if (t.name == "w:p") {
            Block b;
            ParsePara(c, t, b.p);
            b.raw = c.src.substr(t.begin, c.r.Pos() - t.begin);
            b.dirty = false;
            c.d.blocks.push_back(std::move(b));
        } else if (t.name == "w:tbl") {
            Block b;
            b.isTable = true;
            ParseTable(c, t, b.t);
            NormalizeGrid(b.t);
            for (size_t r = 0; r < b.t.props.size() && r < b.t.rows.size(); ++r) {
                auto& p = b.t.props[r];
                p.sign.clear();
                for (auto& cell : b.t.rows[r]) p.sign.push_back(CellSign(cell));
            }
            b.raw = c.src.substr(t.begin, c.r.Pos() - t.begin);
            b.dirty = false;
            c.d.blocks.push_back(std::move(b));
        } else if (t.name == "w:sectPr") {
            size_t e = c.r.SkipElement(t);
            c.d.bodySectPr = c.src.substr(t.begin, e - t.begin);
        } else if (t.name == "w:sdt" || t.name == "w:sdtContent" || t.name == "w:customXml") {
            // content controls (for example a table of contents): their paragraphs are read
        } else {
            c.r.SkipElement(t);
        }
    }
}

void ParseNotes(Document& d, const std::string& xml, int kind, std::map<int, int>* noteIndex,
                const std::map<std::string, std::string>& rels) {
    Ctx c(d, xml, noteIndex, &rels);
    const char* root = kind ? "w:endnotes" : "w:footnotes";
    const char* tag = kind ? "w:endnote" : "w:footnote";
    XTok t;
    while (c.r.Next(t)) {
        if (t.type != XTok::START) continue;
        if (t.name == root) { d.notesRoot[kind] = xml.substr(t.begin, t.end - t.begin); continue; }
        if (t.name != tag) continue;
        std::string_view type = t.Attr("w:type");
        if (!type.empty() && type != "normal") {
            size_t e = c.r.SkipElement(t);
            d.specialNotes[kind].push_back(xml.substr(t.begin, e - t.begin));
            continue;
        }
        Note n;
        n.endnote = kind == 1;
        n.id = ToInt(t.Attr("w:id"));
        size_t b = t.begin;
        if (!t.selfClose) {
            XTok u;
            while (c.r.Next(u)) {
                if (u.type == XTok::END) { if (u.name == tag) break; continue; }
                if (u.type != XTok::START) continue;
                if (u.name == "w:p") { n.paras.emplace_back(); ParsePara(c, u, n.paras.back()); }
                else if (u.name == "w:tbl") {
                    Table tb;
                    ParseTable(c, u, tb);
                    for (auto& r : tb.rows) for (auto& cell : r) for (auto& p : cell) n.paras.push_back(std::move(p));
                } else if (u.name == "w:sdt" || u.name == "w:sdtContent") {
                } else c.r.SkipElement(u);
            }
        }
        n.raw = xml.substr(b, c.r.Pos() - b);
        n.dirty = false;
        noteIndex[kind][n.id] = (int)d.notes.size();
        d.notes.push_back(std::move(n));
    }
}

// Who wrote the comments, when and what.
void ReadComments(Document& d, const std::string& xml) {
    std::map<int, std::vector<Obj*>> want;
    for (auto& o : d.objs) if (o.kind == OK_COMMENT) want[o.comment].push_back(&o);
    XmlReader r(xml);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START || t.name != "w:comment") continue;
        int id = ToInt(t.Attr("w:id"), -1);
        std::wstring who = Utf8ToWide(XmlUnescape(t.Attr("w:author"))), when = Utf8ToWide(t.Attr("w:date").substr(0, 10)), text;
        size_t b = t.begin, e = r.SkipElement(t);
        std::string in = xml.substr(b, e - b);
        XmlReader q(in);
        XTok u;
        bool word = false;
        int paras = 0;
        while (q.Next(u)) {
            if (u.type == XTok::START) {
                if (u.name == "w:p" && paras++) text += L"\r\n";
                if (u.name == "w:t") word = !u.selfClose;
                if (u.name == "w:tab" || u.name == "w:br") text += L" ";
            } else if (u.type == XTok::END) { if (u.name == "w:t") word = false; }
            else if (word) text += Utf8ToWide(XmlUnescape(u.text));
        }
        for (Obj* o : want[id]) { o->alt = who; o->when = when; o->text = text; }
    }
}

void ParseNumbering(Document& d, const std::string& xml) {
    std::map<int, std::vector<uint8_t>> abs;
    std::map<int, int> numToAbs;
    XmlReader r(xml);
    XTok t;
    int curAbs = -1, curLvl = -1, curNum = -1;
    while (r.Next(t)) {
        if (t.type == XTok::START) {
            if (t.name == "w:abstractNum") { curAbs = ToInt(t.Attr("w:abstractNumId")); d.maxAbsNumId = std::max(d.maxAbsNumId, curAbs); }
            else if (t.name == "w:num") { curNum = ToInt(t.Attr("w:numId")); d.maxNumId = std::max(d.maxNumId, curNum); }
            else if (t.name == "w:lvl" && curAbs >= 0 && curNum < 0) curLvl = ToInt(t.Attr("w:ilvl"));
            else if (t.name == "w:numFmt" && curAbs >= 0 && curLvl >= 0 && curLvl < 9) {
                std::string_view v = t.Attr("w:val");
                auto& lv = abs[curAbs];
                if (lv.size() < 9) lv.resize(9, LT_NUMBER);
                lv[curLvl] = v == "bullet" ? LT_BULLET : (v == "none" ? LT_NONE : LT_NUMBER);
            } else if (t.name == "w:abstractNumId" && curNum >= 0) numToAbs[curNum] = ToInt(t.Attr("w:val"));
        } else if (t.type == XTok::END) {
            if (t.name == "w:abstractNum") curAbs = -1;
            else if (t.name == "w:num") curNum = -1;
            else if (t.name == "w:lvl") curLvl = -1;
        }
    }
    for (auto& [num, a] : numToAbs) {
        auto it = abs.find(a);
        std::vector<uint8_t> v = it != abs.end() ? it->second : std::vector<uint8_t>(9, LT_NUMBER);
        v.resize(9, LT_NUMBER);
        d.numFormats[num] = v;
    }
}

void ParseStyles(Document& d, const std::string& xml) {
    XmlReader r(xml);
    XTok t;
    std::string id, type, name;
    int outline = -1, numId = -1;
    bool in = false, normal = false;
    std::string base;
    Document::StyleLook look;
    std::map<std::string, std::string> basedOn;
    std::map<std::string, Document::StyleLook> own;
    while (r.Next(t)) {
        if (t.type == XTok::START) {
            auto flag = [&](uint8_t f) {
                std::string_view v = t.Attr("w:val");
                bool on = v.empty() || !(v == "0" || v == "false" || v == "off" || v == "none");
                (on ? look.on : look.off) |= f;
            };
            if (t.name == "w:style") {
                in = true;
                base.clear();
                look = Document::StyleLook();
                std::string_view def = t.Attr("w:default");
                normal = !def.empty() && def != "0" && def != "false";
                id = XmlUnescape(t.Attr("w:styleId"));
                type = std::string(t.Attr("w:type"));
                name.clear();
                outline = numId = -1;
                d.styleIds.insert(id);
            } else if (in && t.name == "w:name") {
                name = XmlUnescape(t.Attr("w:val"));
                for (auto& ch : name) ch = (char)tolower((unsigned char)ch);
            } else if (in && t.name == "w:basedOn") base = XmlUnescape(t.Attr("w:val"));
            else if (in && t.name == "w:tblStylePr") r.SkipElement(t);
            else if (in && t.name == "w:b") flag(RF_BOLD);
            else if (in && t.name == "w:i") flag(RF_ITALIC);
            else if (in && t.name == "w:u") flag(RF_UNDERLINE);
            else if (in && t.name == "w:jc") look.align = AlignOfWord(t.Attr("w:val"));
            else if (in && (t.name == "w:strike" || t.name == "w:dstrike")) flag(RF_STRIKE);
            else if (in && t.name == "w:vertAlign") {
                std::string_view v = t.Attr("w:val");
                if (v == "superscript") look.on |= RF_SUPER; else if (v == "subscript") look.on |= RF_SUB; else look.off |= RF_SUPER | RF_SUB;
            } else if (in && t.name == "w:outlineLvl") outline = ToInt(t.Attr("w:val"), -1);
            else if (in && t.name == "w:numId") numId = ToInt(t.Attr("w:val"), -1);
        } else if (t.type == XTok::END && t.name == "w:style") {
            in = false;
            look.character = type == "character";
            if (type == "paragraph" || type == "character") { own[id] = look; basedOn[id] = base; }
            if (type != "paragraph") continue;
            if (normal) d.normalStyle = id;
            if (outline == 9) d.headingStyles[id] = 0;  // looks like the heading it is based on, but is text
            int level = 0;
            if (name.rfind("heading ", 0) == 0 && name.size() == 9 && name[8] >= '1' && name[8] <= '9') level = name[8] - '0';
            else if (name == "title") level = 1;
            else if (outline >= 0 && outline < 9) level = outline + 1;
            if (level) d.headingStyles[id] = level;
            if (numId > 0) {
                auto it = d.numFormats.find(numId);
                d.styleList[id] = it != d.numFormats.end() ? it->second[0] : LT_NUMBER;
            }
        }
    }
    // what a style takes from the one it is based on
    for (auto& k : own) {
        Document::StyleLook l = k.second;
        std::string at = k.first;
        for (int i = 0; i < 12; ++i) {
            if (!l.character && !d.headingStyles.count(k.first) && d.headingStyles.count(at)) d.headingStyles[k.first] = d.headingStyles[at];
            auto b = basedOn.find(at);
            if (b == basedOn.end() || b->second.empty()) break;
            at = b->second;
            auto o = own.find(at);
            if (o == own.end()) break;
            if (l.align < 0) l.align = o->second.align;
            uint8_t known = l.on | l.off;
            if (known & (RF_SUPER | RF_SUB)) known |= RF_SUPER | RF_SUB;
            l.on |= o->second.on & ~known;
            l.off |= o->second.off & ~known;
        }
        d.styleLook[k.first] = l;
    }
    for (auto it = d.headingStyles.begin(); it != d.headingStyles.end();) if (it->second == 0) it = d.headingStyles.erase(it); else ++it;
}

void ReadSectPr(Document& d) {
    XmlReader r(d.bodySectPr);
    XTok t;
    bool inFn = false;
    while (r.Next(t)) {
        if (t.type == XTok::START) {
            if (t.name == "w:pgSz") {
                d.page.width = ToInt(t.Attr("w:w"), d.page.width);
                d.page.height = ToInt(t.Attr("w:h"), d.page.height);
            } else if (t.name == "w:pgMar") {
                d.page.top = std::abs(ToInt(t.Attr("w:top"), d.page.top));
                d.page.bottom = std::abs(ToInt(t.Attr("w:bottom"), d.page.bottom));
                std::string_view l = t.Attr("w:left");
                if (l.empty()) l = t.Attr("w:start");
                std::string_view rr = t.Attr("w:right");
                if (rr.empty()) rr = t.Attr("w:end");
                d.page.left = ToInt(l, d.page.left);
                d.page.right = ToInt(rr, d.page.right);
            } else if (t.name == "w:footnotePr") inFn = !t.selfClose;
            else if (inFn && t.name == "w:numFmt") {
                std::string_view v = t.Attr("w:val");
                d.fnSet.format = v == "lowerRoman" ? 1 : v == "upperRoman" ? 2 : v == "lowerLetter" ? 3
                               : v == "upperLetter" ? 4 : v == "chicago" ? 5 : 0;
            } else if (inFn && t.name == "w:numRestart") d.fnSet.restart = t.Attr("w:val") == "eachPage" ? 1 : 0;
        } else if (t.type == XTok::END && t.name == "w:footnotePr") inFn = false;
    }
}

// ---------------------------------------------------------------- defaults for a new document
std::string DefaultStyles(const std::wstring& font) {
    std::string f = XmlEscapeW(font, true);
    std::string s = std::string(kXmlHead) + "<w:styles xmlns:w=\"" + kNsW + "\">"
        "<w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii=\"" + f + "\" w:hAnsi=\"" + f + "\" w:eastAsia=\"" + f +
        "\" w:cs=\"" + f + "\"/><w:sz w:val=\"24\"/><w:szCs w:val=\"24\"/><w:lang w:val=\"en-IN\" w:bidi=\"kn-IN\"/>"
        "</w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after=\"120\" w:line=\"276\" w:lineRule=\"auto\"/>"
        "</w:pPr></w:pPrDefault></w:docDefaults>"
        "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\"><w:name w:val=\"Normal\"/><w:qFormat/></w:style>";
    const int sizes[7] = {0, 36, 32, 28, 26, 24, 24};
    for (int i = 1; i <= 6; ++i) {
        std::string n = std::to_string(i);
        s += "<w:style w:type=\"paragraph\" w:styleId=\"Heading" + n + "\"><w:name w:val=\"heading " + n +
             "\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/><w:uiPriority w:val=\"9\"/><w:qFormat/>"
             "<w:pPr><w:keepNext/><w:spacing w:before=\"240\" w:after=\"120\"/><w:outlineLvl w:val=\"" +
             std::to_string(i - 1) + "\"/></w:pPr><w:rPr><w:b/><w:sz w:val=\"" + std::to_string(sizes[i]) +
             "\"/><w:szCs w:val=\"" + std::to_string(sizes[i]) + "\"/></w:rPr></w:style>";
    }
    s += "<w:style w:type=\"paragraph\" w:styleId=\"FootnoteText\"><w:name w:val=\"footnote text\"/>"
         "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr>"
         "<w:rPr><w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/></w:rPr></w:style>"
         "<w:style w:type=\"character\" w:styleId=\"FootnoteReference\"><w:name w:val=\"footnote reference\"/>"
         "<w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr></w:style>"
         "<w:style w:type=\"paragraph\" w:styleId=\"EndnoteText\"><w:name w:val=\"endnote text\"/>"
         "<w:basedOn w:val=\"Normal\"/><w:pPr><w:spacing w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr>"
         "<w:rPr><w:sz w:val=\"20\"/><w:szCs w:val=\"20\"/></w:rPr></w:style>"
         "<w:style w:type=\"character\" w:styleId=\"EndnoteReference\"><w:name w:val=\"endnote reference\"/>"
         "<w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr></w:style>"
         "<w:style w:type=\"character\" w:styleId=\"Hyperlink\"><w:name w:val=\"Hyperlink\"/>"
         "<w:rPr><w:color w:val=\"0563C1\"/><w:u w:val=\"single\"/></w:rPr></w:style>"
         "<w:style w:type=\"table\" w:styleId=\"TableGrid\"><w:name w:val=\"Table Grid\"/><w:tblPr><w:tblBorders>"
         "<w:top w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/><w:left w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
         "<w:bottom w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/><w:right w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
         "<w:insideH w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/><w:insideV w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>"
         "</w:tblBorders></w:tblPr></w:style></w:styles>";
    return s;
}

// ---------------------------------------------------------------- writing
const char* kPPrOrder[] = {"w:pStyle", "w:keepNext", "w:keepLines", "w:pageBreakBefore", "w:framePr", "w:widowControl",
                           "w:numPr", "w:suppressLineNumbers", "w:pBdr", "w:shd", "w:tabs", "w:suppressAutoHyphens",
                           "w:kinsoku", "w:wordWrap", "w:overflowPunct", "w:topLinePunct", "w:autoSpaceDE",
                           "w:autoSpaceDN", "w:bidi", "w:adjustRightInd", "w:snapToGrid", "w:spacing", "w:ind",
                           "w:contextualSpacing", "w:mirrorIndents", "w:suppressOverlap", "w:jc", "w:textDirection",
                           "w:textAlignment", "w:textboxTightWrap", "w:outlineLvl", "w:divId", "w:cnfStyle", "w:rPr",
                           "w:sectPr", "w:pPrChange"};
int PPrOrder(const std::string& n) {
    for (int i = 0; i < (int)(sizeof(kPPrOrder) / sizeof(kPPrOrder[0])); ++i) if (n == kPPrOrder[i]) return i;
    return 32;
}

int SectOrder(const std::string& n) {
    static const char* order[] = {"w:headerReference", "w:footerReference", "w:footnotePr", "w:endnotePr", "w:type",
                                  "w:pgSz", "w:pgMar", "w:paperSrc", "w:pgBorders", "w:lnNumType", "w:pgNumType",
                                  "w:cols", "w:formProt", "w:vAlign", "w:noEndnote", "w:titlePg", "w:textDirection",
                                  "w:bidi", "w:rtlGutter", "w:docGrid", "w:printerSettings", "w:sectPrChange"};
    for (int i = 0; i < 22; ++i) if (n == order[i]) return i < 2 ? 0 : i;
    return 19;
}

struct SaveCtx {
    Document& d;
    std::set<std::string> relIds;
    std::string newRels;
    std::map<std::wstring, std::string> linkRels;
    std::map<std::string, std::string> newParts;
    std::vector<std::pair<std::string, std::string>> overrides;
    std::vector<std::function<void()>> onSuccess;
    int docPrId = 900000;
    int counter = 1;
    // lists
    int absBullet = 0, absNumber = 0, bulletNum = 0, numberNum = 0;
    std::string newAbs, newNums;
    bool prevNewNumber = false, thisNewNumber = false;
    // headings
    std::map<int, std::string> headingFor;
    std::string newStyles;
    // notes
    int nextNoteId[2] = {1, 1};
    std::vector<int> noteOrder[2];
    std::set<int> notesSeen;
    std::vector<Note> clones;  // notes referenced twice get a copy
    std::map<int, int> writtenId;  // note index -> id written for it
    std::set<int> objSeen;
    std::vector<Obj> comments;             // new and changed ones, for the part with the comments
    int nextComment = 0;
    std::set<std::string> badRanges;
    std::map<std::string, std::string> defaults;  // content types of file endings
    std::string pageNumRel;

    explicit SaveCtx(Document& doc) : d(doc) {}

    std::string NewRel(const std::string& type, const std::string& target, bool external) {
        std::string id;
        do { id = "rIdAW" + std::to_string(counter++); } while (relIds.count(id));
        relIds.insert(id);
        newRels += "<Relationship Id=\"" + id + "\" Type=\"" + kRelType + type + "\" Target=\"" +
                   XmlEscape(target, true) + "\"" + (external ? " TargetMode=\"External\"" : "") + "/>";
        return id;
    }
    std::string LinkRel(const std::wstring& url) {
        auto it = linkRels.find(url);
        if (it != linkRels.end()) return it->second;
        std::string id = NewRel("hyperlink", WideToUtf8(url), true);
        linkRels[url] = id;
        return id;
    }
    std::string UniquePart(const std::string& prefix, const std::string& ext) {
        for (int i = 1;; ++i) {
            std::string name = prefix + std::to_string(i) + ext;
            if (newParts.count(name) || d.ownParts.count(name)) continue;
            if (d.pkg && d.pkg->Find(name)) continue;
            return name;
        }
    }
    std::string HeadingStyle(int level) {
        auto it = headingFor.find(level);
        if (it != headingFor.end()) return it->second;
        for (auto& [id, lv] : d.headingStyles)
            if (lv == level && id != "Title") { headingFor[level] = id; return id; }
        std::string id = "Heading" + std::to_string(level);
        if (d.styleIds.count(id)) id = "AWHeading" + std::to_string(level);
        const int sizes[10] = {0, 36, 32, 28, 26, 24, 24, 24, 24, 24};
        newStyles += "<w:style w:type=\"paragraph\" w:styleId=\"" + id + "\"><w:name w:val=\"heading " +
                     std::to_string(level) + "\"/><w:basedOn w:val=\"Normal\"/><w:next w:val=\"Normal\"/>"
                     "<w:uiPriority w:val=\"9\"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before=\"240\" "
                     "w:after=\"120\"/><w:outlineLvl w:val=\"" + std::to_string(level - 1) + "\"/></w:pPr><w:rPr><w:b/>"
                     "<w:sz w:val=\"" + std::to_string(sizes[level]) + "\"/></w:rPr></w:style>";
        headingFor[level] = id;
        onSuccess.push_back([this, id, level]() { d.headingStyles[id] = level; d.styleIds.insert(id); });
        return id;
    }
    std::string AbstractNum(int id, bool bullet) {
        std::string s = "<w:abstractNum w:abstractNumId=\"" + std::to_string(id) +
                        "\"><w:multiLevelType w:val=\"hybridMultilevel\"/>";
        for (int i = 0; i < 9; ++i) {
            std::string lvl = std::to_string(i);
            s += "<w:lvl w:ilvl=\"" + lvl + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"" +
                 std::string(bullet ? "bullet" : (i % 3 == 0 ? "decimal" : i % 3 == 1 ? "lowerLetter" : "lowerRoman")) +
                 "\"/><w:lvlText w:val=\"" + (bullet ? std::string("\xE2\x80\xA2") : "%" + std::to_string(i + 1) + ".") +
                 "\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"" + std::to_string(720 * (i + 1)) +
                 "\" w:hanging=\"360\"/></w:pPr></w:lvl>";
        }
        return s + "</w:abstractNum>";
    }
    int ListNum(int type) {
        if (type == LT_BULLET) {
            thisNewNumber = false;
            if (!bulletNum) {
                absBullet = ++d.maxAbsNumId;
                newAbs += AbstractNum(absBullet, true);
                bulletNum = ++d.maxNumId;
                newNums += "<w:num w:numId=\"" + std::to_string(bulletNum) + "\"><w:abstractNumId w:val=\"" +
                           std::to_string(absBullet) + "\"/></w:num>";
                int id = bulletNum;
                onSuccess.push_back([this, id]() { d.numFormats[id] = std::vector<uint8_t>(9, LT_BULLET); });
            }
            return bulletNum;
        }
        thisNewNumber = true;
        if (!absNumber) {
            absNumber = ++d.maxAbsNumId;
            newAbs += AbstractNum(absNumber, false);
        }
        if (!numberNum || !prevNewNumber) {
            numberNum = ++d.maxNumId;
            newNums += "<w:num w:numId=\"" + std::to_string(numberNum) + "\"><w:abstractNumId w:val=\"" +
                       std::to_string(absNumber) + "\"/><w:lvlOverride w:ilvl=\"0\"><w:startOverride w:val=\"1\"/>"
                       "</w:lvlOverride></w:num>";
            int id = numberNum;
            onSuccess.push_back([this, id]() { d.numFormats[id] = std::vector<uint8_t>(9, LT_NUMBER); });
        }
        return numberNum;
    }
    std::string PageNumberRel() {
        if (!pageNumRel.empty()) return pageNumRel;
        int pos = d.page.pageNumbers;
        bool top = pos == 3 || pos == 4;
        std::string jc = (pos == 2 || pos == 4) ? "right" : "center";
        std::string tag = top ? "w:hdr" : "w:ftr";
        std::string part = UniquePart(top ? "word/headerAW" : "word/footerAW", ".xml");
        newParts[part] = std::string(kXmlHead) + "<" + tag + " xmlns:w=\"" + kNsW + "\" xmlns:r=\"" + kNsR +
                         "\"><w:p><w:pPr><w:jc w:val=\"" + jc + "\"/></w:pPr><w:r><w:fldChar w:fldCharType=\"begin\"/>"
                         "</w:r><w:r><w:instrText xml:space=\"preserve\"> PAGE </w:instrText></w:r><w:r><w:fldChar "
                         "w:fldCharType=\"separate\"/></w:r><w:r><w:t>1</w:t></w:r><w:r><w:fldChar w:fldCharType=\"end\"/>"
                         "</w:r></w:p></" + tag + ">";
        overrides.push_back({part, std::string("application/vnd.openxmlformats-officedocument.wordprocessingml.") +
                                       (top ? "header" : "footer") + "+xml"});
        pageNumRel = NewRel(top ? "header" : "footer", part.substr(5), false);
        return pageNumRel;
    }
};

std::string PatchSectPr(SaveCtx& s, const std::string& raw) {
    const Document& d = s.d;
    int pn = d.page.pageNumbers;
    if (!d.page.changed && !d.fnSet.changed && pn == 0 && !raw.empty()) return raw;
    std::string start;
    auto kids = raw.empty() ? std::vector<std::pair<std::string, std::string>>() : SplitElement(raw, start);
    if (start.empty()) start = "<w:sectPr>";
    std::vector<std::pair<int, std::string>> out;
    std::string header = "708", footer = "708", gutter = "0";
    bool hasSize = false, hasMar = false;
    for (auto& [n, x] : kids) {
        std::string type = (n == "w:headerReference" || n == "w:footerReference") ? AttrOf(x, "w:type") : "";
        if (n == "w:pgMar") {
            std::string v;
            if (!(v = AttrOf(x, "w:header")).empty()) header = v;
            if (!(v = AttrOf(x, "w:footer")).empty()) footer = v;
            if (!(v = AttrOf(x, "w:gutter")).empty()) gutter = v;
            hasMar = true;
            if (d.page.changed) continue;
        }
        if (n == "w:pgSz") { hasSize = true; if (d.page.changed) continue; }
        if (n == "w:footnotePr" && d.fnSet.changed) continue;
        bool isDefault = type.empty() || type == "default";
        if (pn >= 1 && pn <= 2 && n == "w:footerReference" && isDefault) continue;
        if (pn >= 3 && pn <= 4 && n == "w:headerReference" && isDefault) continue;
        if (pn == 5 && (n == "w:footerReference" || n == "w:headerReference") && isDefault) continue;
        out.push_back({SectOrder(n), x});
    }
    if (d.page.changed || !hasSize)
        out.push_back({5, "<w:pgSz w:w=\"" + std::to_string(d.page.width) + "\" w:h=\"" + std::to_string(d.page.height) +
                              "\"" + (d.page.width > d.page.height ? " w:orient=\"landscape\"" : "") + "/>"});
    if (d.page.changed || !hasMar)
        out.push_back({6, "<w:pgMar w:top=\"" + std::to_string(d.page.top) + "\" w:right=\"" + std::to_string(d.page.right) +
                              "\" w:bottom=\"" + std::to_string(d.page.bottom) + "\" w:left=\"" +
                              std::to_string(d.page.left) + "\" w:header=\"" + header + "\" w:footer=\"" + footer +
                              "\" w:gutter=\"" + gutter + "\"/>"});
    if (d.fnSet.changed) {
        static const char* fmts[] = {"decimal", "lowerRoman", "upperRoman", "lowerLetter", "upperLetter", "chicago"};
        out.push_back({2, std::string("<w:footnotePr><w:numFmt w:val=\"") + fmts[d.fnSet.format] + "\"/>" +
                              (d.fnSet.restart == 1 ? "<w:numRestart w:val=\"eachPage\"/>" : "") + "</w:footnotePr>"});
    }
    if (pn >= 1 && pn <= 4)
        out.push_back({0, std::string("<w:") + (pn >= 3 ? "header" : "footer") + "Reference w:type=\"default\" r:id=\"" +
                              s.PageNumberRel() + "\"/>"});
    std::stable_sort(out.begin(), out.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::string x = start;
    for (auto& k : out) x += k.second;
    return x + "</w:sectPr>";
}

// Letters that a w:rPr gives, over what the style of the paragraph gives.
Run LookOf(Document& d, const std::string& rpr, uint8_t under, bool link) {
    std::string x = "<w:rPr>" + rpr + "</w:rPr>";
    Run r;
    r.flags = under;
    if (link) r.link = L"-";
    if (rpr.empty()) return r;
    Ctx c(d, x, nullptr, nullptr);
    XTok t;
    if (c.r.Next(t)) ParseRPr(c, t, r);
    return r;
}
int RPrOrder(const std::string& n);

// under: what the style of the paragraph gives; a run without it has to say so. What the file said of the run stays (RunMore), but
// for what was changed since.
std::string TextRunXml(SaveCtx& s, const Run& r, uint8_t under, bool heading = false) {
    std::vector<std::pair<std::string, std::string>> props;
    std::string old = r.more ? r.more->rpr : std::string(), rpr;
    bool link = !r.link.empty();
    if (!old.empty()) props = SplitSeq(old);
    auto drop = [&](std::initializer_list<const char*> names) {
        props.erase(std::remove_if(props.begin(), props.end(), [&](auto& k) { for (auto n : names) if (k.first == n) return true; return false; }), props.end());
    };
    auto put = [&](const char* name, const std::string& attr) { props.push_back({name, std::string("<") + name + attr + "/>"}); };
    Run was = LookOf(s.d, old, under, link);
    if (link && s.d.styleIds.count("Hyperlink") && std::none_of(props.begin(), props.end(), [](auto& k) { return k.first == "w:rStyle"; })) put("w:rStyle", " w:val=\"Hyperlink\"");
    if (was.font != r.font) {
        drop({"w:rFonts"});
        if (r.font >= 0 && r.font < (int)s.d.fonts.size()) {
            std::string f = XmlEscapeW(s.d.fonts[r.font], true);
            put("w:rFonts", " w:ascii=\"" + f + "\" w:hAnsi=\"" + f + "\" w:cs=\"" + f + "\"");
        }
    }
    uint8_t diff = was.flags ^ r.flags;
    if (heading) diff &= (uint8_t)~RF_BOLD;  // is always bold here, and the file may say so of the letters too
    if (diff & RF_BOLD) drop({"w:b", "w:bCs"});
    if (diff & RF_ITALIC) drop({"w:i", "w:iCs"});
    if (diff & RF_STRIKE) drop({"w:strike", "w:dstrike"});
    if (diff & RF_UNDERLINE) drop({"w:u"});
    if (diff & (RF_SUPER | RF_SUB)) drop({"w:vertAlign"});
    if (diff) {
        std::string left;
        for (auto& k : props) left += k.second;
        uint8_t now = LookOf(s.d, left, under, link).flags;  // from the styles alone
        auto flag = [&](uint8_t f, const char* a, const char* b) {
            if (!(diff & f) || (now & f) == (r.flags & f)) return;
            std::string v = r.flags & f ? "" : " w:val=\"0\"";
            put(a, v);
            if (b) put(b, v);
        };
        flag(RF_BOLD, "w:b", "w:bCs");
        flag(RF_ITALIC, "w:i", "w:iCs");
        flag(RF_STRIKE, "w:strike", nullptr);
        if ((diff & RF_UNDERLINE) && (now & RF_UNDERLINE) != (r.flags & RF_UNDERLINE)) {
            if (r.flags & RF_UNDERLINE) put("w:u", " w:val=\"single\""); else if (!link) put("w:u", " w:val=\"none\"");
        }
        if ((diff & (RF_SUPER | RF_SUB)) && ((now ^ r.flags) & (RF_SUPER | RF_SUB)))
            put("w:vertAlign", r.flags & RF_SUPER ? " w:val=\"superscript\"" : r.flags & RF_SUB ? " w:val=\"subscript\"" : " w:val=\"baseline\"");
    }
    if (was.color != r.color) {
        drop({"w:color"});
        char buf[32];
        snprintf(buf, sizeof buf, " w:val=\"%06X\"", (unsigned)(r.color & 0xFFFFFF));
        if (r.color != kAutoColor) put("w:color", buf);
    }
    if (was.halfPts != r.halfPts) {
        drop({"w:sz", "w:szCs"});
        std::string v = " w:val=\"" + std::to_string(r.halfPts) + "\"";
        if (r.halfPts) { put("w:sz", v); put("w:szCs", v); }
    }
    std::stable_sort(props.begin(), props.end(), [](auto& a, auto& b) { return RPrOrder(a.first) < RPrOrder(b.first); });
    for (auto& k : props) rpr += k.second;
    std::string x = "<w:r>";
    if (!rpr.empty()) x += "<w:rPr>" + rpr + "</w:rPr>";
    std::wstring seg;
    auto flush = [&]() {
        if (seg.empty()) return;
        x += "<w:t xml:space=\"preserve\">" + XmlEscapeW(seg) + "</w:t>";
        seg.clear();
    };
    for (wchar_t c : r.text) {
        if (c == L'\t') { flush(); x += "<w:tab/>"; }
        else if (c == L'\v' || c == L'\n' || c == L'\r') { flush(); x += "<w:br/>"; }
        else seg += c;
    }
    flush();
    x += "</w:r>";
    if (r.more && !r.more->wrap.empty()) x = r.more->wrap + x + "</w:ins>";
    return x;
}

std::string CommentRef(int id) {
    return "<w:r><w:commentReference w:id=\"" + std::to_string(id) + "\"/></w:r>";
}

std::string ObjXml(SaveCtx& s, int i) {
    Obj& o = s.d.objs[i];
    std::string x = o.raw;
    bool dup = s.objSeen.count(i) > 0;
    s.objSeen.insert(i);
    if (o.kind == OK_COMMENT) {
        if (dup) {  // a copied comment is a comment of its own
            Obj c = o;
            c.comment = s.nextComment++;
            s.comments.push_back(c);
            return CommentRef(c.comment);
        }
        if (o.isNew) {
            Obj c = o;
            c.comment = s.nextComment++;
            s.comments.push_back(c);
            x = CommentRef(c.comment);
            int id = c.comment;
            s.onSuccess.push_back([&o, x, id]() { o.raw = x; o.comment = id; o.isNew = o.dirty = false; });
        } else if (o.dirty) s.comments.push_back(o);
        return x;
    }
    if (o.kind == OK_PICTURE && !o.data.empty()) {
        std::string part = s.UniquePart("word/media/imageAW", "." + o.ext), rid = s.NewRel("image", part.substr(5), false), id = std::to_string(++s.docPrId);
        s.newParts[part] = o.data;
        s.defaults[o.ext] = "image/" + o.ext;
        std::string size = "cx=\"" + std::to_string(o.cx) + "\" cy=\"" + std::to_string(o.cy) + "\"";
        x = "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\" xmlns:wp=\"" + std::string(kNsWP) + "\"><wp:extent " + size +
            "/><wp:effectExtent l=\"0\" t=\"0\" r=\"0\" b=\"0\"/><wp:docPr id=\"" + id + "\" name=\"Picture " + id + "\" descr=\"" + XmlEscapeW(o.alt, true) +
            "\"/><wp:cNvGraphicFramePr><a:graphicFrameLocks xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" noChangeAspect=\"1\"/></wp:cNvGraphicFramePr>"
            "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\"><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
            "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:nvPicPr><pic:cNvPr id=\"" + id + "\" name=\"" + part.substr(11) +
            "\"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed=\"" + rid + "\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
            "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext " + size + "/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
            "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>";
        if (!dup) s.onSuccess.push_back([&o, x]() { o.raw = x; o.data.clear(); o.isNew = o.dirty = false; });
        return x;
    }
    if (o.kind == OK_CHART && (o.isNew || o.raw.empty())) {
        std::string part = s.UniquePart("word/charts/chartAW", ".xml");
        std::string rid = s.NewRel("chart", part.substr(5), false);
        s.newParts[part] = ChartXml(o.chart);
        s.overrides.push_back({part, "application/vnd.openxmlformats-officedocument.drawingml.chart+xml"});
        x = ChartDrawingRun(o.chart, rid, ++s.docPrId);
        s.onSuccess.push_back([&o, x, part, rid]() { o.raw = x; o.chartPart = part; o.rid = rid; o.isNew = false; o.dirty = false; });
        return x;
    }
    if (o.kind == OK_CHART && o.dirty && !o.chartPart.empty()) {
        s.newParts[o.chartPart] = ChartXml(o.chart);
    }
    if (o.dirty || dup) {
        // update the description and keep drawing ids unique
        XmlReader r(x);
        XTok t;
        while (r.Next(t)) {
            if (t.type == XTok::START && t.name == "wp:docPr") {
                std::string tag = x.substr(t.begin, t.end - t.begin);
                std::string nt = "<wp:docPr";
                for (auto& a : t.attrs) {
                    if (a.name == "descr" || (dup && a.name == "id")) continue;
                    nt += " " + std::string(a.name) + "=\"" + std::string(a.value) + "\"";
                }
                std::wstring alt = o.kind == OK_CHART ? ChartShortDescription(o.chart) : o.alt;
                nt += " descr=\"" + XmlEscapeW(alt, true) + "\"";
                if (dup) nt += " id=\"" + std::to_string(++s.docPrId) + "\"";
                nt += t.selfClose ? "/>" : ">";
                x.replace(t.begin, t.end - t.begin, nt);
                break;
            }
        }
        if (!dup) s.onSuccess.push_back([&o, x]() { o.raw = x; o.dirty = false; });
    }
    return x;
}

std::string NoteRefXml(SaveCtx& s, int ref) {
    Note& n = s.d.notes[ref];
    int kind = n.endnote ? 1 : 0;
    int id;
    if (s.notesSeen.count(ref)) {
        Note c = n;
        c.id = s.nextNoteId[kind]++;
        c.dirty = true;
        id = c.id;
        s.clones.push_back(c);
        s.noteOrder[kind].push_back(-(int)s.clones.size());
    } else {
        s.notesSeen.insert(ref);
        if (n.id <= 0) {
            int nid = s.nextNoteId[kind]++;
            s.writtenId[ref] = nid;
            id = nid;
        } else id = n.id;
        s.writtenId[ref] = id;
        s.noteOrder[kind].push_back(ref);
    }
    const char* style = kind ? "EndnoteReference" : "FootnoteReference";
    std::string rpr = s.d.styleIds.count(style) ? std::string("<w:rStyle w:val=\"") + style + "\"/>"
                                                : "<w:vertAlign w:val=\"superscript\"/>";
    return "<w:r><w:rPr>" + rpr + "</w:rPr><w:" + (kind ? "endnote" : "footnote") + "Reference w:id=\"" +
           std::to_string(id) + "\"/></w:r>";
}

std::string RunsXml(SaveCtx& s, std::vector<Run> runs, uint8_t under = 0, bool heading = false, const std::vector<std::pair<int, std::string>>& marks = {}) {
    // the runs are divided where a mark stands; before[i]: what comes before run i, the ends first
    std::vector<std::pair<std::string, std::string>> before(runs.size() + 1);
    if (!marks.empty()) {
        std::vector<Run> cut;
        before.assign(1, {});
        size_t m = 0;
        int at = 0;
        auto here = [&](int place, bool all) {
            for (; m < marks.size() && (all || marks[m].first <= place); ++m) {
                auto& q = before.back();
                (q.second.empty() && EndMark(marks[m].second) ? q.first : q.second) += marks[m].second;
            }
        };
        for (auto& r : runs) {
            int len = r.kind == RK_TEXT ? (int)r.text.size() : 1, done = 0;
            while (done < len) {
                here(at + done, false);
                int next = m < marks.size() ? std::min(len, marks[m].first - at) : len;
                Run piece = r;
                if (r.kind == RK_TEXT) piece.text = r.text.substr(done, next - done);
                cut.push_back(std::move(piece));
                before.emplace_back();
                done = next;
            }
            at += len;
        }
        here(at, true);
        runs = std::move(cut);
    }
    std::string x;
    size_t i = 0;
    while (i < runs.size()) {
        const Run& r = runs[i];
        x += before[i].first + before[i].second;
        if (r.kind == RK_TEXT && !r.link.empty()) {
            size_t j = i;
            std::string inner;
            while (j < runs.size() && runs[j].kind == RK_TEXT && runs[j].link == r.link) {
                if (j > i) inner += before[j].first + before[j].second;
                inner += TextRunXml(s, runs[j++], under, heading);
            }
            inner += before[j].first;
            before[j].first.clear();
            if (r.link[0] == L'#')
                x += "<w:hyperlink w:anchor=\"" + XmlEscapeW(r.link.substr(1), true) + "\" w:history=\"1\">" + inner + "</w:hyperlink>";
            else
                x += "<w:hyperlink r:id=\"" + s.LinkRel(r.link) + "\" w:history=\"1\">" + inner + "</w:hyperlink>";
            i = j;
            continue;
        }
        if (r.kind == RK_TEXT) x += TextRunXml(s, r, under, heading);
        else if (r.kind == RK_NOTE && r.ref >= 0 && r.ref < (int)s.d.notes.size()) x += NoteRefXml(s, r.ref);
        else if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)s.d.objs.size()) x += s.d.objs[r.ref].paraLevel ? s.d.objs[r.ref].raw : ObjXml(s, r.ref);
        ++i;
    }
    return x + before[runs.size()].first + before[runs.size()].second;
}

const char* kMarker = "<w:r><w:lastRenderedPageBreak/></w:r>";
const char* kMarkerInText = "</w:t><w:lastRenderedPageBreak/><w:t xml:space=\"preserve\">";
const wchar_t kPageHere = L'\xF8FD';  // stands for it in the text until the XML is written

// Paragraph properties written from the model: <w:pPr>...</w:pPr>, or nothing.
std::string ParaPropsXml(SaveCtx& s, const Para& p) {
    Document& d = s.d;
    std::vector<std::pair<int, std::string>> kids;
    bool spaced = p.line > 0 || p.spBefore > 0 || p.spAfter > 0;
    for (auto& [n, x] : SplitSeq(p.extra)) if (n != "w:spacing" || !spaced) kids.push_back({PPrOrder(n), x});
    std::string style;
    if (p.heading) {
        auto it = d.headingStyles.find(p.styleId);
        style = (it != d.headingStyles.end() && it->second == p.heading) ? p.styleId : s.HeadingStyle(p.heading);
    } else if (!p.styleId.empty() && !d.headingStyles.count(p.styleId)) {
        style = p.styleId;
        auto sl = d.styleList.find(style);
        if (sl != d.styleList.end() && sl->second != LT_NONE && p.list == LT_NONE) style.clear();
    }
    if (!style.empty()) kids.push_back({0, "<w:pStyle w:val=\"" + XmlEscape(style, true) + "\"/>"});
    s.thisNewNumber = false;
    if (p.list != LT_NONE) {
        int styleType = LT_NONE;
        auto sl = d.styleList.find(style);
        if (sl != d.styleList.end()) styleType = sl->second;
        int numId = -1;
        if (p.numId > 0) {
            auto it = d.numFormats.find(p.numId);
            if (it != d.numFormats.end() && p.listLevel < it->second.size() && it->second[p.listLevel] == p.list)
                numId = p.numId;
        } else if (styleType == p.list) numId = 0;
        if (numId < 0) numId = s.ListNum(p.list);
        if (numId > 0)
            kids.push_back({6, "<w:numPr><w:ilvl w:val=\"" + std::to_string(p.listLevel) + "\"/><w:numId w:val=\"" +
                                   std::to_string(numId) + "\"/></w:numPr>"});
    }
    int was[3] = {0, 0, 0};
    if (!p.spacing.empty()) ReadSpacing(p.spacing, was[0], was[1], was[2]);
    if (!p.spacing.empty() && was[0] == p.line && was[1] == p.spBefore && was[2] == p.spAfter) kids.push_back({21, p.spacing});
    else if (spaced || !p.spacing.empty()) {
        std::string x = "<w:spacing";
        if (p.spBefore > 0 || was[1]) x += " w:before=\"" + std::to_string(p.spBefore) + "\"";
        if (p.spAfter > 0 || was[2]) x += " w:after=\"" + std::to_string(p.spAfter) + "\"";
        if (p.line > 0) x += " w:line=\"" + std::to_string(p.line) + "\" w:lineRule=\"auto\"";
        if (x.size() > 10) kids.push_back({21, x + "/>"});
    }
    int left = 0, first = 0;
    if (!p.ind.empty()) ReadInd(p.ind, left, first);
    if (!p.ind.empty() && (p.list != LT_NONE || (left == p.indLeft && first == p.indFirst))) kids.push_back({22, p.ind});
    else if (p.list == LT_NONE && (p.indLeft || p.indFirst || left || first)) {
        std::string x = "<w:ind w:left=\"" + std::to_string(p.indLeft) + "\"";
        if (p.indFirst > 0) x += " w:firstLine=\"" + std::to_string(p.indFirst) + "\"";
        else if (p.indFirst < 0) x += " w:hanging=\"" + std::to_string(-p.indFirst) + "\"";
        kids.push_back({22, x + "/>"});
    }
    if (!p.jc.empty() && AlignOfWord(AttrOf(p.jc, "w:val")) == p.align) kids.push_back({26, p.jc});
    else if (p.align != d.AlignOf(style)) {
        const char* v = p.align == AL_CENTER ? "center" : p.align == AL_RIGHT ? "right" : p.align == AL_JUSTIFY ? "both" : "left";
        kids.push_back({26, std::string("<w:jc w:val=\"") + v + "\"/>"});
    }
    if (!p.sectPr.empty()) kids.push_back({34, PatchSectPr(s, p.sectPr)});
    std::stable_sort(kids.begin(), kids.end(), [](auto& a, auto& b) { return a.first < b.first; });
    if (kids.empty()) return "";
    std::string x = "<w:pPr>";
    for (auto& k : kids) x += k.second;
    return x + "</w:pPr>";
}

std::string ParaXml(SaveCtx& s, const Para& p, bool pageStart) {
    Document& d = s.d;
    std::string x = "<w:p>" + ParaPropsXml(s, p);
    if (p.brBefore) x += "<w:r><w:br w:type=\"page\"/></w:r>";
    if (pageStart) x += kMarker;
    x += RunsXml(s, p.runs, p.heading ? 0 : d.LookOfPara(p.styleId), p.heading > 0, p.marks);
    if (p.brAfter) x += "<w:r><w:br w:type=\"page\"/></w:r>";
    return x + "</w:p>";
}

// Put Word's "page starts here" mark into the first paragraph of raw XML.
void InsertMarker(std::string& x) {
    XmlReader r(x);
    XTok t;
    while (r.Next(t)) {
        if (t.type == XTok::START && t.name == "w:p") {
            if (t.selfClose) {
                x.replace(t.begin, t.end - t.begin, std::string("<w:p>") + kMarker + "</w:p>");
                return;
            }
            size_t at = t.end;
            XTok u;
            size_t save = r.Pos();
            while (r.Next(u) && u.type == XTok::TEXT) {}
            if (u.type == XTok::START && u.name == "w:pPr") at = r.SkipElement(u);
            else r.Seek(save);
            // after a page break at the start, as Word writes it
            static const std::string br = "<w:r><w:br w:type=\"page\"/></w:r>";
            if (x.compare(at, br.size(), br) == 0) at += br.size();
            x.insert(at, kMarker);
            return;
        }
    }
}

int RPrOrder(const std::string& n) {
    static const char* order[] = {"w:rStyle", "w:rFonts", "w:b", "w:bCs", "w:i", "w:iCs", "w:caps", "w:smallCaps",
                                  "w:strike", "w:dstrike", "w:outline", "w:shadow", "w:emboss", "w:imprint",
                                  "w:noProof", "w:snapToGrid", "w:vanish", "w:webHidden", "w:color", "w:spacing",
                                  "w:w", "w:kern", "w:position", "w:sz", "w:szCs", "w:highlight", "w:u", "w:effect",
                                  "w:bdr", "w:shd", "w:fitText", "w:vertAlign", "w:rtl", "w:cs", "w:em", "w:lang",
                                  "w:eastAsianLayout", "w:specVanish", "w:oMath", "w:rPrChange"};
    const int count = (int)(sizeof(order) / sizeof(order[0]));
    for (int i = 0; i < count; ++i) if (n == order[i]) return i;
    return count;
}

// The original XML of one run with the format changes put into its w:rPr.
std::string ChangedRun(const Document& d, const std::string& run, const std::vector<RunChange>& changes, int heading, uint8_t under) {
    std::string start;
    auto kids = SplitElement(run, start);
    bool text = false, note = false;
    for (auto& [n, x] : kids) {
        if (n == "w:t" || n == "w:tab" || n == "w:br" || n == "w:cr" || n == "w:sym" || n == "w:noBreakHyphen") text = true;
        else if (n == "w:footnoteReference" || n == "w:endnoteReference") note = true;
        else if (n == "w:drawing" || n == "w:pict" || n == "w:object" || n == "mc:AlternateContent") return run;
    }
    if (!text) return run;
    std::string propStart = "<w:rPr>";
    std::vector<std::pair<std::string, std::string>> props;
    bool had = !kids.empty() && kids[0].first == "w:rPr";
    if (had) props = SplitElement(kids[0].second, propStart);
    auto drop = [&](std::initializer_list<const char*> names) {
        props.erase(std::remove_if(props.begin(), props.end(), [&](const std::pair<std::string, std::string>& k) {
            for (const char* n : names) if (k.first == n) return true;
            return false;
        }), props.end());
    };
    auto add = [&](const char* name, const std::string& attr) {
        props.push_back({name, std::string("<") + name + attr + "/>"});
    };
    for (auto& k : props) if (k.first == "w:rStyle") {
        auto s = d.styleLook.find(AttrOf(k.second, "w:val"));
        if (s != d.styleLook.end()) under |= s->second.on;
    }
    for (const RunChange& c : changes) {
        if (c.mask & RF_BOLD) {
            drop({"w:b", "w:bCs"});
            if ((c.flags & RF_BOLD) && !heading) { add("w:b", ""); add("w:bCs", ""); }
            else if ((under & RF_BOLD) && !heading) { add("w:b", " w:val=\"0\""); add("w:bCs", " w:val=\"0\""); }
        }
        if (c.mask & RF_ITALIC) {
            drop({"w:i", "w:iCs"});
            if (c.flags & RF_ITALIC) { add("w:i", ""); add("w:iCs", ""); }
            else if (under & RF_ITALIC) { add("w:i", " w:val=\"0\""); add("w:iCs", " w:val=\"0\""); }
        }
        if (c.mask & RF_UNDERLINE) {
            drop({"w:u"});
            if (c.flags & RF_UNDERLINE) add("w:u", " w:val=\"single\"");
            else if (under & RF_UNDERLINE) add("w:u", " w:val=\"none\"");
        }
        if (c.mask & RF_STRIKE) {
            drop({"w:strike", "w:dstrike"});
            if (c.flags & RF_STRIKE) add("w:strike", "");
            else if (under & RF_STRIKE) add("w:strike", " w:val=\"0\"");
        }
        if ((c.mask & (RF_SUPER | RF_SUB)) && !note) {
            drop({"w:vertAlign"});
            if (c.flags & RF_SUPER) add("w:vertAlign", " w:val=\"superscript\"");
            else if (c.flags & RF_SUB) add("w:vertAlign", " w:val=\"subscript\"");
        }
        if (c.setFont) {
            std::string f = XmlEscapeW(c.font, true);
            drop({"w:rFonts"});
            add("w:rFonts", " w:ascii=\"" + f + "\" w:hAnsi=\"" + f + "\" w:cs=\"" + f + "\"");
        }
        if (c.setSize) {
            drop({"w:sz", "w:szCs"});
            std::string v = " w:val=\"" + std::to_string(c.halfPts) + "\"";
            if (c.halfPts) { add("w:sz", v); add("w:szCs", v); }
        }
        if (c.step) {
            int now = 0;
            for (auto& k : props) if (k.first == "w:sz") now = ToInt(AttrOf(k.second, "w:val"));
            if (now <= 0) now = HeadingHalfPts(heading, c.base);
            drop({"w:sz", "w:szCs"});
            std::string v = " w:val=\"" + std::to_string(StepSize((uint16_t)now, c.step)) + "\"";
            add("w:sz", v);
            add("w:szCs", v);
        }
        if (c.setColor) {
            drop({"w:color"});
            char buf[32];
            snprintf(buf, sizeof buf, " w:val=\"%06X\"", (unsigned)(c.color & 0xFFFFFF));
            if (c.color != kAutoColor) add("w:color", buf);
        }
    }
    std::stable_sort(props.begin(), props.end(), [](auto& a, auto& b) { return RPrOrder(a.first) < RPrOrder(b.first); });
    std::string x = start;
    if (!props.empty()) {
        x += propStart;
        for (auto& k : props) x += k.second;
        x += "</w:rPr>";
    }
    for (size_t i = had ? 1 : 0; i < kids.size(); ++i) x += kids[i].second;
    return x + "</w:r>";
}

// The original XML of a block with the format given to the whole document put into it. Only
// the paragraph properties and the run properties change; everything else stays as it was.
// Returns "" when the XML and the model do not have the same paragraphs.
std::string ChangedXml(SaveCtx& s, const Block& b) {
    std::vector<const Para*> paras;
    if (b.isTable) {
        for (int r = 0; r < (int)b.t.rows.size(); ++r)
            for (size_t c = 0; c < b.t.rows[r].size(); ++c)
                if (!RowHasProps(b.t, r) || !b.t.props[r].covered[c])
                    for (auto& p : b.t.rows[r][c]) paras.push_back(&p);
    } else paras.push_back(&b.p);
    const std::string& src = b.raw;
    std::string x;
    size_t copied = 0, k = 0;
    const Para* p = nullptr;  // the paragraph being read
    XmlReader r(src);
    XTok t;
    auto copyTo = [&](size_t at) { x.append(src, copied, at - copied); copied = at; };
    while (r.Next(t)) {
        if (t.type == XTok::END) { if (t.name == "w:p") p = nullptr; continue; }
        if (t.type != XTok::START) continue;
        std::string_view n = t.name;
        if (n == "w:p") {
            if (k >= paras.size()) return "";
            const Para* np = paras[k++];
            if (!t.selfClose) p = np;
            if (!b.paraChanged) continue;
            std::string props = ParaPropsXml(s, *np);
            if (t.selfClose) {
                if (props.empty()) continue;
                copyTo(t.begin);
                std::string tag = src.substr(t.begin, t.end - t.begin);
                x += tag.substr(0, tag.rfind('/')) + ">" + props + "</w:p>";
                copied = t.end;
                continue;
            }
            size_t at = t.end;
            copyTo(at);
            x += props;
            XTok u;
            while (r.Next(u) && u.type == XTok::TEXT) {}
            if (u.type == XTok::START && u.name == "w:pPr") copied = r.SkipElement(u);  // the old ones
            else r.Seek(at);
            continue;
        }
        if (!p) {
            if (n == "w:tblPr" || n == "w:tblGrid" || n == "w:tblPrEx" || n == "w:trPr" || n == "w:tcPr") r.SkipElement(t);
            continue;
        }
        if (n == "w:r") {
            size_t b0 = t.begin, e = r.SkipElement(t);
            if (t.selfClose || b.runChanges.empty()) continue;
            std::string run = src.substr(b0, e - b0), nr = ChangedRun(s.d, run, b.runChanges, p->heading, p->heading ? 0 : s.d.LookOfPara(p->styleId));
            if (nr == run) continue;
            copyTo(b0);
            x += nr;
            copied = e;
            continue;
        }
        // the same containers as ParseInline reads
        if (n == "w:hyperlink" || n == "w:smartTag" || n == "w:customXml" || n == "w:sdt" || n == "w:sdtContent" ||
            n == "w:ins" || n == "w:moveTo" || n == "w:fldSimple" || n == "w:dir" || n == "w:bdo") continue;
        r.SkipElement(t);
    }
    if (k != paras.size()) return "";
    copyTo(src.size());
    return x;
}

// Notes and objects that raw XML has in it still have to be written.
void VisitRaw(SaveCtx& s, const Para& p) {
    for (auto& r : p.runs) {
        if (r.kind == RK_NOTE && r.ref >= 0 && r.ref < (int)s.d.notes.size()) {
            Note& n = s.d.notes[r.ref];
            int kind = n.endnote ? 1 : 0;
            if (!s.notesSeen.count(r.ref)) {
                s.notesSeen.insert(r.ref);
                s.writtenId[r.ref] = n.id;
                s.noteOrder[kind].push_back(r.ref);
            }
        } else if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)s.d.objs.size()) {
            Obj& o = s.d.objs[r.ref];
            s.objSeen.insert(r.ref);
            if (o.kind == OK_COMMENT && o.dirty && !o.isNew) s.comments.push_back(o);
            if (o.kind == OK_CHART && o.dirty && !o.chartPart.empty()) s.newParts[o.chartPart] = ChartXml(o.chart);
        }
    }
}

std::string RawXml(SaveCtx& s, const Block& b, const std::string& raw, bool pageStart) {
    std::string x = raw;
    ReplaceAll(x, kMarker, "");
    ReplaceAll(x, "<w:lastRenderedPageBreak/>", "");
    if (!b.isTable && !b.p.sectPr.empty()) {
        std::string patched = PatchSectPr(s, b.p.sectPr);
        if (patched != b.p.sectPr) {
            size_t at = x.find(b.p.sectPr);
            if (at != std::string::npos) x.replace(at, b.p.sectPr.size(), patched);
        }
    }
    auto visit = [&](const Para& p) { VisitRaw(s, p); };
    if (b.isTable) { for (auto& row : b.t.rows) for (auto& c : row) for (auto& p : c) visit(p); }
    else visit(b.p);
    if (pageStart) InsertMarker(x);
    return x;
}

// Is what the file has for this cell still all there is to say?
bool CellAsItWas(SaveCtx& s, const Table::RowProps& p, size_t c, const std::vector<Para>& cell) {
    if (c >= p.raw.size() || c >= p.sign.size() || p.raw[c].empty() || CellSign(cell) != p.sign[c]) return false;
    for (auto& q : cell) for (auto& r : q.runs) {
        if (r.kind == RK_NOTE && (r.ref < 0 || r.ref >= (int)s.d.notes.size() || s.d.notes[r.ref].id <= 0 || s.notesSeen.count(r.ref))) return false;
        if (r.kind == RK_OBJECT && (r.ref < 0 || r.ref >= (int)s.d.objs.size() || s.d.objs[r.ref].isNew || s.d.objs[r.ref].dirty || s.objSeen.count(r.ref))) return false;
    }
    return true;
}
std::string TableXml(SaveCtx& s, const Table& t, bool pageStart) {
    size_t cols = std::max<size_t>(1, t.Columns());
    int textW = std::max(1440, s.d.page.width - s.d.page.left - s.d.page.right);
    int cw = (int)(textW / (int)cols);
    std::string x = "<w:tbl>";
    if (!t.tblPr.empty()) x += t.tblPr;
    else {
        x += "<w:tblPr>";
        if (s.d.styleIds.count("TableGrid")) x += "<w:tblStyle w:val=\"TableGrid\"/>";
        x += "<w:tblW w:w=\"0\" w:type=\"auto\"/><w:tblBorders>";
        for (const char* side : {"top", "left", "bottom", "right", "insideH", "insideV"})
            x += std::string("<w:") + side + " w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>";
        x += "</w:tblBorders><w:tblLook w:val=\"04A0\" w:firstRow=\"1\" w:lastRow=\"0\" w:firstColumn=\"1\" "
             "w:lastColumn=\"0\" w:noHBand=\"0\" w:noVBand=\"1\"/></w:tblPr>";
    }
    size_t gridCols = 0;
    for (size_t p = t.tblGrid.find("<w:gridCol"); p != std::string::npos; p = t.tblGrid.find("<w:gridCol", p + 1)) ++gridCols;
    auto rowProps = [&](size_t r) { return RowHasProps(t, (int)r) ? &t.props[r] : nullptr; };
    bool kept = false;  // some rows keep the cells of the file
    for (size_t r = 0; r < t.rows.size(); ++r) kept = kept || rowProps(r);
    size_t grid = kept ? std::max(cols, gridCols) : cols;
    if (gridCols == grid) x += t.tblGrid;
    else {
        x += "<w:tblGrid>";
        for (size_t c = 0; c < grid; ++c) x += "<w:gridCol w:w=\"" + std::to_string(textW / (int)grid) + "\"/>";
        x += "</w:tblGrid>";
    }
    bool first = true;
    for (size_t r = 0; r < t.rows.size(); ++r) {
        auto& row = t.rows[r];
        const Table::RowProps* rp = rowProps(r);
        x += "<w:tr>";
        if (rp) x += rp->tr;
        size_t cells = rp ? row.size() : cols;
        for (size_t c = 0; c < cells; ++c) {
            if (rp && rp->covered[c]) continue;
            x += "<w:tc>";
            if (rp) x += rp->tc[c];
            else {
                x += "<w:tcPr><w:tcW w:w=\"" + std::to_string(cw) + "\" w:type=\"dxa\"/>";
                if (c + 1 == cells && grid > cells) x += "<w:gridSpan w:val=\"" + std::to_string(grid - cells + 1) + "\"/>";
                x += "</w:tcPr>";
            }
            if (rp && c < row.size() && CellAsItWas(s, *rp, c, row[c])) {
                std::string in = rp->raw[c];
                ReplaceAll(in, kMarker, "");
                ReplaceAll(in, "<w:lastRenderedPageBreak/>", "");
                for (auto& p : row[c]) VisitRaw(s, p);
                if (first && pageStart) InsertMarker(in);
                first = false;
                x += in;
            } else if (c < row.size() && !row[c].empty()) {
                for (auto& p : row[c]) { x += ParaXml(s, p, first && pageStart); first = false; }
            } else {
                x += first && pageStart ? std::string("<w:p>") + kMarker + "</w:p>" : "<w:p/>";
                first = false;
            }
            x += "</w:tc>";
        }
        x += "</w:tr>";
    }
    return x + "</w:tbl>";
}

std::string NoteXml(SaveCtx& s, const Note& n, int id) {
    int kind = n.endnote ? 1 : 0;
    const char* tag = kind ? "w:endnote" : "w:footnote";
    if (!n.dirty && n.id == id && !n.raw.empty()) return n.raw;
    std::string pstyle = kind ? "EndnoteText" : "FootnoteText";
    std::string rstyle = kind ? "EndnoteReference" : "FootnoteReference";
    std::string x = std::string("<") + tag + " w:id=\"" + std::to_string(id) + "\">";
    std::vector<Para> paras = n.paras;
    if (paras.empty()) paras.emplace_back();
    for (size_t i = 0; i < paras.size(); ++i) {
        x += "<w:p>";
        if (s.d.styleIds.count(pstyle)) x += "<w:pPr><w:pStyle w:val=\"" + pstyle + "\"/></w:pPr>";
        if (i == 0) {
            x += "<w:r><w:rPr>" + (s.d.styleIds.count(rstyle) ? "<w:rStyle w:val=\"" + rstyle + "\"/>"
                                                              : std::string("<w:vertAlign w:val=\"superscript\"/>")) +
                 "</w:rPr><w:" + (kind ? "endnoteRef" : "footnoteRef") + "/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>";
            std::vector<Run> runs = paras[0].runs;
            while (!runs.empty() && runs[0].kind == RK_TEXT) {
                size_t a = runs[0].text.find_first_not_of(L" ");
                if (a == std::wstring::npos) { runs.erase(runs.begin()); continue; }
                runs[0].text = runs[0].text.substr(a);
                break;
            }
            x += RunsXml(s, runs);
        } else {
            x += RunsXml(s, paras[i].runs);
        }
        x += "</w:p>";
    }
    return x + "</" + tag + ">";
}

// A range of a comment that lost one of its ends, because the paragraph with it was changed, or whose
// comment was deleted.
std::string CleanRanges(const std::string& x, const std::set<std::string>& bad) {
    std::string o;
    size_t done = 0;
    XmlReader r(x);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START || (t.name != "w:commentRangeStart" && t.name != "w:commentRangeEnd") || !bad.count(std::string(t.Attr("w:id")))) continue;
        size_t b = t.begin, e = r.SkipElement(t);
        o.append(x, done, b - done);
        done = e;
    }
    return o + x.substr(done);
}

// Marks that go together (the beginning and the end of a bookmark or a field) where one of them went away with its paragraph, or
// came twice: what is left of them goes too, since Word does not open a file with half a field.
void BalanceMarks(std::vector<std::string>& xml) {
    struct Piece { size_t block, b, e; };
    std::vector<Piece> gone;
    std::map<std::string, std::vector<Piece>> open;  // by kind and number
    std::set<std::string> done;
    struct Field { std::vector<Piece> parts; bool result = false; };
    std::vector<Field> fields;
    for (size_t i = 0; i < xml.size(); ++i) {
        const std::string& x = xml[i];
        if (x.find("w:fldChar") == std::string::npos && x.find("w:bookmark") == std::string::npos && x.find("RangeStart") == std::string::npos && x.find("RangeEnd") == std::string::npos && x.find("w:perm") == std::string::npos) continue;
        XmlReader r(x);
        XTok t;
        while (r.Next(t)) {
            if (t.type != XTok::START) continue;
            std::string n(t.name);
            if (n == "w:drawing" || n == "w:pict" || n == "w:object" || n == "mc:AlternateContent") { r.SkipElement(t); continue; }  // with a text of its own
            if (n == "w:fldChar") {
                std::string ty(t.Attr("w:fldCharType"));
                Piece p{i, t.begin, t.end};
                p.e = r.SkipElement(t);
                if (ty == "begin") { fields.emplace_back(); fields.back().parts.push_back(p); }
                else if (fields.empty()) gone.push_back(p);
                else if (ty == "separate") { if (fields.back().result) gone.push_back(p); else { fields.back().parts.push_back(p); fields.back().result = true; } }
                else fields.pop_back();
                continue;
            }
            if (n == "w:instrText") {
                Piece p{i, t.begin, t.end};
                p.e = r.SkipElement(t);
                if (fields.empty()) gone.push_back(p); else fields.back().parts.push_back(p);
                continue;
            }
            for (const char* k : {"w:bookmark", "w:moveFromRange", "w:moveToRange", "w:perm"}) {
                std::string kind = k;
                if (n != kind + "Start" && n != kind + "End") continue;
                Piece p{i, t.begin, t.end};
                std::string key = kind + std::string(t.Attr("w:id"));
                p.e = r.SkipElement(t);
                auto& o = open[key];
                if (n == kind + "Start") { if (done.count(key) || !o.empty()) gone.push_back(p); else o.push_back(p); }
                else if (o.empty()) gone.push_back(p);
                else { o.clear(); done.insert(key); }
            }
        }
    }
    for (auto& f : fields) gone.insert(gone.end(), f.parts.begin(), f.parts.end());
    for (auto& o : open) gone.insert(gone.end(), o.second.begin(), o.second.end());
    std::sort(gone.begin(), gone.end(), [](const Piece& a, const Piece& b) { return a.block != b.block ? a.block > b.block : a.b > b.b; });
    for (auto& p : gone) xml[p.block].erase(p.b, p.e - p.b);
}

// The part with the comments: changed and new ones are written, ones that are no longer in the text leave it.
std::string CommentsXml(SaveCtx& s, const std::string& old) {
    std::map<int, const Obj*> put;
    for (auto& c : s.comments) put[c.comment] = &c;
    std::set<int> gone;
    for (size_t i = 0; i < s.d.objs.size(); ++i) if (s.d.objs[i].kind == OK_COMMENT && !s.d.objs[i].isNew) gone.insert(s.d.objs[i].comment);
    for (int i : s.objSeen) if (s.d.objs[i].kind == OK_COMMENT) gone.erase(s.d.objs[i].comment);
    if (put.empty() && gone.empty()) return "";
    for (int id : gone) s.badRanges.insert(std::to_string(id));
    auto body = [](const std::wstring& text, const std::string& lastId) {
        std::string x;
        std::vector<std::wstring> lines(1);
        for (wchar_t c : text) if (c == L'\n') lines.emplace_back(); else if (c != L'\r') lines.back() += c;
        for (size_t i = 0; i < lines.size(); ++i)
            x += "<w:p" + (i + 1 == lines.size() ? lastId : "") + "><w:r><w:t xml:space=\"preserve\">" + XmlEscapeW(lines[i]) + "</w:t></w:r></w:p>";
        return x;
    };
    std::string x = old.empty() ? std::string(kXmlHead) + "<w:comments xmlns:w=\"" + kNsW + "\"></w:comments>" : old, o;
    size_t done = 0, end = std::string::npos;
    XmlReader r(x);
    XTok t;
    std::string root;
    while (r.Next(t)) {
        if (t.type == XTok::END && t.name == "w:comments") { end = t.begin; break; }
        if (t.type != XTok::START) continue;
        if (t.name == "w:comments" && t.selfClose) { root = x.substr(t.begin, t.end - t.begin); root.replace(root.rfind('/'), 1, ""); o += x.substr(0, t.begin) + root; done = t.end; end = t.end; break; }
        if (t.name != "w:comment") continue;
        int id = ToInt(t.Attr("w:id"), -1);
        size_t b = t.begin, head = t.end, e = r.SkipElement(t);
        auto it = put.find(id);
        if (it == put.end() && !gone.count(id)) continue;
        o.append(x, done, b - done);
        done = e;
        if (it == put.end()) continue;
        // the answers of a conversation hang on the number of its last paragraph
        std::string para, in = x.substr(b, e - b);
        XmlReader q(in);
        XTok u;
        while (q.Next(u)) if (u.type == XTok::START && u.name == "w:p") para = u.Has("w14:paraId") ? " w14:paraId=\"" + std::string(u.Attr("w14:paraId")) + "\"" : "";
        o += x.substr(b, head - b) + body(it->second->text, para) + "</w:comment>";
        put.erase(it);
    }
    if (end == std::string::npos) end = x.size();
    o.append(x, done, end - done);
    for (auto& p : put) {
        std::wstring who = p.second->alt.empty() ? L"Accessible Office" : p.second->alt, ini;
        for (size_t i = 0; i < who.size() && ini.size() < 4; ++i) if (!i || who[i - 1] == L' ') ini += who[i];
        std::string date = p.second->when.size() == 10 ? " w:date=\"" + WideToUtf8(p.second->when) + "T00:00:00Z\"" : "";
        o += "<w:comment w:id=\"" + std::to_string(p.first) + "\" w:author=\"" + XmlEscapeW(who, true) + "\"" + date + " w:initials=\"" + XmlEscapeW(ini, true) + "\">" + body(p.second->text, "") + "</w:comment>";
    }
    return o + "</w:comments>";
}

void EnsureDefault(std::string& ct, const std::string& ext, const std::string& type) {
    XmlReader r(ct);
    XTok t;
    size_t at = std::string::npos;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        if (t.name == "Types") at = t.end;
        if (t.name == "Default" && _stricmp(std::string(t.Attr("Extension")).c_str(), ext.c_str()) == 0) return;
    }
    if (at != std::string::npos) ct.insert(at, "<Default Extension=\"" + ext + "\" ContentType=\"" + type + "\"/>");
}

void EnsureOverride(std::string& ct, const std::string& part, const std::string& type) {
    if (ct.find("PartName=\"/" + part + "\"") != std::string::npos) return;
    size_t at = ct.rfind("</Types>");
    if (at == std::string::npos) return;
    ct.insert(at, "<Override PartName=\"/" + part + "\" ContentType=\"" + type + "\"/>");
}

void EnsureNamespace(std::string& root, const char* prefix, const char* uri) {
    std::string decl = std::string("xmlns:") + prefix + "=";
    if (root.find(decl) != std::string::npos) return;
    size_t at = root.rfind('>');
    if (at == std::string::npos) return;
    if (at > 0 && root[at - 1] == '/') --at;
    root.insert(at, " " + decl + "\"" + uri + "\"");
}

bool WriteFileAtomic(const std::wstring& path, const zipx::Writer& w) {
    std::wstring tmp = path + L".awtmp";
    if (!w.Save(tmp)) { DeleteFileW(tmp.c_str()); return false; }
    if (!TakePlace(tmp, path)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

}  // namespace

// ---------------------------------------------------------------- public: new document
void NewDocument(Document& d) {
    std::wstring font = d.displayFont;
    d = Document();
    d.displayFont = font;
    d.blocks.emplace_back();
    d.rootTag = std::string("<w:document xmlns:w=\"") + kNsW + "\" xmlns:r=\"" + kNsR + "\" xmlns:wp=\"" + kNsWP +
                "\" xmlns:m=\"http://schemas.openxmlformats.org/officeDocument/2006/math\">";
    d.bodySectPr = "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1440\" w:right=\"1440\" "
                   "w:bottom=\"1440\" w:left=\"1440\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr>";
    d.relsPart = "word/_rels/document.xml.rels";
    d.stylesPart = "word/styles.xml";
    d.ownParts["[Content_Types].xml"] =
        std::string(kXmlHead) +
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>"
        "</Types>";
    d.ownParts["_rels/.rels"] =
        std::string(kXmlHead) +
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" + kRelType + "officeDocument\" Target=\"word/document.xml\"/></Relationships>";
    d.ownParts[d.relsPart] =
        std::string(kXmlHead) +
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"" + kRelType + "styles\" Target=\"styles.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"" + kRelType + "settings\" Target=\"settings.xml\"/></Relationships>";
    d.ownParts[d.stylesPart] = DefaultStyles(font);
    d.ownParts["word/settings.xml"] = std::string(kXmlHead) + "<w:settings xmlns:w=\"" + kNsW +
                                      "\"><w:defaultTabStop w:val=\"720\"/><w:characterSpacingControl w:val=\"doNotCompress\"/>"
                                      "<w:compat><w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat>"
                                      "</w:settings>";
    ParseStyles(d, d.ownParts[d.stylesPart]);
    Paginate(d, false);
}

// ---------------------------------------------------------------- public: load
static bool LoadParts(const std::shared_ptr<zipx::Reader>& pkg, Document& out, std::wstring& error);
static void DivideOwn(Document& d);
bool LoadDocx(const std::wstring& path, Document& out, std::wstring& error) {
    auto pkg = std::make_shared<zipx::Reader>();
    Origin from;
    if (!OpenOffice(path, OFFICE_WORD, *pkg, error, from)) return false;
    if (!LoadParts(pkg, out, error)) return false;
    out.origin = from;
    out.path = path;
    return true;
}
bool LoadDocxData(std::string data, Document& out, std::wstring& error) {
    auto pkg = std::make_shared<zipx::Reader>();
    if (!pkg->OpenData(std::move(data))) { error = L"This is not a Word document (.docx)."; return false; }
    return LoadParts(pkg, out, error);
}
static bool LoadParts(const std::shared_ptr<zipx::Reader>& pkg, Document& out, std::wstring& error) {
    Document d;
    d.displayFont = out.displayFont;
    std::string rootRels;
    if (pkg->Read("_rels/.rels", rootRels))
        for (auto& r : ParseRels(rootRels))
            if (EndsWith(r.type, "/officeDocument")) d.docPart = Resolve("", r.target);
    std::string docXml;
    if (!pkg->Read(d.docPart, docXml)) { error = L"This is not a Word document (.docx)."; return false; }
    std::string ct;
    pkg->Read("[Content_Types].xml", ct);
    d.ownParts["[Content_Types].xml"] = ct;
    d.relsPart = RelsOf(d.docPart);
    std::string relsXml;
    if (!pkg->Read(d.relsPart, relsXml))
        relsXml = std::string(kXmlHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"></Relationships>";
    d.ownParts[d.relsPart] = relsXml;
    std::string dir = PartDir(d.docPart);
    for (auto& r : ParseRels(relsXml)) {
        std::string target = r.external ? r.target : Resolve(dir, r.target);
        d.relTargets[r.id] = target;
        if (r.external) continue;
        if (EndsWith(r.type, "/styles")) d.stylesPart = target;
        else if (EndsWith(r.type, "/numbering")) d.numberingPart = target;
        else if (EndsWith(r.type, "/footnotes")) d.notesPart[0] = target;
        else if (EndsWith(r.type, "/endnotes")) d.notesPart[1] = target;
        else if (EndsWith(r.type, "/comments")) d.commentsPart = target;
    }
    std::string xml;
    if (!d.numberingPart.empty() && pkg->Read(d.numberingPart, xml)) { d.ownParts[d.numberingPart] = xml; ParseNumbering(d, xml); }
    if (!d.stylesPart.empty() && pkg->Read(d.stylesPart, xml)) { d.ownParts[d.stylesPart] = xml; ParseStyles(d, xml); }
    std::map<int, int> noteIndex[2];
    std::map<std::string, std::string> noRels;
    for (int k = 0; k < 2; ++k)
        if (!d.notesPart[k].empty() && pkg->Read(d.notesPart[k], xml)) ParseNotes(d, xml, k, noteIndex, noRels);

    Ctx c(d, docXml, noteIndex, &d.relTargets);
    XTok t;
    bool inRoot = false;
    while (c.r.Next(t)) {
        if (t.type != XTok::START) continue;
        if (!inRoot && t.name == "w:document") { d.rootTag = docXml.substr(t.begin, t.end - t.begin); inRoot = true; continue; }
        if (t.name == "w:body") { ParseBody(c); break; }
        size_t e = c.r.SkipElement(t);
        d.preBody += docXml.substr(t.begin, e - t.begin);
    }
    if (d.rootTag.empty()) { error = L"This is not a Word document (.docx)."; return false; }
    for (auto& o : d.objs) {
        if (o.kind != OK_CHART || o.chartPart.empty()) continue;
        if (pkg->Read(o.chartPart, xml)) ParseChartXml(xml, o.chart);
    }
    if (!d.commentsPart.empty() && pkg->Read(d.commentsPart, xml)) ReadComments(d, xml);
    ReadSectPr(d);
    d.hasWordPages = c.rendered > 0;
    if (d.blocks.empty()) { d.blocks.emplace_back(); }
    Paginate(d, true);
    d.pkg = pkg;
    DivideOwn(d);
    d.modified = false;
    out = std::move(d);
    return true;
}

// A paragraph of Word that is longer than a page stays whole, with its original XML. When writing it again gives the very same XML,
// as for one that was written here, nothing is lost by dividing it, and it is on two pages as before saving.
static void DivideOwn(Document& d) {
    double full = LinesPerPage(d);
    auto bare = [](std::string x) {
        ReplaceAll(x, kMarker, "");
        ReplaceAll(x, kMarkerInText, "");
        return x;
    };
    for (int p = 0; p < d.PageCount(); ++p) {
        if (PageLines(d, p) <= full) continue;
        bool any = false;
        for (int i = d.PageBegin(p); i < d.PageEnd(p); ++i) {
            Block& b = d.blocks[i];
            if (b.isTable || b.dirty || !b.p.rbInside || b.p.heading) continue;
            SaveCtx s(d);
            if (bare(b.raw) != bare(ParaXml(s, b.p, false))) continue;
            b.dirty = any = true;
        }
        if (any) FlowPages(d, p, full);
    }
}

// ---------------------------------------------------------------- public: save
static bool SaveParts(Document& d, const std::wstring& path, std::string* data, std::wstring& error);
bool SaveDocx(Document& d, const std::wstring& path, std::wstring& error) { return SaveParts(d, path, nullptr, error); }
bool SaveDocxData(const Document& d, std::string& data, std::wstring& error) { Document c = d; return SaveParts(c, L"", &data, error); }
static bool SaveParts(Document& d, const std::wstring& path, std::string* data, std::wstring& error) {
    SaveCtx s(d);
    std::string& relsXml = d.ownParts[d.relsPart];
    for (auto& r : ParseRels(relsXml)) s.relIds.insert(r.id);
    for (auto& n : d.notes) {
        int k = n.endnote ? 1 : 0;
        s.nextNoteId[k] = std::max(s.nextNoteId[k], n.id + 1);
    }

    // comments that stand in parts that are not read keep their numbers too
    std::string commentsXml;
    if (!d.commentsPart.empty() && d.pkg) {
        d.pkg->Read(d.commentsPart, commentsXml);
        XmlReader r(commentsXml);
        XTok t;
        while (r.Next(t)) if (t.type == XTok::START && t.name == "w:comment") s.nextComment = std::max(s.nextComment, ToInt(t.Attr("w:id"), -1) + 1);
    }

    // document.xml
    std::string root = d.rootTag;
    EnsureNamespace(root, "w", kNsW);
    EnsureNamespace(root, "r", kNsR);
    EnsureNamespace(root, "wp", kNsWP);
    std::string doc = std::string(kXmlHead) + root + d.preBody + "<w:body>";
    std::vector<std::string> blockXml(d.blocks.size());
    int page = 0;
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        while (page + 1 < d.PageCount() && d.pageStart[page + 1] <= (int)i) ++page;
        bool pageStart = i > 0 && d.pageStart[page] == (int)i;
        Block& b = d.blocks[i];
        std::string x;
        bool keep = !b.dirty && !b.raw.empty();
        if (!b.isTable && i + 1 < d.blocks.size() && !d.blocks[i + 1].isTable && d.blocks[i + 1].p.cont) {  // on two pages or more
            Para whole = b.p;
            size_t k = i + 1;
            for (; k < d.blocks.size() && !d.blocks[k].isTable && d.blocks[k].p.cont; ++k) {
                Para q = d.blocks[k].p;
                if (!q.runs.empty() && q.runs[0].kind == RK_TEXT) q.runs[0].text.insert(0, 1, kPageHere);
                JoinPara(whole, q);
            }
            x = ParaXml(s, whole, pageStart);
            ReplaceAll(x, WideToUtf8(std::wstring(1, kPageHere)), kMarkerInText);
            s.prevNewNumber = s.thisNewNumber;
            blockXml[i] = std::move(x);
            i = k - 1;
            continue;
        }
        if (keep && (b.paraChanged || !b.runChanges.empty())) {
            s.thisNewNumber = false;
            std::string changed = ChangedXml(s, b);
            keep = !changed.empty();
            if (keep) x = RawXml(s, b, changed, pageStart);
        } else if (keep) {
            x = RawXml(s, b, b.raw, pageStart);
            s.thisNewNumber = false;
        }
        if (keep) {}
        else if (b.isTable) { x = TableXml(s, b.t, pageStart); }
        else x = ParaXml(s, b.p, pageStart);
        s.prevNewNumber = s.thisNewNumber;
        blockXml[i] = std::move(x);
    }
    std::string newComments = CommentsXml(s, commentsXml);
    bool anyComment = !commentsXml.empty();
    if (anyComment) {
        std::map<std::string, int> ends;
        for (auto& x : blockXml) {
            if (x.find("commentRange") == std::string::npos) continue;
            XmlReader r(x);
            XTok t;
            while (r.Next(t)) if (t.type == XTok::START) { if (t.name == "w:commentRangeStart") ends[std::string(t.Attr("w:id"))] |= 1; else if (t.name == "w:commentRangeEnd") ends[std::string(t.Attr("w:id"))] |= 2; }
        }
        for (auto& e : ends) if (e.second != 3) s.badRanges.insert(e.first);
        if (!s.badRanges.empty()) for (auto& x : blockXml) if (x.find("commentRange") != std::string::npos) x = CleanRanges(x, s.badRanges);
    }
    BalanceMarks(blockXml);
    for (auto& x : blockXml) doc += x;
    if (d.blocks.empty() || d.blocks.back().isTable) doc += "<w:p/>";
    std::string sect = PatchSectPr(s, d.bodySectPr);
    doc += sect + "</w:body></w:document>";

    // notes
    std::string notesXml[2];
    std::vector<std::pair<int, int>> noteRawUpdate;  // note index, id
    for (int k = 0; k < 2; ++k) {
        bool any = !s.noteOrder[k].empty();
        if (!any && d.notesPart[k].empty()) continue;
        std::string root2 = d.notesRoot[k];
        if (root2.empty())
            root2 = std::string("<") + (k ? "w:endnotes" : "w:footnotes") + " xmlns:w=\"" + kNsW + "\" xmlns:r=\"" + kNsR + "\">";
        EnsureNamespace(root2, "r", kNsR);
        std::string x = std::string(kXmlHead) + root2;
        if (d.specialNotes[k].empty()) {
            const char* tag = k ? "w:endnote" : "w:footnote";
            x += std::string("<") + tag + " w:type=\"separator\" w:id=\"-1\"><w:p><w:pPr><w:spacing w:after=\"0\" "
                 "w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:r><w:separator/></w:r></w:p></" + tag + ">";
            x += std::string("<") + tag + " w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:pPr><w:spacing "
                 "w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/></w:pPr><w:r><w:continuationSeparator/></w:r></w:p></" + tag + ">";
        } else {
            for (auto& sp : d.specialNotes[k]) x += sp;
        }
        for (int idx : s.noteOrder[k]) {
            if (idx >= 0) {
                int id = s.writtenId[idx];
                x += NoteXml(s, d.notes[idx], id);
                noteRawUpdate.push_back({idx, id});
            } else {
                Note& c = s.clones[-idx - 1];
                x += NoteXml(s, c, c.id);
            }
        }
        x += std::string("</") + (k ? "w:endnotes" : "w:footnotes") + ">";
        notesXml[k] = x;
    }

    // relationships, parts, content types
    std::string& ct = d.ownParts["[Content_Types].xml"];
    std::string newCt = ct;
    std::string notesPartName[2] = {d.notesPart[0], d.notesPart[1]};
    for (int k = 0; k < 2; ++k) {
        if (notesXml[k].empty() || !notesPartName[k].empty()) continue;
        notesPartName[k] = k ? "word/endnotes.xml" : "word/footnotes.xml";
        s.NewRel(k ? "endnotes" : "footnotes", notesPartName[k].substr(5), false);
    }
    for (int k = 0; k < 2; ++k)
        if (!notesXml[k].empty())
            EnsureOverride(newCt, notesPartName[k],
                           std::string("application/vnd.openxmlformats-officedocument.wordprocessingml.") +
                               (k ? "endnotes" : "footnotes") + "+xml");
    std::map<std::string, std::string> parts = s.newParts;  // name -> content
    std::string stylesXml = d.stylesPart.empty() ? std::string() : d.ownParts[d.stylesPart];
    if (!s.newStyles.empty()) {
        if (stylesXml.empty()) {
            d.stylesPart = "word/styles.xml";
            stylesXml = std::string(kXmlHead) + "<w:styles xmlns:w=\"" + kNsW + "\"></w:styles>";
            s.NewRel("styles", "styles.xml", false);
            EnsureOverride(newCt, d.stylesPart, "application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml");
        }
        size_t at = stylesXml.rfind("</w:styles>");
        if (at != std::string::npos) stylesXml.insert(at, s.newStyles);
    }
    std::string numberingXml = d.numberingPart.empty() ? std::string() : d.ownParts[d.numberingPart];
    std::string numberingName = d.numberingPart;
    if (!s.newAbs.empty() || !s.newNums.empty()) {
        if (numberingXml.empty()) {
            numberingName = "word/numbering.xml";
            numberingXml = std::string(kXmlHead) + "<w:numbering xmlns:w=\"" + kNsW + "\"></w:numbering>";
            s.NewRel("numbering", "numbering.xml", false);
            EnsureOverride(newCt, numberingName, "application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml");
        }
        size_t firstNum = std::string::npos;
        XmlReader r(numberingXml);
        XTok t;
        while (r.Next(t)) if (t.type == XTok::START && t.name == "w:num") { firstNum = t.begin; break; }
        size_t end = numberingXml.rfind("</w:numbering>");
        if (end != std::string::npos) numberingXml.insert(end, s.newNums);
        if (firstNum == std::string::npos) firstNum = numberingXml.rfind("</w:numbering>") - s.newNums.size();
        numberingXml.insert(firstNum, s.newAbs);
    }
    if (!newComments.empty()) {
        if (d.commentsPart.empty()) {
            d.commentsPart = s.UniquePart("word/comments", ".xml");
            s.NewRel("comments", d.commentsPart.substr(5), false);
            EnsureOverride(newCt, d.commentsPart, "application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml");
        }
        parts[d.commentsPart] = newComments;
    }
    for (auto& [ext, type] : s.defaults) EnsureDefault(newCt, ext, type);
    for (auto& [part, type] : s.overrides) EnsureOverride(newCt, part, type);
    std::string newRelsXml = relsXml;
    {
        size_t at = newRelsXml.rfind("</Relationships>");
        if (at != std::string::npos) newRelsXml.insert(at, s.newRels);
    }

    // write the package
    std::map<std::string, std::string> own;  // every part written from memory
    for (auto& [n, x] : d.ownParts) own[n] = x;
    own["[Content_Types].xml"] = newCt;
    own[d.relsPart] = newRelsXml;
    if (!stylesXml.empty()) own[d.stylesPart] = stylesXml;
    if (!numberingXml.empty()) own[numberingName] = numberingXml;
    own[d.docPart] = doc;
    for (int k = 0; k < 2; ++k) if (!notesXml[k].empty()) own[notesPartName[k]] = notesXml[k];
    for (auto& [n, x] : parts) own[n] = x;

    zipx::Writer w;
    w.password = d.origin.password;
    w.Add("[Content_Types].xml", newCt);
    std::set<std::string> written = {"[Content_Types].xml"};
    if (d.pkg) {
        for (auto& e : d.pkg->Entries()) {
            if (written.count(e.name)) continue;
            auto it = own.find(e.name);
            if (it != own.end()) { w.Add(e.name, it->second); written.insert(e.name); continue; }
            const uint8_t* raw;
            if (d.pkg->RawData(e, raw)) { w.AddRaw(e, raw); written.insert(e.name); }
        }
    }
    for (auto& [n, x] : own)
        if (!written.count(n)) { w.Add(n, x); written.insert(n); }
    if (data) { *data = w.Bytes(); return true; }
    if (!WriteFileAtomic(path, w)) {
        error = L"The file could not be saved. Check that it is not open in another program and that the folder can be written.";
        return false;
    }

    // the saved file is now the original
    for (auto& f : s.onSuccess) f();
    for (size_t i = 0; i < d.blocks.size(); ++i) {
        Block& b = d.blocks[i];
        bool part = !b.isTable && ((i > 0 && b.p.cont && !d.blocks[i - 1].isTable) || (i + 1 < d.blocks.size() && !d.blocks[i + 1].isTable && d.blocks[i + 1].p.cont));
        b.raw = part ? std::string() : std::move(blockXml[i]);
        b.dirty = part;
        b.runChanges.clear();
        b.paraChanged = false;
    }
    for (auto& [idx, id] : noteRawUpdate) {
        Note& n = d.notes[idx];
        n.id = id;
        std::string x = NoteXml(s, n, id);
        n.raw = x;
        n.dirty = false;
    }
    for (auto& o : d.objs) o.dirty = false;
    d.ownParts["[Content_Types].xml"] = newCt;
    d.ownParts[d.relsPart] = newRelsXml;
    if (!stylesXml.empty()) d.ownParts[d.stylesPart] = stylesXml;
    if (!numberingXml.empty()) { d.numberingPart = numberingName; d.ownParts[numberingName] = numberingXml; }
    for (int k = 0; k < 2; ++k) if (!notesXml[k].empty()) d.notesPart[k] = notesPartName[k];
    for (int k = 0; k < 2; ++k) {
        if (!notesXml[k].empty() && d.specialNotes[k].empty()) {
            // remember the separators that were just written
            Document tmp;
            std::map<int, int> ni[2];
            std::map<std::string, std::string> nr;
            ParseNotes(tmp, notesXml[k], k, ni, nr);
            d.specialNotes[k] = tmp.specialNotes[k];
            d.notesRoot[k] = tmp.notesRoot[k];
        }
    }
    for (auto& r : ParseRels(newRelsXml)) d.relTargets[r.id] = r.external ? r.target : Resolve(PartDir(d.docPart), r.target);
    d.page.changed = false;
    d.fnSet.changed = false;
    d.page.pageNumbers = 0;
    // parts written from memory now live in the file
    for (auto& [n, x] : parts) d.ownParts.erase(n);
    auto pkg = std::make_shared<zipx::Reader>();
    if (pkg->OpenData(w.Bytes())) d.pkg = pkg;
    // parts that are only kept in memory for a new document are in the file now
    d.ownParts.erase("_rels/.rels");
    d.ownParts.erase("word/settings.xml");
    d.bodySectPr = sect;
    d.path = path;
    d.modified = false;
    return true;
}
