// Text of a presentation: reading and changing a text body (a:p, a:r, a:br, a:fld), and the look it
// takes from the layout, the slide master and the theme.
#include "slides.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

#include "sort.h"
#include "xml.h"

namespace pp {

static const std::initializer_list<const char*> kParaOrder = {"a:lnSpc", "a:spcBef", "a:spcAft", "a:buClrTx", "a:buClr", "a:buSzTx", "a:buSzPct", "a:buSzPts", "a:buFontTx",
                                                               "a:buFont", "a:buNone", "a:buAutoNum", "a:buChar", "a:buBlip", "a:tabLst", "a:defRPr"};
static const std::initializer_list<const char*> kRunOrder = {"a:ln", "a:noFill", "a:solidFill", "a:gradFill", "a:blipFill", "a:pattFill", "a:grpFill", "a:effectLst", "a:effectDag",
                                                              "a:highlight", "a:uLnTx", "a:uLn", "a:uFillTx", "a:uFill", "a:latin", "a:ea", "a:cs", "a:sym", "a:hlinkClick", "a:hlinkMouseOver", "a:rtl"};

// ---------------------------------------------------------------- a text body as items
enum ItemKind { IT_RUN, IT_BREAK, IT_FIELD, IT_OTHER };
struct Item {
    ItemKind kind = IT_RUN;
    std::wstring text;
    P look;                // a:rPr, may be empty
    P node;                // the element of a field or of something not known here
    bool fresh = false;    // its text was typed now
};
struct Para {
    P node;                // as it is in the file, while it is not changed
    P props, end;          // a:pPr, a:endParaRPr
    std::vector<Item> items;
    bool changed = false;
    size_t Len() const { size_t n = 0; for (auto& i : items) n += i.text.size(); return n; }
};

static std::wstring RunText(const Node& r) {
    std::wstring w;
    for (auto& k : r.kids) if (k->Is("a:t")) w += Utf8ToWide(k->Text());
    for (auto& c : w) if (c == L'\n' || c == L'\r' || c == L'\v' || c == L'\xFFFC') c = L' ';
    return w;
}
static P KidCopy(const Node& n, const char* name) { const Node* k = n.Kid(name); return k ? xd::Clone(*k) : nullptr; }

static Para ReadPara(const P& p) {
    Para q;
    q.node = p;
    for (auto& k : p->kids) {
        if (k->name.empty()) continue;
        if (k->Is("a:pPr")) q.props = k;
        else if (k->Is("a:endParaRPr")) q.end = k;
        else {
            Item i;
            i.look = KidCopy(*k, "a:rPr");
            if (k->Is("a:r")) i.text = RunText(*k);
            else if (k->Is("a:br")) { i.kind = IT_BREAK; i.text = L"\v"; }
            else if (k->Is("a:fld")) { i.kind = IT_FIELD; i.text = RunText(*k); i.node = k; }
            else { i.kind = IT_OTHER; i.text = L"\xFFFC"; i.node = k; }
            if (i.text.empty() && i.kind != IT_FIELD) continue;
            q.items.push_back(i);
        }
    }
    return q;
}
static std::vector<Para> ReadBody(const Node& tx) {
    std::vector<Para> v;
    for (auto& k : tx.kids) if (k->Is("a:p")) v.push_back(ReadPara(k));
    if (v.empty()) { Para p; p.changed = true; v.push_back(p); }
    return v;
}
static std::string Written(const P& n) { std::string s; if (n) xd::Write(*n, s); return s; }

// The language of what was typed, for spelling and for screen readers that change their voice with it.
static void SetLanguage(Item& i) {
    std::string now = i.look ? std::string(i.look->Attr("lang")) : "", want;
    std::wstring loc = SortLocale(i.text);
    if (!loc.empty()) want = WideToUtf8(loc);
    else {
        bool latin = false;
        for (wchar_t c : i.text) if ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z')) latin = true;
        if (latin && now.size() > 3 && now.compare(now.size() - 3, 3, "-IN") == 0 && now != "en-IN") want = "en-IN";
        if (latin && now.empty()) want = "en-IN";
    }
    if (want.empty() || now.compare(0, 2, want, 0, 2) == 0) return;
    i.look = i.look ? xd::Clone(*i.look) : xd::Make("a:rPr");
    i.look->Set("lang", want);
}

static void WriteBody(Node& tx, std::vector<Para>& v) {
    std::vector<P> out;
    for (auto& k : tx.kids) if (!k->Is("a:p") && !k->name.empty() && !k->Is("a:extLst")) out.push_back(k);
    for (auto& p : v) {
        if (!p.changed && p.node) { out.push_back(p.node); continue; }
        P n = xd::Make("a:p");
        if (p.props && (!p.props->attrs.empty() || !p.props->kids.empty())) n->Add(p.props);
        std::vector<Item> t;
        for (auto& i : p.items) {
            if (i.text.empty()) continue;
            if (i.kind == IT_RUN && i.fresh) SetLanguage(i);
            if (i.look && i.fresh) { i.look = xd::Clone(*i.look); i.look->Del("err"); }
            if (!t.empty() && t.back().kind == IT_RUN && i.kind == IT_RUN && Written(t.back().look) == Written(i.look)) { t.back().text += i.text; continue; }
            t.push_back(i);
        }
        for (auto& i : t) {
            if (i.kind == IT_OTHER || i.kind == IT_FIELD) {
                P f = i.node;
                if (i.kind == IT_FIELD && Written(i.look) != Written(KidCopy(*f, "a:rPr"))) {
                    f = xd::Clone(*f);
                    f->Drop("a:rPr");
                    if (i.look) f->kids.insert(f->kids.begin(), i.look);
                }
                n->Add(f);
                continue;
            }
            P r = xd::Make(i.kind == IT_BREAK ? "a:br" : "a:r");
            if (i.look) r->Add(i.look);
            if (i.kind == IT_RUN) { P s = xd::Make("a:t"); s->SetText(WideToUtf8(i.text)); r->Add(s); }
            n->Add(r);
        }
        if (p.end) n->Add(p.end);
        out.push_back(n);
        p.node = n;
        p.changed = false;
    }
    if (Node* e = tx.Kid("a:extLst")) for (auto& k : tx.kids) if (k.get() == e) out.push_back(k);
    tx.kids = out;
}

std::wstring PlainText(const Node* body) {
    std::wstring s;
    if (!body) return s;
    bool first = true;
    for (auto& k : body->kids) {
        if (!k->Is("a:p")) continue;
        if (!first) s += L'\n';
        first = false;
        for (auto& i : ReadPara(k).items) s += i.text;
    }
    return s;
}

std::wstring SpokenText(const Node* body) {
    std::wstring s = PlainText(body);
    if (s.find(L'\xFFFC') == std::wstring::npos) return s;
    std::vector<std::wstring> other;
    for (auto& k : body->kids) if (k->Is("a:p")) for (auto& i : ReadPara(k).items) if (i.kind == IT_OTHER) {
        std::wstring t;
        xd::Look(*i.node, [&](const Node& n) { if (n.Is("mc:Fallback")) return false; if (n.Is("m:t")) t += Utf8ToWide(n.Text()) + L" "; return true; });
        other.push_back(t.empty() ? L" object " : L" equation " + t);
    }
    std::wstring o;
    size_t n = 0;
    for (wchar_t c : s) if (c == L'\xFFFC' && n < other.size()) o += other[n++]; else o += c;
    return o;
}

// The paragraph and the place in it
static void Find(const std::vector<Para>& v, size_t pos, size_t& p, size_t& at) {
    for (p = 0; p < v.size(); ++p) {
        size_t n = v[p].Len();
        if (pos <= n) { at = pos; return; }
        pos -= n + 1;
    }
    p = v.size() - 1;
    at = v[p].Len();
}
// Divides the items of a paragraph at a place; gives the number of the item that starts there
static size_t Split(Para& p, size_t at) {
    size_t i = 0;
    for (; i < p.items.size(); ++i) {
        size_t n = p.items[i].text.size();
        if (at == 0) return i;
        if (at < n) {
            Item a = p.items[i], b = a;
            if (a.kind == IT_FIELD) a.kind = b.kind = IT_RUN;  // half a page number is only a text
            a.text.resize(at);
            b.text.erase(0, at);
            p.items[i] = a;
            p.items.insert(p.items.begin() + i + 1, b);
            return i + 1;
        }
        at -= n;
    }
    return i;
}
static P AsEnd(const P& look) {
    if (!look) return nullptr;
    P e = xd::Clone(*look);
    e->name = "a:endParaRPr";
    e->DropAll({"a:hlinkClick", "a:hlinkMouseOver"});
    return e;
}
static P AsRun(const P& end) {
    if (!end) return nullptr;
    P e = xd::Clone(*end);
    e->name = "a:rPr";
    return e;
}

struct ParaChange { size_t at; int removed, added; };  // paragraphs after at

static ParaChange ReplaceIn(Node& tx, size_t from, size_t to, const std::wstring& with) {
    std::vector<Para> v = ReadBody(tx);
    size_t p1, a1, p2, a2;
    Find(v, std::min(from, to), p1, a1);
    Find(v, std::max(from, to), p2, a2);
    Para &A = v[p1], &B = v[p2];
    // the look of the new letters: of the letter before, or of the one that is replaced or follows
    P look, removed;
    size_t i2 = Split(B, a2), i1 = Split(A, a1);
    if (p1 == p2) { i2 = Split(A, a2); i1 = Split(A, a1); }
    if (p1 != p2 || i1 < i2) removed = i1 < A.items.size() ? A.items[i1].look : A.end ? AsRun(A.end) : nullptr;
    bool some = i1 < A.items.size() && (p1 != p2 || i1 < i2);
    if (some) look = removed;
    else if (i1 > 0) look = A.items[i1 - 1].look;
    else if (i1 < A.items.size()) look = A.items[i1].look;
    else look = AsRun(A.end);
    if (look && !some && look->Kid("a:hlinkClick")) {
        // typing after a link is not part of it; inside it is
        bool inside = i1 > 0 && i1 < A.items.size() && A.items[i1].look && Written(P(A.items[i1].look->Kid("a:hlinkClick"), [](Node*) {})) == Written(P(look->Kid("a:hlinkClick"), [](Node*) {}));
        if (!inside) { look = xd::Clone(*look); look->Drop("a:hlinkClick"); }
    }
    std::vector<Item> left(A.items.begin(), A.items.begin() + i1), right(B.items.begin() + i2, B.items.end());
    P props = A.props, end = B.end ? B.end : A.end;
    if (p1 != p2 && left.empty() && with.empty()) props = B.props;  // the whole first paragraph went away
    std::vector<Para> made(1);
    made[0].props = props;
    made[0].items = left;
    made[0].changed = true;
    auto add = [&](const std::wstring& t, ItemKind k) {
        if (t.empty()) return;
        Item i;
        i.kind = k;
        i.text = t;
        i.look = look;
        i.fresh = true;
        made.back().items.push_back(i);
    };
    std::wstring run;
    for (wchar_t c : with) {
        if (c == L'\n') {
            add(run, IT_RUN);
            run.clear();
            Para n;
            n.props = props ? xd::Clone(*props) : nullptr;
            n.changed = true;
            made.back().end = AsEnd(look);
            made.push_back(n);
        } else if (c == L'\v') { add(run, IT_RUN); run.clear(); add(L"\v", IT_BREAK); }
        else if ((c >= 32 && c != 0x7F && c != 0xFFFE && c != 0xFFFF && c != 0xFFFC) || c == L'\t') run += c;
    }
    add(run, IT_RUN);
    made.back().items.insert(made.back().items.end(), right.begin(), right.end());
    made.back().end = end;
    for (auto& m : made) if (m.items.empty() && (!m.end || removed || made.size() > 1)) { if (P e = AsEnd(removed ? removed : look)) m.end = e; }
    ParaChange ch{p1, (int)(p2 - p1), (int)made.size() - 1};
    v.erase(v.begin() + p1, v.begin() + p2 + 1);
    v.insert(v.begin() + p1, made.begin(), made.end());
    WriteBody(tx, v);
    return ch;
}

static void FormatIn(Node& tx, size_t from, size_t to, const std::function<void(Node&)>& f) {
    std::vector<Para> v = ReadBody(tx);
    size_t start = 0;
    for (auto& p : v) {
        size_t n = p.Len(), end = start + n;
        if (start <= to && end >= from) {
            size_t a = from > start ? from - start : 0, b = std::min(to, end) - start;
            if (a < b || n == 0 || (a == 0 && b == n)) {
                p.changed = true;
                size_t i2 = Split(p, b), i1 = Split(p, a);
                i2 = Split(p, b);
                for (size_t i = i1; i < i2; ++i) {
                    p.items[i].look = p.items[i].look ? xd::Clone(*p.items[i].look) : xd::Make("a:rPr");
                    f(*p.items[i].look);
                }
                if (b == n && a == 0) {  // the whole paragraph, so also its end
                    p.end = p.end ? xd::Clone(*p.end) : xd::Make("a:endParaRPr");
                    f(*p.end);
                }
            }
        }
        start = end + 1;
    }
    WriteBody(tx, v);
}
static void FormatParasIn(Node& tx, size_t from, size_t to, const std::function<void(Node&, int)>& f) {
    std::vector<Para> v = ReadBody(tx);
    size_t start = 0;
    int k = 0;
    for (auto& p : v) {
        size_t end = start + p.Len();
        if (start <= to && end >= from) {
            p.changed = true;
            p.props = p.props ? xd::Clone(*p.props) : xd::Make("a:pPr");
            f(*p.props, k);
        }
        start = end + 1;
        ++k;
    }
    WriteBody(tx, v);
}

// ---------------------------------------------------------------- changing the text of an object
std::wstring Deck::Text(const TextAt& a) const { return PlainText(Body(a)); }
std::wstring Deck::Notes(int s) const { return Text({s, kNotes}); }

std::wstring Deck::Replace(const TextAt& a, size_t from, size_t to, const std::wstring& with) {
    Node* tx = EditBody(a);
    if (!tx) return L"This object has no text that can be changed.";
    ParaChange c = ReplaceIn(*tx, from, to, with);
    if (a.obj != kNotes && a.r < 0 && (c.removed || c.added)) {
        // effects that show the paragraphs one by one go with their paragraphs
        auto v = Objects(a.slide);
        if (a.obj >= 0 && a.obj < (int)v.size() && v[a.obj].id) {
            int id = v[a.obj].id;
            for (int k = c.removed; k > c.added; --k) DropEffects(a.slide, id, (int)c.at + k, 0);
            int by = c.added - c.removed;
            if (by) DropEffects(a.slide, id, (int)c.at + std::min(c.removed, c.added), by);
        }
    }
    return L"";
}
void Deck::Format(const TextAt& a, size_t from, size_t to, const std::function<void(Node&)>& f) {
    Node* tx = EditBody(a);
    if (tx) FormatIn(*tx, from, to, f);
}
void Deck::FormatParas(const TextAt& a, size_t from, size_t to, const std::function<void(Node&, int)>& f) {
    Node* tx = EditBody(a);
    if (tx) FormatParasIn(*tx, from, to, f);
}

std::wstring Deck::LinkAt(const TextAt& a, size_t pos, size_t& from, size_t& to) const {
    const Node* tx = Body(a);
    from = to = 0;
    if (!tx) return L"";
    size_t at = 0;
    std::wstring found;
    std::string rid, action, part = a.obj == kNotes ? NotesPart(a.slide) : slides_[a.slide].part;
    for (auto& p : ReadBody(*tx)) {
        for (auto& i : p.items) {
            const Node* h = i.look ? i.look->Kid("a:hlinkClick") : nullptr;
            size_t e = at + i.text.size();
            if (h && !found.empty() && at == to && h->Attr("r:id") == rid) to = e;  // the same link in several looks
            else if (!found.empty() && at >= to) return found;
            else if (h && pos >= at && pos <= e) {
                rid = std::string(h->Attr("r:id"));
                action = XmlUnescape(h->Attr("action"));
                from = at;
                to = e;
                found = L"link";
                for (auto& r : Rels(part)) if (r.id == rid) {
                    if (r.external) { found = Utf8ToWide(r.target); continue; }
                    for (int s = 0; s < Count(); ++s) if (_stricmp(slides_[s].part.c_str(), r.target.c_str()) == 0) found = L"slide " + std::to_wstring(s + 1);
                }
                if (action.find("jump=nextslide") != std::string::npos) found = L"next slide";
                else if (action.find("jump=previousslide") != std::string::npos) found = L"previous slide";
                else if (action.find("jump=firstslide") != std::string::npos) found = L"first slide";
                else if (action.find("jump=lastslide") != std::string::npos) found = L"last slide";
            }
            at = e;
        }
        ++at;
    }
    return found;
}
std::wstring Deck::SetLink(const TextAt& a, size_t from, size_t to, const std::wstring& url) {
    Node* tx = EditBody(a);
    if (!tx) return L"This object has no text that can be changed.";
    std::string part = a.obj == kNotes ? NotesPart(a.slide) : slides_[a.slide].part, rid, action;
    if (!url.empty()) {
        int n = 0;
        if (swscanf(url.c_str(), L"slide %d", &n) == 1 || swscanf(url.c_str(), L"Slide %d", &n) == 1) {
            if (n < 1 || n > Count()) return L"There is no slide " + std::to_wstring(n) + L".";
            rid = AddRel(part, "slide", slides_[n - 1].part);
            action = "ppaction://hlinksldjump";
        } else {
            std::wstring u = url;
            if (u.find(L':') == std::wstring::npos) u = (u.find(L'@') != std::wstring::npos ? L"mailto:" : L"https://") + u;
            std::string t = WideToUtf8(u), e;
            for (unsigned char c : t) { char b[4]; if (c <= 32 || c > 126) { snprintf(b, 4, "%%%02X", c); e += b; } else e += (char)c; }
            rid = AddRel(part, "hyperlink", e, true);
        }
    }
    FormatIn(*tx, from, to, [&](Node& r) {
        r.Drop("a:hlinkClick");
        if (rid.empty()) return;
        P h = xd::Make("a:hlinkClick", {{"r:id", rid}});
        if (!action.empty()) h->Set("action", action);
        r.Place(h, kRunOrder);
    });
    return L"";
}

std::wstring Deck::SwapParas(const TextAt& a, int n) {
    Node* tx = EditBody(a);
    if (!tx) return L"This object has no text that can be changed.";
    std::vector<size_t> at;
    for (size_t i = 0; i < tx->kids.size(); ++i) if (tx->kids[i]->Is("a:p")) at.push_back(i);
    if (n < 0 || n + 1 >= (int)at.size()) return L"There is no paragraph to change places with.";
    std::swap(tx->kids[at[n]], tx->kids[at[n + 1]]);
    if (a.obj != kNotes && a.r < 0) SwapEffects(a.slide, Objects(a.slide)[a.obj].id, n);
    return L"";
}

// ---------------------------------------------------------------- the look
void Deck::ApplyChars(CharLook& c, const Node* r, int s) const {
    if (!r) return;
    if (r->Has("b")) c.b = r->On("b");
    if (r->Has("i")) c.i = r->On("i");
    if (r->Has("u")) c.u = r->Attr("u") != "none";
    if (r->Has("sz")) c.size = std::max(1.0, std::min(4000.0, r->Num("sz") / 100));
    if (r->Has("baseline")) c.baseline = r->Int("baseline");
    if (const Node* l = r->Kid("a:latin")) c.font = ThemeFont(s, XmlUnescape(l->Attr("typeface")));
    if (const Node* f = r->Kid("a:solidFill")) c.color = Color(s, f, c.color);
    else if (const Node* g = r->Kid("a:gradFill")) if (const Node* gs = g->Way({"a:gsLst", "a:gs"})) c.color = Color(s, gs, c.color);
    if (r->Kid("a:hlinkClick")) { c.color = SchemeColor(s, "hlink"); c.u = true; }
}
void Deck::ApplyPara(ParaLook& p, const Node* q, int s) const {
    if (!q) return;
    if (q->Has("algn")) { auto a = q->Attr("algn"); p.align = a == "ctr" ? 1 : a == "r" ? 2 : a == "just" || a == "dist" ? 3 : 0; }
    if (q->Has("marL")) p.marL = q->Num("marL");
    if (q->Has("indent")) p.indent = q->Num("indent");
    auto space = [&](const char* n, double& pts, double& pct) {
        const Node* k = q->Kid(n);
        if (!k) return;
        pts = pct = 0;
        if (const Node* v = k->Kid("a:spcPts")) pts = v->Num("val") / 100;
        if (const Node* v = k->Kid("a:spcPct")) pct = v->Num("val") / 100000;
    };
    space("a:spcBef", p.before, p.beforePct);
    space("a:spcAft", p.after, p.afterPct);
    if (q->Kid("a:lnSpc")) { space("a:lnSpc", p.linePts, p.linePct); if (p.linePct <= 0 && p.linePts <= 0) p.linePct = 1; }
    if (q->Kid("a:buNone")) p.bullet = 0;
    if (const Node* b = q->Kid("a:buChar")) { p.bullet = 1; p.sign = Utf8ToWide(XmlUnescape(b->Attr("char"))); }
    if (const Node* b = q->Kid("a:buAutoNum")) { p.bullet = 2; p.numType = std::string(b->Attr("type")); p.numStart = b->Int("startAt", 1); }
    if (q->Kid("a:buBlip")) p.bullet = 3;
    ApplyChars(p.chars, q->Kid("a:defRPr"), s);
}

static const Node* Level(const Node* list, int lvl) {
    static const char* n[] = {"a:lvl1pPr", "a:lvl2pPr", "a:lvl3pPr", "a:lvl4pPr", "a:lvl5pPr", "a:lvl6pPr", "a:lvl7pPr", "a:lvl8pPr", "a:lvl9pPr"};
    return list ? list->Kid(n[std::max(0, std::min(8, lvl))]) : nullptr;
}

// The lists of styles a text goes through, the weakest first
void Deck::Levels(int s, const Obj* o, std::vector<const Node*>& v) const {
    const Node* pres = Dom(pres_);
    if (!o) { if (pres) v.push_back(pres->Kid("p:defaultTextStyle")); return; }
    const Node* master = Dom(MasterPart(s));
    const Node* tx = master ? master->Kid("p:txStyles") : nullptr;
    bool title = o->IsTitle(), body = o->isPh && !title && !o->IsFooter() && o->kind != OB_TABLE;  // a table in the place of the text has no bullets
    if (!title && !body) { if (pres) v.push_back(pres->Kid("p:defaultTextStyle")); }
    if (tx && (title || body)) v.push_back(tx->Kid(title ? "p:titleStyle" : "p:bodyStyle"));
    else if (tx) v.push_back(tx->Kid("p:otherStyle"));
    if (o->kind == OB_TABLE) return;
    if (o->isPh) {
        const Node* m = nullptr;
        const Node* l = LayoutShape(s, *o, &m);
        if (m) v.push_back(m->Way({"p:txBody", "a:lstStyle"}));
        if (l) v.push_back(l->Way({"p:txBody", "a:lstStyle"}));
    }
    if (const Node* b = o->node->Kid("p:txBody")) v.push_back(b->Kid("a:lstStyle"));
}

std::vector<ParaLook> Deck::Looks(int s, const Obj* o, const Node* tx) const {
    std::vector<ParaLook> out;
    if (!tx) return out;
    std::vector<const Node*> lists;
    Levels(s, o, lists);
    CharLook base;
    base.color = SchemeColor(s, "tx1");
    base.font = ThemeFont(s, "+mn-lt");
    if (!o) { base.size = 12; base.color = "000000"; }
    const Node* st = o ? o->node->Kid("p:style") : nullptr;
    if (st) if (const Node* f = st->Kid("a:fontRef")) base.color = Color(s, f, base.color);
    for (auto& k : tx->kids) {
        if (!k->Is("a:p")) continue;
        ParaLook p;
        p.chars = base;
        const Node* q = k->Kid("a:pPr");
        p.level = q ? std::max(0, std::min(8, q->Int("lvl"))) : 0;
        for (auto l : lists) if (l) ApplyPara(p, l->Kid("a:defPPr"), s);
        for (auto l : lists) ApplyPara(p, Level(l, p.level), s);
        if (st && !o->isPh) p.chars.color = base.color;
        ApplyPara(p, q, s);
        out.push_back(p);
    }
    return out;
}
std::vector<ParaLook> Deck::ParaLooks(const TextAt& a) const {
    if (a.obj == kNotes) return Looks(a.slide, nullptr, Body(a));
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return {};
    return Looks(a.slide, &v[a.obj], Body(a));
}
CharLook Deck::RunLook(const ParaLook& p, int s, const Node* rPr) const { CharLook c = p.chars; ApplyChars(c, rPr, s); return c; }

std::vector<Deck::LookRun> Deck::LookRuns(const TextAt& a) const {
    std::vector<LookRun> out;
    const Node* tx = Body(a);
    if (!tx) return out;
    auto looks = ParaLooks(a);
    size_t at = 0, n = 0;
    for (auto& p : ReadBody(*tx)) {
        for (auto& i : p.items) {
            size_t e = at + i.text.size();
            if (i.look && n < looks.size()) {
                const CharLook &base = looks[n].chars, c = RunLook(looks[n], a.slide, i.look.get());
                LookRun r{at, e, c.b && !base.b, c.i && !base.i, c.u && !base.u, i.look->Kid("a:hlinkClick") != nullptr};
                if (r.b || r.i || r.u || r.link) out.push_back(r);
            }
            at = e;
        }
        ++at;
        ++n;
    }
    return out;
}

CharLook Deck::LookAt(const TextAt& a, size_t pos) const {
    const Node* tx = Body(a);
    CharLook c;
    if (!tx) return c;
    auto looks = ParaLooks(a);
    auto v = ReadBody(*tx);
    size_t p, at;
    Find(v, pos, p, at);
    if (p >= looks.size()) return c;
    c = looks[p].chars;
    size_t n = 0;
    const Node* use = v[p].items.empty() && v[p].end ? v[p].end.get() : nullptr;
    for (auto& i : v[p].items) {
        if (at > n || (at == 0 && n == 0)) use = i.look.get();
        n += i.text.size();
    }
    ApplyChars(c, use, a.slide);
    return c;
}

BodyLook Deck::FrameOf(int s, const Obj* o, const Node* tx, const Node* tc) const {
    BodyLook b;
    auto anchor = [](std::string_view n) { return n == "ctr" ? 1 : n == "b" ? 2 : 0; };
    if (o && o->kind == OB_TABLE) {
        if (tc) {
            b.l = tc->Num("marL", b.l);
            b.r = tc->Num("marR", b.r);
            b.t = tc->Num("marT", b.t);
            b.b = tc->Num("marB", b.b);
            b.anchor = anchor(tc->Attr("anchor"));
        }
        return b;
    }
    std::vector<const Node*> v;
    if (o && o->isPh) {
        const Node* m = nullptr;
        const Node* l = LayoutShape(s, *o, &m);
        if (m) v.push_back(m->Way({"p:txBody", "a:bodyPr"}));
        if (l) v.push_back(l->Way({"p:txBody", "a:bodyPr"}));
    }
    if (tx) v.push_back(tx->Kid("a:bodyPr"));
    for (auto q : v) {
        if (!q) continue;
        b.l = q->Num("lIns", b.l);
        b.t = q->Num("tIns", b.t);
        b.r = q->Num("rIns", b.r);
        b.b = q->Num("bIns", b.b);
        if (q->Has("anchor")) b.anchor = anchor(q->Attr("anchor"));
        if (q->Has("wrap")) b.wrap = q->Attr("wrap") != "none";
        if (q->Has("vert")) b.upright = q->Attr("vert") == "horz";
        if (q->Kid("a:noAutofit")) { b.shrink = b.grow = false; b.scale = 1; b.lineCut = 0; }
        if (q->Kid("a:spAutoFit")) { b.grow = true; b.shrink = false; b.scale = 1; b.lineCut = 0; }
        if (const Node* n = q->Kid("a:normAutofit")) { b.shrink = true; b.grow = false; b.scale = n->Num("fontScale", 100000) / 100000; b.lineCut = n->Num("lnSpcReduction") / 100000; }
    }
    return b;
}
BodyLook Deck::Frame(const TextAt& a) const {
    if (a.obj == kNotes) return BodyLook();
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return BodyLook();
    const Node* tc = nullptr;
    if (a.r >= 0) { Table t = TableOf(v[a.obj]); if (a.r < t.rows && a.c < t.cols && t.cells[a.r][a.c].node) tc = t.cells[a.r][a.c].node->Kid("a:tcPr"); }
    return FrameOf(a.slide, &v[a.obj], Body(a), tc);
}
void Deck::SetFit(const TextAt& a, double scale, double lineCut) {
    const Node* tx = Body(a);
    const Node* q = tx ? tx->Kid("a:bodyPr") : nullptr;
    const Node* n = q ? q->Kid("a:normAutofit") : nullptr;
    double was = n ? n->Num("fontScale", 100000) / 100000 : 1, cut = n ? n->Num("lnSpcReduction") / 100000 : 0;
    if (std::fabs(was - scale) < 0.001 && std::fabs(cut - lineCut) < 0.001) return;
    Node* b = EditBody(a)->Kid("a:bodyPr");
    b->DropAll({"a:noAutofit", "a:normAutofit", "a:spAutoFit"});
    P k = xd::Make("a:normAutofit");
    if (scale < 0.999) k->Set("fontScale", std::to_string((int)std::lround(scale * 100000)));
    if (lineCut > 0.001) k->Set("lnSpcReduction", std::to_string((int)std::lround(lineCut * 100000)));
    b->Place(k, {"a:prstTxWarp", "a:normAutofit", "a:scene3d", "a:sp3d", "a:flatTx"});
}
void Deck::SetHeight(const TextAt& a, double h) {
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size() || v[a.obj].depth) return;
    Box b = Place(a.slide, v[a.obj]);
    if (!b.ok || std::fabs(b.h - h) < 2000) return;
    int by = Frame(a).anchor;
    b.y -= by == 1 ? (h - b.h) / 2 : by == 2 ? h - b.h : 0;
    b.h = h;
    SetPlace(a.slide, a.obj, b);
}

std::string Deck::ColorName(const std::string& rgb) {
    static const struct { const char* rgb; const char* name; } k[] = {
        {"000000", "black"}, {"FFFFFF", "white"}, {"FF0000", "red"}, {"C00000", "dark red"}, {"FFC000", "orange"}, {"ED7D31", "orange"}, {"FFFF00", "yellow"}, {"92D050", "light green"},
        {"00B050", "green"}, {"006400", "dark green"}, {"00B0F0", "light blue"}, {"0070C0", "blue"}, {"0000FF", "blue"}, {"002060", "dark blue"}, {"7030A0", "purple"}, {"FF66CC", "pink"},
        {"808080", "gray"}, {"404040", "dark gray"}, {"D9D9D9", "light gray"}, {"7B3F00", "brown"}, {"FFF8E7", "cream"}, {"008080", "teal"}};
    auto part = [](const std::string& s, int i) { return (int)strtol(s.substr(i, 2).c_str(), nullptr, 16); };
    std::string best = "black";
    double least = 1e9;
    if (rgb.size() != 6) return rgb;
    for (auto& c : k) {
        double r = part(rgb, 0) - part(c.rgb, 0), g = part(rgb, 2) - part(c.rgb, 2), b = part(rgb, 4) - part(c.rgb, 4), d = 2 * r * r + 4 * g * g + 3 * b * b;
        if (d < least) { least = d; best = c.name; }
    }
    return best;
}

}  // namespace pp
