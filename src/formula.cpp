#include "formula.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cwctype>
#include <map>
#include <unordered_map>

namespace xl {

// ---------------------------------------------------------------- text helpers
static std::wstring Fold(const std::wstring& s) {
    std::wstring o = s;
    for (auto& c : o) c = (wchar_t)towlower(c);
    return o;
}
static std::wstring Upper(const std::wstring& s) {
    std::wstring o = s;
    for (auto& c : o) c = (wchar_t)towupper(c);
    return o;
}
bool SameText(const std::wstring& a, const std::wstring& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (a[i] != b[i] && towlower(a[i]) != towlower(b[i])) return false;
    return true;
}
static int CompareText(const std::wstring& a, const std::wstring& b) {
    if (SameText(a, b)) return 0;
    int r = CompareStringEx(LOCALE_NAME_USER_DEFAULT, LINGUISTIC_IGNORECASE, a.c_str(), (int)a.size(), b.c_str(), (int)b.size(),
                            nullptr, nullptr, 0);
    if (r == 0) return a < b ? -1 : 1;
    return r - 2;  // CSTR_EQUAL
}

std::wstring ColName(int c) {
    std::wstring s;
    for (++c; c > 0; c = (c - 1) / 26) s.insert(s.begin(), (wchar_t)(L'A' + (c - 1) % 26));
    return s;
}
std::wstring Addr(int r, int c) { return ColName(c) + std::to_wstring(r + 1); }
std::wstring RangeName(int r1, int c1, int r2, int c2) {
    if (r1 == r2 && c1 == c2) return Addr(r1, c1);
    return Addr(r1, c1) + L":" + Addr(r2, c2);
}

// ---------------------------------------------------------------- tokens
enum TK { TK_END, TK_NUM, TK_STR, TK_ERR, TK_REF, TK_NAME, TK_FUNC, TK_OP, TK_BAD, TK_CANNOT };
struct Part { int r = -1, c = -1; bool ar = false, ac = false; };  // r or c is -1 in A:A and 1:1
struct Token {
    TK k = TK_END;
    size_t b = 0, e = 0;
    std::wstring s;       // text, name, operator
    double n = 0;
    bool space = false;   // white space before it
    // references
    bool hasSheet = false, range = false, dead = false;  // dead: Sheet1!#REF!
    std::wstring sheet;
    size_t refAt = 0;     // where the reference starts after the sheet name
    Part p1, p2;
};

static bool IdentStart(wchar_t c) { return iswalpha(c) || c == L'_' || c == L'\\' || c > 0x7F; }
static bool IdentChar(wchar_t c) { return iswalnum(c) || c == L'_' || c == L'.' || c == L'\\' || c == L'?' || c > 0x7F; }
static bool Letter(wchar_t c) { return (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'); }
static bool Digit(wchar_t c) { return c >= L'0' && c <= L'9'; }

// A1, $A$1, A, $A, 1, $1 at position i
static bool ReadPart(const std::wstring& f, size_t& i, Part& p) {
    size_t k = i;
    p = Part();
    bool d = k < f.size() && f[k] == L'$';
    if (d) ++k;
    size_t a = k;
    int c = 0;
    while (k < f.size() && Letter(f[k]) && k - a < 4) { c = c * 26 + (towupper(f[k]) - L'A' + 1); ++k; }
    bool letters = k > a;
    if (letters) {
        if (k - a > 3 || c > kMaxCol) return false;
        p.c = c - 1;
        p.ac = d;
        d = k < f.size() && f[k] == L'$';
        if (d) ++k;
    }
    a = k;
    long long r = 0;
    while (k < f.size() && Digit(f[k]) && k - a < 8) { r = r * 10 + (f[k] - L'0'); ++k; }
    if (k > a) {
        if (r < 1 || r > kMaxRow) return false;
        p.r = (int)r - 1;
        p.ar = d;
    } else if (d) return false;
    if (p.r < 0 && p.c < 0) return false;
    if (k < f.size() && (IdentChar(f[k]) || f[k] == L'$')) return false;
    i = k;
    return true;
}

static bool ReadRef(const std::wstring& f, size_t& i, Token& t) {
    size_t k = i;
    if (!ReadPart(f, k, t.p1)) return false;
    bool cell = t.p1.r >= 0 && t.p1.c >= 0;
    if (k < f.size() && f[k] == L':') {
        size_t j = k + 1;
        Part q;
        if (ReadPart(f, j, q) && (q.r >= 0) == (t.p1.r >= 0) && (q.c >= 0) == (t.p1.c >= 0) &&
            !(j < f.size() && (f[j] == L'(' || f[j] == L'!'))) {
            t.p2 = q;
            t.range = true;
            i = j;
            return true;
        }
    }
    if (!cell) return false;
    if (k < f.size() && (f[k] == L'(' || f[k] == L'!')) return false;
    t.p2 = t.p1;
    i = k;
    return true;
}

static Token Next(const std::wstring& f, size_t& i) {
    Token t;
    while (i < f.size() && (f[i] == L' ' || f[i] == L'\t' || f[i] == L'\r' || f[i] == L'\n' || f[i] == 0xA0)) { ++i; t.space = true; }
    t.b = i;
    auto done = [&](TK k) { t.k = k; t.e = i; return t; };
    if (i >= f.size()) return done(TK_END);
    wchar_t c = f[i];
    if (c == L'"') {
        for (++i; i < f.size(); ++i) {
            if (f[i] == L'"') {
                if (i + 1 < f.size() && f[i + 1] == L'"') { t.s += L'"'; ++i; continue; }
                ++i;
                return done(TK_STR);
            }
            t.s += f[i];
        }
        return done(TK_BAD);
    }
    if (c == L'#') {
        for (int e = 1; e <= E_CALC; ++e) {
            std::wstring w = ErrText(e);
            if (f.size() - i >= w.size() && SameText(f.substr(i, w.size()), w)) { i += w.size(); t.n = e; return done(TK_ERR); }
        }
        ++i;
        t.s = L"spilled ranges (#)";
        return done(TK_CANNOT);
    }
    // a sheet name before "!"
    if (c == L'\'') {
        size_t k = i + 1;
        std::wstring name;
        bool closed = false;
        for (; k < f.size(); ++k) {
            if (f[k] == L'\'') {
                if (k + 1 < f.size() && f[k + 1] == L'\'') { name += L'\''; ++k; continue; }
                closed = true;
                ++k;
                break;
            }
            name += f[k];
        }
        if (!closed || k >= f.size() || f[k] != L'!') { i = f.size(); return done(TK_BAD); }
        t.hasSheet = true;
        t.sheet = name;
        i = k + 1;
    } else if (c == L'[') {
        // [1]Sheet1!A1: another workbook. Anything else in brackets belongs to a table.
        size_t k = f.find(L'!', i);
        while (i < f.size() && f[i] != L']') ++i;
        if (i < f.size()) ++i;
        if (k != std::wstring::npos) {
            while (i < f.size() && (IdentChar(f[i]) || f[i] == L'!' || f[i] == L'$' || f[i] == L':')) ++i;
            t.s = L"links to other workbooks";
        } else t.s = L"table references";
        return done(TK_CANNOT);
    } else if (IdentStart(c) || Digit(c)) {
        size_t k = i;
        while (k < f.size() && IdentChar(f[k])) ++k;
        if (k < f.size() && f[k] == L'!' && k > i) {
            t.hasSheet = true;
            t.sheet = f.substr(i, k - i);
            i = k + 1;
        } else if (k < f.size() && f[k] == L':') {
            size_t j = k + 1;
            while (j < f.size() && IdentChar(f[j])) ++j;
            if (j < f.size() && f[j] == L'!') {
                i = j + 1;
                while (i < f.size() && (IdentChar(f[i]) || f[i] == L'$' || f[i] == L':')) ++i;
                t.s = L"references to several sheets at once";
                return done(TK_CANNOT);
            }
        }
    }
    if (t.hasSheet) {
        t.refAt = i;
        if (t.sheet.find(L'[') != std::wstring::npos) {
            while (i < f.size() && (IdentChar(f[i]) || f[i] == L'$' || f[i] == L':' || f[i] == L'#' || f[i] == L'!')) ++i;
            t.s = L"links to other workbooks";
            return done(TK_CANNOT);
        }
        if (f.compare(i, 5, L"#REF!") == 0) { i += 5; t.dead = true; return done(TK_REF); }
        if (ReadRef(f, i, t)) {
            if (t.sheet.find(L':') != std::wstring::npos) { t.s = L"references to several sheets at once"; return done(TK_CANNOT); }
            return done(TK_REF);
        }
        size_t k = i;
        while (i < f.size() && IdentChar(f[i])) ++i;
        if (i == k) return done(TK_BAD);
        t.s = f.substr(k, i - k);
        return done(TK_NAME);
    }
    t.refAt = i;
    if (c == L'$' || Letter(c) || Digit(c)) if (ReadRef(f, i, t)) return done(TK_REF);
    if (Digit(c) || (c == L'.' && i + 1 < f.size() && Digit(f[i + 1]))) {
        size_t k = i;
        while (k < f.size() && Digit(f[k])) ++k;
        if (k < f.size() && f[k] == L'.') { ++k; while (k < f.size() && Digit(f[k])) ++k; }
        if (k < f.size() && (f[k] == L'e' || f[k] == L'E')) {
            size_t j = k + 1;
            if (j < f.size() && (f[j] == L'+' || f[j] == L'-')) ++j;
            if (j < f.size() && Digit(f[j])) { while (j < f.size() && Digit(f[j])) ++j; k = j; }
        }
        t.n = wcstod(f.substr(i, k - i).c_str(), nullptr);
        i = k;
        return done(TK_NUM);
    }
    if (IdentStart(c)) {
        size_t k = i;
        while (i < f.size() && IdentChar(f[i])) ++i;
        t.s = f.substr(k, i - k);
        if (i < f.size() && f[i] == L'(') return done(TK_FUNC);
        if (i < f.size() && f[i] == L'[') {
            int depth = 0;
            for (; i < f.size(); ++i) {
                if (f[i] == L'[') ++depth;
                else if (f[i] == L']' && --depth == 0) { ++i; break; }
            }
            t.s = L"table references";
            return done(TK_CANNOT);
        }
        return done(TK_NAME);
    }
    ++i;
    t.s = std::wstring(1, c);
    if ((c == L'<' && i < f.size() && (f[i] == L'=' || f[i] == L'>')) || (c == L'>' && i < f.size() && f[i] == L'=')) t.s += f[i++];
    if (wcschr(L"+-*/^&=<>%(),;{}:@", c)) return done(TK_OP);
    return done(TK_BAD);
}

bool ParseRange(const std::wstring& s, int& r1, int& c1, int& r2, int& c2) {
    size_t i = 0;
    Token t;
    if (!ReadRef(s, i, t) || i != s.size()) return false;
    r1 = t.p1.r < 0 ? 0 : t.p1.r;
    r2 = t.p2.r < 0 ? kMaxRow - 1 : t.p2.r;
    c1 = t.p1.c < 0 ? 0 : t.p1.c;
    c2 = t.p2.c < 0 ? kMaxCol - 1 : t.p2.c;
    if (r1 > r2) std::swap(r1, r2);
    if (c1 > c2) std::swap(c1, c2);
    return true;
}
bool ParseAddr(const std::wstring& s, int& r, int& c) {
    size_t i = 0;
    Part p;
    if (!ReadPart(s, i, p) || i != s.size() || p.r < 0 || p.c < 0) return false;
    r = p.r;
    c = p.c;
    return true;
}

// ---------------------------------------------------------------- changing the text of formulas
static std::wstring PartText(const Part& p) {
    std::wstring s;
    if (p.c >= 0) s += (p.ac ? L"$" : L"") + ColName(p.c);
    if (p.r >= 0) s += (p.ar ? L"$" : L"") + std::to_wstring(p.r + 1);
    return s;
}
static std::wstring RefText(const Token& t) { return t.range ? PartText(t.p1) + L":" + PartText(t.p2) : PartText(t.p1); }

// change() gives the new text of a token, or false to leave it
static std::wstring Rewrite(const std::wstring& f, const std::function<bool(const Token&, std::wstring&)>& change) {
    std::wstring out;
    size_t i = 0, copied = 0;
    for (;;) {
        Token t = Next(f, i);
        if (t.k == TK_END) break;
        std::wstring n;
        if (change(t, n)) {
            out += f.substr(copied, t.b - copied) + n;
            copied = t.e;
        }
    }
    return out + f.substr(copied);
}

std::wstring MoveFormula(const std::wstring& text, int dr, int dc) {
    if (!dr && !dc) return text;
    return Rewrite(text, [&](const Token& t, std::wstring& n) {
        if (t.k != TK_REF || t.dead) return false;
        Token m = t;
        bool ok = true;
        for (Part* p : {&m.p1, &m.p2}) {
            if (p->r >= 0 && !p->ar) { p->r += dr; ok &= p->r >= 0 && p->r < kMaxRow; }
            if (p->c >= 0 && !p->ac) { p->c += dc; ok &= p->c >= 0 && p->c < kMaxCol; }
        }
        n = text.substr(t.b, t.refAt - t.b) + (ok ? RefText(m) : L"#REF!");
        return true;
    });
}

bool ShiftSpan(int& a, int& b, int at, int count, int limit) {
    if (count > 0) {
        if (a >= at) a += count;
        if (b >= at) b += count;
        if (a >= limit) return false;
        if (b >= limit) b = limit - 1;
        return true;
    }
    int n = -count, end = at + n;  // [at, end) goes away
    if (a >= at && b < end) return false;
    if (a >= end) a -= n; else if (a >= at) a = at;
    if (b >= end) b -= n; else if (b >= at) b = at - 1;
    return true;
}

std::wstring ShiftFormula(const std::wstring& text, bool ownSheet, const std::wstring& sheetName, bool rows, int at, int count) {
    return Rewrite(text, [&](const Token& t, std::wstring& n) {
        if (t.k != TK_REF || t.dead) return false;
        if (t.hasSheet ? !SameText(t.sheet, sheetName) : !ownSheet) return false;
        Token m = t;
        int& a = rows ? m.p1.r : m.p1.c;
        int& b = rows ? m.p2.r : m.p2.c;
        if (a < 0 || b < 0) return false;  // whole columns when rows move, and the other way round
        bool swapped = a > b;
        if (swapped) std::swap(a, b);
        bool ok = ShiftSpan(a, b, at, count, rows ? kMaxRow : kMaxCol);
        if (swapped) std::swap(a, b);
        n = text.substr(t.b, t.refAt - t.b) + (ok ? RefText(m) : L"#REF!");
        return true;
    });
}

std::wstring FollowMove(const std::wstring& text, bool ownSheet, const std::wstring& sheetName, int r1, int c1, int r2, int c2, int dr, int dc) {
    return Rewrite(text, [&](const Token& t, std::wstring& n) {
        if (t.k != TK_REF || t.dead || t.p1.r < 0 || t.p1.c < 0) return false;
        if (t.hasSheet ? !SameText(t.sheet, sheetName) : !ownSheet) return false;
        for (const Part* p : {&t.p1, &t.p2}) if (p->r < r1 || p->r > r2 || p->c < c1 || p->c > c2) return false;
        Token m = t;
        for (Part* p : {&m.p1, &m.p2}) { p->r += dr; p->c += dc; }
        n = text.substr(t.b, t.refAt - t.b) + RefText(m);
        return true;
    });
}

std::wstring QuoteSheet(const std::wstring& name) {
    bool plain = !name.empty() && !Digit(name[0]);
    for (wchar_t c : name) if (!(iswalnum(c) || c == L'_' || c == L'.')) plain = false;
    for (wchar_t c : name) if (c > 0x7F && !iswalpha(c)) plain = false;  // vowel signs and the like
    int r, c;
    if (plain && ParseAddr(name, r, c)) plain = false;
    std::wstring u = Upper(name);
    if (plain && (u == L"R" || u == L"C" || (u.size() > 1 && (u[0] == L'R' || u[0] == L'C') && Digit(u[1])))) plain = false;
    if (plain) return name;
    std::wstring o = L"'";
    for (wchar_t ch : name) { o += ch; if (ch == L'\'') o += ch; }
    return o + L"'";
}

std::wstring RenameSheetIn(const std::wstring& text, const std::wstring& from, const std::wstring& to) {
    return Rewrite(text, [&](const Token& t, std::wstring& n) {
        if (!t.hasSheet || !SameText(t.sheet, from) || (t.k != TK_REF && t.k != TK_NAME)) return false;
        if (to.empty()) { n = L"#REF!"; return true; }
        n = QuoteSheet(to) + L"!" + text.substr(t.refAt, t.e - t.refAt);
        return true;
    });
}

// ---------------------------------------------------------------- function names
// Functions newer than the file format are written with a prefix.
static const wchar_t* kNewFns[] = {
    L"ACOT", L"AGGREGATE", L"ARABIC", L"BASE", L"BETA.DIST", L"BINOM.DIST", L"BITAND", L"BITOR", L"CEILING.MATH", L"CEILING.PRECISE",
    L"CHISQ.DIST", L"COMBINA", L"CONCAT", L"CONFIDENCE.NORM", L"COVARIANCE.P", L"COVARIANCE.S", L"DAYS", L"DECIMAL", L"ENCODEURL",
    L"EXPON.DIST", L"F.DIST", L"FLOOR.MATH", L"FLOOR.PRECISE", L"FORECAST.LINEAR", L"FORMULATEXT", L"IFNA", L"IFS", L"ISFORMULA", L"ISOWEEKNUM",
    L"MAXIFS", L"MINIFS", L"MODE.MULT", L"MODE.SNGL", L"NEGBINOM.DIST", L"NORM.DIST", L"NORM.INV", L"NORM.S.DIST", L"NORM.S.INV",
    L"NUMBERVALUE", L"PDURATION", L"PERCENTILE.EXC", L"PERCENTILE.INC", L"PERCENTRANK.EXC", L"PERCENTRANK.INC", L"POISSON.DIST",
    L"QUARTILE.EXC", L"QUARTILE.INC", L"RANK.AVG", L"RANK.EQ", L"RRI", L"SHEET", L"SHEETS", L"STDEV.P", L"STDEV.S", L"SWITCH",
    L"T.DIST", L"TEXTAFTER", L"TEXTBEFORE", L"TEXTJOIN", L"UNICHAR", L"UNICODE", L"VAR.P", L"VAR.S", L"XLOOKUP", L"XMATCH", L"XOR"};
static const wchar_t* kSeveral[] = {L"FILTER", L"SORT", L"SORTBY", L"UNIQUE", L"SEQUENCE", L"RANDARRAY", L"LET", L"LAMBDA", L"TEXTSPLIT",
    L"VSTACK", L"HSTACK", L"TAKE", L"DROP", L"CHOOSECOLS", L"CHOOSEROWS", L"TOCOL", L"TOROW", L"WRAPROWS", L"WRAPCOLS", L"EXPAND",
    L"BYROW", L"BYCOL", L"MAP", L"REDUCE", L"SCAN", L"MAKEARRAY", L"GROUPBY", L"PIVOTBY", L"TRANSPOSE", L"MMULT", L"FREQUENCY", L"LINEST"};
// Functions of Excel that Sheet cannot calculate (others are unknown to Excel too).
static const wchar_t* kKnown =
    L" ACCRINT AREAS ASC BESSELI BESSELJ BESSELK BESSELY BETADIST BETAINV BIN2HEX BINOMDIST BYCOL BYROW CELL "
    L"CHIDIST CHITEST COMPLEX CONFIDENCE COUPDAYS CRITBINOM CUBEVALUE DAVERAGE DB "
    L"DCOUNT DCOUNTA DELTA DGET DISC DMAX DMIN DOLLAR DOLLARDE DPRODUCT DSUM DURATION DVAR "
    L"ERF ERFC ERROR.TYPE EUROCONVERT EXPONDIST FDIST FINV FISHER GAMMADIST GAMMALN GETPIVOTDATA GROWTH "
    L"HEX2BIN HYPGEOMDIST IMAGE IMSUM INFO INTRATE ISPMT JIS LOGEST LOGINV "
    L"MDETERM MDURATION MINVERSE MULTINOMIAL ODDFPRICE "
    L"PHONETIC POISSON PRICE PROB RECEIVED RTD SERIESSUM "
    L"TBILLEQ TDIST TINV TREND TTEST VDB WEBSERVICE WEIBULL YIELD ZTEST STDEVA "
    L"VARA STDEVPA VARPA CHOOSE.COLS TRANSLATE DETECTLANGUAGE REGEXTEST REGEXEXTRACT REGEXREPLACE STOCKHISTORY COPILOT PY ";

static bool InList(const std::wstring& up, const wchar_t* const* list, size_t n) {
    for (size_t i = 0; i < n; ++i) if (up == list[i]) return true;
    return false;
}
static std::wstring BareName(const std::wstring& name) {
    std::wstring u = Upper(name);
    if (u.compare(0, 6, L"_XLFN.") == 0) u = u.substr(6);
    if (u.compare(0, 6, L"_XLWS.") == 0) u = u.substr(6);
    return u;
}

std::wstring ShownFormula(const std::wstring& f) {
    if (f.find(L"_xl") == std::wstring::npos && f.find(L"_XL") == std::wstring::npos) return f;
    return Rewrite(f, [&](const Token& t, std::wstring& n) {
        if (t.k != TK_FUNC) return false;
        n = BareName(t.s);
        return n.size() != t.s.size();
    });
}

std::wstring FileFormula(const std::wstring& typed) {
    std::wstring s = Rewrite(typed, [&](const Token& t, std::wstring& n) {
        if (t.k == TK_FUNC) {
            n = BareName(t.s);
            if (InList(n, kNewFns, sizeof(kNewFns) / sizeof(*kNewFns))) n = L"_xlfn." + n;
            return true;
        }
        if (t.k == TK_REF && !t.dead) { n = typed.substr(t.b, t.refAt - t.b) + RefText(t); return true; }
        if (t.k == TK_NAME && !t.hasSheet) {
            std::wstring u = Upper(t.s);
            if (u == L"TRUE" || u == L"FALSE") { n = u; return true; }
        }
        return false;
    });
    while (!s.empty() && iswspace(s.back())) s.pop_back();
    return s;
}

bool GivesSeveralCells(const std::wstring& typed) {
    size_t i = 0;
    for (;;) {
        Token t = Next(typed, i);
        if (t.k == TK_END) return false;
        if (t.k == TK_FUNC && InList(BareName(t.s), kSeveral, sizeof(kSeveral) / sizeof(*kSeveral))) return true;
    }
}

// ---------------------------------------------------------------- the tree
enum NK { N_VALUE, N_REF, N_FUNC, N_BIN, N_NEG, N_PLUS, N_PCT, N_AT, N_ARRAY, N_MISSING, N_SPAN };  // N_SPAN: A1:INDEX(...)
enum OP { O_ADD, O_SUB, O_MUL, O_DIV, O_POW, O_CAT, O_EQ, O_NE, O_LT, O_LE, O_GT, O_GE };
struct Arr {
    int rows = 0, cols = 0;
    std::vector<Value> v;
    Value& At(int r, int c) { return v[(size_t)r * cols + c]; }
    const Value& At(int r, int c) const { return v[(size_t)r * cols + c]; }
};
struct Res {
    enum K { ONE, RANGE, ARRAY } k = ONE;
    Value v;
    Ref ref;
    std::shared_ptr<Arr> a;
    bool missing = false;
    Res() {}
    Res(Value x) : v(std::move(x)) {}
    static Res Range(const Ref& r) { Res x; x.k = RANGE; x.ref = r; return x; }
    static Res Array(std::shared_ptr<Arr> a) { Res x; x.k = ARRAY; x.a = std::move(a); return x; }
};
struct Eval;
typedef Res (*Fn)(Eval&, std::vector<Res>&);
struct FnInfo { Fn fn; int lo, hi; bool scalar; bool isVolatile; };

struct Node {
    NK k = N_VALUE;
    Value v;
    Ref ref;
    int op = 0;
    const FnInfo* fn = nullptr;
    std::wstring name;
    std::vector<std::shared_ptr<Node>> a;
    std::shared_ptr<Arr> arr;
};
typedef std::shared_ptr<Node> NodeP;

static const std::map<std::wstring, FnInfo>& Functions();

// ---------------------------------------------------------------- reading a formula
struct Parser {
    const std::wstring& f;
    const CellSource& src;
    Compiled& out;
    int sheet;
    int depth;
    size_t i = 0;
    Token t;
    int nest = 0;
    Parser(const std::wstring& text, const CellSource& s, Compiled& o, int sh, int d) : f(text), src(s), out(o), sheet(sh), depth(d) { Go(); }
    void Go() { t = Next(f, i); }
    bool Is(const wchar_t* op) const { return t.k == TK_OP && t.s == op; }
    NodeP Fail(const std::wstring& why) { if (out.problem.empty()) out.problem = why; return nullptr; }
    NodeP Cannot(const std::wstring& what) {
        if (out.cannot.empty()) out.cannot = what;
        auto n = std::make_shared<Node>();
        n->v = Value::Error(E_NAME);
        return n;
    }
    NodeP Bin(int op, NodeP a, NodeP b) {
        if (!a || !b) return nullptr;
        auto n = std::make_shared<Node>();
        n->k = N_BIN;
        n->op = op;
        n->a = {a, b};
        return n;
    }
    NodeP Expr() {
        if (++nest > 200) return Fail(L"The formula is too deep.");
        NodeP a = Cat();
        while (a && t.k == TK_OP) {
            int op = t.s == L"=" ? O_EQ : t.s == L"<>" ? O_NE : t.s == L"<" ? O_LT : t.s == L"<=" ? O_LE : t.s == L">" ? O_GT : t.s == L">=" ? O_GE : -1;
            if (op < 0) break;
            Go();
            a = Bin(op, a, Cat());
        }
        --nest;
        return a;
    }
    NodeP Cat() { NodeP a = Add(); while (a && Is(L"&")) { Go(); a = Bin(O_CAT, a, Add()); } return a; }
    NodeP Add() {
        NodeP a = Mul();
        while (a && (Is(L"+") || Is(L"-"))) { int op = t.s == L"+" ? O_ADD : O_SUB; Go(); a = Bin(op, a, Mul()); }
        return a;
    }
    NodeP Mul() {
        NodeP a = Pow();
        while (a && (Is(L"*") || Is(L"/"))) { int op = t.s == L"*" ? O_MUL : O_DIV; Go(); a = Bin(op, a, Pow()); }
        return a;
    }
    NodeP Pow() { NodeP a = Unary(); while (a && Is(L"^")) { Go(); a = Bin(O_POW, a, Unary()); } return a; }
    NodeP Unary() {
        NK k = Is(L"-") ? N_NEG : Is(L"+") ? N_PLUS : Is(L"@") ? N_AT : N_VALUE;
        if (k == N_VALUE) return Percent();
        if (++nest > 200) return Fail(L"The formula is too deep.");
        Go();
        NodeP a = Unary();
        --nest;
        if (!a) return nullptr;
        auto n = std::make_shared<Node>();
        n->k = k;
        n->a = {a};
        return n;
    }
    NodeP Percent() {
        NodeP a = Primary();
        while (a && Is(L"%")) { Go(); auto n = std::make_shared<Node>(); n->k = N_PCT; n->a = {a}; a = n; }
        while (a && Is(L":")) {  // from one cell to another, which a function finds
            Go();
            NodeP b = Primary();
            if (!b) return nullptr;
            for (auto& x : {a, b}) if (x->k != N_REF && x->k != N_FUNC && x->k != N_SPAN) return Fail(L"There is a mistake in the formula: a colon stands between two cells.");
            auto n = std::make_shared<Node>();
            n->k = N_SPAN;
            n->a = {a, b};
            out.dynamic = out.isVolatile = true;
            a = n;
        }
        // a space between two references is their intersection
        if (a && t.space && a->k == N_REF && t.k == TK_REF) { Go(); return Cannot(L"the intersection of two ranges"); }
        return a;
    }
    NodeP Primary() {
        auto n = std::make_shared<Node>();
        switch (t.k) {
        case TK_NUM: n->v = Value::Num(t.n); Go(); return n;
        case TK_STR: n->v = Value::Str(t.s); Go(); return n;
        case TK_ERR: n->v = Value::Error((int)t.n); Go(); return n;
        case TK_CANNOT: { std::wstring w = t.s; Go(); return Cannot(w); }
        case TK_BAD: return Fail(L"There is a mistake in the formula near: " + f.substr(t.b, 20));
        case TK_END: return Fail(L"The formula is not complete.");
        case TK_REF: {
            int s = t.hasSheet ? src.SheetIndex(t.sheet) : sheet;
            if (t.dead) { n->v = Value::Error(E_REF); Go(); return n; }
            if (s < 0) {
                if (depth == 0) out.unknownName = true;
                std::wstring w = L"a sheet named " + t.sheet;
                Go();
                return Cannot(w);
            }
            n->k = N_REF;
            n->ref.sheet = s;
            n->ref.r1 = t.p1.r < 0 ? 0 : std::min(t.p1.r, t.p2.r);
            n->ref.r2 = t.p1.r < 0 ? kMaxRow - 1 : std::max(t.p1.r, t.p2.r);
            n->ref.c1 = t.p1.c < 0 ? 0 : std::min(t.p1.c, t.p2.c);
            n->ref.c2 = t.p1.c < 0 ? kMaxCol - 1 : std::max(t.p1.c, t.p2.c);
            out.refs.push_back(n->ref);
            Go();
            return n;
        }
        case TK_NAME: {
            std::wstring name = t.s, u = Upper(name);
            int s = t.hasSheet ? src.SheetIndex(t.sheet) : sheet;
            Go();
            if (u == L"TRUE" || u == L"FALSE") { n->v = Value::Bool(u == L"TRUE"); return n; }
            std::wstring to;
            if (!src.NameText(name, s < 0 ? sheet : s, to)) { out.unknownName = true; return Cannot(L"the name " + name); }
            if (depth > 8) return Cannot(L"names inside names");
            // names with relative references depend on the cell; Excel writes them with $ in nearly every file
            Compiled inner;
            Parser p(to, src, inner, s < 0 ? sheet : s, depth + 1);
            NodeP r = p.Expr();
            if (!r || p.t.k != TK_END || !inner.problem.empty()) return Cannot(L"the name " + name);
            if (!inner.cannot.empty()) return Cannot(inner.cannot);
            out.refs.insert(out.refs.end(), inner.refs.begin(), inner.refs.end());
            out.isVolatile |= inner.isVolatile;
            out.dynamic |= inner.dynamic;
            out.random |= inner.random;
            return r;
        }
        case TK_FUNC: {
            std::wstring name = BareName(t.s);
            Go();  // name
            Go();  // (
            n->k = N_FUNC;
            n->name = name;
            size_t before = out.refs.size();
            if (!Is(L")")) {
                for (;;) {
                    // OFFSET does not read the cell it starts from
                    if (name == L"OFFSET" && n->a.size() == 1 && n->a[0]->k == N_REF) out.refs.resize(before);
                    if (Is(L",") || Is(L")")) { auto m = std::make_shared<Node>(); m->k = N_MISSING; n->a.push_back(m); }
                    else { NodeP a = Expr(); if (!a) return nullptr; n->a.push_back(a); }
                    if (Is(L",")) { Go(); continue; }
                    break;
                }
            }
            if (!Is(L")")) return Fail(t.k == TK_END ? L"A closing bracket is missing in the formula." : L"There is a mistake in the formula near: " + f.substr(t.b, 20));
            Go();
            auto& fns = Functions();
            auto it = fns.find(name);
            if (it == fns.end()) {
                bool known = std::wstring(kKnown).find(L" " + name + L" ") != std::wstring::npos ||
                             InList(name, kSeveral, sizeof(kSeveral) / sizeof(*kSeveral)) || InList(name, kNewFns, sizeof(kNewFns) / sizeof(*kNewFns));
                if (!known) out.unknownName = true;
                return Cannot(L"the function " + name);
            }
            int cnt = (int)n->a.size();
            if (cnt < it->second.lo) return Fail(name + L" needs more values between its brackets.");
            if (it->second.hi >= 0 && cnt > it->second.hi) return Fail(name + L" has too many values between its brackets.");
            n->fn = &it->second;
            if (it->second.isVolatile) out.isVolatile = true;
            if (name == L"OFFSET" || name == L"INDIRECT") out.dynamic = true;
            if (name == L"RAND" || name == L"RANDBETWEEN") out.random = true;
            if (name == L"SUBTOTAL") out.hasSubtotal = true;
            return n;
        }
        case TK_OP:
            if (Is(L"(")) {
                Go();
                NodeP a = Expr();
                if (!a) return nullptr;
                if (Is(L",")) {
                    while (Is(L",")) { Go(); if (!Expr()) return nullptr; }
                    if (!Is(L")")) return Fail(L"A closing bracket is missing in the formula.");
                    Go();
                    return Cannot(L"several ranges in one bracket");
                }
                if (!Is(L")")) return Fail(L"A closing bracket is missing in the formula.");
                Go();
                return a;
            }
            if (Is(L"{")) {
                Go();
                n->k = N_ARRAY;
                n->arr = std::make_shared<Arr>();
                int cols = 0, width = -1, rows = 1;
                for (;;) {
                    bool neg = false;
                    while (Is(L"-") || Is(L"+")) { neg ^= Is(L"-"); Go(); }
                    Value v;
                    if (t.k == TK_NUM) v = Value::Num(neg ? -t.n : t.n);
                    else if (t.k == TK_STR) v = Value::Str(t.s);
                    else if (t.k == TK_ERR) v = Value::Error((int)t.n);
                    else if (t.k == TK_NAME && (SameText(t.s, L"TRUE") || SameText(t.s, L"FALSE"))) v = Value::Bool(SameText(t.s, L"TRUE"));
                    else return Fail(L"There is a mistake in the list between { and }.");
                    n->arr->v.push_back(v);
                    ++cols;
                    Go();
                    if (Is(L",")) { Go(); continue; }
                    if (width >= 0 && cols != width) return Fail(L"The rows between { and } are not equally long.");
                    width = cols;
                    if (Is(L";")) { Go(); cols = 0; ++rows; continue; }
                    if (Is(L"}")) { Go(); break; }
                    return Fail(L"There is a mistake in the list between { and }.");
                }
                n->arr->rows = rows;
                n->arr->cols = width;
                return n;
            }
            return Fail(L"There is a mistake in the formula near: " + f.substr(t.b, 20));
        }
        return Fail(L"There is a mistake in the formula.");
    }
};

std::shared_ptr<Compiled> Compile(const std::wstring& text, int sheet, const CellSource& src) {
    auto c = std::make_shared<Compiled>();
    Parser p(text, src, *c, sheet, 0);
    NodeP n = p.Expr();
    if (n && p.t.k != TK_END) p.Fail(L"There is a mistake in the formula near: " + text.substr(p.t.b, 20));
    if (c->problem.empty()) c->root = n;
    return c;
}

// ---------------------------------------------------------------- calculating
struct ColKey {
    int sheet, line, a, b;
    bool column;
    bool operator<(const ColKey& o) const {
        return std::tie(sheet, line, a, b, column) < std::tie(o.sheet, o.line, o.a, o.b, o.column);
    }
};
class LookupCache {
public:
    struct Index { std::unordered_map<double, int> num; std::unordered_map<std::wstring, int> str; };
    std::map<ColKey, Index> m;
};
std::shared_ptr<LookupCache> NewLookupCache() { return std::make_shared<LookupCache>(); }

static Value ToValue(const CV& c) {
    Value v;
    v.t = c.t;
    v.n = c.n;
    if (c.t == V_STR && c.s) v.s = *c.s;
    return v;
}

struct Eval {
    const EvalContext& cx;
    explicit Eval(const EvalContext& c) : cx(c) {}
    const CellSource& Src() const { return *cx.src; }

    Ref Clamp(Ref r) const {  // whole columns and rows end where the sheet's cells end
        int rows, cols;
        if (r.r2 - r.r1 < 1000 && r.c2 - r.c1 < 1000) return r;
        Src().Used(r.sheet, rows, cols);
        if (r.r2 >= rows) r.r2 = std::max(r.r1, rows - 1);
        if (r.c2 >= cols) r.c2 = std::max(r.c1, cols - 1);
        return r;
    }
    std::shared_ptr<Arr> ToArray(const Res& x) const {
        if (x.k == Res::ARRAY) return x.a;
        auto a = std::make_shared<Arr>();
        if (x.k == Res::ONE) { a->rows = a->cols = 1; a->v.push_back(x.v); return a; }
        Ref r = Clamp(x.ref);
        a->rows = r.r2 - r.r1 + 1;
        a->cols = r.c2 - r.c1 + 1;
        if ((double)a->rows * a->cols > 2e7) { a->rows = a->cols = 1; a->v.push_back(Value::Error(E_NUM)); return a; }
        a->v.resize((size_t)a->rows * a->cols);
        Src().Each(r, [&](int rr, int cc, const CV& c) { a->At(rr - r.r1, cc - r.c1) = ToValue(c); });
        return a;
    }
    Value One(const Res& x) const {
        if (x.k == Res::ONE) return x.v;
        if (x.k == Res::ARRAY) return x.a->v.empty() ? Value::Error(E_VALUE) : x.a->v[0];
        const Ref& r = x.ref;
        if (r.One()) return ToValue(Src().Get(r.sheet, r.r1, r.c1));
        // a range where one value is wanted: the cell in the same row or column
        if (r.c1 == r.c2 && cx.r >= r.r1 && cx.r <= r.r2) return ToValue(Src().Get(r.sheet, cx.r, r.c1));
        if (r.r1 == r.r2 && cx.c >= r.c1 && cx.c <= r.c2) return ToValue(Src().Get(r.sheet, r.r1, cx.c));
        return Value::Error(E_VALUE);
    }

    static bool Num(const Value& v, double& n, Value& err) {
        switch (v.t) {
        case V_EMPTY: n = 0; return true;
        case V_NUM: case V_BOOL: n = v.n; return true;
        case V_ERR: err = v; return false;
        case V_STR: {
            if (ParseNumber(v.s, n)) return true;
            std::wstring f;
            Value p = ParseEntry(v.s, f, false, 2000);
            if (p.t == V_NUM && !v.s.empty() && v.s[0] != L'\'') { n = p.n; return true; }
            err = Value::Error(E_VALUE);
            return false;
        }
        }
        return false;
    }
    static std::wstring Text(const Value& v) {
        switch (v.t) {
        case V_NUM: return FormatValue(v, L"General", false);
        case V_BOOL: return v.n ? L"TRUE" : L"FALSE";
        case V_STR: return v.s;
        case V_ERR: return ErrText((int)v.n);
        default: return L"";
        }
    }
    static bool Truth(const Value& v, bool& b, Value& err) {
        if (v.t == V_STR) {
            if (SameText(v.s, L"TRUE")) { b = true; return true; }
            if (SameText(v.s, L"FALSE")) { b = false; return true; }
            err = Value::Error(E_VALUE);
            return false;
        }
        if (v.t == V_ERR) { err = v; return false; }
        b = v.n != 0;
        return true;
    }
    static int Compare(const Value& a, const Value& b) {  // numbers, then text, then logical values
        auto rank = [](const Value& v) { return v.t == V_STR ? 1 : v.t == V_BOOL ? 2 : 0; };
        if (a.t == V_EMPTY && b.t == V_STR) return b.s.empty() ? 0 : -1;
        if (b.t == V_EMPTY && a.t == V_STR) return a.s.empty() ? 0 : 1;
        if ((a.t == V_EMPTY && b.t == V_BOOL) || (b.t == V_EMPTY && a.t == V_BOOL)) return a.n < b.n ? -1 : a.n > b.n ? 1 : 0;
        int ra = rank(a), rb = rank(b);
        if (ra != rb) return ra < rb ? -1 : 1;
        if (ra == 1) return CompareText(a.s, b.s);
        // equal in 15 digits is equal
        if (a.n == b.n) return 0;
        double d = a.n - b.n;
        if (std::fabs(d) < std::fabs(a.n) * 4e-16) return 0;
        return d < 0 ? -1 : 1;
    }
    static Value Op(int op, const Value& a, const Value& b) {
        if (a.t == V_ERR) return a;
        if (b.t == V_ERR) return b;
        if (op == O_CAT) return Value::Str(Text(a) + Text(b));
        if (op >= O_EQ) {
            int c = Compare(a, b);
            return Value::Bool(op == O_EQ ? c == 0 : op == O_NE ? c != 0 : op == O_LT ? c < 0 : op == O_LE ? c <= 0 : op == O_GT ? c > 0 : c >= 0);
        }
        double x, y, r = 0;
        Value e;
        if (!Num(a, x, e) || !Num(b, y, e)) return e;
        switch (op) {
        case O_ADD: r = x + y; if (std::fabs(r) < std::fabs(x) * 1e-15) r = 0; break;
        case O_SUB: r = x - y; if (std::fabs(r) < std::fabs(x) * 1e-15) r = 0; break;
        case O_MUL: r = x * y; break;
        case O_DIV: if (y == 0) return Value::Error(E_DIV0); r = x / y; break;
        case O_POW:
            if (x == 0 && y == 0) return Value::Error(E_NUM);
            if (x == 0 && y < 0) return Value::Error(E_DIV0);
            r = std::pow(x, y);
            break;
        }
        if (!std::isfinite(r)) return Value::Error(E_NUM);
        return Value::Num(r);
    }

    template <class F>
    Res Map(std::vector<Res>& a, F f) {  // the function for each place of the arrays
        int rows = 1, cols = 1;
        std::vector<std::shared_ptr<Arr>> m;
        for (auto& x : a) {
            m.push_back(ToArray(x));
            rows = std::max(rows, m.back()->rows);
            cols = std::max(cols, m.back()->cols);
        }
        auto o = std::make_shared<Arr>();
        o->rows = rows;
        o->cols = cols;
        o->v.resize((size_t)rows * cols);
        std::vector<Res> one(a.size());
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                for (size_t k = 0; k < a.size(); ++k) {
                    int rr = m[k]->rows == 1 ? 0 : r, cc = m[k]->cols == 1 ? 0 : c;
                    one[k] = rr < m[k]->rows && cc < m[k]->cols ? Res(m[k]->At(rr, cc)) : Res(Value::Error(E_NA));
                    one[k].missing = a[k].missing;
                }
                o->At(r, c) = One(f(one));
            }
        return Res::Array(o);
    }
    static bool Many(const Res& x) { return x.k == Res::ARRAY || (x.k == Res::RANGE && !x.ref.One()); }

    Res Go(const Node& n, bool array) {
        switch (n.k) {
        case N_VALUE: return n.v;
        case N_MISSING: { Res r; r.missing = true; return r; }
        case N_REF: return Res::Range(n.ref);
        case N_ARRAY: return Res::Array(n.arr);
        case N_SPAN: {
            Res x = Go(*n.a[0], array), y = Go(*n.a[1], array);
            for (Res* q : {&x, &y}) if (q->k != Res::RANGE) { Value v = One(*q); return v.IsErr() ? v : Value::Error(E_REF); }
            if (x.ref.sheet != y.ref.sheet) return Value::Error(E_VALUE);
            Ref r = x.ref;
            r.r1 = std::min(r.r1, y.ref.r1);
            r.c1 = std::min(r.c1, y.ref.c1);
            r.r2 = std::max(r.r2, y.ref.r2);
            r.c2 = std::max(r.c2, y.ref.c2);
            return Res::Range(r);
        }
        case N_AT: { Res x = Go(*n.a[0], array); return One(x); }
        case N_PLUS: return Go(*n.a[0], array);
        case N_NEG: case N_PCT: {
            std::vector<Res> a{Go(*n.a[0], array)};
            NK k = n.k;
            auto f = [k, this](std::vector<Res>& x) -> Res {
                double v;
                Value e;
                if (!Num(One(x[0]), v, e)) return e;
                return Value::Num(k == N_NEG ? -v : v / 100);
            };
            return Many(a[0]) && (array || a[0].k == Res::ARRAY) ? Map(a, f) : f(a);
        }
        case N_BIN: {
            std::vector<Res> a{Go(*n.a[0], array), Go(*n.a[1], array)};
            int op = n.op;
            bool many = (Many(a[0]) || Many(a[1])) && (array || a[0].k == Res::ARRAY || a[1].k == Res::ARRAY);
            if (!many) return Op(op, One(a[0]), One(a[1]));
            return Map(a, [op, this](std::vector<Res>& x) -> Res { return Op(op, One(x[0]), One(x[1])); });
        }
        case N_FUNC: {
            if (!n.fn) return Value::Error(E_NAME);
            bool inner = array || n.name == L"SUMPRODUCT";
            std::vector<Res> a;
            // IF, IFERROR, CHOOSE give back what they choose, a range too
            if (n.name == L"IF" && !array) {
                Value c = One(Go(*n.a[0], false)), e;
                bool b;
                if (!Truth(c, b, e)) return e;
                size_t k = b ? 1 : 2;
                if (k >= n.a.size()) return b ? Value::Num(0) : Value::Bool(false);
                Res r = Go(*n.a[k], false);
                return r.missing ? Res(Value::Num(0)) : r;
            }
            if (n.name == L"CHOOSE" && !array) {
                double k;
                Value e;
                if (!Num(One(Go(*n.a[0], false)), k, e)) return e;
                if (k < 1 || k >= (double)n.a.size()) return Value::Error(E_VALUE);
                return Go(*n.a[(size_t)k], false);
            }
            for (auto& x : n.a) a.push_back(Go(*x, inner));
            if (n.fn->scalar) {
                bool many = false;
                for (auto& x : a) many |= x.k == Res::ARRAY || (array && Many(x));
                if (many) { Fn fn = n.fn->fn; return Map(a, [fn, this](std::vector<Res>& x) -> Res { return fn(*this, x); }); }
                for (auto& x : a) if (!x.missing && x.k != Res::ONE) { Value v = One(x); x = Res(v); }
            }
            return n.fn->fn(*this, a);
        }
        }
        return Value::Error(E_VALUE);
    }
};

Value Evaluate(const Compiled& f, const EvalContext& cx) {
    if (!f.root) return Value::Error(E_NAME);
    Eval e(cx);
    Value v = e.One(e.Go(*f.root, cx.array));
    if (v.t == V_EMPTY) v = Value::Num(0);
    if (v.t == V_NUM && !std::isfinite(v.n)) v = Value::Error(E_NUM);
    return v;
}

bool EvaluateCells(const Compiled& f, const EvalContext& cx, Ref& out) {
    if (!f.root) return false;
    Eval e(cx);
    Res x = e.Go(*f.root, false);
    if (x.k != Res::RANGE) return false;
    out = x.ref;
    return true;
}

static std::wstring FormatOf(const Node& n, const std::function<std::wstring(int, int, int)>& of) {
    auto arg = [&](size_t i) { return i < n.a.size() ? FormatOf(*n.a[i], of) : std::wstring(); };
    auto known = [](const std::wstring& s) { return !s.empty() && s != L"General" && s != L"@"; };
    switch (n.k) {
    case N_REF: { std::wstring s = of(n.ref.sheet, n.ref.r1, n.ref.c1); return known(s) ? s : L""; }
    case N_NEG: case N_PLUS: case N_AT: return arg(0);
    case N_PCT: return L"0%";
    case N_BIN: {
        std::wstring a = arg(0), b = arg(1);
        if (n.op == O_ADD || n.op == O_SUB) {
            if (n.op == O_SUB && IsDateFormat(a) && IsDateFormat(b)) return L"";
            return a.empty() ? b : a;
        }
        if (n.op == O_MUL)
            for (auto& s : {a, b}) if (!s.empty() && !IsDateFormat(s) && s.find(L'%') == std::wstring::npos) return s;
        return L"";
    }
    case N_FUNC: {
        const std::wstring& f = n.name;
        for (const wchar_t* d : {L"TODAY", L"DATE", L"EDATE", L"EOMONTH", L"DATEVALUE", L"WORKDAY"}) if (f == d) return L"mm-dd-yy";
        for (const wchar_t* d : {L"RATE", L"IRR", L"XIRR", L"MIRR", L"EFFECT", L"NOMINAL", L"RRI"}) if (f == d) return L"0.00%";
        if (f == L"NOW") return L"m/d/yy h:mm";
        if (f == L"TIME" || f == L"TIMEVALUE") return L"h:mm AM/PM";
        for (const wchar_t* d : {L"SUM", L"AVERAGE", L"MIN", L"MAX", L"MEDIAN", L"LARGE", L"SMALL", L"ROUND", L"ROUNDUP", L"ROUNDDOWN",
                                 L"ABS", L"IFERROR", L"SUMIFS", L"AVERAGEIFS", L"MAXIFS", L"MINIFS"}) if (f == d) return arg(0);
        if (f == L"SUMIF" || f == L"AVERAGEIF") return n.a.size() > 2 ? arg(2) : arg(0);
        if (f == L"SUBTOTAL" || f == L"IF") return arg(1);
        return L"";
    }
    default: return L"";
    }
}
std::wstring ResultFormat(const Compiled& f, const std::function<std::wstring(int, int, int)>& formatOf) {
    return f.root ? FormatOf(*f.root, formatOf) : L"";
}

// ---------------------------------------------------------------- functions
#define ARGS Eval &e, std::vector<Res> &a
#define NUMARG(i, x) double x; { Value er_; if (!Eval::Num(e.One(a[i]), x, er_)) return er_; }
#define NUMOPT(i, x, d) double x = d; if ((int)a.size() > i && !a[i].missing) { Value er_; if (!Eval::Num(e.One(a[i]), x, er_)) return er_; }
#define TEXTARG(i, x) std::wstring x; { Value v_ = e.One(a[i]); if (v_.IsErr()) return v_; x = Eval::Text(v_); }
#define BOOLOPT(i, x, d) bool x = d; if ((int)a.size() > i) { Value er_; if (a[i].missing) x = false; else if (!Eval::Truth(e.One(a[i]), x, er_)) return er_; }

// every number of the arguments; text and logical values in cells are skipped, typed ones are counted
static bool EachNumber(Eval& e, std::vector<Res>& a, size_t from, Value& err, const std::function<void(double)>& f) {
    for (size_t i = from; i < a.size(); ++i) {
        Res& x = a[i];
        if (x.missing) { f(0); continue; }
        if (x.k == Res::ONE) {
            double n;
            if (!Eval::Num(x.v, n, err)) return false;
            f(n);
        } else if (x.k == Res::RANGE) {
            bool ok = true;
            e.Src().Each(x.ref, [&](int, int, const CV& c) {
                if (!ok) return;
                if (c.t == V_NUM) f(c.n);
                else if (c.t == V_ERR) { ok = false; err = Value::Error((int)c.n); }
            });
            if (!ok) return false;
        } else {
            for (auto& v : x.a->v) {
                if (v.t == V_NUM) f(v.n);
                else if (v.t == V_ERR) { err = v; return false; }
            }
        }
    }
    return true;
}
static bool Numbers(Eval& e, std::vector<Res>& a, size_t from, Value& err, std::vector<double>& out) {
    return EachNumber(e, a, from, err, [&](double d) { out.push_back(d); });
}
static Value Finite(double v) { return std::isfinite(v) ? Value::Num(v) : Value::Error(E_NUM); }

static Value Stat(int kind, std::vector<double>& v) {  // the numbers of SUBTOTAL
    size_t n = v.size();
    double s = 0;
    switch (kind) {
    case 1: if (!n) return Value::Error(E_DIV0); for (double d : v) s += d; return Value::Num(s / n);
    case 2: return Value::Num((double)n);
    case 4: return Value::Num(n ? *std::max_element(v.begin(), v.end()) : 0);
    case 5: return Value::Num(n ? *std::min_element(v.begin(), v.end()) : 0);
    case 6: if (!n) return Value::Num(0); s = 1; for (double d : v) s *= d; return Finite(s);
    case 9: for (double d : v) s += d; return Finite(s);
    case 7: case 8: case 10: case 11: {
        bool sample = kind == 7 || kind == 10;
        if (n < (sample ? 2u : 1u)) return Value::Error(E_DIV0);
        double m = 0;
        for (double d : v) m += d;
        m /= n;
        for (double d : v) s += (d - m) * (d - m);
        s /= sample ? n - 1 : n;
        return Value::Num(kind <= 8 ? std::sqrt(s) : s);
    }
    }
    return Value::Error(E_VALUE);
}
template <int K> static Res StatFn(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    return Stat(K, v);
}
static Res FSubtotal(ARGS) {
    NUMARG(0, k);
    int kind = (int)k;
    bool hidden = kind > 100;
    if (hidden) kind -= 100;
    if (kind < 1 || kind > 11) return Value::Error(E_VALUE);
    std::vector<double> v;
    double filled = 0;
    Value er;
    for (size_t i = 1; i < a.size(); ++i) {
        if (a[i].k != Res::RANGE) return Value::Error(E_VALUE);
        int sh = a[i].ref.sheet;
        e.Src().Each(a[i].ref, [&](int r, int c, const CV& x) {
            if (e.Src().SkipInSubtotal(sh, r, c, hidden)) return;
            ++filled;
            if (x.t == V_NUM) v.push_back(x.n);
            else if (x.t == V_ERR && kind != 2 && kind != 3) er = Value::Error((int)x.n);
        });
    }
    if (er.IsErr()) return er;
    if (kind == 3) return Value::Num(filled);
    return Stat(kind, v);
}
static Res FCountA(ARGS) {
    double n = 0;
    for (auto& x : a) {
        if (x.k == Res::ONE) ++n;
        else if (x.k == Res::RANGE) e.Src().Each(x.ref, [&](int, int, const CV& c) { if (c.t != V_EMPTY) ++n; });
        else for (auto& v : x.a->v) if (v.t != V_EMPTY) ++n;
    }
    return Value::Num(n);
}
static Res FCount(ARGS) {
    double n = 0;
    for (auto& x : a) {
        if (x.k == Res::ONE) { double d; Value er; if (x.v.t != V_ERR && !(x.v.t == V_STR && x.v.s.empty()) && Eval::Num(x.v, d, er)) ++n; }
        else if (x.k == Res::RANGE) e.Src().Each(x.ref, [&](int, int, const CV& c) { if (c.t == V_NUM) ++n; });
        else for (auto& v : x.a->v) if (v.t == V_NUM) ++n;
    }
    return Value::Num(n);
}
static Res FCountBlank(ARGS) {
    if (a[0].k != Res::RANGE) return Value::Error(E_VALUE);
    double n = ((double)a[0].ref.r2 - a[0].ref.r1 + 1) * ((double)a[0].ref.c2 - a[0].ref.c1 + 1);
    e.Src().Each(a[0].ref, [&](int, int, const CV& c) { if (c.t != V_EMPTY && !(c.t == V_STR && c.s->empty())) --n; });
    return Value::Num(n);
}

// ---- one number
template <double (*F)(double)> static Res Math1(ARGS) { NUMARG(0, x); return Finite(F(x)); }
static double MInt(double x) { return std::floor(x); }
static double MAbs(double x) { return std::fabs(x); }
static double MSign(double x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }
static double MSqrt(double x) { return x < 0 ? NAN : std::sqrt(x); }
static double MLn(double x) { return x <= 0 ? NAN : std::log(x); }
static double MLog10(double x) { return x <= 0 ? NAN : std::log10(x); }
static double MExp(double x) { return std::exp(x); }
static double MSin(double x) { return std::sin(x); }
static double MCos(double x) { return std::cos(x); }
static double MTan(double x) { return std::tan(x); }
static double MAsin(double x) { return std::asin(x); }
static double MAcos(double x) { return std::acos(x); }
static double MAtan(double x) { return std::atan(x); }
static double MDeg(double x) { return x * 180 / 3.14159265358979323846; }
static double MRad(double x) { return x * 3.14159265358979323846 / 180; }
static double MEven(double x) { double v = std::ceil(std::fabs(x) / 2) * 2; return x < 0 ? -v : v; }
static double MOdd(double x) { double v = std::ceil((std::fabs(x) - 1) / 2) * 2 + 1; if (v < 1) v = 1; return x < 0 ? -v : v; }
static double MFact(double x) { x = std::floor(x); if (x < 0 || x > 170) return NAN; double r = 1; for (int i = 2; i <= (int)x; ++i) r *= i; return r; }

static double Cut(double x, int d, int mode) {  // mode 0 nearest, 1 away from zero, 2 toward zero
    if (mode == 0) return RoundDec(x, d);
    double p = std::pow(10.0, std::abs(d));
    double v = std::fabs(d >= 0 ? x * p : x / p);
    double nearest = std::floor(v + 0.5);
    if (std::fabs(v - nearest) <= nearest * 1e-14) v = nearest;  // 2.3*100 is 229.99999999999997
    v = mode == 1 ? std::ceil(v) : std::floor(v);
    v = d >= 0 ? v / p : v * p;
    return x < 0 ? -v : v;
}
static Res FRound(ARGS) { NUMARG(0, x); NUMARG(1, d); return Finite(Cut(x, (int)std::max(-300.0, std::min(300.0, d)), 0)); }
static Res FRoundUp(ARGS) { NUMARG(0, x); NUMARG(1, d); return Finite(Cut(x, (int)d, 1)); }
static Res FRoundDown(ARGS) { NUMARG(0, x); NUMOPT(1, d, 0); return Finite(Cut(x, (int)d, 2)); }
static Res FMod(ARGS) {
    NUMARG(0, x); NUMARG(1, y);
    if (y == 0) return Value::Error(E_DIV0);
    double r = x - y * std::floor(x / y);
    if (std::fabs(r) < std::fabs(y) * 1e-14 || std::fabs(std::fabs(r) - std::fabs(y)) < std::fabs(y) * 1e-14) r = 0;
    return Finite(r);
}
static Res FQuotient(ARGS) { NUMARG(0, x); NUMARG(1, y); if (y == 0) return Value::Error(E_DIV0); return Finite(std::trunc(x / y)); }
static Res FPower(ARGS) { return Eval::Op(O_POW, e.One(a[0]), e.One(a[1])); }
static Res FLog(ARGS) { NUMARG(0, x); NUMOPT(1, b, 10); if (x <= 0 || b <= 0) return Value::Error(E_NUM); if (b == 1) return Value::Error(E_DIV0); return Finite(b == 10 ? std::log10(x) : std::log(x) / std::log(b)); }
static Res FPi(ARGS) { (void)e; (void)a; return Value::Num(3.14159265358979323846); }
static Res FAtan2(ARGS) { NUMARG(0, x); NUMARG(1, y); if (x == 0 && y == 0) return Value::Error(E_DIV0); return Finite(std::atan2(y, x)); }
static double Multiple(double x, double s, bool up) {
    double q = x / s, nearest = std::floor(q + 0.5);
    if (std::fabs(q - nearest) < 1e-12 * std::max(1.0, std::fabs(nearest))) return nearest * s;
    return (up ? std::ceil(q) : std::floor(q)) * s;
}
static Res FCeiling(ARGS) { NUMARG(0, x); NUMOPT(1, s, 1); if (s == 0 || x == 0) return Value::Num(0); if (x > 0 && s < 0) return Value::Error(E_NUM); return Finite(Multiple(x, s, true)); }
static Res FFloor(ARGS) { NUMARG(0, x); NUMOPT(1, s, 1); if (x == 0) return Value::Num(0); if (s == 0) return Value::Error(E_DIV0); if (x > 0 && s < 0) return Value::Error(E_NUM); return Finite(Multiple(x, s, false)); }
static Res FCeilingMath(ARGS) { NUMARG(0, x); NUMOPT(1, s, 1); NUMOPT(2, m, 0); s = std::fabs(s); if (s == 0) return Value::Num(0); return Finite(x < 0 && m != 0 ? Multiple(x, s, false) : Multiple(x, s, true)); }
static Res FFloorMath(ARGS) { NUMARG(0, x); NUMOPT(1, s, 1); NUMOPT(2, m, 0); s = std::fabs(s); if (s == 0) return Value::Num(0); return Finite(x < 0 && m != 0 ? Multiple(x, s, true) : Multiple(x, s, false)); }
static Res FMRound(ARGS) { NUMARG(0, x); NUMARG(1, s); if (s == 0) return Value::Num(0); if ((x < 0) != (s < 0) && x != 0) return Value::Error(E_NUM); return Finite(RoundDec(x / s, 0) * s); }
static Res FGcd(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    double g = 0;
    for (double d : v) { d = std::floor(d); if (d < 0) return Value::Error(E_NUM); while (d != 0) { double t = std::fmod(g, d); g = d; d = t; } }
    return Value::Num(g);
}
static Res FLcm(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    double l = 1;
    for (double d : v) {
        d = std::floor(d);
        if (d < 0) return Value::Error(E_NUM);
        if (d == 0) return Value::Num(0);
        double x = l, y = d;
        while (y != 0) { double t = std::fmod(x, y); x = y; y = t; }
        l = l / x * d;
    }
    return Finite(l);
}
static Res FRand(ARGS) { (void)e; (void)a; return Value::Num(rand() / (RAND_MAX + 1.0)); }
static Res FRandBetween(ARGS) { NUMARG(0, x); NUMARG(1, y); x = std::ceil(x); y = std::floor(y); if (x > y) return Value::Error(E_NUM); return Value::Num(x + std::floor(rand() / (RAND_MAX + 1.0) * (y - x + 1))); }

static Res FSumProduct(ARGS) {
    std::vector<std::shared_ptr<Arr>> m;
    int rows = 0, cols = 0;
    bool first = true;
    // whole columns: the longest one gives the size
    for (auto& x : a) {
        m.push_back(e.ToArray(x));
        bool whole = x.k == Res::RANGE && (x.ref.r2 - x.ref.r1 >= 1000 || x.ref.c2 - x.ref.c1 >= 1000);
        if (first) { rows = m.back()->rows; cols = m.back()->cols; first = false; }
        else if (whole) { rows = std::min(rows, m.back()->rows); cols = std::min(cols, m.back()->cols); }
        else if (rows != m.back()->rows || cols != m.back()->cols) return Value::Error(E_VALUE);
    }
    double s = 0;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            double p = 1;
            for (auto& x : m) {
                const Value& v = x->At(r, c);
                if (v.t == V_ERR) return v;
                p *= v.t == V_NUM ? v.n : 0;
            }
            s += p;
        }
    return Finite(s);
}

// ---- conditions of SUMIF, COUNTIF ...
struct Crit { int op = O_EQ; bool num = false, wild = false, empty = false, logical = false, err = false; double n = 0; std::wstring s; };
static bool WildMatch(const wchar_t* p, const wchar_t* s) {  // p and s in lower case; * ? and ~ to take them as they are
    const wchar_t *star = nullptr, *back = nullptr;
    while (*s) {
        if (*p == L'*') { star = ++p; back = s; continue; }
        if (*p == L'?') { ++p; ++s; continue; }
        const wchar_t* q = p;
        if (*q == L'~' && q[1]) ++q;
        if (*q && *q == *s) { p = q + 1; ++s; continue; }
        if (!star) return false;
        p = star;
        s = ++back;
    }
    while (*p == L'*') ++p;
    return !*p;
}
static Crit MakeCrit(const Value& v) {
    Crit c;
    if (v.t == V_NUM) { c.num = true; c.n = v.n; return c; }
    if (v.t == V_BOOL) { c.logical = true; c.n = v.n; return c; }
    if (v.t == V_ERR) { c.err = true; c.n = v.n; return c; }
    if (v.t == V_EMPTY) { c.num = true; c.n = 0; return c; }
    std::wstring s = v.s;
    bool op = true;
    if (s.compare(0, 2, L"<>") == 0) { c.op = O_NE; s = s.substr(2); }
    else if (s.compare(0, 2, L"<=") == 0) { c.op = O_LE; s = s.substr(2); }
    else if (s.compare(0, 2, L">=") == 0) { c.op = O_GE; s = s.substr(2); }
    else if (s.compare(0, 1, L"<") == 0) { c.op = O_LT; s = s.substr(1); }
    else if (s.compare(0, 1, L">") == 0) { c.op = O_GT; s = s.substr(1); }
    else if (s.compare(0, 1, L"=") == 0) s = s.substr(1);
    else op = false;
    if (s.empty()) { c.empty = true; c.num = op; return c; }  // num: only cells with nothing at all
    std::wstring f;
    Value p = ParseEntry(s, f, false, 2000);
    if (p.t == V_NUM && s[0] != L'\'') { c.num = true; c.n = p.n; return c; }
    if (p.t == V_BOOL) { c.logical = true; c.n = p.n; return c; }
    if (p.t == V_ERR) { c.err = true; c.n = p.n; return c; }
    c.s = Fold(s);
    c.wild = s.find_first_of(L"*?~") != std::wstring::npos;
    return c;
}
static bool Meets(const Crit& c, const CV& v) {
    if (c.empty) {
        bool none = v.t == V_EMPTY || (!c.num && v.t == V_STR && v.s->empty());
        return c.op == O_NE ? v.t != V_EMPTY : c.op == O_EQ && none;
    }
    if (c.err) { bool eq = v.t == V_ERR && v.n == c.n; return c.op == O_NE ? !eq : eq; }
    if (c.logical) { bool eq = v.t == V_BOOL && v.n == c.n; return c.op == O_NE ? !eq : c.op == O_EQ && eq; }
    if (c.num) {
        double n = v.n;
        if (v.t != V_NUM && !(v.t == V_STR && (c.op == O_EQ || c.op == O_NE) && ParseNumber(*v.s, n))) return c.op == O_NE;
        switch (c.op) {
        case O_EQ: return n == c.n;
        case O_NE: return n != c.n;
        case O_LT: return n < c.n;
        case O_LE: return n <= c.n;
        case O_GT: return n > c.n;
        case O_GE: return n >= c.n;
        }
    }
    if (v.t != V_STR) return c.op == O_NE;
    if (c.op == O_EQ || c.op == O_NE) {
        bool eq = c.wild ? WildMatch(c.s.c_str(), Fold(*v.s).c_str()) : SameText(c.s, *v.s);
        return c.op == O_EQ ? eq : !eq;
    }
    int k = CompareText(*v.s, c.s);
    return c.op == O_LT ? k < 0 : c.op == O_LE ? k <= 0 : c.op == O_GT ? k > 0 : k >= 0;
}

// goes over the places where all conditions hold: pairs of range and condition from argument `from`
static bool EachMeeting(Eval& e, std::vector<Res>& a, size_t from, Value& err, const std::function<void(int, int)>& f) {
    std::vector<Ref> rg;
    std::vector<Crit> cr;
    for (size_t i = from; i + 1 < a.size(); i += 2) {
        if (a[i].k != Res::RANGE) { err = Value::Error(E_VALUE); return false; }
        rg.push_back(a[i].ref);
        cr.push_back(MakeCrit(e.One(a[i + 1])));
        const Ref &x = rg[0], &y = rg.back();
        if (x.r2 - x.r1 != y.r2 - y.r1 || x.c2 - x.c1 != y.c2 - y.c1) { err = Value::Error(E_VALUE); return false; }
    }
    auto rest = [&](int dr, int dc, size_t skip) {
        for (size_t k = 0; k < rg.size(); ++k)
            if (k != skip && !Meets(cr[k], e.Src().Get(rg[k].sheet, rg[k].r1 + dr, rg[k].c1 + dc))) return false;
        return true;
    };
    // a condition that an empty cell does not meet is looked for among the filled cells only
    size_t lead = rg.size();
    for (size_t k = 0; k < rg.size() && lead == rg.size(); ++k) if (!Meets(cr[k], CV())) lead = k;
    if (lead < rg.size()) {
        const Ref& x = rg[lead];
        e.Src().Each(x, [&](int r, int c, const CV& v) {
            if (Meets(cr[lead], v) && rest(r - x.r1, c - x.c1, lead)) f(r - x.r1, c - x.c1);
        });
        return true;
    }
    int rows = 0, cols = 0;
    for (auto& x : rg) { int r, c; e.Src().Used(x.sheet, r, c); rows = std::max(rows, r - x.r1); cols = std::max(cols, c - x.c1); }
    rows = std::min(std::max(rows, 0), rg[0].r2 - rg[0].r1 + 1);
    cols = std::min(std::max(cols, 0), rg[0].c2 - rg[0].c1 + 1);
    for (int r = 0; r < rows; ++r) for (int c = 0; c < cols; ++c) if (rest(r, c, rg.size())) f(r, c);
    return true;
}
static Res FCountIfs(ARGS) {
    if (a.size() % 2) return Value::Error(E_VALUE);
    double n = 0;
    Value er;
    bool allEmpty = true;  // empty cells beyond the used part count too
    for (size_t i = 0; i + 1 < a.size(); i += 2) if (!Meets(MakeCrit(e.One(a[i + 1])), CV())) allEmpty = false;
    if (!EachMeeting(e, a, 0, er, [&](int, int) { ++n; })) return er;
    if (allEmpty) {
        int rows = 0, cols = 0;
        const Ref& g = a[0].ref;
        for (size_t i = 0; i + 1 < a.size(); i += 2) { int r, c; e.Src().Used(a[i].ref.sheet, r, c); rows = std::max(rows, r - a[i].ref.r1); cols = std::max(cols, c - a[i].ref.c1); }
        double R = g.r2 - g.r1 + 1, C = g.c2 - g.c1 + 1;
        n += R * C - std::min<double>(std::max(rows, 0), R) * std::min<double>(std::max(cols, 0), C);
    }
    return Value::Num(n);
}
// kind 0 sum, 1 average, 2 max, 3 min
static Value IfsOver(Eval& e, const Ref& sum, std::vector<Res>& a, size_t from, int kind) {
    double s = 0, n = 0;
    Value er, bad;
    if (!EachMeeting(e, a, from, er, [&](int r, int c) {
            CV v = e.Src().Get(sum.sheet, sum.r1 + r, sum.c1 + c);
            if (v.t == V_ERR && !bad.IsErr()) bad = Value::Error((int)v.n);
            if (v.t != V_NUM) return;
            if (kind <= 1) s += v.n; else if (!n || (kind == 2 ? v.n > s : v.n < s)) s = v.n;
            ++n;
        })) return er;
    if (bad.IsErr()) return bad;
    if (kind == 1) return n ? Value::Num(s / n) : Value::Error(E_DIV0);
    return Finite(s);
}
template <int K> static Res FIf1(ARGS) {  // SUMIF(range, condition, [sum range])
    if (a[0].k != Res::RANGE) return Value::Error(E_VALUE);
    Ref sum = a.size() > 2 && !a[2].missing ? a[2].ref : a[0].ref;
    if (a.size() > 2 && !a[2].missing && a[2].k != Res::RANGE) return Value::Error(E_VALUE);
    std::vector<Res> p{a[0], a[1]};
    return IfsOver(e, sum, p, 0, K);
}
template <int K> static Res FIfs(ARGS) {
    if (a.size() % 2 == 0 || a[0].k != Res::RANGE || a[1].k != Res::RANGE) return Value::Error(E_VALUE);
    if (a[0].ref.r2 - a[0].ref.r1 != a[1].ref.r2 - a[1].ref.r1 || a[0].ref.c2 - a[0].ref.c1 != a[1].ref.c2 - a[1].ref.c1) return Value::Error(E_VALUE);
    return IfsOver(e, a[0].ref, a, 1, K);
}

// ---- order
static Res FMedian(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    if (v.empty()) return Value::Error(E_NUM);
    std::sort(v.begin(), v.end());
    size_t n = v.size();
    return Value::Num(n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2);
}
static Res FMode(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    std::map<double, int> cnt;
    for (double d : v) ++cnt[d];
    int best = 1;
    for (auto& p : cnt) best = std::max(best, p.second);
    if (best < 2) return Value::Error(E_NA);
    for (double d : v) if (cnt[d] == best) return Value::Num(d);
    return Value::Error(E_NA);
}
template <bool Large> static Res FKth(ARGS) {
    std::vector<Res> f{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMARG(1, k);
    k = std::ceil(k);
    if (k < 1 || k > (double)v.size()) return Value::Error(E_NUM);
    std::sort(v.begin(), v.end());
    return Value::Num(Large ? v[v.size() - (size_t)k] : v[(size_t)k - 1]);
}
static Res FRank(ARGS) {
    NUMARG(0, x);
    std::vector<Res> f{a[1]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMOPT(2, asc, 0);
    double r = 1;
    bool found = false;
    for (double d : v) { if (d == x) found = true; else if (asc != 0 ? d < x : d > x) ++r; }
    return found ? Value::Num(r) : Value::Error(E_NA);
}
static Value Percentile(std::vector<double>& v, double p) {
    if (v.empty() || p < 0 || p > 1) return Value::Error(E_NUM);
    std::sort(v.begin(), v.end());
    double k = p * (v.size() - 1);
    size_t i = (size_t)k;
    return Value::Num(i + 1 < v.size() ? v[i] + (k - i) * (v[i + 1] - v[i]) : v[i]);
}
static Res FPercentile(ARGS) {
    std::vector<Res> f{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMARG(1, p);
    return Percentile(v, p);
}
static Res FQuartile(ARGS) {
    std::vector<Res> f{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMARG(1, p);
    return Percentile(v, std::floor(p) / 4);
}

// ---- logic
static Res FIf(ARGS) {
    bool b;
    Value er;
    if (!Eval::Truth(e.One(a[0]), b, er)) return er;
    size_t k = b ? 1 : 2;
    if (k >= a.size()) return b ? Value::Num(0) : Value::Bool(false);
    return a[k].missing ? Res(Value::Num(0)) : a[k];
}
template <int K> static Res FLogic(ARGS) {  // 0 AND, 1 OR, 2 XOR
    int n = 0, t = 0;
    Value er;
    auto take = [&](VType ty, double v) { if (ty == V_NUM || ty == V_BOOL) { ++n; if (v != 0) ++t; } };
    for (auto& x : a) {
        if (x.missing) { ++n; continue; }
        if (x.k == Res::ONE) { bool b; if (!Eval::Truth(x.v, b, er)) return er; ++n; t += b; }
        else if (x.k == Res::RANGE) e.Src().Each(x.ref, [&](int, int, const CV& c) { if (c.t == V_ERR) er = Value::Error((int)c.n); else take(c.t, c.n); });
        else for (auto& v : x.a->v) { if (v.t == V_ERR) er = v; else take(v.t, v.n); }
        if (er.IsErr()) return er;
    }
    if (!n) return Value::Error(E_VALUE);
    return Value::Bool(K == 0 ? t == n : K == 1 ? t > 0 : t % 2 == 1);
}
static Res FNot(ARGS) { bool b; Value er; if (!Eval::Truth(e.One(a[0]), b, er)) return er; return Value::Bool(!b); }
static Res FTrue(ARGS) { (void)e; (void)a; return Value::Bool(true); }
static Res FFalse(ARGS) { (void)e; (void)a; return Value::Bool(false); }
static Res Shown(Eval& e, Res& x) { Value v = e.One(x); return v.t == V_EMPTY ? Value::Num(0) : v; }
static Res FIfError(ARGS) { return e.One(a[0]).IsErr() ? Shown(e, a[1]) : Shown(e, a[0]); }
static Res FIfNa(ARGS) { Value v = e.One(a[0]); return v.IsErr() && v.n == E_NA ? Shown(e, a[1]) : Shown(e, a[0]); }
static Res FIfs2(ARGS) {
    if (a.size() % 2) return Value::Error(E_NA);
    for (size_t i = 0; i + 1 < a.size(); i += 2) {
        bool b;
        Value er;
        if (!Eval::Truth(e.One(a[i]), b, er)) return er;
        if (b) return Shown(e, a[i + 1]);
    }
    return Value::Error(E_NA);
}
static Res FSwitch(ARGS) {
    Value x = e.One(a[0]);
    if (x.IsErr()) return x;
    size_t i = 1;
    for (; i + 1 < a.size(); i += 2) { Value y = e.One(a[i]); if (y.IsErr()) return y; if (Eval::Compare(x, y) == 0) return Shown(e, a[i + 1]); }
    return i < a.size() ? Shown(e, a[i]) : Res(Value::Error(E_NA));
}
static Res FChoose(ARGS) { NUMARG(0, k); if (k < 1 || k >= (double)a.size()) return Value::Error(E_VALUE); return a[(size_t)k]; }

// ---- looking up
struct Line {  // one row or column of a range or array
    Eval& e;
    const Res& x;
    Ref g;
    bool column;
    int n, at;
    Line(Eval& ev, const Res& r, bool col, int where = 0) : e(ev), x(r), column(col), at(where) {
        if (r.k == Res::RANGE) { g = ev.Clamp(r.ref); n = col ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1; }
        else if (r.k == Res::ARRAY) n = col ? r.a->rows : r.a->cols;
        else n = 1;
    }
    Value Get(int i) const {
        if (x.k == Res::RANGE) return ToValue(e.Src().Get(g.sheet, column ? g.r1 + i : g.r1 + at, column ? g.c1 + at : g.c1 + i));
        if (x.k == Res::ARRAY) return column ? x.a->At(i, at) : x.a->At(at, i);
        return x.v;
    }
};
static bool SameKind(const Value& a, const Value& b) { return a.t == b.t; }
// mode 0 exact, 1 the largest not greater (ascending list), -1 the smallest not less (descending list)
static int FindIn(const Line& l, const Value& what, int mode, bool wild) {
    if (mode == 0) {
        bool w = wild && what.t == V_STR && what.s.find_first_of(L"*?~") != std::wstring::npos;
        if (!w && l.x.k == Res::RANGE && l.e.cx.cache && l.n > 40 && (what.t == V_NUM || what.t == V_STR)) {
            ColKey k{l.g.sheet, l.column ? l.g.c1 + l.at : l.g.r1 + l.at, l.column ? l.g.r1 : l.g.c1, l.column ? l.g.r2 : l.g.c2, l.column};
            auto it = l.e.cx.cache->m.find(k);
            if (it == l.e.cx.cache->m.end()) {
                it = l.e.cx.cache->m.emplace(k, LookupCache::Index()).first;
                Ref r = l.g;
                if (l.column) r.c1 = r.c2 = k.line; else r.r1 = r.r2 = k.line;
                l.e.Src().Each(r, [&](int rr, int cc, const CV& c) {
                    int i = l.column ? rr - r.r1 : cc - r.c1;
                    if (c.t == V_NUM) it->second.num.emplace(c.n, i);
                    else if (c.t == V_STR) it->second.str.emplace(Fold(*c.s), i);
                });
            }
            if (what.t == V_NUM) { auto f = it->second.num.find(what.n); return f == it->second.num.end() ? -1 : f->second; }
            auto f = it->second.str.find(Fold(what.s));
            return f == it->second.str.end() ? -1 : f->second;
        }
        std::wstring p = w ? Fold(what.s) : L"";
        for (int i = 0; i < l.n; ++i) {
            Value v = l.Get(i);
            if (v.t != what.t) continue;
            if (w ? WildMatch(p.c_str(), Fold(v.s).c_str()) : Eval::Compare(v, what) == 0) return i;
        }
        return -1;
    }
    // by halves, as Excel does; cells of another kind are passed over
    int lo = 0, hi = l.n - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2, m = mid;
        Value v = l.Get(m);
        while (m > lo && !SameKind(v, what)) v = l.Get(--m);
        if (!SameKind(v, what)) { lo = mid + 1; continue; }
        int c = Eval::Compare(v, what);
        if (mode > 0 ? c <= 0 : c >= 0) { best = mid; lo = mid + 1; } else hi = m - 1;
    }
    while (best > 0 && !SameKind(l.Get(best), what)) --best;
    return best;
}
static Res Element(Eval& e, const Res& x, int r, int c) {  // counted in the range as given
    if (x.k == Res::RANGE) { Ref g = x.ref; g.r1 = g.r2 = x.ref.r1 + r; g.c1 = g.c2 = x.ref.c1 + c; return Res::Range(g); }
    if (x.k == Res::ARRAY) return x.a->At(r, c);
    (void)e;
    return x.v;
}
template <bool V> static Res FVHLookup(ARGS) {
    Value w = e.One(a[0]);
    if (w.IsErr()) return w;
    if (w.t == V_EMPTY) w = Value::Num(0);
    if (a[1].k == Res::ONE) return Value::Error(E_NA);
    NUMARG(2, k);
    int size = a[1].k == Res::RANGE ? (V ? a[1].ref.c2 - a[1].ref.c1 : a[1].ref.r2 - a[1].ref.r1) + 1 : V ? a[1].a->cols : a[1].a->rows;
    if (k < 1) return Value::Error(E_VALUE);
    if (k >= size + 1) return Value::Error(E_REF);
    BOOLOPT(3, nearest, true);
    int i = FindIn(Line(e, a[1], V), w, nearest ? 1 : 0, true);
    if (i < 0) return Value::Error(E_NA);
    return Shown(e, *std::make_unique<Res>(V ? Element(e, a[1], i, (int)k - 1) : Element(e, a[1], (int)k - 1, i)));
}
static bool IsColumn(const Res& x) { return x.k == Res::RANGE ? x.ref.c1 == x.ref.c2 : x.k == Res::ARRAY && x.a->cols == 1; }
static bool IsLine(const Res& x) { return x.k == Res::ONE || (x.k == Res::RANGE ? x.ref.c1 == x.ref.c2 || x.ref.r1 == x.ref.r2 : x.a->cols == 1 || x.a->rows == 1); }
static Res FLookup(ARGS) {
    Value w = e.One(a[0]);
    if (w.IsErr()) return w;
    int rows = a[1].k == Res::RANGE ? a[1].ref.r2 - a[1].ref.r1 + 1 : a[1].k == Res::ARRAY ? a[1].a->rows : 1;
    int cols = a[1].k == Res::RANGE ? a[1].ref.c2 - a[1].ref.c1 + 1 : a[1].k == Res::ARRAY ? a[1].a->cols : 1;
    bool col = rows >= cols;
    int i = FindIn(Line(e, a[1], col), w, 1, false);
    if (i < 0) return Value::Error(E_NA);
    if (a.size() > 2) { Res r = IsColumn(a[2]) ? Element(e, a[2], i, 0) : Element(e, a[2], 0, i); return Shown(e, r); }
    Res r = col ? Element(e, a[1], i, cols - 1) : Element(e, a[1], rows - 1, i);
    return Shown(e, r);
}
static Res FMatch(ARGS) {
    Value w = e.One(a[0]);
    if (w.IsErr()) return w;
    if (w.t == V_EMPTY) w = Value::Num(0);
    if (!IsLine(a[1])) return Value::Error(E_NA);
    NUMOPT(2, m, 1);
    int i = FindIn(Line(e, a[1], IsColumn(a[1])), w, m > 0 ? 1 : m < 0 ? -1 : 0, true);
    return i < 0 ? Value::Error(E_NA) : Value::Num(i + 1);
}
// XLOOKUP and XMATCH: exact, next smaller, next larger, wildcards; from the first or the last
static int XFind(Eval& e, const Res& in, const Value& w, int mode, int dir) {
    Line l(e, in, IsColumn(in));
    if (mode == 0 && dir > 0) return FindIn(l, w, 0, false);
    if (mode == 2 && dir > 0) return FindIn(l, w, 0, true);
    int best = -1;
    Value bv;
    std::wstring p = Fold(w.s);
    for (int k = 0; k < l.n; ++k) {
        int i = dir > 0 ? k : l.n - 1 - k;
        Value v = l.Get(i);
        if (v.t != w.t) continue;
        if (mode == 2 && w.t == V_STR) { if (WildMatch(p.c_str(), Fold(v.s).c_str())) return i; continue; }
        int c = Eval::Compare(v, w);
        if (c == 0) return i;
        if ((mode == -1 && c < 0 && (best < 0 || Eval::Compare(v, bv) > 0)) || (mode == 1 && c > 0 && (best < 0 || Eval::Compare(v, bv) < 0))) { best = i; bv = v; }
    }
    return best;
}
static Res FXLookup(ARGS) {
    Value w = e.One(a[0]);
    if (w.IsErr()) return w;
    if (w.t == V_EMPTY) w = Value::Num(0);
    if (!IsLine(a[1])) return Value::Error(E_VALUE);
    NUMOPT(4, mode, 0);
    NUMOPT(5, dir, 1);
    int i = XFind(e, a[1], w, (int)mode, dir < 0 ? -1 : 1);
    if (i < 0) return a.size() > 3 && !a[3].missing ? Shown(e, a[3]) : Res(Value::Error(E_NA));
    if (a[2].k != Res::RANGE) { Res r = IsColumn(a[2]) ? Element(e, a[2], i, 0) : Element(e, a[2], 0, i); return Shown(e, r); }
    Ref g = a[2].ref;
    if (IsColumn(a[1])) g.r1 = g.r2 = g.r1 + i; else g.c1 = g.c2 = g.c1 + i;
    return Res::Range(g);
}
static Res FXMatch(ARGS) {
    Value w = e.One(a[0]);
    if (w.IsErr()) return w;
    if (!IsLine(a[1])) return Value::Error(E_VALUE);
    NUMOPT(2, mode, 0);
    NUMOPT(3, dir, 1);
    int i = XFind(e, a[1], w, (int)mode, dir < 0 ? -1 : 1);
    return i < 0 ? Value::Error(E_NA) : Value::Num(i + 1);
}
static Res FIndex(ARGS) {
    NUMOPT(1, r, 0);
    NUMOPT(2, c, 0);
    int rows = a[0].k == Res::RANGE ? a[0].ref.r2 - a[0].ref.r1 + 1 : a[0].k == Res::ARRAY ? a[0].a->rows : 1;
    int cols = a[0].k == Res::RANGE ? a[0].ref.c2 - a[0].ref.c1 + 1 : a[0].k == Res::ARRAY ? a[0].a->cols : 1;
    if (a.size() < 3 && rows == 1) { c = r; r = cols > 1 ? 1 : r; if (cols == 1) c = 1; }
    if (r < 0 || c < 0) return Value::Error(E_VALUE);
    if (r >= rows + 1 || c >= cols + 1) return Value::Error(E_REF);
    int ri = (int)r, ci = (int)c;
    if (cols == 1 && ci == 0) ci = 1;
    if (rows == 1 && ri == 0) ri = 1;
    if (a[0].k == Res::RANGE) {
        Ref g = a[0].ref;
        if (ri) g.r1 = g.r2 = a[0].ref.r1 + ri - 1;
        if (ci) g.c1 = g.c2 = a[0].ref.c1 + ci - 1;
        return Res::Range(g);
    }
    if (a[0].k == Res::ONE) return a[0];
    if (ri && ci) return a[0].a->At(ri - 1, ci - 1);
    auto o = std::make_shared<Arr>();
    o->rows = ri ? 1 : rows;
    o->cols = ci ? 1 : cols;
    for (int i = 0; i < o->rows; ++i) for (int j = 0; j < o->cols; ++j) o->v.push_back(a[0].a->At(ri ? ri - 1 : i, ci ? ci - 1 : j));
    return Res::Array(o);
}
static Res FOffset(ARGS) {
    if (a[0].k != Res::RANGE) { Value v = e.One(a[0]); return v.IsErr() ? v : Value::Error(E_VALUE); }
    Ref g = a[0].ref;
    NUMOPT(1, down, 0);
    NUMOPT(2, right, 0);
    NUMOPT(3, h, g.r2 - g.r1 + 1);
    NUMOPT(4, w, g.c2 - g.c1 + 1);
    down = std::trunc(down); right = std::trunc(right); h = std::trunc(h); w = std::trunc(w);
    if (!h || !w) return Value::Error(E_REF);
    double r1 = g.r1 + down, c1 = g.c1 + right, r2 = r1 + h - 1, c2 = c1 + w - 1;
    if (h < 0) { r2 = r1; r1 += h + 1; }
    if (w < 0) { c2 = c1; c1 += w + 1; }
    if (r1 < 0 || c1 < 0 || r2 >= kMaxRow || c2 >= kMaxCol) return Value::Error(E_REF);
    g.r1 = (int)r1; g.c1 = (int)c1; g.r2 = (int)r2; g.c2 = (int)c2;
    return Res::Range(g);
}
// R2C3, R[-1]C, as the other way of writing a cell
static bool R1C1(const std::wstring& t, size_t& i, int r0, int c0, int& r, int& c) {
    for (int k = 0; k < 2; ++k) {
        if (i >= t.size() || towupper(t[i]) != (k ? L'C' : L'R')) return false;
        ++i;
        bool rel = i < t.size() && t[i] == L'[';
        if (rel) ++i;
        bool neg = rel && i < t.size() && t[i] == L'-';
        if (neg) ++i;
        long long n = 0;
        size_t b = i;
        while (i < t.size() && Digit(t[i]) && i - b < 8) n = n * 10 + (t[i++] - L'0');
        bool any = i > b;
        if (rel && (!any || i >= t.size() || t[i++] != L']')) return false;
        long long v = !any ? (k ? c0 : r0) : rel ? (k ? c0 : r0) + (neg ? -n : n) : n - 1;
        if (v < 0 || v >= (k ? kMaxCol : kMaxRow)) return false;
        (k ? c : r) = (int)v;
    }
    return true;
}
static Res FIndirect(ARGS) {
    TEXTARG(0, t);
    BOOLOPT(1, a1, true);
    while (!t.empty() && iswspace(t.back())) t.pop_back();
    while (!t.empty() && iswspace(t[0])) t.erase(0, 1);
    if (t.empty()) return Value::Error(E_REF);
    if (!a1) {
        int sheet = e.cx.sheet;
        size_t x = t.rfind(L'!'), i = 0;
        if (x != std::wstring::npos) {
            std::wstring n = t.substr(0, x);
            if (n.size() > 1 && n[0] == L'\'' && n.back() == L'\'') { n = n.substr(1, n.size() - 2); for (size_t q = 0; (q = n.find(L"\'\'", q)) != std::wstring::npos; ++q) n.erase(q, 1); }
            sheet = e.Src().SheetIndex(n);
            i = x + 1;
        }
        Ref g;
        if (sheet < 0 || !R1C1(t, i, e.cx.r, e.cx.c, g.r1, g.c1)) return Value::Error(E_REF);
        g.sheet = sheet;
        g.r2 = g.r1; g.c2 = g.c1;
        if (i < t.size()) {
            if (t[i++] != L':' || !R1C1(t, i, e.cx.r, e.cx.c, g.r2, g.c2) || i < t.size()) return Value::Error(E_REF);
            if (g.r1 > g.r2) std::swap(g.r1, g.r2);
            if (g.c1 > g.c2) std::swap(g.c1, g.c2);
        }
        return Res::Range(g);
    }
    Compiled in;
    Parser p(t, e.Src(), in, e.cx.sheet, 0);
    NodeP n = p.Expr();
    if (!n || p.t.k != TK_END || !in.problem.empty() || !in.cannot.empty() || n->k != N_REF) return Value::Error(E_REF);
    return Res::Range(n->ref);
}
template <bool R> static Res FRowCol(ARGS) {
    if (a.empty()) return Value::Num((R ? e.cx.r : e.cx.c) + 1);
    if (a[0].k != Res::RANGE) return Value::Error(E_VALUE);
    const Ref& g = a[0].ref;
    if (!e.cx.array || (R ? g.r1 == g.r2 : g.c1 == g.c2)) return Value::Num((R ? g.r1 : g.c1) + 1);
    auto o = std::make_shared<Arr>();
    int n = R ? g.r2 - g.r1 + 1 : g.c2 - g.c1 + 1;
    o->rows = R ? n : 1;
    o->cols = R ? 1 : n;
    for (int i = 0; i < n; ++i) o->v.push_back(Value::Num((R ? g.r1 : g.c1) + 1 + i));
    return Res::Array(o);
}
template <bool R> static Res FRowsCols(ARGS) {
    (void)e;
    if (a[0].k == Res::RANGE) return Value::Num(R ? a[0].ref.r2 - a[0].ref.r1 + 1 : a[0].ref.c2 - a[0].ref.c1 + 1);
    if (a[0].k == Res::ARRAY) return Value::Num(R ? a[0].a->rows : a[0].a->cols);
    return Value::Num(1);
}

// ---- information
template <int K> static Res FIs(ARGS) {
    Value v = e.One(a[0]);
    double n;
    Value er;
    switch (K) {
    case 0: return Value::Bool(v.t == V_EMPTY);
    case 1: return Value::Bool(v.t == V_NUM);
    case 2: return Value::Bool(v.t == V_STR);
    case 3: return Value::Bool(v.t == V_ERR);
    case 4: return Value::Bool(v.t == V_ERR && v.n != E_NA);
    case 5: return Value::Bool(v.t == V_ERR && v.n == E_NA);
    case 6: return Value::Bool(v.t == V_BOOL);
    case 7: return Value::Bool(v.t != V_STR);
    case 8: case 9:
        if (!Eval::Num(v, n, er)) return er;
        return Value::Bool((std::fmod(std::trunc(std::fabs(n)), 2) == 0) == (K == 8));
    }
    return Value::Error(E_VALUE);
}
static Res FNa(ARGS) { (void)e; (void)a; return Value::Error(E_NA); }
static Res FN(ARGS) { Value v = e.One(a[0]); if (v.t == V_ERR || v.t == V_NUM) return v; return Value::Num(v.t == V_BOOL ? v.n : 0); }
static Res FT(ARGS) { Value v = e.One(a[0]); if (v.t == V_ERR || v.t == V_STR) return v; return Value::Str(L""); }

// ---- text
static Res FConcat(ARGS) {
    std::wstring s;
    Value er;
    for (auto& x : a) {
        if (x.missing) continue;
        auto m = e.ToArray(x);
        for (auto& v : m->v) { if (v.IsErr()) return v; s += Eval::Text(v); }
    }
    if (s.size() > 32767) return Value::Error(E_VALUE);
    return Value::Str(s);
}
static Res FTextJoin(ARGS) {
    TEXTARG(0, sep);
    BOOLOPT(1, skip, true);
    std::wstring s;
    bool first = true;
    for (size_t i = 2; i < a.size(); ++i) {
        auto m = e.ToArray(a[i]);
        for (auto& v : m->v) {
            if (v.IsErr()) return v;
            std::wstring t = Eval::Text(v);
            if (skip && t.empty()) continue;
            if (!first) s += sep;
            first = false;
            s += t;
        }
    }
    if (s.size() > 32767) return Value::Error(E_VALUE);
    return Value::Str(s);
}
static Res FLeft(ARGS) { TEXTARG(0, s); NUMOPT(1, n, 1); if (n < 0) return Value::Error(E_VALUE); return Value::Str(s.substr(0, (size_t)std::min(n, 40000.0))); }
static Res FRight(ARGS) { TEXTARG(0, s); NUMOPT(1, n, 1); if (n < 0) return Value::Error(E_VALUE); size_t k = (size_t)std::min(n, (double)s.size()); return Value::Str(s.substr(s.size() - k)); }
static Res FMid(ARGS) { TEXTARG(0, s); NUMARG(1, p); NUMARG(2, n); if (p < 1 || n < 0) return Value::Error(E_VALUE); if (p > (double)s.size()) return Value::Str(L""); return Value::Str(s.substr((size_t)p - 1, (size_t)std::min(n, 40000.0))); }
static Res FLen(ARGS) { TEXTARG(0, s); return Value::Num((double)s.size()); }
static Res FLower(ARGS) { TEXTARG(0, s); return Value::Str(Fold(s)); }
static Res FUpper(ARGS) { TEXTARG(0, s); return Value::Str(Upper(s)); }
static Res FProper(ARGS) { TEXTARG(0, s); bool in = false; for (auto& c : s) { bool al = iswalpha(c) != 0; c = (wchar_t)(in ? towlower(c) : towupper(c)); in = al; } return Value::Str(s); }
static Res FTrim(ARGS) { TEXTARG(0, s); std::wstring o; for (wchar_t c : s) if (c != L' ' || (!o.empty() && o.back() != L' ')) o += c; if (!o.empty() && o.back() == L' ') o.pop_back(); return Value::Str(o); }
static Res FClean(ARGS) { TEXTARG(0, s); std::wstring o; for (wchar_t c : s) if (c >= 32) o += c; return Value::Str(o); }
static Res FExact(ARGS) { TEXTARG(0, x); TEXTARG(1, y); return Value::Bool(x == y); }
static Res FRept(ARGS) { TEXTARG(0, s); NUMARG(1, n); if (n < 0 || std::floor(n) * s.size() > 32767) return Value::Error(E_VALUE); std::wstring o; for (int i = 0; i < (int)n; ++i) o += s; return Value::Str(o); }
static Res FSubstitute(ARGS) {
    TEXTARG(0, s); TEXTARG(1, from); TEXTARG(2, to);
    NUMOPT(3, nth, 0);
    if (a.size() > 3 && !a[3].missing && nth < 1) return Value::Error(E_VALUE);
    if (from.empty()) return Value::Str(s);
    std::wstring o;
    size_t at = 0;
    int k = 0;
    for (;;) {
        size_t p = s.find(from, at);
        if (p == std::wstring::npos) break;
        ++k;
        o += s.substr(at, p - at) + (nth == 0 || k == (int)nth ? to : from);
        at = p + from.size();
    }
    return Value::Str(o + s.substr(at));
}
static Res FReplace(ARGS) { TEXTARG(0, s); NUMARG(1, p); NUMARG(2, n); TEXTARG(3, t); if (p < 1 || n < 0) return Value::Error(E_VALUE); size_t at = (size_t)std::min(p - 1, (double)s.size()); size_t k = (size_t)std::min(n, (double)(s.size() - at)); return Value::Str(s.substr(0, at) + t + s.substr(at + k)); }
static Res FFind(ARGS) { TEXTARG(0, w); TEXTARG(1, s); NUMOPT(2, p, 1); if (p < 1 || p > (double)s.size() + 1) return Value::Error(E_VALUE); size_t k = s.find(w, (size_t)p - 1); return k == std::wstring::npos ? Value::Error(E_VALUE) : Value::Num((double)k + 1); }
static Res FSearch(ARGS) {
    TEXTARG(0, w); TEXTARG(1, s); NUMOPT(2, p, 1);
    if (p < 1 || p > (double)s.size() + 1) return Value::Error(E_VALUE);
    std::wstring pat = Fold(w) + L"*", t = Fold(s);
    if (w.find_first_of(L"*?~") == std::wstring::npos) { size_t k = t.find(Fold(w), (size_t)p - 1); return k == std::wstring::npos ? Value::Error(E_VALUE) : Value::Num((double)k + 1); }
    for (size_t i = (size_t)p - 1; i <= t.size(); ++i) if (WildMatch(pat.c_str(), t.c_str() + i)) return Value::Num((double)i + 1);
    return Value::Error(E_VALUE);
}
static Res FText(ARGS) {
    Value v = e.One(a[0]);
    if (v.IsErr()) return v;
    TEXTARG(1, f);
    if (v.t == V_EMPTY) v = Value::Num(0);
    if (v.t == V_STR) { double n; if (ParseNumber(v.s, n)) v = Value::Num(n); }
    if (f.empty()) return Value::Str(L"");
    if (f == L"mm-dd-yy") f = L"mm\\-dd\\-yy";  // only the built-in format follows Windows
    return Value::Str(FormatValue(v, f, e.Src().date1904));
}
static Res FValue(ARGS) { Value v = e.One(a[0]); if (v.t == V_BOOL) return Value::Error(E_VALUE); double n; Value er; if (!Eval::Num(v, n, er)) return er; return Value::Num(n); }
static Res FChar(ARGS) { NUMARG(0, n); if (n < 1 || n >= 256) return Value::Error(E_VALUE); return Value::Str(std::wstring(1, (wchar_t)(int)n)); }
static Res FUnichar(ARGS) {
    NUMARG(0, n);
    long c = (long)n;
    if (c < 1 || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return Value::Error(E_VALUE);
    std::wstring s;
    if (c < 0x10000) s = (wchar_t)c; else { c -= 0x10000; s += (wchar_t)(0xD800 + (c >> 10)); s += (wchar_t)(0xDC00 + (c & 0x3FF)); }
    return Value::Str(s);
}
static Res FCode(ARGS) {
    TEXTARG(0, s);
    if (s.empty()) return Value::Error(E_VALUE);
    unsigned c = (unsigned)s[0];
    if (c >= 0xD800 && c < 0xDC00 && s.size() > 1) c = 0x10000 + ((c - 0xD800) << 10) + ((unsigned)s[1] - 0xDC00);
    return Value::Num(c);
}

// ---- dates and times
#define SERIAL(i, x) NUMARG(i, x) if (x < 0 || x >= 2958466) return Value::Error(E_NUM);
static Res FDate(ARGS) {
    NUMARG(0, y); NUMARG(1, m); NUMARG(2, d);
    y = std::floor(y);
    if (y < 1900) y += 1900;
    if (y > 9999 || std::fabs(m) > 120000 || std::fabs(d) > 3e6) return Value::Error(E_NUM);
    double s = DateToSerial((int)y, (int)std::floor(m), (int)std::floor(d), e.Src().date1904);
    return s < 0 || s >= 2958466 ? Value::Error(E_NUM) : Value::Num(s);
}
template <int K> static Res FDatePart(ARGS) {
    SERIAL(0, s);
    int p[3];
    SerialToDate(s, e.Src().date1904, p[0], p[1], p[2]);
    return Value::Num(p[K]);
}
template <int K> static Res FTimePart(ARGS) {
    NUMARG(0, s);
    if (s < 0) return Value::Error(E_NUM);
    long long t = (long long)std::floor((s - std::floor(s)) * 86400 + 0.5) % 86400;
    return Value::Num((double)(K == 0 ? t / 3600 : K == 1 ? t / 60 % 60 : t % 60));
}
static Res FTime(ARGS) { NUMARG(0, h); NUMARG(1, m); NUMARG(2, s); double t = (std::floor(h) * 3600 + std::floor(m) * 60 + std::floor(s)) / 86400; if (t < 0) return Value::Error(E_NUM); return Value::Num(t - std::floor(t)); }
static Res FNow(ARGS) { (void)a; return Value::Num(e.Src().now); }
static Res FToday(ARGS) { (void)a; return Value::Num(std::floor(e.Src().now)); }
static Res FWeekday(ARGS) {
    SERIAL(0, s);
    NUMOPT(1, k, 1);
    int d = WeekdayOf(s, e.Src().date1904), t = (int)k;  // 0 Sunday
    if (t == 1 || t == 17) return Value::Num(d + 1);
    if (t == 2 || t == 11) return Value::Num((d + 6) % 7 + 1);
    if (t == 3) return Value::Num((d + 6) % 7);
    if (t >= 12 && t <= 16) return Value::Num((d - (t - 10) + 7) % 7 + 1);
    return Value::Error(E_NUM);
}
static double AddMonths(double s, int n, bool d1904, bool endOfMonth) {
    int y, m, d;
    SerialToDate(s, d1904, y, m, d);
    if (endOfMonth) return DateToSerial(y, m + n + 1, 1, d1904) - 1;
    double first = DateToSerial(y, m + n, 1, d1904), next = DateToSerial(y, m + n + 1, 1, d1904);
    return first + std::min(d, (int)(next - first)) - 1;
}
template <bool EndM> static Res FEdate(ARGS) { SERIAL(0, s); NUMARG(1, n); double r = AddMonths(s, (int)n, e.Src().date1904, EndM); return r < 0 ? Value::Error(E_NUM) : Value::Num(r); }
static Res FDays(ARGS) { NUMARG(0, x); NUMARG(1, y); return Value::Num(std::floor(x) - std::floor(y)); }
static Res FDateDif(ARGS) {
    SERIAL(0, s); SERIAL(1, t);
    TEXTARG(2, u);
    u = Upper(u);
    if (s > t) return Value::Error(E_NUM);
    bool o = e.Src().date1904;
    int y1, m1, d1, y2, m2, d2;
    SerialToDate(s, o, y1, m1, d1);
    SerialToDate(t, o, y2, m2, d2);
    int months = (y2 - y1) * 12 + m2 - m1 - (d2 < d1 ? 1 : 0);
    if (u == L"D") return Value::Num(std::floor(t) - std::floor(s));
    if (u == L"M") return Value::Num(months);
    if (u == L"Y") return Value::Num(months / 12);
    if (u == L"YM") return Value::Num(months % 12);
    if (u == L"MD") return Value::Num(d2 >= d1 ? d2 - d1 : std::floor(t) - DateToSerial(y2, m2 - 1, d1, o));
    if (u == L"YD") { double b = DateToSerial(y2, m1, d1, o); if (b > std::floor(t)) b = DateToSerial(y2 - 1, m1, d1, o); return Value::Num(std::floor(t) - b); }
    return Value::Error(E_NUM);
}
static bool Holidays(Eval& e, std::vector<Res>& a, size_t i, std::vector<double>& h, Value& er) {
    if (a.size() <= i || a[i].missing) return true;
    std::vector<Res> f{a[i]};
    if (!Numbers(e, f, 0, er, h)) return false;
    for (auto& d : h) d = std::floor(d);
    return true;
}
static Res FNetworkdays(ARGS) {
    SERIAL(0, s); SERIAL(1, t);
    std::vector<double> h;
    Value er;
    if (!Holidays(e, a, 2, h, er)) return er;
    s = std::floor(s); t = std::floor(t);
    double sign = 1;
    if (s > t) { std::swap(s, t); sign = -1; }
    double n = 0;
    for (double d = s; d <= t; ++d) { int w = WeekdayOf(d, e.Src().date1904); if (w && w != 6 && std::find(h.begin(), h.end(), d) == h.end()) ++n; }
    return Value::Num(n * sign);
}
static Res FWorkday(ARGS) {
    SERIAL(0, s); NUMARG(1, n);
    std::vector<double> h;
    Value er;
    if (!Holidays(e, a, 2, h, er)) return er;
    s = std::floor(s);
    int left = (int)std::fabs(n), step = n < 0 ? -1 : 1;
    while (left > 0) {
        s += step;
        if (s < 0 || s >= 2958466) return Value::Error(E_NUM);
        int w = WeekdayOf(s, e.Src().date1904);
        if (w && w != 6 && std::find(h.begin(), h.end(), s) == h.end()) --left;
    }
    return Value::Num(s);
}
static Res FDateValue(ARGS) { TEXTARG(0, s); std::wstring f; Value v = ParseEntry(s, f, e.Src().date1904, 2000); if (v.t != V_NUM || !IsDateFormat(f)) return Value::Error(E_VALUE); return Value::Num(std::floor(v.n)); }
static Res FTimeValue(ARGS) { TEXTARG(0, s); std::wstring f; Value v = ParseEntry(s, f, false, 2000); if (v.t != V_NUM || !IsDateFormat(f)) return Value::Error(E_VALUE); return Value::Num(v.n - std::floor(v.n)); }
static Res FWeeknum(ARGS) {
    SERIAL(0, s); NUMOPT(1, k, 1);
    bool o = e.Src().date1904;
    s = std::floor(s);
    int y, m, d;
    if (k == 21) { double th = s - (WeekdayOf(s, o) + 6) % 7 + 3; SerialToDate(th, o, y, m, d); return Value::Num(std::floor((th - DateToSerial(y, 1, 1, o)) / 7) + 1); }
    if (k != 1 && k != 2 && k != 11 && k != 17) return Value::Error(E_NUM);
    SerialToDate(s, o, y, m, d);
    double j = DateToSerial(y, 1, 1, o);
    int first = (k == 2 || k == 11) ? (WeekdayOf(j, o) + 6) % 7 : WeekdayOf(j, o);
    return Value::Num(std::floor((s - j + first) / 7) + 1);
}
static Res FIsoWeek(ARGS) { std::vector<Res> b{a[0], Res(Value::Num(21))}; return FWeeknum(e, b); }

// ---- money
static Res FPmt(ARGS) {
    NUMARG(0, r); NUMARG(1, n); NUMARG(2, pv); NUMOPT(3, fv, 0); NUMOPT(4, ty, 0);
    if (n == 0) return Value::Error(E_NUM);
    if (r == 0) return Finite(-(pv + fv) / n);
    double p = std::pow(1 + r, n);
    return Finite(-(pv * p + fv) * r / ((p - 1) * (ty != 0 ? 1 + r : 1)));
}
static Res FFv(ARGS) { NUMARG(0, r); NUMARG(1, n); NUMARG(2, pmt); NUMOPT(3, pv, 0); NUMOPT(4, ty, 0); if (r == 0) return Finite(-(pv + pmt * n)); double p = std::pow(1 + r, n); return Finite(-(pv * p + pmt * (ty != 0 ? 1 + r : 1) * (p - 1) / r)); }
static Res FPv(ARGS) { NUMARG(0, r); NUMARG(1, n); NUMARG(2, pmt); NUMOPT(3, fv, 0); NUMOPT(4, ty, 0); if (r == 0) return Finite(-(fv + pmt * n)); double p = std::pow(1 + r, n); return Finite(-(fv + pmt * (ty != 0 ? 1 + r : 1) * (p - 1) / r) / p); }
static Res FNpv(ARGS) { NUMARG(0, r); if (r == -1) return Value::Error(E_DIV0); std::vector<double> v; Value er; if (!Numbers(e, a, 1, er, v)) return er; double s = 0, f = 1; for (double d : v) { f *= 1 + r; s += d / f; } return Finite(s); }

// ---- money: loans, savings, depreciation
static double PmtOf(double r, double n, double pv, double fv, double ty) {
    if (r == 0) return -(pv + fv) / n;
    double p = std::pow(1 + r, n);
    return -(pv * p + fv) * r / ((p - 1) * (ty != 0 ? 1 + r : 1));
}
static double FvOf(double r, double n, double pmt, double pv, double ty) {
    if (r == 0) return -(pv + pmt * n);
    double p = std::pow(1 + r, n);
    return -(pv * p + pmt * (ty != 0 ? 1 + r : 1) * (p - 1) / r);
}
static double IpmtOf(double r, double per, double n, double pv, double fv, double ty) {
    double pmt = PmtOf(r, n, pv, fv, ty);
    if (per == 1 && ty != 0) return 0;
    double i = FvOf(r, per - 1, pmt, pv, ty) * r;
    return ty != 0 ? i / (1 + r) : i;
}
static Res FNper(ARGS) {
    NUMARG(0, r); NUMARG(1, pmt); NUMARG(2, pv); NUMOPT(3, fv, 0); NUMOPT(4, ty, 0);
    if (r == 0) { if (pmt == 0) return Value::Error(E_NUM); return Finite(-(pv + fv) / pmt); }
    double k = pmt * (ty != 0 ? 1 + r : 1) / r;
    return Finite(std::log((k - fv) / (k + pv)) / std::log(1 + r));
}
// The rate at which f is 0: Newton steps from the guess, and a search between two signs when they fail.
static Value RateOf(const std::function<double(double)>& f, double guess) {
    double r = guess;
    for (int i = 0; i < 60; ++i) {
        double y = f(r), h = std::max(1e-7, std::fabs(r) * 1e-6), d = (f(r + h) - y) / h;
        if (!std::isfinite(y) || !std::isfinite(d) || d == 0) break;
        double next = r - y / d;
        if (next <= -1) next = (r - 1) / 2;
        if (std::fabs(next - r) < 1e-13 * std::max(1.0, std::fabs(next))) return Value::Num(next);
        r = next;
    }
    double a = -0.9999, fa = f(a);
    for (double b = -0.99; b < 1e4; b += std::max(0.01, std::fabs(b) * 0.05)) {
        double fb = f(b);
        if (std::isfinite(fa) && std::isfinite(fb) && (fa < 0) != (fb < 0)) {
            for (int i = 0; i < 200; ++i) { double m = (a + b) / 2, fm = f(m); if ((fm < 0) == (fa < 0)) { a = m; fa = fm; } else b = m; }
            return Value::Num((a + b) / 2);
        }
        a = b;
        fa = fb;
    }
    return Value::Error(E_NUM);
}
static Res FRate(ARGS) {
    NUMARG(0, n); NUMARG(1, pmt); NUMARG(2, pv); NUMOPT(3, fv, 0); NUMOPT(4, ty, 0); NUMOPT(5, g, 0.1);
    if (n <= 0) return Value::Error(E_NUM);
    return RateOf([&](double r) { return std::fabs(r) < 1e-12 ? pv + pmt * n + fv : -FvOf(r, n, pmt, pv, ty) + fv; }, g);
}
static Res FIrr(ARGS) {
    std::vector<Res> x{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, x, 0, er, v)) return er;
    NUMOPT(1, g, 0.1);
    bool in = false, out = false;
    for (double d : v) { in |= d > 0; out |= d < 0; }
    if (!in || !out) return Value::Error(E_NUM);
    return RateOf([&](double r) { double s = 0, f = 1; for (double d : v) { s += d / f; f *= 1 + r; } return s; }, g);
}
static Res FMirr(ARGS) {
    std::vector<Res> x{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, x, 0, er, v)) return er;
    NUMARG(1, fr); NUMARG(2, rr);
    double pos = 0, neg = 0;
    size_t n = v.size();
    for (size_t i = 0; i < n; ++i) { if (v[i] > 0) pos += v[i] * std::pow(1 + rr, (double)(n - 1 - i)); else neg += v[i] / std::pow(1 + fr, (double)i); }
    if (pos == 0 || neg == 0) return Value::Error(E_DIV0);
    return Finite(std::pow(-pos / neg, 1.0 / (n - 1)) - 1);
}
static bool Dated(Eval& e, const Res& vals, const Res& dates, std::vector<double>& v, std::vector<double>& d, Value& er) {
    std::vector<Res> x{vals}, y{dates};
    if (!Numbers(e, x, 0, er, v) || !Numbers(e, y, 0, er, d)) return false;
    er = Value::Error(E_NUM);
    if (v.size() != d.size() || v.empty()) return false;
    for (auto& t : d) { t = std::floor(t); if (t < std::floor(d[0])) return false; }
    return true;
}
static Res FXnpv(ARGS) {
    NUMARG(0, r);
    std::vector<double> v, d;
    Value er;
    if (!Dated(e, a[1], a[2], v, d, er)) return er;
    if (r <= -1) return Value::Error(E_NUM);
    double s = 0;
    for (size_t i = 0; i < v.size(); ++i) s += v[i] / std::pow(1 + r, (d[i] - d[0]) / 365);
    return Finite(s);
}
static Res FXirr(ARGS) {
    std::vector<double> v, d;
    Value er;
    if (!Dated(e, a[0], a[1], v, d, er)) return er;
    NUMOPT(2, g, 0.1);
    bool in = false, out = false;
    for (double x : v) { in |= x > 0; out |= x < 0; }
    if (!in || !out) return Value::Error(E_NUM);
    return RateOf([&](double r) { double s = 0; for (size_t i = 0; i < v.size(); ++i) s += v[i] / std::pow(1 + r, (d[i] - d[0]) / 365); return s; }, g);
}
template <bool Interest> static Res FPart(ARGS) {  // IPMT, PPMT
    NUMARG(0, r); NUMARG(1, per); NUMARG(2, n); NUMARG(3, pv); NUMOPT(4, fv, 0); NUMOPT(5, ty, 0);
    if (n <= 0 || per < 1 || per > n) return Value::Error(E_NUM);
    double i = IpmtOf(r, per, n, pv, fv, ty);
    return Finite(Interest ? i : PmtOf(r, n, pv, fv, ty) - i);
}
template <bool Interest> static Res FCumulative(ARGS) {  // CUMIPMT, CUMPRINC
    NUMARG(0, r); NUMARG(1, n); NUMARG(2, pv); NUMARG(3, from); NUMARG(4, to); NUMARG(5, ty);
    if (r <= 0 || n <= 0 || pv <= 0 || from < 1 || to < from || to > n) return Value::Error(E_NUM);
    double s = 0, pmt = PmtOf(r, n, pv, 0, ty);
    for (double p = std::ceil(from); p <= to && p < 1e6; ++p) { double i = IpmtOf(r, p, n, pv, 0, ty); s += Interest ? i : pmt - i; }
    return Finite(s);
}
static Res FSln(ARGS) { NUMARG(0, c); NUMARG(1, s); NUMARG(2, l); if (l == 0) return Value::Error(E_DIV0); return Finite((c - s) / l); }
static Res FSyd(ARGS) { NUMARG(0, c); NUMARG(1, s); NUMARG(2, l); NUMARG(3, p); if (l <= 0 || p < 1 || p > l) return Value::Error(E_NUM); return Finite((c - s) * (l - p + 1) * 2 / (l * (l + 1))); }
static Res FDdb(ARGS) {
    NUMARG(0, c); NUMARG(1, s); NUMARG(2, l); NUMARG(3, p); NUMOPT(4, k, 2);
    if (c < 0 || s < 0 || l <= 0 || p < 1 || p > l || k <= 0) return Value::Error(E_NUM);
    double was = p == 1 ? c : c * std::pow(1 - std::min(1.0, k / l), p - 1), now = c * std::pow(1 - std::min(1.0, k / l), p);
    return Finite(std::max(0.0, std::max(was, s) - std::max(now, s)));
}
static Res FEffect(ARGS) { NUMARG(0, r); NUMARG(1, n); n = std::floor(n); if (r <= 0 || n < 1) return Value::Error(E_NUM); return Finite(std::pow(1 + r / n, n) - 1); }
static Res FNominal(ARGS) { NUMARG(0, r); NUMARG(1, n); n = std::floor(n); if (r <= 0 || n < 1) return Value::Error(E_NUM); return Finite((std::pow(1 + r, 1 / n) - 1) * n); }
static Res FRri(ARGS) { NUMARG(0, n); NUMARG(1, pv); NUMARG(2, fv); if (n <= 0 || pv == 0) return Value::Error(E_NUM); return Finite(std::pow(fv / pv, 1 / n) - 1); }
static Res FPduration(ARGS) { NUMARG(0, r); NUMARG(1, pv); NUMARG(2, fv); if (r <= 0 || pv <= 0 || fv <= 0) return Value::Error(E_NUM); return Finite(std::log(fv / pv) / std::log(1 + r)); }

// ---- more statistics
template <int K> static Res FAllStat(ARGS) {  // AVERAGEA, MAXA, MINA: text in cells is 0, TRUE is 1
    std::vector<double> v;
    Value er;
    bool ok = true;
    for (auto& x : a) {
        auto take = [&](VType t, double n) { if (t == V_ERR) { if (ok) er = Value::Error((int)n); ok = false; } else if (t != V_EMPTY) v.push_back(t == V_STR ? 0 : n); };
        if (x.k == Res::RANGE) e.Src().Each(x.ref, [&](int, int, const CV& c) { take(c.t, c.n); });
        else if (x.k == Res::ARRAY) { for (auto& c : x.a->v) take(c.t, c.n); }
        else { double n; if (!Eval::Num(x.v, n, er)) return er; v.push_back(n); }
    }
    return ok ? Stat(K, v) : er;
}
template <int K> static Res FShape(ARGS) {
    std::vector<double> v;
    Value er;
    if (!Numbers(e, a, 0, er, v)) return er;
    double n = (double)v.size(), s = 0, m = 0;
    if (K == 0) { for (double d : v) s += d * d; return Finite(s); }                       // SUMSQ
    if (v.empty()) return Value::Error(E_NUM);
    if (K == 1) { for (double d : v) { if (d <= 0) return Value::Error(E_NUM); s += std::log(d); } return Finite(std::exp(s / n)); }  // GEOMEAN
    if (K == 2) { for (double d : v) { if (d <= 0) return Value::Error(E_NUM); s += 1 / d; } return Finite(n / s); }                  // HARMEAN
    for (double d : v) m += d / n;
    if (K == 3) { for (double d : v) s += (d - m) * (d - m); return Finite(s); }           // DEVSQ
    if (K == 4) { for (double d : v) s += std::fabs(d - m); return Finite(s / n); }        // AVEDEV
    double q = 0;
    for (double d : v) q += (d - m) * (d - m);
    double sd = std::sqrt(q / (n - 1));
    if (n < (K == 5 ? 3 : 4) || sd == 0) return Value::Error(E_DIV0);
    if (K == 5) { for (double d : v) s += std::pow((d - m) / sd, 3); return Finite(s * n / ((n - 1) * (n - 2))); }                    // SKEW
    for (double d : v) s += std::pow((d - m) / sd, 4);                                     // KURT
    return Finite(s * n * (n + 1) / ((n - 1) * (n - 2) * (n - 3)) - 3 * (n - 1) * (n - 1) / ((n - 2) * (n - 3)));
}
static bool Pairs(Eval& e, const Res& x, const Res& y, std::vector<double>& p, std::vector<double>& q, Value& er) {
    auto l = e.ToArray(x), r = e.ToArray(y);
    er = Value::Error(E_NA);
    if (l->v.size() != r->v.size()) return false;
    for (size_t i = 0; i < l->v.size(); ++i) {
        for (auto* v : {&l->v[i], &r->v[i]}) if (v->t == V_ERR) { er = *v; return false; }
        if (l->v[i].t == V_NUM && r->v[i].t == V_NUM) { p.push_back(l->v[i].n); q.push_back(r->v[i].n); }
    }
    er = Value::Error(E_DIV0);
    return !p.empty();
}
// CORREL and COVAR(x, y); SLOPE, INTERCEPT, RSQ, STEYX(known y, known x); FORECAST(x, known y, known x)
enum { P_CORREL, P_COVP, P_COVS, P_SLOPE, P_CUT, P_RSQ, P_STEYX, P_FORECAST };
template <int K> static Res FPair(ARGS) {
    double at = 0;
    size_t o = K == P_FORECAST ? 1 : 0;
    if (o) { NUMARG(0, x); at = x; }
    std::vector<double> y, x;
    Value er;
    if (!Pairs(e, a[o], a[o + 1], y, x, er)) return er;
    double n = (double)x.size(), mx = 0, my = 0, xx = 0, yy = 0, xy = 0;
    for (size_t i = 0; i < x.size(); ++i) { mx += x[i] / n; my += y[i] / n; }
    for (size_t i = 0; i < x.size(); ++i) { xx += (x[i] - mx) * (x[i] - mx); yy += (y[i] - my) * (y[i] - my); xy += (x[i] - mx) * (y[i] - my); }
    if (K == P_COVP) return Finite(xy / n);
    if (K == P_COVS) return n < 2 ? Value::Error(E_DIV0) : Finite(xy / (n - 1));
    if (xx == 0 || ((K == P_CORREL || K == P_RSQ) && yy == 0)) return Value::Error(E_DIV0);
    if (K == P_CORREL) return Finite(xy / std::sqrt(xx * yy));
    if (K == P_RSQ) return Finite(xy * xy / (xx * yy));
    if (K == P_SLOPE) return Finite(xy / xx);
    if (K == P_CUT) return Finite(my - xy / xx * mx);
    if (K == P_STEYX) return n < 3 ? Value::Error(E_DIV0) : Finite(std::sqrt((yy - xy * xy / xx) / (n - 2)));
    return Finite(my + xy / xx * (at - mx));
}
static Res FRankAvg(ARGS) {
    Res first = FRank(e, a);
    if (first.v.t != V_NUM) return first;
    NUMARG(0, x);
    std::vector<Res> f{a[1]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    return Value::Num(first.v.n + (std::count(v.begin(), v.end(), x) - 1) / 2.0);
}
static Res FPercentRank(ARGS) {
    std::vector<Res> f{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMARG(1, x); NUMOPT(2, digits, 3);
    if (v.empty() || digits < 1) return Value::Error(E_NUM);
    std::sort(v.begin(), v.end());
    if (x < v[0] || x > v.back()) return Value::Error(E_NA);
    if (v.size() == 1) return Value::Num(1);
    size_t i = std::lower_bound(v.begin(), v.end(), x) - v.begin();
    double p = v[i] == x ? (double)i : i - 1 + (x - v[i - 1]) / (v[i] - v[i - 1]);
    return Value::Num(Cut(p / (v.size() - 1), (int)digits, 2));
}
static Res FTrimMean(ARGS) {
    std::vector<Res> f{a[0]};
    std::vector<double> v;
    Value er;
    if (!Numbers(e, f, 0, er, v)) return er;
    NUMARG(1, p);
    if (p < 0 || p >= 1 || v.empty()) return Value::Error(E_NUM);
    std::sort(v.begin(), v.end());
    size_t k = (size_t)(v.size() * p / 2);
    double s = 0;
    for (size_t i = k; i < v.size() - k; ++i) s += v[i];
    return Finite(s / (v.size() - 2 * k));
}
static double Phi(double z) { return 0.5 * std::erfc(-z / std::sqrt(2.0)); }
static double Bell(double z) { return std::exp(-z * z / 2) / std::sqrt(2 * 3.14159265358979323846); }
static double PhiBack(double p) {
    double lo = -40, hi = 40;
    for (int i = 0; i < 200; ++i) { double m = (lo + hi) / 2; if (Phi(m) < p) lo = m; else hi = m; }
    return (lo + hi) / 2;
}
static Res FNormDist(ARGS) { NUMARG(0, x); NUMARG(1, m); NUMARG(2, s); BOOLOPT(3, c, true); if (s <= 0) return Value::Error(E_NUM); return Finite(c ? Phi((x - m) / s) : Bell((x - m) / s) / s); }
static Res FNormSDist(ARGS) { NUMARG(0, x); BOOLOPT(1, c, true); return Finite(c ? Phi(x) : Bell(x)); }
static Res FNormInv(ARGS) { NUMARG(0, p); NUMOPT(1, m, 0); NUMOPT(2, s, 1); if (p <= 0 || p >= 1 || s <= 0) return Value::Error(E_NUM); return Finite(m + s * PhiBack(p)); }
static Res FStandardize(ARGS) { NUMARG(0, x); NUMARG(1, m); NUMARG(2, s); if (s <= 0) return Value::Error(E_NUM); return Finite((x - m) / s); }

// ---- more mathematics
static double MSinh(double x) { return std::sinh(x); }
static double MCosh(double x) { return std::cosh(x); }
static double MTanh(double x) { return std::tanh(x); }
static double MAsinh(double x) { return std::asinh(x); }
static double MAcosh(double x) { return std::acosh(x); }
static double MAtanh(double x) { return std::atanh(x); }
static double MSqrtPi(double x) { return std::sqrt(x * 3.14159265358979323846); }
static double Choose(double n, double k) { double r = 1; k = std::min(k, n - k); for (double i = 1; i <= k && std::isfinite(r); ++i) r = std::round(r * (n - k + i) / i * 1e6) / 1e6; return r; }
static Res FCombin(ARGS) { NUMARG(0, n); NUMARG(1, k); n = std::trunc(n); k = std::trunc(k); if (n < 0 || k < 0 || k > n) return Value::Error(E_NUM); return Finite(Choose(n, k)); }
static Res FCombina(ARGS) { NUMARG(0, n); NUMARG(1, k); n = std::trunc(n); k = std::trunc(k); if (n < 0 || k < 0 || (n == 0 && k > 0)) return Value::Error(E_NUM); return Finite(k == 0 ? 1 : Choose(n + k - 1, k)); }
static Res FPermut(ARGS) { NUMARG(0, n); NUMARG(1, k); n = std::trunc(n); k = std::trunc(k); if (n <= 0 || k < 0 || k > n) return Value::Error(E_NUM); double r = 1; for (double i = 0; i < k && std::isfinite(r); ++i) r *= n - i; return Finite(r); }
static const wchar_t kDigits[] = L"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static std::wstring InBase(double n, int base, int places) {
    std::wstring s;
    for (; n >= 1; n = std::floor(n / base)) s.insert(s.begin(), kDigits[(int)std::fmod(n, base)]);
    if (s.empty()) s = L"0";
    while ((int)s.size() < places) s = L"0" + s;
    return s;
}
static bool FromBase(const std::wstring& t, int base, double& n) {
    n = 0;
    for (wchar_t c : Upper(t)) {
        const wchar_t* p = wcschr(kDigits, c);
        if (!c || !p || p - kDigits >= base) return false;
        n = n * base + (p - kDigits);
    }
    return true;
}
static Res FBase(ARGS) { NUMARG(0, n); NUMARG(1, b); NUMOPT(2, len, 0); n = std::floor(n); if (n < 0 || n >= 9007199254740992.0 || b < 2 || b > 36 || len < 0 || len > 255) return Value::Error(E_NUM); return Value::Str(InBase(n, (int)b, (int)len)); }
static Res FDecimal(ARGS) { TEXTARG(0, s); NUMARG(1, b); double n; if (b < 2 || b > 36 || s.size() > 255 || !FromBase(s, (int)b, n)) return Value::Error(E_NUM); return Finite(n); }
template <int B> static Res FDecTo(ARGS) {  // negative numbers in ten digits, as in Excel
    NUMARG(0, n); NUMOPT(1, p, 0);
    n = std::trunc(n);
    double half = std::pow((double)B, 10) / 2;
    if (n < -half || n >= half) return Value::Error(E_NUM);
    if (n < 0) return Value::Str(InBase(n + 2 * half, B, 10));
    std::wstring s = InBase(n, B, 0);
    if (p != 0 && (p < s.size() || p > 10)) return Value::Error(E_NUM);
    return Value::Str(InBase(n, B, (int)p));
}
template <int B> static Res FToDec(ARGS) {
    TEXTARG(0, s);
    double n, half = std::pow((double)B, 10) / 2;
    if (s.size() > 10 || !FromBase(s, B, n)) return Value::Error(E_NUM);
    return Value::Num(s.size() == 10 && n >= half ? n - 2 * half : n);
}
static Res FRoman(ARGS) {
    NUMARG(0, n);
    static const struct { int v; const wchar_t* s; } k[] = {{1000, L"M"}, {900, L"CM"}, {500, L"D"}, {400, L"CD"}, {100, L"C"}, {90, L"XC"}, {50, L"L"}, {40, L"XL"}, {10, L"X"}, {9, L"IX"}, {5, L"V"}, {4, L"IV"}, {1, L"I"}};
    if (n < 0 || n >= 4000) return Value::Error(E_VALUE);
    std::wstring o;
    int v = (int)n;
    for (auto& x : k) while (v >= x.v) { o += x.s; v -= x.v; }
    return Value::Str(o);
}
static Res FArabic(ARGS) {
    TEXTARG(0, s);
    int sum = 0, last = 0;
    for (size_t i = s.size(); i-- > 0;) {
        wchar_t c = (wchar_t)towupper(s[i]);
        int v = c == L'M' ? 1000 : c == L'D' ? 500 : c == L'C' ? 100 : c == L'L' ? 50 : c == L'X' ? 10 : c == L'V' ? 5 : c == L'I' ? 1 : 0;
        if (!v || sum > 1000000) return Value::Error(E_VALUE);
        sum += v < last ? -v : v;
        last = std::max(last, v);
    }
    return Value::Num(sum);
}

// ---- more text, dates and information
static Res FFixed(ARGS) {
    NUMARG(0, x); NUMOPT(1, d, 2); BOOLOPT(2, plain, false);
    if (d > 127) return Value::Error(E_VALUE);
    std::wstring f = plain ? L"0" : L"#,##0";
    if (d >= 1) f += L"." + std::wstring((size_t)std::min(30.0, d), L'0');
    return Value::Str(FormatValue(Value::Num(Cut(x, (int)std::max(-300.0, d), 0)), f, false));
}
template <bool Before> static Res FTextPart(ARGS) {
    TEXTARG(0, s); TEXTARG(1, w); NUMOPT(2, k, 1); NUMOPT(3, noCase, 0); NUMOPT(4, end, 0);
    if (k == 0 || w.empty()) return Value::Error(E_VALUE);
    std::wstring t = noCase != 0 ? Fold(s) : s, u = noCase != 0 ? Fold(w) : w;
    std::vector<size_t> at;
    for (size_t p = t.find(u); p != std::wstring::npos; p = t.find(u, p + u.size())) at.push_back(p);
    size_t n = (size_t)std::fabs(k);
    if (n > at.size()) {
        if (end != 0 && n == at.size() + 1) return Value::Str(Before == (k > 0) ? s : L"");
        if (a.size() > 5 && !a[5].missing) return e.One(a[5]);
        return Value::Error(E_NA);
    }
    size_t p = at[k > 0 ? n - 1 : at.size() - n];
    return Value::Str(Before ? s.substr(0, p) : s.substr(p + w.size()));
}
static Res FNumberValue(ARGS) {
    TEXTARG(0, s);
    std::wstring dec = L".", group = L",", o;
    if (a.size() > 1 && !a[1].missing) { TEXTARG(1, x); dec = x; }
    if (a.size() > 2 && !a[2].missing) { TEXTARG(2, x); group = x; }
    if (dec.empty()) return Value::Error(E_VALUE);
    int pct = 0;
    for (wchar_t c : s) { if (c == L' ' || (!group.empty() && c == group[0])) continue; if (c == L'%') { ++pct; continue; } o += c == dec[0] ? L'.' : c; }
    double n = 0;
    if (!o.empty() && !ParseNumber(o, n)) return Value::Error(E_VALUE);
    return Finite(n / std::pow(100, pct));
}
static Res FHyperlink(ARGS) { return a.size() > 1 && !a[1].missing ? e.One(a[1]) : e.One(a[0]); }
static double Days360(double s, double t, bool european, bool o) {
    int y1, m1, d1, y2, m2, d2;
    SerialToDate(s, o, y1, m1, d1);
    SerialToDate(t, o, y2, m2, d2);
    auto last = [&](int y, int m, int d) { return DateToSerial(y, m, d + 1, o) == DateToSerial(y, m + 1, 1, o); };
    if (european) { d1 = std::min(d1, 30); d2 = std::min(d2, 30); }
    else {
        if (d1 == 31 || (m1 == 2 && last(y1, m1, d1))) d1 = 30;
        if (d2 == 31) { if (d1 < 30) { ++m2; d2 = 1; } else d2 = 30; }
    }
    return (y2 - y1) * 360.0 + (m2 - m1) * 30 + d2 - d1;
}
static Res FDays360(ARGS) { SERIAL(0, s); SERIAL(1, t); BOOLOPT(2, eu, false); return Value::Num(Days360(s, t, eu, e.Src().date1904)); }
static Res FYearFrac(ARGS) {
    SERIAL(0, s); SERIAL(1, t); NUMOPT(2, basis, 0);
    bool o = e.Src().date1904;
    s = std::floor(s);
    t = std::floor(t);
    if (s > t) std::swap(s, t);
    int b = (int)basis;
    if (b == 0 || b == 4) return Finite(Days360(s, t, b == 4, o) / 360);
    if (b == 2) return Finite((t - s) / 360);
    if (b == 3) return Finite((t - s) / 365);
    if (b != 1) return Value::Error(E_NUM);
    int y1, m1, d1, y2, m2, d2;
    SerialToDate(s, o, y1, m1, d1);
    SerialToDate(t, o, y2, m2, d2);
    auto leap = [](int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); };
    double len;
    if (y1 == y2 || (y2 == y1 + 1 && (m2 < m1 || (m2 == m1 && d2 <= d1)))) {  // a year or less
        bool feb29 = y1 == y2 ? leap(y1) : (leap(y1) && s <= DateToSerial(y1, 2, 29, o)) || (leap(y2) && t >= DateToSerial(y2, 2, 29, o));
        len = feb29 ? 366 : 365;
    } else {
        double all = 0;
        for (int y = y1; y <= y2; ++y) all += leap(y) ? 366 : 365;
        len = all / (y2 - y1 + 1);
    }
    return Finite((t - s) / len);
}
static Res FType(ARGS) { if (Eval::Many(a[0])) return Value::Num(64); Value v = e.One(a[0]); return Value::Num(v.t == V_STR ? 2 : v.t == V_BOOL ? 4 : v.t == V_ERR ? 16 : 1); }
static Res FIsRef(ARGS) { (void)e; return Value::Bool(a[0].k == Res::RANGE); }
static Res FAddress(ARGS) {
    NUMARG(0, r); NUMARG(1, c); NUMOPT(2, k, 1); BOOLOPT(3, a1, true);
    if (r < 1 || c < 1 || r > kMaxRow || c > kMaxCol || k < 1 || k > 4 || !a1) return Value::Error(E_VALUE);
    int kind = (int)k;
    std::wstring s = (kind == 1 || kind == 3 ? L"$" : L"") + ColName((int)c - 1) + (kind <= 2 ? L"$" : L"") + std::to_wstring((int)r);
    if (a.size() > 4 && !a[4].missing) { TEXTARG(4, sh); s = QuoteSheet(sh) + L"!" + s; }
    return Value::Str(s);
}
struct Unit { const wchar_t* u; int kind; double k; };
static Res FConvert(ARGS) {
    NUMARG(0, x); TEXTARG(1, from); TEXTARG(2, to);
    static const Unit u[] = {
        {L"g", 0, 1}, {L"kg", 0, 1000}, {L"mg", 0, 0.001}, {L"lbm", 0, 453.59237}, {L"ozm", 0, 28.349523125}, {L"ton", 0, 907184.74}, {L"stone", 0, 6350.29318},
        {L"m", 1, 1}, {L"km", 1, 1000}, {L"cm", 1, 0.01}, {L"mm", 1, 0.001}, {L"mi", 1, 1609.344}, {L"Nmi", 1, 1852}, {L"in", 1, 0.0254}, {L"ft", 1, 0.3048}, {L"yd", 1, 0.9144},
        {L"yr", 2, 31557600}, {L"day", 2, 86400}, {L"d", 2, 86400}, {L"hr", 2, 3600}, {L"mn", 2, 60}, {L"min", 2, 60}, {L"sec", 2, 1}, {L"s", 2, 1},
        {L"l", 3, 1}, {L"L", 3, 1}, {L"lt", 3, 1}, {L"ml", 3, 0.001}, {L"tsp", 3, 0.00492892159375}, {L"tbs", 3, 0.01478676478125}, {L"cup", 3, 0.2365882365}, {L"pt", 3, 0.473176473}, {L"qt", 3, 0.946352946}, {L"gal", 3, 3.785411784}, {L"m3", 3, 1000},
        {L"m2", 4, 1}, {L"km2", 4, 1e6}, {L"cm2", 4, 1e-4}, {L"ha", 4, 1e4}, {L"ft2", 4, 0.09290304}, {L"in2", 4, 0.00064516}, {L"yd2", 4, 0.83612736}, {L"mi2", 4, 2589988.110336}, {L"uk_acre", 4, 4046.8564224},
        {L"km/h", 5, 1 / 3.6}, {L"km/hr", 5, 1 / 3.6}, {L"m/s", 5, 1}, {L"m/sec", 5, 1}, {L"m/h", 5, 1 / 3600.0}, {L"m/hr", 5, 1 / 3600.0}, {L"mph", 5, 0.44704}, {L"kn", 5, 1852 / 3600.0},
        {L"J", 6, 1}, {L"kJ", 6, 1000}, {L"cal", 6, 4.1868}, {L"kcal", 6, 4186.8}, {L"Wh", 6, 3600}, {L"kWh", 6, 3.6e6}, {L"BTU", 6, 1055.05585262},
        {L"bit", 7, 1}, {L"byte", 7, 8}, {L"kbyte", 7, 8000}, {L"Mbyte", 7, 8e6}, {L"Gbyte", 7, 8e9}};
    auto temp = [](const std::wstring& s) { return s == L"C" || s == L"cel" ? 1 : s == L"F" || s == L"fah" ? 2 : s == L"K" || s == L"kel" ? 3 : 0; };
    int p = temp(from), q = temp(to);
    if (p && q) { double k = p == 1 ? x + 273.15 : p == 2 ? (x + 459.67) / 1.8 : x; return p == q ? Value::Num(x) : Finite(q == 1 ? k - 273.15 : q == 2 ? k * 1.8 - 459.67 : k); }
    const Unit *f = nullptr, *t = nullptr;
    for (auto& i : u) { if (from == i.u) f = &i; if (to == i.u) t = &i; }
    if (!f || !t || f->kind != t->kind) return Value::Error(E_NA);
    return Finite(x * f->k / t->k);
}

static const std::map<std::wstring, FnInfo>& Functions() {
    static const std::map<std::wstring, FnInfo> m = {
        {L"SUM", {StatFn<9>, 1, -1, false, false}}, {L"AVERAGE", {StatFn<1>, 1, -1, false, false}},
        {L"MAX", {StatFn<4>, 1, -1, false, false}}, {L"MIN", {StatFn<5>, 1, -1, false, false}},
        {L"PRODUCT", {StatFn<6>, 1, -1, false, false}}, {L"STDEV", {StatFn<7>, 1, -1, false, false}},
        {L"STDEV.S", {StatFn<7>, 1, -1, false, false}}, {L"STDEVP", {StatFn<8>, 1, -1, false, false}},
        {L"STDEV.P", {StatFn<8>, 1, -1, false, false}}, {L"VAR", {StatFn<10>, 1, -1, false, false}},
        {L"VAR.S", {StatFn<10>, 1, -1, false, false}}, {L"VARP", {StatFn<11>, 1, -1, false, false}},
        {L"VAR.P", {StatFn<11>, 1, -1, false, false}}, {L"SUBTOTAL", {FSubtotal, 2, -1, false, false}},
        {L"COUNT", {FCount, 1, -1, false, false}}, {L"COUNTA", {FCountA, 1, -1, false, false}},
        {L"COUNTBLANK", {FCountBlank, 1, 1, false, false}}, {L"SUMPRODUCT", {FSumProduct, 1, -1, false, false}},
        {L"COUNTIF", {FCountIfs, 2, 2, false, false}}, {L"COUNTIFS", {FCountIfs, 2, -1, false, false}},
        {L"SUMIF", {FIf1<0>, 2, 3, false, false}}, {L"AVERAGEIF", {FIf1<1>, 2, 3, false, false}},
        {L"SUMIFS", {FIfs<0>, 3, -1, false, false}}, {L"AVERAGEIFS", {FIfs<1>, 3, -1, false, false}},
        {L"MAXIFS", {FIfs<2>, 3, -1, false, false}}, {L"MINIFS", {FIfs<3>, 3, -1, false, false}},
        {L"MEDIAN", {FMedian, 1, -1, false, false}}, {L"MODE", {FMode, 1, -1, false, false}}, {L"MODE.SNGL", {FMode, 1, -1, false, false}},
        {L"LARGE", {FKth<true>, 2, 2, false, false}}, {L"SMALL", {FKth<false>, 2, 2, false, false}},
        {L"RANK", {FRank, 2, 3, false, false}}, {L"RANK.EQ", {FRank, 2, 3, false, false}},
        {L"PERCENTILE", {FPercentile, 2, 2, false, false}}, {L"PERCENTILE.INC", {FPercentile, 2, 2, false, false}},
        {L"QUARTILE", {FQuartile, 2, 2, false, false}}, {L"QUARTILE.INC", {FQuartile, 2, 2, false, false}},
        {L"GCD", {FGcd, 1, -1, false, false}}, {L"LCM", {FLcm, 1, -1, false, false}},
        {L"INT", {Math1<MInt>, 1, 1, true, false}}, {L"ABS", {Math1<MAbs>, 1, 1, true, false}}, {L"SIGN", {Math1<MSign>, 1, 1, true, false}},
        {L"SQRT", {Math1<MSqrt>, 1, 1, true, false}}, {L"LN", {Math1<MLn>, 1, 1, true, false}}, {L"LOG10", {Math1<MLog10>, 1, 1, true, false}},
        {L"EXP", {Math1<MExp>, 1, 1, true, false}}, {L"SIN", {Math1<MSin>, 1, 1, true, false}}, {L"COS", {Math1<MCos>, 1, 1, true, false}},
        {L"TAN", {Math1<MTan>, 1, 1, true, false}}, {L"ASIN", {Math1<MAsin>, 1, 1, true, false}}, {L"ACOS", {Math1<MAcos>, 1, 1, true, false}},
        {L"ATAN", {Math1<MAtan>, 1, 1, true, false}}, {L"ATAN2", {FAtan2, 2, 2, true, false}}, {L"DEGREES", {Math1<MDeg>, 1, 1, true, false}},
        {L"RADIANS", {Math1<MRad>, 1, 1, true, false}}, {L"EVEN", {Math1<MEven>, 1, 1, true, false}}, {L"ODD", {Math1<MOdd>, 1, 1, true, false}},
        {L"FACT", {Math1<MFact>, 1, 1, true, false}}, {L"ROUND", {FRound, 2, 2, true, false}}, {L"ROUNDUP", {FRoundUp, 2, 2, true, false}},
        {L"ROUNDDOWN", {FRoundDown, 2, 2, true, false}}, {L"TRUNC", {FRoundDown, 1, 2, true, false}}, {L"MOD", {FMod, 2, 2, true, false}},
        {L"QUOTIENT", {FQuotient, 2, 2, true, false}}, {L"POWER", {FPower, 2, 2, true, false}}, {L"LOG", {FLog, 1, 2, true, false}},
        {L"PI", {FPi, 0, 0, true, false}}, {L"CEILING", {FCeiling, 1, 2, true, false}}, {L"FLOOR", {FFloor, 1, 2, true, false}},
        {L"CEILING.MATH", {FCeilingMath, 1, 3, true, false}}, {L"FLOOR.MATH", {FFloorMath, 1, 3, true, false}},
        {L"MROUND", {FMRound, 2, 2, true, false}}, {L"RAND", {FRand, 0, 0, true, true}}, {L"RANDBETWEEN", {FRandBetween, 2, 2, true, true}},
        {L"IF", {FIf, 2, 3, true, false}}, {L"AND", {FLogic<0>, 1, -1, false, false}}, {L"OR", {FLogic<1>, 1, -1, false, false}},
        {L"XOR", {FLogic<2>, 1, -1, false, false}}, {L"NOT", {FNot, 1, 1, true, false}}, {L"TRUE", {FTrue, 0, 0, true, false}},
        {L"FALSE", {FFalse, 0, 0, true, false}}, {L"IFERROR", {FIfError, 2, 2, true, false}}, {L"IFNA", {FIfNa, 2, 2, true, false}},
        {L"IFS", {FIfs2, 2, -1, true, false}}, {L"SWITCH", {FSwitch, 3, -1, true, false}}, {L"CHOOSE", {FChoose, 2, -1, true, false}},
        {L"VLOOKUP", {FVHLookup<true>, 3, 4, false, false}}, {L"HLOOKUP", {FVHLookup<false>, 3, 4, false, false}},
        {L"LOOKUP", {FLookup, 2, 3, false, false}}, {L"MATCH", {FMatch, 2, 3, false, false}}, {L"INDEX", {FIndex, 2, 3, false, false}},
        {L"OFFSET", {FOffset, 3, 5, false, true}}, {L"INDIRECT", {FIndirect, 1, 2, false, true}},
        {L"XLOOKUP", {FXLookup, 3, 6, false, false}}, {L"XMATCH", {FXMatch, 2, 4, false, false}},
        {L"ROW", {FRowCol<true>, 0, 1, false, false}}, {L"COLUMN", {FRowCol<false>, 0, 1, false, false}},
        {L"ROWS", {FRowsCols<true>, 1, 1, false, false}}, {L"COLUMNS", {FRowsCols<false>, 1, 1, false, false}},
        {L"ISBLANK", {FIs<0>, 1, 1, true, false}}, {L"ISNUMBER", {FIs<1>, 1, 1, true, false}}, {L"ISTEXT", {FIs<2>, 1, 1, true, false}},
        {L"ISERROR", {FIs<3>, 1, 1, true, false}}, {L"ISERR", {FIs<4>, 1, 1, true, false}}, {L"ISNA", {FIs<5>, 1, 1, true, false}},
        {L"ISLOGICAL", {FIs<6>, 1, 1, true, false}}, {L"ISNONTEXT", {FIs<7>, 1, 1, true, false}}, {L"ISEVEN", {FIs<8>, 1, 1, true, false}},
        {L"ISODD", {FIs<9>, 1, 1, true, false}}, {L"NA", {FNa, 0, 0, true, false}}, {L"N", {FN, 1, 1, true, false}}, {L"T", {FT, 1, 1, true, false}},
        {L"CONCATENATE", {FConcat, 1, -1, true, false}}, {L"CONCAT", {FConcat, 1, -1, false, false}}, {L"TEXTJOIN", {FTextJoin, 3, -1, false, false}},
        {L"LEFT", {FLeft, 1, 2, true, false}}, {L"RIGHT", {FRight, 1, 2, true, false}}, {L"MID", {FMid, 3, 3, true, false}},
        {L"LEN", {FLen, 1, 1, true, false}}, {L"LOWER", {FLower, 1, 1, true, false}}, {L"UPPER", {FUpper, 1, 1, true, false}},
        {L"PROPER", {FProper, 1, 1, true, false}}, {L"TRIM", {FTrim, 1, 1, true, false}}, {L"CLEAN", {FClean, 1, 1, true, false}},
        {L"EXACT", {FExact, 2, 2, true, false}}, {L"REPT", {FRept, 2, 2, true, false}}, {L"SUBSTITUTE", {FSubstitute, 3, 4, true, false}},
        {L"REPLACE", {FReplace, 4, 4, true, false}}, {L"FIND", {FFind, 2, 3, true, false}}, {L"SEARCH", {FSearch, 2, 3, true, false}},
        {L"TEXT", {FText, 2, 2, true, false}}, {L"VALUE", {FValue, 1, 1, true, false}}, {L"CHAR", {FChar, 1, 1, true, false}},
        {L"CODE", {FCode, 1, 1, true, false}}, {L"UNICHAR", {FUnichar, 1, 1, true, false}}, {L"UNICODE", {FCode, 1, 1, true, false}},
        {L"DATE", {FDate, 3, 3, true, false}}, {L"YEAR", {FDatePart<0>, 1, 1, true, false}}, {L"MONTH", {FDatePart<1>, 1, 1, true, false}},
        {L"DAY", {FDatePart<2>, 1, 1, true, false}}, {L"HOUR", {FTimePart<0>, 1, 1, true, false}}, {L"MINUTE", {FTimePart<1>, 1, 1, true, false}},
        {L"SECOND", {FTimePart<2>, 1, 1, true, false}}, {L"TIME", {FTime, 3, 3, true, false}}, {L"NOW", {FNow, 0, 0, true, true}},
        {L"TODAY", {FToday, 0, 0, true, true}}, {L"WEEKDAY", {FWeekday, 1, 2, true, false}}, {L"EDATE", {FEdate<false>, 2, 2, true, false}},
        {L"EOMONTH", {FEdate<true>, 2, 2, true, false}}, {L"DAYS", {FDays, 2, 2, true, false}}, {L"DATEDIF", {FDateDif, 3, 3, true, false}},
        {L"NETWORKDAYS", {FNetworkdays, 2, 3, false, false}}, {L"WORKDAY", {FWorkday, 2, 3, false, false}},
        {L"DATEVALUE", {FDateValue, 1, 1, true, false}}, {L"TIMEVALUE", {FTimeValue, 1, 1, true, false}},
        {L"WEEKNUM", {FWeeknum, 1, 2, true, false}}, {L"ISOWEEKNUM", {FIsoWeek, 1, 1, true, false}},
        {L"PMT", {FPmt, 3, 5, true, false}}, {L"FV", {FFv, 3, 5, true, false}}, {L"PV", {FPv, 3, 5, true, false}}, {L"NPV", {FNpv, 2, -1, false, false}},
        {L"NPER", {FNper, 3, 5, true, false}}, {L"RATE", {FRate, 3, 6, true, false}}, {L"IRR", {FIrr, 1, 2, false, false}},
        {L"MIRR", {FMirr, 3, 3, false, false}}, {L"XNPV", {FXnpv, 3, 3, false, false}}, {L"XIRR", {FXirr, 2, 3, false, false}},
        {L"IPMT", {FPart<true>, 4, 6, true, false}}, {L"PPMT", {FPart<false>, 4, 6, true, false}},
        {L"CUMIPMT", {FCumulative<true>, 6, 6, true, false}}, {L"CUMPRINC", {FCumulative<false>, 6, 6, true, false}},
        {L"SLN", {FSln, 3, 3, true, false}}, {L"SYD", {FSyd, 4, 4, true, false}}, {L"DDB", {FDdb, 4, 5, true, false}},
        {L"EFFECT", {FEffect, 2, 2, true, false}}, {L"NOMINAL", {FNominal, 2, 2, true, false}}, {L"RRI", {FRri, 3, 3, true, false}},
        {L"PDURATION", {FPduration, 3, 3, true, false}}, {L"AVERAGEA", {FAllStat<1>, 1, -1, false, false}},
        {L"MAXA", {FAllStat<4>, 1, -1, false, false}}, {L"MINA", {FAllStat<5>, 1, -1, false, false}},
        {L"SUMSQ", {FShape<0>, 1, -1, false, false}}, {L"GEOMEAN", {FShape<1>, 1, -1, false, false}},
        {L"HARMEAN", {FShape<2>, 1, -1, false, false}}, {L"DEVSQ", {FShape<3>, 1, -1, false, false}},
        {L"AVEDEV", {FShape<4>, 1, -1, false, false}}, {L"SKEW", {FShape<5>, 1, -1, false, false}},
        {L"KURT", {FShape<6>, 1, -1, false, false}}, {L"CORREL", {FPair<P_CORREL>, 2, 2, false, false}},
        {L"PEARSON", {FPair<P_CORREL>, 2, 2, false, false}}, {L"COVAR", {FPair<P_COVP>, 2, 2, false, false}},
        {L"COVARIANCE.P", {FPair<P_COVP>, 2, 2, false, false}}, {L"COVARIANCE.S", {FPair<P_COVS>, 2, 2, false, false}},
        {L"SLOPE", {FPair<P_SLOPE>, 2, 2, false, false}}, {L"INTERCEPT", {FPair<P_CUT>, 2, 2, false, false}},
        {L"RSQ", {FPair<P_RSQ>, 2, 2, false, false}}, {L"STEYX", {FPair<P_STEYX>, 2, 2, false, false}},
        {L"FORECAST", {FPair<P_FORECAST>, 3, 3, false, false}}, {L"FORECAST.LINEAR", {FPair<P_FORECAST>, 3, 3, false, false}},
        {L"RANK.AVG", {FRankAvg, 2, 3, false, false}}, {L"PERCENTRANK", {FPercentRank, 2, 3, false, false}},
        {L"PERCENTRANK.INC", {FPercentRank, 2, 3, false, false}}, {L"TRIMMEAN", {FTrimMean, 2, 2, false, false}},
        {L"NORMDIST", {FNormDist, 4, 4, true, false}}, {L"NORM.DIST", {FNormDist, 4, 4, true, false}},
        {L"NORMSDIST", {FNormSDist, 1, 1, true, false}}, {L"NORM.S.DIST", {FNormSDist, 2, 2, true, false}},
        {L"NORMINV", {FNormInv, 3, 3, true, false}}, {L"NORM.INV", {FNormInv, 3, 3, true, false}},
        {L"NORMSINV", {FNormInv, 1, 1, true, false}}, {L"NORM.S.INV", {FNormInv, 1, 1, true, false}},
        {L"STANDARDIZE", {FStandardize, 3, 3, true, false}}, {L"SINH", {Math1<MSinh>, 1, 1, true, false}},
        {L"COSH", {Math1<MCosh>, 1, 1, true, false}}, {L"TANH", {Math1<MTanh>, 1, 1, true, false}},
        {L"ASINH", {Math1<MAsinh>, 1, 1, true, false}}, {L"ACOSH", {Math1<MAcosh>, 1, 1, true, false}},
        {L"ATANH", {Math1<MAtanh>, 1, 1, true, false}}, {L"SQRTPI", {Math1<MSqrtPi>, 1, 1, true, false}},
        {L"COMBIN", {FCombin, 2, 2, true, false}}, {L"COMBINA", {FCombina, 2, 2, true, false}}, {L"PERMUT", {FPermut, 2, 2, true, false}},
        {L"BASE", {FBase, 2, 3, true, false}}, {L"DECIMAL", {FDecimal, 2, 2, true, false}}, {L"DEC2BIN", {FDecTo<2>, 1, 2, true, false}},
        {L"DEC2OCT", {FDecTo<8>, 1, 2, true, false}}, {L"DEC2HEX", {FDecTo<16>, 1, 2, true, false}},
        {L"BIN2DEC", {FToDec<2>, 1, 1, true, false}}, {L"OCT2DEC", {FToDec<8>, 1, 1, true, false}},
        {L"HEX2DEC", {FToDec<16>, 1, 1, true, false}}, {L"ROMAN", {FRoman, 1, 1, true, false}}, {L"ARABIC", {FArabic, 1, 1, true, false}},
        {L"CONVERT", {FConvert, 3, 3, true, false}}, {L"FIXED", {FFixed, 1, 3, true, false}},
        {L"TEXTBEFORE", {FTextPart<true>, 2, 6, true, false}}, {L"TEXTAFTER", {FTextPart<false>, 2, 6, true, false}},
        {L"NUMBERVALUE", {FNumberValue, 1, 3, true, false}}, {L"HYPERLINK", {FHyperlink, 1, 2, true, false}},
        {L"DAYS360", {FDays360, 2, 3, true, false}}, {L"YEARFRAC", {FYearFrac, 2, 3, true, false}}, {L"TYPE", {FType, 1, 1, false, false}},
        {L"ISREF", {FIsRef, 1, 1, false, false}}, {L"ADDRESS", {FAddress, 2, 5, true, false}},
    };
    return m;
}

std::vector<std::wstring> FunctionNames() {
    std::vector<std::wstring> v;
    for (auto& f : Functions()) v.push_back(f.first);
    return v;
}
bool FunctionTakes(const std::wstring& name, int lo, int hi) {
    auto it = Functions().find(name);
    if (it == Functions().end()) return false;
    const FnInfo& f = it->second;
    return lo >= f.lo && (f.hi < 0 || (hi >= 0 && hi <= f.hi));
}

}  // namespace xl
