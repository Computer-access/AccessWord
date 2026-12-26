// Writes PDF files: text in embedded fonts, shaped by Windows (Uniscribe), pictures, lines, links, bookmarks, and the
// structure that screen readers use. It knows nothing of documents; pdfexport.cpp does.
#pragma once
#include <windows.h>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pdfw {

struct Look {
    std::wstring face = L"Nirmala UI";
    double size = 12;                  // points
    bool bold = false, italic = false, underline = false, strike = false;
    uint32_t color = 0;                // 0xRRGGBB
    double rise = 0;                   // points, for small raised letters
};
bool operator==(const Look& a, const Look& b);

struct Piece {                         // text of one look, or a picture in the line of text
    std::wstring text;                 // \t tab, \v new line
    Look look;
    std::wstring url;                  // web address, or "#name" of a place in the file
    int image = -1;                    // number of a picture; w and h in points
    double w = 0, h = 0;
    std::wstring alt;                  // of the picture
    int note = -1;                     // the number of a note: caller's own number, see Line::notes
};

struct Glyph { uint16_t id; double adv, dx, dy; };  // of 1 point size
struct Part {                          // a stretch of a line
    int piece = 0, font = -1;          // font -1: a picture or a tab
    size_t from = 0, to = 0;           // characters of the whole paragraph
    double x = 0, w = 0;
    bool rtl = false;
    std::vector<Glyph> glyphs;         // in the order of the text
    std::vector<uint32_t> cluster;     // for each character: its first glyph
};
struct Line {
    size_t from = 0, to = 0;
    double width = 0, up = 0, down = 0;  // without the spaces at the end; over and under the base line
    double x = 0;                      // from the left edge, after indents and alignment
    bool last = false;                 // the end of the paragraph, or a forced new line
    std::vector<Part> parts;           // from left to right
    std::vector<int> notes;            // notes whose marks are in it
};
struct Para {
    std::vector<Piece> pieces;
    std::wstring text;                 // of all pieces; a picture is U+FFFC
    std::vector<Line> lines;
    double height = 0;                 // of the lines, by their own size
};
struct Shape {                         // how a paragraph is set
    double width = 400, left = 0, first = 0, right = 0;  // first: added to left on the first line
    int align = 0;                     // 0 left, 1 center, 2 right, 3 justified
    double tab = 36;
};

struct Mark { int level; std::wstring title; int page; double y; };  // bookmark

class Writer {
public:
    Writer();
    ~Writer();
    std::wstring title, language = L"";

    // text
    void Set(Para& p, const Shape& s);                // breaks it into lines
    double LineHeight(const Look& k, double* up = nullptr);

    // pages; sizes and places in points from the top left corner
    int AddPage(double w, double h);
    int Pages() const { return (int)pages_.size(); }
    std::string& On(int page) { return pages_[page].content; }

    // structure. Element 0 is the document.
    int Elem(const char* type, int parent);
    void Alt(int e, const std::wstring& alt) { elems_[e].alt = alt; }
    void Attr(int e, const std::string& a) { elems_[e].attr += a; }  // "/O/Table/Scope/Column"
    void Lang(int e, const std::wstring& l) { elems_[e].lang = l; }
    void Begin(int page, int elem);                   // what follows on this page belongs to the element
    void Nothing(int page);                           // ... is only decoration
    void End(int page);

    // drawing
    void DrawLine(int page, const Para& p, const Line& l, double x, double base, int elem, std::map<int, int>& links);  // links: piece -> its element, over the lines of a paragraph
    void Box(int page, double x, double y, double w, double h, uint32_t color);
    void Rule(int page, double x1, double y1, double x2, double y2, double width, uint32_t color, int dash = 0);
    void Picture(int page, int image, double x, double y, double w, double h);
    int Image(const std::string& bytes, double w = 0, double h = 0, const double* cut = nullptr);  // -1: not a picture. w, h: points, for drawings without a size. cut: parts left out (left, top, right, bottom)
    int Image(const uint8_t* bgra, int w, int h, int stride, bool alpha);
    void ImageSize(int image, int& w, int& h) const { w = images_[image].w; h = images_[image].h; }

    void Link(int page, double x, double y, double w, double h, const std::wstring& url, int elem);
    void Place(const std::wstring& name, int page, double y) { places_.insert({name, {page, y}}); }  // for "#name"
    std::vector<Mark> marks;

    bool Save(const std::wstring& path, std::wstring& err);
    std::string Make();                               // the whole file

private:
    struct Font {
        std::wstring face;
        bool bold = false, italic = false;            // asked for
        bool fakeBold = false, fakeItalic = false;    // the font has no such letters
        bool cff = false, may = true, whole = false;
        int em = 1000;
        double up = 0, down = 0, lead = 0;            // of 1 point size
        HFONT h = nullptr;
        void* cache = nullptr;                        // SCRIPT_CACHE
        std::vector<uint32_t> starts, ends;           // letters it has
        std::map<std::pair<uint16_t, std::wstring>, int> codes;
        struct Code { uint16_t gid; std::wstring text; double w; };
        std::vector<Code> list;
        int obj = 0;
        bool Has(uint32_t c) const;
    };
    struct Kid { int elem = -1, page = -1, mcid = -1, annot = -1; };
    struct ElemInfo { std::string type; int parent; std::vector<Kid> kids; std::wstring alt, lang; std::string attr; };
    struct Annot { int page; double x, y, w, h; std::wstring url; int elem; };
    struct Page { double w, h; std::string content; std::vector<int> owners; bool open = false; std::map<int, int> fonts, images; };
    struct Img { int w = 0, h = 0; std::string dict, data, mask; size_t key = 0; };

    int FontFor(const std::wstring& face, bool bold, bool italic);
    int Pick(const Look& k, uint32_t c, int now);
    int Code(int font, uint16_t gid, const std::wstring& text, double w);
    void Shaped(const Para& p, const Look& k, int font, size_t a, size_t b, const void* analysis, std::vector<Part>& out);
    void ShowText(int page, const Para& p, const Part& t, double x, double base, double stretch);
    int NewObj(const std::string& body = "");
    int NewStream(const std::string& dict, const std::string& data, bool pack = true);
    void WriteFont(Font& f);
    std::string TrueType(Font& f, std::string& map);
    std::string Table(const Font& f, const char* tag);
    int AddImage(Img&& im);

    HDC dc_;
    std::vector<Font> fonts_;
    std::map<std::wstring, int> fontOf_;
    std::vector<Page> pages_;
    std::vector<ElemInfo> elems_;
    std::vector<Annot> annots_;
    std::vector<Img> images_;
    std::map<std::wstring, std::pair<int, double>> places_;
    struct Obj { std::string body; bool stream = false; };
    std::vector<Obj> objs_;
};

std::string Pack(const std::string& in);              // zlib
std::string PdfText(const std::wstring& s);           // as a string of the file
std::string Num(double v);

}  // namespace pdfw
