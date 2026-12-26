#include "scripts.h"

#include <algorithm>
#include <cstdint>

namespace {

// U+0900 to U+0D7F: nine scripts of 0x80 characters each, laid out alike.
enum { DEVA = 0, BENG, GURU, GUJR, ORYA, TAML, TELU, KNDA, MLYM };
bool Indic(wchar_t c) { return c >= 0x0900 && c < 0x0D80; }
int Script(wchar_t c) { return (c - 0x0900) / 0x80; }
int Off(wchar_t c) { return c & 0x7F; }

bool Consonant(wchar_t c) {
    if (!Indic(c)) return false;
    int o = Off(c), s = Script(c);
    if (o >= 0x15 && o <= 0x39) return true;
    if (o >= 0x58 && o <= 0x5F) return true;
    return (s == DEVA && o >= 0x78) || (s == BENG && (o == 0x70 || o == 0x71)) || (s == ORYA && o == 0x71);
}
bool Virama(wchar_t c) { return Indic(c) && Off(c) == 0x4D; }
bool Nukta(wchar_t c) { return Indic(c) && Off(c) == 0x3C && Script(c) != TAML; }
bool VowelSign(wchar_t c) {
    if (!Indic(c)) return false;
    int o = Off(c);
    return (o >= 0x3E && o <= 0x4C) || (o >= 0x55 && o <= 0x57) || o == 0x62 || o == 0x63 || (Script(c) == DEVA && (o == 0x3A || o == 0x3B || o == 0x4E || o == 0x4F));
}
bool Modifier(wchar_t c) {  // candrabindu, anusvara, visarga, stress marks, and tippi and addak of Gurmukhi
    if (!Indic(c)) return false;
    int o = Off(c), s = Script(c);
    return o <= 3 || (s == DEVA && o >= 0x51 && o <= 0x54) || (s == GURU && (o == 0x70 || o == 0x71));
}
bool OtherMark(wchar_t c) {  // accents and marks that stand on the letter before them
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x1AB0 && c <= 0x1AFF) || (c >= 0x1CD0 && c <= 0x1CF9) || (c >= 0x1DC0 && c <= 0x1DFF) ||
           (c >= 0x20D0 && c <= 0x20FF) || (c >= 0xFE00 && c <= 0xFE0F) || (c >= 0xFE20 && c <= 0xFE2F) ||
           (c >= 0x0591 && c <= 0x05BD) || (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x0DCA && c <= 0x0DDF) ||
           c == 0x0E31 || (c >= 0x0E34 && c <= 0x0E3A) || (c >= 0x0E47 && c <= 0x0E4E) || (c >= 0xA8E0 && c <= 0xA8F1) || c == 0x0483;
}
bool High(wchar_t c) { return c >= 0xD800 && c <= 0xDBFF; }
bool Low(wchar_t c) { return c >= 0xDC00 && c <= 0xDFFF; }

// Tamil writes letters with a pulli one by one; only these are one letter: க்ஷ, and ஸ்ரீ and ஶ்ரீ.
bool TamilJoins(const std::wstring& t, long i, long b) {
    if (t[i - 2] == 0x0B95 && t[i] == 0x0BB7) return true;
    return (t[i - 2] == 0x0BB8 || t[i - 2] == 0x0BB6) && t[i] == 0x0BB0 && i + 1 < b && t[i + 1] == 0x0BC0;
}

}  // namespace

std::vector<char> LetterStops(const std::wstring& t, long a, long b) {
    long n = std::max(0L, b - a);
    std::vector<char> stop(n + 1, 1);
    for (long i = a + 1; i < b; ++i) {
        wchar_t c = t[i], p = t[i - 1];
        bool joins = false;
        if (Low(c)) joins = High(p) || (i - a >= 2 && c >= 0xDFFB && p == 0xD83C);  // also the skin tone after an emoji
        else if (c == 0x200C || c == 0x200D) joins = p > L' ';
        else if (OtherMark(c)) joins = p > L' ';
        else if (Indic(c)) {
            wchar_t q = p;  // the character before, over a joiner
            if ((q == 0x200C || q == 0x200D) && i - a >= 2) q = t[i - 2];
            bool same = Indic(q) && Script(q) == Script(c);
            int o = Off(q);
            bool vowel = same && o >= 0x04 && o <= 0x14;
            bool base = same && (Consonant(q) || Nukta(q));
            if (Nukta(c)) joins = same && Consonant(q);
            else if (Virama(c)) joins = base || (Script(c) == MLYM && same && (o == 0x41 || o == 0x3A));
            else if (VowelSign(c)) joins = base || vowel || (same && Off(c) >= 0x55 && Off(c) <= 0x57 && VowelSign(q));
            else if (Modifier(c)) joins = same && q != c && (base || vowel || VowelSign(q) || Virama(q) || Modifier(q) || o == 0x50 || o == 0x3D);
            else if (Consonant(c) && same && p == 0x200D && Consonant(q)) joins = true;
            else if (Consonant(c) && same && Virama(q) && p != 0x200C) {
                long v = p == q ? i - 1 : i - 2;  // the virama; there must be a consonant before it
                joins = v > a && (Consonant(t[v - 1]) || Nukta(t[v - 1])) && (Script(c) != TAML || (p == q && i - a >= 2 && TamilJoins(t, i, b)));
            }
        }
        if (joins) stop[i - a] = 0;
    }
    // the skin tone belongs to the emoji before it
    for (long i = a + 1; i + 1 < b; ++i)
        if (t[i] == 0xD83C && t[i + 1] >= 0xDFFB && t[i + 1] <= 0xDFFF && t[i - 1] > L' ') stop[i - a] = 0;
    return stop;
}

// ---------------------------------------------------------------- order
namespace {

struct Key {
    std::vector<uint32_t> first;   // the letters
    std::vector<uint8_t> second;   // accents, nukta, small letters before capitals do not count at all
    std::vector<uint32_t> third;   // hyphens and joiners, the script of digits
};

// Places of the letters whose order is not that of their code points, per script: letter, and the
// letter it comes right after.
struct After { uint8_t script, letter, before; };
const After kAfter[] = {
    {BENG, 0x4E, 0x24}, {BENG, 0x70, 0x30}, {BENG, 0x71, 0x32}, {GUJR, 0x33, 0x39}, {ORYA, 0x71, 0x33},
    {TELU, 0x58, 0x1A}, {TELU, 0x59, 0x1C}, {KNDA, 0x31, 0x38}, {KNDA, 0x33, 0x39}, {KNDA, 0x5E, 0x33},
    {MLYM, 0x7F, 0x14}, {MLYM, 0x7A, 0x23}, {MLYM, 0x7B, 0x27}, {MLYM, 0x7C, 0x30}, {MLYM, 0x7D, 0x31}, {MLYM, 0x7E, 0x32},
    {DEVA, 0x7B, 0x18}, {DEVA, 0x7C, 0x1C}, {DEVA, 0x7E, 0x27}, {DEVA, 0x7F, 0x2D},
};
const uint8_t kGurmukhi[] = {0x09, 0x0A, 0x13, 0x05, 0x06, 0x10, 0x14, 0x72, 0x07, 0x08, 0x0F, 0x38, 0x36, 0x39};
const uint8_t kTamil[] = {0x2F, 0x30, 0x32, 0x35, 0x34, 0x33, 0x31, 0x29, 0x1C, 0x38, 0x36, 0x37, 0x39};  // from ய

uint32_t Place(int script, int o, int depth = 0) {
    if (o == 0x60) return 0x0B * 16 + 1;  // vocalic RR after vocalic R, vocalic LL after vocalic L
    if (o == 0x61) return 0x0C * 16 + 1;
    if (script == GURU)
        for (size_t i = 0; i < sizeof kGurmukhi; ++i) if (kGurmukhi[i] == o) return 0x04 * 16 + 1 + (uint32_t)i;
    if (script == TAML && o >= 0x1C)
        for (size_t i = 0; i < sizeof kTamil; ++i) if (kTamil[i] == o) return 0x2F * 16 + (uint32_t)i;
    for (auto& a : kAfter)
        if (a.script == script && a.letter == o && depth < 3) return Place(script, a.before, depth + 1) + 1;
    return (uint32_t)o * 16;
}

// Letters written as one character that are a letter and a nukta.
int NuktaBase(int script, int o) {
    static const uint8_t deva[] = {0x15, 0x16, 0x17, 0x1C, 0x21, 0x22, 0x2B, 0x2F};
    if (script == DEVA && o >= 0x58 && o <= 0x5F) return deva[o - 0x58];
    if (script == DEVA && (o == 0x29 || o == 0x31 || o == 0x34)) return o - 1;
    if (script == BENG || script == ORYA) return o == 0x5C ? 0x21 : o == 0x5D ? 0x22 : o == 0x5F ? 0x2F : 0;
    if (script == GURU) return o == 0x33 ? 0x32 : o == 0x36 ? 0x38 : o == 0x59 ? 0x16 : o == 0x5A ? 0x17 : o == 0x5B ? 0x1C : o == 0x5E ? 0x2B : 0;
    return 0;
}

wchar_t Small(wchar_t c) {  // small letters, also for accents, Greek and Cyrillic
    if ((c >= L'A' && c <= L'Z') || (c >= 0x00C0 && c <= 0x00DE && c != 0x00D7) || (c >= 0x0391 && c <= 0x03A9) || (c >= 0x0410 && c <= 0x042F)) return (wchar_t)(c + 32);
    if (c >= 0x0400 && c <= 0x040F) return (wchar_t)(c + 0x50);
    if (c == 0x0178) return 0x00FF;
    if (c == 0x1E9E) return 0x00DF;
    bool odd = (c >= 0x0139 && c <= 0x0148) || (c >= 0x0179 && c <= 0x017E) || (c >= 0x01CD && c <= 0x01DC);  // here the capitals are odd
    if ((c >= 0x0100 && c <= 0x017F) || (c >= 0x01CD && c <= 0x0233) || (c >= 0x1E00 && c <= 0x1EFF)) return (c & 1) == (odd ? 1 : 0) ? (wchar_t)(c + 1) : c;
    return c;
}

// Latin letters with accents as the letter and a number for the accent. 0 when c is not one of them.
wchar_t Unaccent(wchar_t c, uint8_t& accent) {
    struct Row { const wchar_t* with; const wchar_t* without; uint8_t accent; };
    static const Row rows[] = {
        {L"\x0101\x0113\x012B\x014D\x016B\x1E5D\x1E39\x0233\x1E21", L"aeiourlyg", 3},                                             // macron
        {L"\x00E1\x00E9\x00ED\x00F3\x00FA\x00FD\x015B\x0144\x0107\x017A\x1E3F\x0155\x013A", L"aeiouysnczmrl", 4},               // acute
        {L"\x00E0\x00E8\x00EC\x00F2\x00F9\x01F9", L"aeioun", 5},                                                                  // grave
        {L"\x00E2\x00EA\x00EE\x00F4\x00FB\x0109\x011D\x0125\x0135\x015D\x0175\x0177", L"aeioucghjswy", 6},                        // circumflex
        {L"\x00E4\x00EB\x00EF\x00F6\x00FC\x00FF", L"aeiouy", 7},                                                                  // two dots
        {L"\x00E3\x00F5\x00F1\x0129\x0169\x1EF9\x1EBD", L"aoniuye", 8},                                                          // tilde
        {L"\x1E45\x1E41\x1E59\x017C\x0117\x0121\x010B\x1E0B\x1E23\x1E57\x1E61\x1E6B", L"nmrzegcdhpst", 9},                         // dot above
        {L"\x1E5B\x1E37\x1E25\x1E63\x1E6D\x1E0D\x1E47\x1E43\x1E5F\x1EA1\x1EB9\x1ECB\x1ECD\x1EE5\x1E33\x1E93\x1E05", L"rlhstdnmraeioukzb", 10},  // below
        {L"\x010D\x010F\x011B\x0148\x0159\x0161\x0165\x017E\x01CE\x01D0\x01D2\x01D4\x01E7", L"cdenrstzaioug", 11},                // caron
        {L"\x0103\x0115\x011F\x012D\x014F\x016D", L"aegiou", 12},                                                                 // breve
        {L"\x00E7\x015F\x0163\x0123\x0137\x013C\x0146\x0157", L"cstgklnr", 13},                                                   // cedilla
        {L"\x00E5\x016F\x0105\x0119\x012F\x0173\x00F8\x0142\x0111\x0127\x0131\x1E96\x1E0F\x1E49\x1E6F", L"auaeiuoldhihdnt", 14},
    };
    for (auto& r : rows)
        for (int i = 0; r.with[i]; ++i) if (r.with[i] == c) { accent = r.accent; return r.without[i]; }
    return 0;
}

int Digit(wchar_t c) {
    if (c >= L'0' && c <= L'9') return c - L'0';
    if (Indic(c) && Off(c) >= 0x66 && Off(c) <= 0x6F) return Off(c) - 0x66;
    return -1;
}

const uint32_t kSpace = 1, kPunct = 0x100, kSign = 0x20000, kNumber = 0x30000, kLatin = 0x40000, kOther = 0x50000, kIndic = 0x70000;

Key Make(const std::wstring& s) {
    Key k;
    auto add = [&](uint32_t f, uint8_t sec = 0) { k.first.push_back(f); k.second.push_back(sec); };
    for (size_t i = 0; i < s.size(); ++i) {
        wchar_t c = s[i];
        if (c == L'-' || c == L'\'' || c == 0x2010 || c == 0x2011 || c == 0x00AD || c == 0x200C || c == 0x200D || c == 0x200B || c == 0xFEFF) {
            k.third.push_back((uint32_t)k.first.size() << 8 | (c & 0xFF));
            continue;
        }
        if (c == L' ' || c == L'\t' || c == L'\v' || c == L'\r' || c == L'\n' || c == 0x00A0 || (c >= 0x2000 && c <= 0x200A)) { add(kSpace); continue; }
        if (Digit(c) >= 0) {
            // a number: how many digits, then the digits
            size_t e = i;
            while (e < s.size() && Digit(s[e]) >= 0) ++e;
            size_t z = i;
            while (z + 1 < e && Digit(s[z]) == 0) ++z;
            add(kNumber + 16 + (uint32_t)std::min<size_t>(e - z, 0xFF00));
            for (size_t q = z; q < e; ++q) add(kNumber + Digit(s[q]));
            k.third.push_back((uint32_t)(z - i) << 16 | (uint32_t)(s[i] >= 0x0900 ? 1 + Script(s[i]) : 0));
            i = e - 1;
            continue;
        }
        if (Indic(c)) {
            int sc = Script(c), o = Off(c);
            uint32_t block = kIndic + (uint32_t)sc * 0x1000;
            if (Nukta(c) || (o >= 0x51 && o <= 0x54 && sc == DEVA) || ((o == 0x55 || o == 0x56) && (sc == TELU || sc == KNDA))) {
                if (!k.second.empty()) k.second.back() = (uint8_t)(k.second.back() + 1 + (o == 0x3C ? 0 : o - 0x50));
                continue;
            }
            if (o <= 3 || (sc == GURU && o == 0x70)) { add(kSign + (uint32_t)(o == 0x70 ? 2 : o) + (uint32_t)sc * 16); continue; }
            if (o == 0x64 || o == 0x65 || o == 0x70 || (sc == DEVA && o == 0x71)) if (!Consonant(c)) { add(kPunct + 0x1F000 + (uint32_t)o); continue; }
            if (int base = NuktaBase(sc, o)) { add(block + Place(sc, base), 1); continue; }
            static const uint8_t signs[] = {0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x62, 0x63, 0x45, 0x46, 0x47, 0x48, 0x56, 0x49, 0x4A, 0x4B, 0x4C, 0x57, 0x4D};
            bool done = false;
            for (size_t q = 0; q < sizeof signs && !done; ++q)
                if (signs[q] == o) { add(block + 0x800 + (uint32_t)q); done = true; }
            if (!done) add(block + (o == 0x3D || o == 0x50 ? 0x04 * 16 - (o == 0x50 ? 2 : 1) : Place(sc, o)));
            continue;
        }
        if (c >= 0x0300 && c <= 0x036F) {
            if (!k.second.empty()) k.second.back() = (uint8_t)(16 + (c & 0x7F));
            continue;
        }
        wchar_t l = Small(c);
        if (l >= L'a' && l <= L'z') { add(kLatin + l); continue; }
        if (l == 0x00E6) { add(kLatin + L'a'); add(kLatin + L'e'); continue; }
        if (l == 0x0153) { add(kLatin + L'o'); add(kLatin + L'e'); continue; }
        if (l == 0x00DF) { add(kLatin + L's'); add(kLatin + L's'); continue; }
        uint8_t accent = 0;
        if (wchar_t b = Unaccent(l, accent)) { add(kLatin + b, accent); continue; }
        if (l < 0x00C0 || (l >= 0x2000 && l < 0x2C00) || (l >= 0x3000 && l < 0x3030)) add(kPunct + l);
        else add(kOther + l);
    }
    return k;
}

template <class T> int Order(const std::vector<T>& a, const std::vector<T>& b) {
    size_t n = std::min(a.size(), b.size());
    for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return a.size() == b.size() ? 0 : a.size() < b.size() ? -1 : 1;
}

}  // namespace

int CompareAlphabet(const std::wstring& a, const std::wstring& b) {
    Key x = Make(a), y = Make(b);
    if (int r = Order(x.first, y.first)) return r;
    if (int r = Order(x.second, y.second)) return r;
    if (int r = Order(x.third, y.third)) return r;
    return 0;
}
