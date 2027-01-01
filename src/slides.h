// A PowerPoint presentation (.pptx, .pptm). The file is kept as its parts: a part nobody changed is copied
// as it was, a changed part keeps everything in it that Slide does not know.
#pragma once
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "chart.h"
#include "xdom.h"
#include "zip.h"

namespace pp {

using xd::Node;
using xd::P;

const double kCm = 360000;    // EMU in a centimetre
const double kPt = 12700;     // and in a point

enum ObjKind { OB_TEXT, OB_PICTURE, OB_TABLE, OB_CHART, OB_DIAGRAM, OB_GROUP, OB_LINE, OB_VIDEO, OB_AUDIO, OB_OLE, OB_INK, OB_OTHER };

struct Obj {
    ObjKind kind = OB_OTHER;
    const Node* node = nullptr;   // p:sp, p:pic ... valid until the slide is changed
    std::vector<int> way;         // child numbers from the root of the slide
    int depth = 0;                // 1 and more: in a group
    int id = 0;
    std::string ph;               // placeholder type ("title", "body", ...), "obj" when the file gives none
    std::string phIdx;
    bool isPh = false;
    bool IsTitle() const { return ph == "title" || ph == "ctrTitle"; }
    bool IsFooter() const { return ph == "dt" || ph == "ftr" || ph == "sldNum" || ph == "hdr"; }
};

struct Box { double x = 0, y = 0, w = 0, h = 0; double rot = 0; bool flipH = false, flipV = false; bool ok = false; };

// Where a text is: in an object of a slide, in a cell of a table, or the speaker notes.
struct TextAt {
    int slide = -1;
    int obj = -1;                 // number in Objects(); kNotes for the speaker notes
    int r = -1, c = -1;           // cell of a table
};
const int kNotes = 100000;

struct CharLook { bool b = false, i = false, u = false; double size = 18; std::wstring font; std::string color = "000000"; int baseline = 0; };
struct ParaLook {
    int level = 0;
    int align = 0;                // 0 left, 1 center, 2 right, 3 justified
    double marL = 0, indent = 0;
    int bullet = 0;               // 1 a sign, 2 a number, 3 a picture
    std::wstring sign;
    std::string numType;
    int numStart = 1;
    double before = 0, after = 0, beforePct = 0, afterPct = 0;  // points, or parts of the line height
    double linePct = 1, linePts = 0;
    CharLook chars;
};
struct BodyLook { double l = 91440, t = 45720, r = 91440, b = 45720; int anchor = 0; bool wrap = true, shrink = false, grow = false, upright = true; double scale = 1, lineCut = 0; };

struct Rel { std::string id, type, target; bool external = false; };  // type: the last word of it
struct Cell { const Node* node = nullptr; int span = 1, down = 1; bool merged = false; int r = 0, c = 0; };  // merged: covered by r, c
struct Table { int rows = 0, cols = 0; bool head = false; std::vector<std::vector<Cell>> cells; std::vector<double> width, height; };

struct Where { int slide = 0, obj = -1, r = -1, c = -1; size_t a = 0, b = 0; };  // cursor, for undo

struct Scheme { const wchar_t* name; const char *dk1, *lt1, *dk2, *lt2, *accent[6]; bool dark; };
extern const Scheme kSchemes[];
extern const int kSchemeCount;

struct Remark { std::string part; int at = 0; std::wstring who, when, text; bool modern = false, answer = false; };  // a comment
struct Unseen { std::set<int> objs; std::map<int, std::set<int>> paras; };   // numbers (id) of objects, and paragraphs of them

class Deck {
    friend struct DeckTest;           // extratest.cpp
public:
    std::wstring path;
    Origin origin;           // an old file, or one with a password
    bool macros = false, isSigned = false, writeLocked = false;

    void New();
    bool Load(const std::wstring& path, std::wstring& err);
    bool Save(const std::wstring& path, std::wstring& err, bool copy = false);  // copy: the open file stays the one it was
    bool Modified() const { return state_ != saved_; }
    void NeedsSaving() { saved_ = -1; }                 // what is open is not in the file of this name

    // slides
    int Count() const { return (int)slides_.size(); }
    std::wstring Title(int s) const;             // "" when the slide has none
    bool Hidden(int s) const;
    std::wstring LayoutName(int s) const;
    std::wstring Section(int s) const;
    std::wstring Transition(int s) const;        // "" when there is none
    int Animations(int s) const;                 // number of effects
    int Comments(int s, std::wstring& text) const;
    // deckextra.cpp
    std::vector<Remark> Remarks(int s) const;
    std::wstring AddRemark(int s, const std::wstring& who, const std::wstring& text);
    std::wstring SetRemark(int s, int i, const std::wstring& text);
    std::wstring DeleteRemark(int s, int i);
    bool ChartData(int s, const Obj& o, Chart& c) const;
    std::wstring SetChart(int s, int obj, const Chart& now, const std::string& xml, const std::string& workbook);
    std::vector<Unseen> Steps(int s) const;                   // the slide show: [0] what is not there at first, then what each press shows
    std::wstring SetAppear(int s, int obj, int how);          // 0 at once, 1 on a press, 2 each paragraph on a press
    int AppearOf(int s, const Obj& o) const;
    void Size(double& w, double& h) const;       // EMU
    const Node* SlideDom(int s) const;
    const std::string& SlidePart(int s) const { return slides_[s].part; }
    struct Layout { std::string part; std::wstring name; std::string type; };
    std::vector<Layout> Layouts(int s) const;    // of the master of this slide
    std::string LayoutPart(int s) const;

    std::wstring AddSlide(int at, const std::string& layout);
    std::wstring DuplicateSlide(int s) { return PasteSlide(*this, s, s + 1); }  // the copy comes after it
    std::wstring PasteSlide(const Deck& from, int s, int at);                  // from: this presentation, or one as it was at Copy
    long SlideId(int s) const { return atol(slides_[s].id.c_str()); }          // stays when the slide is moved
    long keepIds = 0;                                                         // new slides get higher numbers: these belong to recordings
    bool SameFile(const Deck& o) const { return serial_ == o.serial_; }
    std::wstring DeleteSlide(int s);
    std::wstring MoveSlide(int from, int to);
    std::wstring SetLayout(int s, const std::string& layout);
    void SetHidden(int s, bool on);
    void SetTransition(int s, const std::string& kind);   // "" none, "fade", "push" ...
    std::wstring SetScheme(int s, const Scheme& c);
    std::wstring SetBackground(int s, const std::string& rgb);  // "" the design's own
    struct Feet { bool number = false, date = false; std::wstring text; };
    Feet FeetOf(int s) const;                                   // what stands at the bottom of the slide
    std::wstring SetFeet(int s, const Feet& f);
    std::wstring SetFill(int s, int o, const std::string& rgb); // "" see-through
    std::string FillOf(int s, const Obj& o) const;              // "" when it has none
    void Renumber();                                            // the numbers written on the slides

    // objects
    std::vector<Obj> Objects(int s) const;
    std::wstring KindName(const Obj& o) const;                  // "Title", "Text", "Picture"
    std::wstring ObjName(const Obj& o) const;
    std::wstring Alt(const Obj& o) const;
    bool Decorative(const Obj& o) const;
    std::wstring ObjWords(int s, const Obj& o, bool full = true) const;  // as it is read in the list
    std::wstring ChartWords(int s, const Obj& o) const;
    std::wstring DiagramText(int s, const Obj& o) const;
    int EffectsOf(int s, const Obj& o) const;
    Box Place(int s, const Obj& o) const;                       // on the slide, also when it comes from the layout
    std::wstring DeleteObject(int s, int o);
    std::wstring MoveObject(int s, int o, bool later, int& now); // reading order, which is also front and back
    int AddText(int s, const Box& b, const std::string& shape = "");  // number of the new object
    int AddPicture(int s, const std::string& data, const std::string& ext, int wpx, int hpx, const std::wstring& alt, int fill, std::wstring& err);
    int AddTable(int s, int rows, int cols, int fill);
    int AddChart(int s, const std::string& chartXml, const std::string& workbook, const std::wstring& alt, int fill);
    void SetAlt(int s, int o, const std::wstring& alt, bool decorative);
    std::wstring SetPlace(int s, int o, const Box& b);
    int CopyObject(int from, int o, int to, std::wstring& err);
    int CopyFrom(const Deck& deck, int from, const std::vector<int>& way, int to, std::wstring& err);

    // text
    const Node* Body(const TextAt& a) const;                    // p:txBody or a:txBody, nullptr when it cannot have a text
    std::wstring Text(const TextAt& a) const;                   // paragraphs with \n, line breaks inside them \v
    bool CanType(const TextAt& a) const;
    std::wstring Replace(const TextAt& a, size_t from, size_t to, const std::wstring& with);
    void Format(const TextAt& a, size_t from, size_t to, const std::function<void(Node& rPr)>& f);
    void FormatParas(const TextAt& a, size_t from, size_t to, const std::function<void(Node& pPr, int n)>& f);
    CharLook LookAt(const TextAt& a, size_t pos) const;          // of the letter before pos, or of the paragraph
    std::vector<ParaLook> ParaLooks(const TextAt& a) const;
    struct LookRun { size_t from, to; bool b, i, u, link; };       // letters that stand out from their paragraph, or a link
    std::vector<LookRun> LookRuns(const TextAt& a) const;
    BodyLook Frame(const TextAt& a) const;
    // the same for any shape, also of the layout or master; o nullptr: the notes
    std::vector<ParaLook> Looks(int s, const Obj* o, const Node* body) const;
    BodyLook FrameOf(int s, const Obj* o, const Node* body, const Node* tcPr = nullptr) const;
    std::wstring SwapParas(const TextAt& a, int n);              // paragraph n and the one after it change places
    std::wstring LinkAt(const TextAt& a, size_t pos, size_t& from, size_t& to) const;
    std::wstring SetLink(const TextAt& a, size_t from, size_t to, const std::wstring& url);  // "" takes it off
    std::wstring Notes(int s) const;
    CharLook RunLook(const ParaLook& p, int s, const Node* rPr) const;

    // tables
    Table TableOf(const Obj& o) const;
    std::wstring TableInsert(int s, int o, bool row, int at);
    std::wstring TableDelete(int s, int o, bool row, int at);
    void TableHead(int s, int o, bool on);

    // undo: Begin, changes, End. key: typing at one place is one step.
    void Begin(const std::wstring& what, const Where& w, const std::string& key = "");
    void End(const Where& w);
    void Cancel();
    bool CanUndo() const { return !undo_.empty(); }
    bool CanRedo() const { return !redo_.empty(); }
    bool Undo(std::wstring& what, Where& w);
    bool Redo(std::wstring& what, Where& w);
    void EndTyping() { if (!undo_.empty()) undo_.back().key.clear(); }

    // for drawing
    std::string Color(int s, const Node* fill, std::string def, double* alpha = nullptr) const;  // of the element around a:srgbClr, a:schemeClr ...
    std::string SchemeColor(int s, const std::string& name) const;
    void SetFit(const TextAt& a, double scale, double lineCut);  // for a text that shrinks to fit its place
    void SetHeight(const TextAt& a, double h);                   // for a box that grows with its text
    std::wstring ThemeFont(int s, const std::string& name) const;  // +mj-lt
    const std::string* Data(const std::string& part) const;      // the bytes of a part
    const Node* Dom(const std::string& part) const;
    std::vector<Rel> Rels(const std::string& part) const;
    std::string Target(const std::string& part, const std::string& rid) const;
    std::string MasterPart(int s) const;
    const Node* LayoutShape(int s, const Obj& o, const Node** master = nullptr) const;  // the placeholder it takes its look from

    static std::string ColorName(const std::string& rgb);
    std::wstring Check() const;                                  // the package is whole: "" or what is wrong (self-test)

private:
    struct NoCase { bool operator()(const std::string& a, const std::string& b) const { return _stricmp(a.c_str(), b.c_str()) < 0; } };
    struct Part { std::shared_ptr<const std::string> raw; P dom; };  // both empty: still in the zip
    typedef std::map<std::string, Part, NoCase> Parts;
    struct SlideRef { std::string part, rid, id; };
    struct Step {
        std::wstring what;
        std::string key;
        std::map<std::string, std::pair<bool, Part>, NoCase> old;   // false: the part was not there
        Where before, after;
        long from = 0, to = 0;
    };

    bool LoadAll(std::wstring& err);
    void FindSlides();
    Node* Edit(const std::string& part);
    void Put(const std::string& part, const std::string& data);
    void Remove(const std::string& part);
    void Remember(const std::string& part);
    void Swap(Step& st);
    std::string FreeName(const std::string& before, const std::string& after) const;  // ppt/slides/slide, .xml
    std::string AddRel(const std::string& part, const std::string& type, const std::string& target, bool external = false);
    void DropRel(const std::string& part, const std::string& rid);
    void AddType(const std::string& part, const std::string& type);
    void AddDefaultType(const std::string& ext, const std::string& type);
    std::string TypeOf(const std::string& part) const;
    std::string ClonePart(const Deck& from, const std::string& part, std::map<std::string, std::string>& done);
    std::set<std::string, NoCase> Reachable() const;
    void DropUses(const std::string& gone);
    std::string Ns(std::string xml) const;       // for files in the strict form
    std::string NotesPart(int s) const;
    std::string NeedNotes(int s);
    Node* EditObj(int s, const std::vector<int>& way);
    Node* EditBody(const TextAt& a);
    Node* Tree(int s);
    int FreeId(int s) const;
    int NumberOf(int s, int id) const;           // object with this id
    void DropEffects(int s, int id, int para, int moveBy);  // para -1: all of the object
    void SwapEffects(int s, int id, int para);   // the effects of two paragraphs that changed places
    void SectionMove(const std::string& id, int newIndex, bool remove);
    const Node* PlaceholderIn(const std::string& part, const std::string& type, const std::string& idx, bool exact) const;
    void Levels(int s, const Obj* o, std::vector<const Node*>& lists) const;
    void ApplyPara(ParaLook& p, const Node* pPr, int s) const;
    void ApplyChars(CharLook& c, const Node* rPr, int s) const;
    int AddNode(int s, P n, int id, int fill);
    std::string Theme(int s) const;
    std::string MapColor(int s, const std::string& name) const;

    mutable Parts parts_;
    std::vector<std::string> order_;             // of the zip
    std::set<std::string, NoCase> known_;        // parts that were in use when the file was opened
    std::shared_ptr<zipx::Reader> zip_;
    std::string pres_;                           // ppt/presentation.xml
    std::vector<SlideRef> slides_;
    std::vector<Step> undo_, redo_;
    bool open_ = false, strict_ = false;
    long state_ = 0, saved_ = 0, next_ = 0, serial_ = 0;
};

// the letters of a text body, by themselves
std::wstring PlainText(const Node* body);
std::wstring SpokenText(const Node* body);                       // equations as they are read, in place of U+FFFC
std::map<std::string, std::string> NewDeckParts();               // slidetpl.cpp
std::string NewNotesMaster();
std::string NewTheme(const char* name);
bool PictureSize(const std::string& data, std::string& ext, int& w, int& h);  // from the bytes; false: not a kind PowerPoint takes

}  // namespace pp
