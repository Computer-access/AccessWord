// Document model of Accessible Office: blocks (paragraphs and tables) split into pages, footnotes,
// endnotes and objects (charts, pictures, equations). Paragraphs read from a .docx keep
// their original XML ("raw") until they are edited, so untouched parts are saved unchanged.
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "zip.h"

enum RunKind : uint8_t { RK_TEXT = 0, RK_NOTE = 1, RK_OBJECT = 2 };
enum RunFlag : uint8_t { RF_BOLD = 1, RF_ITALIC = 2, RF_UNDERLINE = 4, RF_STRIKE = 8, RF_SUPER = 16, RF_SUB = 32 };
const uint32_t kAutoColor = 0xFFFFFFFFu;

// What the file says of a run and the editor does not show: highlight, small capitals, the letters of Indian scripts, a style, a
// tracked insertion around it ... It is written back, with only what was changed here in place of the old (TextRunXml).
struct RunMore {
    std::string rpr;           // the children of w:rPr
    std::string wrap;          // the start tag of a w:ins around the run
};
struct Run {
    RunKind kind = RK_TEXT;
    uint8_t flags = 0;
    uint16_t halfPts = 0;      // 0 = default size
    int16_t font = -1;         // index into Document::fonts, -1 = default font
    uint32_t color = kAutoColor;  // 0x00RRGGBB
    int ref = -1;              // note or object index
    std::wstring text;         // '\t' tab, '\v' line break
    std::wstring link;         // hyperlink target ("#name" for a bookmark)
    std::shared_ptr<const RunMore> more;
};
bool SameFormat(const Run& a, const Run& b);

enum Align : uint8_t { AL_LEFT = 0, AL_CENTER, AL_RIGHT, AL_JUSTIFY };
enum ListType : uint8_t { LT_NONE = 0, LT_BULLET, LT_NUMBER };

struct Para {
    std::vector<Run> runs;
    uint8_t heading = 0;       // 1..9
    uint8_t align = AL_LEFT;
    uint8_t list = LT_NONE;
    uint8_t listLevel = 0;
    int indLeft = 0, indFirst = 0;       // twips
    int line = 0;                        // line spacing in 240ths of a line, 0 = default
    int spBefore = 0, spAfter = 0;       // twips, 0 = default
    // .docx details used when the paragraph is written again
    std::string styleId;
    int numId = 0;
    std::string extra;         // pPr children Doc does not edit
    std::string ind, spacing, jc;  // w:ind, w:spacing and w:jc as they are in the file; written while they still say the same
    // Elements without text of their own, with their place (letters, and one for each note or object): bookmarks, the ends of a
    // field or of a comment, text deleted while changes were tracked.
    std::vector<std::pair<int, std::string>> marks;
    std::string sectPr;        // section properties when this paragraph ends a section
    bool sectNewPage = false;  // that section break starts a new page
    bool brBefore = false, brAfter = false;  // hard page break before / after the text
    // The paragraph began on the page before and goes on here: one paragraph in the file and on paper. Only the first block of a
    // page has it. All parts of such a paragraph are dirty: they are joined and written again (JoinParts, SaveDocx).
    bool cont = false;
    bool rbAtStart = false;    // Word's rendered page break at the start
    int rbInside = 0;          // Word's rendered page breaks inside the paragraph
    std::wstring Text() const;
    bool HasContent() const;
};

struct Table {
    std::vector<std::vector<std::vector<Para>>> rows;  // rows -> cells -> paragraphs
    std::string tblPr, tblGrid;
    // Word's properties of each row and cell (merged cells, widths, shading), as XML. They are
    // not shown, but written back when the table is edited. Empty for a table made here; a row
    // with no entry in tc is written with plain cells.
    struct RowProps {
        std::string tr;               // w:tblPrEx and w:trPr
        std::vector<std::string> tc;  // the w:tcPr of each cell
        std::vector<std::string> raw; // each w:tc as it is in the file, and what the cell looked like then (CellSign)
        std::vector<uint64_t> sign;
        std::vector<char> covered;    // 1: not a cell of its own, the cell before it covers this column
    };
    std::vector<RowProps> props;
    size_t Columns() const;
};

// A change of character format given to all the text of the document at once.
struct RunChange {
    uint8_t mask = 0, flags = 0;                       // which RunFlags change, and their new values
    bool setFont = false, setSize = false, setColor = false;
    std::wstring font;
    uint16_t halfPts = 0;                              // 0 = the size of the style
    uint32_t color = kAutoColor;
    int step = 0;                                      // larger or smaller, see StepSize
    uint16_t base = 24;                                // size of normal text without its own size
};
// Next font size in half points. Steps of 1 and -1 go through the usual sizes (... 11, 12, 14,
// 16 ...), steps of 2 and -2 are one point.
uint16_t StepSize(uint16_t halfPts, int step);

struct Block {
    bool isTable = false;
    Para p;
    Table t;
    std::string raw;   // original XML, valid while !dirty
    bool dirty = true;
    // Format given to the whole document at once, not yet in raw. It is put into the original
    // XML on saving, so merged cells, bookmarks and all that Doc does not show stay.
    std::vector<RunChange> runChanges;
    bool paraChanged = false;
    const Para& First() const;  // first paragraph (of the first cell for a table)
};

enum ChartType { CT_COLUMN = 0, CT_BAR, CT_LINE, CT_PIE, CT_AREA, CT_DOUGHNUT, CT_SCATTER, CT_RADAR, CT_COUNT };

struct Chart {
    int type = CT_COLUMN;
    std::wstring title;
    std::vector<std::wstring> cats;
    struct Series {
        std::wstring name;
        std::vector<double> vals;
    };
    std::vector<Series> series;
};

enum ObjKind : uint8_t { OK_CHART = 0, OK_PICTURE, OK_EQUATION, OK_TEXTBOX, OK_OTHER, OK_COMMENT, OK_KINDS };

struct Obj {
    ObjKind kind = OK_OTHER;
    std::string raw;           // run XML (or paragraph child XML when paraLevel)
    bool paraLevel = false;
    std::wstring alt;          // description (alt text)
    std::wstring text;         // text inside (equations, text boxes)
    Chart chart;
    std::string chartPart;     // e.g. word/charts/chart1.xml
    std::string rid;           // relationship id of the chart
    bool dirty = false;        // chart data or description changed
    bool isNew = false;        // created in Doc, not saved yet
    std::string data, ext;     // a new picture: its file and "png", "jpeg" ...
    long long cx = 0, cy = 0;  // its size in EMU
    int comment = -1;          // number of the comment in the file; alt is who wrote it, text what
    std::wstring when;         // "2026-12-26"
};

struct Note {
    bool endnote = false;
    int id = 0;
    std::vector<Para> paras;
    std::string raw;
    bool dirty = true;
    std::wstring Text() const;
};

struct PageSetup {
    int width = 11906, height = 16838;  // twips (A4)
    int top = 1440, bottom = 1440, left = 1440, right = 1440;
    int pageNumbers = 0;  // 0 keep, 1 bottom centre, 2 bottom right, 3 top centre, 4 top right, 5 remove
    bool changed = false;
};

struct NoteSettings {
    int format = 0;   // 0 1,2,3  1 i,ii  2 I,II  3 a,b  4 A,B  5 *,**
    int restart = 0;  // 0 continuous, 1 each page
    bool changed = false;
};

struct Document {
    std::vector<Block> blocks;
    std::vector<int> pageStart;  // first block of each page
    std::vector<int> wordPage;   // printed page number of each page
    std::vector<Note> notes;
    std::vector<Obj> objs;
    std::vector<std::wstring> fonts;
    PageSetup page;
    NoteSettings fnSet;
    bool modified = false;
    std::wstring path;
    Origin origin;                      // an old file, or one with a password

    // package
    std::shared_ptr<zipx::Reader> pkg;  // the file as opened (null for a new document)
    std::string docPart = "word/document.xml";
    std::string rootTag, preBody, bodySectPr;
    std::map<std::string, std::string> ownParts;  // parts kept in memory and rewritten on save
    std::string notesRoot[2];                     // footnotes / endnotes root tags
    std::vector<std::string> specialNotes[2];     // separator notes, raw
    std::map<std::string, int> headingStyles;     // styleId -> heading level
    std::map<std::string, int> styleList;         // styleId -> list type from the style
    std::set<std::string> styleIds;
    struct StyleLook { uint8_t on = 0, off = 0; bool character = false; int align = -1; };  // bold, italic ... that a style gives (RF_...)
    std::map<std::string, StyleLook> styleLook;   // styleId -> with what it takes from the style it is based on
    std::string normalStyle;                      // of paragraphs without one
    uint8_t LookOfPara(const std::string& styleId) const;  // "": the normal style; 0 for a heading
    uint8_t AlignOf(const std::string& styleId) const;
    std::map<int, std::vector<uint8_t>> numFormats;  // numId -> list type per level
    std::map<std::string, std::string> relTargets;   // rId -> target (resolved part name or URL)
    std::string relsPart, stylesPart, numberingPart, notesPart[2], commentsPart;
    int maxNumId = 0, maxAbsNumId = 0;
    std::wstring displayFont = L"Nirmala UI";  // font for text without its own font
    bool hasWordPages = false;

    int PageCount() const { return (int)pageStart.size(); }
    int PageBegin(int p) const { return pageStart[p]; }
    int PageEnd(int p) const { return p + 1 < PageCount() ? pageStart[p + 1] : (int)blocks.size(); }
    int PageOfBlock(int b) const;
    int FontIndex(const std::wstring& name);
};

// What the editor does not show goes from the old paragraph or table to its edited copy.
void KeepParaDetails(const Document& d, Para& n, const Para& o);
void KeepTableDetails(const Document& d, Table& n, const Table& o, int normal);
// The runs as the editor shows and gives them back: without "more", and with the usual size as 0.
std::vector<Run> ShownRuns(const std::vector<Run>& runs, int usualSize);
int UnitsOf(const std::vector<Run>& runs);  // the places that Para::marks counts
bool EndMark(const std::string& xml);       // belongs to what is before it
uint64_t CellSign(const std::vector<Para>& cell);
// "more", marks and links go from the old paragraphs to the new ones, letter by letter. normal: the usual size of text.
void CarryKept(const std::vector<const Para*>& was, const std::vector<Para*>& now, int normal);
int SameRows(const Table& a, const Table& b);  // how many rows of a are also in b

// numbering and labels
struct Numbers {
    std::vector<int> note;  // number shown for each note (0 = not referenced)
    std::vector<int> obj;   // number of each object within its kind (0 = not referenced)
};
Numbers ComputeNumbers(const Document& d);
std::wstring NoteLabel(const Document& d, int number, bool endnote);
std::wstring MarkerText(const Document& d, const Run& r, const Numbers& n);
std::wstring ObjKindName(ObjKind k);
std::wstring ObjDescription(const Document& d, int objIndex, int number);

// pagination
struct Spot { int block = 0; long off = 0; };  // a place in the document: an offset in the block as the editor shows it
void Paginate(Document& d, bool useWordBreaks, Spot* keep = nullptr);
double LinesPerPage(const Document& d);
double PageLines(const Document& d, int page);     // how many lines the page has, estimated
double LinesOf(const std::wstring& text, const Document& d);  // the same for text of paragraphs, quickly
bool FindCut(const Document& d, int page, double limit, Spot& cut);  // where the page is full; false when everything has room
// What has no room on the page goes to the next one, and so on. New pages are made as needed. A place that is kept moves along.
void FlowPages(Document& d, int page, double limit, Spot* keep = nullptr);
bool SoftBreak(const Document& d, int page);       // the page begins where the one before was full, and not at a page break
long ParaLength(const Document& d, const Para& p, const Numbers& n);  // as the editor shows it
void JoinPara(Para& a, const Para& b);             // b is put at the end of a
bool AnyParts(const Document& d);                  // is any paragraph divided by a page?
size_t SplitRuns(const Document& d, Para& p, long at, const Numbers& n);  // the run that begins at this place; a run around it becomes two
void JoinParts(Document& d, const std::vector<Spot*>& keep = {});  // whole paragraphs again, for all that is not the page on screen
void NewDocument(Document& d);
