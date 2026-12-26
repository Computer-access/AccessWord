// A small XML tree for the parts of a presentation that are changed. Everything in the part stays in
// the tree, also what Access Slides does not know, and is written back with it.
#pragma once
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace xd {

struct Node;
typedef std::shared_ptr<Node> P;

struct Node {
    std::string name;                                        // "p:sp"; "" for text
    std::vector<std::pair<std::string, std::string>> attrs;  // values still escaped
    std::string text;                                        // of a text node, still escaped
    std::vector<P> kids;

    bool Is(std::string_view n) const { return name == n; }
    std::string_view Attr(std::string_view n) const;
    bool Has(std::string_view n) const;
    void Set(const std::string& n, const std::string& v);    // v is not escaped yet
    void Del(std::string_view n);
    int Int(std::string_view n, int def = 0) const;
    double Num(std::string_view n, double def = 0) const;
    bool On(std::string_view n, bool def = false) const;     // "1", "true", "on"

    Node* Kid(std::string_view n) const;                     // first child with this name
    Node* Way(std::initializer_list<const char*> names) const;  // child of a child ...
    int IndexOf(const Node* k) const;
    void Drop(std::string_view n);                           // all children with this name
    void DropAll(std::initializer_list<const char*> names);
    Node* Add(P k) { kids.push_back(k); return k.get(); }
    // The child, made if it is not there. order: names that come before or after it, in the schema's order.
    Node* Need(const std::string& n, std::initializer_list<const char*> order = {});
    Node* Place(P k, std::initializer_list<const char*> order);
    std::string Text() const;                                // of all text under it, not escaped
    void SetText(const std::string& utf8);
};

P Make(const std::string& name, std::initializer_list<std::pair<const char*, std::string>> attrs = {});
P Parse(const std::string& xml);                             // nullptr when it is not well formed
P Fragment(const std::string& xml);                          // one element, prefixes as they are
P Clone(const Node& n);
void Write(const Node& n, std::string& out);
std::string Document(const Node& root);                      // with the XML declaration
// Every element under n, n too; f gives false to leave out what is under the element.
template <class F> void Walk(Node& n, F f) {
    if (n.name.empty() || !f(n)) return;
    for (size_t i = 0; i < n.kids.size(); ++i) { P k = n.kids[i]; Walk(*k, f); }
}
template <class F> void Look(const Node& n, F f) {
    if (n.name.empty() || !f(n)) return;
    for (auto& k : n.kids) Look(*k, f);
}

}  // namespace xd
