// Saving a Word document as PDF: pages, headings, lists, tables, notes and pictures, with the structure for screen readers.
#include "pdfexport.h"

#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "app.h"
#include "chart.h"
#include "pdfui.h"
#include "slidedraw.h"
#include "xdom.h"
#include "xml.h"

using pdfw::Look;
using pdfw::Piece;
using xd::Node;

// ---------------------------------------------------------------- shared by the three
bool AskPdfName(HWND owner, const std::wstring& document, std::wstring& out) {
    if (g_autoTest) return false;
    wchar_t buf[MAX_PATH * 4] = {0};
    std::wstring base = document;
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > base.find_last_of(L"\\/") + 1) base.resize(dot);
    wcsncpy(buf, base.c_str(), MAX_PATH * 4 - 1);
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = owner;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    o.lpstrTitle = L"Save As PDF";
    o.lpstrFilter = L"PDF File (*.pdf)\0*.pdf\0";
    o.lpstrDefExt = L"pdf";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!FileDialog(&o, true)) return false;
    out = buf;
    if (!IsPdfPath(out)) out += L".pdf";
    return true;
}
LongWork::LongWork(HWND, const std::wstring& what) : what_(what) {
    began_ = looked_ = told_ = GetTickCount64();
    old_ = SetCursor(LoadCursor(nullptr, IDC_WAIT));
}
LongWork::~LongWork() { SetCursor(old_); }
bool LongWork::Go(int done, int all) {
    ULONGLONG now = GetTickCount64();
    if (g_autoTest || stopped || now - looked_ < 60) return !stopped;
    looked_ = now;
    MSG m;
    for (int i = 0; i < 100 && PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE); ++i) {
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); stopped = true; return false; }
        if (m.message == WM_KEYDOWN && m.wParam == VK_ESCAPE) { stopped = true; return false; }
        bool input = (m.message >= WM_KEYFIRST && m.message <= WM_KEYLAST) || (m.message >= WM_MOUSEFIRST && m.message <= WM_MOUSELAST) || m.message == WM_COMMAND || m.message == WM_SYSCOMMAND || m.message == WM_CLOSE || m.message == WM_NCLBUTTONDOWN;
        if (!input) DispatchMessageW(&m);
    }
    if (now - told_ > 5000) {
        told_ = now;
        SendSpeech(what_ + L", " + (all > 0 ? std::to_wstring(std::min(99, done * 100 / all)) + L" percent" : std::wstring(L"please wait")) + (now - began_ < 7000 ? L". Escape stops it" : L""), false);
    }
    return true;
}
bool FinishPdf(pdfw::Writer& w, LongWork& work, HWND owner, const std::wstring& path, std::wstring& said) {
    if (work.stopped) { said = L"Stopped. No PDF file was made."; return false; }
    std::wstring err;
    if (!w.Save(path, err)) { Msg(L"Could not save " + path + L".\n" + err, MB_ICONERROR, owner); said.clear(); return false; }
    size_t s = path.find_last_of(L"\\/");
    said = L"Saved as " + path.substr(s == std::wstring::npos ? 0 : s + 1) + L", " + std::to_wstring(w.Pages()) + (w.Pages() == 1 ? L" page." : L" pages.");
    return true;
}
std::wstring LanguageOf(const std::wstring& t) {
    static const wchar_t* const names[] = {L"hi-IN", L"bn-IN", L"pa-IN", L"gu-IN", L"or-IN", L"ta-IN", L"te-IN", L"kn-IN", L"ml-IN"};
    size_t n[10] = {0};
    for (wchar_t c : t) if (c >= 0x900 && c < 0xD80) ++n[(c - 0x900) / 0x80]; else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) ++n[9];
    int best = 9;
    for (int i = 0; i < 9; ++i) if (n[i] > n[best]) best = i;
    return best < 9 ? names[best] : n[9] ? L"en-IN" : L"";
}

// ---------------------------------------------------------------- styles and lists of the document
namespace {
struct Opt { bool on = false; double v = 0; void Set(double x) { on = true; v = x; } };
struct Props {  // what a style or a paragraph says; the rest comes from the style under it
    std::string based, numId;
    int numLevel = -1;
    std::wstring face;
    Opt size, bold, italic, underline, color, align, before, after, line, exact, left, first, right, keepNext, shade, context;
    void Over(const Props& o) {
        if (!o.face.empty()) face = o.face;
        if (!o.numId.empty()) numId = o.numId;
        if (o.numLevel >= 0) numLevel = o.numLevel;
        for (auto m : {&Props::size, &Props::bold, &Props::italic, &Props::underline, &Props::color, &Props::align, &Props::before, &Props::after, &Props::line, &Props::left, &Props::first, &Props::right, &Props::keepNext, &Props::shade, &Props::context})
            if ((o.*m).on) this->*m = o.*m;
        if (o.line.on || o.exact.on) exact = o.exact;
    }
};
bool Yes(const Node* n) { auto v = n->Attr("w:val"); return !(v == "0" || v == "false" || v == "off" || v == "none"); }
uint32_t Hex(std::string_view v) { return (uint32_t)strtoul(std::string(v).c_str(), nullptr, 16); }

struct Styles {
    std::map<std::string, Props> all;
    std::string normal;
    Props base;
    std::wstring minor, major;
    std::map<std::string, bool> tableLines;

    void ReadRun(const Node* r, Props& p) const {
        if (!r) return;
        if (const Node* f = r->Kid("w:rFonts")) {
            auto theme = f->Attr("w:asciiTheme");
            std::string_view a = f->Attr("w:ascii");
            if (a.empty()) a = f->Attr("w:hAnsi");
            if (!theme.empty() && !(theme[1] == 'a' ? major : minor).empty()) p.face = theme[1] == 'a' ? major : minor;
            else if (!a.empty()) p.face = Utf8ToWide(XmlUnescape(a));
        }
        if (auto n = r->Kid("w:sz")) p.size.Set(n->Num("w:val") / 2);
        if (auto n = r->Kid("w:b")) p.bold.Set(Yes(n));
        if (auto n = r->Kid("w:i")) p.italic.Set(Yes(n));
        if (auto n = r->Kid("w:u")) p.underline.Set(Yes(n));
        if (auto n = r->Kid("w:color")) if (n->Attr("w:val").size() == 6) p.color.Set(Hex(n->Attr("w:val")));
    }
    void ReadPara(const Node* r, Props& p) const {
        if (!r) return;
        if (auto n = r->Kid("w:jc")) { auto v = n->Attr("w:val"); p.align.Set(v == "center" ? 1 : v == "right" || v == "end" ? 2 : v == "both" || v == "distribute" ? 3 : 0); }
        if (auto n = r->Kid("w:spacing")) {
            if (n->Has("w:before")) p.before.Set(n->Num("w:before") / 20);
            if (n->Has("w:after")) p.after.Set(n->Num("w:after") / 20);
            if (n->Has("w:line")) { auto rule = n->Attr("w:lineRule"); if (rule.empty() || rule == "auto") p.line.Set(n->Num("w:line") / 240); else { p.line = Opt(); p.exact.Set(n->Num("w:line") / 20 * (rule == "exact" ? 1 : -1)); } }
        }
        if (auto n = r->Kid("w:ind")) {
            for (auto a : {"w:left", "w:start"}) if (n->Has(a)) p.left.Set(n->Num(a) / 20);
            for (auto a : {"w:right", "w:end"}) if (n->Has(a)) p.right.Set(n->Num(a) / 20);
            if (n->Has("w:firstLine")) p.first.Set(n->Num("w:firstLine") / 20);
            if (n->Has("w:hanging")) p.first.Set(-n->Num("w:hanging") / 20);
        }
        if (auto n = r->Kid("w:keepNext")) p.keepNext.Set(Yes(n));
        if (auto n = r->Kid("w:contextualSpacing")) p.context.Set(Yes(n));
        if (auto n = r->Kid("w:shd")) if (n->Attr("w:fill").size() == 6) p.shade.Set(Hex(n->Attr("w:fill")));
        if (auto n = r->Kid("w:numPr")) { if (auto x = n->Kid("w:numId")) p.numId = std::string(x->Attr("w:val")); if (auto x = n->Kid("w:ilvl")) p.numLevel = x->Int("w:val"); }
    }
    void Read(const std::string& xml, const std::string& theme) {
        if (auto t = xd::Parse(theme)) xd::Look(*t, [&](const Node& n) {
            if (n.Is("a:minorFont") || n.Is("a:majorFont")) { if (auto l = n.Kid("a:latin")) (n.Is("a:minorFont") ? minor : major) = Utf8ToWide(XmlUnescape(l->Attr("typeface"))); return false; }
            return true;
        });
        auto root = xd::Parse(xml);
        if (!root) return;
        if (auto d = root->Kid("w:docDefaults")) { ReadRun(d->Way({"w:rPrDefault", "w:rPr"}), base); ReadPara(d->Way({"w:pPrDefault", "w:pPr"}), base); }
        for (auto& k : root->kids) {
            if (!k->Is("w:style")) continue;
            std::string id = XmlUnescape(k->Attr("w:styleId"));
            if (k->Attr("w:type") == "table") {
                bool lines = false;
                if (auto b = k->Way({"w:tblPr", "w:tblBorders"})) for (auto& x : b->kids) lines |= x->Has("w:val") && x->Attr("w:val") != "nil" && x->Attr("w:val") != "none";
                tableLines[id] = lines;
                continue;
            }
            if (k->Attr("w:type") != "paragraph") continue;
            Props& p = all[id];
            if (auto b = k->Kid("w:basedOn")) p.based = XmlUnescape(b->Attr("w:val"));
            if (k->On("w:default")) normal = id;
            ReadRun(k->Kid("w:rPr"), p);
            ReadPara(k->Kid("w:pPr"), p);
        }
    }
    Props Of(const std::string& id) const {
        Props p = base;
        std::vector<const Props*> chain;
        std::string at = all.count(id) ? id : normal;
        for (int i = 0; i < 20 && all.count(at); ++i) { chain.push_back(&all.at(at)); at = chain.back()->based; }
        for (size_t i = chain.size(); i-- > 0;) p.Over(*chain[i]);
        return p;
    }
};

std::wstring Roman(int n, bool up) {
    static const struct { int v; const wchar_t* s; } r[] = {{1000, L"m"}, {900, L"cm"}, {500, L"d"}, {400, L"cd"}, {100, L"c"}, {90, L"xc"}, {50, L"l"}, {40, L"xl"}, {10, L"x"}, {9, L"ix"}, {5, L"v"}, {4, L"iv"}, {1, L"i"}};
    std::wstring d;
    for (auto& x : r) for (; n >= x.v; n -= x.v) d += x.s;
    if (up) for (auto& c : d) c = (wchar_t)towupper(c);
    return d;
}
std::wstring NumberIn(const std::string& f, int n) {
    if (f == "lowerRoman" || f == "upperRoman") return Roman(n, f[0] == 'u');
    if (f == "lowerLetter" || f == "upperLetter") return n < 1 ? L"" : std::wstring((size_t)(n - 1) / 26 + 1, (wchar_t)((f[0] == 'u' ? L'A' : L'a') + (n - 1) % 26));
    if (f == "none") return L"";
    std::wstring s = std::to_wstring(n);
    if (f == "decimalZero" && n < 10) s = L"0" + s;
    wchar_t zero = f == "hindiNumbers" ? 0x966 : f.rfind("kannada", 0) == 0 ? 0xCE6 : 0;
    if (zero) for (auto& c : s) c = (wchar_t)(zero + c - L'0');
    return s;
}
struct Lists {  // the numbers in front of list paragraphs
    struct Level { std::string fmt = "decimal"; std::wstring text; int start = 1; Opt left, first; };
    std::map<std::string, std::vector<Level>> abs;
    std::map<std::string, std::string> num;
    std::map<std::string, std::map<int, int>> starts;    // of a list that begins again
    std::map<std::string, std::vector<int>> now;
    std::map<std::string, bool> begun;

    void Read(const std::string& xml) {
        auto root = xd::Parse(xml);
        if (!root) return;
        for (auto& k : root->kids) {
            if (k->Is("w:abstractNum")) {
                auto& v = abs[std::string(k->Attr("w:abstractNumId"))];
                v.resize(9);
                for (auto& l : k->kids) {
                    int i = l->Int("w:ilvl");
                    if (!l->Is("w:lvl") || i < 0 || i > 8) continue;
                    if (auto x = l->Kid("w:numFmt")) v[i].fmt = std::string(x->Attr("w:val"));
                    if (auto x = l->Kid("w:lvlText")) v[i].text = Utf8ToWide(XmlUnescape(x->Attr("w:val")));
                    if (auto x = l->Kid("w:start")) v[i].start = x->Int("w:val", 1);
                    if (auto x = l->Way({"w:pPr", "w:ind"})) {
                        for (auto a : {"w:left", "w:start"}) if (x->Has(a)) v[i].left.Set(x->Num(a) / 20);
                        if (x->Has("w:hanging")) v[i].first.Set(-x->Num("w:hanging") / 20);
                        if (x->Has("w:firstLine")) v[i].first.Set(x->Num("w:firstLine") / 20);
                    }
                }
            } else if (k->Is("w:num")) {
                std::string id(k->Attr("w:numId"));
                if (auto x = k->Kid("w:abstractNumId")) num[id] = std::string(x->Attr("w:val"));
                for (auto& o : k->kids) if (o->Is("w:lvlOverride")) if (auto x = o->Kid("w:startOverride")) starts[id][o->Int("w:ilvl")] = x->Int("w:val", 1);
            }
        }
    }
    const Level* At(const std::string& id, int level) const { auto n = num.find(id); if (n == num.end()) return nullptr; auto a = abs.find(n->second); return a == abs.end() || level < 0 || level > 8 ? nullptr : &a->second[level]; }
    static std::wstring Bullet(const std::wstring& t, int level) {
        if (t.size() == 1 && t[0] < 0xF000 && t[0] != L'o') return t;
        return level % 3 == 1 ? L"\x25E6" : level % 3 == 2 ? L"\x25AA" : L"\x2022";
    }
    std::wstring Sign(const std::string& id, int level) {
        const Level* l = At(id, level);
        if (!l) return L"\x2022";
        if (l->fmt == "bullet") return Bullet(l->text, level);
        const std::string& a = num.at(id);
        auto& c = now[a];
        c.resize(9, INT_MIN);
        if (!begun[id]) { begun[id] = true; auto s = starts.find(id); if (s != starts.end()) for (auto& x : s->second) if (x.first >= 0 && x.first < 9) c[x.first] = x.second - 1; }
        c[level] = c[level] == INT_MIN ? l->start : c[level] + 1;
        for (int i = level + 1; i < 9; ++i) c[i] = INT_MIN;
        std::wstring s;
        for (size_t i = 0; i < l->text.size(); ++i) {
            if (l->text[i] == L'%' && i + 1 < l->text.size() && l->text[i + 1] >= L'1' && l->text[i + 1] <= L'9') {
                int k = l->text[++i] - L'1';
                s += NumberIn(abs[a][k].fmt, c[k] == INT_MIN ? abs[a][k].start : c[k]);
            } else s += l->text[i];
        }
        return s;
    }
};

// ---------------------------------------------------------------- the pages
struct Section {
    double w = 595.3, h = 841.9, top = 72, bottom = 72, left = 72, right = 72, head = 35, foot = 35;
    bool titlePage = false, newPage = true;
    int start = -1;
    std::string fmt = "decimal";
    std::string part[2][3];  // header, footer: default, first, even
};
struct Laid { pdfw::Para p; pdfw::Shape s; double before = 0, after = 0, lineMul = 1, lineExact = 0; std::map<int, int> links; Opt shade; };

class DocPdf {
public:
    DocPdf(const Document& d, pdfw::Writer& w, LongWork& work) : d_(d), w_(w), work_(work) {}
    void Write();

private:
    const Document& d_;
    pdfw::Writer& w_;
    LongWork& work_;
    Styles styles_;
    Lists lists_;
    Numbers nums_;
    std::vector<Section> secs_;
    int sec_ = 0, page_ = -1, printed_ = 0;
    std::vector<int> pageSec_, pageNo_;
    bool evenOdd_ = false;
    double y_ = 0, bottom_ = 0, topOf_ = 0, lastAfter_ = 0;
    std::string lastStyle_;
    struct NoteLine { std::shared_ptr<Laid> p; size_t line; int elem; int ref; };
    std::vector<NoteLine> notes_;           // at the foot of this page
    double notesH_ = 0;
    std::set<int> noted_;
    std::vector<int> ends_;                 // endnotes in their order
    std::vector<int> listAt_;               // open lists: elements L, by level
    std::map<std::string, int> imageOf_;
    std::map<int, std::pair<double, double>> hfHeight_;

    std::string PartData(const std::string& name) const { auto it = d_.ownParts.find(name); if (it != d_.ownParts.end()) return it->second; std::string s; if (d_.pkg && !name.empty()) d_.pkg->Read(name, s); return s; }
    Section ReadSection(const std::string& xml, const Section* was);
    Look Base(const Props& p) const;
    void Pieces(const std::vector<Run>& runs, const Look& base, bool heading, std::vector<Piece>& out);
    void Object(int ref, const Look& base, double maxW, double maxH, std::vector<Piece>& out);
    int PictureOf(const std::string& part, double w, double h, const double* cut);
    std::shared_ptr<Laid> Make(const ::Para& p, const std::string& raw, double width, bool cell, std::wstring* sign, Props* how);
    double High(const Laid& l, size_t i) const { double h = l.p.lines[i].up + l.p.lines[i].down; return l.lineExact > 0 ? l.lineExact : l.lineExact < 0 ? std::max(h, -l.lineExact) : h * l.lineMul; }
    double Base(const Laid& l, size_t i) const { double h = High(l, i), own = l.p.lines[i].up + l.p.lines[i].down; return l.p.lines[i].up + std::max(0.0, (h - own)) * 0.8 + std::min(0.0, h - own) * 0.8; }
    void NewPage();
    void EndPage(bool last);
    void Edges(int page);
    std::vector<std::shared_ptr<Laid>> EdgeText(const std::string& part, double width, const std::wstring& number, const std::wstring& count);
    double NoteHeight(const std::vector<int>& refs);
    void AddNotes(const std::vector<int>& refs, int parent);
    void Flow(Laid& l, int elem, int parent, bool keep, double x);
    void Paragraph(const Block& b);
    void TableOf(const Block& b);
    void NoteText(int ref, int elem, std::vector<NoteLine>& out);
    int ListElem(int level, bool bullet);
    double Room() const { return bottom_ - notesH_ - y_; }
    void Tag(int elem, const std::wstring& text) { std::wstring l = LanguageOf(text); if (!l.empty() && l != w_.language) w_.Lang(elem, l); }
};

Section DocPdf::ReadSection(const std::string& xml, const Section* was) {
    Section s;
    if (was) for (int i = 0; i < 2; ++i) for (int k = 0; k < 3; ++k) s.part[i][k] = was->part[i][k];  // the same as before unless it says so
    auto n = xd::Fragment(xml);
    if (!n) return s;
    if (auto x = n->Kid("w:pgSz")) { s.w = x->Num("w:w", s.w * 20) / 20; s.h = x->Num("w:h", s.h * 20) / 20; }
    if (auto x = n->Kid("w:pgMar")) {
        s.top = std::fabs(x->Num("w:top", 1440)) / 20;
        s.bottom = std::fabs(x->Num("w:bottom", 1440)) / 20;
        s.left = x->Num(x->Has("w:left") ? "w:left" : "w:start", 1440) / 20 + x->Num("w:gutter") / 20;
        s.right = x->Num(x->Has("w:right") ? "w:right" : "w:end", 1440) / 20;
        s.head = x->Num("w:header", 708) / 20;
        s.foot = x->Num("w:footer", 708) / 20;
    }
    if (s.w < 72 || s.h < 72 || s.w > 14400 || s.h > 14400) s.w = 595.3, s.h = 841.9;
    if (s.left + s.right > s.w - 36) s.left = s.right = s.w * 0.1;
    if (s.top + s.bottom > s.h - 36) s.top = s.bottom = s.h * 0.1;
    if (auto x = n->Kid("w:titlePg")) s.titlePage = Yes(x);
    if (auto x = n->Kid("w:type")) s.newPage = x->Attr("w:val") != "continuous";
    if (auto x = n->Kid("w:pgNumType")) { s.start = x->Int("w:start", -1); if (x->Has("w:fmt")) s.fmt = std::string(x->Attr("w:fmt")); }
    for (auto& k : n->kids) {
        bool head = k->Is("w:headerReference");
        if (!head && !k->Is("w:footerReference")) continue;
        auto t = k->Attr("w:type");
        auto it = d_.relTargets.find(std::string(k->Attr("r:id")));
        s.part[head ? 0 : 1][t == "first" ? 1 : t == "even" ? 2 : 0] = it == d_.relTargets.end() ? "" : it->second;
    }
    return s;
}
Look DocPdf::Base(const Props& p) const {
    Look k;
    k.face = p.face.empty() ? d_.displayFont : p.face;
    k.size = p.size.on ? p.size.v : 10;
    k.bold = p.bold.v != 0;
    k.italic = p.italic.v != 0;
    k.underline = p.underline.v != 0;
    k.color = p.color.on ? (uint32_t)p.color.v : 0;
    return k;
}
void DocPdf::Pieces(const std::vector<Run>& runs, const Look& base, bool heading, std::vector<Piece>& out) {
    const Section& s = secs_[sec_];
    for (auto& r : runs) {
        Piece q;
        q.look = base;
        if (r.kind == RK_NOTE) {
            if (r.ref < 0 || r.ref >= (int)d_.notes.size()) continue;
            bool end = d_.notes[r.ref].endnote;
            q.text = end ? Roman(nums_.note[r.ref], false) : NoteLabel(d_, nums_.note[r.ref], false);
            q.look.rise = base.size * 0.35;
            q.look.size = base.size * 0.65;
            q.look.underline = false;
            q.url = L"#note " + std::to_wstring(r.ref);
            q.note = r.ref;
            out.push_back(q);
            continue;
        }
        if (r.kind == RK_OBJECT) { Object(r.ref, base, s.w - s.left - s.right, (s.h - s.top - s.bottom) * 0.92, out); continue; }
        q.text = r.text;
        for (size_t i = 0; i < q.text.size();) if (q.text[i] == 0xAD || q.text[i] == 0xFEFF) q.text.erase(i, 1); else ++i;
        if (r.font >= 0 && r.font < (int)d_.fonts.size()) q.look.face = d_.fonts[r.font];
        if (r.halfPts) q.look.size = r.halfPts / 2.0;
        if (r.flags & RF_BOLD) q.look.bold = true;
        if (r.flags & RF_ITALIC) q.look.italic = true;
        if (r.flags & RF_UNDERLINE) q.look.underline = true;
        if (r.flags & RF_STRIKE) q.look.strike = true;
        if (r.color != kAutoColor) q.look.color = r.color;
        if (r.flags & RF_SUPER) { q.look.rise = q.look.size * 0.35; q.look.size *= 0.65; }
        if (r.flags & RF_SUB) { q.look.rise = -q.look.size * 0.12; q.look.size *= 0.65; }
        q.url = r.link;
        if (!r.link.empty() && r.link[0] != L'#' && r.color == kAutoColor && !heading) { q.look.color = kLinkColor; q.look.underline = true; }
        out.push_back(q);
    }
}
int DocPdf::PictureOf(const std::string& part, double w, double h, const double* cut) {
    std::string key = part;
    if (cut) for (int i = 0; i < 4; ++i) key += "|" + pdfw::Num(cut[i]);
    auto it = imageOf_.find(key);
    if (it != imageOf_.end()) return it->second;
    std::string data = PartData(part);
    if (data.size() > 2 && (unsigned char)data[0] == 0x1F && (unsigned char)data[1] == 0x8B) {  // .emz, .wmz: packed
        size_t at = 10;
        int fl = (unsigned char)data[3];
        if (fl & 4) at += 2 + ((unsigned char)data[at] | (unsigned char)data[at + 1] << 8);
        if (fl & 8) at = data.find('\0', at) + 1;
        std::string o;
        if (at < data.size() && zipx::Inflate((const uint8_t*)data.data() + at, data.size() - at, o, 0)) data = o;
    }
    return imageOf_[key] = data.empty() ? -1 : w_.Image(data, w, h, cut);
}
void DocPdf::Object(int ref, const Look& base, double maxW, double maxH, std::vector<Piece>& out) {
    if (ref < 0 || ref >= (int)d_.objs.size()) return;
    const Obj& o = d_.objs[ref];
    Piece q;
    q.look = base;
    double w = 0, h = 0;
    std::string rid;
    double cut[4] = {0, 0, 0, 0};
    XmlReader r(o.raw);
    XTok t;
    while (r.Next(t)) {
        if (t.type != XTok::START) continue;
        if (t.name == "wp:extent" && w == 0) { w = ToInt(t.Attr("cx")) / 12700.0; h = ToInt(t.Attr("cy")) / 12700.0; }
        else if (t.name == "a:blip" && rid.empty()) rid = std::string(t.Attr("r:embed"));
        else if (t.name == "v:imagedata" && rid.empty()) rid = std::string(t.Attr("r:id"));
        else if (t.name == "a:srcRect") { cut[0] = ToInt(t.Attr("l")) / 1e5; cut[1] = ToInt(t.Attr("t")) / 1e5; cut[2] = ToInt(t.Attr("r")) / 1e5; cut[3] = ToInt(t.Attr("b")) / 1e5; }
        else if (t.name == "v:shape" && w == 0) {
            std::string st(t.Attr("style"));
            for (auto k : {"width:", "height:"}) {
                size_t p = st.find(k);
                if (p == std::string::npos || (p && st[p - 1] != ';' && st[p - 1] != ' ')) continue;
                char* e;
                double v = strtod(st.c_str() + p + strlen(k), &e);
                if (!strncmp(e, "in", 2)) v *= 72; else if (!strncmp(e, "cm", 2)) v *= 72 / 2.54; else if (!strncmp(e, "mm", 2)) v *= 72 / 25.4;
                (k[0] == 'w' ? w : h) = v;
            }
        }
    }
    if (o.kind == OK_CHART) {
        if (w < 20 || h < 20) { w = 432; h = 252; }
        int pw = std::min(2000, (int)(w * 200 / 72)), ph = std::max(10, (int)(pw * h / w));
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), pw, -ph, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* px = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &px, nullptr, 0);
        if (bm) {
            HGDIOBJ old = SelectObject(dc, bm);
            RECT rc{0, 0, pw, ph};
            FillRect(dc, &rc, (HBRUSH)GetStockObject(WHITE_BRUSH)); pp::ChartLook look;
            look.size = ph / 21.0;
            pp::DrawChart(dc, rc, o.chart, look);
            GdiFlush();
            q.image = w_.Image((const uint8_t*)px, pw, ph, pw * 4, false);
            SelectObject(dc, old);
            DeleteObject(bm);
        }
        DeleteDC(dc);
        q.alt = o.alt.empty() ? ChartSummary(o.chart) : o.alt + L". " + ChartSummary(o.chart);
    } else if (!rid.empty() && (o.kind == OK_PICTURE || o.kind == OK_OTHER)) {
        auto it = d_.relTargets.find(rid);
        bool any = cut[0] || cut[1] || cut[2] || cut[3];
        if (it != d_.relTargets.end()) q.image = PictureOf(it->second, w, h, any ? cut : nullptr);
        q.alt = o.alt;
        if (q.image >= 0 && (w < 1 || h < 1)) { int iw, ih; w_.ImageSize(q.image, iw, ih); w = iw * 0.75; h = ih * 0.75; }
    }
    if (q.image >= 0) {
        double k = std::min(1.0, std::min(maxW / w, maxH / h));
        q.w = w * k;
        q.h = h * k;
        out.push_back(q);
        return;
    }
    q.text = !o.text.empty() ? o.text : !o.alt.empty() ? L"[" + o.alt + L"]" : L"";
    if (o.kind == OK_TEXTBOX && !q.text.empty()) q.text = L" " + q.text + L" ";
    if (!q.text.empty()) out.push_back(q);
}
// raw: the XML of the paragraph as it is in the file, when it was not edited
std::shared_ptr<Laid> DocPdf::Make(const ::Para& p, const std::string& raw, double width, bool cell, std::wstring* sign, Props* how) {
    auto l = std::make_shared<Laid>();
    std::string style = p.styleId;
    if (p.heading && style.empty()) for (auto& h : d_.headingStyles) if (h.second == p.heading && (style.empty() || h.first.rfind("Heading", 0) == 0)) style = h.first;
    Props s = styles_.Of(style);
    if (p.heading && !style.empty() && !styles_.all.count(style)) { s.bold.Set(1); s.size.Set((s.size.on ? s.size.v : 12) + (p.heading < 5 ? 10 - p.heading * 2 : 0)); }
    if (p.list) {  // the list says how far in it is; the paragraph can say otherwise
        std::string id = p.numId ? std::to_string(p.numId) : s.numId;
        int lv = p.numId || s.numLevel < 0 ? p.listLevel : s.numLevel;
        const Lists::Level* x = lists_.At(id, lv);
        if (!s.left.on || p.numId) { s.left.Set(x && x->left.on ? x->left.v : 36.0 * (lv + 1)); s.first.Set(x && x->first.on ? x->first.v : -18); }
        if (sign) *sign = x ? lists_.Sign(id, lv) : L"\x2022";
        if (sign && !x && p.list == LT_NUMBER) { auto& c = lists_.now["own" + std::to_string(lv)]; c.resize(9, 0); *sign = std::to_wstring(++c[0]) + L"."; }
    } else if (p.heading && sign && (p.numId || !s.numId.empty())) {
        std::string id = p.numId ? std::to_string(p.numId) : s.numId;
        const Lists::Level* x = id == "0" ? nullptr : lists_.At(id, p.numId ? p.listLevel : std::max(0, s.numLevel));
        if (x) *sign = lists_.Sign(id, p.numId ? p.listLevel : std::max(0, s.numLevel));
    }
    bool own = false;
    if (!raw.empty()) if (auto n = xd::Fragment(raw)) if (n->Is("w:p")) { own = true; Props q; styles_.ReadPara(n->Kid("w:pPr"), q); s.Over(q); }
    if (!own) {
        if (p.align) s.align.Set(p.align);
        if (p.indLeft) s.left.Set(p.indLeft / 20.0);
        if (p.indFirst) s.first.Set(p.indFirst / 20.0);
        if (p.line) { s.line.Set(p.line / 240.0); s.exact = Opt(); }
        if (p.spBefore) s.before.Set(p.spBefore / 20.0);
        if (p.spAfter) s.after.Set(p.spAfter / 20.0);
        if (!p.extra.empty()) if (auto n = xd::Fragment("<w:pPr>" + p.extra + "</w:pPr>")) { Props q; styles_.ReadPara(n.get(), q); s.Over(q); }
    }
    Look k = Base(s);
    if (sign && !sign->empty()) {
        Piece q;
        q.look = k;
        q.look.underline = false;
        q.text = *sign + L"\t";
        l->p.pieces.push_back(q);
    }
    Pieces(p.runs, k, p.heading != 0, l->p.pieces);
    if (l->p.pieces.empty()) { Piece q; q.look = k; l->p.pieces.push_back(q); }
    l->s.width = width;
    l->s.left = std::max(-36.0, std::min(s.left.v, width * 0.7));
    l->s.first = std::max(-l->s.left - 36, std::min(s.first.v, width * 0.5));
    l->s.right = std::max(0.0, std::min(s.right.v, width * 0.5));
    l->s.align = (int)s.align.v;
    l->before = s.before.v;
    l->after = s.after.v;
    l->lineMul = s.line.on && s.line.v > 0.3 ? s.line.v : 1;
    l->lineExact = s.exact.on ? s.exact.v : 0;
    l->shade = s.shade;
    w_.Set(l->p, l->s);
    if (how) *how = s;
    return l;
}

// ---------------------------------------------------------------- pages, headers, footers, notes
std::vector<std::shared_ptr<Laid>> DocPdf::EdgeText(const std::string& part, double width, const std::wstring& number, const std::wstring& count) {
    std::vector<std::shared_ptr<Laid>> out;
    auto root = xd::Parse(PartData(part));
    if (!root) return out;
    std::string rels = part;
    size_t sl = rels.find_last_of('/');
    rels = rels.substr(0, sl + 1) + "_rels/" + rels.substr(sl + 1) + ".rels";
    std::map<std::string, std::string> target;
    if (auto r = xd::Parse(PartData(rels))) for (auto& k : r->kids) { std::string t(k->Attr("Target")); target[std::string(k->Attr("Id"))] = !t.empty() && t[0] == '/' ? t.substr(1) : part.substr(0, sl + 1) + t; }
    xd::Look(*root, [&](const Node& n) {
        if (n.Is("mc:Fallback") || n.Is("w:txbxContent")) return false;
        if (!n.Is("w:p")) return true;
        auto l = std::make_shared<Laid>();
        const Node* pr = n.Kid("w:pPr");
        const Node* st = pr ? pr->Kid("w:pStyle") : nullptr;
        Props s = styles_.Of(st ? XmlUnescape(st->Attr("w:val")) : "");
        styles_.ReadPara(pr, s);
        Look base = Base(s);
        int field = 0;  // 1 in its code, 2 in its result
        std::wstring code;
        auto value = [&](const std::wstring& c) { return c.find(L"NUMPAGES") != std::wstring::npos || c.find(L"SECTIONPAGES") != std::wstring::npos ? count : c.find(L"PAGE") != std::wstring::npos ? number : std::wstring(); };
        std::function<void(const Node&, bool)> walk = [&](const Node& at, bool quiet) {
            for (auto& k : at.kids) {
                if (k->Is("w:fldSimple")) { std::wstring v = value(Utf8ToWide(XmlUnescape(k->Attr("w:instr")))); if (!v.empty()) { Piece q; q.look = base; q.text = v; l->p.pieces.push_back(q); } walk(*k, !v.empty()); continue; }
                if (!k->Is("w:r")) { if (k->Is("w:hyperlink") || k->Is("w:ins") || k->Is("w:smartTag") || k->Is("w:sdt") || k->Is("w:sdtContent")) walk(*k, quiet); continue; }
                Props rp = s;
                styles_.ReadRun(k->Kid("w:rPr"), rp);
                Piece q;
                q.look = Base(rp);
                for (auto& x : k->kids) {
                    if (x->Is("w:fldChar")) {
                        auto t = x->Attr("w:fldCharType");
                        if (t == "begin") { field = 1; code.clear(); }
                        else if (t == "separate") { std::wstring v = value(code); if (!v.empty()) { q.text += v; field = 3; } else field = 2; }
                        else { if (field == 1) q.text += value(code); field = 0; }
                    } else if (x->Is("w:instrText")) code += Utf8ToWide(x->Text());
                    else if (quiet || field == 1 || field == 3) continue;
                    else if (x->Is("w:t")) q.text += Utf8ToWide(x->Text());
                    else if (x->Is("w:tab") || x->Is("w:ptab")) q.text += L"\t";
                    else if (x->Is("w:br")) q.text += L"\v";
                    else if (x->Is("w:drawing") || x->Is("w:pict") || x->Is("mc:AlternateContent")) {
                        std::string rid;
                        double w = 0, h = 0;
                        xd::Look(*x, [&](const Node& y) { if (y.Is("mc:Fallback")) return false; if (y.Is("wp:extent")) { w = y.Num("cx") / 12700; h = y.Num("cy") / 12700; } if (y.Is("a:blip")) rid = std::string(y.Attr("r:embed")); return true; });
                        auto it = target.find(rid);
                        int im = it == target.end() || w < 1 || h < 1 ? -1 : PictureOf(it->second, w, h, nullptr);
                        if (im >= 0) { if (!q.text.empty()) { l->p.pieces.push_back(q); q.text.clear(); } Piece g; g.look = q.look; g.image = im; double f = std::min(1.0, std::min(width / w, 200 / h)); g.w = w * f; g.h = h * f; l->p.pieces.push_back(g); }
                    }
                }
                if (!q.text.empty()) l->p.pieces.push_back(q);
            }
        };
        walk(n, false);
        // the usual header: left, middle and right with tabs between them
        size_t tabs = 0;
        for (auto& q : l->p.pieces) tabs += std::count(q.text.begin(), q.text.end(), L'\t');
        l->s.width = width;
        l->s.left = std::max(0.0, s.left.v);
        l->s.align = (int)s.align.v;
        l->after = s.after.v;
        l->before = s.before.v;
        if (tabs && s.align.v == 0) {
            std::vector<std::vector<Piece>> cols(1);
            for (auto& q : l->p.pieces) {
                if (q.image >= 0) { cols.back().push_back(q); continue; }
                size_t a = 0;
                for (;;) { size_t e = q.text.find(L'\t', a); Piece c = q; c.text = q.text.substr(a, e == std::wstring::npos ? e : e - a); if (!c.text.empty()) cols.back().push_back(c); if (e == std::wstring::npos) break; cols.emplace_back(); a = e + 1; }
            }
            while (cols.size() > 3) { cols[2].insert(cols[2].end(), cols[3].begin(), cols[3].end()); cols.erase(cols.begin() + 3); }
            for (size_t i = 0; i < cols.size(); ++i) {
                if (cols[i].empty() && i + 1 < cols.size()) continue;
                auto c = std::make_shared<Laid>();
                c->p.pieces = cols[i];
                if (c->p.pieces.empty()) { Piece q; q.look = base; c->p.pieces.push_back(q); }
                c->s = l->s;
                c->s.align = (int)i;
                c->before = i + 1 < cols.size() ? -1 : 0;  // the next one is on the same line
                c->after = l->after;
                w_.Set(c->p, c->s);
                out.push_back(c);
            }
            return false;
        }
        if (l->p.pieces.empty()) { Piece q; q.look = base; l->p.pieces.push_back(q); }
        w_.Set(l->p, l->s);
        out.push_back(l);
        return false;
    });
    return out;
}
static double EdgeHeight(const std::vector<std::shared_ptr<Laid>>& v) { double h = 0; for (auto& l : v) if (l->before >= 0) h += l->p.height + l->after; return h; }

void DocPdf::NewPage() {
    if (page_ >= 0) EndPage(false);
    const Section& s = secs_[sec_];
    bool firstOf = page_ < 0 || pageSec_[page_] != sec_;
    page_ = w_.AddPage(s.w, s.h);
    printed_ = firstOf && s.start >= 0 ? s.start : printed_ + 1;
    pageSec_.push_back(sec_);
    pageNo_.push_back(printed_);
    if (firstOf && !hfHeight_.count(sec_)) {  // a high header or footer moves the text
        double a = 0, b = 0;
        for (int k = 0; k < 3; ++k) {
            if ((k == 1 && !s.titlePage) || (k == 2 && !evenOdd_)) continue;
            if (!s.part[0][k].empty()) a = std::max(a, EdgeHeight(EdgeText(s.part[0][k], s.w - s.left - s.right, L"88", L"888")));
            if (!s.part[1][k].empty()) b = std::max(b, EdgeHeight(EdgeText(s.part[1][k], s.w - s.left - s.right, L"88", L"888")));
        }
        hfHeight_[sec_] = {a > 0 ? s.head + a + 4 : 0, b > 0 ? s.foot + b + 4 : 0};
    }
    y_ = topOf_ = std::min(std::max(s.top, hfHeight_[sec_].first), s.h * 0.4);
    bottom_ = s.h - std::min(std::max(s.bottom, hfHeight_[sec_].second), s.h * 0.4);
    lastAfter_ = 0;
    // notes that did not fit on the page before
    for (auto& n : notes_) notesH_ += High(*n.p, n.line);
    if (notesH_ > 0) notesH_ += 10;
    work_.Go(page_, std::max(d_.PageCount(), page_ + 1));
}
void DocPdf::EndPage(bool last) {
    const Section& s = secs_[pageSec_[page_]];
    if (!notes_.empty()) {
        double room = bottom_ - y_ - 10, h = 0;
        size_t n = 0;
        while (n < notes_.size() && (h + High(*notes_[n].p, notes_[n].line) <= room + 0.5 || (n == 0 && y_ <= topOf_ + 1))) h += High(*notes_[n].p, notes_[n].line), ++n;
        if (n) {
            double y = bottom_ - h;
            w_.Nothing(page_);
            w_.Rule(page_, s.left, y - 5, s.left + 144, y - 5, 0.5, 0);
            w_.End(page_);
            for (size_t i = 0; i < n; ++i) {
                NoteLine& q = notes_[i];
                if (q.line == 0 && q.ref >= 0) w_.Place(L"note " + std::to_wstring(q.ref), page_, y);
                w_.DrawLine(page_, q.p->p, q.p->p.lines[q.line], s.left, y + Base(*q.p, q.line), q.elem, q.p->links);
                y += High(*q.p, q.line);
            }
        }
        notes_.erase(notes_.begin(), notes_.begin() + n);
        notesH_ = 0;
        if (last && !notes_.empty()) { int was = page_; NewPage(); if (page_ != was) EndPage(true); }
    }
    notesH_ = 0;
}
void DocPdf::Edges(int page) {
    const Section& s = secs_[pageSec_[page]];
    bool first = page == 0 || pageSec_[page - 1] != pageSec_[page];
    int kind = first && s.titlePage ? 1 : evenOdd_ && pageNo_[page] % 2 == 0 ? 2 : 0;
    std::wstring number = NumberIn(s.fmt, pageNo_[page]), count = std::to_wstring(w_.Pages());
    double width = s.w - s.left - s.right;
    std::map<int, int> none;
    for (int e = 0; e < 2; ++e) {
        std::vector<std::shared_ptr<Laid>> v;
        int own = d_.page.pageNumbers;  // chosen in Page Setup, not in the file yet
        bool mine = kind != 1 && ((own == 1 || own == 2) ? e == 1 : (own == 3 || own == 4) && e == 0);
        if (mine) {
            auto l = std::make_shared<Laid>();
            Piece q;
            q.look = Base(styles_.Of(""));
            q.text = number;
            l->p.pieces.push_back(q);
            l->s.width = width;
            l->s.align = own == 1 || own == 3 ? 1 : 2;
            w_.Set(l->p, l->s);
            v.push_back(l);
        } else if (own == 5 && kind == 0) continue;
        else if (!s.part[e][kind].empty()) v = EdgeText(s.part[e][kind], width, number, count);
        if (v.empty()) continue;
        double y = e ? s.h - s.foot - EdgeHeight(v) : s.head;
        for (auto& l : v) {
            double at = y;
            for (auto& x : l->p.lines) { w_.Nothing(page); w_.DrawLine(page, l->p, x, s.left, at + x.up, -1, none); w_.End(page); at += x.up + x.down; }
            if (l->before >= 0) y = at + l->after;
        }
    }
}
void DocPdf::NoteText(int ref, int elem, std::vector<NoteLine>& out) {
    const Note& n = d_.notes[ref];
    const Section& s = secs_[sec_];
    std::string style = n.endnote ? "EndnoteText" : "FootnoteText";
    std::vector< ::Para> paras = n.paras;
    if (paras.empty()) paras.emplace_back();
    for (size_t i = 0; i < paras.size(); ++i) {
        Props st = styles_.Of(paras[i].styleId.empty() ? style : paras[i].styleId);
        if (!styles_.all.count(paras[i].styleId.empty() ? style : paras[i].styleId)) { st.size.Set(10); st.after.Set(0); st.line.Set(1); }
        auto l = std::make_shared<Laid>();
        Look k = Base(st);
        if (!i) {
            Piece q;
            q.look = k;
            q.look.rise = k.size * 0.35;
            q.look.size = k.size * 0.65;
            q.text = n.endnote ? Roman(nums_.note[ref], false) : NoteLabel(d_, nums_.note[ref], false);
            q.url = L"#mark " + std::to_wstring(ref);
            l->p.pieces.push_back(q);
            q = Piece();
            q.look = k;
            q.text = L" ";
            l->p.pieces.push_back(q);
            while (!paras[0].runs.empty() && paras[0].runs[0].kind == RK_TEXT) {
                std::wstring& t = paras[0].runs[0].text;
                size_t a = t.find_first_not_of(L" \t");
                if (a == std::wstring::npos) { paras[0].runs.erase(paras[0].runs.begin()); continue; }
                t.erase(0, a);
                break;
            }
        }
        Pieces(paras[i].runs, k, false, l->p.pieces);
        if (l->p.pieces.empty()) { Piece q; q.look = k; l->p.pieces.push_back(q); }
        l->s.width = s.w - s.left - s.right;
        w_.Set(l->p, l->s);
        int e = w_.Elem("P", elem);
        for (size_t x = 0; x < l->p.lines.size(); ++x) out.push_back({l, x, e, i ? -1 : ref});
    }
    Tag(elem, n.Text());
}
double DocPdf::NoteHeight(const std::vector<int>& refs) {
    double h = 0;
    for (int r : refs) {
        if (r < 0 || d_.notes[r].endnote || noted_.count(r)) continue;
        size_t c = d_.notes[r].Text().size();
        h += (1 + c / 85) * 12.5;  // near enough to choose the page
    }
    return h > 0 && notesH_ == 0 ? h + 10 : h;
}
void DocPdf::AddNotes(const std::vector<int>& refs, int parent) {
    for (int r : refs) {
        w_.Place(L"mark " + std::to_wstring(r), page_, y_);
        if (!noted_.insert(r).second) continue;
        if (d_.notes[r].endnote) { ends_.push_back(r); continue; }
        int e = w_.Elem("Note", parent);
        size_t was = notes_.size();
        NoteText(r, e, notes_);
        if (notesH_ == 0) notesH_ = 10;
        for (size_t i = was; i < notes_.size(); ++i) notesH_ += High(*notes_[i].p, notes_[i].line);
    }
}

// ---------------------------------------------------------------- paragraphs
void DocPdf::Flow(Laid& l, int elem, int parent, bool keep, double x) {
    const size_t n = l.p.lines.size();
    const double pageRoom = bottom_ - topOf_;
    std::vector<int> refs;
    for (size_t i = 0; i < n; ++i) {
        double h = High(l, i), need = h + NoteHeight(l.p.lines[i].notes);
        if (i == 0 && keep) { need = 40; for (size_t k = 0; k < n; ++k) need += High(l, k); }  // a heading stays with what is under it
        else if (n > 1 && i == 0) need += High(l, 1);                                              // no line alone at the foot or the top of a page
        else if (n > 2 && i == n - 2) need += High(l, n - 1);
        if (need > Room() + 0.1 && y_ > topOf_ + 1 && (need < pageRoom || h > Room())) NewPage();
        if (l.shade.on) { w_.Nothing(page_); w_.Box(page_, x + l.s.left, y_, l.s.width - l.s.left - l.s.right, h, (uint32_t)l.shade.v); w_.End(page_); }
        w_.DrawLine(page_, l.p, l.p.lines[i], x, y_ + Base(l, i), elem, l.links);
        if (!l.p.lines[i].notes.empty()) AddNotes(l.p.lines[i].notes, parent);
        y_ += h;
    }
}
int DocPdf::ListElem(int level, bool bullet) {
    while ((int)listAt_.size() > level + 1) listAt_.pop_back();
    while ((int)listAt_.size() < level + 1) {
        int e = w_.Elem("L", listAt_.empty() ? 0 : listAt_.back());
        w_.Attr(e, std::string("/O/List/ListNumbering/") + (bullet ? "Disc" : "Decimal"));
        listAt_.push_back(e);
    }
    return listAt_.back();
}
void DocPdf::Paragraph(const Block& b) {
    const ::Para& p = b.p;
    if (page_ < 0 || (p.brBefore && y_ > topOf_ + 1)) NewPage();
    const Section& s = secs_[sec_];
    std::wstring sign;
    Props how;
    auto l = Make(p, b.dirty ? "" : b.raw, s.w - s.left - s.right, false, &sign, &how);
    // the larger of the two spaces counts between paragraphs
    double gap = std::max(0.0, l->before - lastAfter_);
    if (how.context.on && how.context.v && lastStyle_ == p.styleId) gap = -lastAfter_;
    if (y_ > topOf_ + 1) y_ += gap; else if (page_ == 0) y_ += l->before;
    if (!b.raw.empty()) for (size_t q = b.raw.find("<w:bookmarkStart"); q != std::string::npos; q = b.raw.find("<w:bookmarkStart", q + 1)) {
        size_t a = b.raw.find("w:name=\"", q), e = a == std::string::npos ? a : b.raw.find('"', a + 8);
        if (e != std::string::npos && a < b.raw.find('>', q)) w_.Place(Utf8ToWide(XmlUnescape(b.raw.substr(a + 8, e - a - 8))), page_, y_);
    }
    std::wstring text = p.Text();
    bool blank = true;
    for (auto& r : p.runs) blank &= r.kind == RK_TEXT && r.text.find_first_not_of(L" \t\v\x00A0") == std::wstring::npos;
    if (blank && p.runs.empty()) {  // an empty line: space only
        double h = High(*l, 0);
        if (h > Room() && y_ > topOf_ + 1) { if (!p.brAfter) NewPage(); } else y_ += h;
        listAt_.clear();
    } else {
        int elem, parent = 0;
        if (p.heading) {
            listAt_.clear();
            elem = w_.Elem(("H" + std::to_string(std::min<int>(6, p.heading))).c_str(), 0);
        } else if (p.list) {
            int li = w_.Elem("LI", ListElem(p.listLevel, p.list == LT_BULLET));
            parent = li;
            elem = w_.Elem("LBody", li);
        } else { listAt_.clear(); elem = w_.Elem("P", 0); }
        Tag(elem, text);
        size_t was = (size_t)page_;
        double top = y_;
        Flow(*l, elem, parent, p.heading || (how.keepNext.on && how.keepNext.v), s.left);
        if (p.heading) {
            std::wstring t = sign.empty() ? text : sign + L" " + text;
            for (auto& c : t) if (c < 32) c = L' ';
            if (l->p.lines.size() && (size_t)page_ != was && top + High(*l, 0) > bottom_) { was = (size_t)page_; top = topOf_; }
            w_.marks.push_back({p.heading, t, (int)was, std::max(0.0, top - 6)});
            if (w_.title.empty()) w_.title = t;
        }
    }
    y_ += l->after;
    lastAfter_ = l->after;
    lastStyle_ = p.styleId;
    if (p.brAfter) NewPage();
    if (!p.sectPr.empty() && sec_ + 1 < (int)secs_.size()) {
        ++sec_;
        const Section &a = secs_[sec_ - 1], &n = secs_[sec_];
        if (n.newPage || a.w != n.w || a.h != n.h) NewPage(); else pageSec_[page_] = sec_ - 1;
    }
}

// ---------------------------------------------------------------- tables
void DocPdf::TableOf(const Block& b) {
    const Table& t = b.t;
    if (page_ < 0) NewPage();
    listAt_.clear();
    const Section s = secs_[sec_];
    const double width = s.w - s.left - s.right, pad = 5.4;
    // columns
    std::vector<double> col;
    if (auto g = xd::Fragment(t.tblGrid.empty() ? "<x/>" : t.tblGrid)) for (auto& k : g->kids) if (k->Is("w:gridCol")) col.push_back(std::max(4.0, k->Num("w:w") / 20));
    struct CellAt { int r, c, col, span; bool more = false; uint32_t fill = 0xFFFFFFFF; std::vector<std::shared_ptr<Laid>> text; size_t para = 0, line = 0; int elem = -1; double h = 0; int down = 1; bool started = false; std::vector<int> elems; };
    std::vector<std::vector<CellAt>> rows(t.rows.size());
    size_t most = 1;
    auto props = [&](size_t r, size_t c) -> xd::P { return r < t.props.size() && t.props[r].tc.size() == t.rows[r].size() && !t.props[r].tc[c].empty() ? xd::Fragment(t.props[r].tc[c]) : nullptr; };
    std::vector<char> head(t.rows.size());
    for (size_t r = 0; r < t.rows.size(); ++r) {
        int at = 0;
        if (r < t.props.size()) head[r] = t.props[r].tr.find("<w:tblHeader") != std::string::npos && (r == 0 || head[r - 1]);
        for (size_t c = 0; c < t.rows[r].size(); ++c) {
            CellAt x;
            x.r = (int)r;
            x.c = (int)c;
            x.col = at;
            x.span = 1;
            if (auto p = props(r, c)) {
                if (auto n = p->Kid("w:gridSpan")) x.span = std::max(1, std::min(200, n->Int("w:val", 1)));
                if (auto n = p->Kid("w:vMerge")) x.more = n->Attr("w:val") != "restart";
                if (auto n = p->Kid("w:shd")) if (n->Attr("w:fill").size() == 6) x.fill = Hex(n->Attr("w:fill"));
            }
            at += x.span;
            rows[r].push_back(x);
        }
        most = std::max(most, (size_t)at);
    }
    if (col.size() < most) { double have = 0; for (double c : col) have += c; double rest = std::max(width - have, width * 0.1); size_t n = most - col.size(); while (col.size() < most) col.push_back(rest / n); }
    double sum = 0;
    for (double c : col) sum += c;
    if (sum > width + 1 || sum < 20) for (double& c : col) c *= width / sum;
    std::vector<double> x0{0};
    for (double c : col) x0.push_back(x0.back() + c);
    bool lines = true, firstRow = t.tblPr.empty();
    double x = s.left;
    if (auto p = xd::Fragment(t.tblPr.empty() ? "<x/>" : t.tblPr)) {
        if (!t.tblPr.empty()) {
            auto bd = p->Kid("w:tblBorders");
            auto st = p->Kid("w:tblStyle");
            lines = false;
            if (bd) for (auto& k : bd->kids) lines |= k->Attr("w:val") != "nil" && k->Attr("w:val") != "none";
            else if (st) { auto it = styles_.tableLines.find(XmlUnescape(st->Attr("w:val"))); lines = it == styles_.tableLines.end() ? false : it->second; }
            if (auto k = p->Kid("w:tblLook")) firstRow = k->Has("w:firstRow") ? k->On("w:firstRow") : (Hex(k->Attr("w:val")) & 0x20) != 0;
        }
        if (auto k = p->Kid("w:jc")) { auto v = k->Attr("w:val"); double free = width - x0.back(); if (v == "center") x += free / 2; else if (v == "right" || v == "end") x += free; }
    }
    if (rows.size() < 2) firstRow = false;
    // a cell that goes on under itself
    for (size_t r = 0; r < rows.size(); ++r) for (auto& c : rows[r]) if (!c.more) for (size_t q = r + 1; q < rows.size(); ++q) { bool on = false; for (auto& u : rows[q]) on |= u.more && u.col == c.col; if (!on) break; ++c.down; }
    int table = w_.Elem("Table", 0);
    auto fill = [&](std::vector<CellAt>& row, int tr, bool th) {
        double high = 0;
        for (auto& c : row) {
            if (c.more) continue;
            if (tr >= 0) {
                c.elem = w_.Elem(th ? "TH" : "TD", tr);
                std::string a;
                if (th) a += "/Scope/Column";
                if (c.span > 1) a += "/ColSpan " + std::to_string(c.span);
                if (c.down > 1) a += "/RowSpan " + std::to_string(c.down);
                if (!a.empty()) w_.Attr(c.elem, "/O/Table" + a);
            }
            double cw = std::max(8.0, x0[std::min((size_t)(c.col + c.span), col.size())] - x0[std::min((size_t)c.col, col.size())] - pad * 2);
            c.h = 0;
            c.text.clear();
            c.elems.clear();
            for (auto& p : t.rows[c.r][c.c]) {
                std::wstring sign;
                auto l = Make(p, "", cw, true, &sign, nullptr);
                for (size_t i = 0; i < l->p.lines.size(); ++i) c.h += High(*l, i);
                c.text.push_back(l);
                bool any = !p.runs.empty();
                if (tr >= 0) { int e = any ? w_.Elem("P", c.elem) : -1; if (any) Tag(e, p.Text()); c.elems.push_back(e); }
                if (&p != &t.rows[c.r][c.c].back()) c.h += l->before + l->after;
            }
            high = std::max(high, c.h);
        }
        return high + 4;
    };
    // draws what fits; false: more of the row is left
    auto draw = [&](std::vector<CellAt>& row, double room, bool real) {
        bool all = true;
        double high = 0, top = y_ + 2;
        std::vector<std::pair<int, std::vector<int>>> found;
        std::string& on = w_.On(page_);
        size_t mark = on.size();
        for (auto& c : row) {
            if (c.more) continue;
            double y = top;
            for (; c.para < c.text.size(); ++c.para, c.line = 0) {
                Laid& l = *c.text[c.para];
                if (c.line == 0 && c.para) y += l.before;
                for (; c.line < l.p.lines.size(); ++c.line) {
                    double h = High(l, c.line);
                    if (y + h > y_ + room + 0.5 && (y > top + 1 || high > 0 || y_ > topOf_ + 1)) { all = false; break; }
                    w_.DrawLine(page_, l.p, l.p.lines[c.line], x + x0[c.col] + pad, y + Base(l, c.line), real ? c.elems[c.para] : -1, l.links);
                    if (real && !l.p.lines[c.line].notes.empty()) found.push_back({c.elem, l.p.lines[c.line].notes});
                    y += h;
                }
                if (c.line < l.p.lines.size()) break;
                if (c.para + 1 < c.text.size()) y += l.after;
            }
            high = std::max(high, y - top);
        }
        high += 4;
        // colors go under the text
        std::string text = on.substr(mark);
        on.resize(mark);
        w_.Nothing(page_);
        for (auto& c : row) if (c.fill != 0xFFFFFFFF) w_.Box(page_, x + x0[c.col], y_, x0[std::min((size_t)(c.col + c.span), col.size())] - x0[c.col], high, c.fill);
        if (lines) for (auto& c : row) {
            double a = x + x0[c.col], e = x + x0[std::min((size_t)(c.col + c.span), col.size())];
            if (!c.more) w_.Rule(page_, a, y_, e, y_, 0.5, 0);
            if (c.down <= 1 && (!c.more || (size_t)c.r + 1 >= rows.size() || [&] { for (auto& u : rows[c.r + 1]) if (u.col == c.col && u.more) return false; return true; }())) w_.Rule(page_, a, y_ + high, e, y_ + high, 0.5, 0);
            w_.Rule(page_, a, y_, a, y_ + high, 0.5, 0);
            w_.Rule(page_, e, y_, e, y_ + high, 0.5, 0);
        }
        w_.End(page_);
        w_.On(page_) += text;
        for (auto& f : found) AddNotes(f.second, f.first);
        y_ += high;
        return all;
    };
    size_t heads = 0;
    while (heads < rows.size() && head[heads]) ++heads;
    if (heads == rows.size()) heads = 0;
    for (size_t r = 0; r < rows.size(); ++r) {
        int tr = w_.Elem("TR", table);
        double high = fill(rows[r], tr, head[r] || (firstRow && r == 0));
        std::vector<int> refs;
        for (auto& c : rows[r]) for (auto& l : c.text) for (auto& q : l->p.lines) refs.insert(refs.end(), q.notes.begin(), q.notes.end());
        double extra = NoteHeight(refs), page = bottom_ - topOf_;
        auto turn = [&] {
            NewPage();
            if (r >= heads) for (size_t q = 0; q < heads; ++q) { auto copy = rows[q]; for (auto& c : copy) c.para = c.line = 0; fill(copy, -1, true); draw(copy, 1e9, false); }  // the head again, for the eyes only
        };
        double next = r + 1 == heads ? 30 : 0;  // the head is not left alone
        if (high + extra + next > Room() && y_ > topOf_ + 1 && (high + extra < page * 0.7 || Room() < 40)) turn();
        while (!draw(rows[r], std::max(20.0, Room()), true)) { turn(); if (work_.stopped) return; }
        if (work_.stopped) return;
    }
    lastAfter_ = 0;
    lastStyle_ = "\x01";
}

void DocPdf::Write() {
    styles_.Read(PartData(d_.stylesPart), PartData("word/theme/theme1.xml"));
    lists_.Read(PartData(d_.numberingPart));
    nums_ = ComputeNumbers(d_);
    evenOdd_ = PartData("word/settings.xml").find("<w:evenAndOddHeaders") != std::string::npos;
    for (auto& b : d_.blocks) if (!b.isTable && !b.p.sectPr.empty()) secs_.push_back(ReadSection(b.p.sectPr, secs_.empty() ? nullptr : &secs_.back()));
    secs_.push_back(ReadSection(d_.bodySectPr.empty() ? "<w:sectPr/>" : d_.bodySectPr, secs_.empty() ? nullptr : &secs_.back()));
    if (d_.page.changed || !d_.pkg) for (auto& s : secs_) { s.w = d_.page.width / 20.0; s.h = d_.page.height / 20.0; s.top = d_.page.top / 20.0; s.bottom = d_.page.bottom / 20.0; s.left = d_.page.left / 20.0; s.right = d_.page.right / 20.0; }
    std::wstring sample;
    for (auto& b : d_.blocks) { sample += b.isTable ? b.First().Text() : b.p.Text(); if (sample.size() > 200000) break; }
    w_.language = LanguageOf(sample);
    if (w_.language.empty()) w_.language = L"en-IN";
    for (size_t i = 0; i < d_.blocks.size() && !work_.stopped; ++i) {
        if (d_.blocks[i].isTable) TableOf(d_.blocks[i]); else Paragraph(d_.blocks[i]);
        if (i % 16 == 0) work_.Go(d_.PageOfBlock((int)i), d_.PageCount());
    }
    if (page_ < 0) NewPage();
    if (work_.stopped) return;
    if (!ends_.empty()) {
        const Section& s = secs_[sec_];
        y_ += 12;
        if (Room() < 40) NewPage();
        w_.Nothing(page_);
        w_.Rule(page_, s.left, y_, s.left + 144, y_, 0.5, 0);
        w_.End(page_);
        y_ += 8;
        for (size_t i = 0; i < ends_.size(); ++i) {
            std::vector<NoteLine> v;
            NoteText(ends_[i], w_.Elem("Note", 0), v);
            for (auto& q : v) {
                double h = High(*q.p, q.line);
                if (h > Room() && y_ > topOf_ + 1) NewPage();
                if (q.line == 0 && q.ref >= 0) w_.Place(L"note " + std::to_wstring(q.ref), page_, y_);
                w_.DrawLine(page_, q.p->p, q.p->p.lines[q.line], s.left, y_ + Base(*q.p, q.line), q.elem, q.p->links);
                y_ += h;
            }
        }
    }
    EndPage(true);
    for (int i = 0; i < w_.Pages() && !work_.stopped; ++i) { Edges(i); work_.Go(i, w_.Pages()); }
}
}  // namespace

std::wstring SaveDocumentAsPdf(const std::wstring* to) {
    std::wstring path, said;
    if (to) path = *to; else if (!AskPdfName(g_main, g_doc.path, path)) return L"";
    SendSpeech(L"Saving as PDF...", true);
    {
        LongWork work(g_main, L"Saving as PDF");
        pdfw::Writer w;
        Document whole;
        if (AnyParts(g_doc)) { whole = g_doc; JoinParts(whole); }  // paper has its own pages
        DocPdf(whole.blocks.empty() ? g_doc : whole, w, work).Write();
        if (w.title.empty()) { size_t s = path.find_last_of(L"\\/"); w.title = path.substr(s == std::wstring::npos ? 0 : s + 1); w.title.resize(w.title.size() - std::min<size_t>(w.title.size(), 4)); }
        FinishPdf(w, work, g_main, path, said);
    }
    return said;
}
