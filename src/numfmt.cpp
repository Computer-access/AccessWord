#include "numfmt.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <cwctype>
#include <vector>

namespace xl {

NumLocale g_numLocale;

static const wchar_t* kErr[] = {L"", L"#NULL!", L"#DIV/0!", L"#VALUE!", L"#REF!", L"#NAME?", L"#NUM!", L"#N/A", L"#SPILL!", L"#CALC!"};
const wchar_t* ErrText(int e) { return e >= 1 && e <= E_CALC ? kErr[e] : L"#VALUE!"; }
int ErrFromText(const std::wstring& s) {
    for (int i = 1; i <= E_CALC; ++i) if (s == kErr[i]) return i;
    return 0;
}

// ---------------------------------------------------------------- built-in formats
struct Builtin { int id; const wchar_t* code; };
static const Builtin kBuiltin[] = {
    {0, L"General"}, {1, L"0"}, {2, L"0.00"}, {3, L"#,##0"}, {4, L"#,##0.00"}, {9, L"0%"}, {10, L"0.00%"},
    {11, L"0.00E+00"}, {12, L"# ?/?"}, {13, L"# ?" L"?/?" L"?"}, {14, L"mm-dd-yy"}, {15, L"d-mmm-yy"}, {16, L"d-mmm"},
    {17, L"mmm-yy"}, {18, L"h:mm AM/PM"}, {19, L"h:mm:ss AM/PM"}, {20, L"h:mm"}, {21, L"h:mm:ss"},
    {22, L"m/d/yy h:mm"}, {37, L"#,##0_);(#,##0)"}, {38, L"#,##0_);[Red](#,##0)"}, {39, L"#,##0.00_);(#,##0.00)"},
    {40, L"#,##0.00_);[Red](#,##0.00)"}, {41, L"_(* #,##0_);_(* (#,##0);_(* \"-\"_);_(@_)"},
    {42, L"_($* #,##0_);_($* (#,##0);_($* \"-\"_);_(@_)"},
    {43, L"_(* #,##0.00_);_(* (#,##0.00);_(* \"-\"??_);_(@_)"},
    {44, L"_($* #,##0.00_);_($* (#,##0.00);_($* \"-\"??_);_(@_)"}, {45, L"mm:ss"}, {46, L"[h]:mm:ss"},
    {47, L"mmss.0"}, {48, L"##0.0E+0"}, {49, L"@"}};

const wchar_t* BuiltinFormat(int id) {
    for (auto& b : kBuiltin) if (b.id == id) return b.code;
    return nullptr;
}
int BuiltinFormatId(const std::wstring& code) {
    for (auto& b : kBuiltin) if (code == b.code) return b.id;
    return -1;
}

// ---------------------------------------------------------------- decimal digits
// Excel works with 15 digits: 1.005 shown with two decimals is 1.01 there, though the binary
// number is a little smaller. So rounding is done on the 15 decimal digits.
struct Dec {
    std::string dig;  // digits without leading zeros
    int exp = 0;      // value = 0.dig * 10^exp
};
static Dec ToDec(double v) {
    Dec d;
    v = std::fabs(v);
    if (v == 0 || !std::isfinite(v)) return d;
    char b[40];
    snprintf(b, sizeof(b), "%.14e", v);
    d.dig = std::string(1, b[0]) + std::string(b + 2, 14);
    d.exp = atoi(strchr(b, 'e') + 1) + 1;
    while (!d.dig.empty() && d.dig.back() == '0') d.dig.pop_back();
    return d;
}
static void RoundTo(Dec& d, int decimals) {
    int keep = d.exp + decimals;  // digits kept
    if (keep >= (int)d.dig.size()) return;
    if (keep < 0) { d.dig.clear(); d.exp = 0; return; }
    bool up = d.dig[keep] >= '5';
    d.dig.resize(keep);
    if (up) {
        int i = keep - 1;
        while (i >= 0 && d.dig[i] == '9') { d.dig[i] = '0'; --i; }
        if (i >= 0) ++d.dig[i];
        else { d.dig.insert(d.dig.begin(), '1'); ++d.exp; }
    }
    while (!d.dig.empty() && d.dig.back() == '0') d.dig.pop_back();
    if (d.dig.empty()) d.exp = 0;
}
// integer digits ("" for zero) and exactly `decimals` digits after the point
static void Split(const Dec& d, int decimals, std::string& ip, std::string& fp) {
    ip.clear();
    fp.clear();
    if (d.exp > 0) {
        ip = d.dig.substr(0, std::min<size_t>(d.exp, d.dig.size()));
        if ((int)ip.size() < d.exp) ip.append(d.exp - ip.size(), '0');
    }
    for (int i = 0; i < decimals; ++i) {
        int k = d.exp + i;
        fp.push_back(k >= 0 && k < (int)d.dig.size() ? d.dig[k] : '0');
    }
}

double RoundDec(double v, int decimals) {
    if (!std::isfinite(v) || v == 0) return v;
    Dec d = ToDec(v);
    if (d.exp + decimals >= 15) return v;
    RoundTo(d, decimals);
    if (d.dig.empty()) return 0;
    std::string s = "0." + d.dig + "e" + std::to_string(d.exp);
    double r = strtod(s.c_str(), nullptr);
    return v < 0 ? -r : r;
}

static std::wstring Wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }

static std::wstring Scientific(double v, int maxDecimals) {
    char b[48];
    snprintf(b, sizeof(b), "%.*e", maxDecimals, v);
    std::string s = b;
    size_t e = s.find('e');
    std::string m = s.substr(0, e);
    int x = atoi(s.c_str() + e + 1);
    if (m.find('.') != std::string::npos) {
        while (m.back() == '0') m.pop_back();
        if (m.back() == '.') m.pop_back();
    }
    snprintf(b, sizeof(b), "E%c%02d", x < 0 ? '-' : '+', std::abs(x));
    return Wide(m + b);
}

static std::wstring Plain(double v, int maxDecimals) {
    Dec d = ToDec(v);
    RoundTo(d, maxDecimals);
    std::string ip, fp;
    Split(d, std::max(0, std::min(maxDecimals, (int)d.dig.size() - d.exp)), ip, fp);
    if (ip.empty()) ip = "0";
    std::string s = (v < 0 && !d.dig.empty() ? "-" : "") + ip;
    while (!fp.empty() && fp.back() == '0') fp.pop_back();
    if (!fp.empty()) s += "." + fp;
    return Wide(s);
}

// As Excel's General, but whole numbers of up to 15 digits are given in full (Excel writes
// 1.23457E+11 from 12 digits on, which says nothing about an account or card number).
std::wstring GeneralNumber(double v) {
    if (v == 0) return L"0";
    double a = std::fabs(v);
    if (a >= 1e15) return Scientific(v, 5);
    if (a < 1e-4) {
        std::wstring p = Plain(v, 9);
        double back = wcstod(p.c_str(), nullptr);
        if (std::fabs(back - v) <= a * 1e-14) return p;
        return Scientific(v, 5);
    }
    int ints = a < 1 ? 1 : (int)std::floor(std::log10(a)) + 1;
    return Plain(v, std::max(0, 10 - ints));
}

std::wstring FullNumber(double v) {
    double a = std::fabs(v);
    if (v == 0) return L"0";
    if (a >= 1e21 || a < 1e-9) return Scientific(v, 14);
    return Plain(v, 30);
}

// ---------------------------------------------------------------- dates
static long long DaysFromCivil(long long y, int m, int d) {  // days since 1970-01-01
    y -= m <= 2;
    long long era = (y >= 0 ? y : y - 399) / 400;
    long long yoe = y - era * 400;
    long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}
static void CivilFromDays(long long z, int& y, int& m, int& d) {
    z += 719468;
    long long era = (z >= 0 ? z : z - 146096) / 146097;
    long long doe = z - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    long long mp = (5 * doy + 2) / 153;
    d = (int)(doy - (153 * mp + 2) / 5 + 1);
    m = (int)(mp < 10 ? mp + 3 : mp - 9);
    y = (int)(yoe + era * 400 + (m <= 2));
}

void SerialToDate(double serial, bool date1904, int& y, int& m, int& d) {
    long long n = (long long)std::floor(serial);
    if (date1904) { CivilFromDays(n - 24107, y, m, d); return; }  // 1904-01-01 is day 0
    if (n == 60) { y = 1900; m = 2; d = 29; return; }             // Excel's 29 February 1900
    if (n == 0) { y = 1900; m = 1; d = 0; return; }
    if (n < 60) ++n;
    CivilFromDays(n - 25569, y, m, d);
}

double DateToSerial(int y, int m, int d, bool date1904) {
    long long mm = (long long)y * 12 + (m - 1);
    long long yy = mm >= 0 ? mm / 12 : (mm - 11) / 12;
    int mo = (int)(mm - yy * 12) + 1;
    long long n = DaysFromCivil(yy, mo, 1) + (d - 1);
    if (date1904) return (double)(n + 24107);
    n += 25569;
    if (n <= 60) --n;
    if (y == 1900 && m == 2 && d == 29) return 60;
    return (double)n;
}

int WeekdayOf(double serial, bool date1904) {
    long long n = (long long)std::floor(serial);
    if (date1904) n += 1462;
    return (int)(((n - 1) % 7 + 7) % 7);  // day 1 (1 January 1900) is a Sunday for Excel
}

// ---------------------------------------------------------------- format codes
enum TokKind { T_LIT, T_DIGIT, T_POINT, T_COMMA, T_PERCENT, T_EXP, T_SLASH, T_TEXT, T_GENERAL, T_DATE, T_AMPM, T_ELAPSED, T_FRACSEC };
struct Tok { TokKind k; std::wstring s; int n = 0; };
struct Section {
    std::vector<Tok> t;
    int cond = 0;  // 1 <, 2 <=, 3 =, 4 >=, 5 >, 6 <>
    double limit = 0;
    bool date = false, text = false, digits = false;
};

static bool SameNoCase(const std::wstring& a, size_t at, const wchar_t* b) {
    for (size_t i = 0; b[i]; ++i) if (at + i >= a.size() || towlower(a[at + i]) != towlower(b[i])) return false;
    return true;
}

static std::vector<Section> ParseFormat(const std::wstring& f) {
    std::vector<Section> out(1);
    auto lit = [&](const std::wstring& s) {
        auto& t = out.back().t;
        if (!t.empty() && t.back().k == T_LIT) t.back().s += s; else t.push_back({T_LIT, s});
    };
    for (size_t i = 0; i < f.size(); ++i) {
        wchar_t c = f[i];
        Section& sec = out.back();
        if (c == L';') { out.emplace_back(); continue; }
        if (c == L'"') {
            size_t e = f.find(L'"', i + 1);
            if (e == std::wstring::npos) e = f.size();
            lit(f.substr(i + 1, e - i - 1));
            i = e;
            continue;
        }
        if (c == L'\\') { if (++i < f.size()) lit(std::wstring(1, f[i])); continue; }
        if (c == L'_') { ++i; lit(L" "); continue; }
        if (c == L'*') { ++i; continue; }
        if (c == L'[') {
            size_t e = f.find(L']', i);
            if (e == std::wstring::npos) { lit(L"["); continue; }
            std::wstring in = f.substr(i + 1, e - i - 1);
            i = e;
            if (in.empty()) continue;
            if (in[0] == L'$') {
                size_t dash = in.find(L'-');
                std::wstring sym = in.substr(1, dash == std::wstring::npos ? std::wstring::npos : dash - 1);
                if (!sym.empty()) lit(sym);
                continue;
            }
            wchar_t l = (wchar_t)towlower(in[0]);
            if ((l == L'h' || l == L'm' || l == L's') && in.find_first_not_of(std::wstring(1, in[0])) == std::wstring::npos) {
                sec.t.push_back({T_ELAPSED, std::wstring(1, l), (int)in.size()});
                sec.date = true;
                continue;
            }
            if (in[0] == L'<' || in[0] == L'>' || in[0] == L'=') {
                size_t p = 1;
                bool eq = in.size() > 1 && in[1] == L'=', ne = in.size() > 1 && in[0] == L'<' && in[1] == L'>';
                if (eq || ne) ++p;
                sec.cond = ne ? 6 : in[0] == L'<' ? (eq ? 2 : 1) : in[0] == L'>' ? (eq ? 4 : 5) : 3;
                sec.limit = wcstod(in.c_str() + p, nullptr);
            }
            continue;  // a colour, or something else that is not shown
        }
        if (SameNoCase(f, i, L"General")) { sec.t.push_back({T_GENERAL, L""}); sec.digits = true; i += 6; continue; }
        if (SameNoCase(f, i, L"AM/PM")) { sec.t.push_back({T_AMPM, L"AM/PM"}); sec.date = true; i += 4; continue; }
        if (SameNoCase(f, i, L"A/P")) { sec.t.push_back({T_AMPM, L"A/P"}); sec.date = true; i += 2; continue; }
        if (c == L'0' || c == L'#' || c == L'?') {
            if (sec.date && c == L'0' && !sec.t.empty() && sec.t.back().k == T_FRACSEC) { ++sec.t.back().n; continue; }
            sec.t.push_back({T_DIGIT, std::wstring(1, c)});
            sec.digits = true;
            continue;
        }
        if (c == L'.') {
            if (sec.date && i + 1 < f.size() && f[i + 1] == L'0') { sec.t.push_back({T_FRACSEC, L"", 0}); continue; }
            sec.t.push_back({T_POINT, L"."});
            continue;
        }
        if (c == L',') { sec.t.push_back({T_COMMA, L","}); continue; }
        if (c == L'%') { sec.t.push_back({T_PERCENT, L"%"}); continue; }
        if (c == L'@') { sec.t.push_back({T_TEXT, L"@"}); sec.text = true; continue; }
        if (c == L'/') { sec.t.push_back({T_SLASH, L"/"}); continue; }
        if ((c == L'E' || c == L'e') && i + 1 < f.size() && (f[i + 1] == L'+' || f[i + 1] == L'-')) {
            sec.t.push_back({T_EXP, std::wstring(1, f[i + 1])});
            ++i;
            continue;
        }
        wchar_t l = (wchar_t)towlower(c);
        if (l == L'y' || l == L'm' || l == L'd' || l == L'h' || l == L's' || l == L'e' || l == L'b') {
            size_t e = i;
            while (e < f.size() && towlower(f[e]) == (wint_t)l) ++e;
            sec.t.push_back({T_DATE, std::wstring(1, l), (int)(e - i)});
            sec.date = true;
            i = e - 1;
            continue;
        }
        lit(std::wstring(1, c));
    }
    // m is minutes after h or before s
    for (auto& s : out) {
        if (!s.date) continue;
        int prev = -1;
        for (size_t i = 0; i < s.t.size(); ++i) {
            Tok& t = s.t[i];
            if (t.k != T_DATE && t.k != T_ELAPSED) continue;
            if (t.k == T_DATE && t.s == L"m" && t.n <= 2) {
                bool min = prev >= 0 && s.t[prev].s == L"h";
                for (size_t j = i + 1; !min && j < s.t.size(); ++j) {
                    if (s.t[j].k != T_DATE && s.t[j].k != T_ELAPSED) continue;
                    min = s.t[j].s == L"s";
                    break;
                }
                if (min) t.s = L"n";
            }
            prev = (int)i;
        }
    }
    return out;
}

bool IsDateFormat(const std::wstring& code) {
    if (code.empty() || code == L"General") return false;
    auto s = ParseFormat(code);
    return !s.empty() && s[0].date;
}

static const wchar_t* kMonths[] = {L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August",
                                   L"September", L"October", L"November", L"December"};
static const wchar_t* kDays[] = {L"Sunday", L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday"};

static std::wstring Pad(long long v, int w) {
    std::wstring s = std::to_wstring(v);
    while ((int)s.size() < w) s = L"0" + s;
    return s;
}

static std::wstring FormatDate(double v, const Section& sec, bool date1904) {
    if (v < 0 || v > 2958465.99999999) return L"########";
    bool ampm = false;
    int frac = 0;
    bool secs = false;
    for (auto& t : sec.t) {
        if (t.k == T_AMPM) ampm = true;
        if (t.k == T_FRACSEC) frac = std::max(frac, t.n);
        if ((t.k == T_DATE || t.k == T_ELAPSED) && t.s == L"s") secs = true;
    }
    (void)secs;
    double unit = std::pow(10.0, frac);
    double total = std::floor(v * 86400.0 * unit + 0.5);  // in the smallest shown part of a second
    double days = std::floor(total / (86400.0 * unit));
    double rest = total - days * 86400.0 * unit;
    long long sub = (long long)std::fmod(rest, unit);
    long long s = (long long)(rest / unit);
    long long all = (long long)(total / unit);
    int H = (int)(s / 3600), M = (int)(s / 60 % 60), S = (int)(s % 60);
    int y, mo, d;
    SerialToDate(days, date1904, y, mo, d);
    std::wstring o;
    for (auto& t : sec.t) {
        switch (t.k) {
        case T_LIT: case T_SLASH: case T_POINT: case T_COMMA: case T_PERCENT: o += t.s; break;
        case T_DIGIT: o += L"0"; break;
        case T_AMPM: o += t.s == L"A/P" ? (H < 12 ? L"A" : L"P") : (H < 12 ? L"AM" : L"PM"); break;
        case T_FRACSEC: o += L"." + Pad(sub, t.n); break;
        case T_ELAPSED:
            if (t.s == L"h") o += Pad(all / 3600, t.n);
            else if (t.s == L"m") o += Pad(all / 60, t.n);
            else o += Pad(all, t.n);
            break;
        case T_DATE:
            switch (t.s[0]) {
            case L'y': o += t.n <= 2 ? Pad(y % 100, 2) : Pad(y, 4); break;
            case L'e': o += Pad(y, 4); break;
            case L'b': o += t.n <= 2 ? Pad((y + 543) % 100, 2) : Pad(y + 543, 4); break;
            case L'm':
                if (t.n <= 2) o += Pad(mo, t.n);
                else if (t.n == 3) o += std::wstring(kMonths[mo - 1]).substr(0, 3);
                else if (t.n == 5) o += std::wstring(kMonths[mo - 1]).substr(0, 1);
                else o += kMonths[mo - 1];
                break;
            case L'd':
                if (t.n <= 2) o += Pad(d, t.n);
                else {
                    std::wstring w = kDays[WeekdayOf(days, date1904)];
                    o += t.n == 3 ? w.substr(0, 3) : w;
                }
                break;
            case L'h': o += Pad(ampm ? (H % 12 ? H % 12 : 12) : H, std::min(t.n, 2)); break;
            case L'n': o += Pad(M, std::min(t.n, 2)); break;
            case L's': o += Pad(S, std::min(t.n, 2)); break;
            }
            break;
        default: break;
        }
    }
    return o;
}

static std::string Group(const std::string& ip, bool on) {
    if (!on || ip.size() <= 3) return ip;
    std::string o;
    size_t n = ip.size();
    for (size_t i = 0; i < n; ++i) {
        size_t left = n - i;  // digits from here to the end
        bool sep = i && (g_numLocale.indianGroups ? (left == 3 || (left > 3 && (left - 3) % 2 == 0)) : left % 3 == 0);
        if (sep) o.push_back(',');
        o.push_back(ip[i]);
    }
    return o;
}

static std::wstring FormatFraction(double v, const Section& sec) {
    // "# ?/?" and "# ??/??", or a fixed denominator as in "# ?/8"
    size_t slash = 0;
    while (slash < sec.t.size() && sec.t[slash].k != T_SLASH) ++slash;
    int digits = 0, fixed = 0;
    bool whole = false, sawGap = false;
    for (size_t i = slash + 1; i < sec.t.size(); ++i) {
        if (sec.t[i].k == T_DIGIT) ++digits;
        else if (sec.t[i].k == T_LIT) { int f = (int)wcstol(sec.t[i].s.c_str(), nullptr, 10); if (f > 0 && !digits) { fixed = f; } }
    }
    for (size_t i = slash; i-- > 0;) {
        if (sec.t[i].k == T_LIT) sawGap = true;
        else if (sec.t[i].k == T_DIGIT && sawGap) whole = true;
    }
    v = std::fabs(v);
    double ip = whole ? std::floor(v + 1e-12) : 0, f = v - ip;
    long long bn = 0, bd = 1;
    if (fixed) { bd = fixed; bn = (long long)std::floor(f * fixed + 0.5); }
    else {
        int maxd = digits <= 1 ? 9 : digits == 2 ? 99 : 999;
        double best = 1e9;
        for (int d = 1; d <= maxd; ++d) {
            long long n = (long long)std::floor(f * d + 0.5);
            double err = std::fabs(f - (double)n / d);
            if (err < best - 1e-12) { best = err; bn = n; bd = d; }
        }
    }
    if (whole && bn == bd) { ip += 1; bn = 0; }
    std::wstring o;
    if (whole && (ip > 0 || bn == 0)) o = std::to_wstring((long long)ip);
    if (bn || !whole) o += (o.empty() ? L"" : L" ") + std::to_wstring(bn) + L"/" + std::to_wstring(bd);
    return o;
}

static std::wstring FormatDigits(double v, const Section& sec) {
    int percent = 0, scale = 0, decimals = 0, intPlaces = 0;
    bool group = false, point = false, sci = false, slash = false;
    int firstDigit = -1, lastInt = -1;
    size_t expAt = sec.t.size();
    for (size_t i = 0; i < sec.t.size(); ++i) {
        const Tok& t = sec.t[i];
        if (t.k == T_PERCENT) ++percent;
        else if (t.k == T_EXP && !sci) { sci = true; expAt = i; }
        else if (t.k == T_SLASH) slash = true;
        else if (t.k == T_POINT && !point && !sci) point = true;
        else if (t.k == T_DIGIT && !sci) {
            if (firstDigit < 0) firstDigit = (int)i;
            if (point) ++decimals; else { ++intPlaces; lastInt = (int)i; }
        }
    }
    if (slash && firstDigit >= 0) return FormatFraction(v, sec);
    // commas: between digits they group, after the last digit each divides by 1000
    int lastDigit = -1;
    for (size_t i = 0; i < expAt; ++i) if (sec.t[i].k == T_DIGIT) lastDigit = (int)i;
    for (size_t i = 0; i < expAt; ++i) {
        if (sec.t[i].k != T_COMMA) continue;
        if ((int)i > lastDigit && firstDigit >= 0) { if (i && (sec.t[i - 1].k == T_COMMA || sec.t[i - 1].k == T_DIGIT)) ++scale; }
        else if ((int)i > firstDigit && (int)i < lastInt && firstDigit >= 0) group = true;
        else if (point && (int)i > lastInt && lastInt >= 0 && (int)i < lastDigit) ++scale;
    }
    v = std::fabs(v);
    for (int i = 0; i < percent; ++i) v *= 100;
    for (int i = 0; i < scale; ++i) v /= 1000;
    int ex = 0;
    Dec d = ToDec(v);
    if (sci && !d.dig.empty()) {
        int step = std::max(1, intPlaces);
        ex = d.exp - 1;
        if (step > 1) { ex = (int)std::floor((double)ex / step) * step; }
        d.exp -= ex;
        RoundTo(d, decimals);
        if (d.exp > step) { d.exp -= step; ex += step; }
    } else RoundTo(d, decimals);
    std::string ip, fp;
    Split(d, decimals, ip, fp);

    // zeros asked for by the format
    int zeros = 0, seen = 0;
    for (int i = lastInt; i >= 0 && firstDigit >= 0 && i >= firstDigit; --i)
        if (sec.t[i].k == T_DIGIT) { ++seen; if (sec.t[i].s == L"0") zeros = seen; }
    while ((int)ip.size() < zeros) ip.insert(ip.begin(), '0');

    bool literals = false;  // text between the digits, as in 000-00-0000 or ##\,##\,##0
    for (int i = firstDigit; i >= 0 && i < lastInt; ++i) if (sec.t[i].k == T_LIT) literals = true;

    std::wstring o;
    int place = 0;  // digit places of the integer part passed so far
    size_t used = 0;
    bool afterPoint = false;
    int fi = 0;
    // decimals: # at the end drops zeros
    size_t fpKeep = 0;
    {
        int k = 0;
        for (size_t i = 0; i < expAt; ++i) {
            if (sec.t[i].k == T_POINT) afterPoint = true;
            else if (sec.t[i].k == T_DIGIT && afterPoint) { ++k; if (sec.t[i].s != L"#" || fp[k - 1] != '0') fpKeep = k; }
        }
        afterPoint = false;
    }
    std::string grouped = Group(ip, group);
    for (size_t i = 0; i < sec.t.size(); ++i) {
        const Tok& t = sec.t[i];
        if (sci && i > expAt) {
            if (t.k == T_LIT) o += t.s;
            else if (t.k == T_PERCENT) o += L"%";
            continue;
        }
        switch (t.k) {
        case T_LIT: o += t.s; break;
        case T_PERCENT: o += L"%"; break;
        case T_POINT:
            if (!afterPoint) { afterPoint = true; o += L"."; }
            break;
        case T_DIGIT:
            if (afterPoint) {
                if ((size_t)fi < fpKeep) o += (wchar_t)fp[fi]; else if (t.s == L"?") o += L" ";
                ++fi;
            } else if (!literals) {
                if (place++ == 0) o += Wide(grouped);
            } else {
                ++place;
                int left = intPlaces - place;  // places after this one
                size_t upto = (int)ip.size() > left ? ip.size() - left : 0;
                if (upto > used) { o += Wide(ip.substr(used, upto - used)); used = upto; }
                else if (t.s == L"?") o += L" ";
            }
            break;
        case T_EXP: {
            int width = 0;
            for (size_t j = i + 1; j < sec.t.size(); ++j) if (sec.t[j].k == T_DIGIT) ++width;
            o += L"E";
            if (ex < 0) o += L"-"; else if (t.s == L"+") o += L"+";
            o += Pad(std::abs(ex), width);
            break;
        }
        case T_GENERAL: o += GeneralNumber(v); break;
        default: break;
        }
    }
    return o;
}

static bool Holds(const Section& s, double v) {
    switch (s.cond) {
    case 1: return v < s.limit;
    case 2: return v <= s.limit;
    case 3: return v == s.limit;
    case 4: return v >= s.limit;
    case 5: return v > s.limit;
    case 6: return v != s.limit;
    }
    return true;
}

std::wstring FormatValue(const Value& v, const std::wstring& codeIn, bool date1904) {
    switch (v.t) {
    case V_EMPTY: return L"";
    case V_BOOL: return v.n ? L"TRUE" : L"FALSE";
    case V_ERR: return ErrText((int)v.n);
    default: break;
    }
    if (codeIn.empty() || codeIn == L"General" || codeIn == L"GENERAL") return v.t == V_STR ? v.s : GeneralNumber(v.n);
    std::wstring code = codeIn;
    if (code == L"mm-dd-yy") code = g_numLocale.shortDate;                       // built-in 14 follows Windows
    else if (code == L"m/d/yy h:mm") code = g_numLocale.shortDate + L" h:mm";    // built-in 22
    std::vector<Section> s = ParseFormat(code);
    if (v.t == V_STR) {
        const Section* t = nullptr;
        if (s.size() >= 4) t = &s[3];
        else for (auto& x : s) if (x.text) t = &x;
        if (!t) return v.s;
        std::wstring o;
        for (auto& k : t->t) if (k.k == T_LIT) o += k.s; else if (k.k == T_TEXT) o += v.s;
        return o;
    }
    // which part of the format
    size_t num = s.size();
    if (num > 3) num = 3;
    if (num == s.size() && num > 1 && s.back().text && !s.back().digits && !s.back().date) --num;
    if (num == 1 && s[0].text && !s[0].digits) return GeneralNumber(v.n);  // the Text format
    const Section* use = &s[0];
    bool minus = v.n < 0;
    bool conds = false;
    for (size_t i = 0; i < num; ++i) conds |= s[i].cond != 0;
    if (conds) {
        use = nullptr;
        size_t at = 0;
        for (size_t i = 0; i < num && !use; ++i) {
            bool last = i + 1 == num;
            if (s[i].cond ? Holds(s[i], v.n) : (last || (i == 1 && v.n < 0) )) { use = &s[i]; at = i; }
        }
        if (!use) return L"########";
        // a part that holds only negative numbers shows them without the sign
        if (at == 1 && !use->cond) minus = false;
        else if (use->cond == 1 && use->limit <= 0) minus = false;
        else if (use->cond == 2 && use->limit < 0) minus = false;
    } else if (num >= 2) {
        if (v.n < 0) { use = &s[1]; minus = false; }
        else if (v.n == 0 && num >= 3) use = &s[2];
    }
    if (use->t.empty()) return L"";
    if (use->date) return FormatDate(v.n, *use, date1904);
    std::wstring body = FormatDigits(v.n, *use);
    if (minus) {
        // no "-0.00"
        bool any = false;
        for (wchar_t c : body) if (c >= L'1' && c <= L'9') any = true;
        if (any || !use->digits) body = L"-" + body;
    }
    return body;
}

// ---------------------------------------------------------------- typed text
static std::wstring Trim(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (iswspace(s[a]) || s[a] == 0xA0)) ++a;
    while (b > a && (iswspace(s[b - 1]) || s[b - 1] == 0xA0)) --b;
    return s.substr(a, b - a);
}

// digits with an optional point and exponent, and commas between groups of digits
static bool Digits(const std::wstring& s, double& v, bool& commas, int& decimals) {
    std::string d;
    bool point = false, digit = false;
    commas = false;
    decimals = 0;
    size_t i = 0, group = 0, groups = 0;
    for (; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c >= L'0' && c <= L'9') { d.push_back((char)c); digit = true; if (point) ++decimals; else ++group; }
        else if (c == L',' && !point) {
            if (group < 1 || group > 3) return false;
            if (groups && group < 2) return false;
            ++groups;
            group = 0;
            commas = true;
        } else if (c == L'.' && !point) {
            if (commas && group != 3) return false;
            point = true;
            d.push_back('.');
        } else break;
    }
    if (!digit || (commas && !point && group != 3)) return false;
    if (i < s.size() && (s[i] == L'e' || s[i] == L'E')) {
        if (commas) return false;
        d.push_back('e');
        ++i;
        if (i < s.size() && (s[i] == L'+' || s[i] == L'-')) d.push_back((char)s[i++]);
        size_t k = i;
        while (i < s.size() && s[i] >= L'0' && s[i] <= L'9') d.push_back((char)s[i++]);
        if (i == k) return false;
    }
    if (i != s.size()) return false;
    v = strtod(d.c_str(), nullptr);
    return std::isfinite(v);
}

bool ParseNumber(const std::wstring& text, double& v) {
    std::wstring s = Trim(text);
    bool neg = false, pct = false, commas;
    int dec;
    if (!s.empty() && (s[0] == L'-' || s[0] == L'+')) { neg = s[0] == L'-'; s = Trim(s.substr(1)); }
    if (!s.empty() && s.back() == L'%') { pct = true; s = Trim(s.substr(0, s.size() - 1)); }
    if (!Digits(s, v, commas, dec)) return false;
    if (pct) v /= 100;
    if (neg) v = -v;
    return true;
}

static int MonthName(const std::wstring& w) {
    if (w.size() < 3) return 0;
    for (int i = 0; i < 12; ++i) {
        std::wstring m = kMonths[i];
        if (w.size() <= m.size() && SameNoCase(m, 0, w.c_str())) return i + 1;
    }
    if (SameNoCase(w, 0, L"sept") && w.size() == 4) return 9;
    return 0;
}

static bool ValidDate(int y, int m, int d) {
    if (y < 1900 || y > 9999 || m < 1 || m > 12 || d < 1) return false;
    static const int len[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int n = len[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100) || y % 400 == 0) ? 1 : 0);
    return d <= n;
}

static bool ParseTime(const std::wstring& t, double& frac, std::wstring& fmt) {
    std::wstring s = Trim(t);
    int half = 0;
    for (const wchar_t* w : {L"am", L"pm"}) {
        size_t n = 2;
        if (s.size() > n && SameNoCase(s, s.size() - n, w)) { half = w[0] == L'a' ? 1 : 2; s = Trim(s.substr(0, s.size() - n)); break; }
    }
    int part[3] = {0, 0, 0}, k = 0, digits = 0;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] >= L'0' && s[i] <= L'9') { part[k] = part[k] * 10 + (s[i] - L'0'); if (++digits > 4) return false; }
        else if (s[i] == L':' && digits && k < 2) { ++k; digits = 0; }
        else return false;
    }
    if (!digits || (k == 0 && !half)) return false;
    if (part[1] > 59 || part[2] > 59) return false;
    if (half) {
        if (part[0] < 1 || part[0] > 12) return false;
        part[0] = part[0] % 12 + (half == 2 ? 12 : 0);
    }
    frac = (part[0] * 3600.0 + part[1] * 60.0 + part[2]) / 86400.0;
    if (part[0] > 23) fmt = L"[h]:mm:ss";
    else fmt = half ? (k == 2 ? L"h:mm:ss AM/PM" : L"h:mm AM/PM") : (k == 2 ? L"h:mm:ss" : L"h:mm");
    return true;
}

static bool ParseDate(const std::wstring& s, double& serial, std::wstring& fmt, bool date1904, int thisYear) {
    std::vector<std::wstring> p;
    std::wstring sep, cur;
    for (wchar_t c : s) {
        if (c == L'/' || c == L'-' || c == L'.' || c == L' ' || c == L',') {
            if (!cur.empty()) { p.push_back(cur); cur.clear(); sep += c; }
            else if (c != L' ' && c != L',') return false;
        } else {
            bool digit = c >= L'0' && c <= L'9';
            if (!cur.empty()) {
                bool was = cur[0] >= L'0' && cur[0] <= L'9';
                if (was != digit) return false;
            }
            cur += c;
        }
    }
    if (!cur.empty()) p.push_back(cur);
    if (p.size() < 2 || p.size() > 3) return false;
    auto num = [](const std::wstring& w) {
        if (w.empty() || w.size() > 4) return -1;
        int v = 0;
        for (wchar_t c : w) { if (c < L'0' || c > L'9') return -1; v = v * 10 + (c - L'0'); }
        return v;
    };
    auto year = [](int y, size_t len) { return len >= 3 ? y : y < 30 ? 2000 + y : 1900 + y; };
    int mi = -1;
    for (size_t i = 0; i < p.size(); ++i) if (MonthName(p[i])) mi = (int)i;
    int y, m, d;
    if (mi >= 0) {
        m = MonthName(p[mi]);
        std::vector<std::wstring> r;
        for (size_t i = 0; i < p.size(); ++i) if ((int)i != mi) r.push_back(p[i]);
        if (r.size() == 2) {
            size_t yi = r[0].size() == 4 ? 0 : 1;
            y = num(r[yi]); d = num(r[1 - yi]);
            if (y < 0 || d < 0) return false;
            y = year(y, r[yi].size());
            fmt = L"d-mmm-yy";
        } else {
            int v = num(r[0]);
            if (v < 0) return false;
            if (r[0].size() == 4 || v > 31) { y = year(v, r[0].size()); d = 1; fmt = L"mmm-yy"; }
            else { y = thisYear; d = v; fmt = L"d-mmm"; }
        }
    } else {
        // only numbers: a year is needed, so that 1-2 or 10/12 stay as they were typed
        if (p.size() != 3) return false;
        if (sep[0] != sep[1] || sep[0] == L' ' || sep[0] == L',') return false;
        int a = num(p[0]), b = num(p[1]), c = num(p[2]);
        if (a < 0 || b < 0 || c < 0) return false;
        if (sep[0] == L'.' && p[2].size() != 4) return false;
        if (p[0].size() == 4) { y = a; m = b; d = c; }
        else if (p[0].size() > 2 || p[1].size() > 2 || (p[2].size() != 2 && p[2].size() != 4)) return false;
        else if (g_numLocale.dateOrder == 2 && p[2].size() == 2) { y = year(a, 2); m = b; d = c; }
        else if (g_numLocale.dateOrder == 0) { m = a; d = b; y = year(c, p[2].size()); }
        else { d = a; m = b; y = year(c, p[2].size()); }
        fmt = L"mm-dd-yy";
    }
    if (!ValidDate(y, m, d)) return false;
    serial = DateToSerial(y, m, d, date1904);
    return true;
}

Value ParseEntry(const std::wstring& text, std::wstring& fmt, bool date1904, int thisYear) {
    fmt.clear();
    if (text.empty()) return Value();
    if (text[0] == L'\'') return Value::Str(text.substr(1));
    std::wstring s = Trim(text);
    if (s.empty()) return Value::Str(text);
    std::wstring up = s;
    for (auto& c : up) c = (wchar_t)towupper(c);
    if (up == L"TRUE") return Value::Bool(true);
    if (up == L"FALSE") return Value::Bool(false);
    if (int e = ErrFromText(up)) return Value::Error(e);

    // numbers: 1,234.5   -12%   ₹ 500   (250)
    std::wstring n = s;
    bool neg = false, pct = false;
    std::wstring cur;
    if (n.size() > 2 && n[0] == L'(' && n.back() == L')') { neg = true; n = Trim(n.substr(1, n.size() - 2)); }
    auto sign = [&]() { if (!neg && n.size() > 1 && (n[0] == L'-' || n[0] == L'+')) { neg = n[0] == L'-'; n = Trim(n.substr(1)); } };
    sign();
    for (const wchar_t* c : {L"₹", L"$", L"€", L"£", L"¥", L"Rs.", L"Rs"})
        if (n.size() > wcslen(c) && SameNoCase(n, 0, c)) { cur = towlower(c[0]) == L'r' ? L"₹" : c; n = Trim(n.substr(wcslen(c))); break; }
    if (!cur.empty()) sign();
    if (cur.empty() && n.size() > 1 && n.back() == L'%') { pct = true; n = Trim(n.substr(0, n.size() - 1)); }
    double v;
    bool commas;
    int dec;
    if (Digits(n, v, commas, dec)) {
        // a number whose digits would be lost stays as text: 08252, or more than 15 digits
        size_t digits = 0;
        bool plain = true;
        for (wchar_t c : n) { if (c >= L'0' && c <= L'9') ++digits; else plain = false; }
        if (plain && s[0] == L'+' && digits >= 10) return Value::Str(s);  // a telephone number
        if (plain && !neg && cur.empty() && !pct && ((n.size() > 1 && n[0] == L'0') || digits > 15)) return Value::Str(s);
        if (pct) { v = v / 100; fmt = dec ? L"0.00%" : L"0%"; }
        else if (!cur.empty()) fmt = L"[$" + cur + (cur == L"₹" ? L"-4009] " : L"-409]") + (dec ? L"#,##0.00" : L"#,##0");
        else if (commas) fmt = dec ? L"#,##0.00" : L"#,##0";
        else if (n.find_first_of(L"eE") != std::wstring::npos) fmt = L"0.00E+00";
        return Value::Num(neg ? -v : v);
    }
    // dates and times
    double day, tm;
    std::wstring f2;
    if (ParseDate(s, day, fmt, date1904, thisYear)) return Value::Num(day);
    if (ParseTime(s, tm, fmt)) return Value::Num(tm);
    for (size_t sp = s.find(L' '); sp != std::wstring::npos; sp = s.find(L' ', sp + 1)) {
        if (ParseDate(s.substr(0, sp), day, fmt, date1904, thisYear) && ParseTime(s.substr(sp + 1), tm, f2) && tm < 1) {
            fmt = L"m/d/yy h:mm";
            return Value::Num(day + tm);
        }
    }
    fmt.clear();
    return Value::Str(text);
}

}  // namespace xl
