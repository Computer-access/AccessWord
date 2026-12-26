#define UNICODE
#define _UNICODE
#include <windows.h>
#include <usp10.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
static std::string U8(const std::wstring& w) { int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), 0, 0, 0, 0); std::string s(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, 0, 0); return s; }
static std::string Hex(const std::wstring& w) { std::string s; char b[8]; for (wchar_t c : w) { sprintf(b, "%04X.", c); s += b; } return s; }
static int Cmp(const wchar_t* loc, const std::wstring& a, const std::wstring& b) {
    return CompareStringEx(loc, LINGUISTIC_IGNORECASE | SORT_DIGITSASNUMBERS, a.c_str(), (int)a.size(), b.c_str(), (int)b.size(), 0, 0, 0) - 2; }
static void Sorted(const char* title, const wchar_t* loc, std::vector<std::wstring> v) {
    std::stable_sort(v.begin(), v.end(), [&](const std::wstring& a, const std::wstring& b) { return Cmp(loc, a, b) < 0; });
    printf("## %s %ls\n", title, loc);
    for (size_t i = 0; i < v.size(); ++i) printf("%s%s", i ? (Cmp(loc, v[i - 1], v[i]) == 0 ? " = " : " < ") : "", Hex(v[i]).c_str());
    printf("\n");
}
static std::string Stops(const std::wstring& t) {
    int n = (int)t.size(); std::vector<SCRIPT_ITEM> it(n + 2); int c = 0; std::vector<SCRIPT_LOGATTR> la(n);
    ScriptItemize(t.data(), n, n + 1, 0, 0, it.data(), &c);
    std::string o(n, '0');
    for (int k = 0; k < c; ++k) { int s = it[k].iCharPos, e = it[k + 1].iCharPos; if (e > s && SUCCEEDED(ScriptBreak(t.data() + s, e - s, &it[k].a, la.data() + s))) for (int i = s; i < e; ++i) o[i] = la[i].fCharStop ? '1' : '0'; }
    return o;
}
int wmain(int argc, wchar_t** argv) {
    static const wchar_t* locs[] = {L"hi-IN", L"bn-IN", L"pa-IN", L"gu-IN", L"or-IN", L"ta-IN", L"te-IN", L"kn-IN", L"ml-IN"};
    for (int b = 0; b < 9; ++b) {
        wchar_t base = (wchar_t)(0x900 + b * 0x80), ka = base + 0x15, vir = base + 0x4D;
        std::vector<std::wstring> v, sy;
        for (int i = 0; i < 0x80; ++i) { WORD t = 0; wchar_t c = base + i; if (GetStringTypeW(CT_CTYPE1, &c, 1, &t) && (t & C1_DEFINED)) {
            bool sign = i <= 3 || (i >= 0x3C && i <= 0x4D && i != 0x3D) || (i >= 0x51 && i <= 0x57) || i == 0x62 || i == 0x63;
            if (sign) sy.push_back(std::wstring{ka, c}); else v.push_back(std::wstring(1, c)); } }
        Sorted("letters", locs[b], v);
        sy.push_back(std::wstring{ka}); sy.push_back(std::wstring{ka, ka}); sy.push_back(std::wstring{ka, vir, ka}); sy.push_back(std::wstring{ka, (wchar_t)(base + 0x39)});
        sy.push_back(std::wstring{ka, (wchar_t)(base + 0x3E), (wchar_t)(base + 2)}); sy.push_back(std::wstring{ka, (wchar_t)(base + 5)}); sy.push_back(std::wstring{ka, (wchar_t)(base + 0x14)});
        sy.push_back(std::wstring{ka, (wchar_t)(base + 2), ka}); sy.push_back(std::wstring{ka, (wchar_t)(base + 3), ka}); sy.push_back(std::wstring{ka, L' ', ka}); sy.push_back(std::wstring{ka, L'-', ka});
        sy.push_back(std::wstring{ka, vir, 0x200D, ka}); sy.push_back(std::wstring{ka, vir, 0x200C, ka});
        Sorted("signs", locs[b], sy);
    }
    std::vector<std::wstring> mix = {L"a", L"A", L"b", L"B", L"z", L"\x101", L"\x100", L"\x12B", L"\x1E5B", L"\x1E63", L"\x15B", L"s", L"t", L"\x1E6D", L"\xE9", L"e", L"f", L"\xF1", L"n", L"\x1E47", L"o", L"1", L"2", L"10", L"\x0CE8", L"\x0CE7\x0CE6", L"-a", L"a-b", L"ab", L"a b", L"a.b", L"(a)", L"a1", L"\x0C85", L"\x0915", L"\x0964", L".", L",", L" ", L"_", L"\"a\"", L"\x2018" L"a", L"aa", L"\x0C95\x0CBE", L"\x0C85\x0C82", L"\xE6", L"ae", L"\x1E41", L"m", L"\x1E25", L"h", L"l", L"\x1E37", L"r", L"\x1E5D", L"d", L"\x1E0D", L"c", L"\x1E45", L"\x16B", L"u", L"i"};
    for (auto l : {L"kn-IN", L"hi-IN", L"en-US", L"en-IN"}) Sorted("mix", l, mix);
    // letters: words of the samples given as a UTF-16 file, one per line
    printf("## stops\n");
    FILE* f = _wfopen(argv[1], L"rb"); std::wstring all; wchar_t c; while (fread(&c, 2, 1, f) == 1) if (c != 0xFEFF) all += c; fclose(f);
    size_t p = 0; while (p < all.size()) { size_t e = all.find(L'\n', p); if (e == std::wstring::npos) e = all.size(); std::wstring w = all.substr(p, e - p); if (!w.empty()) printf("%s %s\n", Hex(w).c_str(), Stops(w).c_str()); p = e + 1; }
    printf("## words\n");
    std::vector<std::wstring> words; p = 0; while (p < all.size()) { size_t e = all.find(L'\n', p); if (e == std::wstring::npos) e = all.size(); std::wstring w = all.substr(p, e - p); if (!w.empty()) words.push_back(w); p = e + 1; }
    for (auto l : {L"kn-IN", L"hi-IN"}) Sorted("words", l, words);
}
