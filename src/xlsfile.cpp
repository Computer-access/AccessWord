// Old Excel workbooks (.xls, Excel 97 to 2003; the cells of Excel 5 and 95 too) as the parts of a new one (.xlsx).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <set>

#include "oldfile.h"

namespace old {
namespace {

const char* const kNsMain = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
const char* const kNsRel = "http://schemas.openxmlformats.org/officeDocument/2006/relationships";
const char* const kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";

// The functions by their number in the file; "/2": always two arguments.
const char* const kFunctions =
    "COUNT,IF,ISNA/1,ISERROR/1,SUM,AVERAGE,MIN,MAX,ROW,COLUMN,NA/0,NPV,STDEV,DOLLAR,FIXED,SIN/1,COS/1,TAN/1,ATAN/1,PI/0,SQRT/1,EXP/1,LN/1,LOG10/1,ABS/1,INT"
    "/1,SIGN/1,ROUND/2,LOOKUP,INDEX,REPT/2,MID/3,LEN/1,VALUE/1,TRUE/0,FALSE/0,AND,OR,NOT/1,MOD/2,DCOUNT/3,DSUM/3,DAVERAGE/3,DMIN/3,DMAX/3,DSTDEV/3,VAR,DVAR"
    "/3,TEXT/2,LINEST,TREND,LOGEST,GROWTH,GOTO/1,,RETURN/1,PV,FV,NPER,PMT,RATE,MIRR/3,IRR,RAND/0,MATCH,DATE/3,TIME/3,DAY/1,MONTH/1,YEAR/1,WEEKDAY,HOUR/1,MI"
    "NUTE/1,SECOND/1,NOW/0,AREAS/1,ROWS/1,COLUMNS/1,OFFSET,ABSREF/2,RELREF/2,ARGUMENT,SEARCH,TRANSPOSE/1,ERROR,STEP/0,TYPE/1,,,,,,,,,,,ATAN2/2,ASIN/1,ACOS/"
    "1,CHOOSE,HLOOKUP,VLOOKUP,,,ISREF/1,,,,LOG,EXEC,CHAR/1,LOWER/1,UPPER/1,PROPER/1,LEFT,RIGHT,EXACT/2,TRIM/1,REPLACE/4,SUBSTITUTE,CODE/1,,,FIND,CELL,ISERR"
    "/1,ISTEXT/1,ISNUMBER/1,ISBLANK/1,T/1,N/1,,,,,,,,,DATEVALUE/1,TIMEVALUE/1,SLN/3,SYD/4,DDB,,,,INDIRECT,,CALL,,,,,,,,,,,,CLEAN/1,MDETERM/1,MINVERSE/1,MMU"
    "LT/2,,IPMT,PPMT,COUNTA,,,,,,,,,,,,,,PRODUCT,FACT/1,GET.CELL,GET.WORKSPACE/1,GET.WINDOW,GET.DOCUMENT,DPRODUCT/3,ISNONTEXT/1,,,STDEVP,VARP,DSTDEVP/3,DVA"
    "RP/3,TRUNC,ISLOGICAL/1,DCOUNTA/3,,,,,USDOLLAR,FINDB,SEARCHB,REPLACEB/4,LEFTB,RIGHTB,MIDB/3,LENB/1,ROUNDUP/2,ROUNDDOWN/2,ASC/1,DBCS/1,RANK,,,ADDRESS,DA"
    "YS360,TODAY/0,VDB,,,END.IF/0,,MEDIAN,SUMPRODUCT,SINH/1,COSH/1,TANH/1,ASINH/1,ACOSH/1,ATANH/1,DGET/3,,,LAST.ERROR/0,,,,,,INFO/1,,,DB,,,,,FREQUENCY/2,,,"
    ",,EVALUATE/1,,,,ERROR.TYPE/1,APP.TITLE,WINDOW.TITLE,SAVE.TOOLBAR,ENABLE.TOOL/3,PRESS.TOOL/3,REGISTER.ID,GET.WORKBOOK,AVEDEV,BETADIST,GAMMALN/1,BETAINV"
    ",BINOMDIST/4,CHIDIST/2,CHIINV/2,COMBIN/2,CONFIDENCE/3,CRITBINOM/3,EVEN/1,EXPONDIST/3,FDIST/3,FINV/3,FISHER/1,FISHERINV/1,FLOOR/2,GAMMADIST/4,GAMMAINV/"
    "3,CEILING/2,HYPGEOMDIST/4,LOGNORMDIST/3,LOGINV/3,NEGBINOMDIST/3,NORMDIST/4,NORMSDIST/1,NORMINV/3,NORMSINV/1,STANDARDIZE/3,ODD/1,PERMUT/2,POISSON/3,TDI"
    "ST/3,WEIBULL/4,SUMXMY2/2,SUMX2MY2/2,SUMX2PY2/2,CHITEST/2,CORREL/2,COVAR/2,FORECAST/3,FTEST/2,INTERCEPT/2,PEARSON/2,RSQ/2,STEYX/2,SLOPE/2,TTEST/4,PROB,"
    "DEVSQ,GEOMEAN,HARMEAN,SUMSQ,KURT,SKEW,ZTEST,LARGE/2,SMALL/2,QUARTILE/2,PERCENTILE/2,PERCENTRANK,MODE,TRIMMEAN/2,TINV/2,,,,CONCATENATE,POWER/2,,,,,RADI"
    "ANS/1,DEGREES/1,SUBTOTAL,SUMIF,COUNTIF/2,COUNTBLANK/1,,,ISPMT/4,DATEDIF/3,DATESTRING/1,NUMBERSTRING/2,ROMAN,,,,GETPIVOTDATA,HYPERLINK,PHONETIC/1,AVERA"
    "GEA,MAXA,MINA,STDEVPA,VARPA,STDEVA,VARA";

struct Fn { std::string name; int args; };
const std::vector<Fn>& Functions() {
    static const std::vector<Fn> v = [] {
        std::vector<Fn> o;
        std::string t;
        for (const char* p = kFunctions;; ++p) {
            if (*p && *p != ',') { t += *p; continue; }
            size_t s = t.find('/');
            o.push_back({t.substr(0, s), s == std::string::npos ? -1 : atoi(t.c_str() + s + 1)});
            t.clear();
            if (!*p) break;
        }
        return o;
    }();
    return v;
}

std::string ColName(int c) { std::string s; for (++c; c > 0; c = (c - 1) / 26) s.insert(s.begin(), (char)('A' + (c - 1) % 26)); return s; }
std::string CellName(int r, int c) { return ColName(c) + N(r + 1); }
std::string ErrText(int e) {
    switch (e) { case 0: return "#NULL!"; case 7: return "#DIV/0!"; case 15: return "#VALUE!"; case 23: return "#REF!"; case 29: return "#NAME?"; case 36: return "#NUM!"; }
    return "#N/A";
}

struct Rec { int id; size_t at, len; };

// Text that may go on in the next records, each of which says again how wide its letters are.
struct Flow {
    const std::string& s;
    const std::vector<Rec>& r;
    size_t i, p = 0;               // record, place in it
    size_t last;                   // the last CONTINUE that belongs to it
    Flow(const std::string& data, const std::vector<Rec>& recs, size_t first) : s(data), r(recs), i(first), last(first) { while (last + 1 < r.size() && r[last + 1].id == 0x3C) ++last; }
    bool End() { while (p >= r[i].len) { if (i >= last) return true; ++i; p = 0; } return false; }
    uint8_t U8() { return End() ? 0 : (uint8_t)s[r[i].at + p++]; }
    uint16_t U16() { int a = U8(); return (uint16_t)(a | U8() << 8); }
    uint32_t U32() { uint32_t a = U16(); return a | (uint32_t)U16() << 16; }
    void Skip(size_t n) { while (n && !End()) { size_t k = std::min(n, r[i].len - p); p += k; n -= k; } }
    std::string Chars(size_t n, bool wide) {
        std::string raw;
        while (n) {
            if (p >= r[i].len) { if (i >= last) break; ++i; p = 0; if (r[i].len) { wide = (uint8_t)s[r[i].at] & 1; p = 1; } continue; }
            if (wide) { if (p + 1 >= r[i].len) { p = r[i].len; continue; } raw += s[r[i].at + p]; raw += s[r[i].at + p + 1]; p += 2; }
            else { raw += s[r[i].at + p++]; raw += '\0'; }
            --n;
        }
        return From16(Bytes(raw), 0, raw.size() / 2);
    }
};

struct Cell { char t = 0; int xf = 0; double n = 0; std::string s; int sst = -1; int f = -1; bool err = false; };  // t: n number, s text, b yes or no, e error, 0 empty
struct Formula { std::string text; bool array = false; int r1 = 0, c1 = 0, r2 = 0, c2 = 0; };
struct Sst { std::string text; std::vector<std::pair<int, int>> runs; };
struct Font { std::string xml, run; bool operator<(const Font& o) const { return xml < o.xml; } };
struct Obj { int type = 0, id = 0; std::string text; size_t chart = 0; };  // chart: the record its part begins with
struct Shape { int type = 0, id = 0, flags = 0; Props p; int anchor[8] = {0}; bool placed = false, group = false; };
struct Rich { int row, col; std::string who, text; };

class Book {
public:
    Book(const Store& f, Result& r) : file_(f), out_(r) {}
    bool Go(const std::string& password);

private:
    struct SheetInfo { std::string name; int hidden = 0, type = 0; size_t rec = 0; bool ok = false; std::string part; };
    struct Sup { int kind = 0; int tabs = 0; std::vector<std::string> names, sheets; std::string target; int number = 0; };  // kind: 0 this file, 1 another file, 2 add-ins, 3 other
    struct Name { std::string name; int sheet = -1; bool hidden = false, fn = false; size_t rec = 0; };

    Bytes At(size_t i) const { return Bytes(s_, r_[i].at, r_[i].len); }
    void Split();
    bool Unlock(const std::string& password);
    void Globals();
    void Styles();
    std::string Text8(const Bytes& b, size_t& p, int lenBytes) const;  // a text of this version with its length before it
    std::string SheetRef(int ixti) const;
    std::string Quote(const std::string& name) const;
    std::string Ref(const Bytes& b, size_t p, bool offset, int br, int bc) const;
    std::string AreaText(const Bytes& b, size_t p, bool offset, int br, int bc) const;
    bool Decode(const Bytes& all, size_t at, size_t len, int br, int bc, std::string& f, bool shared) const;
    void SheetPart(SheetInfo& s, int number);
    void ReadCells(size_t from, size_t to, int depth);
    void Drawings(const std::string& art, const std::vector<Obj>& objs, std::string& sheetTail, std::string& rels, int& rid, std::vector<Rich>& notes);
    std::string ChartXml(size_t rec, const std::string& sheetName);
    std::string Color(int i, const char* tag = "color") const;
    uint32_t Rgb(int i) const { return i >= 8 && i < 64 ? palette_[i - 8] : i < 8 ? palette_[i & 7] : i == 65 ? 0xFFFFFF : 0; }
    void Type(const std::string& part, const std::string& type) { types_ += "<Override PartName=\"/" + part + "\" ContentType=\"" + type + "\"/>"; }

    const Store& file_;
    Result& out_;
    std::string s_;
    std::vector<Rec> r_;
    bool b8_ = true;
    int cp_ = 1252;
    bool date1904_ = false, lockedBook_ = false;
    std::vector<SheetInfo> sheets_;
    std::vector<Sst> sst_;
    std::vector<Sup> sups_;
    struct Xti { int sup, a, b; };
    std::vector<Xti> xtis_;
    std::vector<Name> names_;
    std::vector<size_t> fonts_, xfs_;
    std::map<int, std::string> formats_;
    uint32_t palette_[56];
    std::vector<int> xfOut_;                    // XF number -> its place in cellXfs
    std::vector<Picture> pics_;
    std::string types_, wbRels_, dxfs_;
    std::vector<std::string> strings_;          // <si> elements
    std::map<std::string, int> stringAt_;
    int wbRid_ = 0, drawing_ = 0, chart_ = 0, comment_ = 0, dxf_ = 0;
    std::set<std::string> defaults_;
    int oldFormulas_ = 0;
    // of the sheet that is being read
    std::map<int, std::map<int, Cell>> cells_;
    std::vector<Formula> formulas_;
    int Str(const std::string& si) { auto i = stringAt_.find(si); if (i != stringAt_.end()) return i->second; strings_.push_back(si); return stringAt_[si] = (int)strings_.size() - 1; }
    std::string RunXml(int font) const;
};

void Book::Split() {
    r_.clear();
    for (size_t p = 0; p + 4 <= s_.size();) {
        int id = (uint8_t)s_[p] | (uint8_t)s_[p + 1] << 8;
        size_t len = (uint8_t)s_[p + 2] | (uint8_t)s_[p + 3] << 8;
        if (!id && !len) break;
        len = std::min(len, s_.size() - p - 4);
        r_.push_back({id, p + 4, len});
        p += 4 + len;
    }
}

bool Book::Unlock(const std::string& password) {
    size_t at = 0;
    for (; at < r_.size() && r_[at].id != 0x2F; ++at) if (r_[at].id == 0x0A || r_[at].id == 0x85) return true;
    if (at == r_.size()) return true;
    Bytes b = At(at);
    if (!b8_ || b.U16(0) != 1) { out_.password = true; out_.error = "It is locked with a password in a way of very old Excel versions, which cannot be opened here."; return false; }
    Lock k;
    // Excel locks a workbook whose sheets are protected with this word when the user gave none
    if (!k.Set(b.Str(2, b.size()), "VelvetSweatshop") && !k.Set(b.Str(2, b.size()), password)) {
        out_.password = true;
        if (!k.known) out_.error = "It is locked with a password in a way that cannot be opened here.";
        return false;
    }
    std::string plain = s_;
    uint32_t block = ~0u;
    std::string pad;
    for (size_t i = 0; i < r_.size(); ++i) {
        int id = r_[i].id;
        if (id == 0x809 || id == 0x2F || id == 0xE1 || id == 0xE2 || id == 0x194 || id == 0x196 || id == 0x138 || id == 0x195) continue;
        size_t from = r_[i].at + (id == 0x85 ? 4 : 0), to = r_[i].at + r_[i].len;
        for (size_t p = from; p < to; ++p) {
            if (p / 1024 != block) { block = (uint32_t)(p / 1024); pad.assign(1024, '\0'); Lock::Rc4(k.Block(block), &pad[0], 1024); }
            plain[p] = (char)(plain[p] ^ pad[p % 1024]);
        }
    }
    s_ = plain;
    return true;
}

std::string Book::Text8(const Bytes& b, size_t& p, int lenBytes) const {
    size_t n = lenBytes == 1 ? b.U8(p) : b.U16(p);
    p += lenBytes;
    if (!b8_) { std::string t = FromCode(b.Str(p, n), cp_); p += n; return t; }
    int flags = b.U8(p++);
    int runs = 0;
    size_t ext = 0;
    if (flags & 8) { runs = b.U16(p); p += 2; }
    if (flags & 4) { ext = b.U32(p); p += 4; }
    std::string t;
    if (flags & 1) { t = From16(b, p, n); p += 2 * n; }
    else { std::string raw = b.Str(p, n); for (unsigned char c : raw) Utf8(t, c); p += n; }
    p += runs * 4 + ext;
    return t;
}

void Book::Globals() {
    static const uint32_t kPalette[56] = {
        0x000000, 0xFFFFFF, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFF00FF, 0x00FFFF, 0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xC0C0C0, 0x808080,
        0x9999FF, 0x993366, 0xFFFFCC, 0xCCFFFF, 0x660066, 0xFF8080, 0x0066CC, 0xCCCCFF, 0x000080, 0xFF00FF, 0xFFFF00, 0x00FFFF, 0x800080, 0x800000, 0x008080, 0x0000FF,
        0x00CCFF, 0xCCFFFF, 0xCCFFCC, 0xFFFF99, 0x99CCFF, 0xFF99CC, 0xCC99FF, 0xFFCC99, 0x3366FF, 0x33CCCC, 0x99CC00, 0xFFCC00, 0xFF9900, 0xFF6600, 0x666699, 0x969696,
        0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333};
    std::copy(kPalette, kPalette + 56, palette_);
    std::string art;
    size_t i = 1;
    int depth = 1;
    for (; i < r_.size() && depth; ++i) {
        Bytes b = At(i);
        size_t p = 0;
        switch (r_[i].id) {
        case 0x809: ++depth; break;
        case 0x0A: --depth; break;
        case 0x42: cp_ = b.U16(0) == 0x4B0 ? 1200 : b.U16(0) == 0x8001 ? 1252 : b.U16(0); break;
        case 0x22: date1904_ = b.U16(0) == 1; break;
        case 0x12: lockedBook_ = b.U16(0) == 1; break;
        case 0x85: {
            SheetInfo s;
            uint32_t pos = b.U32(0);
            s.hidden = b.U8(4) & 3;
            s.type = b.U8(5);
            p = 6;
            s.name = Text8(b, p, 1);
            size_t a = std::lower_bound(r_.begin(), r_.end(), (size_t)pos + 4, [](const Rec& x, size_t v) { return x.at < v; }) - r_.begin();
            s.ok = a < r_.size() && r_[a].at == (size_t)pos + 4 && r_[a].id == 0x809;
            s.rec = a;
            sheets_.push_back(s);
            break;
        }
        case 0xFC: {
            Flow f(s_, r_, i);
            f.U32();
            uint32_t n = f.U32();
            for (uint32_t k = 0; k < n && !f.End(); ++k) {
                Sst t;
                size_t len = f.U16();
                int flags = f.U8();
                int runs = flags & 8 ? f.U16() : 0;
                uint32_t ext = flags & 4 ? f.U32() : 0;
                t.text = f.Chars(len, flags & 1);
                for (int q = 0; q < runs && !f.End(); ++q) { int a = f.U16(), font = f.U16(); t.runs.push_back({a, font}); }
                f.Skip(ext);
                sst_.push_back(std::move(t));
            }
            break;
        }
        case 0x31: fonts_.push_back(i); break;
        case 0xE0: xfs_.push_back(i); break;
        case 0x41E: { int id = b.U16(0); p = 2; formats_[id] = Text8(b, p, b8_ ? 2 : 1); break; }
        case 0x92: { int n = std::min<int>(56, b.U16(0)); for (int k = 0; k < n; ++k) palette_[k] = b.U8(2 + 4 * k) << 16 | b.U8(3 + 4 * k) << 8 | b.U8(4 + 4 * k); break; }
        case 0x1AE: {
            Sup s;
            int tabs = b.U16(0), what = b.U16(2);
            s.tabs = tabs;
            if (what == 0x0401) s.kind = 0;
            else if (what == 0x3A01) s.kind = 2;
            else {
                Flow f(s_, r_, i);
                f.U16();
                auto text = [&]() { size_t n = f.U16(); int fl = f.U8(); return f.Chars(n, fl & 1); };
                std::string path = text();
                s.kind = tabs ? 1 : 3;
                for (int k = 0; k < tabs && !f.End(); ++k) s.sheets.push_back(text());
                // signs in the path stand for drives and folders
                std::string o;
                for (size_t k = 0; k < path.size(); ++k) {
                    char c = path[k];
                    if (c == 1 && k == 0) continue;
                    if (c == 1 && k + 1 < path.size()) { char d = path[++k]; o += d == '@' ? "\\\\" : std::string(1, d) + ":\\"; }
                    else if (c == 2 || c == 3) o += '\\';
                    else if (c == 4) o += "..\\";
                    else if ((unsigned char)c >= 32) o += c;
                }
                s.target = o;
            }
            sups_.push_back(s);
            break;
        }
        case 0x23: if (!sups_.empty()) { size_t q = 6; int n = b.U8(q++); if (b8_) { int fl = b.U8(q++); std::string t; if (fl & 1) t = From16(b, q, n); else for (unsigned char c : b.Str(q, n)) Utf8(t, c); sups_.back().names.push_back(t); } else sups_.back().names.push_back(FromCode(b.Str(q, n), cp_)); } break;
        case 0x17: if (b8_) { int n = b.U16(0); for (int k = 0; k < n && 2 + 6u * k < b.size(); ++k) xtis_.push_back({b.U16(2 + 6 * k), b.I16(4 + 6 * k), b.I16(6 + 6 * k)}); } break;
        case 0x18: {
            Name n;
            int fl = b.U16(0), len = b.U8(3);
            n.hidden = fl & 1;
            n.fn = fl & 2;
            n.sheet = b.U16(8) - 1;
            n.rec = i;
            size_t q = 14;
            if (b8_) { int w = b.U8(q++); if (w & 1) n.name = From16(b, q, len); else for (unsigned char c : b.Str(q, len)) Utf8(n.name, c); }
            else n.name = FromCode(b.Str(q, len), cp_);
            if (fl & 0x20) {
                static const char* const k[] = {"Consolidate_Area", "Auto_Open", "Auto_Close", "Extract", "Database", "Criteria", "Print_Area", "Print_Titles", "Recorder", "Data_Form", "Auto_Activate", "Auto_Deactivate", "Sheet_Title", "_FilterDatabase"};
                int c = b8_ ? (b.U8(14) & 1 ? b.U16(15) : b.U8(15)) : b.U8(14);
                n.name = "_xlnm." + std::string(c < 14 ? k[c] : "Unknown");
            }
            names_.push_back(n);
            break;
        }
        case 0xEB: art.append(s_, r_[i].at, r_[i].len); while (i + 1 < r_.size() && (r_[i + 1].id == 0x3C || r_[i + 1].id == 0xEB)) { ++i; art.append(s_, r_[i].at, r_[i].len); } break;
        }
    }
    // the pictures of all sheets
    Bytes a(art);
    size_t p = 0;
    ArtRec g;
    if (NextArt(a, p, g) && g.type == 0xF000) {
        Bytes in = a.Part(g.at, g.len);
        size_t q = 0;
        while (NextArt(in, q, g)) if (g.type == 0xF001) {
            Bytes st = in.Part(g.at, g.len);
            size_t z = 0;
            for (size_t start = 0; NextArt(st, z, g); start = z) { Picture pic; ReadBse(st.Part(start, z - start), "", pic); pics_.push_back(std::move(pic)); }
        }
    }
}

// ---------------------------------------------------------------- formulas
std::string Book::Quote(const std::string& n) const {
    bool plain = !n.empty() && n.size() > 3 && !(n[0] >= '0' && n[0] <= '9');
    int digits = 0;
    for (char c : n) { if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || (c >= '0' && c <= '9'))) plain = false; digits += c >= '0' && c <= '9'; }
    if (plain && !digits) return n;
    std::string o = "'";
    for (char c : n) { o += c; if (c == '\'') o += c; }
    return o + "'";
}
std::string Book::SheetRef(int ixti) const {
    if (ixti < 0 || ixti >= (int)xtis_.size()) return "#REF!";
    const Xti& x = xtis_[ixti];
    if (x.sup < 0 || x.sup >= (int)sups_.size()) return "#REF!";
    const Sup& s = sups_[x.sup];
    auto name = [&](int i) -> std::string {
        if (s.kind == 0) return i >= 0 && i < (int)sheets_.size() && !sheets_[i].part.empty() ? sheets_[i].name : "";
        return i >= 0 && i < (int)s.sheets.size() ? s.sheets[i] : "";
    };
    std::string a = name(x.a), b = name(x.b);
    if (a.empty() || b.empty()) return "#REF!";
    std::string t = a == b ? a : a + ":" + b;
    if (s.kind == 1) t = "[" + N(s.number) + "]" + t;
    std::string q = Quote(a == b && s.kind == 0 ? a : t);
    if (q[0] != '\'' && (a != b || s.kind == 1)) q = "'" + q + "'";
    return q + "!";
}
std::string Book::Ref(const Bytes& b, size_t p, bool offset, int br, int bc) const {
    int r = b.U16(p), c = b.U16(p + 2);
    bool rr = c & 0x8000, rc = c & 0x4000;
    c &= 0xFF;
    if (offset) { if (rr) r = (br + (int16_t)r) & 0xFFFF; if (rc) c = (bc + (int8_t)c) & 0xFF; }
    return (rc ? "" : "$") + ColName(c) + (rr ? "" : "$") + N(r + 1);
}
std::string Book::AreaText(const Bytes& b, size_t p, bool offset, int br, int bc) const {
    int r1 = b.U16(p), r2 = b.U16(p + 2), c1 = b.U16(p + 4), c2 = b.U16(p + 6);
    bool rr1 = c1 & 0x8000, rc1 = c1 & 0x4000, rr2 = c2 & 0x8000, rc2 = c2 & 0x4000;
    c1 &= 0xFF;
    c2 &= 0xFF;
    if (offset) {
        if (rr1) r1 = (br + (int16_t)r1) & 0xFFFF;
        if (rr2) r2 = (br + (int16_t)r2) & 0xFFFF;
        if (rc1) c1 = (bc + (int8_t)c1) & 0xFF;
        if (rc2) c2 = (bc + (int8_t)c2) & 0xFF;
    }
    std::string a = (rc1 ? "" : "$") + ColName(c1), z = (rc2 ? "" : "$") + ColName(c2), t = (rr1 ? "" : "$") + N(r1 + 1), u = (rr2 ? "" : "$") + N(r2 + 1);
    if (r1 == 0 && r2 == 0xFFFF) return a + ":" + z;
    if (c1 == 0 && c2 == 0xFF) return t + ":" + u;
    return a + t + ":" + z + u;
}
bool Book::Decode(const Bytes& all, size_t at, size_t len, int br, int bc, std::string& f, bool shared) const {
    if (!b8_) return false;
    Bytes b = all.Part(at, len);
    if (b.size() < len) return false;
    std::vector<std::string> st;
    size_t extra = at + len;  // the values of constants in braces come after the formula
    auto pop = [&]() { std::string s; if (!st.empty()) { s = std::move(st.back()); st.pop_back(); } else st.clear(); return s; };
    auto bin = [&](const char* op) { std::string y = pop(), x = pop(); st.push_back(x + op + y); };
    bool bad = false;
    auto call = [&](const std::string& name, int n) {
        std::string a;
        if (n > (int)st.size()) { bad = true; return; }
        for (int i = 0; i < n; ++i) { std::string x = pop(); a = i ? x + "," + a : x; }
        st.push_back(name + "(" + a + ")");
    };
    static const std::set<std::string> plain = {"IFERROR", "SUMIFS", "COUNTIFS", "AVERAGEIF", "AVERAGEIFS", "CUBEVALUE", "CUBEMEMBER", "CUBESET", "CUBERANKEDMEMBER", "CUBEKPIMEMBER", "CUBEMEMBERPROPERTY", "CUBESETCOUNT"};
    auto fname = [&](std::string n) { if (n.compare(0, 6, "_xlfn.") == 0 && plain.count(n.substr(6))) n.erase(0, 6); return n; };
    for (size_t p = 0; p < b.size() && !bad;) {
        int t = b.U8(p++);
        int k = t >= 0x20 ? (t & 0x1F) | 0x20 : t;
        if (st.size() > 2000) return false;
        switch (k) {
        case 0x01: case 0x02: return false;
        case 0x03: bin("+"); break;
        case 0x04: bin("-"); break;
        case 0x05: bin("*"); break;
        case 0x06: bin("/"); break;
        case 0x07: bin("^"); break;
        case 0x08: bin("&"); break;
        case 0x09: bin("<"); break;
        case 0x0A: bin("<="); break;
        case 0x0B: bin("="); break;
        case 0x0C: bin(">="); break;
        case 0x0D: bin(">"); break;
        case 0x0E: bin("<>"); break;
        case 0x0F: bin(" "); break;
        case 0x10: bin(","); break;
        case 0x11: bin(":"); break;
        case 0x12: st.push_back("+" + pop()); break;
        case 0x13: st.push_back("-" + pop()); break;
        case 0x14: st.push_back(pop() + "%"); break;
        case 0x15: st.push_back("(" + pop() + ")"); break;
        case 0x16: st.push_back(""); break;
        case 0x17: {
            size_t n = b.U8(p);
            int fl = b.U8(p + 1);
            std::string s;
            if (fl & 1) { s = From16(b, p + 2, n); p += 2 + 2 * n; } else { for (unsigned char c : b.Str(p + 2, n)) Utf8(s, c); p += 2 + n; }
            std::string q = "\"";
            for (char c : s) { q += c; if (c == '"') q += c; }
            st.push_back(q + "\"");
            break;
        }
        case 0x18: return false;
        case 0x19: {
            int a = b.U8(p), w = b.U16(p + 1);
            p += 3;
            if (a & 4) p += 2 * (size_t)(w + 1);
            if (a & 0x10) call("SUM", 1);
            break;
        }
        case 0x1C: st.push_back(ErrText(b.U8(p++))); break;
        case 0x1D: st.push_back(b.U8(p++) ? "TRUE" : "FALSE"); break;
        case 0x1E: st.push_back(N(b.U16(p))); p += 2; break;
        case 0x1F: st.push_back(Real(b.F64(p))); p += 8; break;
        case 0x20: {
            p += 7;
            int cols = all.U8(extra) + 1, rows = all.U16(extra + 1) + 1;
            extra += 3;
            std::string s = "{";
            for (int r = 0; r < rows && !bad; ++r) for (int c = 0; c < cols; ++c) {
                if (extra >= all.size()) { bad = true; break; }
                if (c) s += ","; else if (r) s += ";";
                int ty = all.U8(extra);
                if (ty == 1) { s += Real(all.F64(extra + 1)); extra += 9; }
                else if (ty == 2) {
                    size_t n = all.U16(extra + 1);
                    int fl = all.U8(extra + 3);
                    std::string x;
                    if (fl & 1) { x = From16(all, extra + 4, n); extra += 4 + 2 * n; } else { for (unsigned char ch : all.Str(extra + 4, n)) Utf8(x, ch); extra += 4 + n; }
                    s += "\"";
                    for (char ch : x) { s += ch; if (ch == '"') s += ch; }
                    s += "\"";
                } else { s += ty == 4 ? (all.U8(extra + 1) ? "TRUE" : "FALSE") : ty == 16 ? ErrText(all.U8(extra + 1)) : std::string("\"\""); extra += 9; }
            }
            st.push_back(s + "}");
            break;
        }
        case 0x21: {
            int id = b.U16(p);
            p += 2;
            auto& v = Functions();
            if (id >= (int)v.size() || v[id].name.empty() || v[id].args < 0) return false;
            call(v[id].name, v[id].args);
            break;
        }
        case 0x22: {
            int n = b.U8(p) & 0x7F, id = b.U16(p + 1);
            p += 3;
            auto& v = Functions();
            if (id & 0x8000) return false;
            if (id == 255) {  // a function by its name
                if (n < 1 || n > (int)st.size()) return false;
                std::string name = fname(st[st.size() - n]);
                st.erase(st.end() - n);
                call(name, n - 1);
                break;
            }
            if (id >= (int)v.size() || v[id].name.empty()) return false;
            call(v[id].name, n);
            break;
        }
        case 0x23: { int i = b.U16(p) - 1; p += 4; if (i < 0 || i >= (int)names_.size()) return false; st.push_back(names_[i].name); break; }
        case 0x24: st.push_back(Ref(b, p, false, br, bc)); p += 4; break;
        case 0x25: st.push_back(AreaText(b, p, false, br, bc)); p += 8; break;
        case 0x26: case 0x27: case 0x28: p += 6; break;
        case 0x29: case 0x2E: case 0x2F: p += 2; break;
        case 0x2A: st.push_back("#REF!"); p += 4; break;
        case 0x2B: st.push_back("#REF!"); p += 8; break;
        case 0x2C: st.push_back(Ref(b, p, true, br, bc)); p += 4; break;
        case 0x2D: st.push_back(AreaText(b, p, true, br, bc)); p += 8; break;
        case 0x39: {
            int x = b.U16(p), i = b.U16(p + 2) - 1;
            p += 6;
            if (x >= (int)xtis_.size() || xtis_[x].sup >= (int)sups_.size()) return false;
            const Sup& s = sups_[xtis_[x].sup];
            if (s.kind == 0) {
                if (i < 0 || i >= (int)names_.size()) return false;
                std::string sh = names_[i].sheet >= 0 ? SheetRef(x) : "";
                st.push_back((sh == "#REF!" ? "" : sh) + names_[i].name);
            } else {
                if (i < 0 || i >= (int)s.names.size() || s.kind == 3) return false;
                st.push_back(s.kind == 1 ? "[" + N(s.number) + "]!" + s.names[i] : s.names[i]);
            }
            break;
        }
        case 0x3A: { std::string s = SheetRef(b.U16(p)); st.push_back(s == "#REF!" ? s : s + Ref(b, p + 2, shared, br, bc)); p += 6; break; }
        case 0x3B: { std::string s = SheetRef(b.U16(p)); st.push_back(s == "#REF!" ? s : s + AreaText(b, p + 2, shared, br, bc)); p += 10; break; }
        case 0x3C: st.push_back("#REF!"); p += 6; break;
        case 0x3D: st.push_back("#REF!"); p += 10; break;
        default: return false;
        }
    }
    if (bad || st.size() != 1 || st[0].empty() || st[0].size() > 30000) return false;
    f = st[0];
    return true;
}

// ---------------------------------------------------------------- looks
std::string Book::Color(int i, const char* tag) const {
    if (i >= 64 || i == 0x7FFF) return "";
    return std::string("<") + tag + " rgb=\"FF" + Hex6(Rgb(i)) + "\"/>";
}
std::string Book::RunXml(int n) const {
    if (n >= 4) --n;
    if (n < 0 || n >= (int)fonts_.size()) return "";
    Bytes b = At(fonts_[n]);
    int fl = b.U16(2), w = b.U16(6), sup = b.U16(8), u = b.U8(10), c = b.U16(4), family = b.U8(11), cs = b.U8(12);
    size_t p = 14;
    std::string name = Text8(b, p, 1), x;
    if (w >= 600 || (!b8_ && fl & 1)) x += "<b/>";
    if (fl & 2) x += "<i/>";
    if (fl & 8) x += "<strike/>";
    if (u) x += u == 2 ? "<u val=\"double\"/>" : u == 0x21 ? "<u val=\"singleAccounting\"/>" : u == 0x22 ? "<u val=\"doubleAccounting\"/>" : "<u/>";
    if (sup == 1 || sup == 2) x += sup == 1 ? "<vertAlign val=\"superscript\"/>" : "<vertAlign val=\"subscript\"/>";
    x += "<sz val=\"" + Real(std::max<int>(20, b.U16(0)) / 20.0) + "\"/>" + Color(c);
    x += "@name=\"" + Esc(name.empty() ? "Arial" : name) + "\"/>";
    if (family && family < 6) x += "<family val=\"" + N(family) + "\"/>";
    if (cs && cs != 1) x += "<charset val=\"" + N(cs) + "\"/>";
    return x;
}
static std::string FontAs(std::string x, bool run) {  // a font of the table and one inside a text are written in another way
    size_t a = x.find("@name=");
    if (a != std::string::npos) x.replace(a, 6, run ? "<rFont val=" : "<name val=");
    return x;
}
void Book::Styles() {
    std::string x = std::string(kHead) + "<styleSheet xmlns=\"" + kNsMain + "\">", fmts;
    int nf = 0;
    for (auto& f : formats_) if (f.first >= 50 || (f.first >= 5 && f.first <= 8) || (f.first >= 37 && f.first <= 44)) { fmts += "<numFmt numFmtId=\"" + N(f.first) + "\" formatCode=\"" + Esc(f.second) + "\"/>"; ++nf; }
    if (nf) x += "<numFmts count=\"" + N(nf) + "\">" + fmts + "</numFmts>";
    std::string fx;
    int fontCount = 0;
    for (size_t i = 0; i < fonts_.size(); ++i) { fx += "<font>" + FontAs(RunXml((int)(i >= 4 ? i + 1 : i)), false) + "</font>"; ++fontCount; }
    if (!fontCount) { fx = "<font><sz val=\"10\"/><name val=\"Arial\"/></font>"; fontCount = 1; }
    x += "<fonts count=\"" + N(fontCount) + "\">" + fx + "</fonts>";
    std::vector<std::string> fills{"<fill><patternFill patternType=\"none\"/></fill>", "<fill><patternFill patternType=\"gray125\"/></fill>"}, borders{"<border><left/><right/><top/><bottom/><diagonal/></border>"}, xfs;
    auto place = [](std::vector<std::string>& v, const std::string& s) { for (size_t i = 0; i < v.size(); ++i) if (v[i] == s) return (int)i; v.push_back(s); return (int)v.size() - 1; };
    static const char* const kPattern[] = {"none", "solid", "mediumGray", "darkGray", "lightGray", "darkHorizontal", "darkVertical", "darkDown", "darkUp", "darkGrid", "darkTrellis", "lightHorizontal", "lightVertical", "lightDown", "lightUp", "lightGrid", "lightTrellis", "gray125", "gray0625"};
    static const char* const kLine[] = {"", "thin", "medium", "dashed", "dotted", "thick", "double", "hair", "mediumDashed", "dashDot", "mediumDashDot", "dashDotDot", "mediumDashDotDot", "slantDashDot"};
    xfOut_.assign(xfs_.size(), 0);
    xfs.push_back("<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>");
    for (size_t i = 0; i < xfs_.size(); ++i) {
        Bytes b = At(xfs_[i]);
        int prot = b.U16(4);
        if (prot & 4) continue;  // the look of a named style
        int font = b.U16(0), fmt = b.U16(2), al = b.U8(6), hor = al & 7, ver = al >> 4 & 7, fill = 0, border = 0, rot = 0, indent = 0;
        if (font >= 4) --font;
        if (font >= fontCount) font = 0;
        if (b8_) {
            rot = b.U8(7);
            indent = b.U8(8) & 15;
            uint32_t l = b.U32(10), m = b.U32(14);
            int pat = m >> 26, fg = b.U16(18) & 0x7F, bg = b.U16(18) >> 7 & 0x7F;
            if (pat && pat < 19) fill = place(fills, std::string("<fill><patternFill patternType=\"") + kPattern[pat] + "\">" + Color(fg, "fgColor") + Color(bg, "bgColor") + "</patternFill></fill>");
            auto side = [&](const char* n, int style, int color) { return style <= 0 || style > 13 ? std::string("<") + n + "/>" : std::string("<") + n + " style=\"" + kLine[style] + "\">" + (color >= 64 ? "<color auto=\"1\"/>" : Color(color)) + "</" + n + ">"; };
            int diag = m >> 21 & 15;
            std::string bx = "<border" + std::string(l >> 30 & 1 && diag ? " diagonalDown=\"1\"" : "") + (l >> 31 && diag ? " diagonalUp=\"1\"" : "") + ">" + side("left", l & 15, l >> 16 & 0x7F) + side("right", l >> 4 & 15, l >> 23 & 0x7F) +
                side("top", l >> 8 & 15, m & 0x7F) + side("bottom", l >> 12 & 15, m >> 7 & 0x7F) + side("diagonal", diag, m >> 14 & 0x7F) + "</border>";
            border = place(borders, bx);
        }
        static const char* const kHor[] = {"", "left", "center", "right", "fill", "justify", "centerContinuous", "distributed"};
        static const char* const kVer[] = {"top", "center", "", "justify", "distributed", "", "", ""};
        std::string a;
        if (hor) a += std::string(" horizontal=\"") + kHor[hor] + "\"";
        if (*kVer[ver]) a += std::string(" vertical=\"") + kVer[ver] + "\"";
        if (al & 8) a += " wrapText=\"1\"";
        if (rot && (rot <= 180 || rot == 255)) a += " textRotation=\"" + N(rot) + "\"";
        if (indent) a += " indent=\"" + N(indent) + "\"";
        std::string s = "<xf numFmtId=\"" + N(fmt) + "\" fontId=\"" + N(font) + "\" fillId=\"" + N(fill) + "\" borderId=\"" + N(border) + "\" xfId=\"0\"" + (fmt ? " applyNumberFormat=\"1\"" : "") + (font ? " applyFont=\"1\"" : "") +
            (fill ? " applyFill=\"1\"" : "") + (border ? " applyBorder=\"1\"" : "") + (a.empty() ? "" : " applyAlignment=\"1\"") + ((prot & 3) != 1 ? " applyProtection=\"1\"" : "");
        std::string in = (a.empty() ? "" : "<alignment" + a + "/>") + ((prot & 3) != 1 ? "<protection" + std::string(prot & 1 ? "" : " locked=\"0\"") + (prot & 2 ? " hidden=\"1\"" : "") + "/>" : "");
        xfOut_[i] = place(xfs, s + (in.empty() ? "/>" : ">" + in + "</xf>"));
    }
    auto list = [&](const char* n, const std::vector<std::string>& v) { x += std::string("<") + n + " count=\"" + N(v.size()) + "\">"; for (auto& s : v) x += s; x += std::string("</") + n + ">"; };
    list("fills", fills);
    list("borders", borders);
    x += "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>";
    list("cellXfs", xfs);
    x += "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles><dxfs count=\"" + N(dxf_) + "\">" + dxfs_ + "</dxfs></styleSheet>";
    out_.Add("xl/styles.xml", x);
}

// ---------------------------------------------------------------- a sheet
static double Rk(uint32_t v) {
    double d;
    if (v & 2) d = (int32_t)v >> 2;
    else { uint64_t u = (uint64_t)(v & 0xFFFFFFFC) << 32; memcpy(&d, &u, 8); }
    return v & 1 ? d / 100 : d;
}

void Book::SheetPart(SheetInfo& s, int number) {
    cells_.clear();
    formulas_.clear();
    std::map<int, std::string> rows;
    std::map<std::pair<int, int>, std::pair<size_t, bool>> shared;  // first cell -> record, array
    struct Wait { int r, c; std::pair<int, int> to; };
    std::vector<Wait> waits;
    std::string cols, merges, links, checks, conds, view, prot, art, pane, margins, page, header, footer, filterRef;
    int checkCount = 0, mergeCount = 0, lastR = -1, lastC = -1, width = 8, prio = 1, depth = 0, protectedHash = 0;
    double exactWidth = 0, margin[6] = {0.75, 0.75, 1, 1, 0.5, 0.5};
    bool isProtected = false, tables = false, objLock = false, scenLock = false;
    std::vector<Obj> objs;
    std::vector<Rich> notes;
    struct NoteAt { int r, c, id; std::string who; };
    std::vector<NoteAt> noteAt;
    struct LinkOf { std::string ref, id, place, tip, text; };
    std::vector<LinkOf> linkList;
    auto area = [](int r1, int c1, int r2, int c2) { std::string a = CellName(r1, c1); return r1 == r2 && c1 == c2 ? a : a + ":" + CellName(r2, c2); };
    size_t chartOnly = 0;
    if (s.type == 2) { chartOnly = s.rec; Obj o; o.type = 5; o.chart = s.rec; objs.push_back(o); }
    for (size_t i = s.rec; i < r_.size() && s.ok && s.type != 2; ++i) {
        Bytes b = At(i);
        int id = r_[i].id;
        if (id == 0x809) { ++depth; if (depth == 2 && !objs.empty() && objs.back().type == 5 && !objs.back().chart) objs.back().chart = i; continue; }
        if (id == 0x0A) { if (--depth <= 0) break; continue; }
        if (depth != 1) continue;
        int r = b.U16(0), c = b.U16(2);
        auto put = [&](int row, int col) -> Cell& { return cells_[row][col & 0xFF]; };
        switch (id) {
        case 0x201: put(r, c).xf = b.U16(4); break;
        case 0xBE: for (int k = 0; 4 + 2u * k + 2 < b.size(); ++k) put(r, c + k).xf = b.U16(4 + 2 * k); break;
        case 0x203: { Cell& x = put(r, c); x.xf = b.U16(4); x.t = 'n'; x.n = b.F64(6); break; }
        case 0x27E: { Cell& x = put(r, c); x.xf = b.U16(4); x.t = 'n'; x.n = Rk(b.U32(6)); break; }
        case 0xBD: for (int k = 0; 4 + 6u * k + 6 + 2 <= b.size(); ++k) { Cell& x = put(r, c + k); x.xf = b.U16(4 + 6 * k); x.t = 'n'; x.n = Rk(b.U32(6 + 6 * k)); } break;
        case 0xFD: { Cell& x = put(r, c); x.xf = b.U16(4); x.t = 's'; x.sst = (int)b.U32(6); break; }
        case 0x204: case 0xD6: { Cell& x = put(r, c); x.xf = b.U16(4); x.t = 's'; size_t p = 6; x.s = Text8(b, p, 2); break; }
        case 0x205: { Cell& x = put(r, c); x.xf = b.U16(4); x.t = b.U8(7) ? 'e' : 'b'; x.n = b.U8(6); break; }
        case 0x06: case 0x206: case 0x406: {
            Cell& x = put(r, c);
            x.xf = b.U16(4);
            if (b.U16(12) == 0xFFFF) {
                int k = b.U8(6);
                if (k == 0) {
                    x.t = 's';
                    size_t j = i + 1;
                    while (j < r_.size() && (r_[j].id == 0x4BC || r_[j].id == 0x221 || r_[j].id == 0x236)) ++j;
                    if (j < r_.size() && (r_[j].id == 0x207)) {
                        if (b8_) { Flow f(s_, r_, j); size_t n = f.U16(); int fl = f.U8(); x.s = f.Chars(n, fl & 1); } else { size_t p = 0; x.s = Text8(At(j), p, 2); }
                    }
                } else if (k == 1) { x.t = 'b'; x.n = b.U8(8); }
                else if (k == 2) { x.t = 'e'; x.n = b.U8(8); }
                else x.t = 's';
            } else { x.t = 'n'; x.n = b.F64(6); }
            size_t len = b.U16(20);
            if (len == 5 && b.U8(22) == 1 && b8_) waits.push_back({r, c & 0xFF, {b.U16(23), b.U16(25)}});
            else if (len == 5 && b.U8(22) == 2) tables = true;
            else {
                std::string f;
                if (Decode(b, 22, len, r, c & 0xFF, f, false)) { x.f = (int)formulas_.size(); Formula q; q.text = f; formulas_.push_back(q); }
                else ++oldFormulas_;
            }
            break;
        }
        case 0x4BC: {  // the cell before it is the first one that uses it
            for (size_t j = i; j-- > s.rec;) if (r_[j].id == 0x06 || r_[j].id == 0x206 || r_[j].id == 0x406) { shared[{At(j).U16(0), At(j).U16(2)}] = {i, false}; break; }
            shared.insert({{b.U16(0), b.U8(4)}, {i, false}});
            break;
        }
        case 0x221: shared[{b.U16(0), b.U8(4)}] = {i, true}; break;
        case 0x208: {
            int fl = b.U16(12), xf = b.U16(14) & 0xFFF;
            std::string a;
            if (fl & 0x80 && xf < (int)xfOut_.size()) a += " s=\"" + N(xfOut_[xf]) + "\" customFormat=\"1\"";
            if (!(b.U16(6) & 0x8000) && b.U16(6)) a += " ht=\"" + Real((b.U16(6) & 0x7FFF) / 20.0) + "\"" + (fl & 0x40 ? " customHeight=\"1\"" : "");
            if (fl & 0x20) a += " hidden=\"1\"";
            if (fl & 7) a += " outlineLevel=\"" + N(fl & 7) + "\"";
            if (fl & 0x10) a += " collapsed=\"1\"";
            if (!a.empty()) rows[r] = a;
            break;
        }
        case 0x7D: {
            int a = r, z = std::min(255, c), xf = b.U16(6), fl = b.U16(8);
            if (a > z || a <= lastC) break;
            lastC = z;
            cols += "<col min=\"" + N(a + 1) + "\" max=\"" + N(z + 1) + "\" width=\"" + Real(b.U16(4) / 256.0) + "\"" + (xf < (int)xfOut_.size() && xfOut_[xf] ? " style=\"" + N(xfOut_[xf]) + "\"" : "") + (fl & 1 ? " hidden=\"1\"" : "") + " customWidth=\"1\"" +
                (fl >> 8 & 7 ? " outlineLevel=\"" + N(fl >> 8 & 7) + "\"" : "") + "/>";
            break;
        }
        case 0x55: width = r; break;
        case 0x99: exactWidth = r / 256.0; break;
        case 0xE5: for (int k = 0; k < r && 2 + 8u * k + 8 <= b.size(); ++k) { int r1 = b.U16(2 + 8 * k), r2 = b.U16(4 + 8 * k), c1 = b.U16(6 + 8 * k), c2 = b.U16(8 + 8 * k); if (r1 <= r2 && c1 <= c2 && c2 < 256 && (r1 != r2 || c1 != c2)) { merges += "<mergeCell ref=\"" + area(r1, c1, r2, c2) + "\"/>"; ++mergeCount; } } break;
        case 0x23E: {
            int fl = r;
            view = std::string(fl & 1 ? " showFormulas=\"1\"" : "") + (fl & 2 ? "" : " showGridLines=\"0\"") + (fl & 4 ? "" : " showRowColHeaders=\"0\"") + (fl & 0x10 ? "" : " showZeros=\"0\"") + (fl & 0x40 ? " rightToLeft=\"1\"" : "");
            if (fl & 8) pane = "frozen";
            break;
        }
        case 0x41: if (pane == "frozen") { int x = r, y = c; if (x || y) pane = "<pane" + (x ? " xSplit=\"" + N(x) + "\"" : "") + (y ? " ySplit=\"" + N(y) + "\"" : "") + " topLeftCell=\"" + CellName(b.U16(4), b.U16(6) & 0xFF) + "\" activePane=\"" + (x && y ? "bottomRight" : x ? "topRight" : "bottomLeft") + "\" state=\"frozen\"/>"; } break;
        case 0x12: isProtected = r == 1; break;
        case 0x13: protectedHash = r; break;
        case 0x63: objLock = r == 1; break;
        case 0xDD: scenLock = r == 1; break;
        case 0x26: case 0x27: case 0x28: case 0x29: margin[id - 0x26] = b.F64(0); break;
        case 0x14: case 0x15: if (b.size() > (b8_ ? 3u : 1u)) { size_t p = 0; (id == 0x14 ? header : footer) = Text8(b, p, b8_ ? 2 : 1); } break;
        case 0xA1: {
            int fl = b.U16(10);
            margin[4] = b.F64(16);
            margin[5] = b.F64(24);
            if (!(fl & 4)) page = " paperSize=\"" + N(b.U16(0)) + "\"" + (b.U16(2) >= 10 && b.U16(2) <= 400 && b.U16(2) != 100 ? " scale=\"" + N(b.U16(2)) + "\"" : "") + " orientation=\"" + (fl & 2 ? "portrait" : "landscape") + "\"";
            break;
        }
        case 0xEC: art.append(s_, r_[i].at, r_[i].len); while (i + 1 < r_.size() && r_[i + 1].id == 0x3C) { ++i; art.append(s_, r_[i].at, r_[i].len); } break;
        case 0x5D: { Obj o; if (b8_) { o.type = b.U16(4); o.id = b.U16(6); } objs.push_back(o); break; }
        case 0x1B6: {
            size_t n = b.U16(10);
            if (n && !objs.empty() && i + 1 < r_.size() && r_[i + 1].id == 0x3C) {
                Flow f(s_, r_, i);
                f.i = i + 1;
                f.p = 0;
                int fl = f.U8();
                objs.back().text = f.Chars(n, fl & 1);
            }
            break;
        }
        case 0x1C: {
            NoteAt n;
            n.r = r;
            n.c = c;
            n.id = b.U16(6);
            if (b8_) { size_t p = 8; n.who = Text8(b, p, 2); noteAt.push_back(n); }
            else { notes.push_back({r, c, "", FromCode(b.Str(6, b.size()), cp_)}); }
            break;
        }
        case 0x1B8: {
            int r2 = b.U16(2), c1 = b.U16(4), c2 = b.U16(6);
            LinkOf l;
            l.ref = area(r, c1 & 0xFF, r2, c2 & 0xFF);
            uint32_t fl = b.U32(28);
            size_t p = 32;
            auto text = [&]() { size_t n = b.U32(p); std::string t = From16(b, p + 4, n ? n - 1 : 0); p += 4 + 2 * n; return t; };
            if (fl & 0x14) l.text = text();
            if (fl & 0x80) text();
            if (fl & 0x100) l.id = text();
            else if (fl & 1) {
                std::string g = b.Str(p, 16);
                p += 16;
                if (g.compare(0, 4, std::string("\xE0\xC9\xEA\x79", 4)) == 0) { size_t n = b.U32(p); std::string u = From16(b, p + 4, n / 2); l.id = u.substr(0, u.find('\0')); p += 4 + n; }
                else if (g.compare(0, 4, std::string("\x03\x03\0\0", 4)) == 0) {
                    int up = b.U16(p);
                    size_t n = b.U32(p + 2);
                    std::string u = FromCode(b.Str(p + 6, n ? n - 1 : 0), cp_ == 1200 ? 1252 : cp_);
                    p += 6 + n + 24;
                    size_t more = b.U32(p);
                    p += 4;
                    if (more) { size_t k = b.U32(p); u = From16(b, p + 6, k / 2); p += more; }
                    for (int k = 0; k < up && k < 20; ++k) u = "..\\" + u;
                    l.id = u;
                }
            }
            if (fl & 8) l.place = text();
            linkList.push_back(l);
            break;
        }
        case 0x800: { std::string t = From16(b, 10, (b.size() - 10) / 2); if (!linkList.empty()) linkList.back().tip = t.substr(0, t.find('\0')); break; }
        case 0x1BE: {
            uint32_t fl = b.U32(0);
            size_t p = 4;
            std::string t[4];
            for (auto& x : t) { x = Text8(b, p, 2); if (x == std::string(1, '\0')) x.clear(); }
            size_t n1 = b.U16(p), a1 = p + 4;
            size_t n2 = b.U16(a1 + n1), a2 = a1 + n1 + 4;
            p = a2 + n2;
            int n = b.U16(p);
            std::string on;
            int r0 = -1, c0 = 0;
            for (int k = 0; k < n && k < 500; ++k) { size_t q = p + 2 + 8 * k; if (q + 8 > b.size()) break; if (r0 < 0) { r0 = b.U16(q); c0 = b.U16(q + 4); } on += (k ? " " : "") + area(b.U16(q), b.U16(q + 4) & 0xFF, b.U16(q + 2), b.U16(q + 6) & 0xFF); }
            std::string f1, f2;
            if (n1) Decode(b, a1, n1, r0, c0, f1, true);
            if (n2) Decode(b, a2, n2, r0, c0, f2, true);
            int type = fl & 15, op = fl >> 20 & 15;
            static const char* const kType[] = {"none", "whole", "decimal", "list", "date", "time", "textLength", "custom"};
            static const char* const kOp[] = {"between", "notBetween", "equal", "notEqual", "greaterThan", "lessThan", "greaterThanOrEqual", "lessThanOrEqual"};
            if (type > 7 || on.empty() || (type && f1.empty())) break;
            if (type == 3 && fl & 0x80) for (auto& ch : f1) if (ch == '\0') ch = ',';
            std::string x = "<dataValidation type=\"" + std::string(kType[type]) + "\"";
            int stop = fl >> 4 & 7;
            if (stop) x += stop == 1 ? " errorStyle=\"warning\"" : " errorStyle=\"information\"";
            if (type && type != 3 && type != 7 && op < 8 && op) x += std::string(" operator=\"") + kOp[op] + "\"";
            if (fl & 0x100) x += " allowBlank=\"1\"";
            if (fl & 0x200) x += " showDropDown=\"1\"";
            if (fl & 0x40000) x += " showInputMessage=\"1\"";
            if (fl & 0x80000) x += " showErrorMessage=\"1\"";
            if (!t[1].empty()) x += " errorTitle=\"" + Esc(t[1]) + "\"";
            if (!t[3].empty()) x += " error=\"" + Esc(t[3]) + "\"";
            if (!t[0].empty()) x += " promptTitle=\"" + Esc(t[0]) + "\"";
            if (!t[2].empty()) x += " prompt=\"" + Esc(t[2]) + "\"";
            checks += x + " sqref=\"" + on + "\">" + (f1.empty() ? "" : "<formula1>" + Esc(f1) + "</formula1>") + (f2.empty() ? "" : "<formula2>" + Esc(f2) + "</formula2>") + "</dataValidation>";
            ++checkCount;
            break;
        }
        case 0x1B0: {
            int n = r, k = b.U16(12), r0 = -1, c0 = 0;
            std::string on, rules;
            for (int q = 0; q < k && 14 + 8u * q + 8 <= b.size(); ++q) { size_t p = 14 + 8 * q; if (r0 < 0) { r0 = b.U16(p); c0 = b.U16(p + 4); } on += (q ? " " : "") + area(b.U16(p), b.U16(p + 4) & 0xFF, b.U16(p + 2), b.U16(p + 6) & 0xFF); }
            for (int q = 0; q < n && i + 1 < r_.size() && r_[i + 1].id == 0x1B1; ++q) {
                ++i;
                Bytes d = At(i);
                int type = d.U8(0), op = d.U8(1);
                size_t n1 = d.U16(2), n2 = d.U16(4);
                uint32_t fl = d.U32(6);
                size_t p = 12;
                std::string dx = "<dxf>";
                if (fl & 1u << 25) p += d.U16(p);
                if (fl & 1u << 26) {
                    int height = d.I32(p + 64), style = d.U32(p + 68), weight = d.U16(p + 72), under = d.U8(p + 76), color = d.I32(p + 80), have = d.U32(p + 88);
                    (void)height;
                    dx += "<font>";
                    if (!(have & 2) ) { dx += weight >= 600 ? "<b/>" : "<b val=\"0\"/>"; dx += style & 2 ? "<i/>" : "<i val=\"0\"/>"; }
                    if (!(have & 0x80)) dx += style & 0x80 ? "<strike/>" : "";
                    if (!d.U32(p + 96) && under) dx += "<u/>";
                    if (color >= 8 && color < 64) dx += Color(color);
                    dx += "</font>";
                    p += 118;
                }
                if (fl & 1u << 27) p += 8;
                if (fl & 1u << 28) p += 8;
                if (fl & 1u << 29) {
                    int pat = d.U16(p) >> 10, fg = d.U16(p + 2) & 0x7F, bg = d.U16(p + 2) >> 7 & 0x7F;
                    if (!(fl & 1u << 18) || !(fl & 1u << 17) || !(fl & 1u << 16)) dx += "<fill><patternFill" + std::string(pat > 1 ? " patternType=\"gray125\"" : "") + ">" + (pat > 1 ? Color(fg, "fgColor") : "") + (bg < 64 ? Color(bg, "bgColor") : Color(fg, "bgColor")) + "</patternFill></fill>";
                    p += 4;
                }
                if (fl & 1u << 30) p += 2;
                std::string f1, f2;
                if (p + n1 + n2 > d.size()) p = d.size() - std::min(d.size(), n1 + n2);
                if (n1) Decode(d, p, n1, r0, c0, f1, true);
                if (n2) Decode(d, p + n1, n2, r0, c0, f2, true);
                static const char* const kOp[] = {"", "between", "notBetween", "equal", "notEqual", "greaterThan", "lessThan", "greaterThanOrEqual", "lessThanOrEqual"};
                if (f1.empty() || (type == 1 && (op < 1 || op > 8)) || on.empty()) { out_.Lose("some conditional formats"); continue; }
                dxfs_ += dx + "</dxf>";
                rules += "<cfRule type=\"" + std::string(type == 1 ? "cellIs" : "expression") + "\" dxfId=\"" + N(dxf_++) + "\" priority=\"" + N(prio++) + "\"" + (type == 1 ? std::string(" operator=\"") + kOp[op] + "\"" : "") + "><formula>" + Esc(f1) + "</formula>" + (f2.empty() ? "" : "<formula>" + Esc(f2) + "</formula>") + "</cfRule>";
            }
            if (!rules.empty()) conds += "<conditionalFormatting sqref=\"" + on + "\">" + rules + "</conditionalFormatting>";
            break;
        }
        case 0x9D: filterRef = "?"; break;
        case 0xB0: out_.Lose("the links of pivot tables to their data (the numbers stay)"); break;
        }
    }
    (void)lastR;
    (void)chartOnly;
    for (auto& w : waits) {
        auto it = shared.find(w.to);
        if (it == shared.end()) { ++oldFormulas_; continue; }
        Bytes b = At(it->second.first);
        bool array = it->second.second;
        size_t at = array ? 14 : 10;
        size_t len = b.U16(at - 2);
        std::string f;
        if (array && (w.r != b.U16(0) || w.c != b.U8(4))) continue;  // only the first cell has it
        if (!Decode(b, at, len, w.r, w.c, f, !array)) { ++oldFormulas_; continue; }
        Formula q;
        q.text = f;
        q.array = array;
        q.r1 = b.U16(0); q.r2 = b.U16(2); q.c1 = b.U8(4); q.c2 = b.U8(5);
        cells_[w.r][w.c].f = (int)formulas_.size();
        formulas_.push_back(q);
    }
    if (tables) out_.Lose("the formulas of data tables (their last numbers stay)");

    // ---- writing
    std::string x = std::string(kHead) + "<worksheet xmlns=\"" + kNsMain + "\" xmlns:r=\"" + kNsRel + "\">";
    x += "<sheetViews><sheetView" + view + (number == 1 ? " tabSelected=\"1\"" : "") + " workbookViewId=\"0\"" + (pane.size() > 10 ? ">" + pane + "</sheetView>" : "/>") + "</sheetViews>";
    x += "<sheetFormatPr" + (exactWidth > 0 ? " defaultColWidth=\"" + Real(exactWidth) + "\"" : width != 8 ? " baseColWidth=\"" + N(width) + "\"" : std::string()) + " defaultRowHeight=\"12.75\"/>";
    if (!cols.empty()) x += "<cols>" + cols + "</cols>";
    x += "<sheetData>";
    std::set<int> all;
    for (auto& r : cells_) all.insert(r.first);
    for (auto& r : rows) all.insert(r.first);
    for (int r : all) {
        auto ra = rows.find(r);
        x += "<row r=\"" + N(r + 1) + "\"" + (ra == rows.end() ? "" : ra->second);
        auto rc = cells_.find(r);
        if (rc == cells_.end()) { x += "/>"; continue; }
        x += ">";
        for (auto& cc : rc->second) {
            const Cell& c = cc.second;
            int st = c.xf < (int)xfOut_.size() ? xfOut_[c.xf] : 0;
            x += "<c r=\"" + CellName(r, cc.first) + "\"" + (st ? " s=\"" + N(st) + "\"" : "");
            std::string f;
            if (c.f >= 0) { const Formula& q = formulas_[c.f]; f = q.array ? "<f t=\"array\" ref=\"" + area(q.r1, q.c1, q.r2, q.c2) + "\">" + Esc(q.text) + "</f>" : "<f>" + Esc(q.text) + "</f>"; }
            if (!c.t) { x += f.empty() ? "/>" : ">" + f + "</c>"; continue; }
            if (c.t == 'n') x += ">" + f + "<v>" + Real(c.n) + "</v></c>";
            else if (c.t == 'b') x += " t=\"b\">" + f + "<v>" + (c.n ? "1" : "0") + "</v></c>";
            else if (c.t == 'e') x += " t=\"e\">" + f + "<v>" + ErrText((int)c.n) + "</v></c>";
            else if (c.f >= 0) x += " t=\"str\">" + f + "<v>" + Esc(c.s) + "</v></c>";
            else {
                std::string si;
                if (c.sst >= 0 && c.sst < (int)sst_.size()) {
                    const Sst& t = sst_[c.sst];
                    if (t.runs.empty()) si = "<si><t xml:space=\"preserve\">" + Esc(t.text) + "</t></si>";
                    else {
                        // the places are counted in UTF-16 letters
                        std::vector<size_t> pos;
                        for (size_t k = 0; k < t.text.size(); ++k) { unsigned char ch = t.text[k]; if ((ch & 0xC0) == 0x80) continue; pos.push_back(k); if (ch >= 0xF0) pos.push_back(k); }
                        pos.push_back(t.text.size());
                        size_t from = 0;
                        int font = -1;
                        si = "<si>";
                        auto piece = [&](size_t a, size_t z) { if (z <= a) return; std::string rp = font < 0 ? "" : FontAs(RunXml(font), true); si += "<r>" + (rp.empty() ? "" : "<rPr>" + rp + "</rPr>") + "<t xml:space=\"preserve\">" + Esc(t.text.substr(a, z - a)) + "</t></r>"; };
                        for (auto& run : t.runs) { size_t to = pos[std::min<size_t>(run.first, pos.size() - 1)]; if (to > from) { piece(from, to); from = to; } font = run.second; }
                        piece(from, t.text.size());
                        si += "</si>";
                        if (si == "<si></si>") si = "<si><t/></si>";
                    }
                } else si = "<si><t xml:space=\"preserve\">" + Esc(c.s) + "</t></si>";
                x += " t=\"s\"><v>" + N(Str(si)) + "</v></c>";
            }
        }
        x += "</row>";
    }
    x += "</sheetData>";
    if (isProtected) { char h[8]; snprintf(h, sizeof(h), "%04X", protectedHash); x += "<sheetProtection" + (protectedHash ? std::string(" password=\"") + h + "\"" : "") + " sheet=\"1\"" + (objLock ? " objects=\"1\"" : "") + (scenLock ? " scenarios=\"1\"" : "") + "/>"; }
    if (!filterRef.empty()) {  // where it is stands in a name
        int me = (int)(&s - &sheets_[0]);
        for (auto& n : names_) if (n.name == "_xlnm._FilterDatabase" && n.sheet == me) {
            Bytes b = At(n.rec);
            std::string f;
            if (Decode(b, 14 + 1 + (b.U8(14) & 1 ? 2 : 1) * b.U8(3), b.U16(4), 0, 0, f, false)) { size_t e = f.rfind('!'); std::string a; for (char ch : f.substr(e == std::string::npos ? 0 : e + 1)) if (ch != '$') a += ch; if (a.find('#') == std::string::npos && a.find(',') == std::string::npos) x += "<autoFilter ref=\"" + a + "\"/>"; }
            break;
        }
    }
    if (mergeCount) x += "<mergeCells count=\"" + N(mergeCount) + "\">" + merges + "</mergeCells>";
    x += conds;
    if (checkCount) x += "<dataValidations count=\"" + N(checkCount) + "\">" + checks + "</dataValidations>";
    std::string rels;
    int rid = 0;
    for (auto& l : linkList) {
        std::string a = " ref=\"" + l.ref + "\"";
        if (!l.id.empty()) {
            std::string t;
            for (unsigned char ch : l.id) { if (ch == ' ') t += "%20"; else if (ch == '"') t += "%22"; else if (ch == '<') t += "%3C"; else if (ch == '>') t += "%3E"; else if (ch == '\\' && l.id.find("://") == std::string::npos) t += '/'; else t += (char)ch; }
            if (t.size() > 1 && t[1] == ':') t = "file:///" + t;
            else if (t.compare(0, 2, "//") == 0) t = "file:" + t;
            rels += "<Relationship Id=\"rId" + N(++rid) + "\" Type=\"" + kNsRel + "/hyperlink\" Target=\"" + Esc(t) + "\" TargetMode=\"External\"/>";
            a += " r:id=\"rId" + N(rid) + "\"";
        }
        if (!l.place.empty()) a += " location=\"" + Esc(l.place) + "\"";
        if (l.id.empty() && l.place.empty()) continue;
        if (!l.tip.empty()) a += " tooltip=\"" + Esc(l.tip) + "\"";
        links += "<hyperlink" + a + "/>";
    }
    if (!links.empty()) x += "<hyperlinks>" + links + "</hyperlinks>";
    for (double& m : margin) if (!(m >= 0 && m < 50)) m = 0.75;
    x += "<pageMargins left=\"" + Real(margin[0]) + "\" right=\"" + Real(margin[1]) + "\" top=\"" + Real(margin[2]) + "\" bottom=\"" + Real(margin[3]) + "\" header=\"" + Real(margin[4]) + "\" footer=\"" + Real(margin[5]) + "\"/>";
    if (!page.empty()) x += "<pageSetup" + page + "/>";
    if (!header.empty() || !footer.empty()) x += "<headerFooter>" + (header.empty() ? "" : "<oddHeader>" + Esc(header) + "</oddHeader>") + (footer.empty() ? "" : "<oddFooter>" + Esc(footer) + "</oddFooter>") + "</headerFooter>";
    for (auto& n : noteAt) for (auto& o : objs) if (o.id == n.id && o.type == 0x19) {
        std::string t = o.text;
        for (auto& ch : t) if (ch == '\r') ch = '\n';
        notes.push_back({n.r, n.c, n.who, t});
        break;
    }
    std::string tail;
    Drawings(art, objs, tail, rels, rid, notes);
    x += tail + "</worksheet>";
    out_.Add(s.part, x);
    Type(s.part, "application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml");
    if (!rels.empty()) out_.Add("xl/worksheets/_rels/sheet" + N(number) + ".xml.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + rels + "</Relationships>");
}

// ---------------------------------------------------------------- pictures, charts, texts and comments on a sheet
static void Shapes(const Bytes& b, std::vector<Shape>& out, int depth) {
    size_t p = 0;
    ArtRec r;
    if (depth > 20) return;
    while (NextArt(b, p, r)) {
        if (r.type == 0xF002 || r.type == 0xF003) Shapes(b.Part(r.at, r.len), out, depth + 1);
        else if (r.type == 0xF004) {
            Shape s;
            Bytes in = b.Part(r.at, r.len);
            size_t q = 0;
            ArtRec k;
            bool client = false;
            while (NextArt(in, q, k)) {
                Bytes d = in.Part(k.at, k.len);
                if (k.type == 0xF00A) { s.type = k.inst; s.id = d.U32(0); s.flags = d.U32(4); s.group = s.flags & 1; }
                else if (k.type == 0xF00B || k.type == 0xF122) s.p.Read(d, k.inst);
                else if (k.type == 0xF010 && d.size() >= 18) { for (int i = 0; i < 8; ++i) s.anchor[i] = d.U16(2 + 2 * i); s.placed = true; }
                else if (k.type == 0xF011) client = true;
            }
            if (client) out.push_back(s);
        }
    }
}
void Book::Drawings(const std::string& art, const std::vector<Obj>& objs, std::string& tail, std::string& rels, int& rid, std::vector<Rich>& notes) {
    std::vector<Shape> shapes;
    Shapes(Bytes(art), shapes, 0);
    std::string x, dr;
    int drid = 0, id = 1, number = drawing_ + 1, lost = 0;
    int next = 1;
    for (size_t i = 0; i < objs.size(); ++i) {
        const Obj& o = objs[i];
        Shape none;
        const Shape& s = i < shapes.size() ? shapes[i] : none;
        if (o.type == 0x19 || s.group || o.type == 0) continue;
        if (o.type == 0x14) continue;  // the arrow of a filter or a list
        int a[8];
        std::copy(s.anchor, s.anchor + 8, a);
        if (!s.placed) { a[0] = 1; a[1] = 0; a[2] = next; a[3] = 0; a[4] = 10; a[5] = 0; a[6] = next + 20; a[7] = 0; next += 22; }
        auto corner = [&](const char* n, int c, int dx, int r, int dy) { return std::string("<xdr:") + n + "><xdr:col>" + N(c) + "</xdr:col><xdr:colOff>" + N((long long)dx * 609600 / 1024) + "</xdr:colOff><xdr:row>" + N(r) + "</xdr:row><xdr:rowOff>" + N((long long)dy * 161925 / 256) + "</xdr:rowOff></xdr:" + n + ">"; };
        std::string from = corner("from", a[0], a[1], a[2], a[3]) + corner("to", a[4], a[5], a[6], a[7]), alt = s.p.Text(0x381), name = s.p.Text(0x380), in;
        while (!alt.empty() && !alt.back()) alt.pop_back();
        while (!name.empty() && !name.back()) name.pop_back();
        ++id;
        std::string nv = "<xdr:cNvPr id=\"" + N(id) + "\" name=\"" + Esc(name.empty() ? (o.type == 5 ? "Chart " : o.type == 8 ? "Picture " : "Shape ") + N(id - 1) : name) + "\"" + (alt.empty() ? "" : " descr=\"" + Esc(alt) + "\"") + "/>";
        if (o.type == 5 && o.chart) {
            std::string c = ChartXml(o.chart, "");
            if (c.empty()) { ++lost; continue; }
            std::string part = "xl/charts/chart" + N(++chart_) + ".xml";
            out_.Add(part, c);
            Type(part, "application/vnd.openxmlformats-officedocument.drawingml.chart+xml");
            dr += "<Relationship Id=\"rId" + N(++drid) + "\" Type=\"" + kNsRel + "/chart\" Target=\"../charts/chart" + N(chart_) + ".xml\"/>";
            in = "<xdr:graphicFrame macro=\"\"><xdr:nvGraphicFramePr>" + nv + "<xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr><xdr:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/></xdr:xfrm><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"><c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" r:id=\"rId" + N(drid) + "\"/></a:graphicData></a:graphic></xdr:graphicFrame>";
        } else if (s.p.Get(0x104) && s.p.Get(0x104) <= pics_.size() && !pics_[s.p.Get(0x104) - 1].data.empty()) {
            const Picture& pic = pics_[s.p.Get(0x104) - 1];
            std::string file = "image" + N(s.p.Get(0x104)) + "." + pic.ext, part = "xl/media/" + file;
            bool have = false;
            for (auto& q : out_.parts) have |= q.first == part;
            if (!have) out_.Add(part, pic.data);
            if (defaults_.insert(pic.ext).second) types_ = "<Default Extension=\"" + pic.ext + "\" ContentType=\"" + pic.type + "\"/>" + types_;
            dr += "<Relationship Id=\"rId" + N(++drid) + "\" Type=\"" + kNsRel + "/image\" Target=\"../media/" + file + "\"/>";
            in = "<xdr:pic><xdr:nvPicPr>" + nv + "<xdr:cNvPicPr/></xdr:nvPicPr><xdr:blipFill><a:blip r:embed=\"rId" + N(drid) + "\"/><a:stretch><a:fillRect/></a:stretch></xdr:blipFill><xdr:spPr><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></xdr:spPr></xdr:pic>";
        } else if (o.type >= 7 && o.type <= 0x18 && o.type != 9 && o.type != 8) { ++lost; if (o.text.empty()) continue; }
        if (in.empty()) {
            if (o.type == 8 && o.text.empty()) { ++lost; continue; }
            std::string geom = s.type == 202 || s.type == 0 || s.type == 201 ? "rect" : ShapeName(s.type), body;
            bool line = geom == "line" || geom.find("onnector") != std::string::npos;
            if (geom == "straightConnector1") geom = "line";
            std::string t = o.text;
            size_t q = 0;
            while (q <= t.size()) { size_t e = t.find('\n', q); if (e == std::string::npos) e = t.size(); std::string l = t.substr(q, e - q); while (!l.empty() && l.back() == '\r') l.pop_back(); body += l.empty() ? "<a:p/>" : "<a:p><a:r><a:rPr lang=\"en-US\" sz=\"1000\"><a:solidFill><a:srgbClr val=\"000000\"/></a:solidFill></a:rPr><a:t>" + Esc(l) + "</a:t></a:r></a:p>"; q = e + 1; }
            uint32_t fc = s.p.Get(0x181, 0xFFFFFF);
            bool fill = s.p.Flag(0x1BF, 4, !line) && !line && fc < 0x1000000, edge = s.p.Flag(0x1FF, 3, true);
            uint32_t bgr = fc;
            uint32_t rgb = (bgr & 0xFF) << 16 | (bgr & 0xFF00) | bgr >> 16;
            in = "<xdr:sp macro=\"\" textlink=\"\"><xdr:nvSpPr>" + nv + "<xdr:cNvSpPr" + (s.type == 202 ? " txBox=\"1\"" : "") + "/></xdr:nvSpPr><xdr:spPr><a:prstGeom prst=\"" + geom + "\"><a:avLst/></a:prstGeom>" + (fill ? "<a:solidFill><a:srgbClr val=\"" + Hex6(rgb) + "\"/></a:solidFill>" : "<a:noFill/>") +
                (edge ? "<a:ln w=\"9525\"><a:solidFill><a:srgbClr val=\"000000\"/></a:solidFill></a:ln>" : "<a:ln><a:noFill/></a:ln>") + "</xdr:spPr><xdr:txBody><a:bodyPr vertOverflow=\"clip\" wrap=\"square\"/><a:lstStyle/>" + body + "</xdr:txBody></xdr:sp>";
        }
        x += "<xdr:twoCellAnchor>" + from + in + "<xdr:clientData/></xdr:twoCellAnchor>";
    }
    if (lost) out_.Lose("some controls or drawings on the sheets, such as buttons and check boxes");
    if (!x.empty()) {
        drawing_ = number;
        std::string part = "xl/drawings/drawing" + N(number) + ".xml";
        out_.Add(part, std::string(kHead) + "<xdr:wsDr xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"" + kNsRel + "\">" + x + "</xdr:wsDr>");
        Type(part, "application/vnd.openxmlformats-officedocument.drawing+xml");
        if (!dr.empty()) out_.Add("xl/drawings/_rels/drawing" + N(number) + ".xml.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + dr + "</Relationships>");
        rels += "<Relationship Id=\"rId" + N(++rid) + "\" Type=\"" + kNsRel + "/drawing\" Target=\"../drawings/drawing" + N(number) + ".xml\"/>";
        tail += "<drawing r:id=\"rId" + N(rid) + "\"/>";
    }
    if (notes.empty()) return;
    std::sort(notes.begin(), notes.end(), [](const Rich& a, const Rich& b) { return a.row != b.row ? a.row < b.row : a.col < b.col; });
    std::vector<std::string> who;
    std::string list, vml;
    int number2 = ++comment_, n = 0;
    std::set<std::pair<int, int>> done;
    for (auto& c : notes) {
        if (!done.insert({c.row, c.col}).second) continue;
        size_t w = std::find(who.begin(), who.end(), c.who) - who.begin();
        if (w == who.size()) who.push_back(c.who);
        list += "<comment ref=\"" + CellName(c.row, c.col) + "\" authorId=\"" + N(w) + "\"><text><t xml:space=\"preserve\">" + Esc(c.text) + "</t></text></comment>";
        ++n;
        vml += "<v:shape id=\"_x0000_s" + N(1024 + n) + "\" type=\"#_x0000_t202\" style='position:absolute;margin-left:80pt;margin-top:5pt;width:108pt;height:59pt;z-index:" + N(n) + ";visibility:hidden' fillcolor=\"#ffffe1\" o:insetmode=\"auto\"><v:fill color2=\"#ffffe1\"/><v:shadow color=\"black\" obscured=\"t\"/><v:path o:connecttype=\"none\"/><v:textbox style='mso-direction-alt:auto'><div style='text-align:left'></div></v:textbox>"
               "<x:ClientData ObjectType=\"Note\"><x:MoveWithCells/><x:SizeWithCells/><x:Anchor>" + N(c.col + 1) + ", 15, " + N(std::max(0, c.row - 1)) + ", 10, " + N(c.col + 3) + ", 15, " + N(std::max(0, c.row - 1) + 4) + ", 4</x:Anchor><x:AutoFill>False</x:AutoFill><x:Row>" + N(c.row) + "</x:Row><x:Column>" + N(c.col) + "</x:Column></x:ClientData></v:shape>";
    }
    std::string authors;
    for (auto& w : who) authors += "<author>" + Esc(w) + "</author>";
    std::string part = "xl/comments" + N(number2) + ".xml", vpart = "xl/drawings/vmlDrawing" + N(number2) + ".vml";
    out_.Add(part, std::string(kHead) + "<comments xmlns=\"" + kNsMain + "\"><authors>" + authors + "</authors><commentList>" + list + "</commentList></comments>");
    Type(part, "application/vnd.openxmlformats-officedocument.spreadsheetml.comments+xml");
    out_.Add(vpart, "<xml xmlns:v=\"urn:schemas-microsoft-com:vml\" xmlns:o=\"urn:schemas-microsoft-com:office:office\" xmlns:x=\"urn:schemas-microsoft-com:office:excel\"><o:shapelayout v:ext=\"edit\"><o:idmap v:ext=\"edit\" data=\"1\"/></o:shapelayout>"
        "<v:shapetype id=\"_x0000_t202\" coordsize=\"21600,21600\" o:spt=\"202\" path=\"m,l,21600r21600,l21600,xe\"><v:stroke joinstyle=\"miter\"/><v:path gradientshapeok=\"t\" o:connecttype=\"rect\"/></v:shapetype>" + vml + "</xml>");
    if (defaults_.insert("vml").second) types_ = "<Default Extension=\"vml\" ContentType=\"application/vnd.openxmlformats-officedocument.vmlDrawing\"/>" + types_;
    rels += "<Relationship Id=\"rId" + N(++rid) + "\" Type=\"" + kNsRel + "/vmlDrawing\" Target=\"../drawings/vmlDrawing" + N(number2) + ".vml\"/>";
    tail += "<legacyDrawing r:id=\"rId" + N(rid) + "\"/>";
    rels += "<Relationship Id=\"rId" + N(++rid) + "\" Type=\"" + kNsRel + "/comments\" Target=\"../comments" + N(number2) + ".xml\"/>";
}

// A chart: its kind, titles, and which cells its series show.
std::string Book::ChartXml(size_t rec, const std::string&) {
    struct Series { std::string f[4], name; int group = 0; };  // name, values, categories, bubble sizes
    struct Group { std::string kind; int fl = 0, gap = 150, pie = 0; };
    std::vector<Series> series;
    std::vector<Group> groups;
    std::string title, axis[2], text;
    int depth = 0, block = 0, inSeries = -1, serDepth = 0, obj = -1;
    std::vector<int> blocks;  // what each open block belongs to
    int before = 0;
    bool legend = false;
    int axisNow = -1;
    (void)axisNow;
    for (size_t i = rec; i < r_.size(); ++i) {
        Bytes b = At(i);
        int id = r_[i].id;
        if (id == 0x809) { ++depth; continue; }
        if (id == 0x0A) { if (--depth <= 0) break; continue; }
        if (depth != 1) continue;
        switch (id) {
        case 0x1033: blocks.push_back(before); ++block; break;
        case 0x1034:
            if (!blocks.empty()) {
                if (blocks.back() == 0x1025) {  // a text is complete
                    if (obj == 1) title = text; else if (obj == 2) axis[1] = text; else if (obj == 3) axis[0] = text;
                    text.clear();
                    obj = -1;
                }
                if (blocks.back() == 0x1003) inSeries = -1;
                blocks.pop_back();
            }
            --block;
            break;
        case 0x1003: series.push_back({}); inSeries = (int)series.size() - 1; serDepth = block; break;
        case 0x1051: if (inSeries >= 0 && !(blocks.size() && blocks.back() == 0x1025)) { int k = b.U8(0), how = b.U8(1); if (k < 4 && how == 2 && b.U16(6)) { std::string f; if (Decode(b, 8, b.U16(6), 0, 0, f, false)) series[inSeries].f[k] = f; } } break;
        case 0x100D: { size_t p = 2; std::string t = Text8(b, p, 1); if (blocks.size() && blocks.back() == 0x1025) text = t; else if (inSeries >= 0 && series[inSeries].name.empty()) series[inSeries].name = t; break; }
        case 0x1027: obj = b.U16(0); break;
        case 0x1045: if (inSeries >= 0) series[inSeries].group = b.U16(0); break;
        case 0x1014: groups.push_back({}); break;
        case 0x1015: legend = true; break;
        case 0x1017: if (!groups.empty()) { groups.back().kind = "bar"; groups.back().gap = b.U16(2); groups.back().fl = b.U16(4); } break;
        case 0x1018: if (!groups.empty()) { groups.back().kind = "line"; groups.back().fl = b.U16(0) << 1; } break;
        case 0x101A: if (!groups.empty()) { groups.back().kind = "area"; groups.back().fl = b.U16(0) << 1; } break;
        case 0x1019: if (!groups.empty()) { groups.back().kind = b.U16(2) ? "doughnut" : "pie"; groups.back().pie = b.U16(2); } break;
        case 0x101B: if (!groups.empty()) groups.back().kind = "scatter"; break;
        case 0x103E: case 0x1040: if (!groups.empty()) groups.back().kind = "radar"; break;
        case 0x103F: if (!groups.empty()) { groups.back().kind = "area"; } break;
        }
        if (id != 0x1033 && id != 0x1034 && id != 0x104F && id != 0x1026 && id != 0x1051) before = id;
        if (id == 0x1025) before = 0x1025;
        (void)serDepth;
    }
    if (groups.empty()) return "";
    auto rich = [](const std::string& t) { return "<c:title><c:tx><c:rich><a:bodyPr/><a:lstStyle/><a:p><a:r><a:rPr lang=\"en-US\"/><a:t>" + Esc(t) + "</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title>"; };
    std::string plot;
    bool round = false, xy = false, radar = false;
    int used = 0;
    for (size_t g = 0; g < groups.size(); ++g) {
        std::string sx;
        const Group& q = groups[g];
        std::string kind = q.kind.empty() ? "bar" : q.kind;
        if (g && ((kind == "scatter") != (groups[0].kind == "scatter") || kind == "pie" || kind == "doughnut" || kind == "radar" || round || radar)) continue;
        for (size_t i = 0; i < series.size(); ++i) {
            const Series& s = series[i];
            if ((s.group != (int)g && !(g == 0 && s.group >= (int)groups.size())) || s.f[1].empty()) continue;
            sx += "<c:ser><c:idx val=\"" + N(i) + "\"/><c:order val=\"" + N(i) + "\"/>";
            if (!s.f[0].empty() && s.f[0].find('!') != std::string::npos) sx += "<c:tx><c:strRef><c:f>" + Esc(s.f[0]) + "</c:f></c:strRef></c:tx>";
            else if (!s.name.empty()) sx += "<c:tx><c:v>" + Esc(s.name) + "</c:v></c:tx>";
            std::string cat = s.f[2].find('!') != std::string::npos ? "<c:strRef><c:f>" + Esc(s.f[2]) + "</c:f></c:strRef>" : "", val = "<c:numRef><c:f>" + Esc(s.f[1]) + "</c:f></c:numRef>";
            if (kind == "bar") sx += "<c:invertIfNegative val=\"0\"/>";
            if (kind == "scatter") { if (!cat.empty()) sx += "<c:xVal>" + ("<c:numRef><c:f>" + Esc(s.f[2]) + "</c:f></c:numRef>") + "</c:xVal>"; sx += "<c:yVal>" + val + "</c:yVal><c:smooth val=\"0\"/>"; }
            else sx += (cat.empty() ? "" : "<c:cat>" + cat + "</c:cat>") + "<c:val>" + val + "</c:val>";
            if (kind == "line") sx += "<c:smooth val=\"0\"/>";
            sx += "</c:ser>";
            ++used;
        }
        if (sx.empty()) continue;
        const char* group = q.fl & 4 ? "percentStacked" : q.fl & 2 ? "stacked" : "standard";
        std::string ax = "<c:axId val=\"111\"/><c:axId val=\"112\"/>";
        if (kind == "bar") plot += std::string("<c:barChart><c:barDir val=\"") + (q.fl & 1 ? "bar" : "col") + "\"/><c:grouping val=\"" + (q.fl & 6 ? group : "clustered") + "\"/><c:varyColors val=\"0\"/>" + sx + "<c:gapWidth val=\"" + N(std::min(500, std::max(0, q.gap))) + "\"/>" + (q.fl & 6 ? "<c:overlap val=\"100\"/>" : "") + ax + "</c:barChart>";
        else if (kind == "line") plot += std::string("<c:lineChart><c:grouping val=\"") + group + "\"/><c:varyColors val=\"0\"/>" + sx + "<c:marker val=\"1\"/>" + ax + "</c:lineChart>";
        else if (kind == "area") plot += std::string("<c:areaChart><c:grouping val=\"") + group + "\"/><c:varyColors val=\"0\"/>" + sx + ax + "</c:areaChart>";
        else if (kind == "pie") { plot += "<c:pieChart><c:varyColors val=\"1\"/>" + sx + "<c:firstSliceAng val=\"0\"/></c:pieChart>"; round = true; }
        else if (kind == "doughnut") { plot += "<c:doughnutChart><c:varyColors val=\"1\"/>" + sx + "<c:firstSliceAng val=\"0\"/><c:holeSize val=\"" + N(std::min(90, std::max(10, q.pie))) + "\"/></c:doughnutChart>"; round = true; }
        else if (kind == "scatter") { plot += "<c:scatterChart><c:scatterStyle val=\"lineMarker\"/><c:varyColors val=\"0\"/>" + sx + ax + "</c:scatterChart>"; xy = true; }
        else { plot += "<c:radarChart><c:radarStyle val=\"marker\"/><c:varyColors val=\"0\"/>" + sx + ax + "</c:radarChart>"; radar = true; }
    }
    if (!used) return "";
    bool flat = groups[0].kind == "bar" && groups[0].fl & 1;
    if (!round) {
        std::string t0 = axis[0].empty() ? "" : rich(axis[0]), t1 = axis[1].empty() ? "" : rich(axis[1]);
        std::string head = "<c:scaling><c:orientation val=\"minMax\"/></c:scaling><c:delete val=\"0\"/>";
        std::string first = "<c:axId val=\"111\"/>" + head + "<c:axPos val=\"" + (flat ? "l" : "b") + "\"/>" + t0 + "<c:numFmt formatCode=\"General\" sourceLinked=\"1\"/><c:majorTickMark val=\"out\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"nextTo\"/><c:crossAx val=\"112\"/><c:crosses val=\"autoZero\"/>";
        plot += xy ? "<c:valAx>" + first + "<c:crossBetween val=\"midCat\"/></c:valAx>" : "<c:catAx>" + first + "<c:auto val=\"1\"/><c:lblAlgn val=\"ctr\"/><c:lblOffset val=\"100\"/><c:noMultiLvlLbl val=\"0\"/></c:catAx>";
        plot += "<c:valAx><c:axId val=\"112\"/>" + head + "<c:axPos val=\"" + (flat ? "b" : "l") + "\"/><c:majorGridlines/>" + t1 + "<c:numFmt formatCode=\"General\" sourceLinked=\"1\"/><c:majorTickMark val=\"out\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"nextTo\"/><c:crossAx val=\"111\"/><c:crosses val=\"autoZero\"/><c:crossBetween val=\"" + (xy ? "midCat" : "between") + "\"/></c:valAx>";
    }
    return std::string(kHead) + "<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"" + kNsRel + "\"><c:chart>" + (title.empty() ? "" : rich(title)) + "<c:autoTitleDeleted val=\"" + (title.empty() ? "1" : "0") + "\"/><c:plotArea><c:layout/>" + plot + "</c:plotArea>" +
        (legend ? "<c:legend><c:legendPos val=\"r\"/><c:overlay val=\"0\"/></c:legend>" : "") + "<c:plotVisOnly val=\"1\"/><c:dispBlanksAs val=\"gap\"/></c:chart></c:chartSpace>";
}

// ---------------------------------------------------------------- the whole workbook
bool Book::Go(const std::string& password) {
    if (!file_.Read("Workbook", s_) && !file_.Read("Book", s_)) { out_.error = "It is not an Excel workbook, or it is damaged."; return false; }
    Split();
    if (r_.empty() || r_[0].id != 0x809) { out_.error = "It is not an Excel workbook that can be read here."; return false; }
    int ver = At(0).U16(0);
    b8_ = ver == 0x600;
    if (ver != 0x600 && ver != 0x500) { out_.error = "It was made by an Excel older than Excel 95. Open it in Excel and save it as an Excel Workbook (.xlsx)."; return false; }
    if (!Unlock(password)) return false;
    Globals();
    int n = 0;
    for (auto& s : sheets_) if (s.type == 0 || s.type == 2) s.part = "xl/worksheets/sheet" + N(++n) + ".xml";
        else out_.Lose("the macro sheet \"" + s.name + "\"");
    if (!n) { out_.error = "No sheet could be found in it. It may be damaged."; return false; }
    if (file_.Has("_VBA_PROJECT_CUR")) out_.Lose("macros");
    int outer = 0;
    std::string external;
    for (auto& s : sups_) if (s.kind == 1) s.number = ++outer;
    // styles need the number of each XF before the sheets, and the sheets add conditional looks to them
    size_t keep = out_.parts.size();
    Styles();
    out_.parts.resize(keep);
    std::string sheets;
    int at = 0;
    for (auto& s : sheets_) {
        if (s.part.empty()) continue;
        SheetPart(s, ++at);
        std::string id = "rId" + N(++wbRid_);
        wbRels_ += "<Relationship Id=\"" + id + "\" Type=\"" + kNsRel + "/worksheet\" Target=\"worksheets/sheet" + N(at) + ".xml\"/>";
        sheets += "<sheet name=\"" + Esc(s.name) + "\" sheetId=\"" + N(at) + "\"" + (s.hidden == 1 ? " state=\"hidden\"" : s.hidden == 2 ? " state=\"veryHidden\"" : "") + " r:id=\"" + id + "\"/>";
    }
    Styles();
    auto rel = [&](const std::string& type, const std::string& target) { std::string id = "rId" + N(++wbRid_); wbRels_ += "<Relationship Id=\"" + id + "\" Type=\"" + kNsRel + "/" + type + "\" Target=\"" + target + "\"/>"; return id; };
    rel("styles", "styles.xml");
    Type("xl/styles.xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml");
    std::string sst = std::string(kHead) + "<sst xmlns=\"" + kNsMain + "\" uniqueCount=\"" + N(strings_.size()) + "\">";
    for (auto& s : strings_) sst += s;
    out_.Add("xl/sharedStrings.xml", sst + "</sst>");
    rel("sharedStrings", "sharedStrings.xml");
    Type("xl/sharedStrings.xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.sharedStrings+xml");
    for (auto& s : sups_) if (s.kind == 1) {
        std::string part = "externalLinks/externalLink" + N(s.number) + ".xml", x = std::string(kHead) + "<externalLink xmlns=\"" + kNsMain + "\"><externalBook xmlns:r=\"" + kNsRel + "\" r:id=\"rId1\"><sheetNames>", t;
        for (auto& q : s.sheets) x += "<sheetName val=\"" + Esc(q) + "\"/>";
        x += "</sheetNames>";
        if (!s.names.empty()) { std::string d; std::set<std::string> have; for (auto& q : s.names) if (!q.empty() && have.insert(q).second) d += "<definedName name=\"" + Esc(q) + "\"/>"; if (!d.empty()) x += "<definedNames>" + d + "</definedNames>"; }
        out_.Add("xl/" + part, x + "</externalBook></externalLink>");
        Type("xl/" + part, "application/vnd.openxmlformats-officedocument.spreadsheetml.externalLink+xml");
        for (char c : s.target) { if (c == '\\') t += '/'; else if (c == ' ') t += "%20"; else t += c; }
        if (t.size() > 1 && t[1] == ':') t = "file:///" + t;
        else if (t.compare(0, 2, "//") == 0) t = "file:" + t;
        out_.Add("xl/externalLinks/_rels/externalLink" + N(s.number) + ".xml.rels", std::string(kHead) + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"" + kNsRel + "/externalLinkPath\" Target=\"" + Esc(t.empty() ? "unknown.xls" : t) + "\" TargetMode=\"External\"/></Relationships>");
        external += "<externalReference r:id=\"" + rel("externalLink", part) + "\"/>";
    }
    std::string names;
    std::set<std::pair<int, std::string>> have;
    for (auto& nm : names_) {
        if (nm.fn || nm.name.empty()) continue;
        Bytes b = At(nm.rec);
        size_t len = b.U16(4), p = b8_ ? 14 + 1 + (size_t)(b.U8(14) & 1 ? 2 : 1) * b.U8(3) : 14 + (size_t)b.U8(3);
        std::string f;
        if (!len || !Decode(b, p, len, 0, 0, f, true)) continue;
        int sheet = -1;
        if (nm.sheet >= 0) { if (nm.sheet >= (int)sheets_.size() || sheets_[nm.sheet].part.empty()) continue; sheet = 0; for (int i = 0; i < nm.sheet; ++i) sheet += !sheets_[i].part.empty(); }
        std::string low = nm.name;
        for (auto& c : low) if (c >= 'A' && c <= 'Z') c += 32;
        if (!have.insert({sheet, low}).second) continue;
        names += "<definedName name=\"" + Esc(nm.name) + "\"" + (sheet >= 0 ? " localSheetId=\"" + N(sheet) + "\"" : "") + (nm.hidden || nm.name == "_xlnm._FilterDatabase" ? " hidden=\"1\"" : "") + ">" + Esc(f) + "</definedName>";
    }
    out_.Add("xl/workbook.xml", std::string(kHead) + "<workbook xmlns=\"" + kNsMain + "\" xmlns:r=\"" + kNsRel + "\"><workbookPr" + (date1904_ ? " date1904=\"1\"" : "") + "/>" + (lockedBook_ ? "<workbookProtection lockStructure=\"1\"/>" : "") + "<bookViews><workbookView/></bookViews><sheets>" + sheets + "</sheets>" +
        (external.empty() ? "" : "<externalReferences>" + external + "</externalReferences>") + (names.empty() ? "" : "<definedNames>" + names + "</definedNames>") + "</workbook>");
    Type("xl/workbook.xml", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml");
    const char* kRels = "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
    out_.Add("xl/_rels/workbook.xml.rels", std::string(kHead) + kRels + wbRels_ + "</Relationships>");
    out_.Add("_rels/.rels", std::string(kHead) + kRels + "<Relationship Id=\"rId1\" Type=\"" + kNsRel + "/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
    out_.parts.insert(out_.parts.begin(), {"[Content_Types].xml", std::string(kHead) + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>" + types_ + "</Types>"});
    if (oldFormulas_) out_.Lose(N(oldFormulas_) + (oldFormulas_ == 1 ? " formula that" : " formulas that") + " could not be read; the last result stands in the cell" + (oldFormulas_ == 1 ? "" : "s"));
    return true;
}

}  // namespace

bool FromXls(const Store& f, const std::string& password, Result& r) { return Book(f, r).Go(password); }

}  // namespace old
