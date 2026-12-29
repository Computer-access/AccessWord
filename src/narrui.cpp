#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "narrui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <set>

#include "app.h"
#include "apps.h"
#include "context.h"
#include "slidedraw.h"
#include "slideres.h"
#include "slideui.h"
#include "video.h"

using nar::Part;
using nar::Take;

// ---------------------------------------------------------------- settings and words
static std::wstring Get(const wchar_t* key, const wchar_t* otherwise = L"") { wchar_t b[1000] = L""; if (g_autoTest) return otherwise; GetPrivateProfileStringW(L"Narration", key, otherwise, b, 1000, SettingsFile().c_str()); return b; }
static void Set(const wchar_t* key, const std::wstring& v) { if (!g_autoTest) WritePrivateProfileStringW(L"Narration", key, v.c_str(), SettingsFile().c_str()); }
static struct { bool read = false; int mode = nar::BY_SENTENCE, rate = 0; bool sign = true; std::wstring microphone, voice; } g_set;
static void ReadSettings() {
    if (g_set.read) return;
    g_set.read = true;
    g_set.mode = std::max(0, std::min(2, _wtoi(Get(L"Parts", L"0").c_str())));
    g_set.rate = std::max(-10, std::min(10, _wtoi(Get(L"VoiceSpeed", L"0").c_str())));
    g_set.sign = Get(L"Signal", L"1") != L"0";
    g_set.microphone = Get(L"Microphone");
    g_set.voice = Get(L"Voice");
}
static void WriteSettings() {
    Set(L"Parts", std::to_wstring(g_set.mode));
    Set(L"VoiceSpeed", std::to_wstring(g_set.rate));
    Set(L"Signal", g_set.sign ? L"1" : L"0");
    Set(L"Microphone", g_set.microphone);
    Set(L"Voice", g_set.voice);
}
static std::wstring Many(int n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); }
static std::wstring Time(double ms) {
    int s = std::max(ms > 0 ? 1 : 0, (int)std::lround(ms / 1000)), m = s / 60, h = m / 60;
    std::wstring t;
    if (h) t = Many(h, L"hour", L"hours");
    if (m % 60) t += (t.empty() ? L"" : L" ") + Many(m % 60, L"minute", L"minutes");
    if (!h && (s % 60 || !m)) t += (t.empty() ? L"" : L" ") + Many(s % 60, L"second", L"seconds");
    return t;
}
static std::wstring SlideNumbers(const std::vector<int>& v) {  // "slide 2", "slides 2, 5 and 7"
    std::wstring t = v.size() == 1 ? L"slide " : L"slides ";
    size_t n = std::min<size_t>(v.size(), 12);
    for (size_t i = 0; i < n; ++i) t += (i ? (i + 1 == v.size() ? L" and " : L", ") : L"") + std::to_wstring(v[i] + 1);
    if (n < v.size()) t += L" and " + std::to_wstring(v.size() - n) + L" more";
    return t;
}
static std::wstring NameOf(const std::wstring& path) { size_t s = path.find_last_of(L"\\/"); return s == std::wstring::npos ? path : path.substr(s + 1); }

// ---------------------------------------------------------------- long work
namespace {
struct Running { std::shared_ptr<Work> w; std::function<void(Work&)> f; std::wstring title; HANDLE thread = nullptr; ULONGLONG began = 0, told = 0, stopping = 0, moved = 0; int last = -1, toldAt = 0; bool left = false; };
DWORD WINAPI WorkThread(LPVOID p) {
    std::unique_ptr<std::pair<std::shared_ptr<Work>, std::function<void(Work&)>>> j((std::pair<std::shared_ptr<Work>, std::function<void(Work&)>>*)p);
    j->second(*j->first);
    j->first->over = true;
    return 0;
}
INT_PTR CALLBACK WorkProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Running* r = (Running*)GetWindowLongPtrW(h, DWLP_USER);
    switch (m) {
    case WM_INITDIALOG:
        r = (Running*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, r->title.c_str());
        SetDlgItemTextW(h, IDC_NW_TEXT, L"This can take a while. Escape stops it.");
        SendDlgItemMessageW(h, IDC_NW_BAR, PBM_SETRANGE32, 0, 100);
        r->told = r->moved = GetTickCount64();
        SetTimer(h, 1, 150, nullptr);
        return TRUE;
    case WM_TIMER: {
        if (r->w->over) { EndDialog(h, IDOK); return TRUE; }
        ULONGLONG now = GetTickCount64();
        if (r->stopping) { if (now - r->stopping > 8000) { r->left = true; EndDialog(h, IDCANCEL); } return TRUE; }
        int all = r->w->all, done = r->w->done, percent = all > 0 ? std::min(99, (int)((long long)done * 100 / all)) : 0;
        if (done != r->last) { r->last = done; r->moved = now; }
        std::wstring t = std::to_wstring(percent) + L" percent";
        if (percent >= 5 && now - r->began > 5000) t += L", about " + Time((double)(now - r->began) * (100 - percent) / percent) + L" left";
        SendDlgItemMessageW(h, IDC_NW_BAR, PBM_SETPOS, percent, 0);
        SetDlgItemTextW(h, IDC_NW_TEXT, (t + L". Escape stops it.").c_str());
        if (now - r->moved > 30000 && now - r->told > 20000) { r->told = now; SendSpeech(L"Windows has not answered for " + Time((double)(now - r->moved)) + L". Escape stops the work; your recordings are kept.", false); }
        else if (now - r->moved <= 30000 && (percent / 25 > r->toldAt / 25 || now - r->told > 20000)) { r->told = now; r->toldAt = percent; SendSpeech(t, false); }
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDCANCEL && !r->stopping) { r->w->stop = true; r->stopping = GetTickCount64(); SetDlgItemTextW(h, IDC_NW_TEXT, L"Stopping..."); SendSpeech(L"Stopping", true); }
        return TRUE;
    }
    return FALSE;
}
}  // namespace
bool RunWork(HWND owner, const std::wstring& title, const std::shared_ptr<Work>& w, const std::function<void(Work&)>& f) {
    Running r;
    r.w = w;
    r.title = title;
    r.began = GetTickCount64();
    HANDLE t = CreateThread(nullptr, 16 << 20, WorkThread, new std::pair<std::shared_ptr<Work>, std::function<void(Work&)>>(w, f), STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) { w->err = L"There is not enough memory."; return false; }
    ULONGLONG until = r.began + (g_autoTest ? 240000 : 400);
    while (!w->over && GetTickCount64() < until) {     // short work without a window
        if (WaitForSingleObject(t, 0) == WAIT_OBJECT_0) break;
        MsgWaitForMultipleObjectsEx(1, &t, 50, QS_SENDMESSAGE, 0);
        MSG m;
        PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
    }
    if (!w->over && !g_autoTest) DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NWORK), owner, WorkProc, (LPARAM)&r);
    CloseHandle(t);
    if (!w->over) { w->stop = true; return false; }
    return !w->stop;
}

// ---------------------------------------------------------------- a question with several answers
namespace {
struct Choice { std::wstring title, text; std::vector<std::wstring> items; int at = 0; };
INT_PTR CALLBACK ChoiceProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Choice* c = (Choice*)GetWindowLongPtrW(h, DWLP_USER);
    if (m == WM_INITDIALOG) {
        c = (Choice*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        SetWindowTextW(h, c->title.c_str());
        SetDlgItemTextW(h, IDC_NQ_TEXT, c->text.c_str());
        for (auto& i : c->items) SendDlgItemMessageW(h, IDC_NQ_LIST, LB_ADDSTRING, 0, (LPARAM)i.c_str());
        SendDlgItemMessageW(h, IDC_NQ_LIST, LB_SETCURSEL, c->at, 0);
        SetFocus(GetDlgItem(h, IDC_NQ_LIST));
        return FALSE;
    }
    if (m != WM_COMMAND) return FALSE;
    if (LOWORD(w) == IDOK || (LOWORD(w) == IDC_NQ_LIST && HIWORD(w) == LBN_DBLCLK)) { c->at = (int)SendDlgItemMessageW(h, IDC_NQ_LIST, LB_GETCURSEL, 0, 0); EndDialog(h, c->at < 0 ? IDCANCEL : IDOK); return TRUE; }
    if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}
}  // namespace
static int Choose(HWND owner, const std::wstring& title, const std::wstring& text, const std::vector<std::wstring>& items) {
    std::wstring v;
    if (g_autoTest) { g_lastSpoken = text; if (TestInput(v)) for (size_t i = 0; i < items.size(); ++i) if (items[i].compare(0, v.size(), v) == 0) return (int)i; return -1; }
    Choice c{title, text, items, 0};
    return DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NASK), owner, ChoiceProc, (LPARAM)&c) == IDOK ? c.at : -1;
}

// ---------------------------------------------------------------- the slides
static std::vector<int> Shown() { std::vector<int> v; for (int s = 0; s < g_deck.Count(); ++s) if (!g_deck.Hidden(s)) v.push_back(s); return v; }
static int ModeOf(const nar::Store& st, int s) { auto x = st.slides.find(g_deck.SlideId(s)); return x != st.slides.end() && x->second.mode >= 0 && !x->second.takes.empty() ? x->second.mode : g_set.mode; }
static std::vector<Part> PartsNow(const nar::Store& st, int s) {
    auto v = nar::PartsOf(ScriptOf(s), ModeOf(st, s));
    st.Match(g_deck.SlideId(s), v);
    return v;
}
static bool Counts(const Part& p) { return p.take >= 0 || !p.text.empty(); }   // a slide with nothing on it has nothing to record

// ---------------------------------------------------------------- the computer voice
static std::vector<snd::Voice> g_voices;
static bool g_haveVoices;
static const std::vector<snd::Voice>& VoicesHere(HWND owner) {
    if (g_haveVoices) return g_voices;
    auto list = std::make_shared<std::vector<snd::Voice>>();
    if (RunWork(owner, L"Looking for the Voices of This Computer", std::make_shared<Work>(), [list](Work&) { *list = snd::Voices(); })) { g_voices = *list; g_haveVoices = true; }
    return g_voices;
}
struct ToSay { int slide; long id; std::wstring text; };
// Lets the computer say these parts. Gives the number that were made; none: the ones for which there is no voice
static int SayParts(HWND owner, nar::Store& st, const std::vector<ToSay>& want, std::vector<ToSay>& none, std::wstring& err) {
    auto& voices = VoicesHere(owner);
    struct Job { long id; std::wstring text, voice, path, file; int ms = 0; };
    auto jobs = std::make_shared<std::vector<Job>>();
    std::set<std::wstring> taken;
    if (!st.Save(err)) return 0;                       // makes the folder
    for (auto& w : want) {
        int v = snd::VoiceFor(voices, snd::LangOf(w.text), g_set.voice);
        if (v < 0) { none.push_back(w); continue; }
        Job j;
        j.id = w.id;
        j.text = w.text;
        j.voice = voices[v].id;
        for (int i = 1;; ++i) { j.file = L"slide" + std::to_wstring(w.id) + L"-voice" + std::to_wstring(i) + L".wav"; if (!taken.count(j.file) && GetFileAttributesW((st.folder + L"\\" + j.file).c_str()) == INVALID_FILE_ATTRIBUTES) break; }
        taken.insert(j.file);
        j.path = st.folder + L"\\" + j.file;
        jobs->push_back(j);
    }
    auto w = std::make_shared<Work>();
    w->all = (int)jobs->size();
    int rate = g_set.rate;
    bool whole = jobs->empty() || RunWork(owner, L"The Computer Voice Is Reading", w, [jobs, rate](Work& w) {
        for (auto& j : *jobs) {
            snd::Pcm p;
            if (w.stop || !snd::SpeakTo(j.voice, rate, j.text, p, w.stop, w.err)) return;
            if (!snd::WriteWav(j.path, p)) { w.err = L"The sound could not be written. Is the disk full?"; return; }
            j.ms = snd::Ms(p.size());
            ++w.done;
        }
    });
    int made = 0;
    if (w->over) {                                    // what was finished before a stop is kept
        for (auto& j : *jobs) {
            if (!j.ms) continue;
            Take t;
            t.file = j.file;
            t.text = j.text;
            t.kind = nar::COMPUTER_VOICE;
            t.ms = j.ms;
            for (auto& x : want) if (x.id == j.id && st.slides[j.id].takes.empty()) st.slides[j.id].mode = ModeOf(st, x.slide);
            st.Put(j.id, t);
            g_deck.keepIds = std::max(g_deck.keepIds, j.id);
            ++made;
        }
        std::wstring e;
        if (made && !st.Save(e)) err = e;
        if (!w->err.empty()) err = w->err;
    }
    if (!whole && err.empty()) err = L"Stopped.";
    return made;
}
static std::wstring NoVoice(const std::vector<ToSay>& none) {  // "This computer has no voice for Kannada."
    std::set<int> l;
    for (auto& n : none) l.insert(snd::LangOf(n.text));
    std::wstring t;
    for (int x : l) t += (t.empty() ? L"" : L" and ") + (x ? snd::LangName(x) : std::wstring(L"these signs"));
    return L"This computer has no voice for " + t + L".";
}
static const wchar_t* kMoreVoices = L" Your own voice is always possible. More voices: Windows Settings, Time and language, Speech, Add voices; or a voice program for Windows, such as eSpeak NG, which speaks Kannada too.";

// ---------------------------------------------------------------- settings
namespace {
struct Setup { std::vector<std::wstring> microphones; std::vector<int> voices; snd::Player play; };
const int kRates[] = {-4, -2, 0, 2, 4};
INT_PTR CALLBACK SetupProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Setup* s = (Setup*)GetWindowLongPtrW(h, DWLP_USER);
    auto box = [&](int id, const std::vector<std::wstring>& v, int at) { for (auto& x : v) SendDlgItemMessageW(h, id, CB_ADDSTRING, 0, (LPARAM)x.c_str()); SendDlgItemMessageW(h, id, CB_SETCURSEL, at, 0); };
    auto chosen = [&](int id) { return (int)SendDlgItemMessageW(h, id, CB_GETCURSEL, 0, 0); };
    if (m == WM_INITDIALOG) {
        s = (Setup*)l;
        SetWindowLongPtrW(h, DWLP_USER, l);
        std::vector<std::wstring> v = {s->microphones.empty() ? L"No microphone was found" : L"The one Windows uses"};
        int at = 0;
        for (auto& x : s->microphones) { if (x == g_set.microphone) at = (int)v.size(); v.push_back(x); }
        box(IDC_NS_MIC, v, at);
        box(IDC_NS_PARTS, {L"One sentence", L"One paragraph", L"The whole slide, for reading in braille"}, g_set.mode);
        CheckDlgButton(h, IDC_NS_SIGN, g_set.sign ? BST_CHECKED : BST_UNCHECKED);
        v = {g_voices.empty() ? L"This computer has no voice" : L"The one that fits the language"};
        at = 0;
        for (size_t i = 0; i < g_voices.size(); ++i) { std::wstring n = g_voices[i].name; if (g_voices[i].id == g_set.voice) at = (int)v.size(); v.push_back(n); }
        box(IDC_NS_VOICE, v, at);
        at = 2;
        for (int i = 0; i < 5; ++i) if (kRates[i] == g_set.rate) at = i;
        box(IDC_NS_SPEED, {L"Very slow", L"Slow", L"Normal", L"Fast", L"Very fast"}, at);
        EnableWindow(GetDlgItem(h, IDC_NS_HEAR), !g_voices.empty());
        return TRUE;
    }
    if (m != WM_COMMAND) return FALSE;
    int v = chosen(IDC_NS_VOICE) - 1;
    if (LOWORD(w) == IDC_NS_HEAR) {
        if (v < 0) v = snd::VoiceFor(g_voices, 0x409, L"");
        if (v < 0) v = 0;
        bool hindi = !g_voices[v].Speaks(0x409) && g_voices[v].Speaks(0x439), kannada = !g_voices[v].Speaks(0x409) && g_voices[v].Speaks(0x44B);
        std::wstring say = hindi ? L"\x0928\x092E\x0938\x094D\x0924\x0947" : kannada ? L"\x0CA8\x0CAE\x0CB8\x0CCD\x0C95\x0CBE\x0CB0" : L"This is how the slides will sound.", id = g_voices[v].id;  // नमस्ते, ನಮಸ್ಕಾರ
        int rate = kRates[std::max(0, chosen(IDC_NS_SPEED))];
        auto p = std::make_shared<snd::Pcm>();
        auto k = std::make_shared<Work>();
        if (RunWork(h, L"The Computer Voice", k, [=](Work& w) { snd::SpeakTo(id, rate, say, *p, w.stop, w.err); }) && !p->empty()) { SendSpeech(L"", true); s->play.Play(snd::Cleaned(*p)); }
        else if (!k->err.empty()) Msg(k->err, MB_ICONEXCLAMATION, h);
        return TRUE;
    }
    if (LOWORD(w) == IDOK) {
        int a = chosen(IDC_NS_MIC);
        g_set.microphone = a > 0 ? s->microphones[a - 1] : L"";
        g_set.mode = std::max(0, chosen(IDC_NS_PARTS));
        g_set.sign = IsDlgButtonChecked(h, IDC_NS_SIGN) == BST_CHECKED;
        g_set.voice = v >= 0 ? g_voices[v].id : L"";
        g_set.rate = kRates[std::max(0, chosen(IDC_NS_SPEED))];
        WriteSettings();
        EndDialog(h, IDOK);
        return TRUE;
    }
    if (LOWORD(w) == IDCANCEL) { EndDialog(h, IDCANCEL); return TRUE; }
    return FALSE;
}
}  // namespace

// ---------------------------------------------------------------- the window for recording
static const wchar_t* kKeys =
    L"The list holds what is to be said on the slide: the title, then the notes, one sentence after another. Without notes, the texts of the slide.\r\n"
    L"Your screen reader reads a part. Press Space, wait for the high tone, and say it. Press Space again: a low tone, and the next part is read. After the last part the next slide comes.\r\n"
    L"The screen reader is silent while you record. With headphones nothing else gets into the recording either.\r\n"
    L"\r\nRecording\r\n"
    L"Space or Enter: begin, and end. On a part that is recorded already it is recorded again; the old one stays until the new one is finished\r\n"
    L"Backspace while recording, or in a pause: a mistake. The last words are taken away, as far back as the pause before them. You hear what is before them, then the tone, and go on from there. Press it again at once to go back further\r\n"
    L"P while recording: pause, and go on.  Escape while recording: throw this whole try away\r\n"
    L"N while recording: the next point of the slide appears now (when points appear one after another)\r\n"
    L"\r\nReading on a braille display\r\n"
    L"B: the whole slide in one go, and back to one sentence after another. In one go, the title and the notes stand in a box, each sentence on a line of its own\r\n"
    L"Press Space, wait for the tone, and read on the braille display. Go on with the keys of the display; nothing is spoken. Take your time: a pause of more than one and a half seconds is made shorter in the video\r\n"
    L"Page Down while recording: this slide is finished, the next one begins after the tone. So a whole presentation can be read without stopping.  Space: the end\r\n"
    L"After Backspace the braille display goes back to the line where the mistake began\r\n"
    L"\r\nListening and correcting\r\n"
    L"P: play this part.  S: play the whole slide, as it will be in the video.  Escape: stop playing\r\n"
    L"Backspace while playing: record again from here. What is before the mistake stays, what comes after it is said anew.  G: go on at the end of a recording\r\n"
    L"Delete: delete this recording.  Shift+Delete: all recordings of this slide.  X: leave this part out, it will not be said\r\n"
    L"C: let the computer voice say this part, the slide or everything that is not recorded\r\n"
    L"E: change the notes of this slide. Only sentences that were changed have to be recorded again\r\n"
    L"\r\nMoving\r\n"
    L"Up / Down: the parts of the slide.  Page Down / Page Up: next / previous slide.  N: the next part that is not recorded\r\n"
    L"W: where am I, and how much is recorded\r\n"
    L"\r\nT: settings: the microphone, how much is said in one go, the voice.  V: make the video.  Escape: close. Everything is kept\r\n"
    L"Applications key: all this as a menu\r\n"
    L"\r\nThe recordings lie in a folder beside the presentation, with its name and \"- narration\". When you move the presentation, take the folder along.\r\n";

NarrationEnd g_narrationEnd;
static std::wstring g_late;                          // said after the screen reader has read the window
namespace {
struct Window {
    HWND h = nullptr, list = nullptr, box = nullptr;
    bool whole = false;                               // the slide is read in one go: the box is there in place of the list
    std::wstring text;                                // what is in the box
    std::vector<std::pair<int, int>> lines_at;        // while recording: from which moment (ms) the cursor was in which line
    int backs = 0, hushes = 0;
    ULONGLONG backAt = 0;                             // when Backspace was pressed
    bool chain = false;                               // the next slide begins by itself
    enum { NOTHING, PART, SLIDE } plays = NOTHING;    // what was played last
    std::vector<snd::Gone> gone;                      // PART: what is taken out of the recording
    std::vector<std::pair<int, int>> begins;          // SLIDE: which part begins when
    nar::Store st;
    std::vector<Part> parts;
    std::vector<std::wstring> lines;                  // as they are in the list
    int s = 0, at = 0;
    snd::Recorder rec;
    snd::Player play;
    bool recording = false, away = false, playTold = false;
    Take now;                                         // what is being recorded
    bool quiet = false;                               // nothing was said before going there
    int goS = -1, goAt = 0;                           // where to go in a moment, after the message
    int shownState = -1, shownSecond = -1;
    ULONGLONG played = 0;                             // when the sound came to its end
    std::wstring late;                                // said after the screen reader has read the list again
    bool lateCut = false;                             // it stops what is being said
};
Window* g_w;
WNDPROC g_listProc, g_boxProc;
const UINT_PTR kPoll = 1, kGo = 2, kLate = 3, kChain = 4, kHush = 5;
HWND Here() { return g_w->whole ? g_w->box : g_w->list; }

long Id() { return g_deck.SlideId(g_w->s); }
const Take* TakeOf(const Part& p) { return p.take < 0 ? nullptr : &g_w->st.slides[Id()].takes[p.take]; }
int Points(int s) { return std::max(0, (int)g_deck.Steps(s).size() - 1); }
std::wstring Line(size_t i) {
    const Part& p = g_w->parts[i];
    const Take* t = TakeOf(p);
    std::wstring a = i ? L"" : L"Slide " + std::to_wstring(g_w->s + 1), b = !t ? L"" : t->kind == nar::LEFT_OUT ? L"left out" : (t->kind == nar::COMPUTER_VOICE ? L"computer voice, " : L"recorded, ") + Time(t->ms);
    if (!a.empty() && !b.empty()) a += L", ";
    a += b;
    if (i == 0 || b.empty()) {} else a[0] = (wchar_t)towupper(a[0]);
    std::wstring x = p.text.empty() ? L"Nothing is written on this slide. You can still say something." : p.text;
    return a.empty() ? x : a + L": " + x;
}
std::wstring Head(int s, const Take* t) { return L"Slide " + std::to_wstring(s + 1) + L" of " + std::to_wstring(g_deck.Count()) + L", " + (!t ? L"not recorded" : t->kind == nar::LEFT_OUT ? std::wstring(L"left out") : (t->kind == nar::COMPUTER_VOICE ? L"computer voice, " : L"recorded, ") + Time(t->ms)); }
int CursorLine() { return (int)SendMessageW(g_w->box, EM_LINEFROMCHAR, (WPARAM)-1, 0); }
void CursorTo(int line) {                             // a braille display goes there too
    LRESULT at = SendMessageW(g_w->box, EM_LINEINDEX, line, 0);
    if (at < 0) return;
    SendMessageW(g_w->box, EM_SETSEL, at, at);
    SendMessageW(g_w->box, EM_SCROLLCARET, 0, 0);
}
void FillBox(bool same) {                             // the state, the title, and each sentence on a line of its own
    Window& w = *g_w;
    nar::Script x = ScriptOf(w.s);
    std::wstring t = Head(w.s, TakeOf(w.parts[0]));
    for (auto& p : nar::PartsOf(x, nar::BY_SENTENCE)) t += L"\r\n" + (p.text.empty() ? std::wstring(L"Nothing is written on this slide. You can still say something.") : p.text);
    if (t == w.text) return;
    w.text = t;
    int line = same ? CursorLine() : 0;
    SetWindowTextW(w.box, t.c_str());
    if (line) CursorTo(line);
}
void State(const std::wstring& t) { SetDlgItemTextW(g_w->h, IDC_NR_STATE, t.c_str()); }
void Fill() {                                         // touches only the lines that changed
    Window& w = *g_w;
    static int slide;
    bool sameSlide = slide == w.s, focus = GetFocus() == w.list || GetFocus() == w.box;
    slide = w.s;
    w.parts = PartsNow(w.st, w.s);
    if ((ModeOf(w.st, w.s) == nar::WHOLE_SLIDE) != w.whole) {
        w.whole = !w.whole;
        ShowWindow(Here(), SW_SHOW);
        if (focus) SetFocus(Here());
        ShowWindow(w.whole ? w.list : w.box, SW_HIDE);
        SetDlgItemTextW(w.h, IDC_NR_ONEGO, w.whole ? L"One Sentence &by One, B" : L"In One Go, for &Braille, B");
    }
    if (w.whole) FillBox(sameSlide);
    w.at = std::max(0, std::min(w.at, (int)w.parts.size() - 1));
    std::vector<std::wstring> v;
    for (size_t i = 0; i < w.parts.size(); ++i) v.push_back(Line(i));
    bool same = v.size() == w.lines.size() && !v.empty() && v[0].substr(0, v[0].find_first_of(L",:")) == w.lines[0].substr(0, w.lines[0].find_first_of(L",:"));
    SendMessageW(w.list, WM_SETREDRAW, FALSE, 0);
    if (!same) { SendMessageW(w.list, LB_RESETCONTENT, 0, 0); for (auto& x : v) SendMessageW(w.list, LB_ADDSTRING, 0, (LPARAM)x.c_str()); }
    else for (size_t i = 0; i < v.size(); ++i) if (v[i] != w.lines[i]) { SendMessageW(w.list, LB_DELETESTRING, i, 0); SendMessageW(w.list, LB_INSERTSTRING, i, (LPARAM)v[i].c_str()); }
    w.lines = v;
    HDC dc = GetDC(w.list);
    HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(w.list, WM_GETFONT, 0, 0));
    LONG wide = 0;
    for (auto& x : v) { SIZE z{0, 0}; GetTextExtentPoint32W(dc, x.c_str(), (int)std::min<size_t>(x.size(), 4000), &z); wide = std::max(wide, z.cx); }
    SelectObject(dc, old);
    ReleaseDC(w.list, dc);
    SendMessageW(w.list, LB_SETHORIZONTALEXTENT, wide + 20, 0);
    SendMessageW(w.list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(w.list, nullptr, TRUE);
    std::wstring t = g_deck.Title(w.s);
    for (auto& c : t) if (c == L'\n' || c == L'\v') c = L' ';
    SetDlgItemTextW(w.h, IDC_NR_SLIDE, (L"Slide " + std::to_wstring(w.s + 1) + L" of " + std::to_wstring(g_deck.Count()) + (t.empty() ? L"" : L": " + t)).c_str());
}
// As in the window of the slides: a list that gets the focus is read once because Windows says so, and a second time when it
// speaks of its line itself. So it hears of the focus only at the next key, or when another line is chosen.
bool g_asleep;
void Wake() { if (g_asleep) { g_asleep = false; CallWindowProcW(g_listProc, g_w->list, WM_SETFOCUS, 0, 0); } }
void Select(int at, bool read = true) {
    if (read) Wake();
    g_w->at = std::max(0, std::min(at, (int)g_w->parts.size() - 1));
    SendMessageW(g_w->list, LB_SETCURSEL, g_w->at, 0);
}
void Tell(const std::wstring& t) { SendSpeech(t, true); }
// Says the message, and a moment later goes there: so the message comes before what the screen reader reads by itself.
void TellAndGo(const std::wstring& t, int s, int at) {
    if (!t.empty()) Tell(t);
    g_w->quiet = t.empty();
    g_w->goS = s;
    g_w->goAt = at;
    SetTimer(g_w->h, kGo, t.empty() ? 10 : 150, nullptr);
}
void Later(const std::wstring& t, int ms, bool cut) { g_w->late = t; g_w->lateCut = cut; if (!t.empty()) SetTimer(g_w->h, kLate, ms, nullptr); }
void GoNow() {
    Window& w = *g_w;
    if (w.goS < 0) return;
    KillTimer(w.h, kGo);
    bool other = w.s != w.goS;
    w.s = w.goS;
    w.played = 0;
    w.goS = -1;
    w.at = w.goAt;
    Fill();
    Select(w.at);
    // nothing is chosen in the box, so no screen reader says by itself what came there
    if (w.whole && other && !w.chain) { std::wstring t = g_deck.Title(w.s); for (auto& c : t) if (c == L'\n' || c == L'\v') c = L' '; Later(Head(w.s, TakeOf(w.parts[0])) + (t.empty() ? L"" : L". " + t), 200, w.quiet); }
}
void NextSlide(int by) {
    for (int s = g_w->s + by; s >= 0 && s < g_deck.Count(); s += by) if (!g_deck.Hidden(s)) { TellAndGo(L"", s, 0); return; }
    Tell(by > 0 ? L"Last slide" : L"First slide");
}
// The next part without a recording after this one; false: there is none. round: go on from the first slide
bool NextOpen(int& s, int& at, bool round = false) {
    auto v = PartsNow(g_w->st, g_w->s);
    for (int i = g_w->at + 1; i < (int)v.size(); ++i) if (v[i].take < 0 && Counts(v[i])) { s = g_w->s; at = i; return true; }
    for (int k = g_w->s + 1; k < g_deck.Count(); ++k) {
        if (g_deck.Hidden(k)) continue;
        auto p = PartsNow(g_w->st, k);
        for (int i = 0; i < (int)p.size(); ++i) if (p[i].take < 0 && Counts(p[i])) { s = k; at = i; return true; }
    }
    if (round) for (int k : Shown()) { auto p = PartsNow(g_w->st, k); for (int i = 0; i < (int)p.size(); ++i) if (p[i].take < 0 && Counts(p[i])) { s = k; at = i; return true; } }
    return false;
}
struct Sum { int parts = 0, open = 0, ms = 0; std::vector<int> slides; };
Sum Count(const nar::Store& st) {
    Sum c;
    for (int s : Shown()) {
        auto v = PartsNow(st, s);
        bool open = false;
        for (auto& p : v) if (Counts(p)) { ++c.parts; if (p.take < 0) { ++c.open; open = true; } }
        c.ms += nar::LengthOf(st, g_deck.SlideId(s), v);
        if (open) c.slides.push_back(s);
    }
    return c;
}
void Where() {
    Window& w = *g_w;
    const Take* t = TakeOf(w.parts[w.at]);
    Sum c = Count(w.st);
    std::wstring title = g_deck.Title(w.s), x = L"Slide " + std::to_wstring(w.s + 1) + L" of " + std::to_wstring(g_deck.Count()) + (title.empty() ? L"" : L", " + title) + L". Part " + std::to_wstring(w.at + 1) + L" of " + std::to_wstring(w.parts.size()) +
                     (!t ? L", not recorded. " : t->kind == nar::LEFT_OUT ? L", left out. " : L", recorded, " + Time(t->ms) + L". ");
    x += std::to_wstring(c.parts - c.open) + L" of " + Many(c.parts, L"part", L"parts") + L" of the presentation done" + (c.ms ? L", " + Time(c.ms) + L" in all" : L"") + L". ";
    if (c.open) x += L"Not finished: " + SlideNumbers(c.slides) + L".";
    if (int n = Points(w.s)) x += L" On this slide " + Many(n, L"point appears", L"points appear") + L" one after another.";
    Tell(x);
}

// before: what stays of the recording from before, and is gone on with
void Begin(snd::Pcm before = snd::Pcm(), std::vector<int> marks = {}) {
    Window& w = *g_w;
    if (w.recording) return;
    KillTimer(w.h, kChain);
    GoNow();
    w.play.Stop();
    if (GetFocus() != Here() && !g_autoTest) SetFocus(Here());
    if (w.whole && before.empty() && SendMessageW(w.box, EM_GETLINECOUNT, 0, 0) > 1) CursorTo(1);
    w.lines_at.clear();
    w.backs = 0;
    w.chain = false;
    const Part& p = w.parts[w.at];
    auto& x = w.st.slides[Id()];
    if (x.takes.empty()) x.mode = ModeOf(w.st, w.s);
    w.now = Take();
    w.now.text = p.text;
    w.now.file = w.st.NewFile(Id());
    w.now.going = true;
    w.st.Put(Id(), w.now);                            // written down first: after a crash the recording is found again
    std::wstring err;
    if (!w.st.Save(err)) { auto& v = w.st.slides[Id()].takes; v.pop_back(); Msg(err, MB_ICONERROR, w.h); return; }
    g_deck.keepIds = std::max(g_deck.keepIds, Id());
    w.recording = true;
    w.away = false;
    w.shownState = w.shownSecond = -1;
    w.rec.Start(w.st.Path(w.now), g_set.microphone, g_set.sign && !g_autoTest, g_autoTest ? nullptr : HushSpeech, std::move(before), std::move(marks));
}
void Forget() {                                       // the try that was going on
    auto& v = g_w->st.slides[Id()].takes;
    for (size_t i = v.size(); i-- > 0;) if (v[i].going) v.erase(v.begin() + i);
    std::wstring err;
    g_w->st.Save(err);
}
void Accept(bool stay) {
    Window& w = *g_w;
    int ms = w.rec.Length();
    snd::Heard heard = w.rec.Result();
    auto marks = w.rec.Marks();
    w.recording = false;
    w.rec.Keep();
    State(L"");
    bool chain = w.chain;
    w.chain = false;
    if (ms < 300 || heard == snd::HEARD_NOTHING) {
        DeleteFileW(w.st.Path(w.now).c_str());
        Forget();
        Tell(ms < 300 ? L"Too short, not kept. Press Space, wait for the tone, then speak." : L"No voice was heard, so nothing was kept. Is the microphone switched on, and is it the right one? T: settings.");
        return;
    }
    bool before = false;
    for (auto& t : w.st.slides[Id()].takes) before |= !t.going && t.text == w.now.text;
    Take t = w.now;
    t.going = false;
    t.ms = ms;
    t.marks = marks;
    w.st.Put(Id(), t);
    std::wstring err, say = (before ? L"Recorded again, " : L"") + Time(ms) + L".";
    if (!w.st.Save(err)) { Msg(err, MB_ICONERROR, w.h); return; }
    if (heard == snd::HEARD_QUIET) say += L" It is very quiet. Come closer to the microphone, or make it louder in Windows.";
    if (heard == snd::HEARD_LOUD) say += L" It is too loud and may crackle. Go a little away from the microphone.";
    if (!marks.empty()) say += L" " + Many((int)marks.size(), L"point", L"points") + L" shown.";
    int s, at;
    if (chain && !stay && NextOpen(s, at) && ModeOf(w.st, s) == nar::WHOLE_SLIDE) {          // on with the next slide, with as few words as possible
        TellAndGo((heard == snd::HEARD_QUIET ? L"Very quiet. Slide " : heard == snd::HEARD_LOUD ? L"Too loud. Slide " : L"Slide ") + std::to_wstring(s + 1), s, at);
        w.chain = true;
        SetTimer(w.h, kChain, heard == snd::HEARD_WELL ? 1100 : 2000, nullptr);
        return;
    }
    if (stay) { Tell(say); Fill(); Select(w.at); return; }
    if (NextOpen(s, at)) { if (s != w.s) say += L" Slide " + std::to_wstring(w.s + 1) + L" is finished."; TellAndGo(say, s, at); return; }
    Sum c = Count(w.st);
    say += c.open ? L" This was the last part. Not finished yet: " + SlideNumbers(c.slides) + L". N goes there." : L" Everything is recorded, " + Time(c.ms) + L" in all. S plays a slide, V makes the video.";
    TellAndGo(say, w.s, w.at);
}
void Poll() {
    Window& w = *g_w;
    if (w.play.Playing()) w.played = GetTickCount64();
    if (!w.recording) { if (w.play.Failed() && !w.playTold) { w.playTold = true; w.plays = Window::NOTHING; w.played = 0; Tell(L"No loudspeaker or headphones were found."); } return; }
    int n = w.rec.Now(), sec = w.rec.Length() / 1000;
    if (n == snd::Recorder::FAILED) {
        std::wstring why = w.rec.Why();
        int ms = w.rec.Length();
        w.recording = false;
        State(L"");
        if (ms >= 700) {                              // unplugged in the middle: what there is stays
            Take t = w.now;
            t.going = false;
            t.ms = ms;
            w.rec.Keep();
            w.st.Put(Id(), t);
            std::wstring err;
            w.st.Save(err);
            Fill();
            Select(w.at);
        } else { w.rec.Keep(); DeleteFileW(w.st.Path(w.now).c_str()); Forget(); }
        if (g_autoTest) g_lastSpoken = why; else Msg(why, MB_ICONEXCLAMATION, w.h);
        return;
    }
    if (n == snd::Recorder::DONE) { Accept(false); return; }
    // NVDA looks for a moment after Backspace whether the cursor moved, and would read the letter there
    bool back = w.rec.Backs() != w.backs && (g_autoTest || GetTickCount64() - w.backAt > 250);
    if (w.whole) {                                    // where the cursor was when; so it can go back with the sound
        if (back) {
            int from = w.rec.BackFrom();
            while (w.lines_at.size() > 1 && w.lines_at.back().first > from + 250) w.lines_at.pop_back();
            int line = w.lines_at.empty() ? 1 : w.lines_at.back().second;
            if (CursorLine() != line) CursorTo(line);
            while (w.lines_at.size() > 1 && w.lines_at.back().first > w.rec.Length()) w.lines_at.pop_back();
        }
        if (n == snd::Recorder::RECORDING && w.rec.Backs() == w.backs) { int line = CursorLine(); if (w.lines_at.empty() || w.lines_at.back().second != line) w.lines_at.push_back({w.rec.Length(), line}); }
    }
    if (back) { w.backs = w.rec.Backs(); if (!w.rec.Length()) Tell(L"From the beginning."); else if (g_autoTest) g_lastSpoken = L"back to " + std::to_wstring(w.rec.Length()); }
    if (n != w.shownState || sec != w.shownSecond) {  // for people who see; the screen reader does not read it by itself
        w.shownState = n;
        w.shownSecond = sec;
        State(n == snd::Recorder::OPENING ? L"Wait for the tone..." : n == snd::Recorder::BACK ? L"Going back. Wait for the tone..." : (n == snd::Recorder::PAUSED ? L"Paused, " : L"Recording, ") + std::to_wstring(sec / 60) + (sec % 60 < 10 ? L":0" : L":") + std::to_wstring(sec % 60) + L", loudness " + std::to_wstring(w.rec.Loudness()));
    }
}
void PlayPart() {
    Window& w = *g_w;
    if (w.play.Playing()) { w.play.Stop(); return; }
    const Take* t = TakeOf(w.parts[w.at]);
    snd::Pcm p;
    if (!t) { Tell(L"This part is not recorded yet."); return; }
    if (t->kind == nar::LEFT_OUT) { Tell(L"This part is left out."); return; }
    if (!snd::ReadWav(w.st.Path(*t), p)) { Tell(L"The recording cannot be read."); return; }
    HushSpeech();
    w.playTold = false;
    w.plays = Window::PART;
    w.play.Play(snd::Cleaned(p, &w.gone));
    if (g_autoTest) g_lastSpoken = L"play " + std::to_wstring(snd::Ms(p.size()));
}
void PlaySlide() {
    Window& w = *g_w;
    if (w.play.Playing()) { w.play.Stop(); return; }
    if (w.parts.size() == 1 && TakeOf(w.parts[0])) { PlayPart(); return; }
    nar::Sound s = nar::SoundOf(w.st, Id(), w.parts, 0);
    if (s.pcm.empty()) { Tell(L"Nothing is recorded on this slide yet."); return; }
    HushSpeech();
    w.playTold = false;
    if (g_autoTest) g_lastSpoken = L"play " + std::to_wstring(snd::Ms(s.pcm.size()));
    w.plays = Window::SLIDE;
    w.begins = s.parts;
    w.play.Play(std::move(s.pcm));
}
// Records a part again from the place that is heard just now (here), or goes on at its end.
void GoOn(bool here) {
    Window& w = *g_w;
    bool playing = w.play.Playing();
    int ms = w.play.Failed() || w.plays == Window::NOTHING ? -1 : playing ? w.play.At() : GetTickCount64() - w.played < 2500 ? 1 << 30 : -1;
    if (here && ms >= 0 && w.plays == Window::SLIDE) {
        int at = 0;
        for (auto& b : w.begins) if (b.second <= ms + 100) at = b.first;
        w.play.Stop();
        TellAndGo(L"This was heard. Space records it again.", w.s, at);
        return;
    }
    const Take* t = TakeOf(w.parts[w.at]);
    if (!t || t->kind == nar::LEFT_OUT) { Tell(!t ? L"This part is not recorded yet." : L"This part is left out."); return; }
    if (t->kind == nar::COMPUTER_VOICE) { Tell(L"This is the computer voice. Space records your own voice in its place."); return; }
    if (here && ms < 0) { Tell(L"Press P to listen, and Backspace where the mistake is. From there you record again."); return; }
    snd::Pcm p;
    if (!snd::ReadWav(w.st.Path(*t), p)) { Tell(L"The recording cannot be read."); return; }
    if (here) p.resize(snd::LastWords(p, std::min(p.size(), snd::InRecording(snd::Samples(std::min(ms, 3600 * 3000)), w.gone))));
    std::vector<int> marks;
    for (int m : t->marks) if (m <= snd::Ms(p.size())) marks.push_back(m);
    w.play.Stop();
    w.played = 0;
    Begin(std::move(p), marks);
}
void OneGo() {
    Window& w = *g_w;
    bool one = !w.whole;
    g_set.mode = one ? nar::WHOLE_SLIDE : nar::BY_SENTENCE;
    WriteSettings();
    auto x = w.st.slides.find(Id());
    bool stays = x != w.st.slides.end() && !x->second.takes.empty();
    std::wstring t = one ? L"The whole slide in one go, for reading on a braille display. While you record, Backspace takes back a mistake, Page Down goes on with the next slide, and Space ends."
                         : L"One sentence after another.";
    if (stays) t = std::wstring(L"This slide has recordings and stays as it is. The other slides: ") + (one ? L"the whole slide in one go." : L"one sentence after another.") + L" Shift+Delete deletes the recordings of this slide.";
    w.at = 0;
    Fill();
    if (stays || g_autoTest) Tell(t); else Later(t, 700, false);
}
// asked: a dialog was closed just now, and the screen reader reads the window again
void After(const std::wstring& say, bool asked = false) {
    Fill();
    if (!asked || g_autoTest) { TellAndGo(say, g_w->s, g_w->at); return; }
    Select(g_w->at, false);
    Later(say, 500, false);
}
void Delete(bool all) {
    Window& w = *g_w;
    std::wstring err;
    bool asked = all;
    if (all) {
        int n = 0;
        for (auto& p : w.parts) n += p.take >= 0;
        auto x = w.st.slides.find(Id());
        if (x == w.st.slides.end() || x->second.takes.empty()) { Tell(L"Nothing is recorded on this slide."); return; }
        if (!g_autoTest && Msg(L"Delete all recordings of slide " + std::to_wstring(w.s + 1) + L"? They cannot be brought back.", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, w.h) != IDYES) return;
        w.play.Stop();
        w.st.RemoveSlide(Id());
        w.at = 0;
    } else {
        const Take* t = TakeOf(w.parts[w.at]);
        if (!t) { Tell(L"This part is not recorded."); return; }
        asked = t->kind == nar::OWN_VOICE;
        if (t->kind == nar::OWN_VOICE && !g_autoTest && Msg(L"Delete the recording of this part, " + Time(t->ms) + L"? It cannot be brought back.", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, w.h) != IDYES) return;
        w.play.Stop();
        w.st.Remove(Id(), w.parts[w.at].text);
    }
    if (!w.st.Save(err)) Msg(err, MB_ICONERROR, w.h);
    After(L"Deleted.", asked);
}
void LeaveOut() {
    Window& w = *g_w;
    const Take* t = TakeOf(w.parts[w.at]);
    bool out = t && t->kind == nar::LEFT_OUT, asked = t && t->kind == nar::OWN_VOICE;
    if (t && t->kind == nar::OWN_VOICE && !g_autoTest && Msg(L"This part has a recording, " + Time(t->ms) + L". Delete it and leave the part out?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, w.h) != IDYES) return;
    if (out) w.st.Remove(Id(), w.parts[w.at].text);
    else {
        if (w.st.slides[Id()].takes.empty()) w.st.slides[Id()].mode = ModeOf(w.st, w.s);
        Take x;
        x.kind = nar::LEFT_OUT;
        x.text = w.parts[w.at].text;
        w.st.Put(Id(), x);
    }
    std::wstring err;
    if (!w.st.Save(err)) Msg(err, MB_ICONERROR, w.h);
    After(out ? L"It will be said again." : L"This part will not be said.", asked);
}
void Voice() {
    Window& w = *g_w;
    std::vector<ToSay> part, slide, all, none;
    const Part& p = w.parts[w.at];
    if (!p.text.empty()) part.push_back({w.s, Id(), p.text});
    for (int s : Shown()) for (auto& x : PartsNow(w.st, s)) if (x.take < 0 && !x.text.empty()) { ToSay t{s, g_deck.SlideId(s), x.text}; all.push_back(t); if (s == w.s) slide.push_back(t); }
    std::vector<std::wstring> v = {L"This part", L"The parts of this slide that are not recorded, " + std::to_wstring(slide.size()), L"Everything that is not recorded, " + Many((int)all.size(), L"part", L"parts")};
    int k = Choose(w.h, L"Computer Voice", L"A voice of this computer reads the text into the video. Which voice, and how fast: Settings.", v);
    if (k < 0) return;
    auto& want = k == 0 ? part : k == 1 ? slide : all;
    if (want.empty()) { Tell(k == 0 ? L"There is no text to read." : L"Everything is recorded already."); return; }
    if (k == 0) if (const Take* t = TakeOf(p)) if (t->kind == nar::OWN_VOICE && !g_autoTest && Msg(L"This part has a recording in your voice. Delete it and use the computer voice?", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2, w.h) != IDYES) return;
    std::wstring err;
    int made = SayParts(w.h, w.st, want, none, err);
    std::wstring say = made ? L"The computer voice has read " + Many(made, L"part", L"parts") + L"." : L"";
    if (!err.empty()) say += (say.empty() ? L"" : L" ") + err;
    if (!none.empty()) { std::wstring n = NoVoice(none) + L" " + Many((int)none.size(), L"part is", L"parts are") + L" not read." + kMoreVoices; if (g_autoTest) say += n; else Msg(n, MB_ICONINFORMATION, w.h); }
    After(say, true);
}
void Settings() {
    Window& w = *g_w;
    Setup s;
    s.microphones = snd::Microphones();
    VoicesHere(w.h);
    if (g_autoTest) return;
    int mode = g_set.mode;
    if (DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NSET), w.h, SetupProc, (LPARAM)&s) != IDOK) return;
    if (mode != g_set.mode && !w.st.slides[Id()].takes.empty()) After(L"Slides that have recordings stay divided as they are.", true);
    else After(L"", true);
}
void End(bool edit, bool video) {
    Window& w = *g_w;
    if (w.recording) {                                // closed in the middle: what was said is kept
        w.rec.Finish();
        for (int i = 0; i < 40 && w.rec.Now() != snd::Recorder::DONE && w.rec.Now() != snd::Recorder::FAILED; ++i) Sleep(50);
        if (w.rec.Now() == snd::Recorder::DONE) Accept(true); else if (w.rec.Now() != snd::Recorder::FAILED) w.rec.Keep();
    }
    w.play.Stop();
    for (UINT_PTR t : {kGo, kPoll, kChain, kLate, kHush}) KillTimer(w.h, t);
    g_narrationEnd.slide = w.s;
    g_narrationEnd.edit = edit;
    g_narrationEnd.video = video;
    if (g_autoTest) DestroyWindow(w.h); else EndDialog(w.h, 0);
}
void Command(int id) {
    Window& w = *g_w;
    w.hushes = 0;
    if (w.recording) {
        if (id == IDC_NR_RECORD) { if (w.rec.Now() == snd::Recorder::OPENING) return; w.rec.Finish(); }
        else if (id == IDC_NR_PLAY) { bool on = w.rec.Now() != snd::Recorder::PAUSED; if (w.rec.Now() == snd::Recorder::OPENING) return; w.rec.Pause(on); if (on) Tell(L"Paused at " + Time(w.rec.Length()) + L". P goes on, Backspace takes back the last words, Space ends."); }
        else if (id == IDC_NR_BACK) { w.rec.Back(); w.backAt = GetTickCount64(); }
        else if (id == IDC_NR_NEXT) { if (w.whole && w.rec.Now() != snd::Recorder::OPENING) { w.chain = true; w.rec.Finish(); } }
        else if (id == IDC_NR_POINT) w.rec.Mark();
        else if (id == IDCANCEL) {
            w.recording = false;
            w.rec.Drop();
            Forget();
            State(L"");
            bool before = false;
            for (auto& t : w.st.slides[Id()].takes) before |= t.text == w.now.text;
            Tell(before ? L"Thrown away. The recording from before stays." : L"Thrown away. This part is not recorded.");
        }
        return;
    }
    bool going = w.chain;                             // any key in the moment between two slides ends the chain
    w.chain = false;
    KillTimer(w.h, kChain);
    GoNow();
    if (going && (id == IDC_NR_RECORD || id == IDCANCEL)) { Tell(L"Stopped. Space begins."); return; }
    switch (id) {
    case IDC_NR_RECORD: Begin(); return;
    case IDC_NR_PLAY: PlayPart(); break;
    case IDC_NR_PLAYALL: PlaySlide(); break;
    case IDC_NR_VOICE: w.play.Stop(); Voice(); break;
    case IDC_NR_SKIP: LeaveOut(); break;
    case IDC_NR_DELETE: Delete(false); break;
    case IDC_NR_DELALL: Delete(true); break;
    case IDC_NR_PREV: w.play.Stop(); NextSlide(-1); break;
    case IDC_NR_NEXT: w.play.Stop(); NextSlide(1); break;
    case IDC_NR_OPEN: { int s, at; w.play.Stop(); if (NextOpen(s, at, true)) TellAndGo(L"", s, at); else Tell(L"Everything is recorded."); break; }
    case IDC_NR_WHERE: Where(); break;
    case IDC_NR_BACK: GoOn(true); break;
    case IDC_NR_GOON: GoOn(false); break;
    case IDC_NR_ONEGO: w.play.Stop(); OneGo(); break;
    case IDC_NR_NOTES: End(true, false); return;
    case IDC_NR_SETTINGS: w.play.Stop(); Settings(); break;
    case IDC_NR_VIDEO: End(false, true); return;
    case IDC_NR_KEYS: if (g_autoTest) g_lastSpoken = kKeys; else ShowText(L"Keys for Recording", kKeys, w.h); break;
    case IDCANCEL:                                    // meant for the sound, which came to its end just before: not for the window
        if (w.play.Playing()) { w.play.Stop(); return; }
        if (GetTickCount64() - w.played < 1500) { w.played = 0; return; }
        End(false, false); return;
    default: return;
    }
    if (g_w && GetFocus() != Here() && !g_autoTest && IsWindowEnabled(w.h)) SetFocus(Here());
}
int CommandOf(WPARAM w) {                             // the keys, in the list and in the box
    bool shift = GetKeyState(VK_SHIFT) < 0, on = g_w->recording;
    if (GetKeyState(VK_CONTROL) < 0 && w >= 'A' && w <= 'Z' && w != 'W') return 0;
    switch (w) {
    case VK_SPACE: case VK_RETURN: return IDC_NR_RECORD;
    case VK_ESCAPE: return IDCANCEL;
    case 'P': case VK_PAUSE: return IDC_NR_PLAY;
    case VK_RIGHT: return on ? IDC_NR_POINT : 0;
    case VK_BACK: return IDC_NR_BACK;
    case 'S': return IDC_NR_PLAYALL;
    case 'C': return IDC_NR_VOICE;
    case 'X': return IDC_NR_SKIP;
    case 'E': return IDC_NR_NOTES;
    case 'T': return IDC_NR_SETTINGS;
    case 'V': return IDC_NR_VIDEO;
    case 'N': return on ? IDC_NR_POINT : IDC_NR_OPEN;
    case 'W': return IDC_NR_WHERE;
    case 'G': return IDC_NR_GOON;
    case 'B': return IDC_NR_ONEGO;
    case VK_DELETE: return shift ? IDC_NR_DELALL : IDC_NR_DELETE;
    case VK_NEXT: return IDC_NR_NEXT;
    case VK_PRIOR: return IDC_NR_PREV;
    case VK_F1: return IDC_NR_KEYS;
    }
    return 0;
}
LRESULT Wanted(LPARAM lp) {
    const MSG* q = (const MSG*)lp;
    bool own = q && (q->message == WM_KEYDOWN || q->message == WM_CHAR) && (q->wParam == VK_RETURN || q->wParam == VK_ESCAPE);
    return DLGC_WANTARROWS | DLGC_WANTCHARS | (g_w->recording ? DLGC_WANTALLKEYS : own ? DLGC_WANTMESSAGE : 0);
}
void HushSoon() { if (g_w->recording && g_w->rec.Now() != snd::Recorder::PAUSED && !g_autoTest) { g_w->hushes = 8; SetTimer(g_w->h, kHush, 30, nullptr); } }
// The box that a braille display reads. Its keys go on there without speech; the arrow keys are possible too, and hushed.
LRESULT CALLBACK BoxProc(HWND l, UINT m, WPARAM w, LPARAM lp) {
    if (!g_w) return CallWindowProcW(g_boxProc, l, m, w, lp);
    bool on = g_w->recording;
    if (m == WM_GETDLGCODE) return Wanted(lp);
    if (m == WM_CONTEXTMENU) return 0;                // it has the menu of the window (ListMenus), not the one of Windows for text
    if (m == WM_CHAR && w != 1 && w != 3) return 0;   // Ctrl+A and Ctrl+C
    if (m == WM_SYSCHAR && on) return 0;
    if (on && (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || m == WM_MOUSEWHEEL)) return 0;
    if (m == WM_SYSKEYDOWN && on && w != VK_F4 && w != VK_TAB) return 0;
    if (m == WM_KEYDOWN && w != VK_CONTROL && w != VK_SHIFT) {
        bool again = lp & (1 << 30);
        if (int id = CommandOf(w)) { if (!again || id == IDC_NR_NEXT || id == IDC_NR_PREV) Command(id); if (g_w && (id == IDC_NR_POINT || (!on && id == IDC_NR_RECORD))) HushSoon(); return 0; }
        if (on && w != VK_UP && w != VK_DOWN) return 0;
        if (g_w->goS >= 0) GoNow();
        if (!on) g_w->play.Stop();
        LRESULT r = CallWindowProcW(g_boxProc, l, m, w, lp);
        HushSoon();
        return r;
    }
    return CallWindowProcW(g_boxProc, l, m, w, lp);
}
LRESULT CALLBACK ListProc(HWND l, UINT m, WPARAM w, LPARAM lp) {
    if (!g_w) return CallWindowProcW(g_listProc, l, m, w, lp);
    if (m == WM_GETDLGCODE) return Wanted(lp);
    if (m == WM_SETFOCUS && !g_autoTest) { g_asleep = true; return 0; }
    if (m == WM_KILLFOCUS && g_asleep) { g_asleep = false; return 0; }
    if ((m == WM_KEYDOWN && w != VK_CONTROL && w != VK_SHIFT) || m == WM_LBUTTONDOWN || m == WM_MOUSEWHEEL) { if (!g_w->recording) Wake(); }
    if (m == WM_CHAR || (m == WM_SYSCHAR && g_w->recording)) return 0;
    if (g_w->recording && (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || m == WM_MOUSEWHEEL)) return 0;
    if (m == WM_SYSKEYDOWN && g_w->recording && w != VK_F4 && w != VK_TAB) return 0;
    if (m == WM_KEYDOWN) {
        bool again = lp & (1 << 30);
        if (w == VK_CONTROL || w == VK_SHIFT) return CallWindowProcW(g_listProc, l, m, w, lp);
        int id = CommandOf(w);
        if (id) { if (!again || id == IDC_NR_NEXT || id == IDC_NR_PREV) Command(id); return 0; }
        if (g_w->recording || (w >= '0' && w <= 'Z')) return 0;
        if (g_w->goS >= 0) GoNow();
        g_w->play.Stop();
    }
    return CallWindowProcW(g_listProc, l, m, w, lp);
}
INT_PTR CALLBACK RecordProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_INITDIALOG) {
        g_w = (Window*)l;
        g_w->h = h;
        g_w->list = GetDlgItem(h, IDC_NR_LIST);
        g_w->box = GetDlgItem(h, IDC_NR_TEXT);
        g_boxProc = (WNDPROC)SetWindowLongPtrW(g_w->box, GWLP_WNDPROC, (LONG_PTR)BoxProc);
        g_listProc = (WNDPROC)SetWindowLongPtrW(g_w->list, GWLP_WNDPROC, (LONG_PTR)ListProc);
        Fill();
        for (size_t i = 0; i < g_w->parts.size(); ++i) if (g_w->parts[i].take < 0 && Counts(g_w->parts[i])) { g_w->at = (int)i; break; }
        SendMessageW(g_w->list, LB_SETCURSEL, g_w->at, 0);
        SetTimer(h, kPoll, 60, nullptr);
        SetFocus(Here());
        return FALSE;
    }
    if (!g_w) return FALSE;
    switch (m) {
    case kAskMenu: SetWindowLongPtrW(h, DWLP_MSGRESULT, g_w->recording ? 1 : (HWND)w == g_w->box ? 2 : 0); return TRUE;  // no menu while recording
    case WM_TIMER: if (w == kPoll) Poll(); else if (w == kGo) GoNow(); else if (w == kLate) { KillTimer(h, kLate); if (!g_w->recording && !g_w->late.empty()) SendSpeech(g_w->late, g_w->lateCut); g_w->late.clear(); }
        else if (w == kChain) { KillTimer(h, kChain); if (g_w->chain && !g_w->recording) Begin(); }
        else if (w == kHush) { if (--g_w->hushes < 0 || !g_w->recording || g_w->rec.Now() == snd::Recorder::PAUSED) KillTimer(h, kHush); else HushSpeech(); }
        return TRUE;
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) { if (g_w->recording && (g_w->rec.Now() == snd::Recorder::RECORDING || g_w->rec.Now() == snd::Recorder::BACK)) { g_w->rec.Pause(true); g_w->away = true; } }
        else if (g_w->away && g_w->recording) { g_w->away = false; SetFocus(Here()); SendSpeech(L"The recording was paused while you were in another window. P goes on, Space ends.", false); return TRUE; }
        return FALSE;
    case WM_COMMAND:
        if (LOWORD(w) == IDC_NR_LIST) { if (HIWORD(w) == LBN_SELCHANGE) { int i = (int)SendMessageW(g_w->list, LB_GETCURSEL, 0, 0); if (i >= 0) g_w->at = i; g_w->played = 0; } else if (HIWORD(w) == LBN_DBLCLK) Command(IDC_NR_PLAY); return TRUE; }
        if (LOWORD(w) == IDOK) return TRUE;
        Command(LOWORD(w));
        return TRUE;
    case WM_CLOSE: if (g_w->recording) End(false, false); else Command(IDCANCEL); return TRUE;
    case WM_DESTROY: if (g_autoTest) g_w = nullptr; return FALSE;
    }
    return FALSE;
}
bool Ready(HWND owner, nar::Store& st) {
    ReadSettings();
    if (Shown().empty()) { Msg(L"All slides are hidden.", MB_ICONINFORMATION, owner); return false; }
    if (st.Open(g_deck.path)) return true;
    Msg(L"The list of the recordings in " + st.folder + L" cannot be read just now. Another program may hold it. Try again in a moment.", MB_ICONEXCLAMATION, owner);
    return false;
}
}  // namespace
NarrationEnd RecordNarration(HWND owner, int slide) {
    Window w;
    g_narrationEnd = NarrationEnd();
    g_narrationEnd.slide = slide;
    if (!Ready(owner, w.st)) return g_narrationEnd;
    w.s = slide;
    if (g_deck.Hidden(slide)) { auto v = Shown(); w.s = v[0]; for (int s : v) if (s >= slide) { w.s = s; break; } }
    static bool told;
    std::wstring say = w.st.saved ? L"A recording that was going on when the program ended was kept. " : L"";
    if (!told) say += L"Space records what was read, and Space again ends. F1 tells all keys, also for reading on a braille display.";
    told = true;
    struct Late { static VOID CALLBACK Say(HWND h, UINT, UINT_PTR id, DWORD) { KillTimer(h, id); if (!g_late.empty() && !(g_w && g_w->recording)) SendSpeech(g_late, false); g_late.clear(); } };
    g_late = say;
    if (!say.empty()) SetTimer(owner, 0x4E52, 900, Late::Say);
    DialogBoxParamW(g_inst, MAKEINTRESOURCEW(IDD_NARR), owner, RecordProc, (LPARAM)&w);
    g_w = nullptr;
    KillTimer(owner, 0x4E52);
    return g_narrationEnd;
}
static std::unique_ptr<Window> g_testWindow;
HWND OpenNarrationForTest(int slide) {
    g_testWindow.reset(new Window);
    if (!Ready(g_slideWin, g_testWindow->st)) return nullptr;
    g_testWindow->s = slide;
    g_narrationEnd = NarrationEnd();
    CreateDialogParamW(g_inst, MAKEINTRESOURCEW(IDD_NARR), g_slideWin, RecordProc, (LPARAM)g_testWindow.get());
    return g_w ? g_w->list : nullptr;
}
void CloseNarrationForTest() { if (g_w) End(false, false); g_w = nullptr; g_testWindow.reset(); }
nar::Store* NarrationStore() { return g_testWindow ? &g_testWindow->st : nullptr; }

// ---------------------------------------------------------------- the video
namespace {
const int kLead = 400, kTail = 700;                   // the slide stands still a moment before the first and after the last word
struct Scene { int slide = 0; long id = 0; std::vector<Part> parts; int points = 0, length = 0; };
struct Film {
    pp::Deck deck;
    nar::Store st;
    std::vector<Scene> scenes;
    std::wstring path;
    int height = 1080, silent = 5000;
    VideoResult out;
};
void Shoot(Film& f, Work& w) {
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);  // the computer does not go to sleep meanwhile
    struct Awake { ~Awake() { SetThreadExecutionState(ES_CONTINUOUS); } } awake;
    const size_t kPiece = snd::kRate / vid::kFps;
    int total = 0;
    for (auto& s : f.scenes) total += s.length;
    w.all = std::max(1, total / 100);
    double sw, sh;
    f.deck.Size(sw, sh);
    int wide, high;
    vid::SizeFor(sw / sh, f.height, wide, high);
    std::wstring tmp = f.path + L".part.mp4";
    for (int i = 2; i < 9; ++i) {                     // one that was left there, and may still be held
        HANDLE t = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (t != INVALID_HANDLE_VALUE) { CloseHandle(t); break; }
        tmp = f.path + L".part" + std::to_wstring(i) + L".mp4";
    }
    long long tenths = 0;
    {
        vid::Writer v;
        if (!v.Open(tmp, wide, high, w.err)) return;
        pp::g_smoothText = true;
        for (auto& s : f.scenes) {
            nar::Sound sound = nar::SoundOf(f.st, s.id, s.parts, s.points);
            if (!sound.ok) { w.err = L"A recording of slide " + std::to_wstring(s.slide + 1) + L" cannot be read. No video was made."; return; }
            bool silent = sound.pcm.empty();
            std::vector<pp::Unseen> steps = f.deck.Steps(s.slide);
            if (silent) { sound.pcm.assign(snd::Samples(f.silent), 0); for (size_t i = 0; i < sound.points.size(); ++i) sound.points[i] = (int)(f.silent * i / sound.points.size()); }
            size_t lead = silent ? 0 : snd::Samples(kLead), all = lead + sound.pcm.size() + (silent ? 0 : snd::Samples(kTail));
            all = (all + kPiece - 1) / kPiece * kPiece;
            sound.pcm.insert(sound.pcm.begin(), lead, 0);
            sound.pcm.resize(all, 0);
            vid::Picture pic;
            int seen = -1;
            for (size_t at = 0; at < all; at += kPiece) {
                if (w.stop) return;
                int ms = snd::Ms(at), n = 0;
                for (int p : sound.points) if (p + snd::Ms(lead) <= ms + 50) ++n;
                n = std::max(n, seen);
                if (n != seen) {
                    seen = n;
                    pp::Unseen hide;                  // what has not appeared yet
                    for (size_t i = (size_t)n + 1; i < steps.size(); ++i) { hide.objs.insert(steps[i].objs.begin(), steps[i].objs.end()); for (auto& q : steps[i].paras) hide.paras[q.first].insert(q.second.begin(), q.second.end()); }
                    pic = vid::Draw(wide, high, [&](HDC dc, const RECT& r) { pp::DrawSlide(dc, r, f.deck, s.slide, -1, &hide); });
                    if (pic.nv12.empty()) { w.err = L"There is not enough memory for the pictures."; return; }
                }
                if (!v.Put(pic, sound.pcm.data() + at, w.err)) return;
                ++tenths;
                w.done = std::min((int)w.all, (int)tenths);
            }
        }
        if (w.stop || !v.Close(w.err)) return;
    }
    vid::Info i;
    double sec = tenths / (double)vid::kFps;
    bool whole = vid::Look(tmp, i) && i.picture && i.sound && std::fabs(i.pictureSeconds - sec) < 0.6 && std::fabs(i.soundSeconds - sec) < 0.6;
    if (!whole) { DeleteFileW(tmp.c_str()); w.err = L"The finished video was checked and is not whole" + std::wstring(!i.picture ? L": it has no picture" : !i.sound ? L": it has no sound" : L": its length is wrong") + L". It was not kept. Your recordings are kept; try again."; return; }
    for (int k = 0; !MoveFileExW(tmp.c_str(), f.path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH); ++k) {
        if (k >= 10) { w.err = L"The video is finished, but " + NameOf(f.path) + L" is in use by another program, for example a player. It lies beside it as " + NameOf(tmp) + L"."; return; }
        Sleep(200);
    }
    f.out.ok = true;
    f.out.seconds = sec;
    f.out.slides = (int)f.scenes.size();
    f.out.bytes = i.bytes;
}
std::shared_ptr<Film> FilmOf(const nar::Store& st, bool onlySaid, int silent) {
    auto f = std::make_shared<Film>();
    f->deck = g_deck;
    f->st = st;
    f->silent = silent;
    for (int s : Shown()) {
        Scene x;
        x.slide = s;
        x.id = g_deck.SlideId(s);
        x.parts = PartsNow(st, s);
        x.points = Points(s);
        x.length = nar::LengthOf(st, x.id, x.parts);
        if (!x.length && onlySaid) continue;
        x.length = x.length ? x.length + kLead + kTail : silent;
        f->scenes.push_back(x);
    }
    return f;
}
bool AskName(HWND owner, std::wstring& path, int& height) {
    wchar_t buf[MAX_PATH * 4] = L"";
    std::wstring base = g_deck.path;
    size_t dot = base.find_last_of(L'.');
    if (dot != std::wstring::npos && dot > base.find_last_of(L"\\/") + 1) base.resize(dot);
    wcsncpy(buf, base.c_str(), MAX_PATH * 4 - 1);
    static DWORD kind = 1;
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = owner;
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 4;
    o.lpstrTitle = L"Save the Video As";
    o.lpstrFilter = L"MP4 Video, full HD (*.mp4)\0*.mp4\0MP4 Video, smaller file (*.mp4)\0*.mp4\0";
    o.nFilterIndex = kind;
    o.lpstrDefExt = L"mp4";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;
    if (!FileDialog(&o, true)) return false;
    path = buf;
    if (path.size() < 4 || _wcsicmp(path.c_str() + path.size() - 4, L".mp4") != 0) path += L".mp4";
    kind = o.nFilterIndex;
    height = kind == 2 ? 720 : 1080;
    return true;
}
}  // namespace

std::wstring MakeVideo(HWND owner) {
    nar::Store st;
    if (!Ready(owner, st)) return L"";
    bool onlySaid = false;
    for (;;) {
        std::vector<ToSay> open, none;
        std::vector<int> empty, half;
        bool any = false;
        for (int s : Shown()) {
            auto v = PartsNow(st, s);
            int n = 0, has = 0;
            for (auto& p : v) { if (p.take >= 0) ++has; else if (!p.text.empty()) { ++n; open.push_back({s, g_deck.SlideId(s), p.text}); } }
            any |= has > 0;
            if (n && has) half.push_back(s); else if (n) empty.push_back(s);
        }
        if (open.empty()) break;
        auto& voices = VoicesHere(owner);
        for (auto& o : open) if (snd::VoiceFor(voices, snd::LangOf(o.text), g_set.voice) < 0) none.push_back(o);
        std::wstring t = !any ? L"Nothing is recorded yet." : empty.empty() ? L"" : L"Without a recording: " + SlideNumbers(empty) + L".";
        if (!half.empty()) t += (t.empty() ? L"" : L" ") + std::wstring(L"Not recorded to the end: ") + SlideNumbers(half) + L".";
        if (!none.empty()) t += L" " + NoVoice(none);
        std::vector<std::wstring> v;
        std::vector<int> what;
        v.push_back(any ? L"Go back and record them" : L"Record with my own voice");
        what.push_back(0);
        if (none.size() < open.size()) { v.push_back(none.empty() ? L"Let the computer voice read what is not recorded" : L"Let the computer voice read what it can, and show the rest without a voice"); what.push_back(1); }
        if (any && !empty.empty()) { v.push_back(L"Leave the slides without a recording out of the video"); what.push_back(3); }
        v.push_back(!any ? L"A video without any voice, 5 seconds for each slide" : L"Go on; slides without a recording are shown for 5 seconds");
        what.push_back(2);
        int k = Choose(owner, L"Make a Video", t, v);
        if (k < 0) return L"";
        if (what[k] == 0) return L"\x1" + std::to_wstring(open[0].slide);   // the caller opens the window for recording there
        if (what[k] == 3) { onlySaid = true; break; }
        if (what[k] == 2) break;
        std::wstring err;
        none.clear();
        SayParts(owner, st, open, none, err);
        if (!err.empty()) return err;
        break;
    }
    std::wstring path;
    int height = 1080;
    if (g_autoTest) { if (!TestInput(path)) return L""; height = 360; }
    else if (!AskName(owner, path, height)) return L"";
    auto film = FilmOf(st, onlySaid, 5000);
    film->path = path;
    film->height = height;
    if (film->scenes.empty()) return L"There is no slide to show.";
    SendSpeech(L"Making the video.", true);
    auto w = std::make_shared<Work>();
    bool ok = RunWork(owner, L"Making the Video", w, [film](Work& w) { Shoot(*film, w); });
    if (!ok && w->err.empty()) return w->over ? L"Stopped. No video was made. Your recordings are kept." : L"Stopped. The part of Windows that makes the video did not answer. Your recordings are kept.";
    if (!film->out.ok) { Msg(w->err, MB_ICONEXCLAMATION, owner); return g_autoTest ? w->err : L""; }
    const VideoResult& r = film->out;
    std::wstring say = L"The video is ready: " + NameOf(path) + L", " + Time(r.seconds * 1000) + L", " + Many(r.slides, L"slide", L"slides") + L", " + (r.bytes < 1000000 ? std::wstring(L"less than 1 megabyte") : Many((int)((r.bytes + 500000) / 1000000), L"megabyte", L"megabytes")) + L". Picture, sound and length were checked.";
    int hidden = g_deck.Count() - (int)Shown().size();
    if (hidden) say += L" " + Many(hidden, L"hidden slide is", L"hidden slides are") + L" not in it.";
    if (g_autoTest) return say;
    if (Msg(say + L"\nPlay it now?", MB_YESNO | MB_ICONINFORMATION, owner) == IDYES) ShellExecuteW(owner, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return L"";
}
VideoResult VideoForTest(const std::wstring& path, int height, int silentMs) {
    nar::Store st;
    ReadSettings();
    st.Open(g_deck.path);
    auto film = FilmOf(st, false, silentMs);
    film->path = path;
    film->height = height;
    auto w = std::make_shared<Work>();
    RunWork(g_slideWin, L"", w, [film](Work& w) { Shoot(*film, w); });
    film->out.err = w->err;
    return film->out;
}
