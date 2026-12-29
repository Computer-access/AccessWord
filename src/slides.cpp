// A presentation as a package of parts, its slides and their objects. See HANDOFF.md, "PowerPoint presentations".
#include "slides.h"
#include "oldopen.h"
#include "files.h"

#include <windows.h>

#include <algorithm>
#include <cmath>

#include "chart.h"
#include "xml.h"

namespace pp {

static const char* kRelNs = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
static const char* kSectionUri = "{521415D9-36F7-43E2-AB2F-B90AF26B5E84}";

static bool Same(const std::string& a, const std::string& b) { return _stricmp(a.c_str(), b.c_str()) == 0; }
static bool Starts(const std::string& s, const char* p) { return s.compare(0, strlen(p), p) == 0; }
static bool Ends(const std::string& s, const char* p) { size_t n = strlen(p); return s.size() >= n && s.compare(s.size() - n, n, p) == 0; }
static std::string Dir(const std::string& p) { size_t s = p.rfind('/'); return s == std::string::npos ? "" : p.substr(0, s + 1); }
static std::string RelsName(const std::string& p) { std::string d = Dir(p); return d + "_rels/" + p.substr(d.size()) + ".rels"; }
static std::string ExtOf(const std::string& p) {
    size_t d = p.rfind('.'), s = p.rfind('/');
    std::string e = d == std::string::npos || (s != std::string::npos && d < s) ? "" : p.substr(d + 1);
    for (auto& c : e) c = (char)tolower((unsigned char)c);
    return e;
}
static std::string FullName(const std::string& from, std::string target) {
    size_t q = target.find_first_of("#?");
    if (q != std::string::npos) target.resize(q);
    std::string o;
    for (size_t i = 0; i < target.size(); ++i) {
        if (target[i] == '%' && i + 2 < target.size() && isxdigit((unsigned char)target[i + 1]) && isxdigit((unsigned char)target[i + 2])) { o += (char)strtol(target.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; }
        else o += target[i] == '\\' ? '/' : target[i];
    }
    if (!o.empty() && o[0] == '/') return o.substr(1);
    std::vector<std::string> v;
    std::string all = Dir(from) + o, w;
    for (size_t i = 0; i <= all.size(); ++i) {
        if (i < all.size() && all[i] != '/') { w += all[i]; continue; }
        if (w == "..") { if (!v.empty()) v.pop_back(); }
        else if (!w.empty() && w != ".") v.push_back(w);
        w.clear();
    }
    std::string r;
    for (auto& x : v) r += (r.empty() ? "" : "/") + x;
    return r;
}
static std::string ShortName(const std::string& from, const std::string& to) {  // the target as it is written in the file of from
    std::string d = Dir(from), up;
    while (!d.empty() && _strnicmp(to.c_str(), d.c_str(), d.size()) != 0) { d = Dir(d.substr(0, d.size() - 1)); up += "../"; }
    return up + to.substr(d.size());
}

// ---------------------------------------------------------------- parts
const std::string* Deck::Data(const std::string& n) const {
    auto it = parts_.find(n);
    if (it == parts_.end()) return nullptr;
    Part& p = it->second;
    if (!p.raw) {
        if (p.dom) p.raw = std::make_shared<std::string>(xd::Document(*p.dom));
        else {
            auto s = std::make_shared<std::string>();
            if (!zip_ || !zip_->Read(it->first, *s)) return nullptr;
            p.raw = s;
        }
    }
    return p.raw.get();
}
const Node* Deck::Dom(const std::string& n) const {
    auto it = parts_.find(n);
    if (it == parts_.end()) return nullptr;
    if (!it->second.dom) {
        const std::string* d = Data(n);
        if (!d) return nullptr;
        if (d->size() > 1 && (((unsigned char)(*d)[0] == 0xFF && (unsigned char)(*d)[1] == 0xFE) || ((unsigned char)(*d)[0] == 0xFE && (unsigned char)(*d)[1] == 0xFF))) {
            std::wstring w((d->size() - 2) / 2, L'\0');
            bool big = (unsigned char)(*d)[0] == 0xFE;
            for (size_t i = 0; i < w.size(); ++i) { unsigned a = (unsigned char)(*d)[2 + 2 * i], b = (unsigned char)(*d)[3 + 2 * i]; w[i] = (wchar_t)(big ? a << 8 | b : b << 8 | a); }
            it->second.dom = xd::Parse(WideToUtf8(w));
        } else it->second.dom = xd::Parse(Starts(*d, "\xEF\xBB\xBF") ? d->substr(3) : *d);
    }
    return it->second.dom.get();
}
void Deck::Remember(const std::string& n) {
    if (!open_ || undo_.empty()) return;
    auto& old = undo_.back().old;
    if (old.count(n)) return;
    auto it = parts_.find(n);
    old[n] = it == parts_.end() ? std::make_pair(false, Part()) : std::make_pair(true, it->second);
}
Node* Deck::Edit(const std::string& n) {
    const Node* d = Dom(n);
    if (!d) return nullptr;
    auto it = parts_.find(n);
    bool mine = open_ && !undo_.empty() && undo_.back().old.count(n) && !it->second.raw;  // cloned in this step, and not written out since
    if (!mine) {
        Remember(n);
        it->second.dom = xd::Clone(*d);
    }
    it->second.raw.reset();
    return it->second.dom.get();
}
void Deck::Put(const std::string& n, const std::string& data) {
    Remember(n);
    Part p;
    p.raw = std::make_shared<std::string>(data);
    parts_[n] = p;
}
void Deck::Remove(const std::string& n) {
    if (!parts_.count(n)) return;
    Remember(n);
    parts_.erase(n);
}
std::string Deck::FreeName(const std::string& a, const std::string& b) const {
    for (int i = 1;; ++i) { std::string n = a + std::to_string(i) + b; if (!parts_.count(n)) return n; }
}

std::vector<Rel> Deck::Rels(const std::string& part) const {
    std::vector<Rel> v;
    const Node* d = Dom(RelsName(part));
    if (!d) return v;
    for (auto& k : d->kids) {
        if (!Ends(k->name, "Relationship")) continue;
        Rel r;
        r.id = XmlUnescape(k->Attr("Id"));
        r.type = XmlUnescape(k->Attr("Type"));
        r.type = r.type.substr(r.type.rfind('/') + 1);
        r.external = k->Attr("TargetMode") == "External";
        r.target = XmlUnescape(k->Attr("Target"));
        if (!r.external) {
            r.target = FullName(part, r.target);
            auto it = parts_.find(r.target);
            if (it != parts_.end()) r.target = it->first;
        }
        v.push_back(r);
    }
    return v;
}
std::string Deck::Target(const std::string& part, const std::string& rid) const {
    if (rid.empty()) return "";
    for (auto& r : Rels(part)) if (r.id == rid && !r.external) return r.target;
    return "";
}
std::string Deck::Ns(std::string x) const {
    if (!strict_) return x;
    static const char* k[][2] = {{"http://schemas.openxmlformats.org/officeDocument/2006/relationships", "http://purl.oclc.org/ooxml/officeDocument/relationships"},
                                 {"http://schemas.openxmlformats.org/drawingml/2006/", "http://purl.oclc.org/ooxml/drawingml/"},
                                 {"http://schemas.openxmlformats.org/presentationml/2006/main", "http://purl.oclc.org/ooxml/presentationml/main"}};
    for (auto& r : k) for (size_t p = 0; (p = x.find(r[0], p)) != std::string::npos; p += strlen(r[1])) x.replace(p, strlen(r[0]), r[1]);
    return x;
}
std::string Deck::AddRel(const std::string& part, const std::string& type, const std::string& target, bool external) {
    std::string rn = RelsName(part);
    if (!Dom(rn)) Put(rn, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"></Relationships>");
    int max = 0;
    for (auto& r : Rels(part)) {
        if (r.external == external && Same(r.type, type) && r.target == target) return r.id;
        if (Starts(r.id, "rId")) max = std::max(max, atoi(r.id.c_str() + 3));
    }
    std::string id = "rId" + std::to_string(max + 1), ns = type == "hdphoto" ? "http://schemas.microsoft.com/office/2007/relationships" : Ns(kRelNs);
    Node* d = Edit(rn);
    std::string pre = d->name.substr(0, d->name.size() - strlen("Relationships"));
    P r = xd::Make(pre + "Relationship", {{"Id", id}, {"Type", ns + "/" + type}, {"Target", external ? target : ShortName(part, target)}});
    if (external) r->Set("TargetMode", "External");
    d->Add(r);
    return id;
}
void Deck::DropRel(const std::string& part, const std::string& rid) {
    Node* d = Dom(RelsName(part)) ? Edit(RelsName(part)) : nullptr;
    if (!d) return;
    for (size_t i = 0; i < d->kids.size(); ++i) if (XmlUnescape(d->kids[i]->Attr("Id")) == rid) { d->kids.erase(d->kids.begin() + i); return; }
}
static const char* kTypes = "[Content_Types].xml";
std::string Deck::TypeOf(const std::string& part) const {
    const Node* d = Dom(kTypes);
    std::string def, e = ExtOf(part);
    if (d) for (auto& k : d->kids) {
        if (Ends(k->name, "Override") && Same(XmlUnescape(k->Attr("PartName")), "/" + part)) return XmlUnescape(k->Attr("ContentType"));
        if (Ends(k->name, "Default") && Same(XmlUnescape(k->Attr("Extension")), e)) def = XmlUnescape(k->Attr("ContentType"));
    }
    return def;
}
void Deck::AddType(const std::string& part, const std::string& type) {
    if (type.empty() || TypeOf(part) == type) return;
    Node* d = Edit(kTypes);
    std::string pre = d->name.substr(0, d->name.size() - strlen("Types"));
    for (auto& k : d->kids) if (Ends(k->name, "Override") && Same(XmlUnescape(k->Attr("PartName")), "/" + part)) { k->Set("ContentType", type); return; }
    d->Add(xd::Make(pre + "Override", {{"PartName", "/" + part}, {"ContentType", type}}));
}
void Deck::AddDefaultType(const std::string& ext, const std::string& type) {
    if (!TypeOf("x." + ext).empty()) return;
    Node* d = Edit(kTypes);
    std::string pre = d->name.substr(0, d->name.size() - strlen("Types"));
    P k = xd::Make(pre + "Default", {{"Extension", ext}, {"ContentType", type}});
    d->kids.insert(d->kids.begin(), k);
}

// A copy of a part with everything that belongs only to it. Pictures, layouts, sounds and the like are shared.
std::string Deck::ClonePart(const Deck& from, const std::string& part, std::map<std::string, std::string>& done) {
    auto it = done.find(part);
    if (it != done.end()) return it->second;
    const std::string* p = from.Data(part);
    if (!p) return part;
    std::string data = *p;
    size_t e = part.rfind('.'), d = e == std::string::npos ? part.size() : e;
    while (d > 0 && isdigit((unsigned char)part[d - 1])) --d;
    std::string name = FreeName(part.substr(0, d), e == std::string::npos ? "" : part.substr(e));
    done[part] = name;
    Put(name, data);
    AddType(name, from.TypeOf(part));
    if (const Node* r = from.Dom(RelsName(part))) {
        P copy = xd::Clone(*r);
        auto rels = from.Rels(part);
        for (size_t i = copy->kids.size(); i-- > 0;) {
            Node& k = *copy->kids[i];
            if (!Ends(k.name, "Relationship")) continue;
            const Rel* x = nullptr;
            for (auto& q : rels) if (q.id == XmlUnescape(k.Attr("Id"))) x = &q;
            if (!x || x->external) continue;
            if (x->type == "comments") { copy->kids.erase(copy->kids.begin() + i); continue; }
            static const char* own[] = {"notesSlide", "chart", "chartEx", "chartUserShapes", "chartStyle", "chartColorStyle", "package", "oleObject", "vmlDrawing", "diagramData", "diagramLayout",
                                        "diagramQuickStyle", "diagramColors", "diagramDrawing", "tags", "themeOverride", "control", "activeXControlBinary", "customXml", "ink"};
            std::string t = x->target;
            bool mine = done.count(t) > 0 || !parts_.count(t);
            for (auto o : own) if (x->type == o) mine = true;
            if (mine && from.parts_.count(t)) t = ClonePart(from, t, done);
            k.Set("Target", ShortName(name, t));
        }
        Put(RelsName(name), xd::Document(*copy));
    }
    return name;
}

std::set<std::string, Deck::NoCase> Deck::Reachable() const {
    std::set<std::string, NoCase> in;
    std::vector<std::string> todo{""};
    while (!todo.empty()) {
        std::string p = todo.back();
        todo.pop_back();
        std::string rn = p.empty() ? "_rels/.rels" : RelsName(p);
        if (!parts_.count(rn)) continue;
        in.insert(rn);
        for (auto& r : Rels(p)) if (!r.external && parts_.count(r.target) && in.insert(r.target).second) todo.push_back(r.target);
    }
    return in;
}

// ---------------------------------------------------------------- opening and saving
void Deck::New() {
    *this = Deck();
    static long count;
    serial_ = -++count;
    for (auto& p : NewDeckParts()) { Part q; q.raw = std::make_shared<std::string>(p.second); parts_[p.first] = q; }
    std::wstring err;
    LoadAll(err);
}
bool Deck::Load(const std::wstring& p, std::wstring& err) {
    *this = Deck();
    static long count;
    serial_ = ++count;
    zip_ = std::make_shared<zipx::Reader>();
    if (!OpenOffice(p, OFFICE_SLIDES, *zip_, err, origin)) return false;
    for (auto& e : zip_->Entries()) if (!e.name.empty() && e.name.back() != '/') { if (!parts_.count(e.name)) order_.push_back(e.name); parts_[e.name] = Part(); }
    path = p;
    return LoadAll(err);
}
bool Deck::LoadAll(std::wstring& err) {
    if (!Dom(kTypes)) { err = L"It is not a PowerPoint presentation, or it is damaged."; return false; }
    for (auto& r : Rels("")) {
        if (r.type == "officeDocument") pres_ = r.target;
        if (r.type == "origin") isSigned = true;
    }
    const Node* d = pres_.empty() ? nullptr : Dom(pres_);
    if (!d) { err = L"It is not a PowerPoint presentation, or it is damaged."; return false; }
    if (d->name != "p:presentation") {
        err = Ends(d->name, "presentation") ? L"It is written in an unusual way that Accessible Office cannot change safely. Open it in PowerPoint and save it again." : L"It is not a PowerPoint presentation.";
        return false;
    }
    strict_ = d->Attr("xmlns:p").find("purl.oclc.org") != std::string_view::npos;
    writeLocked = d->Kid("p:modifyVerifier") != nullptr;
    macros = TypeOf(pres_).find("macroEnabled") != std::string::npos;
    FindSlides();
    for (auto& s : slides_) {
        const Node* k = Dom(s.part);
        if (!k || !k->Is("p:sld") || !k->Way({"p:cSld", "p:spTree"})) {
            err = L"Slide " + std::to_wstring(&s - &slides_[0] + 1) + L" is damaged or written in an unusual way. Open the presentation in PowerPoint and save it again.";
            return false;
        }
    }
    known_ = Reachable();
    return true;
}
void Deck::FindSlides() {
    slides_.clear();
    const Node* d = Dom(pres_);
    const Node* l = d ? d->Kid("p:sldIdLst") : nullptr;
    if (!l) return;
    auto rels = Rels(pres_);
    for (auto& k : l->kids) {
        if (!k->Is("p:sldId")) continue;
        SlideRef s;
        s.id = std::string(k->Attr("id"));
        s.rid = XmlUnescape(k->Attr("r:id"));
        for (auto& r : rels) if (r.id == s.rid) s.part = r.target;
        slides_.push_back(s);
    }
}

bool Deck::Save(const std::wstring& to, std::wstring& err, bool copy) {
    std::wstring ext = to.size() > 5 ? to.substr(to.size() - 5) : L"";
    for (auto& c : ext) c = (wchar_t)towlower(c);
    bool wantMacros = ext == L".pptm" || ext == L".potm" || ext == L".ppsm";
    std::string kind = ext == L".potx" || ext == L".potm" ? "template" : ext == L".ppsx" || ext == L".ppsm" ? "slideshow" : "presentation";
    if (macros && !wantMacros) { err = L"This presentation has macros. Save it with a name that ends in .pptm."; return false; }
    std::string type = wantMacros ? "application/vnd.ms-powerpoint." + kind + ".macroEnabled.main+xml" : "application/vnd.openxmlformats-officedocument.presentationml." + kind + ".main+xml";
    // Parts that lost their last user go; parts that never had one were in the file and stay.
    Parts keep = parts_;
    if (isSigned && state_ != 0) {
        P r = xd::Clone(*Dom("_rels/.rels"));
        r->kids.erase(std::remove_if(r->kids.begin(), r->kids.end(), [](const P& k) { return Ends(XmlUnescape(k->Attr("Type")), "digital-signature/origin"); }), r->kids.end());
        parts_["_rels/.rels"].dom = r;
        parts_["_rels/.rels"].raw.reset();
    }
    std::set<std::string, NoCase> now = Reachable(), gone;
    for (auto& p : parts_) {
        if (now.count(p.first) || Same(p.first, kTypes)) continue;
        bool was = known_.count(p.first) > 0, mine = true;
        for (auto& o : order_) if (Same(o, p.first)) mine = false;
        if (was || mine) gone.insert(p.first);
    }
    P types = xd::Clone(*Dom(kTypes));
    bool typesChanged = false;
    for (size_t i = types->kids.size(); i-- > 0;) {
        Node& k = *types->kids[i];
        if (!Ends(k.name, "Override")) continue;
        std::string n = XmlUnescape(k.Attr("PartName"));
        if (n.size() > 1 && gone.count(n.substr(1))) { types->kids.erase(types->kids.begin() + i); typesChanged = true; }
        else if (Same(n, "/" + pres_) && XmlUnescape(k.Attr("ContentType")) != type) { k.Set("ContentType", type); typesChanged = true; }
    }
    if (typesChanged) { Part p; p.dom = types; parts_[kTypes] = p; }

    zipx::Writer z;
    z.password = origin.password;
    bool ok = true;
    auto add = [&](const std::string& n) {
        auto it = parts_.find(n);
        if (it == parts_.end() || gone.count(n)) return;
        const zipx::Entry* e = zip_ ? zip_->Find(it->first) : nullptr;
        const uint8_t* d;
        std::string was;
        // a part that was only read is copied as it is in the file
        if (e && zip_->RawData(*e, d) && it->second.raw && zip_->Read(it->first, was) && was == *it->second.raw) { z.AddRaw(*e, d); return; }
        if (e && !it->second.raw && !it->second.dom) { if (zip_->RawData(*e, d)) z.AddRaw(*e, d); else ok = false; return; }
        const std::string* s = Data(n);
        if (s) z.Add(it->first, *s); else ok = false;
    };
    add(kTypes);
    for (auto& n : order_) if (!Same(n, kTypes)) add(n);
    for (auto& p : parts_) { bool old = Same(p.first, kTypes); for (auto& o : order_) if (Same(o, p.first)) { old = true; break; } if (!old) add(p.first); }
    std::string newTypes = typesChanged ? *Data(kTypes) : "";
    parts_ = keep;
    if (!ok) { err = L"A part of the old file could not be read."; return false; }
    std::wstring tmp = to + L".awtmp";
    if (!z.Save(tmp)) { DeleteFileW(tmp.c_str()); err = L"The file could not be written. The disk may be full, or the folder is read only."; return false; }
    if (!TakePlace(tmp, to)) {
        DeleteFileW(tmp.c_str());
        err = L"The file could not be replaced. It may be open in PowerPoint, or read only.";
        return false;
    }
    if (copy) return true;
    path = to;
    origin.old = false;
    origin.lost.clear();
    saved_ = state_;
    EndTyping();
    return true;
}

// ---------------------------------------------------------------- undo
void Deck::Begin(const std::wstring& what, const Where& w, const std::string& key) {
    if (!key.empty() && !undo_.empty() && undo_.back().key == key && redo_.empty()) { open_ = true; return; }
    Step s;
    s.what = what;
    s.key = key;
    s.before = w;
    s.from = state_;
    s.to = -1;
    undo_.push_back(s);
    open_ = true;
}
void Deck::End(const Where& w) {
    open_ = false;
    if (undo_.empty()) return;
    Step& s = undo_.back();
    if (s.old.empty()) { undo_.pop_back(); return; }
    s.after = w;
    state_ = s.to = ++next_;
    redo_.clear();
    if (undo_.size() > 300) undo_.erase(undo_.begin());
}
void Deck::Swap(Step& st) {
    for (auto& o : st.old) {
        auto it = parts_.find(o.first);
        std::pair<bool, Part> now = it == parts_.end() ? std::make_pair(false, Part()) : std::make_pair(true, it->second);
        if (o.second.first) parts_[o.first] = o.second.second; else if (it != parts_.end()) parts_.erase(it);
        o.second = now;
    }
    FindSlides();
}
void Deck::Cancel() {
    open_ = false;
    if (undo_.empty() || undo_.back().to != -1) return;
    Swap(undo_.back());
    undo_.pop_back();
}
bool Deck::Undo(std::wstring& what, Where& w) {
    if (undo_.empty()) return false;
    Step s = std::move(undo_.back());
    undo_.pop_back();
    Swap(s);
    s.key.clear();
    state_ = s.from;
    what = s.what;
    w = s.before;
    redo_.push_back(std::move(s));
    return true;
}
bool Deck::Redo(std::wstring& what, Where& w) {
    if (redo_.empty()) return false;
    Step s = std::move(redo_.back());
    redo_.pop_back();
    Swap(s);
    state_ = s.to;
    what = s.what;
    w = s.after;
    undo_.push_back(std::move(s));
    return true;
}

// ---------------------------------------------------------------- slides
const Node* Deck::SlideDom(int s) const { return s >= 0 && s < Count() ? Dom(slides_[s].part) : nullptr; }
std::string Deck::LayoutPart(int s) const { for (auto& r : Rels(slides_[s].part)) if (r.type == "slideLayout") return r.target; return ""; }
std::string Deck::MasterPart(int s) const { for (auto& r : Rels(LayoutPart(s))) if (r.type == "slideMaster") return r.target; return ""; }
std::string Deck::Theme(int s) const { for (auto& r : Rels(MasterPart(s))) if (r.type == "theme") return r.target; return ""; }

static std::wstring OneLine(const std::wstring& t) {
    std::wstring o;
    for (wchar_t c : t) { if (c == L'\n' || c == L'\v' || c == L'\t' || c == L' ' || c == L'\xFFFC') { if (!o.empty() && o.back() != L' ') o += L' '; } else o += c; }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    return o;
}
std::wstring Deck::Title(int s) const {
    for (auto& o : Objects(s)) if (o.IsTitle()) { std::wstring t = OneLine(SpokenText(o.node->Kid("p:txBody"))); if (!t.empty()) return t; }
    return L"";
}
bool Deck::Hidden(int s) const { const Node* d = SlideDom(s); return d && d->Has("show") && !d->On("show"); }
std::wstring Deck::LayoutName(int s) const {
    const Node* d = Dom(LayoutPart(s));
    const Node* c = d ? d->Kid("p:cSld") : nullptr;
    return c ? Utf8ToWide(XmlUnescape(c->Attr("name"))) : L"";
}
std::vector<Deck::Layout> Deck::Layouts(int s) const {
    std::vector<Layout> v;
    std::string m;
    if (Count()) m = MasterPart(std::max(0, std::min(s, Count() - 1)));
    if (m.empty()) for (auto& r : Rels(pres_)) if (r.type == "slideMaster" && m.empty()) m = r.target;
    const Node* d = Dom(m);
    const Node* l = d ? d->Kid("p:sldLayoutIdLst") : nullptr;
    if (l) for (auto& k : l->kids) {
        if (!k->Is("p:sldLayoutId")) continue;
        Layout x;
        x.part = Target(m, XmlUnescape(k->Attr("r:id")));
        const Node* y = Dom(x.part);
        if (!y) continue;
        x.type = std::string(y->Attr("type"));
        if (const Node* c = y->Kid("p:cSld")) x.name = Utf8ToWide(XmlUnescape(c->Attr("name")));
        if (x.name.empty()) x.name = L"Layout " + std::to_wstring(v.size() + 1);
        v.push_back(x);
    }
    return v;
}
void Deck::Size(double& w, double& h) const {
    const Node* d = Dom(pres_);
    const Node* z = d ? d->Kid("p:sldSz") : nullptr;
    w = z ? z->Num("cx", 12192000) : 12192000;
    h = z ? z->Num("cy", 6858000) : 6858000;
    if (w < 1000) w = 12192000;
    if (h < 1000) h = 6858000;
}
static Node* Sections(const Node* pres) {
    const Node* e = pres ? pres->Kid("p:extLst") : nullptr;
    if (e) for (auto& x : e->kids) if (x->Attr("uri") == kSectionUri) return x->Kid("p14:sectionLst");
    return nullptr;
}
std::wstring Deck::Section(int s) const {
    const Node* l = Sections(Dom(pres_));
    if (l) for (auto& k : l->kids) if (const Node* i = k->Kid("p14:sldIdLst")) for (auto& x : i->kids) if (x->Attr("id") == slides_[s].id) return Utf8ToWide(XmlUnescape(k->Attr("name")));
    return L"";
}
// Keeps the sections right: the slide belongs to the section of the slide it comes after.
void Deck::SectionMove(const std::string& id, int newIndex, bool remove) {
    if (!Sections(Dom(pres_))) return;
    Node* l = Sections(Edit(pres_));
    P entry;
    for (auto& k : l->kids) if (Node* i = k->Kid("p14:sldIdLst")) for (size_t n = 0; n < i->kids.size(); ++n) if (i->kids[n]->Attr("id") == id) { entry = i->kids[n]; i->kids.erase(i->kids.begin() + n); break; }
    if (remove) return;
    if (!entry) entry = xd::Make("p14:sldId", {{"id", id}});
    std::string other = newIndex > 0 ? slides_[newIndex - 1].id : Count() > 1 ? slides_[1].id : "";
    for (auto& k : l->kids) if (Node* i = k->Kid("p14:sldIdLst")) for (size_t n = 0; n < i->kids.size(); ++n) if (i->kids[n]->Attr("id") == other) { i->kids.insert(i->kids.begin() + n + (newIndex > 0), entry); return; }
    for (auto& k : l->kids) if (k->Is("p14:section")) { k->Need("p14:sldIdLst")->Add(entry); return; }
}

static const char* kSldNs = "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" xmlns:p=\"http://schemas.openxmlformats.org/presentationml/2006/main\"";
static const char* kSlideType = "application/vnd.openxmlformats-officedocument.presentationml.slide+xml";

static const Node* PhOf(const Node& sp) {
    for (auto n : {"p:nvSpPr", "p:nvPicPr", "p:nvGraphicFramePr", "p:nvGrpSpPr", "p:nvCxnSpPr"}) if (const Node* k = sp.Kid(n)) return k->Way({"p:nvPr", "p:ph"});
    return nullptr;
}
static Node* PropsOf(const Node& sp) {  // p:cNvPr
    for (auto n : {"p:nvSpPr", "p:nvPicPr", "p:nvGraphicFramePr", "p:nvGrpSpPr", "p:nvCxnSpPr", "p14:nvContentPartPr"}) if (const Node* k = sp.Kid(n)) { if (Node* c = k->Kid("p:cNvPr")) return c; if (Node* c = k->Kid("p14:cNvPr")) return c; }
    return nullptr;
}
static P NewPlaceholder(const Node& ph, int id, const std::string& name) {
    P sp = xd::Fragment("<p:sp><p:nvSpPr><p:cNvPr/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr/></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/><a:p><a:endParaRPr lang=\"en-IN\"/></a:p></p:txBody></p:sp>");
    Node* c = sp->Way({"p:nvSpPr", "p:cNvPr"});
    c->Set("id", std::to_string(id));
    c->Set("name", name);
    P k = xd::Make("p:ph");
    for (auto a : {"type", "orient", "sz", "idx"}) if (ph.Has(a)) k->Set(a, XmlUnescape(ph.Attr(a)));
    sp->Way({"p:nvSpPr", "p:nvPr"})->Add(k);
    return sp;
}
static std::string PhType(const Node& ph) { return ph.Has("type") ? std::string(ph.Attr("type")) : "obj"; }
static bool Footer(const std::string& t) { return t == "dt" || t == "ftr" || t == "sldNum" || t == "hdr"; }

std::wstring Deck::AddSlide(int at, const std::string& layout) {
    const Node* l = Dom(layout);
    const Node* tree = l ? l->Way({"p:cSld", "p:spTree"}) : nullptr;
    if (!tree) return L"The layout is not in the presentation.";
    std::string part = FreeName("ppt/slides/slide", ".xml");
    P d = xd::Parse(Ns(std::string("<p:sld ") + kSldNs + "><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr><a:xfrm><a:off x=\"0\" y=\"0\"/>"
                       "<a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr></p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:sld>"));
    Node* to = d->Way({"p:cSld", "p:spTree"});
    std::set<std::string> feet;  // the footers that the slide before has
    if (at > 0 && at <= Count()) for (auto& o : Objects(at - 1)) if (o.IsFooter()) feet.insert(o.ph);
    int id = 2;
    for (auto& k : tree->kids) {
        const Node* ph = k->name.empty() ? nullptr : PhOf(*k);
        if (!ph) continue;
        std::string t = PhType(*ph);
        if (Footer(t) && !feet.count(t)) continue;
        const Node* c = PropsOf(*k);
        P n = NewPlaceholder(*ph, id, c ? XmlUnescape(c->Attr("name")) : "Placeholder " + std::to_string(id));
        ++id;
        if (Footer(t)) {
            // the same footer as on the slide before
            for (auto& o : Objects(at - 1)) if (o.ph == t) if (const Node* b = o.node->Kid("p:txBody")) { n->Drop("p:txBody"); n->Add(xd::Clone(*b)); }
        }
        to->Add(n);
    }
    Put(part, xd::Document(*d));
    AddType(part, kSlideType);
    AddRel(part, "slideLayout", layout);
    std::string rid = AddRel(pres_, "slide", part);
    long max = std::max(255L, keepIds);
    for (auto& s : slides_) max = std::max(max, atol(s.id.c_str()));
    Node* pr = Edit(pres_);
    Node* list = pr->Need("p:sldIdLst", {"p:sldMasterIdLst", "p:notesMasterIdLst", "p:handoutMasterIdLst", "p:sldIdLst", "p:sldSz", "p:notesSz"});
    if (max >= 2147483646) { std::set<long> used; for (auto& s : slides_) used.insert(atol(s.id.c_str())); max = 255; while (used.count(max + 1)) ++max; }
    P e = xd::Make("p:sldId", {{"id", std::to_string(max + 1)}, {"r:id", rid}});
    size_t n = 0, k = 0;
    for (; k < list->kids.size() && (int)n < at; ++k) if (list->kids[k]->Is("p:sldId")) ++n;
    list->kids.insert(list->kids.begin() + k, e);
    FindSlides();
    SectionMove(e->attrs[0].second, at, false);
    Renumber();
    return L"";
}

std::wstring Deck::PasteSlide(const Deck& from, int s, int at) {
    if (!SameFile(from)) {  // out of another presentation: its objects, in the look of this one
        std::string layout, type;
        if (const Node* l = from.Dom(from.LayoutPart(s))) type = std::string(l->Attr("type"));
        auto v = Layouts(std::max(0, at - 1));
        std::wstring name = from.LayoutName(s);
        for (auto& x : v) if (layout.empty() && !type.empty() && x.type == type) layout = x.part;
        for (auto& x : v) if (layout.empty() && x.name == name) layout = x.part;
        for (auto& x : v) if (layout.empty() && x.type == "obj") layout = x.part;
        if (layout.empty() && !v.empty()) layout = v[0].part;
        std::wstring no = AddSlide(at, layout);
        if (!no.empty()) return no;
        for (int i = (int)Objects(at).size(); i-- > 0;) DeleteObject(at, i);
        int lost = 0;
        for (auto& o : from.Objects(s)) if (!o.depth && !o.IsFooter()) { std::wstring e; if (CopyFrom(from, s, o.way, at, e) < 0) ++lost; }
        std::wstring n = from.Notes(s);
        if (!n.empty()) Replace({at, kNotes}, 0, 0, n);
        if (from.Hidden(s)) SetHidden(at, true);
        if (lost) return L"!" + std::to_wstring(lost) + (lost == 1 ? L" object could not be copied." : L" objects could not be copied.");
        return L"";
    }
    std::map<std::string, std::string> done;
    std::string part = ClonePart(from, from.slides_[s].part, done);
    if (done.empty()) return L"The slide could not be copied.";
    // links to slides that are gone in the meantime, and the number PowerPoint gives each slide
    for (auto& r : Rels(part)) if (r.type == "slide") {
        bool there = Same(r.target, part);
        for (auto& x : slides_) if (Same(x.part, r.target)) there = true;
        if (there) continue;
        xd::Walk(*Edit(part), [&](Node& n) { n.kids.erase(std::remove_if(n.kids.begin(), n.kids.end(), [&](const P& k) { return XmlUnescape(k->Attr("r:id")) == r.id; }), n.kids.end()); return true; });
        DropRel(part, r.id);
    }
    xd::Walk(*Edit(part), [&](Node& n) { if (n.Is("p14:creationId")) n.Set("val", std::to_string(((unsigned)GetTickCount() * 2654435761u + (unsigned)next_ * 7919u + 1u) & 0x7FFFFFFF)); return true; });
    std::string rid = AddRel(pres_, "slide", part);
    long max = std::max(255L, keepIds);
    for (auto& x : slides_) max = std::max(max, atol(x.id.c_str()));
    P e = xd::Make("p:sldId", {{"id", std::to_string(max + 1)}, {"r:id", rid}});
    Node* list = Edit(pres_)->Need("p:sldIdLst", {"p:sldMasterIdLst", "p:notesMasterIdLst", "p:handoutMasterIdLst", "p:sldIdLst", "p:sldSz", "p:notesSz"});
    int n = 0;
    size_t k = 0;
    for (; k < list->kids.size() && n < at; ++k) if (list->kids[k]->Is("p:sldId")) ++n;
    list->kids.insert(list->kids.begin() + k, e);
    FindSlides();
    SectionMove(std::to_string(max + 1), at, false);
    Renumber();
    return L"";
}

// Links to a slide that goes away, and other lists it stands in
void Deck::DropUses(const std::string& gone) {
    std::vector<std::string> from;
    for (auto& p : parts_) if (Ends(p.first, ".rels")) {
        size_t r = p.first.rfind("_rels/");
        from.push_back(p.first.substr(0, r) + p.first.substr(r + 6, p.first.size() - r - 11));
    }
    std::set<std::string, NoCase> own;  // the notes of the slide itself go with it
    for (auto& r : Rels(gone)) if (r.type == "notesSlide") own.insert(r.target);
    for (auto& part : from) {
        if (part.empty() || Same(part, gone) || own.count(part)) continue;
        for (auto& r : Rels(part)) {
            if (r.external || !Same(r.target, gone)) continue;
            if (Dom(part)) xd::Walk(*Edit(part), [&](Node& n) {
                n.kids.erase(std::remove_if(n.kids.begin(), n.kids.end(), [&](const P& k) { return XmlUnescape(k->Attr("r:id")) == r.id || XmlUnescape(k->Attr("r:embed")) == r.id; }), n.kids.end());
                return true;
            });
            DropRel(part, r.id);
        }
    }
}
std::wstring Deck::DeleteSlide(int s) {
    SlideRef x = slides_[s];
    SectionMove(x.id, 0, true);
    DropUses(x.part);
    FindSlides();
    Renumber();
    return L"";
}
std::wstring Deck::MoveSlide(int from, int to) {
    if (to < 0 || to >= Count() || from == to) return L"";
    std::string rid = slides_[from].rid, id = slides_[from].id;
    std::vector<std::string> order;
    for (auto& x : slides_) if (x.rid != rid) order.push_back(x.rid);
    order.insert(order.begin() + to, rid);
    Node* list = Edit(pres_)->Kid("p:sldIdLst");
    std::vector<P> old = list->kids;
    list->kids.clear();
    for (auto& r : order) for (auto& k : old) if (k->Is("p:sldId") && XmlUnescape(k->Attr("r:id")) == r) list->kids.push_back(k);
    for (auto& k : old) if (!k->Is("p:sldId") && !k->name.empty()) list->kids.push_back(k);
    FindSlides();
    SectionMove(id, to, false);
    Renumber();
    return L"";
}
void Deck::SetHidden(int s, bool on) { Node* d = Edit(slides_[s].part); if (on) d->Set("show", "0"); else d->Del("show"); }

static bool Untitled(const std::string& t) { return t == "title" || t == "ctrTitle"; }
static bool Content(const std::string& t) { return t == "obj" || t == "body" || t == "subTitle" || t == "tbl" || t == "chart" || t == "pic" || t == "media" || t == "dgm" || t == "clipArt"; }

std::wstring Deck::SetLayout(int s, const std::string& layout) {
    const Node* l = Dom(layout);
    const Node* tree = l ? l->Way({"p:cSld", "p:spTree"}) : nullptr;
    if (!tree) return L"The layout is not in the presentation.";
    struct Slot { const Node* ph; std::string type, name; bool used = false; };
    std::vector<Slot> slots;
    for (auto& k : tree->kids) if (const Node* ph = k->name.empty() ? nullptr : PhOf(*k)) { const Node* c = PropsOf(*k); slots.push_back({ph, PhType(*ph), c ? XmlUnescape(c->Attr("name")) : ""}); }
    auto objs = Objects(s);
    struct Plan { std::vector<int> way; int slot; bool empty; Box box; };
    std::vector<Plan> plan;
    for (auto& o : objs) {
        if (!o.isPh || o.depth) continue;
        bool empty = o.kind == OB_TEXT && PlainText(o.node->Kid("p:txBody")).empty();
        plan.push_back({o.way, -1, empty, Place(s, o)});
    }
    auto match = [&](const std::function<bool(const Obj&, const Slot&)>& f, bool empties) {
        size_t n = 0;
        for (auto& o : objs) {
            if (!o.isPh || o.depth) continue;
            Plan& p = plan[n++];
            if (p.slot >= 0 || p.empty != empties) continue;
            for (size_t i = 0; i < slots.size(); ++i) if (!slots[i].used && f(o, slots[i])) { slots[i].used = true; p.slot = (int)i; break; }
        }
    };
    for (bool empties : {false, true}) {
        match([](const Obj& o, const Slot& t) { return Untitled(o.ph) && Untitled(t.type); }, empties);
        match([](const Obj& o, const Slot& t) { return o.ph == t.type && o.phIdx == std::string(t.ph->Attr("idx")); }, empties);
        match([](const Obj& o, const Slot& t) { return o.ph == t.type; }, empties);
        match([](const Obj& o, const Slot& t) { return Content(o.ph) && Content(t.type) && (o.kind == OB_TEXT ? t.type != "pic" && t.type != "chart" && t.type != "tbl" : true); }, empties);
    }
    Node* d = Edit(slides_[s].part);
    Node* to = d->Way({"p:cSld", "p:spTree"});
    std::vector<P> drop;
    for (auto& p : plan) {
        Node* n = EditObj(s, p.way);
        Node* ph = const_cast<Node*>(PhOf(*n));
        if (p.slot >= 0) {
            for (auto a : {"type", "orient", "sz", "idx"}) { ph->Del(a); if (slots[p.slot].ph->Has(a)) ph->Set(a, XmlUnescape(slots[p.slot].ph->Attr(a))); }
            // the place comes from the new layout
            if (Node* sp = n->Kid("p:spPr")) if (n->Is("p:sp")) sp->Drop("a:xfrm");
        } else if (p.empty || Footer(PhType(*ph))) { if (!Footer(PhType(*ph))) drop.push_back(to->kids[p.way.back()]); }
        else if (Node* sp = n->Kid("p:spPr")) if (!sp->Kid("a:xfrm") && p.box.ok) {  // it stays where it was
            P x = xd::Make("a:xfrm");
            x->Add(xd::Make("a:off", {{"x", std::to_string((long long)p.box.x)}, {"y", std::to_string((long long)p.box.y)}}));
            x->Add(xd::Make("a:ext", {{"cx", std::to_string((long long)p.box.w)}, {"cy", std::to_string((long long)p.box.h)}}));
            sp->kids.insert(sp->kids.begin(), x);
        }
    }
    for (auto& k : drop) to->kids.erase(std::remove(to->kids.begin(), to->kids.end(), k), to->kids.end());
    int id = FreeId(s);
    for (auto& t : slots) if (!t.used && !Footer(t.type)) {
        P n = NewPlaceholder(*t.ph, id++, t.name);
        if (Untitled(t.type)) { size_t at = 0; while (at < to->kids.size() && (to->kids[at]->name.empty() || to->kids[at]->Is("p:nvGrpSpPr") || to->kids[at]->Is("p:grpSpPr"))) ++at; to->kids.insert(to->kids.begin() + at, n); }
        else to->Place(n, {});
    }
    for (auto& r : Rels(slides_[s].part)) if (r.type == "slideLayout") {
        Node* rels = Edit(RelsName(slides_[s].part));
        for (auto& k : rels->kids) if (XmlUnescape(k->Attr("Id")) == r.id) k->Set("Target", ShortName(slides_[s].part, layout));
    }
    return L"";
}

// ---------------------------------------------------------------- transitions, effects
static const Node* TransitionNode(const Node* d) {
    if (const Node* t = d->Kid("p:transition")) return t;
    for (auto& k : d->kids) if (k->Is("mc:AlternateContent")) for (auto n : {"mc:Choice", "mc:Fallback"}) if (const Node* c = k->Kid(n)) if (const Node* t = c->Kid("p:transition")) return t;
    return nullptr;
}
std::wstring Deck::Transition(int s) const {
    const Node* t = TransitionNode(SlideDom(s));
    if (!t) return L"";
    static const struct { const char* n; const wchar_t* w; } k[] = {{"p:fade", L"Fade"}, {"p:push", L"Push"}, {"p:wipe", L"Wipe"}, {"p:cut", L"Cut"}, {"p:split", L"Split"}, {"p:cover", L"Cover"}, {"p:pull", L"Uncover"},
                                                                    {"p:dissolve", L"Dissolve"}, {"p:random", L"Random"}, {"p159:morph", L"Morph"}, {"p:zoom", L"Zoom"}};
    for (auto& c : t->kids) {
        if (c->name.empty() || c->Is("p:sndAc") || c->Is("p:extLst")) continue;
        for (auto& x : k) if (c->Is(x.n)) return x.w;
        std::string n = c->name.substr(c->name.find(':') + 1);
        if (!n.empty()) n[0] = (char)toupper((unsigned char)n[0]);
        return Utf8ToWide(n);
    }
    return t->Has("advTm") ? L"none, goes on by itself" : L"";
}
void Deck::SetTransition(int s, const std::string& kind) {
    Node* d = Edit(slides_[s].part);
    for (size_t i = d->kids.size(); i-- > 0;) {
        bool alt = false;
        if (d->kids[i]->Is("mc:AlternateContent")) xd::Look(*d->kids[i], [&](const Node& n) { if (n.Is("p:transition")) alt = true; return !alt; });
        if (alt || d->kids[i]->Is("p:transition")) d->kids.erase(d->kids.begin() + i);
    }
    if (kind.empty()) return;
    P t = xd::Make("p:transition", {{"spd", "med"}});
    t->Add(xd::Make("p:" + kind));
    size_t at = 0;
    for (size_t i = 0; i < d->kids.size(); ++i) if (d->kids[i]->Is("p:cSld") || d->kids[i]->Is("p:clrMapOvr")) at = i + 1;
    d->kids.insert(d->kids.begin() + at, t);
}
static bool IsEffect(const Node& n) { const Node* c = n.Is("p:par") ? n.Kid("p:cTn") : nullptr; return c && c->Has("presetClass"); }
int Deck::Animations(int s) const {
    int n = 0;
    if (const Node* t = SlideDom(s)->Kid("p:timing")) xd::Look(*t, [&](const Node& k) { if (IsEffect(k)) ++n; return true; });
    return n;
}
static bool Targets(const Node& n, int id, int para) {
    bool yes = false;
    xd::Look(n, [&](const Node& k) {
        if (k.Is("p:spTgt") && k.Int("spid") == id) {
            if (para < 0) yes = true;
            else if (const Node* r = k.Way({"p:txEl", "p:pRg"})) yes = yes || (r->Int("st") == para && r->Int("end") == para);
        }
        return !yes;
    });
    return yes;
}
int Deck::EffectsOf(int s, const Obj& o) const {
    int n = 0;
    if (const Node* t = SlideDom(s)->Kid("p:timing")) xd::Look(*t, [&](const Node& k) { if (IsEffect(k)) { if (Targets(k, o.id, -1)) ++n; return false; } return true; });
    return n;
}
void Deck::DropEffects(int s, int id, int para, int moveBy) {
    const Node* has = SlideDom(s)->Kid("p:timing");
    if (!has || !Targets(*has, id, -1)) return;
    Node* d = Edit(slides_[s].part);
    Node* t = d->Kid("p:timing");
    if (moveBy) {  // the paragraphs after this one have other numbers now
        xd::Walk(*t, [&](Node& k) {
            if (k.Is("p:spTgt") && k.Int("spid") == id) if (Node* r = k.Way({"p:txEl", "p:pRg"})) for (auto a : {"st", "end"}) if (r->Int(a) > para) r->Set(a, std::to_string(r->Int(a) + moveBy));
            return true;
        });
        return;
    }
    // Takes out the effects, then every step that has nothing left in it.
    std::function<bool(Node&)> clean = [&](Node& n) -> bool {  // true: it goes
        if (IsEffect(n)) return Targets(n, id, para);
        if (para < 0 && (n.Is("p:video") || n.Is("p:audio")) ) return Targets(n, id, -1);
        if (para < 0 && n.Is("p:seq")) if (const Node* st = n.Way({"p:cTn", "p:stCondLst"})) if (Targets(*st, id, -1)) return true;
        for (size_t i = n.kids.size(); i-- > 0;) if (clean(*n.kids[i])) n.kids.erase(n.kids.begin() + i);
        if (n.Is("p:childTnLst")) { for (auto& k : n.kids) if (!k->name.empty()) return false; return true; }
        if (n.Is("p:par") || n.Is("p:seq")) { const Node* c = n.Kid("p:cTn"); return c && !c->Kid("p:childTnLst"); }
        return false;
    };
    clean(*t);
    if (para < 0) if (Node* b = t->Kid("p:bldLst")) {
        b->kids.erase(std::remove_if(b->kids.begin(), b->kids.end(), [&](const P& k) { return !k->name.empty() && k->Int("spid") == id; }), b->kids.end());
        bool any = false;
        for (auto& k : b->kids) if (!k->name.empty()) any = true;
        if (!any) t->Drop("p:bldLst");
    }
    bool any = false;
    xd::Look(*t, [&](const Node& k) { if (IsEffect(k) || k.Is("p:video") || k.Is("p:audio")) any = true; return !any; });
    if (!any) d->Drop("p:timing");
}
void Deck::SwapEffects(int s, int id, int para) {
    const Node* has = SlideDom(s)->Kid("p:timing");
    if (!has || !Targets(*has, id, -1)) return;
    xd::Walk(*Edit(slides_[s].part)->Kid("p:timing"), [&](Node& k) {
        if (k.Is("p:spTgt") && k.Int("spid") == id) if (Node* r = k.Way({"p:txEl", "p:pRg"})) if (r->Int("st") == r->Int("end")) {
            int n = r->Int("st");
            if (n == para || n == para + 1) for (auto a : {"st", "end"}) r->Set(a, std::to_string(n == para ? para + 1 : para));
        }
        return true;
    });
}
int Deck::Comments(int s, std::wstring& text) const {
    int n = 0;
    for (auto& r : Rels(slides_[s].part)) if (r.type == "comments") if (const Node* d = Dom(r.target))
        xd::Look(*d, [&](const Node& k) {
            if (k.Is("p:cm") || k.Is("p188:cm") || k.Is("p188:reply")) {
                std::wstring t;
                if (const Node* x = k.Kid("p:text")) t = Utf8ToWide(x->Text());
                if (const Node* x = k.Kid("p188:txBody")) t = PlainText(x);
                ++n;
                text += (text.empty() ? L"" : L"\r\n") + OneLine(t);
            }
            return true;
        });
    return n;
}

// ---------------------------------------------------------------- objects
static ObjKind KindOf(const Node& n) {
    if (n.Is("p:sp")) return OB_TEXT;
    if (n.Is("p:cxnSp")) return OB_LINE;
    if (n.Is("p:grpSp")) return OB_GROUP;
    if (n.Is("p:contentPart") || n.Is("p14:contentPart")) return OB_INK;
    if (n.Is("p:pic")) {
        if (const Node* p = n.Way({"p:nvPicPr", "p:nvPr"})) {
            if (p->Kid("a:videoFile") || p->Kid("a:quickTimeFile")) return OB_VIDEO;
            if (p->Kid("a:audioFile") || p->Kid("a:audioCd") || p->Kid("a:wavAudioFile")) return OB_AUDIO;
        }
        return OB_PICTURE;
    }
    if (n.Is("p:graphicFrame")) {
        const Node* g = n.Way({"a:graphic", "a:graphicData"});
        std::string u(g ? g->Attr("uri") : "");
        if (g && g->Kid("a:tbl")) return OB_TABLE;
        if (u.find("chart") != std::string::npos) return OB_CHART;
        if (u.find("diagram") != std::string::npos) return OB_DIAGRAM;
        if (u.find("ole") != std::string::npos) return OB_OLE;
    }
    return OB_OTHER;
}
static bool IsShape(const Node& n) {
    for (auto k : {"p:sp", "p:pic", "p:graphicFrame", "p:grpSp", "p:cxnSp", "p:contentPart", "p14:contentPart"}) if (n.Is(k)) return true;
    return false;
}
static void ListShapes(const Node& tree, std::vector<int> way, int depth, std::vector<Obj>& v) {
    for (size_t i = 0; i < tree.kids.size(); ++i) {
        const Node* k = tree.kids[i].get();
        std::vector<int> w = way;
        w.push_back((int)i);
        if (k->Is("mc:AlternateContent")) {  // a newer kind of object, and a picture of it for old programs
            const Node* in = nullptr;
            for (size_t j = 0; j < k->kids.size() && !in; ++j) if (k->kids[j]->Is("mc:Choice") || k->kids[j]->Is("mc:Fallback"))
                for (size_t m = 0; m < k->kids[j]->kids.size() && !in; ++m) if (IsShape(*k->kids[j]->kids[m])) { in = k->kids[j]->kids[m].get(); w.push_back((int)j); w.push_back((int)m); }
            if (!in) continue;
            k = in;
        } else if (!IsShape(*k)) continue;
        Obj o;
        o.node = k;
        o.kind = KindOf(*k);
        o.way = w;
        o.depth = depth;
        if (const Node* c = PropsOf(*k)) o.id = c->Int("id");
        if (const Node* p = PhOf(*k)) { o.isPh = true; o.ph = PhType(*p); o.phIdx = std::string(p->Attr("idx")); }
        v.push_back(o);
        if (o.kind == OB_GROUP && depth < 20) ListShapes(*k, w, depth + 1, v);
    }
}
std::vector<Obj> Deck::Objects(int s) const {
    std::vector<Obj> v;
    const Node* d = SlideDom(s);
    if (!d) return v;
    for (size_t i = 0; i < d->kids.size(); ++i) if (d->kids[i]->Is("p:cSld")) for (size_t j = 0; j < d->kids[i]->kids.size(); ++j) if (d->kids[i]->kids[j]->Is("p:spTree")) ListShapes(*d->kids[i]->kids[j], {(int)i, (int)j}, 0, v);
    return v;
}
int Deck::NumberOf(int s, int id) const { auto v = Objects(s); for (size_t i = 0; i < v.size(); ++i) if (v[i].id == id) return (int)i; return -1; }
int Deck::FreeId(int s) const {
    int max = 1;
    xd::Look(*SlideDom(s), [&](const Node& n) { if (n.Is("p:cNvPr") || n.Is("p14:cNvPr")) max = std::max(max, n.Int("id")); return true; });
    return max + 1;
}
Node* Deck::EditObj(int s, const std::vector<int>& way) {
    Node* n = Edit(slides_[s].part);
    for (int i : way) { if (!n || i >= (int)n->kids.size()) return nullptr; n = n->kids[i].get(); }
    return n;
}
Node* Deck::Tree(int s) { return Edit(slides_[s].part)->Way({"p:cSld", "p:spTree"}); }

static bool HasShape(const Node& sp) {  // drawn: with a filling, an outline or a form that is not a plain box
    const Node* p = sp.Kid("p:spPr");
    const Node* g = p ? p->Kid("a:prstGeom") : nullptr;
    return sp.Kid("p:style") || (g && g->Attr("prst") != "rect") || (p && p->Kid("a:custGeom"));
}
static std::wstring ShapeName(const std::string& p) {
    static const struct { const char* n; const wchar_t* w; } k[] = {{"rect", L"Rectangle"}, {"roundRect", L"Rounded rectangle"}, {"ellipse", L"Oval"}, {"triangle", L"Triangle"}, {"rightArrow", L"Right arrow"},
        {"leftArrow", L"Left arrow"}, {"upArrow", L"Up arrow"}, {"downArrow", L"Down arrow"}, {"diamond", L"Diamond"}, {"star5", L"Star"}, {"hexagon", L"Hexagon"}, {"chevron", L"Chevron"}, {"cloud", L"Cloud"},
        {"heart", L"Heart"}, {"wedgeRectCallout", L"Speech bubble"}, {"wedgeRoundRectCallout", L"Speech bubble"}, {"wedgeEllipseCallout", L"Speech bubble"}};
    for (auto& x : k) if (p == x.n) return x.w;
    return L"Shape";
}
std::wstring Deck::KindName(const Obj& o) const {
    if (o.kind == OB_TEXT) {
        if (o.IsTitle()) return L"Title";
        if (o.ph == "subTitle") return L"Subtitle";
        if (o.ph == "dt") return L"Date";
        if (o.ph == "ftr") return L"Footer";
        if (o.ph == "sldNum") return L"Slide number";
        if (o.ph == "pic") return L"Place for a picture";
        if (o.ph == "tbl") return L"Place for a table";
        if (o.ph == "chart") return L"Place for a chart";
        if (o.isPh) return L"Text";
        const Node* c = o.node->Way({"p:nvSpPr", "p:cNvSpPr"});
        const Node* g = o.node->Way({"p:spPr", "a:prstGeom"});
        if (c && c->On("txBox")) return L"Text box";
        if (g && HasShape(*o.node)) return ShapeName(std::string(g->Attr("prst")));
        return HasShape(*o.node) ? L"Shape" : L"Text box";
    }
    switch (o.kind) {
    case OB_PICTURE: return L"Picture";
    case OB_TABLE: return L"Table";
    case OB_CHART: return L"Chart";
    case OB_DIAGRAM: return L"SmartArt";
    case OB_GROUP: return L"Group";
    case OB_LINE: return L"Line";
    case OB_VIDEO: return L"Video";
    case OB_AUDIO: return L"Sound";
    case OB_OLE: return L"Embedded object";
    case OB_INK: return L"Drawing by hand";
    default: return L"Object";
    }
}
std::wstring Deck::ObjName(const Obj& o) const { const Node* c = PropsOf(*o.node); return c ? Utf8ToWide(XmlUnescape(c->Attr("name"))) : L""; }
std::wstring Deck::Alt(const Obj& o) const { const Node* c = PropsOf(*o.node); return c ? Utf8ToWide(XmlUnescape(c->Attr("descr"))) : L""; }
bool Deck::Decorative(const Obj& o) const {
    const Node* c = PropsOf(*o.node);
    bool yes = false;
    if (c) xd::Look(*c, [&](const Node& n) { if (n.Is("adec:decorative")) yes = n.On("val"); return true; });
    return yes;
}
std::wstring Deck::ChartWords(int s, const Obj& o) const {
    std::string rid;
    xd::Look(*o.node, [&](const Node& n) { if (n.Is("c:chart")) rid = XmlUnescape(n.Attr("r:id")); return true; });
    const std::string* d = rid.empty() ? nullptr : Data(Target(slides_[s].part, rid));
    Chart c;
    return d && ParseChartXml(*d, c) ? ChartSummary(c) : L"";
}
std::wstring Deck::DiagramText(int s, const Obj& o) const {
    std::string rid;
    std::wstring t;
    xd::Look(*o.node, [&](const Node& n) { if (n.Is("dgm:relIds")) rid = XmlUnescape(n.Attr("r:dm")); return true; });
    if (const Node* d = rid.empty() ? nullptr : Dom(Target(slides_[s].part, rid)))
        xd::Look(*d, [&](const Node& n) {
            if (n.Is("dgm:pt") && n.Attr("type") != "pres") if (const Node* b = n.Kid("dgm:t")) { std::wstring w = OneLine(PlainText(b)); if (!w.empty()) t += (t.empty() ? L"" : L"; ") + w; }
            return true;
        });
    return t;
}
static std::wstring Many(size_t n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); }

std::wstring Deck::ObjWords(int s, const Obj& o, bool full) const {
    std::wstring k = KindName(o), t;
    const size_t max = full ? 900 : 120;
    auto cut = [&](std::wstring x) { if (x.size() > max) { x.resize(max); while (!x.empty() && ((x.back() >= 0xDC00 && x.back() < 0xE000) || (x.back() >= 0xD800 && x.back() < 0xDC00))) x.pop_back(); x += L"..."; } return x; };
    std::wstring alt = Alt(o);
    switch (o.kind) {
    case OB_TEXT: {
        std::wstring all = SpokenText(o.node->Kid("p:txBody")), line;
        size_t paras = 0;
        for (size_t i = 0; i <= all.size(); ++i) {
            if (i < all.size() && all[i] != L'\n') { line += all[i]; continue; }
            line = OneLine(line);
            if (!line.empty()) {
                ++paras;
                if (!t.empty()) { wchar_t e = t.back(); t += e == L'.' || e == L'!' || e == L'?' || e == L':' || e == L';' || e == L',' || e == 0x0964 ? L" " : L". "; }
                t += line;
            }
            line.clear();
        }
        if (t.empty()) t = o.isPh || k == L"Text box" ? L"empty" : !alt.empty() ? alt : L"no text";
        else if (paras > 1) k += L", " + std::to_wstring(paras) + L" paragraphs";
        break;
    }
    case OB_TABLE: {
        Table b = TableOf(o);
        k += L", " + Many(b.rows, L"row", L"rows") + L", " + Many(b.cols, L"column", L"columns");
        for (int c = 0; c < b.cols && b.rows; ++c) if (b.cells[0][c].node && !b.cells[0][c].merged) { std::wstring w = OneLine(PlainText(b.cells[0][c].node->Kid("a:txBody"))); if (!w.empty()) t += (t.empty() ? L"" : L", ") + w; }
        if (t.empty()) t = L"first row empty";
        break;
    }
    case OB_CHART: t = !alt.empty() ? alt : ChartWords(s, o); if (t.empty()) t = L"of a kind that is not read here"; break;
    case OB_DIAGRAM: t = DiagramText(s, o); if (t.empty()) t = alt; if (t.empty()) t = L"no text"; break;
    case OB_GROUP: { size_t n = 0; for (auto& x : o.node->kids) if (IsShape(*x) || x->Is("mc:AlternateContent")) ++n; k += L" of " + Many(n, L"object", L"objects"); t = alt; break; }
    case OB_PICTURE: t = !alt.empty() ? alt : Decorative(o) ? L"decorative" : L"no description"; break;
    default: t = alt.empty() ? ObjName(o) : alt;
    }
    std::wstring r = k + (t.empty() ? L"" : L": " + cut(t));
    if (o.depth) r += L", in a group";
    const Node* c = PropsOf(*o.node);
    if (c && c->On("hidden")) r += L", hidden";
    if (c && c->Kid("a:hlinkClick") && o.kind != OB_VIDEO && o.kind != OB_AUDIO) r += L", link";
    else if (o.kind == OB_TEXT || o.kind == OB_TABLE) {
        std::function<bool(const Node&)> has = [&](const Node& n) { for (auto& k : n.kids) if (k->Is("a:hlinkClick") || has(*k)) return true; return false; };
        if (has(*o.node)) r += L", has a link";
    }
    return r;
}

// ---------------------------------------------------------------- where an object is
const Node* Deck::PlaceholderIn(const std::string& part, const std::string& type, const std::string& idx, bool exact) const {
    const Node* d = Dom(part);
    const Node* t = d ? d->Way({"p:cSld", "p:spTree"}) : nullptr;
    if (!t) return nullptr;
    const Node* best = nullptr;
    int points = 0;
    for (auto& k : t->kids) {
        const Node* ph = k->name.empty() ? nullptr : PhOf(*k);
        if (!ph) continue;
        std::string ty = PhType(*ph), ix(ph->Attr("idx"));
        int n = 0;
        if (exact) {  // a layout
            if (Untitled(type) && Untitled(ty)) n = 5;
            else if (!idx.empty() && ix == idx) n = 4 + (ty == type);
            else if (ty == type && Footer(ty)) n = 3;
            else if (ty == type && idx.empty() && ix.empty()) n = 3;
        } else {      // a master
            if (Untitled(type) && ty == "title") n = 5;
            else if (ty == type) n = 4;
            else if (Content(type) && ty == "body") n = 2;
        }
        if (n > points) { points = n; best = k.get(); }
    }
    return best;
}
const Node* Deck::LayoutShape(int s, const Obj& o, const Node** master) const {
    const Node* l = o.isPh ? PlaceholderIn(LayoutPart(s), o.ph, o.phIdx, true) : nullptr;
    if (master) {
        std::string t = o.ph;
        if (l) if (const Node* ph = PhOf(*l)) t = PhType(*ph);
        *master = o.isPh ? PlaceholderIn(MasterPart(s), t, o.phIdx, false) : nullptr;
    }
    return l;
}
static const Node* Xfrm(const Node* n) {
    if (!n) return nullptr;
    if (n->Is("p:graphicFrame")) return n->Kid("p:xfrm");
    if (n->Is("p:grpSp")) return n->Way({"p:grpSpPr", "a:xfrm"});
    if (const Node* x = n->Way({"p:spPr", "a:xfrm"})) return x;
    return n->Kid("p14:xfrm");
}
static bool ReadBox(const Node* x, Box& b) {
    if (!x) return false;
    const Node *o = x->Kid("a:off"), *e = x->Kid("a:ext");
    if (!o || !e) return false;
    b.x = o->Num("x");
    b.y = o->Num("y");
    b.w = std::max(0.0, e->Num("cx"));
    b.h = std::max(0.0, e->Num("cy"));
    b.rot = x->Num("rot") / 60000;
    b.flipH = x->On("flipH");
    b.flipV = x->On("flipV");
    return b.ok = true;
}
Box Deck::Place(int s, const Obj& o) const {
    Box b;
    if (!ReadBox(Xfrm(o.node), b) && o.isPh) {
        const Node* m = nullptr;
        const Node* l = LayoutShape(s, o, &m);
        if (!ReadBox(Xfrm(l), b)) ReadBox(Xfrm(m), b);
    }
    if (!o.depth || !b.ok) return b;
    // out of the groups, from the inside
    std::vector<const Node*> up;
    const Node* n = SlideDom(s);
    for (int i : o.way) { n = n->kids[i].get(); if (n->Is("p:grpSp") && n != o.node) up.push_back(n); }
    for (size_t i = up.size(); i-- > 0;) {
        Box g;
        const Node* x = Xfrm(up[i]);
        if (!ReadBox(x, g)) continue;
        const Node *co = x->Kid("a:chOff"), *ce = x->Kid("a:chExt");
        double cx = co ? co->Num("x") : g.x, cy = co ? co->Num("y") : g.y, cw = ce ? ce->Num("cx") : g.w, ch = ce ? ce->Num("cy") : g.h;
        double fx = cw > 0 ? g.w / cw : 1, fy = ch > 0 ? g.h / ch : 1;
        b.x = g.x + (b.x - cx) * fx;
        b.y = g.y + (b.y - cy) * fy;
        b.w *= fx;
        b.h *= fy;
    }
    return b;
}
static std::string Num(double v) { char b[40]; snprintf(b, 40, "%.0f", v); return strcmp(b, "-0") == 0 ? "0" : b; }
static P MakeXfrm(const char* name, const Box& b) {
    P x = xd::Make(name);
    x->Add(xd::Make("a:off", {{"x", Num(b.x)}, {"y", Num(b.y)}}));
    x->Add(xd::Make("a:ext", {{"cx", Num(b.w)}, {"cy", Num(b.h)}}));
    return x;
}
std::wstring Deck::SetPlace(int s, int i, const Box& to) {
    auto v = Objects(s);
    Obj o = v[i];
    if (o.depth) return L"An object inside a group keeps its place in the group. Move the group.";
    if (o.kind == OB_INK) return L"A drawing by hand cannot be moved here.";
    Box was = Place(s, o);
    Node* n = EditObj(s, o.way);
    Node* x = const_cast<Node*>(Xfrm(n));
    if (!x) {
        Node* holder = n->Is("p:graphicFrame") ? n : n->Need(n->Is("p:grpSp") ? "p:grpSpPr" : "p:spPr");
        P k = MakeXfrm(n->Is("p:graphicFrame") ? "p:xfrm" : "a:xfrm", to);
        holder->kids.insert(holder->kids.begin() + (n->Is("p:graphicFrame") ? std::min<size_t>(1, holder->kids.size()) : 0), k);
        x = k.get();
    } else {
        for (auto& k : MakeXfrm("x", to)->kids) { if (Node* old = x->Kid(k->name)) old->attrs = k->attrs; else x->kids.insert(x->kids.begin() + (k->Is("a:off") ? 0 : 1), k); }
    }
    if (o.kind == OB_TABLE && was.ok) {  // a table is as big as its columns and rows
        Node* t = n->Way({"a:graphic", "a:graphicData", "a:tbl"});
        double cols = 0, rows = 0;
        if (Node* g = t->Kid("a:tblGrid")) {
            for (auto& c : g->kids) if (c->Is("a:gridCol")) cols += c->Num("w");
            if (cols > 0) for (auto& c : g->kids) if (c->Is("a:gridCol")) c->Set("w", Num(c->Num("w") * to.w / cols));
        }
        for (auto& r : t->kids) if (r->Is("a:tr")) rows += r->Num("h");
        if (rows > 0) for (auto& r : t->kids) if (r->Is("a:tr")) r->Set("h", Num(r->Num("h") * to.h / rows));
    }
    return L"";
}

// ---------------------------------------------------------------- changing objects
std::wstring Deck::DeleteObject(int s, int i) {
    auto v = Objects(s);
    Obj o = v[i];
    std::set<int> ids;
    xd::Look(*o.node, [&](const Node& n) { if (n.Is("p:cNvPr") || n.Is("p14:cNvPr")) ids.insert(n.Int("id")); return true; });
    std::vector<int> way = o.way;
    Node* d = Edit(slides_[s].part);
    std::vector<Node*> chain{d};
    for (int k : way) chain.push_back(chain.back()->kids[k].get());
    size_t at = way.size();
    while (at > 1) {
        Node* up = chain[at - 1];
        up->kids.erase(up->kids.begin() + way[at - 1]);
        --at;
        bool any = false;
        for (auto& k : up->kids) if (IsShape(*k) || k->Is("mc:AlternateContent")) any = true;
        // a group with nothing in it, or a wrapper whose object is gone, goes too
        if (up->Is("mc:Choice") || up->Is("mc:Fallback")) { --at; Node* alt = chain[at]; (void)alt; Node* tree = chain[at - 1]; tree->kids.erase(tree->kids.begin() + way[at - 1]); break; }
        if (up->Is("p:grpSp") && !any) { if (Node* c = PropsOf(*up)) ids.insert(c->Int("id")); continue; }
        break;
    }
    for (int id : ids) DropEffects(s, id, -1, 0);
    // connectors that were tied to it
    xd::Walk(*Edit(slides_[s].part), [&](Node& n) {
        n.kids.erase(std::remove_if(n.kids.begin(), n.kids.end(), [&](const P& k) { return (k->Is("a:stCxn") || k->Is("a:endCxn")) && ids.count(k->Int("id")); }), n.kids.end());
        return true;
    });
    // relationships that nothing uses now, so that the picture goes out of the file too
    std::string text;
    xd::Write(*Edit(slides_[s].part), text);
    for (auto& r : Rels(slides_[s].part)) {
        if (r.type == "slideLayout" || r.type == "notesSlide" || r.type == "comments" || r.type == "tags" || r.type == "diagramDrawing" || r.type == "themeOverride" || r.type == "vmlDrawing" || r.type == "legacyDiagramText") continue;
        if (text.find("=\"" + XmlEscape(r.id, true) + "\"") == std::string::npos) DropRel(slides_[s].part, r.id);
    }
    return L"";
}
std::wstring Deck::MoveObject(int s, int i, bool later, int& now) {
    auto v = Objects(s);
    Obj o = v[i];
    int id = o.id;
    std::vector<int> up(o.way);
    int at = up.back();
    up.pop_back();
    const Node* t = SlideDom(s);
    for (int k : up) t = t->kids[k].get();
    if (t->Is("mc:Choice") || t->Is("mc:Fallback")) {  // the wrapper moves
        up.pop_back();
        at = up.back();
        up.pop_back();
        t = SlideDom(s);
        for (int k : up) t = t->kids[k].get();
    }
    int to = at;
    do to += later ? 1 : -1; while (to >= 0 && to < (int)t->kids.size() && !IsShape(*t->kids[to]) && !t->kids[to]->Is("mc:AlternateContent"));
    if (to < 0 || to >= (int)t->kids.size()) return later ? L"It is the last object already." : L"It is the first object already.";
    Node* e = EditObj(s, up);
    std::swap(e->kids[at], e->kids[to]);
    now = -1;
    v = Objects(s);
    for (size_t k = 0; k < v.size(); ++k) if (v[k].id == id && v[k].depth == o.depth) now = (int)k;
    if (now < 0) now = i;
    return L"";
}

int Deck::AddNode(int s, P n, int id, int fill) {
    if (fill >= 0) {  // in the place of an empty placeholder
        auto v = Objects(s);
        std::vector<int> up = v[fill].way;
        int at = up.back();
        up.pop_back();
        Node* t = EditObj(s, up);
        t->kids[at] = n;
    } else Tree(s)->Place(n, {"p:nvGrpSpPr", "p:grpSpPr"});
    // Place without a known order puts it last, but before the list of extensions
    Node* t = Tree(s);
    for (size_t i = 0; i + 1 < t->kids.size(); ++i) if (t->kids[i]->Is("p:extLst")) { P e = t->kids[i]; t->kids.erase(t->kids.begin() + i); t->kids.push_back(e); break; }
    return NumberOf(s, id);
}
int Deck::AddText(int s, const Box& b, const std::string& shape) {
    int id = FreeId(s);
    P n;
    if (shape.empty()) {
        n = xd::Fragment("<p:sp><p:nvSpPr><p:cNvPr/><p:cNvSpPr txBox=\"1\"/><p:nvPr/></p:nvSpPr><p:spPr><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom><a:noFill/></p:spPr><p:txBody><a:bodyPr wrap=\"square\" rtlCol=\"0\">"
                         "<a:spAutoFit/></a:bodyPr><a:lstStyle/><a:p><a:endParaRPr lang=\"en-IN\" sz=\"2400\"/></a:p></p:txBody></p:sp>");
    } else {
        n = xd::Fragment("<p:sp><p:nvSpPr><p:cNvPr/><p:cNvSpPr/><p:nvPr/></p:nvSpPr><p:spPr><a:prstGeom><a:avLst/></a:prstGeom></p:spPr><p:style><a:lnRef idx=\"2\"><a:schemeClr val=\"accent1\"><a:shade val=\"50000\"/></a:schemeClr></a:lnRef>"
                         "<a:fillRef idx=\"1\"><a:schemeClr val=\"accent1\"/></a:fillRef><a:effectRef idx=\"0\"><a:schemeClr val=\"accent1\"/></a:effectRef><a:fontRef idx=\"minor\"><a:schemeClr val=\"lt1\"/></a:fontRef></p:style>"
                         "<p:txBody><a:bodyPr rtlCol=\"0\" anchor=\"ctr\"/><a:lstStyle/><a:p><a:pPr algn=\"ctr\"/><a:endParaRPr lang=\"en-IN\" sz=\"2400\"/></a:p></p:txBody></p:sp>");
        n->Way({"p:spPr", "a:prstGeom"})->Set("prst", shape);
    }
    Node* c = PropsOf(*n);
    c->Set("id", std::to_string(id));
    c->Set("name", (shape.empty() ? "TextBox " : WideToUtf8(ShapeName(shape)) + " ") + std::to_string(id - 1));
    Node* p = n->Kid("p:spPr");
    p->kids.insert(p->kids.begin(), MakeXfrm("a:xfrm", b));
    return AddNode(s, n, id, -1);
}

static P PlaceholderFor(const Node* ph) {
    P k = xd::Make("p:ph");
    for (auto a : {"type", "orient", "sz", "idx"}) if (ph && ph->Has(a)) k->Set(a, XmlUnescape(ph->Attr(a)));
    return k;
}
static bool SizeAndTurn(const std::string& d, std::string& ext, int& w, int& h, int& turn);
int Deck::AddPicture(int s, const std::string& data, const std::string& ext, int wpx, int hpx, const std::wstring& alt, int fill, std::wstring& err) {
    static const struct { const char *e, *t; } k[] = {{"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"bmp", "image/bmp"}, {"tif", "image/tiff"}, {"tiff", "image/tiff"}, {"emf", "image/x-emf"}, {"wmf", "image/x-wmf"}};
    std::string type;
    for (auto& x : k) if (ext == x.e) type = x.t;
    if (type.empty() || wpx <= 0 || hpx <= 0) { err = L"This is not a picture that PowerPoint can show. Use a PNG, JPEG, GIF, BMP or TIFF file."; return -1; }
    std::string part;  // the same picture is in the file once
    for (auto& p : parts_) if (Starts(p.first, "ppt/media/") && ExtOf(p.first) == ext) { const std::string* d = Data(p.first); if (d && *d == data) { part = p.first; break; } }
    if (part.empty()) { part = FreeName("ppt/media/image", "." + ext); Put(part, data); AddDefaultType(ext, type); if (TypeOf(part) != type) AddType(part, type); }
    std::string rid = AddRel(slides_[s].part, "image", part);
    double sw, sh;
    Size(sw, sh);
    Box in{sw * 0.1, sh * 0.25, sw * 0.8, sh * 0.65};
    P ph;
    if (fill >= 0) {
        Obj o = Objects(s)[fill];
        Box b = Place(s, o);
        if (b.ok) in = b;
        ph = PlaceholderFor(PhOf(*o.node));
    }
    // a photo that was taken with the camera on its side is turned on the slide, as PowerPoint does it
    int turn = 1, tw, th;
    std::string te;
    SizeAndTurn(data, te, tw, th, turn);
    bool side = turn >= 5 && turn <= 8;
    double f = side ? std::min(in.w / hpx, in.h / wpx) : std::min(in.w / wpx, in.h / hpx);
    if (fill < 0) f = std::min(f, 9525.0 * 2);  // a small picture is not blown up more than twice
    Box b{in.x + (in.w - wpx * f) / 2, in.y + (in.h - hpx * f) / 2, wpx * f, hpx * f};
    int id = FreeId(s);
    P n = xd::Fragment("<p:pic><p:nvPicPr><p:cNvPr/><p:cNvPicPr><a:picLocks noChangeAspect=\"1\"/></p:cNvPicPr><p:nvPr/></p:nvPicPr><p:blipFill><a:blip/><a:stretch><a:fillRect/></a:stretch></p:blipFill>"
                       "<p:spPr><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></p:spPr></p:pic>");
    Node* c = PropsOf(*n);
    c->Set("id", std::to_string(id));
    c->Set("name", "Picture " + std::to_string(id - 1));
    if (!alt.empty()) c->Set("descr", WideToUtf8(alt));
    n->Way({"p:blipFill", "a:blip"})->Set("r:embed", rid);
    if (ph) { n->Way({"p:nvPicPr", "p:nvPr"})->Add(ph); n->Way({"p:nvPicPr", "p:cNvPicPr", "a:picLocks"})->attrs.insert(n->Way({"p:nvPicPr", "p:cNvPicPr", "a:picLocks"})->attrs.begin(), {"noGrp", "1"}); }
    Node* p = n->Kid("p:spPr");
    p->kids.insert(p->kids.begin(), MakeXfrm("a:xfrm", b));
    if (int deg = turn == 3 || turn == 4 ? 180 : turn == 5 || turn == 6 ? 90 : turn == 7 || turn == 8 ? 270 : 0) p->kids[0]->Set("rot", std::to_string(deg * 60000));
    if (turn == 2 || turn == 4 || turn == 5 || turn == 7) p->kids[0]->Set("flipH", "1");
    return AddNode(s, n, id, fill);
}

static P NewCell() { return xd::Fragment("<a:tc><a:txBody><a:bodyPr/><a:lstStyle/><a:p><a:endParaRPr lang=\"en-IN\"/></a:p></a:txBody><a:tcPr/></a:tc>"); }
int Deck::AddTable(int s, int rows, int cols, int fill) {
    double sw, sh;
    Size(sw, sh);
    Box b{sw * 0.08, sh * 0.28, sw * 0.84, 0};
    P ph;
    if (fill >= 0) { Obj o = Objects(s)[fill]; Box q = Place(s, o); if (q.ok) b = q; ph = PlaceholderFor(PhOf(*o.node)); }
    double rh = 370840;
    b.h = rh * rows;
    int id = FreeId(s);
    P n = xd::Fragment("<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr/><p:cNvGraphicFramePr><a:graphicFrameLocks noGrp=\"1\"/></p:cNvGraphicFramePr><p:nvPr/></p:nvGraphicFramePr><a:graphic>"
                       "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/table\"><a:tbl><a:tblPr firstRow=\"1\" bandRow=\"1\"><a:tableStyleId>{5C22544A-7EE6-4342-B048-85BDC9FD1C3A}</a:tableStyleId></a:tblPr><a:tblGrid/></a:tbl>"
                       "</a:graphicData></a:graphic></p:graphicFrame>");
    if (strict_) n->Way({"a:graphic", "a:graphicData"})->Set("uri", "http://purl.oclc.org/ooxml/drawingml/table");
    Node* c = PropsOf(*n);
    c->Set("id", std::to_string(id));
    c->Set("name", "Table " + std::to_string(id - 1));
    if (ph) n->Way({"p:nvGraphicFramePr", "p:nvPr"})->Add(ph);
    n->kids.insert(n->kids.begin() + 1, MakeXfrm("p:xfrm", b));
    Node* t = n->Way({"a:graphic", "a:graphicData", "a:tbl"});
    for (int i = 0; i < cols; ++i) t->Kid("a:tblGrid")->Add(xd::Make("a:gridCol", {{"w", Num(std::floor(b.w / cols))}}));
    for (int r = 0; r < rows; ++r) { P tr = xd::Make("a:tr", {{"h", Num(rh)}}); for (int i = 0; i < cols; ++i) tr->Add(NewCell()); t->Add(tr); }
    return AddNode(s, n, id, fill);
}
int Deck::AddChart(int s, const std::string& xml, const std::string& workbook, const std::wstring& alt, int fill) {
    double sw, sh;
    Size(sw, sh);
    Box b{sw * 0.1, sh * 0.25, sw * 0.8, sh * 0.68};
    P ph;
    if (fill >= 0) { Obj o = Objects(s)[fill]; Box q = Place(s, o); if (q.ok) b = q; ph = PlaceholderFor(PhOf(*o.node)); }
    std::string part = FreeName("ppt/charts/chart", ".xml");
    Put(part, Ns(xml));
    AddType(part, "application/vnd.openxmlformats-officedocument.drawingml.chart+xml");
    if (!workbook.empty()) {
        std::string book = FreeName("ppt/embeddings/Microsoft_Excel_Worksheet", ".xlsx");
        Put(book, workbook);
        AddDefaultType("xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
        std::string rid = AddRel(part, "package", book);
        Node* d = Edit(part);
        P e = xd::Make("c:externalData", {{"r:id", rid}});
        e->Add(xd::Make("c:autoUpdate", {{"val", "0"}}));
        d->Place(e, {"c:date1904", "c:lang", "c:roundedCorners", "mc:AlternateContent", "c:style", "c:clrMapOvr", "c:pivotFmts", "c:protection", "c:chart", "c:spPr", "c:txPr", "c:externalData", "c:printSettings", "c:userShapes", "c:extLst"});
    }
    std::string rid = AddRel(slides_[s].part, "chart", part);
    int id = FreeId(s);
    P n = xd::Fragment(Ns("<p:graphicFrame><p:nvGraphicFramePr><p:cNvPr/><p:cNvGraphicFramePr/><p:nvPr/></p:nvGraphicFramePr><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\">"
                          "<c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"/></a:graphicData></a:graphic></p:graphicFrame>"));
    Node* c = PropsOf(*n);
    c->Set("id", std::to_string(id));
    c->Set("name", "Chart " + std::to_string(id - 1));
    if (!alt.empty()) c->Set("descr", WideToUtf8(alt));
    if (ph) n->Way({"p:nvGraphicFramePr", "p:nvPr"})->Add(ph);
    n->Way({"a:graphic", "a:graphicData", "c:chart"})->Set("r:id", rid);
    n->kids.insert(n->kids.begin() + 1, MakeXfrm("p:xfrm", b));
    return AddNode(s, n, id, fill);
}
void Deck::SetAlt(int s, int i, const std::wstring& alt, bool decorative) {
    static const char* uri = "{C183D7F6-B498-43B3-948B-1728B52AA6E4}";
    Obj o = Objects(s)[i];
    Node* c = PropsOf(*EditObj(s, o.way));
    if (!c) return;
    if (alt.empty()) c->Del("descr"); else c->Set("descr", WideToUtf8(alt));
    if (Node* e = c->Kid("a:extLst")) {
        e->kids.erase(std::remove_if(e->kids.begin(), e->kids.end(), [&](const P& k) { return k->Attr("uri") == uri; }), e->kids.end());
        bool any = false;
        for (auto& k : e->kids) if (!k->name.empty()) any = true;
        if (!any) c->Drop("a:extLst");
    }
    if (decorative) c->Need("a:extLst")->Add(xd::Fragment(std::string("<a:ext uri=\"") + uri + "\"><adec:decorative xmlns:adec=\"http://schemas.microsoft.com/office/drawing/2017/decorative\" val=\"1\"/></a:ext>"));
}

int Deck::CopyObject(int from, int i, int to, std::wstring& err) { return CopyFrom(*this, from, Objects(from)[i].way, to, err); }
int Deck::CopyFrom(const Deck& deck, int from, const std::vector<int>& way, int to, std::wstring& err) {
    // It is read first: it can be in this deck, whose slide is about to change. An object of a newer kind is copied
    // with the wrapper that has a picture of it for old programs.
    const Node* src = deck.SlideDom(from);
    std::vector<const Node*> chain{src};
    for (int i : way) { if (!src || i >= (int)src->kids.size()) { err = L"The copied object is not there any more."; return -1; } src = src->kids[i].get(); chain.push_back(src); }
    size_t top = chain.size() - 1;
    if (top >= 2 && chain[top - 2]->Is("mc:AlternateContent")) top -= 2;
    P whole = xd::Clone(*chain[top]);
    // names whose meaning is declared further up in the file
    std::set<std::string> used;
    xd::Look(*whole, [&](const Node& k) {
        auto add = [&](const std::string& t) { size_t c = t.find(':'); if (c != std::string::npos && t.compare(0, 6, "xmlns:") != 0) used.insert(t.substr(0, c)); };
        add(k.name);
        for (auto& a : k.attrs) { add(a.first); if (a.first == "Requires") add(a.second + ":"); }
        return true;
    });
    for (auto& x : used) {
        if (x == "a" || x == "r" || x == "p" || x == "xml" || whole->Has("xmlns:" + x)) continue;
        for (size_t i = top; i-- > 0;) if (chain[i]->Has("xmlns:" + x)) { whole->attrs.push_back({"xmlns:" + x, std::string(chain[i]->Attr("xmlns:" + x))}); break; }
    }
    Node* n = whole.get();
    for (size_t i = top; i + 1 < chain.size(); ++i) n = n->kids[way[i]].get();
    std::string part = deck.slides_[from].part;
    bool same = SameFile(deck);
    Obj o;
    for (auto& x : deck.Objects(from)) if (x.way == way) o = x;
    Box b = deck.Place(from, o);
    auto rels = deck.Rels(part);
    std::map<std::string, std::string> ids, done;
    bool bad = false;
    std::function<std::string(const std::string&)> bring = [&](const std::string& p) -> std::string {  // a part out of the other deck
        if (done.count(p)) return done[p];
        size_t e = p.rfind('.'), d = e == std::string::npos ? p.size() : e;
        while (d > 0 && isdigit((unsigned char)p[d - 1])) --d;
        const std::string* data = deck.Data(p);
        if (!data) { bad = true; return p; }
        std::string name = FreeName(p.substr(0, d), e == std::string::npos ? "" : p.substr(e));
        done[p] = name;
        Put(name, std::string(*data));
        AddType(name, deck.TypeOf(p));
        if (const Node* r = deck.Dom(RelsName(p))) {
            P c = xd::Clone(*r);
            for (auto& x : deck.Rels(p)) if (!x.external) for (auto& k : c->kids) if (XmlUnescape(k->Attr("Id")) == x.id) k->Set("Target", ShortName(name, bring(x.target)));
            Put(RelsName(name), xd::Document(*c));
        }
        return name;
    };
    xd::Walk(*whole, [&](Node& k) {
        for (auto& a : k.attrs) {
            if (a.first.compare(0, 2, "r:") != 0 || a.second.empty()) continue;
            std::string id = XmlUnescape(a.second);
            if (!ids.count(id)) {
                const Rel* r = nullptr;
                for (auto& x : rels) if (x.id == id) r = &x;
                if (!r) continue;
                if (r->external) ids[id] = AddRel(slides_[to].part, r->type, r->target, true);
                else if (r->type == "slide") { if (same) ids[id] = AddRel(slides_[to].part, r->type, r->target); else { bad = true; continue; } }
                else if (r->type == "image" || r->type == "media" || r->type == "video" || r->type == "audio" || r->type == "hdphoto") ids[id] = AddRel(slides_[to].part, r->type, same && parts_.count(r->target) ? r->target : bring(r->target));
                else ids[id] = AddRel(slides_[to].part, r->type, bring(r->target));
            }
            a.second = XmlEscape(ids[id], true);
        }
        return true;
    });
    // SmartArt: PowerPoint's own drawing of it is made again
    if (bad) { err = L"This object uses something that cannot be copied into another presentation."; return -1; }
    int id = FreeId(to), first = id;
    std::map<int, int> num;
    xd::Walk(*whole, [&](Node& k) { if (k.Is("p:cNvPr") || k.Is("p14:cNvPr")) { int was = k.Int("id"); if (!num.count(was)) num[was] = id++; k.Set("id", std::to_string(num[was])); } return true; });
    xd::Walk(*whole, [&](Node& k) { if ((k.Is("a:stCxn") || k.Is("a:endCxn")) && num.count(k.Int("id"))) k.Set("id", std::to_string(num[k.Int("id")])); return true; });
    // It stays where it was; a second title or a placeholder that is taken already becomes an ordinary object.
    if (const Node* ph = PhOf(*n)) {
        bool taken = false;
        for (auto& x : Objects(to)) if (x.isPh && ((x.ph == PhType(*ph) && x.phIdx == ph->Attr("idx")) || (x.IsTitle() && Untitled(PhType(*ph))))) taken = true;
        if (!LayoutPart(to).empty() && !PlaceholderIn(LayoutPart(to), PhType(*ph), std::string(ph->Attr("idx")), true)) taken = true;
        if (taken) for (auto h : {"p:nvSpPr", "p:nvPicPr", "p:nvGraphicFramePr"}) if (Node* k = n->Way({h, "p:nvPr"})) k->Drop("p:ph");
    }
    if (n->Is("p:sp") && b.ok) {
        Node* p = n->Need("p:spPr");
        if (!p->Kid("a:xfrm")) p->kids.insert(p->kids.begin(), MakeXfrm("a:xfrm", b));
        if (!p->Kid("a:prstGeom") && !p->Kid("a:custGeom")) p->kids.insert(p->kids.begin() + 1, xd::Fragment("<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom>"));
    } else if (o.depth && b.ok) if (const Node* x = Xfrm(n)) { Node* y = const_cast<Node*>(x); for (auto& k : MakeXfrm("x", b)->kids) if (Node* old = y->Kid(k->name)) old->attrs = k->attrs; }
    return AddNode(to, whole, first, -1);
}

// ---------------------------------------------------------------- text bodies, notes
const Node* Deck::Body(const TextAt& a) const {
    if (a.slide < 0 || a.slide >= Count()) return nullptr;
    if (a.obj == kNotes) {
        const Node* d = Dom(NotesPart(a.slide));
        const Node* t = d ? d->Way({"p:cSld", "p:spTree"}) : nullptr;
        if (t) for (auto& k : t->kids) if (const Node* ph = k->name.empty() ? nullptr : PhOf(*k)) if (PhType(*ph) == "body") return k->Kid("p:txBody");
        return nullptr;
    }
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return nullptr;
    if (a.r < 0) return v[a.obj].kind == OB_TEXT ? v[a.obj].node->Kid("p:txBody") : nullptr;
    Table t = TableOf(v[a.obj]);
    if (a.r >= t.rows || a.c < 0 || a.c >= t.cols || !t.cells[a.r][a.c].node) return nullptr;
    return t.cells[a.r][a.c].node->Kid("a:txBody");
}
bool Deck::CanType(const TextAt& a) const {
    if (a.obj == kNotes) return true;
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return false;
    return a.r >= 0 ? v[a.obj].kind == OB_TABLE : v[a.obj].kind == OB_TEXT;
}
Node* Deck::EditBody(const TextAt& a) {
    if (a.obj == kNotes) {
        std::string p = NeedNotes(a.slide);
        if (p.empty()) return nullptr;
        for (auto& k : Edit(p)->Way({"p:cSld", "p:spTree"})->kids) if (const Node* ph = k->name.empty() ? nullptr : PhOf(*k)) if (PhType(*ph) == "body") return k->Need("p:txBody");
        return nullptr;
    }
    auto v = Objects(a.slide);
    if (a.obj < 0 || a.obj >= (int)v.size()) return nullptr;
    Obj o = v[a.obj];
    Node* tx = nullptr;
    if (a.r >= 0) {
        Table t = TableOf(o);
        if (a.r >= t.rows || a.c >= t.cols) return nullptr;
        const Node* cell = t.cells[a.r][a.c].node;
        const Node* tbl = o.node->Way({"a:graphic", "a:graphicData", "a:tbl"});
        int ri = -1, ci = -1;
        for (size_t i = 0; i < tbl->kids.size(); ++i) { int k = tbl->kids[i]->IndexOf(cell); if (k >= 0) { ri = (int)i; ci = k; } }
        if (ri < 0) return nullptr;
        Node* n = EditObj(a.slide, o.way)->Way({"a:graphic", "a:graphicData", "a:tbl"})->kids[ri]->kids[ci].get();
        tx = n->Need("a:txBody", {"a:txBody", "a:tcPr"});
    } else {
        if (o.kind != OB_TEXT) return nullptr;
        Node* n = EditObj(a.slide, o.way);
        tx = n->Need("p:txBody", {"p:nvSpPr", "p:spPr", "p:style", "p:txBody", "p:extLst"});
        // the picture of it for old programs would show the old text
        if (o.way.size() >= 3) {
            std::vector<int> up(o.way.begin(), o.way.end() - 2);
            Node* w = EditObj(a.slide, up);
            if (w && w->Is("mc:AlternateContent") && w->Kid("mc:Choice")) w->Drop("mc:Fallback");
        }
    }
    if (!tx->Kid("a:bodyPr")) tx->kids.insert(tx->kids.begin(), xd::Make("a:bodyPr"));
    if (!tx->Kid("a:lstStyle")) tx->Place(xd::Make("a:lstStyle"), {"a:bodyPr", "a:lstStyle", "a:p"});
    return tx;
}
std::string Deck::NotesPart(int s) const { for (auto& r : Rels(slides_[s].part)) if (r.type == "notesSlide") return r.target; return ""; }
std::string Deck::NeedNotes(int s) {
    std::string n = NotesPart(s);
    if (!n.empty() && Dom(n)) {
        if (Body({s, kNotes})) return n;
        Node* t = Edit(n)->Way({"p:cSld", "p:spTree"});
        if (!t) return "";
        for (auto& k : t->kids) if (const Node* ph = k->name.empty() ? nullptr : PhOf(*k)) if (PhType(*ph) == "body") return n;
        int max = 1;
        xd::Look(*Dom(n), [&](const Node& k) { if (k.Is("p:cNvPr")) max = std::max(max, k.Int("id")); return true; });
        t->Place(NewPlaceholder(*xd::Make("p:ph", {{"type", "body"}, {"idx", "1"}}), max + 1, "Notes Placeholder " + std::to_string(max)), {});
        return n;
    }
    std::string master;
    for (auto& r : Rels(pres_)) if (r.type == "notesMaster") master = r.target;
    if (master.empty()) {
        master = FreeName("ppt/notesMasters/notesMaster", ".xml");
        std::string theme = FreeName("ppt/theme/theme", ".xml");
        Put(theme, Ns(NewTheme("Notes")));
        AddType(theme, "application/vnd.openxmlformats-officedocument.theme+xml");
        Put(master, Ns(NewNotesMaster()));
        AddType(master, "application/vnd.openxmlformats-officedocument.presentationml.notesMaster+xml");
        AddRel(master, "theme", theme);
        std::string rid = AddRel(pres_, "notesMaster", master);
        P l = xd::Make("p:notesMasterIdLst");
        l->Add(xd::Make("p:notesMasterId", {{"r:id", rid}}));
        Node* p = Edit(pres_);
        p->Drop("p:notesMasterIdLst");
        p->Place(l, {"p:sldMasterIdLst", "p:notesMasterIdLst", "p:handoutMasterIdLst", "p:sldIdLst", "p:sldSz", "p:notesSz"});
    }
    n = FreeName("ppt/notesSlides/notesSlide", ".xml");
    Put(n, Ns(std::string("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n<p:notes ") + kSldNs + "><p:cSld><p:spTree><p:nvGrpSpPr><p:cNvPr id=\"1\" name=\"\"/><p:cNvGrpSpPr/><p:nvPr/></p:nvGrpSpPr><p:grpSpPr>"
              "<a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/><a:chOff x=\"0\" y=\"0\"/><a:chExt cx=\"0\" cy=\"0\"/></a:xfrm></p:grpSpPr>"
              "<p:sp><p:nvSpPr><p:cNvPr id=\"2\" name=\"Slide Image Placeholder 1\"/><p:cNvSpPr><a:spLocks noGrp=\"1\" noRot=\"1\" noChangeAspect=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"sldImg\"/></p:nvPr></p:nvSpPr><p:spPr/></p:sp>"
              "<p:sp><p:nvSpPr><p:cNvPr id=\"3\" name=\"Notes Placeholder 2\"/><p:cNvSpPr><a:spLocks noGrp=\"1\"/></p:cNvSpPr><p:nvPr><p:ph type=\"body\" idx=\"1\"/></p:nvPr></p:nvSpPr><p:spPr/><p:txBody><a:bodyPr/><a:lstStyle/>"
              "<a:p><a:endParaRPr lang=\"en-IN\"/></a:p></p:txBody></p:sp></p:spTree></p:cSld><p:clrMapOvr><a:masterClrMapping/></p:clrMapOvr></p:notes>"));
    AddType(n, "application/vnd.openxmlformats-officedocument.presentationml.notesSlide+xml");
    AddRel(n, "notesMaster", master);
    AddRel(n, "slide", slides_[s].part);
    AddRel(slides_[s].part, "notesSlide", n);
    return n;
}

// ---------------------------------------------------------------- tables
Table Deck::TableOf(const Obj& o) const {
    Table t;
    const Node* b = o.node->Way({"a:graphic", "a:graphicData", "a:tbl"});
    if (!b) return t;
    if (const Node* p = b->Kid("a:tblPr")) t.head = p->On("firstRow");
    if (const Node* g = b->Kid("a:tblGrid")) for (auto& c : g->kids) if (c->Is("a:gridCol")) { ++t.cols; t.width.push_back(c->Num("w")); }
    for (auto& r : b->kids) if (r->Is("a:tr")) { int n = 0; for (auto& c : r->kids) if (c->Is("a:tc")) ++n; t.cols = std::max(t.cols, n); }
    t.width.resize(t.cols, 914400);
    for (auto& r : b->kids) {
        if (!r->Is("a:tr")) continue;
        std::vector<Cell> row(t.cols);
        int c = 0;
        for (auto& k : r->kids) if (k->Is("a:tc")) {
            Cell& x = row[c];
            x.node = k.get();
            x.r = t.rows;
            x.c = c;
            x.span = std::max(1, std::min(t.cols - c, k->Int("gridSpan", 1)));
            x.down = std::max(1, k->Int("rowSpan", 1));
            x.merged = k->On("hMerge") || k->On("vMerge");
            ++c;
        }
        t.cells.push_back(row);
        t.height.push_back(r->Num("h"));
        ++t.rows;
    }
    for (int r = 0; r < t.rows; ++r) for (int c = 0; c < t.cols; ++c) {
        Cell& x = t.cells[r][c];
        if (x.merged) continue;
        x.down = std::min(x.down, t.rows - r);
        for (int i = r; i < r + x.down; ++i) for (int k = c; k < c + x.span; ++k) if ((i != r || k != c) && t.cells[i][k].merged) { t.cells[i][k].r = r; t.cells[i][k].c = c; }
    }
    return t;
}
static P EmptyCopy(const Node& tc) {  // the look of the cell, without its text
    P n = xd::Clone(tc);
    for (auto a : {"gridSpan", "rowSpan", "hMerge", "vMerge", "id"}) n->Del(a);
    if (Node* t = n->Kid("a:txBody")) {
        P first;
        for (auto& k : t->kids) if (k->Is("a:p") && !first) first = k;
        P p = xd::Make("a:p");
        if (first) {
            if (Node* q = first->Kid("a:pPr")) p->Add(xd::Clone(*q));
            Node* r = first->Way({"a:r", "a:rPr"});
            if (!r) r = first->Kid("a:endParaRPr");
            if (r) { P e = xd::Clone(*r); e->name = "a:endParaRPr"; e->DropAll({"a:hlinkClick", "a:hlinkMouseOver"}); p->Add(e); }
        }
        t->Drop("a:p");
        t->Add(p);
    }
    return n;
}
std::wstring Deck::TableInsert(int s, int i, bool row, int at) {
    Obj o = Objects(s)[i];
    Table t = TableOf(o);
    if (row ? t.rows >= 200 : t.cols >= 60) return row ? L"The table has too many rows." : L"The table has too many columns.";
    for (int r = 0; r < t.rows; ++r) for (int c = 0; c < t.cols; ++c) {
        const Cell& x = t.cells[r][c];
        if (!x.merged && (row ? r < at && r + x.down > at : c < at && c + x.span > at)) return L"A merged cell goes across that place. Choose another row or column.";
    }
    Node* b = EditObj(s, o.way)->Way({"a:graphic", "a:graphicData", "a:tbl"});
    if (row) {
        int from = std::min(at, t.rows - 1), n = 0;
        if (at > 0 && !(at == 1 && t.head)) from = at - 1;  // like the row above, but not like the headings
        P tr;
        for (auto& k : b->kids) if (k->Is("a:tr") && n++ == from) { tr = xd::Make("a:tr", {{"h", std::string(k->Attr("h"))}}); for (auto& c : k->kids) if (c->Is("a:tc")) tr->Add(EmptyCopy(*c)); }
        n = 0;
        size_t place = 0;
        for (size_t k = 0; k < b->kids.size(); ++k) if (b->kids[k]->Is("a:tr")) { if (n < at) place = k + 1; else if (n == at) place = k; ++n; }
        b->kids.insert(b->kids.begin() + place, tr);
    } else {
        double all = 0, one = t.width[std::min(at, t.cols - 1)];
        for (double w : t.width) all += w;
        double f = all > 0 ? all / (all + one) : 1;
        int n = 0;
        Node* g = b->Kid("a:tblGrid");
        size_t place = 0;
        for (size_t k = 0; k < g->kids.size(); ++k) if (g->kids[k]->Is("a:gridCol")) { g->kids[k]->Set("w", Num(std::floor(g->kids[k]->Num("w") * f))); if (n < at) place = k + 1; ++n; }
        g->kids.insert(g->kids.begin() + place, xd::Make("a:gridCol", {{"w", Num(std::floor(one * f))}}));
        for (auto& r : b->kids) if (r->Is("a:tr")) {
            n = 0;
            place = 0;
            P like;
            for (size_t k = 0; k < r->kids.size(); ++k) if (r->kids[k]->Is("a:tc")) { if (n < at) place = k + 1; if (n == std::max(0, at - 1) || !like) like = r->kids[k]; ++n; }
            r->kids.insert(r->kids.begin() + place, like ? EmptyCopy(*like) : NewCell());
        }
    }
    if (row) {
        Node* n = EditObj(s, o.way);
        if (Node* e = n->Way({"p:xfrm", "a:ext"})) { double h = 0; for (auto& k : b->kids) if (k->Is("a:tr")) h += k->Num("h"); e->Set("cy", Num(h)); }
    }
    return L"";
}
std::wstring Deck::TableDelete(int s, int i, bool row, int at) {
    Obj o = Objects(s)[i];
    Table t = TableOf(o);
    if (row ? t.rows < 2 : t.cols < 2) return row ? L"This is the only row. Delete the table in the list of objects." : L"This is the only column. Delete the table in the list of objects.";
    for (int r = 0; r < t.rows; ++r) for (int c = 0; c < t.cols; ++c) {
        const Cell& x = t.cells[r][c];
        if (!x.merged && (row ? x.down > 1 && r <= at && r + x.down > at : x.span > 1 && c <= at && c + x.span > at)) return L"A merged cell goes across it, so it cannot be deleted here.";
    }
    Node* b = EditObj(s, o.way)->Way({"a:graphic", "a:graphicData", "a:tbl"});
    int n = 0;
    if (row) { for (size_t k = 0; k < b->kids.size(); ++k) if (b->kids[k]->Is("a:tr") && n++ == at) { b->kids.erase(b->kids.begin() + k); break; } }
    else {
        Node* g = b->Kid("a:tblGrid");
        for (size_t k = 0; k < g->kids.size(); ++k) if (g->kids[k]->Is("a:gridCol") && n++ == at) { g->kids.erase(g->kids.begin() + k); break; }
        for (auto& r : b->kids) if (r->Is("a:tr")) { n = 0; for (size_t k = 0; k < r->kids.size(); ++k) if (r->kids[k]->Is("a:tc") && n++ == at) { r->kids.erase(r->kids.begin() + k); break; } }
    }
    if (Node* e = EditObj(s, o.way)->Way({"p:xfrm", "a:ext"})) {
        double w = 0, h = 0;
        for (auto& k : b->kids) if (k->Is("a:tr")) h += k->Num("h");
        for (auto& k : b->Kid("a:tblGrid")->kids) w += k->Num("w");
        e->Set("cx", Num(w));
        e->Set("cy", Num(h));
    }
    return L"";
}
void Deck::TableHead(int s, int i, bool on) {
    Node* p = EditObj(s, Objects(s)[i].way)->Way({"a:graphic", "a:graphicData", "a:tbl"})->Need("a:tblPr", {"a:tblPr", "a:tblGrid", "a:tr"});
    if (on) p->Set("firstRow", "1"); else p->Del("firstRow");
}

// ---------------------------------------------------------------- colours, fonts
const Scheme kSchemes[] = {
    {L"White with blue", "000000", "FFFFFF", "1F3864", "E7EEF8", {"2F5597", "C55A11", "548235", "BF9000", "7030A0", "008080"}, false},
    {L"White with green", "000000", "FFFFFF", "1E4620", "E8F3E8", {"2E7D32", "C55A11", "00695C", "9E7B00", "5D4037", "1565C0"}, false},
    {L"Cream with brown", "2B1D0E", "FFF8E7", "5D3A1A", "F1E3C6", {"8B4513", "2E7D32", "B8860B", "A52A2A", "1F4E79", "6A3D9A"}, false},
    {L"Dark blue with white text", "0B1F3F", "FFFFFF", "14305C", "DCE6F5", {"5B9BD5", "FFC000", "92D050", "FF7C80", "B4A7D6", "4DD0E1"}, true},
    {L"Black with yellow, strongest contrast", "000000", "FFFF00", "1A1A1A", "FFFFFF", {"00FFFF", "FFFF00", "00FF00", "FF9900", "FF99FF", "FFFFFF"}, true}};
const int kSchemeCount = 5;

std::wstring Deck::SetScheme(int s, const Scheme& c) {
    std::string t = Theme(s), m = MasterPart(s);
    if (!Dom(t) || !Dom(m)) return L"The presentation has no theme that can be changed.";
    Node* e = Edit(t)->Need("a:themeElements", {"a:themeElements", "a:objectDefaults"});
    P n = xd::Make("a:clrScheme", {{"name", "Accessible Office"}});
    auto add = [&](const std::string& k, const char* v) { P x = xd::Make("a:" + k); x->Add(xd::Make("a:srgbClr", {{"val", v}})); n->Add(x); };
    add("dk1", c.dk1);
    add("lt1", c.lt1);
    add("dk2", c.dk2);
    add("lt2", c.lt2);
    for (int i = 0; i < 6; ++i) add("accent" + std::to_string(i + 1), c.accent[i]);
    add("hlink", c.dark ? "9CC3F0" : "0563C1");
    add("folHlink", c.dark ? "D0B3E8" : "954F72");
    e->Drop("a:clrScheme");
    e->kids.insert(e->kids.begin(), n);
    if (Node* map = Edit(m)->Kid("p:clrMap")) {
        map->Set("bg1", c.dark ? "dk1" : "lt1");
        map->Set("tx1", c.dark ? "lt1" : "dk1");
        map->Set("bg2", c.dark ? "dk2" : "lt2");
        map->Set("tx2", c.dark ? "lt2" : "dk2");
    }
    return L"";
}
std::wstring Deck::SetBackground(int s, const std::string& rgb) {
    Node* c = Edit(slides_[s].part)->Kid("p:cSld");
    c->Drop("p:bg");
    if (!rgb.empty()) c->kids.insert(c->kids.begin(), xd::Fragment("<p:bg><p:bgPr><a:solidFill><a:srgbClr val=\"" + rgb + "\"/></a:solidFill><a:effectLst/></p:bgPr></p:bg>"));
    return L"";
}
static const char* kFeet[3] = {"dt", "ftr", "sldNum"};
Deck::Feet Deck::FeetOf(int s) const {
    Feet f;
    for (auto& o : Objects(s)) {
        if (o.ph == "sldNum") f.number = true;
        if (o.ph == "dt") f.date = true;
        if (o.ph == "ftr") f.text = PlainText(o.node->Kid("p:txBody"));
    }
    return f;
}
std::wstring Deck::SetFeet(int s, const Feet& f) {
    bool want[3] = {f.date, !f.text.empty(), f.number};
    Feet was = FeetOf(s);
    for (int i = 0; i < 3; ++i) {
        bool there = i == 0 ? was.date : i == 1 ? !was.text.empty() : was.number;
        if (there && want[i] && (i != 1 || was.text == f.text)) continue;
        for (bool again = true; again;) {  // an empty one too
            again = false;
            auto v = Objects(s);
            for (size_t k = 0; k < v.size() && !again; ++k) if (v[k].ph == kFeet[i]) { std::wstring no = DeleteObject(s, (int)k); if (!no.empty()) return no; again = true; }
        }
        if (!want[i]) continue;
        const Node* l = Dom(LayoutPart(s));
        const Node* tree = l ? l->Way({"p:cSld", "p:spTree"}) : nullptr;
        const Node* at = nullptr;
        if (tree) for (auto& k : tree->kids) if (const Node* ph = k->name.empty() ? nullptr : PhOf(*k)) if (PhType(*ph) == kFeet[i]) at = ph;
        P own = xd::Make("p:ph", {{"type", kFeet[i]}, {"sz", "quarter"}, {"idx", std::to_string(10 + i)}});
        static const char* names[3] = {"Date Placeholder ", "Footer Placeholder ", "Slide Number Placeholder "};
        int id = FreeId(s);
        P n = NewPlaceholder(at ? *at : *own, id, names[i] + std::to_string(id - 1));
        if (!at && !PlaceholderIn(MasterPart(s), kFeet[i], "", false)) {  // the design has no place for it
            double w, h;
            Size(w, h);
            Box b;
            b.x = w * (i == 0 ? 0.07 : i == 1 ? 0.33 : 0.7);
            b.y = h * 0.927;
            b.w = w * (i == 1 ? 0.34 : 0.23);
            b.h = h * 0.053;
            n->Kid("p:spPr")->Add(MakeXfrm("a:xfrm", b));
        }
        std::string in;
        if (i == 0) {
            SYSTEMTIME t;
            GetLocalTime(&t);
            char d[24];
            snprintf(d, sizeof d, "%02d-%02d-%04d", t.wDay, t.wMonth, t.wYear);
            in = std::string("<a:fld id=\"{5BCAD085-E8A6-4845-BD4E-CB4CCA059FC4}\" type=\"datetime1\"><a:rPr lang=\"en-IN\"/><a:t>") + d + "</a:t></a:fld>";
        } else if (i == 1) in = "<a:r><a:rPr lang=\"en-IN\"/><a:t>" + XmlEscape(WideToUtf8(f.text)) + "</a:t></a:r>";
        else in = "<a:fld id=\"{B6F15528-21DE-4FAA-801E-634DDDAF4B2B}\" type=\"slidenum\"><a:rPr lang=\"en-IN\"/><a:t>" + std::to_string(s + 1) + "</a:t></a:fld>";
        Node* tx = n->Kid("p:txBody");
        tx->Drop("a:p");
        tx->Add(xd::Fragment("<a:p>" + in + "<a:endParaRPr lang=\"en-IN\"/></a:p>"));
        Tree(s)->Add(n);
    }
    Renumber();
    return L"";
}
void Deck::Renumber() {
    const Node* p = Dom(pres_);
    int first = p && p->Has("firstSlideNum") ? p->Int("firstSlideNum") : 1;
    for (int s = 0; s < Count(); ++s) for (auto& o : Objects(s)) {
        if (o.ph != "sldNum" || o.depth) continue;
        std::string now = std::to_string(first + s);
        const Node* f = nullptr;
        if (const Node* b = o.node->Kid("p:txBody")) for (auto& k : b->kids) if (const Node* x = k->Is("a:p") ? k->Kid("a:fld") : nullptr) if (x->Attr("type") == "slidenum") f = x;
        const Node* t = f ? f->Kid("a:t") : nullptr;
        if (!t || t->Text() == now) continue;
        Node* b = EditObj(s, o.way)->Kid("p:txBody");
        for (auto& k : b->kids) if (Node* x = k->Is("a:p") ? k->Kid("a:fld") : nullptr) if (x->Attr("type") == "slidenum") { x->Drop("a:t"); x->Add(xd::Fragment("<a:t>" + now + "</a:t>")); }
    }
}
static const std::vector<std::string> kFills = {"a:noFill", "a:solidFill", "a:gradFill", "a:blipFill", "a:pattFill", "a:grpFill"};
std::wstring Deck::SetFill(int s, int i, const std::string& rgb) {
    Obj o = Objects(s)[i];
    if (o.kind != OB_TEXT || !o.node->Is("p:sp")) return L"Only a shape or a text box has a color of its own.";
    Node* p = EditObj(s, o.way)->Need("p:spPr");
    for (auto& f : kFills) p->Drop(f);
    size_t at = 0;
    for (size_t k = 0; k < p->kids.size(); ++k) if (p->kids[k]->Is("a:xfrm") || p->kids[k]->Is("a:custGeom") || p->kids[k]->Is("a:prstGeom")) at = k + 1;
    p->kids.insert(p->kids.begin() + at, xd::Fragment(rgb.empty() ? "<a:noFill/>" : "<a:solidFill><a:srgbClr val=\"" + rgb + "\"/></a:solidFill>"));
    return L"";
}
std::string Deck::FillOf(int s, const Obj& o) const {
    const Node* p = o.node->Kid("p:spPr");
    if (p) { if (const Node* f = p->Kid("a:solidFill")) return Color(s, f, ""); if (p->Kid("a:noFill")) return ""; for (auto& f : kFills) if (p->Kid(f)) return "?"; }
    const Node* r = o.node->Way({"p:style", "a:fillRef"});
    return r && r->Int("idx") > 0 ? Color(s, r, "") : "";
}
std::string Deck::MapColor(int s, const std::string& name) const {
    if (name != "bg1" && name != "bg2" && name != "tx1" && name != "tx2") return name;
    for (const Node* d : {SlideDom(s), Dom(LayoutPart(s))}) if (d) if (const Node* o = d->Way({"p:clrMapOvr", "a:overrideClrMapping"})) if (o->Has(name)) return std::string(o->Attr(name));
    const Node* m = Dom(MasterPart(s));
    const Node* k = m ? m->Kid("p:clrMap") : nullptr;
    if (k && k->Has(name)) return std::string(k->Attr(name));
    return name == "bg1" ? "lt1" : name == "bg2" ? "lt2" : name == "tx1" ? "dk1" : "dk2";
}
std::string Deck::SchemeColor(int s, const std::string& name) const {
    std::string n = MapColor(s, name);
    const Node* t = Dom(Theme(s));
    const Node* c = t ? t->Way({"a:themeElements", "a:clrScheme"}) : nullptr;
    const Node* k = c ? c->Kid("a:" + n) : nullptr;
    if (k) {
        if (const Node* v = k->Kid("a:srgbClr")) return std::string(v->Attr("val"));
        if (const Node* v = k->Kid("a:sysClr")) return v->Has("lastClr") ? std::string(v->Attr("lastClr")) : v->Attr("val") == "window" ? "FFFFFF" : "000000";
    }
    return n == "lt1" || n == "lt2" ? "FFFFFF" : n.compare(0, 6, "accent") == 0 ? "4472C4" : "000000";
}
std::string Deck::Color(int s, const Node* f, std::string def, double* alpha) const {
    if (!f) return def;
    const Node* k = nullptr;
    for (auto& x : f->kids) if (x->Is("a:srgbClr") || x->Is("a:schemeClr") || x->Is("a:sysClr") || x->Is("a:prstClr") || x->Is("a:scrgbClr") || x->Is("a:hslClr")) k = x.get();
    if (!k) return def;
    std::string c = def, v(k->Attr("val"));
    if (k->Is("a:srgbClr")) c = v;
    else if (k->Is("a:schemeClr")) { if (v == "phClr") c = def; else c = SchemeColor(s, v); }
    else if (k->Is("a:sysClr")) c = k->Has("lastClr") ? std::string(k->Attr("lastClr")) : v == "window" ? "FFFFFF" : "000000";
    else if (k->Is("a:prstClr")) {
        static const struct { const char *n, *c; } p[] = {{"black", "000000"}, {"white", "FFFFFF"}, {"red", "FF0000"}, {"green", "008000"}, {"blue", "0000FF"}, {"yellow", "FFFF00"}, {"gray", "808080"}, {"grey", "808080"}, {"orange", "FFA500"}, {"purple", "800080"}};
        for (auto& x : p) if (v == x.n) c = x.c;
    } else if (k->Is("a:scrgbClr")) {
        char b[8];
        auto one = [&](const char* n) { return (int)std::lround(255 * std::pow(std::max(0.0, std::min(1.0, k->Num(n) / 100000)), 1 / 2.2)); };
        snprintf(b, 8, "%02X%02X%02X", one("r"), one("g"), one("b"));
        c = b;
    }
    if (c.size() != 6) c = "000000";
    double r = strtol(c.substr(0, 2).c_str(), nullptr, 16) / 255.0, g = strtol(c.substr(2, 2).c_str(), nullptr, 16) / 255.0, b = strtol(c.substr(4, 2).c_str(), nullptr, 16) / 255.0;
    for (auto& m : k->kids) {
        if (m->name.empty()) continue;
        double q = m->Num("val") / 100000;
        if (m->Is("a:alpha")) { if (alpha) *alpha = std::max(0.0, std::min(1.0, q)); continue; }
        if (m->Is("a:tint")) { r = 1 - (1 - r) * q; g = 1 - (1 - g) * q; b = 1 - (1 - b) * q; continue; }
        if (m->Is("a:shade")) { r *= q; g *= q; b *= q; continue; }
        if (!m->Is("a:lumMod") && !m->Is("a:lumOff") && !m->Is("a:satMod")) continue;
        double hi = std::max({r, g, b}), lo = std::min({r, g, b}), l = (hi + lo) / 2, d = hi - lo, h = 0, st = 0;
        if (d > 1e-9) {
            st = l > 0.5 ? d / (2 - hi - lo) : d / (hi + lo);
            h = hi == r ? (g - b) / d + (g < b ? 6 : 0) : hi == g ? (b - r) / d + 2 : (r - g) / d + 4;
            h /= 6;
        }
        if (m->Is("a:lumMod")) l *= q; else if (m->Is("a:lumOff")) l += q; else st *= q;
        l = std::max(0.0, std::min(1.0, l));
        st = std::max(0.0, std::min(1.0, st));
        double y = l < 0.5 ? l * (1 + st) : l + st - l * st, x = 2 * l - y;
        auto hue = [&](double t) { if (t < 0) t += 1; if (t > 1) t -= 1; return t < 1 / 6.0 ? x + (y - x) * 6 * t : t < 0.5 ? y : t < 2 / 3.0 ? x + (y - x) * (2 / 3.0 - t) * 6 : x; };
        r = hue(h + 1 / 3.0);
        g = hue(h);
        b = hue(h - 1 / 3.0);
    }
    char o[8];
    auto byte = [](double v) { return (int)std::lround(255 * std::max(0.0, std::min(1.0, v))); };
    snprintf(o, 8, "%02X%02X%02X", byte(r), byte(g), byte(b));
    return o;
}
std::wstring Deck::ThemeFont(int s, const std::string& name) const {
    if (name.empty() || name[0] != '+') return Utf8ToWide(name);
    const Node* t = Dom(Theme(s));
    const Node* f = t ? t->Way({"a:themeElements", "a:fontScheme", name.compare(0, 3, "+mj") == 0 ? "a:majorFont" : "a:minorFont", "a:latin"}) : nullptr;
    std::wstring w = f ? Utf8ToWide(XmlUnescape(f->Attr("typeface"))) : L"";
    return w.empty() ? L"Calibri" : w;
}

// ---------------------------------------------------------------- the size of a picture, from its bytes
static bool SizeAndTurn(const std::string& d, std::string& ext, int& w, int& h, int& turn) {
    turn = 1;
    auto u = [&](size_t i) { return i < d.size() ? (unsigned)(unsigned char)d[i] : 0u; };
    auto be = [&](size_t i) { return (int)(u(i) << 24 | u(i + 1) << 16 | u(i + 2) << 8 | u(i + 3)); };
    auto le = [&](size_t i, int n) { unsigned v = 0; for (int k = n; k-- > 0;) v = v << 8 | u(i + k); return (int)v; };
    w = h = 0;
    if (d.compare(0, 8, "\x89PNG\r\n\x1A\n") == 0) { ext = "png"; w = be(16); h = be(20); }
    else if (d.compare(0, 4, "GIF8") == 0) { ext = "gif"; w = le(6, 2); h = le(8, 2); }
    else if (d.compare(0, 2, "BM") == 0) { ext = "bmp"; w = le(18, 4); h = std::abs(le(22, 4)); }
    else if (u(0) == 0xFF && u(1) == 0xD8) {
        ext = "jpg";
        for (size_t p = 2; p + 9 < d.size();) {
            if (u(p) != 0xFF) { ++p; continue; }
            unsigned m = u(p + 1);
            if (m == 0xFF) { ++p; continue; }
            if (m == 0xD8 || m == 0x01 || (m >= 0xD0 && m <= 0xD7)) { p += 2; continue; }
            if (m == 0xDA) break;
            size_t n = u(p + 2) << 8 | u(p + 3);
            if (m == 0xE1 && d.compare(p + 4, 4, "Exif") == 0) {  // a photo that was taken on its side
                size_t t = p + 10;
                bool big = u(t) == 'M';
                auto r2 = [&](size_t i) { return big ? u(i) << 8 | u(i + 1) : u(i + 1) << 8 | u(i); };
                auto r4 = [&](size_t i) { return big ? r2(i) << 16 | r2(i + 2) : r2(i + 2) << 16 | r2(i); };
                size_t f = t + r4(t + 4);
                unsigned k = r2(f);
                for (unsigned i = 0; i < k && i < 100; ++i) if (r2(f + 2 + 12 * i) == 0x0112) turn = r2(f + 2 + 12 * i + 8);
            }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) { h = u(p + 5) << 8 | u(p + 6); w = u(p + 7) << 8 | u(p + 8); break; }
            p += 2 + n;
        }
    } else if (d.compare(0, 4, std::string("II*\0", 4)) == 0 || d.compare(0, 4, std::string("MM\0*", 4)) == 0) {
        ext = "tif";
        bool big = d[0] == 'M';
        auto r2 = [&](size_t i) { return big ? u(i) << 8 | u(i + 1) : u(i + 1) << 8 | u(i); };
        auto r4 = [&](size_t i) { return big ? r2(i) << 16 | r2(i + 2) : r2(i + 2) << 16 | r2(i); };
        size_t f = r4(4);
        unsigned n = r2(f);
        for (unsigned i = 0; i < n && i < 200; ++i) {
            size_t e = f + 2 + 12 * i;
            int v = (int)(r2(e + 2) == 3 ? r2(e + 8) : r4(e + 8));
            if (r2(e) == 256) w = v;
            if (r2(e) == 257) h = v;
        }
    }
    return w > 0 && h > 0;
}
bool PictureSize(const std::string& d, std::string& ext, int& w, int& h) { int t; return SizeAndTurn(d, ext, w, h, t); }

std::wstring Deck::Check() const {
    std::wstring o;
    auto wrong = [&](const std::string& t) { if (o.size() < 1500) o += Utf8ToWide(t) + L"; "; };
    std::set<std::string, NoCase> in = Reachable();
    for (auto& n : in) {
        if (Ends(n, ".rels")) continue;
        std::set<std::string> ids;
        for (auto& r : Rels(n)) { if (!r.external && !parts_.count(r.target)) wrong(n + " points to " + r.target + " which is not there"); if (!ids.insert(r.id).second) wrong(n + " has " + r.id + " twice"); }
        if (TypeOf(n).empty()) wrong(n + " has no content type");
    }
    std::set<std::string> seen;
    for (int s = 0; s < Count(); ++s) {
        const std::string& p = slides_[s].part;
        if (!seen.insert(slides_[s].id).second) wrong("slide id " + slides_[s].id + " twice");
        std::set<std::string> ids;
        for (auto& r : Rels(p)) ids.insert(r.id);
        std::set<int> nums;
        const Node* d = SlideDom(s);
        if (!d) { wrong(p + " is not readable"); continue; }
        xd::Look(*d, [&](const Node& n) {
            if (n.Is("mc:Fallback")) return false;
            for (auto& a : n.attrs) if (a.first.compare(0, 2, "r:") == 0 && !a.second.empty() && !ids.count(XmlUnescape(a.second))) wrong(p + " uses " + a.second + " which it does not have");
            if (n.Is("p:cNvPr") && !nums.insert(n.Int("id")).second) wrong(p + " has the object number " + std::string(n.Attr("id")) + " twice");
            return true;
        });
        if (LayoutPart(s).empty()) wrong(p + " has no layout");
        if (const Node* t = d->Kid("p:timing")) xd::Look(*t, [&](const Node& n) { if (n.Is("p:spTgt") && !nums.count(n.Int("spid"))) wrong(p + " has an effect of an object that is gone"); return true; });
    }
    if (const Node* l = Sections(Dom(pres_))) {
        std::set<std::string> ids;
        for (auto& k : l->kids) if (const Node* i = k->Kid("p14:sldIdLst")) for (auto& x : i->kids) if (!x->name.empty()) { std::string id(x->Attr("id")); if (!seen.count(id)) wrong("a section has the slide " + id + " that is gone"); if (!ids.insert(id).second) wrong("slide " + id + " is in the sections twice"); }
        if (ids.size() != seen.size()) wrong("a slide is in no section");
    }
    return o;
}

}  // namespace pp
