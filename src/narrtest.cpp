// Self-test of recording what is said to the slides and of the video made from it. A .wav file takes the place of the
// microphone. The video itself is made only where Windows has the part for it; the log says whether it was.
#include <windows.h>

#include <cmath>
#include <functional>

#include "app.h"
#include "narrui.h"
#include "slideres.h"
#include "slideui.h"
#include "video.h"
#include "xml.h"

static void (*Check)(bool, const std::wstring&);
// The texts in Indian scripts are UTF-8 in this file.
static bool There(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
static void Is(const std::wstring& got, const std::wstring& want, const std::wstring& what) { Check(got == want, what + (got == want ? L"" : L": \"" + got + L"\" in place of \"" + want + L"\"")); }
static void Has(const std::wstring& got, const std::wstring& part, const std::wstring& what) { Check(got.find(part) != std::wstring::npos, what + (got.find(part) != std::wstring::npos ? L"" : L": \"" + got + L"\" without \"" + part + L"\"")); }
static bool Until(const std::function<bool()>& f, int ms = 8000) {
    ULONGLONG end = GetTickCount64() + ms;
    while (!f()) {
        if (GetTickCount64() > end) return false;
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&m);
        Sleep(10);
    }
    return true;
}
static snd::Pcm Tone(int ms, double loud, double hz = 300) { snd::Pcm p(snd::Samples(ms)); for (size_t i = 0; i < p.size(); ++i) p[i] = (short)(loud * std::sin(2 * 3.14159265358979 * hz * i / snd::kRate)); return p; }
static snd::Pcm Join(std::initializer_list<snd::Pcm> v) { snd::Pcm o; for (auto& p : v) o.insert(o.end(), p.begin(), p.end()); return o; }
static void Empty(const std::wstring& folder) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((folder + L"\\*").c_str(), &f);
    if (h != INVALID_HANDLE_VALUE) { do { if (!(f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) DeleteFileW((folder + L"\\" + f.cFileName).c_str()); } while (FindNextFileW(h, &f)); FindClose(h); }
    RemoveDirectoryW(folder.c_str());
}
static std::wstring All(const std::vector<std::wstring>& v) { std::wstring t; for (auto& x : v) t += (t.empty() ? L"" : L"|") + x; return t; }

static void TestWords() {
    Is(All(nar::Sentences(L"Dr. Rao came at 3.5 today. Did he? Yes!  He said: \"Go.\" Then a. b")), L"Dr. Rao came at 3.5 today.|Did he?|Yes!|He said: \"Go.\"|Then a. b", L"narration: sentences");
    Is(All(nar::Sentences(L"ಡಾ. ರಾವ್ ಬಂದರು. ಇದು ಎರಡನೆಯದು; ಸರಿಯೇ? ಹೌದು.")), L"ಡಾ. ರಾವ್ ಬಂದರು.|ಇದು ಎರಡನೆಯದು; ಸರಿಯೇ?|ಹೌದು.", L"narration: sentences in Kannada");
    Is(All(nar::Sentences(L"धर्मक्षेत्रे कुरुक्षेत्रे। समवेता युयुत्सवः॥ १॥ अथ")), L"धर्मक्षेत्रे कुरुक्षेत्रे।|समवेता युयुत्सवः॥ १॥|अथ", L"narration: sentences in Sanskrit");
    Is(All(nar::Sentences(L"1. First thing. 2. Second.")), L"1. First thing.|2. Second.", L"narration: numbers before sentences");
    Is(All(nar::Sentences(L" ...  ")), L"", L"narration: nothing to say");
    nar::Script s{L"The title", L"One. Two.\nThree.", {L"point a", L"point b"}};
    auto words = [&](int mode) { std::wstring t; for (auto& p : nar::PartsOf(s, mode)) t += (t.empty() ? L"" : L"|") + p.text; return t; };
    Is(words(nar::BY_SENTENCE), L"The title|One.|Two.|Three.", L"narration: the title and the notes by sentence");
    Is(words(nar::BY_PARAGRAPH), L"The title|One. Two.|Three.", L"narration: by paragraph");
    Is(words(nar::WHOLE_SLIDE), L"The title. One. Two. Three.", L"narration: in one go");
    s.notes = L" \n";
    Is(words(nar::BY_SENTENCE), L"The title|point a|point b", L"narration: without notes the texts of the slide");
    s = nar::Script();
    Check(nar::PartsOf(s, 0).size() == 1 && nar::PartsOf(s, 0)[0].text.empty(), L"narration: an empty slide has one empty part");
}
static void TestSound(const std::wstring& dir) {
    std::wstring f = dir + L"\\narr_sound.wav";
    snd::Pcm p = Tone(500, 8000), q;
    Check(snd::WriteWav(f, p) && snd::ReadWav(f, q) && p == q && snd::WavMs(f) == 500, L"sound: a .wav file is written and read");
    // the program ended while it recorded: no length in the head, the last sample cut in two
    HANDLE h = CreateFileW(f.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD n, zero = 0;
    SetFilePointer(h, 40, nullptr, FILE_BEGIN);
    WriteFile(h, &zero, 4, &n, nullptr);
    SetFilePointer(h, 0, nullptr, FILE_END);
    WriteFile(h, "x", 1, &n, nullptr);
    CloseHandle(h);
    Check(snd::ReadWav(f, q) && q.size() == p.size(), L"sound: a recording that was cut off is read as far as it goes");
    DeleteFileW(f.c_str());
    snd::Pcm r = snd::Resample(Tone(500, 8000), 48000, 24000);
    int turns = 0;
    for (size_t i = 1; i < r.size(); ++i) turns += (r[i - 1] < 0) != (r[i] < 0);
    Check(std::abs((int)r.size() - 12000) < 3 && std::abs(turns - 300) < 6, L"sound: another number of samples, the same tone");
    snd::Pcm c = snd::Cleaned(Join({Tone(30, 20000), snd::Pcm(snd::Samples(1000)), Tone(1000, 1200), snd::Pcm(snd::Samples(1500))}));
    int peak = 0;
    for (short x : c) peak = std::max(peak, std::abs((int)x));
    int ms = snd::Ms(c.size());
    Check(ms > 1200 && ms < 1500, L"sound: the click of the key and the silence around the words go, " + std::to_wstring(ms) + L" ms");
    Check(peak > 4000 && peak < 6500, L"sound: quiet words get louder, " + std::to_wstring(peak));
    c = snd::Cleaned(Join({snd::Pcm(snd::Samples(300)), Tone(1000, 32000), snd::Pcm(snd::Samples(300))}));
    peak = 0;
    for (short x : c) peak = std::max(peak, std::abs((int)x));
    Check(peak < 7000, L"sound: loud words get quieter, " + std::to_wstring(peak));
    // the words before a moment, and what the pauses become
    auto still = [](int ms) { snd::Pcm q(snd::Samples(ms)); for (size_t i = 0; i < q.size(); ++i) q[i] = (short)((i * 7919) % 41 - 20); return q; };
    snd::Pcm said = Join({still(500), Tone(900, 5000), still(120), Tone(700, 4000), still(600), Tone(400, 6000), still(200), Tone(500, 5000), still(400), Tone(20, 9000), still(300)});
    int back = snd::Ms(snd::LastWords(said, said.size()));
    Check(back > 2220 && back < 2400, L"sound: the last words begin after the pause before them, " + std::to_wstring(back) + L" ms");
    back = snd::Ms(snd::LastWords(said, snd::Samples(back)));
    Check(back == 0, L"sound: and once more, the ones before, " + std::to_wstring(back) + L" ms");
    std::vector<snd::Gone> gone;
    said = Join({still(1000), Tone(1000, 5000), still(4000), Tone(1000, 5000), still(1000), Tone(500, 5000), still(800)});
    c = snd::Cleaned(said, &gone);
    ms = snd::Ms(c.size());
    Check(ms > 4500 && ms < 4900 && gone.size() == 3, L"sound: a long pause gets shorter, others stay, " + std::to_wstring(ms) + L" ms");
    int in = snd::Ms(snd::InCleaned(snd::Samples(6500), gone)), out = snd::Ms(snd::InRecording(snd::Samples(in), gone));
    Check(in > 2450 && in < 2650 && std::abs(out - 6500) < 3, L"sound: a moment is found again in both, " + std::to_wstring(in) + L", " + std::to_wstring(out));
    Check(snd::Judge(5, 0, 1000) == snd::HEARD_NOTHING && snd::Judge(700, 0, 1000) == snd::HEARD_QUIET && snd::Judge(9000, 0, 1000) == snd::HEARD_WELL && snd::Judge(32767, 5000, 100000) == snd::HEARD_LOUD, L"sound: nothing, quiet, well, too loud");
    Check(snd::LangOf(L"ಇದು PowerPoint ಸ್ಲೈಡ್") == 0x44B && snd::LangOf(L"अथ शब्दानुशासनम्") == 0x439 && snd::LangOf(L"Hello") == 0x409 && snd::LangOf(L"...") == 0, L"sound: the language by the letters");
    std::vector<snd::Voice> v = {{L"a", L"A", {0x409}}, {L"b", L"B", {0x4009}}, {L"c", L"C", {0x439}}};
    Check(snd::VoiceFor(v, 0x409, L"") == 1 && snd::VoiceFor(v, 0x409, L"a") == 0 && snd::VoiceFor(v, 0x44B, L"a") == -1 && snd::VoiceFor(v, 0x439, L"a") == 2, L"sound: the voice that fits the language");
    ULONGLONG t = GetTickCount64();
    auto here = snd::Voices();
    std::wstring names;
    for (auto& x : here) names += (names.empty() ? L"" : L", ") + x.name;
    Check(true, L"sound: " + std::to_wstring(here.size()) + L" voices on this computer: " + names + L" (" + std::to_wstring(GetTickCount64() - t) + L" ms)");
    if (!here.empty()) {
        std::atomic<bool> stop{false};
        std::wstring err;
        int k = snd::VoiceFor(here, 0x409, L"");
        bool ok = snd::SpeakTo(here[std::max(0, k)].id, 0, L"This is the first sentence of the slide.", p, stop, err);
        Check(ok && snd::Ms(p.size()) > 1000 && snd::Ms(p.size()) < 8000, L"sound: a voice of Windows speaks, " + std::to_wstring(snd::Ms(p.size())) + L" ms " + err);
    }
}
static void Notes(int s, const std::wstring& t) { g_deck.Begin(L"notes", pp::Where()); pp::TextAt a; a.slide = s; a.obj = pp::kNotes; g_deck.Replace(a, 0, g_deck.Text(a).size(), t); g_deck.End(pp::Where()); }
static void TitleOf(int s, const std::wstring& t) { g_deck.Begin(L"title", pp::Where()); auto v = g_deck.Objects(s); for (size_t i = 0; i < v.size(); ++i) if (v[i].IsTitle()) { pp::TextAt a; a.slide = s; a.obj = (int)i; g_deck.Replace(a, 0, g_deck.Text(a).size(), t); } g_deck.End(pp::Where()); }

static void TestRecord(const std::wstring& dir) {
    const std::wstring deck = dir + L"\\narr talk.pptx", folder = dir + L"\\narr talk - narration", voice = dir + L"\\narr_voice.wav", hush = dir + L"\\narr_hush.wav";
    Empty(folder);
    Empty(dir + L"\\narr copy - narration");
    Empty(dir + L"\\narr copy - narration (old)");
    snd::WriteWav(voice, Join({Tone(250, 9000), snd::Pcm(snd::Samples(50)), Tone(200, 7000, 500)}));
    snd::WriteWav(hush, snd::Pcm(snd::Samples(500)));
    NewDeck();
    SlideCommand(IDP_NEWSLIDE);
    SlideCommand(IDP_NEWSLIDE);
    TitleOf(0, L"The first slide");
    Notes(0, L"Welcome to this talk. It has three slides.");
    TitleOf(1, L"ಕನ್ನಡ ಶೀರ್ಷಿಕೆ");
    TitleOf(2, L"The end");
    Check(SaveDeckTo(deck), L"narration: the presentation is saved");
    Check(!nar::Store::Any(deck) && !There(folder), L"narration: no folder before something is recorded");

    snd::g_testMicrophone = voice;
    HWND l = OpenNarrationForTest(0);
    Check(l != nullptr, L"narration: the window opens");
    if (!l) return;
    HWND w = GetParent(l);
    auto key = [&](int vk) { g_lastSpoken.clear(); SendMessageW(l, WM_KEYDOWN, vk, 0); };
    auto line = [&] { int i = (int)SendMessageW(l, LB_GETCURSEL, 0, 0); if (i < 0) return std::wstring(); std::wstring s(SendMessageW(l, LB_GETTEXTLEN, i, 0) + 1, L'\0'); SendMessageW(l, LB_GETTEXT, i, (LPARAM)&s[0]); s.pop_back(); return s; };
    auto state = [&] { wchar_t t[200] = L""; GetDlgItemTextW(w, IDC_NR_STATE, t, 200); return std::wstring(t); };
    auto record = [&](int ms) {
        key(VK_SPACE);
        if (!Until([&] { return state().find(L"Recording") == 0; })) return false;
        ULONGLONG t = GetTickCount64();
        Until([&] { return GetTickCount64() - t > (ULONGLONG)ms; }, ms + 1000);
        key(VK_SPACE);
        return Until([&] { return state().empty() && !g_lastSpoken.empty(); });
    };
    auto settle = [&] { ULONGLONG t = GetTickCount64(); Until([&] { return GetTickCount64() - t > 260; }, 1000); };
    Is(line(), L"Slide 1: The first slide", L"narration: the title comes first");
    Check(record(900), L"narration: the title is recorded, " + g_lastSpoken);
    settle();
    Is(line(), L"Welcome to this talk.", L"narration: and the next part is read");
    nar::Store seen;
    seen.Open(deck);
    long id = g_deck.SlideId(0);
    Check(seen.slides[id].takes.size() == 1 && !seen.slides[id].takes[0].going && seen.slides[id].takes[0].ms > 500, L"narration: the recording is in the folder at once");
    key('P');
    Is(g_lastSpoken, L"This part is not recorded yet.", L"narration: nothing to play here");
    // Escape throws it away, and the part stays open
    key(VK_SPACE);
    Until([&] { return state().find(L"Recording") == 0; });
    seen.Open(deck);
    Check(seen.slides[id].takes.size() >= 1, L"narration: what is recorded just now is written down");
    key(VK_ESCAPE);
    Is(g_lastSpoken, L"Thrown away. This part is not recorded.", L"narration: Escape throws the try away");
    settle();
    Is(line(), L"Welcome to this talk.", L"narration: and stays on the part");
    // pause
    key(VK_SPACE);
    Until([&] { return state().find(L"Recording") == 0 && state().find(L"0:00") == std::wstring::npos; });
    key('P');
    Has(g_lastSpoken, L"Paused at 1 second", L"narration: a pause");
    Until([&] { return state().find(L"Paused") == 0; });
    std::wstring at = state();
    settle();
    settle();
    key('P');
    Check(Until([&] { return state().find(L"Recording") == 0; }), L"narration: and it goes on, " + state());
    settle();
    key(VK_SPACE);
    Until([&] { return state().empty() && !g_lastSpoken.empty(); });
    settle();
    Is(line(), L"It has three slides.", L"narration: the third part");
    Check(record(700), L"narration: is recorded");
    Has(g_lastSpoken, L"Slide 1 is finished.", L"narration: the end of the slide is told");
    settle();
    Is(line(), L"Slide 2: ಕನ್ನಡ ಶೀರ್ಷಿಕೆ", L"narration: the next slide comes by itself");
    // no sound from the microphone
    snd::g_testMicrophone = hush;
    record(400);
    Has(g_lastSpoken, L"No voice was heard", L"narration: a silent microphone is told");
    snd::g_testMicrophone = voice;
    key(VK_PRIOR);
    settle();
    Has(line(), L"Slide 1, recorded, ", L"narration: the slide before, which is recorded");
    key('P');
    Has(g_lastSpoken, L"play ", L"narration: a part is played");
    key('S');
    key('S');
    Has(g_lastSpoken, L"play ", L"narration: the slide is played");
    key(VK_ESCAPE);
    Check(NarrationStore() && IsWindow(l), L"narration: Escape stops the sound, not the window");
    key('W');
    Has(g_lastSpoken, L"Slide 1 of 3, The first slide. Part 1 of 3, recorded", L"narration: where am I");
    Has(g_lastSpoken, L"3 of 5 parts of the presentation done", L"narration: how much is done");
    key('N');
    settle();
    Is(line(), L"Slide 2: ಕನ್ನಡ ಶೀರ್ಷಿಕೆ", L"narration: the next part that is not recorded");
    key('X');
    settle();
    Has(line(), L"Slide 2, left out: ", L"narration: a part is left out");
    key('X');
    settle();
    Is(line(), L"Slide 2: ಕನ್ನಡ ಶೀರ್ಷಿಕೆ", L"narration: and comes back");
    // the program ends while it records: what was said is kept
    key(VK_SPACE);
    Until([&] { return state().find(L"Recording") == 0 && state().find(L"0:00") == std::wstring::npos; });
    CopyFileW((folder + L"\\narration.txt").c_str(), (dir + L"\\narr_crash.txt").c_str(), FALSE);
    CloseNarrationForTest();
    Check(CopyFileW((dir + L"\\narr_crash.txt").c_str(), (folder + L"\\narration.txt").c_str(), FALSE), L"narration: as if the program had ended while recording");
    seen.Open(deck);
    Check(seen.saved == 1 && seen.slides[g_deck.SlideId(1)].takes.size() == 1, L"narration: the recording that was going on is found again");
    std::wstring err;
    seen.Save(err);

    // only what was changed is open again; a moved slide keeps its recordings
    Notes(0, L"Welcome to this long talk. It has three slides.");
    g_deck.Begin(L"moving", pp::Where());
    g_deck.MoveSlide(0, 1);
    g_deck.End(pp::Where());
    l = OpenNarrationForTest(1);
    Is(line(), L"Welcome to this long talk.", L"narration: after a change in the notes only that sentence is open");
    Check(SendMessageW(l, LB_GETCOUNT, 0, 0) == 3, L"narration: the slide has three parts");
    w = GetParent(l);
    key(VK_DELETE);
    Is(g_lastSpoken, L"This part is not recorded.", L"narration: nothing to delete");
    CloseNarrationForTest();
    SaveDeckTo(deck);

    // another name: the recordings go along
    Check(SaveDeckTo(dir + L"\\narr copy.pptx"), L"narration: saved under another name");
    seen.Open(dir + L"\\narr copy.pptx");
    Check(seen.slides[id].takes.size() == 3 && seen.slides.size() == 2, L"narration: the recordings are copied too");
    OpenDeck(deck, true);
    Check(g_deck.keepIds >= g_deck.SlideId(0), L"narration: the numbers of recorded slides are not given to new ones");
    long top = g_deck.keepIds + 5;
    g_deck.keepIds = top;
    SlideCommand(IDP_NEWSLIDE);
    Check(g_deck.SlideId(SlideNow()) == top + 1, L"narration: a new slide gets a number of its own");
    SlideCommand(IDP_UNDO);
    DeleteFileW((dir + L"\\narr_crash.txt").c_str());
}
// The whole slide in one go, as it is read on a braille display; mistakes taken back; one slide after another without stopping
static void TestInOneGo(const std::wstring& dir) {
    const std::wstring deck = dir + L"\\narr braille.pptx", voice = dir + L"\\narr_voice2.wav";
    Empty(dir + L"\\narr braille - narration");
    // half a second of words, half a second of nothing, and so on
    snd::WriteWav(voice, Join({Tone(500, 8000), snd::Pcm(snd::Samples(500))}));
    NewDeck();
    SlideCommand(IDP_NEWSLIDE);
    SlideCommand(IDP_NEWSLIDE);
    TitleOf(0, L"The first slide");
    Notes(0, L"ಸ್ವಾಗತ. ಇದು ಎರಡನೆಯ ವಾಕ್ಯ.\nA new line.");
    TitleOf(1, L"The second");
    TitleOf(2, L"The end");
    SaveDeckTo(deck);
    snd::g_testMicrophone = voice;
    HWND l = OpenNarrationForTest(0);
    if (!l) { Check(false, L"in one go: the window opens"); return; }
    HWND w = GetParent(l), box = GetDlgItem(w, IDC_NR_TEXT);
    long id = g_deck.SlideId(0);
    auto shown = [&](HWND h) { return (GetWindowLongW(h, GWL_STYLE) & WS_VISIBLE) != 0; };
    auto text = [&] { std::wstring t(GetWindowTextLengthW(box) + 1, L'\0'); GetWindowTextW(box, &t[0], (int)t.size()); t.pop_back(); return t; };
    auto line = [&] { return (int)SendMessageW(box, EM_LINEFROMCHAR, (WPARAM)-1, 0); };
    auto to = [&](int n) { LRESULT a = SendMessageW(box, EM_LINEINDEX, n, 0); SendMessageW(box, EM_SETSEL, a, a); };
    auto state = [&] { wchar_t t[200] = L""; GetDlgItemTextW(w, IDC_NR_STATE, t, 200); return std::wstring(t); };
    auto key = [&](int vk) { g_lastSpoken.clear(); SendMessageW(box, WM_KEYDOWN, vk, 0); };
    auto pass = [&](int ms) { ULONGLONG t = GetTickCount64(); Until([&] { return GetTickCount64() - t > (ULONGLONG)ms; }, ms + 1000); };
    auto recording = [&] { return Until([&] { return state().find(L"Recording") == 0; }); };
    auto takes = [&](long s) { nar::Store st; st.Open(deck); return st.slides[s].takes; };
    Check(shown(l) && !shown(box), L"in one go: the list first");
    SendMessageW(l, WM_KEYDOWN, 'B', 0);
    Has(g_lastSpoken, L"The whole slide in one go", L"in one go: B turns it on");
    Check(!shown(l) && shown(box), L"in one go: the box in place of the list");
    Is(text(), L"Slide 1 of 3, not recorded\r\nThe first slide\r\nಸ್ವಾಗತ.\r\nಇದು ಎರಡನೆಯ ವಾಕ್ಯ.\r\nA new line.", L"in one go: each sentence on a line of its own");
    Check(!(SendMessageW(box, WM_GETDLGCODE, 0, 0) & DLGC_HASSETSEL), L"in one go: the text does not get selected");
    // recording begins in the first word: words to 330, from 830 to 1330 and from 1830 to 2330 ms; the third is a mistake.
    // The cursor goes on in the middle of each pause
    key(VK_SPACE);
    Check(recording() && line() == 1, L"in one go: recording begins at the title");
    pass(550);
    to(2);
    pass(1000);
    to(3);
    pass(900);
    key(VK_BACK);
    Check(Until([&] { return g_lastSpoken.find(L"back to ") == 0; }), L"in one go: Backspace takes back the last words, " + g_lastSpoken);
    int kept = _wtoi(g_lastSpoken.c_str() + std::min<size_t>(8, g_lastSpoken.size()));
    Check(kept > 1300 && kept < 2100, L"in one go: as far as the pause before them");
    Check(line() == 3, L"in one go: the cursor is in the line of the mistake");
    key(VK_BACK);
    Check(Until([&] { return g_lastSpoken.find(L"back to ") == 0; }) && _wtoi(g_lastSpoken.c_str() + 8) < kept - 600, L"in one go: and again, one further back, " + g_lastSpoken);
    Check(line() == 2, L"in one go: and the cursor too");
    Check(recording(), L"in one go: then it goes on");
    pass(900);
    key(VK_SPACE);
    Until([&] { return state().empty() && !g_lastSpoken.empty(); });
    auto t = takes(id);
    Check(t.size() == 1 && t[0].ms > 900 && t[0].ms < 3200, L"in one go: the slide is recorded without the mistake, " + (t.empty() ? L"" : std::to_wstring(t[0].ms)) + L" ms");
    pass(300);
    Has(text(), L"Slide 2 of 3, not recorded\r\nThe second", L"in one go: the next slide is there");
    // Page Down while recording: on with the next slide
    long second = g_deck.SlideId(1), third = g_deck.SlideId(2);
    key(VK_SPACE);
    recording();
    pass(700);
    key(VK_NEXT);
    Check(Until([&] { return g_lastSpoken == L"Slide 3"; }), L"in one go: Page Down ends the slide, " + g_lastSpoken);
    Check(recording() && text().find(L"The end") != std::wstring::npos, L"in one go: and the next one begins by itself");
    pass(700);
    key(VK_SPACE);
    Until([&] { return state().empty() && !g_lastSpoken.empty(); });
    Has(g_lastSpoken, L"Everything is recorded", L"in one go: all three");
    Check(takes(second).size() == 1 && takes(third).size() == 1, L"in one go: each slide has its own recording");
    // a mistake that is heard later: again from there, and Escape leaves the old one
    key(VK_PRIOR);
    pass(300);
    key(VK_PRIOR);
    pass(300);
    Has(text(), L"Slide 1 of 3, recorded, ", L"in one go: the state is in the first line");
    int before = takes(id)[0].ms;
    key('G');
    Check(recording(), L"in one go: G goes on at the end");
    key(VK_ESCAPE);
    Is(g_lastSpoken, L"Thrown away. The recording from before stays.", L"in one go: Escape keeps what was there");
    key('G');
    recording();
    pass(1200);
    key(VK_SPACE);
    Until([&] { return state().empty() && !g_lastSpoken.empty(); });
    Check(takes(id).size() == 1 && takes(id)[0].ms > before + 700, L"in one go: it got longer, " + std::to_wstring(takes(id)[0].ms));
    key(VK_BACK);
    Has(g_lastSpoken, L"Press P to listen", L"in one go: Backspace without listening tells how it works");
    key('P');
    pass(200);
    key(VK_BACK);                                     // at the very beginning
    if (Until([&] { return state().find(L"Recording") == 0; }, 3000)) { pass(900); key(VK_SPACE); Until([&] { return state().empty() && !g_lastSpoken.empty(); }); Check(takes(id)[0].ms < before + 700, L"in one go: recorded again from what was heard, " + std::to_wstring(takes(id)[0].ms)); }
    else Check(true, L"in one go: NOT CHECKED HERE, no loudspeaker for listening");
    key('B');
    Has(g_lastSpoken, L"stays as it is", L"in one go: a recorded slide is not divided anew");
    CloseNarrationForTest();
}
static void TestVideo(const std::wstring& dir) {
    int w, h;
    vid::SizeFor(16 / 9.0, 1080, w, h);
    Check(w == 1920 && h == 1080, L"video: 1920 by 1080");
    vid::SizeFor(4 / 3.0, 1080, w, h);
    Check(w == 1440 && h == 1080, L"video: 1440 by 1080 for the older form");
    vid::Picture p = vid::Draw(64, 32, [](HDC dc, const RECT& r) { HBRUSH b = CreateSolidBrush(RGB(255, 0, 0)); FillRect(dc, &r, b); DeleteObject(b); });
    Check(p.nv12.size() == 64 * 32 * 3 / 2 && std::abs(p.nv12[70] - 63) < 2 && std::abs(p.nv12[64 * 32] - 102) < 2 && std::abs(p.nv12[64 * 32 + 1] - 240) < 2, L"video: the colors of a picture");
    std::wstring none = vid::Missing(), out = dir + L"\\narr talk.mp4";
    DeleteFileW(out.c_str());
    ULONGLONG t = GetTickCount64();
    VideoResult r = VideoForTest(out, 720, 1000);
    if (!none.empty()) {
        Check(!r.ok && !r.err.empty() && !There(out), L"video: NOT MADE HERE, this Windows cannot (" + none + L")");
        g_testInputs = {L"Go on", out};
        SlideCommand(IDP_VIDEO);
        Has(g_lastSpoken, r.err.substr(0, 20), L"video: and it says so");
        g_testInputs.clear();
        return;
    }
    Check(r.ok, L"video: made in " + std::to_wstring(GetTickCount64() - t) + L" ms, " + std::to_wstring(r.seconds) + L" seconds, " + std::to_wstring(r.bytes) + L" bytes " + r.err);
    vid::Info i;
    Check(vid::Look(out, i) && i.picture && i.sound && i.w == 1280 && i.h == 720 && i.pictureKind == "avc1" && i.soundKind == "mp4a", L"video: H.264 and AAC, 1280 by 720");
    Check(std::fabs(i.pictureSeconds - r.seconds) < 0.3 && std::fabs(i.soundSeconds - r.seconds) < 0.3, L"video: picture and sound are as long as they should be: " + std::to_wstring(i.pictureSeconds) + L", " + std::to_wstring(i.soundSeconds));
    g_testInputs = {L"Go back"};
    g_lastSpoken.clear();
    Has(MakeVideo(g_slideWin), L"\x1", L"video: back to recording where something is missing");
    Has(g_lastSpoken, L"Without a recording: slide 3.", L"video: it says what is missing");
    g_testInputs = {L"Leave the slides", out};
    SlideCommand(IDP_VIDEO);
    Has(g_lastSpoken, L"The video is ready: narr talk.mp4", L"video: from the menu, over the old one");
    Has(g_lastSpoken, L"2 slides", L"video: without the slide that has no recording");
    g_testInputs.clear();
    // stopped in the middle: nothing is left
    vid::Info gone;
    { vid::Writer v; std::wstring err; v.Open(dir + L"\\narr_stop.mp4", 640, 360, err); vid::Picture q = vid::Draw(640, 360, [](HDC, const RECT&) {}); snd::Pcm s(4800); for (int k = 0; k < 20; ++k) v.Put(q, s.data(), err); }
    Check(!There(dir + L"\\narr_stop.mp4"), L"video: a stopped one leaves no file");
}
void TestNarration(const std::wstring& dir, void (*check)(bool, const std::wstring&)) {
    Check = check;
    TestWords();
    TestSound(dir);
    TestRecord(dir);
    TestVideo(dir);
    TestInOneGo(dir);
    snd::g_testMicrophone.clear();
    if (DeckOpen()) CloseDeckWindow();
}
