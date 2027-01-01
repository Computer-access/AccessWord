#include "narration.h"

#include <algorithm>
#include <cwctype>
#include <set>

#include "files.h"
#include "zip.h"
#include "xml.h"

namespace nar {

// ---------------------------------------------------------------- sentences
static std::wstring Trim(const std::wstring& t) {
    std::wstring o;
    for (wchar_t c : t) { if (c == L'\r' || c == L'\n' || c == L'\v' || c == L'\t' || c == 0xA0) c = L' '; if (c == 0xFFFC) continue; if (c != L' ' || (!o.empty() && o.back() != L' ')) o += c; }
    while (!o.empty() && o.back() == L' ') o.pop_back();
    return o;
}
static bool Letter(wchar_t c) { return iswalnum(c) || c >= 0x900; }
static bool HasWords(const std::wstring& t) { for (wchar_t c : t) if (Letter(c) && c != 0x964 && c != 0x965) return true; return false; }
static bool Digit(wchar_t c) { return iswdigit(c) || (c >= 0x900 && c < 0xD80 && (c & 0x7F) >= 0x66 && (c & 0x7F) <= 0x6F); }
static bool VerseNumber(const std::wstring& t) { bool end = false; for (wchar_t c : t) if (c == 0x964 || c == 0x965) end = true; else if (c != L' ' && !Digit(c)) return false; return end; }  // 12 between two dandas
static std::wstring Low(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
std::vector<std::wstring> Sentences(const std::wstring& text) {
    // a full stop after these does not end a sentence
    static const std::set<std::wstring> kShort = {L"dr", L"mr", L"mrs", L"ms", L"prof", L"st", L"sri", L"smt", L"shri", L"no", L"vs", L"etc", L"eg", L"ie", L"e.g", L"i.e", L"fig", L"vol", L"pp", L"approx", L"dept", L"rs",
                                                  L"ಡಾ", L"ಪ್ರೊ", L"ಶ್ರೀ", L"ಕು", L"ಸಂ", L"ಕ್ರಿ", L"ಶ", L"ಪೂ", L"ಕಿ", L"ಮೀ", L"ರೂ", L"ಪು", L"डॉ", L"प्रो", L"श्री", L"सं", L"पं", L"रु", L"पृ", L"ई", L"पू"};
    std::wstring t = Trim(text);
    std::vector<std::wstring> v;
    size_t from = 0;
    auto cut = [&](size_t to) { std::wstring s = Trim(t.substr(from, to - from)); from = to; if (s.empty()) return; if (!HasWords(s) || (!v.empty() && VerseNumber(s))) { if (!v.empty()) v.back() += L" " + s; return; } v.push_back(s); };
    for (size_t i = 0; i < t.size(); ++i) {
        wchar_t c = t[i];
        if (c != L'.' && c != L'?' && c != L'!' && c != 0x964 && c != 0x965 && c != 0x2026) continue;
        size_t e = i + 1;
        while (e < t.size() && wcschr(L".?!\x964\x965\x2026\"')]\x201D\x2019", t[e])) ++e;
        if (e < t.size() && t[e] != L' ') { if (c != 0x964 && c != 0x965) { i = e - 1; continue; } }
        if (c == L'.' && e == i + 1) {
            size_t a = i;
            while (a > from && t[a - 1] != L' ' && t[a - 1] != L'(') --a;
            std::wstring w = Low(t.substr(a, i - a));
            if (kShort.count(w) || (w.size() == 1 && iswalpha(w[0]) && w[0] < 0x80)) continue;                 // Dr. / the initial of a name
            bool number = !w.empty();
            for (wchar_t x : w) number &= Digit(x);
            if (number && w.size() <= 3 && (a == from || (a == from + 1 && t[from] == L' '))) continue;        // 1. at the beginning
        }
        cut(e);
        i = e - 1;
    }
    cut(t.size());
    return v;
}
std::vector<Part> PartsOf(const Script& s, int mode) {
    std::vector<Part> v;
    auto add = [&](const std::wstring& t, bool title, int rest) { Part p; p.text = t; p.title = title; p.rest = rest; v.push_back(p); };
    std::wstring title = Trim(s.title);
    std::vector<std::wstring> paras;
    std::wstring cur;
    if (HasWords(s.notes)) { for (wchar_t c : s.notes + L"\n") if (c == L'\n') { if (HasWords(cur)) paras.push_back(Trim(cur)); cur.clear(); } else cur += c; }
    else for (auto& l : s.lines) if (HasWords(l)) paras.push_back(Trim(l));
    if (mode == WHOLE_SLIDE) {
        std::wstring all = title;
        for (auto& p : paras) { if (!all.empty()) { wchar_t e = all.back(); all += Letter(e) && e != 0x964 && e != 0x965 ? L". " : L" "; } all += p; }
        add(all, paras.empty() && !title.empty(), 0);
        return v;
    }
    if (HasWords(title)) add(title, true, 700);
    for (auto& p : paras) {
        if (mode == BY_PARAGRAPH) { add(p, false, 500); continue; }
        for (auto& q : Sentences(p)) add(q, false, 300);
        if (!v.empty()) v.back().rest = 500;
    }
    if (v.empty()) add(L"", false, 0);                       // nothing is written: one may still say something
    v.back().rest = 0;
    return v;
}

// ---------------------------------------------------------------- the folder
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static const wchar_t* kList = L"\\narration.txt";
std::wstring Store::FolderOf(const std::wstring& deck) {
    size_t s = deck.find_last_of(L"\\/"), d = deck.find_last_of(L'.');
    std::wstring base = d == std::wstring::npos || (s != std::wstring::npos && d < s) ? deck : deck.substr(0, d);
    return base + L" - narration";
}
bool Store::Any(const std::wstring& deck) { return !deck.empty() && There(FolderOf(deck) + kList); }
static std::wstring Pack(const std::wstring& t) { std::wstring o; for (wchar_t c : t) if (c == L'\\') o += L"\\\\"; else if (c == L'\n') o += L"\\n"; else if (c == L'\t') o += L"\\t"; else if (c != L'\r') o += c; return o; }
static std::wstring Unpack(const std::wstring& t) { std::wstring o; for (size_t i = 0; i < t.size(); ++i) if (t[i] == L'\\' && i + 1 < t.size()) { wchar_t c = t[++i]; o += c == L'n' ? L'\n' : c == L't' ? L'\t' : c; } else o += t[i]; return o; }
bool Store::Open(const std::wstring& deck) {
    folder = FolderOf(deck);
    slides.clear();
    saved = 0;
    std::string raw;
    if (!There(folder + kList)) return true;
    if (!ReadWhole(folder + kList, raw)) return false;
    if (raw.compare(0, 3, "\xEF\xBB\xBF") == 0) raw.erase(0, 3);
    std::wstring all = Utf8ToWide(raw) + L"\n", line;
    long slide = 0;
    for (wchar_t c : all) {
        if (c == L'\r') continue;
        if (c != L'\n') { line += c; continue; }
        std::vector<std::wstring> f(1);
        for (wchar_t x : line) if (x == L'\t') f.emplace_back(); else f.back() += x;
        line.clear();
        if (f[0] == L"slide" && f.size() >= 3) { slide = _wtol(f[1].c_str()); slides[slide].mode = _wtoi(f[2].c_str()); }
        if (f[0] != L"take" || f.size() < 7 || !slide) continue;
        Take t;
        t.file = f[1];
        if (t.file.find_first_of(L"\\/:") != std::wstring::npos) continue;   // only files of this folder
        t.kind = _wtoi(f[2].c_str());
        t.ms = _wtoi(f[3].c_str());
        t.going = f[4] == L"1";
        for (const wchar_t* p = f[5].c_str(); *p;) { t.marks.push_back(_wtoi(p)); p = wcschr(p, L','); if (!p) break; ++p; }
        t.text = Unpack(f[6]);
        if (t.kind != LEFT_OUT) {
            if (!There(Path(t))) continue;
            int ms = snd::WavMs(Path(t));
            if (t.going) {                                   // the program ended while this was recorded: kept, unless there is a finished one
                bool other = false;
                for (auto& x : slides[slide].takes) other |= x.text == t.text;
                if (ms < 700 || other) { DeleteFileW(Path(t).c_str()); continue; }
                t.going = false;
                ++saved;
            }
            if (ms >= 0) t.ms = ms;
        }
        slides[slide].takes.push_back(t);
    }
    return true;
}
bool Store::Save(std::wstring& err) {
    if (!There(folder) && !CreateDirectoryW(folder.c_str(), nullptr)) { err = L"The folder for the recordings could not be made: " + folder + L"\nSave the presentation in a place where you may write, for example in Documents."; return false; }
    std::wstring o = L"Recordings made with Accessible Office Slide. Keep this folder beside the presentation.\r\n";
    for (auto& s : slides) {
        o += L"slide\t" + std::to_wstring(s.first) + L"\t" + std::to_wstring(s.second.mode) + L"\r\n";
        for (auto& t : s.second.takes) {
            std::wstring m;
            for (int x : t.marks) m += (m.empty() ? L"" : L",") + std::to_wstring(x);
            o += L"take\t" + t.file + L"\t" + std::to_wstring(t.kind) + L"\t" + std::to_wstring(t.ms) + L"\t" + (t.going ? L"1" : L"0") + L"\t" + m + L"\t" + Pack(t.text) + L"\r\n";
        }
    }
    std::string u = "\xEF\xBB\xBF" + WideToUtf8(o);
    std::wstring to = folder + kList, tmp = to + L".new";
    if (WriteWhole(tmp, {&u}) && TakePlace(tmp, to)) return true;
    DeleteFileW(tmp.c_str());
    err = L"The list of the recordings could not be written in " + folder + L". Is there room, and may you write in this folder?";
    return false;
}
long Store::TopSlide(const std::wstring& deck) {
    if (!Any(deck)) return 0;
    Store s;
    s.Open(deck);
    return s.slides.empty() ? 0 : s.slides.rbegin()->first;
}
bool Store::CopyAll(const std::wstring& from, const std::wstring& to) {
    std::wstring a = FolderOf(from), b = FolderOf(to);
    if (!Any(from) || _wcsicmp(a.c_str(), b.c_str()) == 0) return true;
    if (There(b)) {                                          // of a presentation that was just replaced: kept under another name
        std::wstring old = b + L" (old)";
        for (int i = 2; There(old) && i < 100; ++i) old = b + L" (old " + std::to_wstring(i) + L")";
        if (!MoveFileW(b.c_str(), old.c_str())) return false;
    }
    if (!CreateDirectoryW(b.c_str(), nullptr)) return false;
    Store s;
    bool ok = s.Open(from);
    for (auto& x : s.slides) for (auto& t : x.second.takes) if (t.kind != LEFT_OUT) ok &= CopyFileW((a + L"\\" + t.file).c_str(), (b + L"\\" + t.file).c_str(), FALSE) != 0;
    return ok && CopyFileW((a + kList).c_str(), (b + kList).c_str(), FALSE);
}
std::wstring Store::NewFile(long slide) {
    for (int i = 1;; ++i) {
        std::wstring n = L"slide" + std::to_wstring(slide) + L"-" + std::to_wstring(i) + L".wav";
        bool used = There(folder + L"\\" + n);
        auto s = slides.find(slide);
        if (s != slides.end()) for (auto& t : s->second.takes) used |= t.file == n;
        if (!used) return n;
    }
}
void Store::Match(long slide, std::vector<Part>& parts) const {
    auto s = slides.find(slide);
    for (auto& p : parts) p.take = -1;
    if (s == slides.end()) return;
    auto& v = s->second.takes;
    for (auto& p : parts) for (size_t i = 0; i < v.size(); ++i) if (!v[i].going && v[i].text == p.text) { p.take = (int)i; break; }
}
void Store::Put(long slide, const Take& t) {
    auto& v = slides[slide].takes;
    for (size_t i = v.size(); i-- > 0;) if (v[i].text == t.text || (!t.file.empty() && v[i].file == t.file)) {
        if (!v[i].file.empty() && v[i].file != t.file && v[i].kind != LEFT_OUT && !t.going) DeleteFileW(Path(v[i]).c_str());
        if (!t.going || v[i].file == t.file) v.erase(v.begin() + i);   // the one before stays until the new one is finished
    }
    v.push_back(t);
}
void Store::Remove(long slide, const std::wstring& text) {
    auto& v = slides[slide].takes;
    for (size_t i = v.size(); i-- > 0;) if (v[i].text == text) { if (v[i].kind != LEFT_OUT) DeleteFileW(Path(v[i]).c_str()); v.erase(v.begin() + i); }
}
void Store::RemoveSlide(long slide) {
    auto s = slides.find(slide);
    if (s == slides.end()) return;
    for (auto& t : s->second.takes) if (t.kind != LEFT_OUT) DeleteFileW(Path(t).c_str());
    slides.erase(s);
}

// ---------------------------------------------------------------- the sound of a slide
Sound SoundOf(const Store& st, long slide, const std::vector<Part>& parts, int points) {
    Sound o;
    auto s = st.slides.find(slide);
    std::vector<int> begins, marks;                          // of the parts that are not the title; pressed while recording
    for (auto& p : parts) {
        if (p.take < 0 || s == st.slides.end()) continue;
        const Take& t = s->second.takes[p.take];
        if (t.kind == LEFT_OUT) continue;
        snd::Pcm raw;
        if (!snd::ReadWav(st.Path(t), raw)) { o.ok = false; continue; }
        std::vector<snd::Gone> gone;
        snd::Pcm c = snd::Cleaned(raw, &gone);
        int at = snd::Ms(o.pcm.size());
        if (!p.title) begins.push_back(at);
        o.parts.push_back({(int)(&p - &parts[0]), at});
        for (int m : t.marks) marks.push_back(at + std::min(snd::Ms(snd::InCleaned(snd::Samples(m), gone)), snd::Ms(c.size())));
        o.pcm.insert(o.pcm.end(), c.begin(), c.end());
        o.pcm.insert(o.pcm.end(), snd::Samples(p.rest), 0);
    }
    if (points <= 0) return o;
    int end = snd::Ms(o.pcm.size());
    if (!marks.empty()) { for (int i = 0; i < points; ++i) o.points.push_back(i < (int)marks.size() ? marks[i] : marks.back()); return o; }
    // not said by the speaker: each point comes with a part, or evenly over the time
    int n = (int)begins.size(), from = n ? begins[0] : 0;
    for (int i = 0; i < points; ++i) o.points.push_back(n >= points ? begins[(size_t)((long long)i * n / points)] : from + (int)((long long)(end - from) * i / points));
    return o;
}
int LengthOf(const Store& st, long slide, const std::vector<Part>& parts) {
    auto s = st.slides.find(slide);
    int ms = 0;
    for (auto& p : parts) if (p.take >= 0 && s != st.slides.end() && s->second.takes[p.take].kind != LEFT_OUT) ms += s->second.takes[p.take].ms + p.rest;
    return ms;
}

}  // namespace nar
