#include "wordmore.h"

#include <algorithm>
#include <cwctype>
#include <set>

#include "xdom.h"
#include "xml.h"

using namespace xd;
namespace wm {

static const char* kW = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
static const char* kR = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static std::wstring Low(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
static bool Ends(const std::string& s, const char* e) { std::string x = e; return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0; }

bool Parts::Open(std::string bytes) {
    if (!z.OpenData(std::move(bytes))) return false;
    std::string r;
    if (Read("_rels/.rels", r)) if (P x = Parse(r)) for (auto& k : x->kids) if (Ends(std::string(k->Attr("Type")), "/officeDocument")) { doc = std::string(k->Attr("Target")); while (!doc.empty() && doc[0] == '/') doc.erase(0, 1); }
    return true;
}
bool Parts::Read(const std::string& name, std::string& out) const {
    auto i = now.find(name);
    if (i != now.end()) { out = i->second; return true; }
    return z.Read(name, out);
}
std::string Parts::Bytes() const {
    zipx::Writer w;
    std::set<std::string> done;
    for (auto& e : z.Entries()) {
        if (!done.insert(e.name).second) continue;
        auto i = now.find(e.name);
        const uint8_t* raw;
        if (i != now.end()) w.Add(e.name, i->second); else if (z.RawData(e, raw)) w.AddRaw(e, raw);
    }
    for (auto& n : now) if (done.insert(n.first).second) w.Add(n.first, n.second);
    return w.Bytes();
}
std::vector<std::string> Parts::Texts() const {
    std::vector<std::string> v{doc};
    std::string dir = doc.substr(0, doc.rfind('/') + 1);
    for (auto& e : z.Entries()) {
        if (e.name.compare(0, dir.size(), dir) != 0 || !Ends(e.name, ".xml")) continue;
        std::string n = e.name.substr(dir.size());
        if (n.compare(0, 6, "header") == 0 || n.compare(0, 6, "footer") == 0 || n.compare(0, 9, "footnotes") == 0 || n.compare(0, 8, "endnotes") == 0) v.push_back(e.name);
    }
    return v;
}
static std::string Resolved(const std::string& doc, std::string target) {
    if (!target.empty() && target[0] == '/') return target.substr(1);
    return doc.substr(0, doc.rfind('/') + 1) + target;
}
static std::string RelsName(const std::string& part) { size_t s = part.rfind('/'); return part.substr(0, s + 1) + "_rels/" + part.substr(s + 1) + ".rels"; }

// ---------------------------------------------------------------- tracked changes
static const char* const kFormatMarks[] = {"w:rPrChange", "w:pPrChange", "w:tblPrChange", "w:trPrChange", "w:tcPrChange", "w:sectPrChange", "w:tblPrExChange"};
static bool IsFormatMark(const std::string& n) { for (auto f : kFormatMarks) if (n == f) return true; return false; }
static bool MayHave(const std::string& x) {
    for (auto f : {"<w:ins ", "<w:del ", "<w:moveFrom ", "<w:moveTo ", "PrChange ", "PrExChange "}) if (x.find(f) != std::string::npos) return true;
    return false;
}
std::wstring Tracked::Words() const {
    static const wchar_t* k[] = {L"Added", L"Removed", L"Moved here", L"Moved away", L"Other format", L"Table row added", L"Table row removed"};
    std::wstring t = text.size() > 200 ? text.substr(0, 200) + L"..." : text;
    for (auto& c : t) if (c < 32) c = L' ';
    return std::wstring(k[kind]) + L": " + (t.empty() ? L"the end of a paragraph" : t) + (who.empty() ? L"" : L", by " + who) + (when.empty() ? L"" : L", " + when) + (block < 0 ? L", in a note" : L"");
}
static std::string AllText(const Node& n) {
    std::string s;
    Look(n, [&](const Node& k) {
        if (k.Is("w:t") || k.Is("w:delText")) { s += k.Text(); return false; }
        if (k.Is("w:tab")) s += ' ';
        if (k.Is("w:p") && !s.empty()) s += ' ';
        return !k.Is("w:pPr") && !k.Is("w:rPr") && !k.Is("w:instrText") && !k.Is("w:delInstrText");
    });
    return s;
}
static void Collect(const Node& root, int block, std::vector<Tracked>& out) {
    bool joins = false;                                       // the change before this one goes on here
    std::function<void(const Node&, const Node*, bool)> go = [&](const Node& n, const Node* para, bool inPr) {
        for (auto& kp : n.kids) {
            const Node& k = *kp;
            if (k.name.empty()) continue;
            int kind = k.Is("w:ins") ? 0 : k.Is("w:del") ? 1 : k.Is("w:moveTo") ? 2 : k.Is("w:moveFrom") ? 3 : IsFormatMark(k.name) ? 4 : -1;
            if (kind >= 0) {
                Tracked t;
                t.kind = kind;
                if (n.Is("w:trPr")) t.kind = kind == 0 ? 5 : kind == 1 ? 6 : 4;
                t.who = Utf8ToWide(XmlUnescape(k.Attr("w:author")));
                t.when = Utf8ToWide(std::string(k.Attr("w:date")).substr(0, 10));
                t.text = Utf8ToWide(kind < 4 ? AllText(k) : para ? AllText(*para) : std::string());
                t.block = block;
                t.ids = {std::string(k.Attr("w:id"))};
                if (kind == 4 && !out.empty() && out.back().kind == 4 && out.back().block == block && out.back().who == t.who && out.back().text == t.text) out.back().ids.push_back(t.ids[0]);
                else if (joins && kind < 4 && !out.empty() && out.back().kind == t.kind && out.back().block == block && out.back().who == t.who) { out.back().text += t.text; out.back().ids.push_back(t.ids[0]); }
                else out.push_back(t);
                joins = !inPr && kind < 4;
                if (kind < 4) go(k, para, inPr);              // a change of format inside
                continue;
            }
            if (k.Is("w:r")) joins = false;
            bool pr = k.name.size() > 2 && k.name.compare(k.name.size() - 2, 2, "Pr") == 0;
            go(k, k.Is("w:p") || k.Is("w:r") ? &k : para, inPr || pr);
        }
    };
    go(root, nullptr, false);
}
std::vector<Tracked> TrackedIn(const ::Document& d) {
    std::vector<Tracked> v;
    auto one = [&](const std::string& raw, int block) {
        if (raw.empty() || !MayHave(raw)) return;
        P root = std::make_shared<Node>();
        root->name = "x";
        if (P k = Fragment(raw)) { root->Add(k); Collect(*root, block, v); }
    };
    for (size_t i = 0; i < d.blocks.size(); ++i) if (!d.blocks[i].dirty) one(d.blocks[i].raw, (int)i);
    for (auto& n : d.notes) if (!n.dirty) one(n.raw, -1);
    if (d.pkg) for (auto& e : d.pkg->Entries()) if (e.name.find("/header") != std::string::npos || e.name.find("/footer") != std::string::npos) { std::string x; if (Ends(e.name, ".xml") && d.pkg->Read(e.name, x)) { size_t at = x.find("<w:hdr"); if (at == std::string::npos) at = x.find("<w:ftr"); if (at != std::string::npos) one(x.substr(at), -1); } }
    return v;
}
bool HasTracked(const ::Document& d) {
    for (auto& b : d.blocks) if (!b.dirty && MayHave(b.raw)) return true;
    for (auto& n : d.notes) if (!n.dirty && MayHave(n.raw)) return true;
    return false;
}

namespace {
struct Settler {
    bool accept;
    const std::set<std::string>* only;
    bool Mine(const Node& n) const { return !only || only->count(std::string(n.Attr("w:id"))); }
    // 1: the element goes with what is in it, 2: only the mark goes, 0: neither
    int What(const Node& n) const {
        bool in = n.Is("w:ins") || n.Is("w:moveTo"), out = n.Is("w:del") || n.Is("w:moveFrom");
        if ((!in && !out) || !Mine(n)) return 0;
        return in == accept ? 2 : 1;
    }
    static void Undelete(Node& n) {
        Walk(n, [](Node& k) { if (k.Is("w:delText")) k.name = "w:t"; else if (k.Is("w:delInstrText")) k.name = "w:instrText"; return true; });
    }
    void Props(Node& pr) {                                    // the old properties that a mark keeps
        for (size_t i = 0; i < pr.kids.size(); ++i) {
            P k = pr.kids[i];
            if (!IsFormatMark(k->name) || !Mine(*k)) continue;
            pr.kids.erase(pr.kids.begin() + i);
            if (accept) break;
            Node* old = nullptr;
            for (auto& o : k->kids) if (!o->name.empty()) { old = o.get(); break; }
            std::vector<P> keep, now = old ? old->kids : std::vector<P>();
            for (auto& x : pr.kids) if (pr.Is("w:pPr") ? x->Is("w:rPr") || x->Is("w:sectPr") : pr.Is("w:sectPr") ? x->Is("w:headerReference") || x->Is("w:footerReference") : pr.Is("w:trPr") ? x->Is("w:ins") || x->Is("w:del") : pr.Is("w:rPr") && (x->Is("w:ins") || x->Is("w:del") || x->Is("w:moveFrom") || x->Is("w:moveTo"))) keep.push_back(x);
            bool first = pr.Is("w:sectPr") || pr.Is("w:rPr");
            if (first) now.insert(now.begin(), keep.begin(), keep.end()); else now.insert(now.end(), keep.begin(), keep.end());
            pr.kids = now;
            break;
        }
    }
    void Go(Node& n) {
        for (size_t i = 0; i < n.kids.size();) {
            P k = n.kids[i];
            if (k->name.empty()) { ++i; continue; }
            bool pr = n.name.size() > 2 && n.name.compare(n.name.size() - 2, 2, "Pr") == 0;
            int w = pr ? 0 : What(*k);
            if (w == 1) { n.kids.erase(n.kids.begin() + i); continue; }
            if (w == 2) {
                if (!accept) Undelete(*k);
                n.kids.erase(n.kids.begin() + i);
                n.kids.insert(n.kids.begin() + i, k->kids.begin(), k->kids.end());
                continue;                                     // what was in it is looked at too
            }
            if (!only && k->name.find("Range") != std::string::npos && (k->name.compare(0, 6, "w:move") == 0 || k->name.compare(0, 11, "w:customXml") == 0)) { n.kids.erase(n.kids.begin() + i); continue; }
            if (!only && (k->Is("w:tblGridChange") || k->Is("w:numberingChange") || k->Is("w:cellIns") || k->Is("w:cellDel") || k->Is("w:cellMerge"))) { n.kids.erase(n.kids.begin() + i); continue; }
            if (k->Is("w:tr")) if (Node* t = k->Kid("w:trPr")) {
                bool gone = false;
                for (size_t j = 0; j < t->kids.size();) { int x = What(*t->kids[j]); gone |= x == 1; if (x) t->kids.erase(t->kids.begin() + j); else ++j; }
                if (gone) { n.kids.erase(n.kids.begin() + i); continue; }
            }
            Go(*k);
            if (k->name.size() > 2 && k->name.compare(k->name.size() - 2, 2, "Pr") == 0) Props(*k);
            if (k->name == "w:tblPrEx") Props(*k);
            if (k->Is("w:tbl") && !k->Kid("w:tr")) { n.kids.erase(n.kids.begin() + i); continue; }
            ++i;
        }
        Join(n);
        if (n.Is("w:tc")) { bool p = false; for (auto& k : n.kids) p |= k->Is("w:p") || k->Is("w:sdt"); if (!p || !n.kids.back()->Is("w:p")) n.Add(Make("w:p")); }
    }
    void Join(Node& n) {                                      // paragraphs whose end goes
        for (size_t i = 0; i < n.kids.size();) {
            Node* p = n.kids[i].get();
            Node* r = p->Is("w:p") ? p->Way({"w:pPr", "w:rPr"}) : nullptr;
            bool gone = false;
            if (r) for (size_t j = 0; j < r->kids.size();) { int x = What(*r->kids[j]); gone |= x == 1; if (x) r->kids.erase(r->kids.begin() + j); else ++j; }
            if (!gone) { ++i; continue; }
            size_t t = i + 1;
            while (t < n.kids.size() && n.kids[t]->name.empty()) ++t;
            bool empty = true;
            for (auto& k : p->kids) empty &= k->name.empty() || k->Is("w:pPr");
            if (p->Way({"w:pPr", "w:sectPr"})) { ++i; continue; }
            if (t < n.kids.size() && n.kids[t]->Is("w:p")) {
                Node* q = n.kids[t].get();
                size_t at = 0;
                while (at < q->kids.size() && (q->kids[at]->name.empty() || q->kids[at]->Is("w:pPr"))) ++at;
                std::vector<P> mine;
                for (auto& k : p->kids) if (!k->name.empty() && !k->Is("w:pPr")) mine.push_back(k);
                q->kids.insert(q->kids.begin() + at, mine.begin(), mine.end());
                n.kids.erase(n.kids.begin() + i);
            } else if (empty && !n.Is("w:tc")) n.kids.erase(n.kids.begin() + i);
            else ++i;
        }
    }
};
}  // namespace
void Settle(Parts& p, bool accept, const std::vector<std::string>* only) {
    std::set<std::string> ids;
    if (only) ids.insert(only->begin(), only->end());
    Settler s{accept, only ? &ids : nullptr};
    for (auto& name : p.Texts()) {
        std::string x;
        if (!p.Read(name, x) || !MayHave(x)) continue;
        P root = Parse(x);
        if (!root) continue;
        s.Go(*root);
        if (Node* b = root->Kid("w:body")) { bool any = false; for (auto& k : b->kids) any |= k->Is("w:p") || k->Is("w:tbl") || k->Is("w:sdt"); if (!any) b->kids.insert(b->kids.begin(), Make("w:p")); }
        p.now[name] = xd::Document(*root);
    }
}

// ---------------------------------------------------------------- headers and footers
static const char* const kFieldText[2] = {"{page}", "{pages}"};
static std::wstring EdgeText(const Node& root, bool& other) {  // its paragraphs, one to a line
    std::wstring all;
    bool any = false;
    for (auto& kp : root.kids) {
        if (!kp->Is("w:p")) { other |= !kp->name.empty() && !kp->Is("w:bookmarkStart") && !kp->Is("w:bookmarkEnd"); continue; }
        std::string s, code;
        int state = 0;                                        // 1 in the code of a field, 2 in its result
        Look(*kp, [&](const Node& k) {
            if (k.Is("w:drawing") || k.Is("w:pict") || k.Is("w:object") || k.Is("mc:AlternateContent")) { other = true; return false; }
            if (k.Is("w:fldSimple")) { std::string c(XmlUnescape(k.Attr("w:instr"))); if (c.find("NUMPAGES") != std::string::npos) { s += kFieldText[1]; return false; } if (c.find("PAGE") != std::string::npos) { s += kFieldText[0]; return false; } }
            if (k.Is("w:fldChar")) {
                auto t = k.Attr("w:fldCharType");
                if (t == "begin") { state = 1; code.clear(); }
                else if (t == "separate") { state = 2; }
                if (t != "begin" && state) { bool n = code.find("NUMPAGES") != std::string::npos, g = code.find("PAGE") != std::string::npos && code.find("PAGEREF") == std::string::npos; if (n || g) { if (t == "separate") { s += kFieldText[n ? 1 : 0]; state = 3; } else if (state == 1) s += kFieldText[n ? 1 : 0]; } }
                if (t == "end") state = 0;
            }
            if (k.Is("w:instrText")) { code += k.Text(); return false; }
            if (k.Is("w:t") && state != 3) s += k.Text();
            if (k.Is("w:tab") && state != 3) s += '\t';
            if (k.Is("w:br")) s += ' ';
            return !k.Is("w:pPr") && !k.Is("w:rPr");
        });
        if (any) all += L"\n";
        any = true;
        all += Utf8ToWide(s);
    }
    return all;
}
static void Sections(Node& body, std::vector<Node*>& v) {
    Walk(body, [&](Node& n) { if (n.Is("w:sectPr")) { v.push_back(&n); return false; } return !n.Is("w:r") && !n.Is("w:sectPrChange"); });
}
static std::map<std::string, std::string> Rels(const Parts& p) {
    std::map<std::string, std::string> m;
    std::string x;
    if (p.Read(RelsName(p.doc), x)) if (P r = Parse(x)) for (auto& k : r->kids) if (k->Is("Relationship") && k->Attr("TargetMode") != "External") m[std::string(k->Attr("Id"))] = Resolved(p.doc, XmlUnescape(k->Attr("Target")));
    return m;
}
std::vector<Edge> Edges(Parts& p) {
    std::vector<Edge> v;
    std::string x;
    if (!p.Read(p.doc, x)) return v;
    P root = Parse(x);
    Node* body = root ? root->Kid("w:body") : nullptr;
    if (!body) return v;
    auto rels = Rels(p);
    std::vector<Node*> sects;
    Sections(*body, sects);
    std::set<std::string> seen;
    bool have[2] = {false, false};
    for (size_t s = 0; s < sects.size(); ++s) for (auto& k : sects[s]->kids) {
        bool h = k->Is("w:headerReference");
        if (!h && !k->Is("w:footerReference")) continue;
        Edge e;
        e.header = h;
        e.type = k->Has("w:type") ? std::string(k->Attr("w:type")) : "default";
        e.section = (int)s;
        auto r = rels.find(std::string(k->Attr("r:id")));
        std::string y;
        if (r == rels.end() || !seen.insert(r->second).second || !p.Read(r->second, y)) continue;
        e.part = r->second;
        if (P q = Parse(y)) e.text = EdgeText(*q, e.other);
        have[h ? 0 : 1] |= e.type == "default";
        v.push_back(e);
    }
    for (int i = 0; i < 2; ++i) if (!have[i]) { Edge e; e.header = i == 0; e.type = "default"; v.push_back(e); }
    std::stable_sort(v.begin(), v.end(), [](const Edge& a, const Edge& b) { return a.header > b.header; });
    return v;
}
static void AddText(Node& para, const std::string& text, const Node* rPr) {
    auto run = [&]() { P r = Make("w:r"); if (rPr) r->Add(Clone(*rPr)); return r; };
    auto plain = [&](const std::string& t) {
        size_t a = 0;
        while (a <= t.size()) {
            size_t b = t.find('\t', a);
            std::string piece = t.substr(a, b == std::string::npos ? b : b - a);
            if (!piece.empty()) { P r = run(); P x = Make("w:t", {{"xml:space", "preserve"}}); x->SetText(piece); r->Add(x); para.Add(r); }
            if (b == std::string::npos) break;
            P r = run(); r->Add(Make("w:tab")); para.Add(r);
            a = b + 1;
        }
    };
    size_t a = 0;
    while (a < text.size()) {
        size_t p1 = text.find(kFieldText[0], a), p2 = text.find(kFieldText[1], a), p = std::min(p1, p2);
        plain(text.substr(a, p == std::string::npos ? p : p - a));
        if (p == std::string::npos) break;
        bool pages = p == p2;
        auto mark = [&](const char* t) { P r = run(); r->Add(Make("w:fldChar", {{"w:fldCharType", t}})); para.Add(r); };
        mark("begin");
        { P r = run(); P x = Make("w:instrText", {{"xml:space", "preserve"}}); x->SetText(pages ? " NUMPAGES " : " PAGE "); r->Add(x); para.Add(r); }
        mark("separate");
        { P r = run(); P x = Make("w:t"); x->SetText("1"); r->Add(x); para.Add(r); }
        mark("end");
        a = p + (pages ? 7 : 6);
    }
}
void SetEdge(Parts& p, const Edge& e, const std::wstring& text) {
    std::vector<std::string> lines;
    { std::wstring t = text; t.erase(std::remove(t.begin(), t.end(), L'\r'), t.end()); while (!t.empty() && t.back() == L'\n') t.pop_back(); size_t a = 0; for (;;) { size_t b = t.find(L'\n', a); lines.push_back(WideToUtf8(t.substr(a, b == std::wstring::npos ? b : b - a))); if (b == std::wstring::npos) break; a = b + 1; } }
    std::string x;
    P root;
    std::string part = e.part;
    if (!part.empty() && p.Read(part, x)) root = Parse(x);
    if (!root) {
        std::string dir = p.doc.substr(0, p.doc.rfind('/') + 1), y;
        for (int i = 1;; ++i) { part = dir + (e.header ? "header" : "footer") + "AO" + std::to_string(i) + ".xml"; if (!p.Read(part, y)) break; }
        root = Make(e.header ? "w:hdr" : "w:ftr", {{"xmlns:w", kW}, {"xmlns:r", kR}});
        // into the package, and into the first section: the ones after it take it from there
        std::string rels, ct, d, id;
        P r = p.Read(RelsName(p.doc), rels) ? Parse(rels) : nullptr;
        if (!r) r = Make("Relationships", {{"xmlns", "http://schemas.openxmlformats.org/package/2006/relationships"}});
        std::set<std::string> ids;
        for (auto& k : r->kids) ids.insert(std::string(k->Attr("Id")));
        for (int i = 1;; ++i) { id = "rIdAO" + std::to_string(i); if (!ids.count(id)) break; }
        r->Add(Make("Relationship", {{"Id", id}, {"Type", std::string(kR) + (e.header ? "/header" : "/footer")}, {"Target", part.substr(dir.size())}}));
        p.now[RelsName(p.doc)] = xd::Document(*r);
        if (p.Read("[Content_Types].xml", ct)) if (P c = Parse(ct)) {
            c->Add(Make("Override", {{"PartName", "/" + part}, {"ContentType", std::string("application/vnd.openxmlformats-officedocument.wordprocessingml.") + (e.header ? "header" : "footer") + "+xml"}}));
            p.now["[Content_Types].xml"] = xd::Document(*c);
        }
        if (p.Read(p.doc, d)) if (P q = Parse(d)) if (Node* body = q->Kid("w:body")) {
            std::vector<Node*> s;
            Sections(*body, s);
            if (s.empty()) s.push_back(body->Add(Make("w:sectPr")));
            s[0]->kids.insert(s[0]->kids.begin(), Make(e.header ? "w:headerReference" : "w:footerReference", {{"w:type", "default"}, {"r:id", id}}));
            q->Set("xmlns:r", std::string(q->Has("xmlns:r") ? q->Attr("xmlns:r") : kR));
            p.now[p.doc] = xd::Document(*q);
        }
    }
    // the paragraphs that hold only text, with their looks
    std::vector<size_t> at;
    for (size_t i = 0; i < root->kids.size(); ++i) {
        if (!root->kids[i]->Is("w:p")) continue;
        at.push_back(i);
    }
    P pPr, rPr;
    std::vector<P> made;
    for (size_t l = 0; l < std::max(lines.size(), at.size()); ++l) {
        Node* old = l < at.size() ? root->kids[at[l]].get() : nullptr;
        bool other = false;
        std::wstring was;
        if (old) {
            Node one;
            one.kids.push_back(root->kids[at[l]]);
            was = EdgeText(one, other);
            if (Node* k = old->Kid("w:pPr")) pPr = Clone(*k);
            Look(*old, [&](const Node& k) { if (k.Is("w:r") && !AllText(k).empty()) { if (const Node* q = k.Kid("w:rPr")) rPr = Clone(*q); else rPr = nullptr; } return !k.Is("w:r"); });
        }
        std::string want = l < lines.size() ? lines[l] : "";
        if (old && WideToUtf8(was) == want) continue;
        if (old) {                                            // pictures stay where they are, the text is new
            std::vector<P> keep;
            for (auto& k : old->kids) { bool pic = false; Look(*k, [&](const Node& q) { pic |= q.Is("w:drawing") || q.Is("w:pict") || q.Is("w:object"); return !pic; }); if (k->Is("w:pPr") || pic) keep.push_back(k); }
            old->kids = keep;
            AddText(*old, want, rPr.get());
        } else {
            P n = Make("w:p");
            if (pPr) n->Add(Clone(*pPr)); else if (e.part.empty()) n->Add(Fragment("<w:pPr><w:jc w:val=\"center\"/></w:pPr>"));
            AddText(*n, want, rPr.get());
            made.push_back(n);
        }
    }
    size_t end = at.empty() ? root->kids.size() : at.back() + 1;
    root->kids.insert(root->kids.begin() + end, made.begin(), made.end());
    for (size_t i = at.size(); i-- > std::max<size_t>(1, lines.size());) {  // lines that are gone
        Node& k = *root->kids[at[i]];
        bool pic = false;
        Look(k, [&](const Node& q) { pic |= q.Is("w:drawing") || q.Is("w:pict") || q.Is("w:object"); return !pic; });
        if (!pic) root->kids.erase(root->kids.begin() + at[i]);
    }
    bool any = false;
    for (auto& k : root->kids) any |= k->Is("w:p");
    if (!any) root->Add(Make("w:p"));
    p.now[part] = xd::Document(*root);
}

// ---------------------------------------------------------------- letters
static const wchar_t kOpen = 0xAB, kClose = 0xBB;             // « »
static void NamesIn(const std::wstring& t, std::vector<std::wstring>& v) {
    for (size_t a = 0; (a = t.find(kOpen, a)) != std::wstring::npos; ++a) {
        size_t b = t.find(kClose, a);
        if (b == std::wstring::npos) break;
        std::wstring n = t.substr(a + 1, b - a - 1);
        if (n.empty() || n.size() > 100 || n.find(kOpen) != std::wstring::npos) continue;
        if (std::find(v.begin(), v.end(), n) == v.end()) v.push_back(n);
    }
}
std::vector<std::wstring> Places(const ::Document& d) {
    std::vector<std::wstring> v;
    for (auto& b : d.blocks) {
        if (!b.isTable) { NamesIn(b.p.Text(), v); continue; }
        for (auto& r : b.t.rows) for (auto& c : r) for (auto& p : c) NamesIn(p.Text(), v);
    }
    return v;
}
static std::wstring Key(const std::wstring& s) { std::wstring o; for (wchar_t c : Low(s)) if (c != L' ' && c != L'_' && c != 0xA0) o += c; return o; }  // Word writes First_Name for First Name
static void FillPara(Node& para, const std::map<std::wstring, std::wstring>& with) {
    std::vector<Node*> t;
    std::wstring all;
    std::vector<size_t> from;
    Walk(para, [&](Node& n) { if (n.Is("w:p") && &n != &para) return false; if (n.Is("w:t")) { t.push_back(&n); from.push_back(all.size()); all += Utf8ToWide(n.Text()); return false; } return true; });
    if (all.find(kOpen) == std::wstring::npos) return;
    std::vector<std::wstring> piece;
    for (size_t i = 0; i < t.size(); ++i) piece.push_back(all.substr(from[i], (i + 1 < t.size() ? from[i + 1] : all.size()) - from[i]));
    for (size_t e = all.size(); e > 0;) {
        size_t b = all.rfind(kClose, e - 1);
        if (b == std::wstring::npos) break;
        size_t a = all.rfind(kOpen, b);
        if (a == std::wstring::npos) break;
        e = a;
        auto w = with.find(Key(all.substr(a + 1, b - a - 1)));
        if (w == with.end()) { if (!a) break; continue; }
        for (size_t i = t.size(); i-- > 0;) {                 // out of the pieces it stands in, into the first of them
            size_t s = from[i], end = i + 1 < t.size() ? from[i + 1] : all.size();
            if (end <= a || s > b) continue;
            size_t x = std::max(a, s) - s, y = std::min(b + 1, end) - s;
            piece[i].replace(x, y - x, s <= a ? w->second : L"");
        }
        if (!a) break;
    }
    for (size_t i = 0; i < t.size(); ++i) {
        std::string u = WideToUtf8(piece[i]);
        if (u.find('\n') == std::string::npos) { t[i]->SetText(u); t[i]->Set("xml:space", "preserve"); continue; }
        // several lines in a cell of the list, such as an address
        Node* run = nullptr;
        Walk(para, [&](Node& n) { for (auto& k : n.kids) if (k.get() == t[i]) run = &n; return true; });
        if (!run) continue;
        size_t at = run->IndexOf(t[i]), a = 0;
        std::vector<P> v;
        for (;;) {
            size_t b = u.find('\n', a);
            P x = Make("w:t", {{"xml:space", "preserve"}});
            x->SetText(u.substr(a, b == std::string::npos ? b : b - a));
            v.push_back(x);
            if (b == std::string::npos) break;
            v.push_back(Make("w:br"));
            a = b + 1;
        }
        run->kids.erase(run->kids.begin() + at);
        run->kids.insert(run->kids.begin() + at, v.begin(), v.end());
    }
}
static void NoMergeFields(Node& root) {                       // the places become plain text; other fields stay
    Walk(root, [&](Node& n) {
        for (size_t i = 0; i < n.kids.size(); ++i) if (n.kids[i]->Is("w:fldSimple") && n.kids[i]->Attr("w:instr").find("MERGEFIELD") != std::string_view::npos) {
            P f = n.kids[i];
            n.kids.erase(n.kids.begin() + i);
            n.kids.insert(n.kids.begin() + i, f->kids.begin(), f->kids.end());
        }
        if (!n.Is("w:p") && !n.Is("w:hyperlink")) return true;
        for (size_t i = 0; i < n.kids.size(); ++i) {
            auto type = [&](size_t k) { Node* c = n.kids[k]->Is("w:r") ? n.kids[k]->Kid("w:fldChar") : nullptr; return c ? std::string(c->Attr("w:fldCharType")) : std::string(); };
            if (type(i) != "begin") continue;
            std::string code;
            size_t sep = 0, end = 0;
            int depth = 0;
            for (size_t k = i; k < n.kids.size() && !end; ++k) {
                std::string t = type(k);
                if (t == "begin") ++depth;
                if (t == "separate" && depth == 1) sep = k;
                if (t == "end" && --depth == 0) end = k;
                if (depth == 1 && !sep && n.kids[k]->Is("w:r")) if (Node* c = n.kids[k]->Kid("w:instrText")) code += c->Text();
            }
            if (!end || !sep || code.find("MERGEFIELD") == std::string::npos) continue;
            n.kids.erase(n.kids.begin() + end);
            n.kids.erase(n.kids.begin() + i, n.kids.begin() + sep + 1);
        }
        return true;
    });
}
void Letters(Parts& p, const std::vector<std::wstring>& names, const std::vector<std::vector<std::wstring>>& rows) {
    std::string x;
    if (!p.Read(p.doc, x)) return;
    P root = Parse(x);
    Node* body = root ? root->Kid("w:body") : nullptr;
    if (!body) return;
    NoMergeFields(*body);
    P sect;
    if (Node* s = body->Kid("w:sectPr")) { sect = Clone(*s); body->Drop("w:sectPr"); } else sect = Make("w:sectPr");
    sect->Drop("w:sectPrChange");
    // a letter is a section of its own, so its pages count from 1
    auto one = [&](bool last) {
        P s = Clone(*sect);
        static const std::initializer_list<const char*> order = {"w:headerReference", "w:footerReference", "w:footnotePr", "w:endnotePr", "w:type", "w:pgSz", "w:pgMar", "w:paperSrc", "w:pgBorders", "w:lnNumType", "w:pgNumType", "w:cols", "w:formProt", "w:vAlign", "w:noEndnote", "w:titlePg", "w:textDirection", "w:bidi", "w:rtlGutter", "w:docGrid", "w:printerSettings"};
        s->Drop("w:type");
        s->Need("w:type", order)->Set("w:val", "nextPage");
        Node* n = s->Need("w:pgNumType", order);
        if (!n->Has("w:start")) n->Set("w:start", "1");
        (void)last;
        return s;
    };
    std::vector<P> master = body->kids, out;
    std::string notes[2], dir = p.doc.substr(0, p.doc.rfind('/') + 1);
    // footnotes are written once for each letter
    P note[2];
    int next[2] = {1, 1};
    std::string file[2];
    for (auto& r : Rels(p)) for (int k = 0; k < 2; ++k) if (Ends(r.second, k ? "endnotes.xml" : "footnotes.xml")) { std::string y; if (p.Read(r.second, y) && (note[k] = Parse(y))) { file[k] = r.second; for (auto& q : note[k]->kids) next[k] = std::max(next[k], q->Int("w:id", 0) + 1); } }
    int draw = 1;
    for (size_t r = 0; r < rows.size(); ++r) {
        std::map<std::wstring, std::wstring> with;
        for (size_t c = 0; c < names.size(); ++c) with.emplace(Key(names[c]), c < rows[r].size() ? rows[r][c] : L"");
        P one1 = Make("x");
        for (auto& k : master) if (!k->name.empty()) one1->Add(Clone(*k));
        Walk(*one1, [&](Node& n) {
            for (size_t i = 0; i < n.kids.size();) {
                Node& k = *n.kids[i];
                bool gone = r > 0 && (k.Is("w:bookmarkStart") || k.Is("w:bookmarkEnd"));  // a name is there only once
                gone |= k.Is("w:commentRangeStart") || k.Is("w:commentRangeEnd");
                if (k.Is("w:r") && k.Kid("w:commentReference")) gone = true;
                if (gone) n.kids.erase(n.kids.begin() + i); else ++i;
            }
            if (n.Is("wp:docPr")) n.Set("id", std::to_string(draw++));
            for (int k = 0; k < 2; ++k) if (n.Is(k ? "w:endnoteReference" : "w:footnoteReference") && note[k] && r > 0) {
                for (auto& q : note[k]->kids) if (q->Attr("w:id") == n.Attr("w:id")) {
                    P c = Clone(*q);
                    std::string id = std::to_string(next[k]++);
                    c->Set("w:id", id);
                    n.Set("w:id", id);
                    note[k]->Add(c);
                    break;
                }
            }
            return true;
        });
        std::vector<Node*> paras;
        Walk(*one1, [&](Node& n) { if (n.Is("w:p")) paras.push_back(&n); return true; });
        for (auto q : paras) FillPara(*q, with);
        if (r + 1 < rows.size()) {
            Node* end = one1->kids.empty() || !one1->kids.back()->Is("w:p") ? one1->Add(Make("w:p")) : one1->kids.back().get();
            if (end->Way({"w:pPr", "w:sectPr"})) end = one1->Add(Make("w:p"));
            Node* pr = end->Kid("w:pPr");
            if (!pr) { end->kids.insert(end->kids.begin(), Make("w:pPr")); pr = end->kids[0].get(); }
            P s = one(false);
            size_t at = pr->kids.size();
            for (size_t i = 0; i < pr->kids.size(); ++i) if (pr->kids[i]->Is("w:pPrChange")) at = i;
            pr->kids.insert(pr->kids.begin() + at, s);
        }
        out.insert(out.end(), one1->kids.begin(), one1->kids.end());
    }
    out.push_back(rows.size() > 1 ? one(true) : sect);
    body->kids = out;
    p.now[p.doc] = xd::Document(*root);
    for (int k = 0; k < 2; ++k) if (note[k] && !file[k].empty()) p.now[file[k]] = xd::Document(*note[k]);
}

// ---------------------------------------------------------------- checking a document
std::vector<Finding> CheckWords(const ::Document& d) {
    std::vector<Finding> v;
    int level = 0, heads = 0;
    for (size_t i = 0; i < d.blocks.size() && v.size() < 500; ++i) {
        const Block& b = d.blocks[i];
        auto objects = [&](const Para& p) {
            for (auto& r : p.runs) if (r.kind == RK_OBJECT && r.ref >= 0 && r.ref < (int)d.objs.size()) {
                const Obj& o = d.objs[r.ref];
                if ((o.kind == OK_PICTURE || o.kind == OK_CHART) && o.alt.empty()) v.push_back({(int)i, o.kind == OK_CHART ? L"A chart without a description" : L"A picture without a description"});
            }
        };
        if (b.isTable) {
            for (auto& r : b.t.rows) for (auto& c : r) for (auto& p : c) objects(p);
            bool first = !b.t.rows.empty();
            if (first && b.t.rows.size() > 1) { int empty = 0; for (auto& c : b.t.rows[0]) empty += c.empty() || c[0].Text().empty(); if (empty && empty * 2 >= (int)b.t.rows[0].size()) v.push_back({(int)i, L"A table whose first row has empty cells instead of headings"}); }
            continue;
        }
        objects(b.p);
        std::wstring t = b.p.Text();
        if (b.p.heading) {
            ++heads;
            if (t.find_first_not_of(L" \t\xA0") == std::wstring::npos && b.p.runs.size() < 2) v.push_back({(int)i, L"An empty heading"});
            else if (level && b.p.heading > level + 1) v.push_back({(int)i, L"Heading level " + std::to_wstring(b.p.heading) + L" comes after level " + std::to_wstring(level) + L": " + t.substr(0, 100)});
            else if (!level && b.p.heading > 1) v.push_back({(int)i, L"The first heading has level " + std::to_wstring(b.p.heading) + L": " + t.substr(0, 100)});
            level = b.p.heading;
        }
        int empty = 0;
        for (size_t k = i; k < d.blocks.size() && !d.blocks[k].isTable && d.blocks[k].p.runs.empty() && !d.blocks[k].p.brBefore && !d.blocks[k].p.brAfter; ++k) ++empty;
        if (empty >= 4 && (i == 0 || d.blocks[i - 1].isTable || !d.blocks[i - 1].p.runs.empty())) v.push_back({(int)i, std::to_wstring(empty) + L" empty lines, one after another. Ctrl+Enter begins a new page"});
    }
    if (!heads && d.blocks.size() > 60) v.insert(v.begin(), {0, L"The document is long and has no headings. Ctrl+1 to Ctrl+3 make a line a heading"});
    return v;
}

}  // namespace wm
