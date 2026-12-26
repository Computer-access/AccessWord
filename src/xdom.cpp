#include "xdom.h"

#include <algorithm>
#include <cstdlib>

#include "xml.h"

namespace xd {

std::string_view Node::Attr(std::string_view n) const {
    for (auto& a : attrs) if (a.first == n) return a.second;
    return {};
}
bool Node::Has(std::string_view n) const {
    for (auto& a : attrs) if (a.first == n) return true;
    return false;
}
void Node::Set(const std::string& n, const std::string& v) {
    std::string e = XmlEscape(v, true);
    for (size_t p; (p = e.find_first_of("\r\n\t")) != std::string::npos;) e.replace(p, 1, e[p] == '\t' ? "&#9;" : e[p] == '\n' ? "&#10;" : "&#13;");
    for (auto& a : attrs) if (a.first == n) { a.second = e; return; }
    attrs.push_back({n, e});
}
void Node::Del(std::string_view n) {
    attrs.erase(std::remove_if(attrs.begin(), attrs.end(), [&](auto& a) { return a.first == n; }), attrs.end());
}
int Node::Int(std::string_view n, int def) const {
    double d = Num(n, def);
    return d > 2147483000.0 ? 2147483000 : d < -2147483000.0 ? -2147483000 : (int)d;
}
double Node::Num(std::string_view n, double def) const {
    std::string s(Attr(n));
    if (s.empty()) return def;
    char* e = nullptr;
    double d = strtod(s.c_str(), &e);
    if (e == s.c_str() || d != d) return def;
    return !s.empty() && s.back() == '%' ? d * 1000 : d;  // "50%" is written 50000 in the other form
}
bool Node::On(std::string_view n, bool def) const {
    std::string_view v = Attr(n);
    return v.empty() ? def : v == "1" || v == "true" || v == "on";
}

Node* Node::Kid(std::string_view n) const {
    for (auto& k : kids) if (k->name == n) return k.get();
    return nullptr;
}
Node* Node::Way(std::initializer_list<const char*> names) const {
    const Node* at = this;
    for (auto n : names) if (!(at = at->Kid(n))) return nullptr;
    return const_cast<Node*>(at);
}
int Node::IndexOf(const Node* k) const {
    for (size_t i = 0; i < kids.size(); ++i) if (kids[i].get() == k) return (int)i;
    return -1;
}
void Node::Drop(std::string_view n) {
    kids.erase(std::remove_if(kids.begin(), kids.end(), [&](const P& k) { return k->name == n; }), kids.end());
}
void Node::DropAll(std::initializer_list<const char*> names) { for (auto n : names) Drop(n); }

Node* Node::Place(P k, std::initializer_list<const char*> order) {
    size_t at = kids.size();
    auto rank = [&](const std::string& n) { int i = 0; for (auto o : order) { if (n == o) return i; ++i; } return n == "a:extLst" || n == "p:extLst" ? 999 : -1; };
    int r = rank(k->name);
    if (r >= 0) for (size_t i = 0; i < kids.size(); ++i) if (rank(kids[i]->name) > r) { at = i; break; }
    kids.insert(kids.begin() + at, k);
    return k.get();
}
Node* Node::Need(const std::string& n, std::initializer_list<const char*> order) {
    if (Node* k = Kid(n)) return k;
    return Place(Make(n), order);
}
std::string Node::Text() const {
    if (name.empty()) return XmlUnescape(text);
    std::string s;
    for (auto& k : kids) s += k->Text();
    return s;
}
void Node::SetText(const std::string& utf8) {
    kids.clear();
    if (utf8.empty()) return;
    auto t = std::make_shared<Node>();
    t->text = XmlEscape(utf8);
    kids.push_back(t);
}

P Make(const std::string& name, std::initializer_list<std::pair<const char*, std::string>> attrs) {
    auto n = std::make_shared<Node>();
    n->name = name;
    for (auto& a : attrs) n->Set(a.first, a.second);
    return n;
}

P Parse(const std::string& xml) {
    XmlReader r(xml);
    XTok t;
    P root;
    std::vector<Node*> up;
    while (r.Next(t)) {
        if (t.type == XTok::START) {
            if (t.name.empty() || up.size() > 400) return nullptr;
            auto n = std::make_shared<Node>();
            n->name = std::string(t.name);
            for (auto& a : t.attrs) {
                std::string v(a.value);
                for (size_t p = 0; (p = v.find('"', p)) != std::string::npos; p += 6) v.replace(p, 1, "&quot;");
                n->attrs.push_back({std::string(a.name), v});
            }
            if (up.empty()) { if (root) return nullptr; root = n; }
            else up.back()->kids.push_back(n);
            if (!t.selfClose) up.push_back(n.get());
        } else if (t.type == XTok::END) {
            if (up.empty() || up.back()->name != t.name) return nullptr;
            up.pop_back();
        } else if (t.type == XTok::TEXT && !up.empty()) {
            auto n = std::make_shared<Node>();
            bool raw = xml.compare(t.begin, 9, "<![CDATA[") == 0;
            n->text = raw ? XmlEscape(std::string(t.text)) : std::string(t.text);
            up.back()->kids.push_back(n);
        }
    }
    return up.empty() ? root : nullptr;
}
P Fragment(const std::string& xml) { return Parse(xml); }

P Clone(const Node& n) {
    auto c = std::make_shared<Node>();
    c->name = n.name;
    c->attrs = n.attrs;
    c->text = n.text;
    c->kids.reserve(n.kids.size());
    for (auto& k : n.kids) c->kids.push_back(Clone(*k));
    return c;
}

void Write(const Node& n, std::string& out) {
    if (n.name.empty()) { out += n.text; return; }
    out += '<';
    out += n.name;
    for (auto& a : n.attrs) { out += ' '; out += a.first; out += "=\""; out += a.second; out += '"'; }
    if (n.kids.empty()) { out += "/>"; return; }
    out += '>';
    for (auto& k : n.kids) Write(*k, out);
    out += "</";
    out += n.name;
    out += '>';
}
std::string Document(const Node& root) {
    std::string o = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
    Write(root, o);
    return o;
}

}  // namespace xd
