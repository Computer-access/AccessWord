// What is done to a whole Word document in its own XML, so that nothing else in it changes: tracked changes,
// the texts of headers and footers, and letters made from a list.
#pragma once
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "model.h"

namespace wm {

// The parts of a document in memory, some of them changed.
struct Parts {
    zipx::Reader z;
    std::map<std::string, std::string> now;
    std::string doc = "word/document.xml";
    bool Open(std::string bytes);
    bool Read(const std::string& name, std::string& out) const;
    std::string Bytes() const;
    std::vector<std::string> Texts() const;                   // the parts with paragraphs: document, notes, headers, footers
};

struct Tracked {
    int kind = 0;                                             // 0 added, 1 removed, 2 moved here, 3 moved away, 4 format, 5 row added, 6 row removed
    std::wstring who, when, text;
    int block = -1;                                           // -1: in a note, a header or a footer
    std::vector<std::string> ids;
    std::wstring Words() const;
};
std::vector<Tracked> TrackedIn(const Document& d);
bool HasTracked(const Document& d);
// Accepts or rejects them. only: the w:id of those, nullptr for all.
void Settle(Parts& p, bool accept, const std::vector<std::string>* only);

struct Edge { std::string part; bool header = true; std::string type; int section = 0; std::wstring text; bool other = false; };  // other: a picture or table stands there too
std::vector<Edge> Edges(Parts& p);
void SetEdge(Parts& p, const Edge& e, const std::wstring& text);  // an empty part: a new one is made. {page} and {pages} are the numbers

// Letters: «Name» in the text is a place for the column Name.
std::vector<std::wstring> Places(const Document& d);          // the names that stand in it
void Letters(Parts& p, const std::vector<std::wstring>& names, const std::vector<std::vector<std::wstring>>& rows);

struct Finding { int block; std::wstring text; };
std::vector<Finding> CheckWords(const Document& d);           // what makes it hard to read or to find the way

}  // namespace wm
