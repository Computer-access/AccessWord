// More of a presentation: the data of its charts, comments, and objects that appear one after another.
#include <windows.h>

#include <algorithm>
#include <functional>

#include "chart.h"
#include "slides.h"
#include "xml.h"

namespace pp {

static std::string ChartRid(const Obj& o) {
    std::string rid;
    if (o.node) xd::Look(*o.node, [&](const Node& n) { if (n.Is("c:chart")) rid = XmlUnescape(n.Attr("r:id")); return true; });
    return rid;
}

// ---------------------------------------------------------------- charts
bool Deck::ChartData(int s, const Obj& o, Chart& c) const {
    std::string rid = ChartRid(o);
    const std::string* x = rid.empty() ? nullptr : Data(Target(slides_[s].part, rid));
    return x && ParseChartXml(*x, c);
}

static void Series(Node& n, std::vector<std::pair<Node*, size_t>>& out) {
    for (size_t i = 0; i < n.kids.size(); ++i) { if (n.kids[i]->Is("c:ser")) out.push_back({&n, i}); else if (!n.kids[i]->name.empty()) Series(*n.kids[i], out); }
}

// xml, workbook: the chart as it would be made new. When only numbers and names are different, the look of the
// chart in the file stays: its colors, axes and labels.
std::wstring Deck::SetChart(int s, int obj, const Chart& now, const std::string& xml, const std::string& workbook) {
    auto objs = Objects(s);
    std::string part = Target(slides_[s].part, ChartRid(objs[obj]));
    if (part.empty() || !Dom(part)) return L"The chart is missing in the file.";
    Chart was;
    const std::string* raw = Data(part);
    if (!raw || !ParseChartXml(*raw, was)) was.type = -1;
    P fresh = xd::Parse(Ns(xml));
    if (!fresh) return L"The chart could not be changed.";
    std::string book, link;
    for (auto& r : Rels(part)) if (r.type == "package" || r.type == "oleObject" || r.type == "externalLink") { if (r.type == "package" && !r.external && r.target.size() > 5 && _stricmp(r.target.c_str() + r.target.size() - 5, ".xlsx") == 0) book = r.target; else link = r.id; }
    Node* d = Edit(part);
    std::vector<std::pair<Node*, size_t>> a, b;
    Series(*d, a);
    Series(*fresh, b);
    if (was.type == now.type && !a.empty() && b.size() == now.series.size()) {
        // series that are not there any more go, the last one first
        for (size_t i = a.size(); i-- > b.size();) a[i].first->kids.erase(a[i].first->kids.begin() + a[i].second);
        a.clear();
        Series(*d, a);
        while (a.size() < b.size()) {
            auto last = a.back();
            P k = xd::Clone(*last.first->kids[last.second]);
            for (auto n : {"c:idx", "c:order"}) if (Node* x = k->Kid(n)) x->Set("val", std::to_string(a.size()));
            k->DropAll({"c:spPr", "c:dPt", "c:extLst"});  // its own color, not that of the one before
            last.first->kids.insert(last.first->kids.begin() + last.second + 1, k);
            a.clear();
            Series(*d, a);
        }
        for (size_t i = 0; i < b.size(); ++i) {
            Node &to = *a[i].first->kids[a[i].second], &from = *b[i].first->kids[b[i].second];
            for (auto n : {"c:tx", "c:cat", "c:val", "c:xVal", "c:yVal"}) {
                Node* f = from.Kid(n);
                Node* t = to.Kid(n);
                if (f && t) t->kids = f->kids;
                else if (f) to.Place(xd::Clone(*f), {"c:idx", "c:order", "c:tx", "c:spPr", "c:invertIfNegative", "c:marker", "c:explosion", "c:dPt", "c:dLbls", "c:trendline", "c:errBars", "c:cat", "c:val", "c:xVal", "c:yVal", "c:smooth", "c:shape", "c:extLst"});
            }
            if (Node* p = to.Kid("c:dPt")) if (p->Kid("c:idx") && p->Kid("c:idx")->Int("val") >= (int)now.cats.size()) to.Drop("c:dPt");
        }
        if (was.title != now.title) {
            Node *c = d->Kid("c:chart"), *f = fresh->Kid("c:chart");
            if (c && f) {
                c->DropAll({"c:title", "c:autoTitleDeleted"});
                size_t at = 0;
                for (auto n : {"c:title", "c:autoTitleDeleted"}) if (Node* k = f->Kid(n)) c->kids.insert(c->kids.begin() + at++, xd::Clone(*k));
            }
        }
    } else {
        P old = xd::Clone(*d);
        *d = *xd::Clone(*fresh);
        if (Node* e = old->Kid("c:externalData")) if (!book.empty()) d->Add(xd::Clone(*e));
    }
    if (!link.empty() && book.empty()) { DropRel(part, link); Edit(part)->Drop("c:externalData"); }
    if (!workbook.empty()) {
        if (book.empty()) {
            book = FreeName("ppt/embeddings/Microsoft_Excel_Worksheet", ".xlsx");
            Put(book, workbook);
            AddDefaultType("xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
            std::string rid = AddRel(part, "package", book);
            Node* q = Edit(part);
            q->Drop("c:externalData");
            P e = xd::Make("c:externalData", {{"r:id", rid}});
            e->Add(xd::Make("c:autoUpdate", {{"val", "0"}}));
            q->Place(e, {"c:date1904", "c:lang", "c:roundedCorners", "mc:AlternateContent", "c:style", "c:clrMapOvr", "c:pivotFmts", "c:protection", "c:chart", "c:spPr", "c:txPr", "c:externalData", "c:printSettings", "c:userShapes", "c:extLst"});
        } else Put(book, workbook);
    }
    return L"";
}

// ---------------------------------------------------------------- comments
static std::wstring When(std::string_view t) {  // 2026-12-26T10:20:30.000 -> 2026-12-26
    return Utf8ToWide(t.substr(0, 10));
}
std::vector<Remark> Deck::Remarks(int s) const {
    std::vector<Remark> v;
    std::map<std::string, std::wstring> old, modern;
    std::string pres = pres_;
    for (auto& r : Rels(pres)) {
        const Node* d = r.type == "commentAuthors" || r.type == "authors" ? Dom(r.target) : nullptr;
        if (d) xd::Look(*d, [&](const Node& k) {
            if (k.Is("p:cmAuthor")) old[std::string(k.Attr("id"))] = Utf8ToWide(XmlUnescape(k.Attr("name")));
            if (k.Is("p188:author")) modern[std::string(k.Attr("id"))] = Utf8ToWide(XmlUnescape(k.Attr("name")));
            return true;
        });
    }
    for (auto& r : Rels(slides_[s].part)) {
        const Node* d = r.type == "comments" ? Dom(r.target) : nullptr;
        if (!d) continue;
        int n = 0;
        xd::Look(*d, [&](const Node& k) {
            if (!k.Is("p:cm") && !k.Is("p188:cm") && !k.Is("p188:reply")) return true;
            Remark q;
            q.part = r.target;
            q.at = n++;
            q.modern = !k.Is("p:cm");
            q.answer = k.Is("p188:reply");
            auto& names = q.modern ? modern : old;
            auto w = names.find(std::string(k.Attr("authorId")));
            if (w != names.end()) q.who = w->second;
            q.when = When(q.modern ? k.Attr("created") : k.Attr("dt"));
            if (const Node* x = k.Kid("p:text")) q.text = Utf8ToWide(x->Text());
            if (const Node* x = k.Kid("p188:txBody")) q.text = PlainText(x);
            v.push_back(q);
            return true;
        });
    }
    return v;
}
static Node* RemarkNode(Node& d, int at) {
    Node* f = nullptr;
    int n = 0;
    xd::Walk(d, [&](Node& k) { if ((k.Is("p:cm") || k.Is("p188:cm") || k.Is("p188:reply")) && n++ == at) f = &k; return !f; });
    return f;
}
std::wstring Deck::AddRemark(int s, const std::wstring& who, const std::wstring& text) {
    for (int i = 0; i < Count(); ++i) for (auto& r : Rels(slides_[i].part)) if (r.type == "comments") if (const Node* d = Dom(r.target)) if (d->name.compare(0, 5, "p188:") == 0)
        return L"This presentation has comments of the newer kind. Here they can be read and deleted; new ones can only be written in PowerPoint.";
    if (strict_) return L"This presentation is in the strict form of PowerPoint's file format. Comments can only be written in PowerPoint.";
    std::string authors, part;
    for (auto& r : Rels(pres_)) if (r.type == "commentAuthors") authors = r.target;
    if (authors.empty() || !Dom(authors)) {
        authors = "ppt/commentAuthors.xml";
        Put(authors, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<p:cmAuthorLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"></p:cmAuthorLst>");
        AddType(authors, "application/vnd.openxmlformats-officedocument.presentationml.commentAuthors+xml");
        AddRel(pres_, "commentAuthors", authors);
    }
    Node* a = Edit(authors);
    Node* me = nullptr;
    int id = 0, color = 0;
    for (auto& k : a->kids) if (k->Is("p:cmAuthor")) { if (Utf8ToWide(XmlUnescape(k->Attr("name"))) == who) me = k.get(); id = std::max(id, k->Int("id") + 1); ++color; }
    if (!me) {
        std::wstring ini;
        for (size_t i = 0; i < who.size() && ini.size() < 4; ++i) if (!i || who[i - 1] == L' ') ini += who[i];
        me = a->Add(xd::Make("p:cmAuthor", {{"id", std::to_string(id)}, {"name", WideToUtf8(who)}, {"initials", WideToUtf8(ini)}, {"lastIdx", "0"}, {"clrIdx", std::to_string(color)}}));
    }
    int idx = me->Int("lastIdx") + 1;
    me->Set("lastIdx", std::to_string(idx));
    std::string author(me->Attr("id"));
    for (auto& r : Rels(slides_[s].part)) if (r.type == "comments") part = r.target;
    if (part.empty() || !Dom(part)) {
        part = FreeName("ppt/comments/comment", ".xml");
        Put(part, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<p:cmLst xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"></p:cmLst>");
        AddType(part, "application/vnd.openxmlformats-officedocument.presentationml.comments+xml");
        AddRel(slides_[s].part, "comments", part);
    }
    SYSTEMTIME t;
    GetLocalTime(&t);
    char when[40];
    snprintf(when, sizeof(when), "%04d-%02d-%02dT%02d:%02d:%02d.%03d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    int n = (int)Remarks(s).size();
    P c = xd::Make("p:cm", {{"authorId", author}, {"dt", when}, {"idx", std::to_string(idx)}});
    c->Add(xd::Make("p:pos", {{"x", std::to_string(10 + 136 * (n % 8))}, {"y", std::to_string(10 + 136 * (n % 8))}}));
    P x = xd::Make("p:text");
    std::wstring w;
    for (wchar_t ch : text) if (ch != L'\r') w += ch;
    x->SetText(WideToUtf8(w));
    c->Add(x);
    Edit(part)->Add(c);
    return L"";
}
std::wstring Deck::SetRemark(int s, int i, const std::wstring& text) {
    auto v = Remarks(s);
    if (i < 0 || i >= (int)v.size()) return L"The comment is gone.";
    if (v[i].modern) return L"This comment is of the newer kind. Only PowerPoint can change it.";
    Node* n = RemarkNode(*Edit(v[i].part), v[i].at);
    Node* x = n ? n->Kid("p:text") : nullptr;
    if (!x) return L"The comment is gone.";
    std::wstring w;
    for (wchar_t ch : text) if (ch != L'\r') w += ch;
    x->SetText(WideToUtf8(w));
    return L"";
}
std::wstring Deck::DeleteRemark(int s, int i) {  // a conversation goes with its answers
    auto v = Remarks(s);
    if (i < 0 || i >= (int)v.size()) return L"The comment is gone.";
    Node* d = Edit(v[i].part);
    Node* n = RemarkNode(*d, v[i].at);
    std::function<bool(Node&)> drop = [&](Node& k) {
        for (size_t j = 0; j < k.kids.size(); ++j) { if (k.kids[j].get() == n) { k.kids.erase(k.kids.begin() + j); return true; } if (!k.kids[j]->name.empty() && drop(*k.kids[j])) return true; }
        return false;
    };
    if (!n || !drop(*d)) return L"The comment is gone.";
    bool any = false;
    for (auto& k : d->kids) any |= !k->name.empty();
    if (!any) for (auto& r : Rels(slides_[s].part)) if (r.type == "comments" && r.target == v[i].part) { DropRel(slides_[s].part, r.id); break; }
    return L"";
}

// ---------------------------------------------------------------- one after another
static bool Effect(const Node& n) { const Node* c = n.Is("p:par") ? n.Kid("p:cTn") : nullptr; return c && c->Has("presetClass"); }
static const Node* MainSequence(const Node* timing) {
    const Node* f = nullptr;
    if (timing) xd::Look(*timing, [&](const Node& k) { if (k.Is("p:cTn") && k.Attr("nodeType") == "mainSeq") f = &k; return !f; });
    return f;
}
static bool OnClick(const Node& step) {  // else it starts by itself with the slide
    const Node* c = step.Way({"p:cTn", "p:stCondLst", "p:cond"});
    return c && c->Attr("delay") == "indefinite";
}
// What each press shows. The first entry is what the slide starts without.
std::vector<Unseen> Deck::Steps(int s) const {
    std::vector<Unseen> v;
    const Node* m = MainSequence(SlideDom(s)->Kid("p:timing"));
    const Node* l = m ? m->Kid("p:childTnLst") : nullptr;
    if (!l) return v;
    std::set<std::pair<int, int>> seen;
    v.emplace_back();
    for (auto& st : l->kids) {
        if (!st->Is("p:par")) continue;
        Unseen u;
        xd::Look(*st, [&](const Node& k) {
            if (!Effect(k)) return true;
            if (k.Kid("p:cTn")->Attr("presetClass") != "entr") return false;
            xd::Look(k, [&](const Node& t) {
                if (!t.Is("p:spTgt")) return true;
                int id = t.Int("spid");
                const Node* r = t.Way({"p:txEl", "p:pRg"});
                if (!r) { if (seen.insert({id, -1}).second) u.objs.insert(id); }
                else for (int p = r->Int("st"); p <= r->Int("end") && p < 1000; ++p) if (seen.insert({id, p}).second) u.paras[id].insert(p);
                return false;
            });
            return false;
        });
        if (!OnClick(*st) || (u.objs.empty() && u.paras.empty())) { for (int o : u.objs) seen.insert({o, -1}); continue; }
        v[0].objs.insert(u.objs.begin(), u.objs.end());
        for (auto& p : u.paras) v[0].paras[p.first].insert(p.second.begin(), p.second.end());
        v.push_back(u);
    }
    if (v.size() == 1) v.clear();
    return v;
}

std::wstring Deck::SetAppear(int s, int obj, int how) {  // 0: at once, 1: the whole object on a press, 2: each paragraph on a press
    auto objs = Objects(s);
    const Obj& o = objs[obj];
    if (!o.id) return L"This object cannot have an effect.";
    if (o.depth) return L"An object inside a group cannot appear by itself. Choose the group.";
    int id = o.id;
    std::vector<int> paras;
    if (how == 2) {
        const Node* tx = o.node->Kid("p:txBody");
        int n = 0;
        if (tx) for (auto& k : tx->kids) if (k->Is("a:p")) { bool any = false; for (auto& r : k->kids) any |= r->Is("a:r") || r->Is("a:fld") || (!r->name.empty() && !r->Is("a:pPr") && !r->Is("a:endParaRPr") && !r->Is("a:br")); if (any) paras.push_back(n); ++n; }
        if (paras.empty()) return L"This object has no text whose points could appear one after another.";
    }
    bool media = false;
    if (const Node* t = SlideDom(s)->Kid("p:timing")) xd::Look(*t, [&](const Node& k) {
        if (!k.Is("p:video") && !k.Is("p:audio")) return true;
        xd::Look(k, [&](const Node& q) { media |= q.Is("p:spTgt") && q.Int("spid") == id; return true; });
        return false;
    });
    if (media) return L"This is a video or a sound. When it appears can only be changed in PowerPoint.";
    DropEffects(s, id, -1, 0);
    if (!how) return L"";
    Node* d = Edit(slides_[s].part);
    int next = 1;
    if (Node* t = d->Kid("p:timing")) xd::Look(*t, [&](const Node& k) { if (k.Is("p:cTn")) next = std::max(next, k.Int("id") + 1); return true; });
    if (!MainSequence(d->Kid("p:timing"))) {
        P t = xd::Fragment("<p:timing><p:tnLst><p:par><p:cTn id=\"1\" dur=\"indefinite\" restart=\"never\" nodeType=\"tmRoot\"><p:childTnLst><p:seq concurrent=\"1\" nextAc=\"seek\">"
                           "<p:cTn id=\"2\" dur=\"indefinite\" nodeType=\"mainSeq\"><p:childTnLst></p:childTnLst></p:cTn><p:prevCondLst><p:cond evt=\"onPrev\" delay=\"0\"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:prevCondLst>"
                           "<p:nextCondLst><p:cond evt=\"onNext\" delay=\"0\"><p:tgtEl><p:sldTgt/></p:tgtEl></p:cond></p:nextCondLst></p:seq></p:childTnLst></p:cTn></p:par></p:tnLst></p:timing>");
        // a slide with only a video or a sound has its timing already; the sequence joins it there
        Node* root = nullptr;
        if (Node* old = d->Kid("p:timing")) xd::Walk(*old, [&](Node& k) { if (!root && k.Is("p:cTn") && k.Attr("nodeType") == "tmRoot") root = &k; return !root; });
        if (root) {
            P seq;
            xd::Walk(*t, [&](Node& k) { if (!seq && k.Is("p:childTnLst")) seq = k.kids[0]; return !seq; });
            for (auto& c : seq->kids) if (c->Is("p:cTn")) c->Set("id", std::to_string(next++));
            Node* in = root->Need("p:childTnLst", {"p:stCondLst", "p:endCondLst", "p:endSync", "p:iterate", "p:childTnLst", "p:subTnLst"});
            in->kids.insert(in->kids.begin(), seq);
        } else {
            d->Drop("p:timing");
            next = 3;
            d->Place(t, {"p:cSld", "p:clrMapOvr", "mc:AlternateContent", "p:transition", "p:timing", "p:extLst"});
        }
    }
    Node* list = const_cast<Node*>(MainSequence(d->Kid("p:timing")))->Need("p:childTnLst", {"p:stCondLst", "p:endCondLst", "p:endSync", "p:iterate", "p:childTnLst", "p:subTnLst"});
    std::string sid = std::to_string(id);
    auto add = [&](int para) {
        auto n = [&]() { return "id=\"" + std::to_string(next++) + "\""; };
        std::string to = para < 0 ? "<p:spTgt spid=\"" + sid + "\"/>" : "<p:spTgt spid=\"" + sid + "\"><p:txEl><p:pRg st=\"" + std::to_string(para) + "\" end=\"" + std::to_string(para) + "\"/></p:txEl></p:spTgt>";
        std::string zero = "<p:stCondLst><p:cond delay=\"0\"/></p:stCondLst>", group = o.kind == OB_TEXT ? " grpId=\"0\"" : "";
        std::string a = n(), b = n(), c = n(), e = n();
        list->Add(xd::Fragment("<p:par><p:cTn " + a + " fill=\"hold\"><p:stCondLst><p:cond delay=\"indefinite\"/></p:stCondLst><p:childTnLst><p:par><p:cTn " + b + " fill=\"hold\">" + zero +
            "<p:childTnLst><p:par><p:cTn " + c + " presetID=\"1\" presetClass=\"entr\" presetSubtype=\"0\" fill=\"hold\"" + group + " nodeType=\"clickEffect\">" + zero + "<p:childTnLst><p:set><p:cBhvr><p:cTn " + e +
            " dur=\"1\" fill=\"hold\">" + zero + "</p:cTn><p:tgtEl>" + to + "</p:tgtEl><p:attrNameLst><p:attrName>style.visibility</p:attrName></p:attrNameLst></p:cBhvr><p:to><p:strVal val=\"visible\"/></p:to></p:set>"
            "</p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par></p:childTnLst></p:cTn></p:par>"));
    };
    if (how == 1) add(-1); else for (int p : paras) add(p);
    if (o.kind == OB_TEXT) {
        Node* b = d->Kid("p:timing")->Need("p:bldLst", {"p:tnLst", "p:bldLst", "p:extLst"});
        P k = xd::Make("p:bldP", {{"spid", sid}, {"grpId", "0"}});
        if (how == 2) k->Set("build", "p");
        else if (o.node->Way({"p:spPr", "a:solidFill"}) || o.node->Kid("p:style")) k->Set("animBg", "1");
        b->Add(k);
    }
    return L"";
}
int Deck::AppearOf(int s, const Obj& o) const {
    int how = 0;
    for (auto& u : Steps(s)) { if (u.objs.count(o.id)) how = std::max(how, 1); if (u.paras.count(o.id)) how = 2; }
    return how;
}

}  // namespace pp
