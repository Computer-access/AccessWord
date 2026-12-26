// The text of a PDF file in the order it is read: paragraphs, headings, lists, tables, links, pictures. From the tags of the
// file when it has good ones, and otherwise from the places of the letters on the page. Nothing of Windows in it.
#pragma once
#include <functional>
#include <set>
#include <string>
#include <vector>

#include "pdffile.h"
#include "pdffont.h"

namespace pdf {

enum Kind : uint8_t { K_PARA, K_HEAD, K_LIST, K_ROW, K_PICTURE, K_EDGE, K_NOTE, K_FIELD, K_COMMENT };

struct Link { std::wstring url; int page = -1; double y = -1; };   // to an address, or to a place in the file
struct Span { size_t from, to; int link; };                       // of the text of a paragraph; link: in Page::links

struct Para {
    Kind kind = K_PARA;
    int level = 0;                  // of a heading that the file calls so: 1 to 6; of a list: 1 and more
    std::wstring text;              // the cells of a row are divided by tabs
    std::vector<size_t> breaks;     // where the lines of the page ended (places of spaces, or between letters)
    std::vector<Span> spans;
    double size = 0;                // of the letters, points
    bool bold = false;
    double top = 0, bottom = 0;     // from the bottom of the page
    int table = -1;                 // tables of the page are numbered
};
struct Page {
    std::vector<Para> paras;
    std::vector<Link> links;
    int letters = 0, unknown = 0;   // unknown: letters the file does not give the meaning of
    int pictures = 0;
    bool big = false;               // a picture covers most of the page
    bool tagged = false, failed = false;
};
struct Mark { std::wstring title; int level = 0, page = -1; double y = -1; };

class Reader {
public:
    OpenResult Open(std::string data, const std::string& password = "");
    OpenResult Unlock(const std::string& password);
    int Count() const { return (int)pages_.size(); }
    Page Read(int i);                                 // never throws
    std::wstring Label(int i) const { return i < (int)labels_.size() ? labels_[i] : L""; }  // "iv", when it is not its number
    std::vector<Mark> Marks();                        // the bookmarks
    std::wstring Info(const char* key);
    std::wstring Language();
    bool Tagged() const { return !els_.empty(); }
    bool MayCopy() const { return f.MayCopy(); }
    bool HasForm();
    bool oldFont = false;                             // a font from before Unicode (Nudi, Baraha) was met: its letters come out as Latin ones
    File f;
    volatile bool stop = false;                       // set from another thread: Read comes back at once

private:
    struct PageRef { Val dict; Val resources; double w = 612, h = 792, x = 0, y = 0; int rotate = 0; };
    struct El { std::string role; int parent; std::wstring alt, actual; bool hasActual; };
    struct Leaf { int mcid, stream, el; };
    struct Glyph { std::wstring u; double x0, x1, y, size, up, down; int font, mc, link; uint32_t code; bool actual, space; double dx, dy; };
    struct Mc { int mcid, stream; char art; int el; };   // art: 1 an artifact, 2 of the edge of the page
    struct Line;
    struct Run;

    OpenResult Load();
    void Walk(const Val& node, Val res, Val box, Val crop, Val rot, std::set<int>& seen, int depth);
    void LoadTags();
    void LoadLabels();
    Page ReadPage(int i);
    void Content(Run& r, const std::string& data, const Val& res, int depth);
    std::shared_ptr<Font> FontOf(const Val& res, const std::string& name);
    bool Hidden(const Val& oc);
    bool Dest(const Val& d, int& page, double& y);
    Link LinkOf(const Val& annot, bool& ok);
    std::vector<Line> Lines(const std::vector<Glyph>& g, const std::vector<int>& in);
    void Order(std::vector<Line>& v);
    void Learn(const std::vector<Glyph>& g, const std::vector<Line>& v);
    void Words(const std::vector<Glyph>& g, Line& l);
    void Paragraphs(std::vector<Line>& v, std::vector<Para>& out, Kind kind, int level, bool together);
    void FromTags(const std::vector<Glyph>& g, const std::vector<Mc>& mc, int pageObj, Page& out, std::vector<char>& used);
    void Annotations(const PageRef& p, Page& out);

    std::vector<PageRef> pages_;
    std::map<int, int> pageOf_;                       // object number to page
    std::vector<std::wstring> labels_;
    std::vector<El> els_;
    std::map<int, std::vector<Leaf>> leaves_;         // by object number of the page
    std::set<int> off_;                               // layers that are not shown
    std::map<int, std::shared_ptr<Font>> fonts_;
    std::vector<std::shared_ptr<Font>> used_;
    std::map<int, int> first_;                        // the first paragraph of a point of a list, and the point
    std::map<std::string, Val> dests_;
    bool haveDests_ = false;
};

// Letters of Indian scripts in the order of the language, from the order in which a font draws them.
// ra: these letters are a repha, written after the syllable it belongs to. visual: vowel signs before their letter.
struct Token { std::wstring u; bool actual = false, repha = false; };
std::wstring InOrder(const std::vector<Token>& t, bool visual);

// ---------------------------------------------------------------- the whole document as one text
struct View {
    std::wstring text;                                // paragraphs end with \r
    struct Item { size_t at; int kind; int level; double size; size_t end; int link; int page; int table; bool bold; };  // kind: of Kind; links have kind 100
    std::vector<Item> items;
    std::vector<size_t> pageStart;
    std::vector<Link> links;
    int edges = 0;                                    // headers and footers left out
    int tables = 0;
};
struct ViewOptions { bool edges = false, printedLines = false; };
// Finds the headers and footers of a page by comparing it with its neighbours (these may be nullptr)
void FindEdges(Page& p, const std::vector<const Page*>& near);
void AddPage(View& v, const Page& p, int number, const ViewOptions& o);
// Headings of a file without tags: letters larger than most of the text. Sets the level (0: no heading) of the paragraphs.
void FindHeadings(View& v, const std::vector<Page>& pages);
inline bool IsHeading(const View::Item& i) { return i.kind == K_HEAD || (i.kind == K_PARA && i.level > 0); }
bool IsIndic(wchar_t c);

}  // namespace pdf
