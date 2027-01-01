#include "sound.h"

#include <mmsystem.h>
#include <sapi.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace snd {

static const double kPi = 3.14159265358979323846;
std::wstring g_testMicrophone;

// ---------------------------------------------------------------- WAV files
static std::string Head(DWORD bytes) {
    std::string h(44, '\0');
    auto put = [&](int at, DWORD v, int n) { for (int i = 0; i < n; ++i) h[at + i] = (char)(v >> (8 * i)); };
    memcpy(&h[0], "RIFF", 4); put(4, bytes + 36, 4); memcpy(&h[8], "WAVEfmt ", 8); put(16, 16, 4); put(20, 1, 2); put(22, 1, 2);
    put(24, kRate, 4); put(28, kRate * 2, 4); put(32, 2, 2); put(34, 16, 2); memcpy(&h[36], "data", 4); put(40, bytes, 4);
    return h;
}
struct File {
    HANDLE h;
    File(const std::wstring& p, bool write) : h(CreateFileW(p.c_str(), write ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | (write ? 0 : FILE_SHARE_WRITE | FILE_SHARE_DELETE), nullptr, write ? CREATE_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~File() { Close(); }
    void Close() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); h = INVALID_HANDLE_VALUE; }
    bool Ok() const { return h != INVALID_HANDLE_VALUE; }
    bool Write(const void* p, size_t n) { DWORD w = 0; return WriteFile(h, p, (DWORD)n, &w, nullptr) && w == n; }
    bool Read(void* p, size_t n, DWORD& got) { got = 0; return ReadFile(h, p, (DWORD)n, &got, nullptr); }
    long long Size() const { LARGE_INTEGER s; return GetFileSizeEx(h, &s) ? s.QuadPart : 0; }
    bool Seek(long long at) { LARGE_INTEGER a; a.QuadPart = at; return SetFilePointerEx(h, a, nullptr, FILE_BEGIN); }
};
struct Format { int channels = 0, rate = 0, bits = 0; long long at = 0, bytes = 0; };
static bool ReadHead(File& f, Format& w) {
    long long size = f.Size(), at = 12;
    unsigned char b[40];
    DWORD got;
    if (!f.Ok() || !f.Read(b, 12, got) || got != 12 || memcmp(b, "RIFF", 4) || memcmp(b + 8, "WAVE", 4)) return false;
    while (at + 8 <= size) {
        if (!f.Seek(at) || !f.Read(b, 8, got) || got != 8) return false;
        long long n = (long long)(b[4] | b[5] << 8 | b[6] << 16) | (long long)b[7] << 24;
        if (!memcmp(b, "data", 4)) { w.at = at + 8; w.bytes = std::max(0LL, size - w.at); if (n > 0 && n < w.bytes) w.bytes = n; return w.channels > 0 && w.rate > 0 && w.bits == 16; }
        if (!memcmp(b, "fmt ", 4)) { if (!f.Read(b, 16, got) || got != 16) return false; w.channels = b[2] | b[3] << 8; w.rate = b[4] | b[5] << 8 | b[6] << 16; w.bits = b[14] | b[15] << 8; if (w.channels > 32) return false; }
        at += 8 + n + (n & 1);
    }
    return false;
}
bool ReadWav(const std::wstring& path, Pcm& out) {
    out.clear();
    File f(path, false);
    Format w;
    if (!ReadHead(f, w) || w.bytes > 0x40000000 || !f.Seek(w.at)) return false;
    Pcm all((size_t)w.bytes / 2);
    size_t done = 0, want = all.size() * 2;
    while (done < want) { DWORD got; if (!f.Read((char*)all.data() + done, std::min<size_t>(want - done, 1 << 22), got) || !got) break; done += got; }
    all.resize(done / 2);
    if (w.channels > 1) { size_t n = all.size() / w.channels; for (size_t i = 0; i < n; ++i) { int s = 0; for (int c = 0; c < w.channels; ++c) s += all[i * w.channels + c]; all[i] = (short)(s / w.channels); } all.resize(n); }
    out = w.rate == kRate ? std::move(all) : Resample(all, w.rate, kRate);
    return true;
}
bool WriteWav(const std::wstring& path, const Pcm& p) {
    File f(path, true);
    std::string h = Head((DWORD)(p.size() * 2));
    bool ok = f.Ok() && f.Write(h.data(), h.size());
    for (size_t i = 0; ok && i < p.size(); i += 1 << 20) ok = f.Write(p.data() + i, std::min<size_t>(p.size() - i, 1 << 20) * 2);
    if (ok) FlushFileBuffers(f.h);
    f.Close();
    if (!ok) DeleteFileW(path.c_str());
    return ok;
}
int WavMs(const std::wstring& path) {
    File f(path, false);
    Format w;
    return ReadHead(f, w) ? (int)(w.bytes / 2 / w.channels * 1000 / w.rate) : -1;
}
Pcm Resample(const Pcm& p, int from, int to) {
    if (from == to || p.empty()) return p;
    // a windowed sinc, so that a voice made at 22050 does not get a metallic sound
    const int kHalf = 16;
    double step = (double)from / to, cut = std::min(1.0, 1 / step);
    size_t n = (size_t)(p.size() / step);
    Pcm out(n);
    int half = (int)std::ceil(kHalf / cut);
    for (size_t i = 0; i < n; ++i) {
        double at = i * step, sum = 0, weight = 0;
        long c = (long)at;
        for (long k = c - half + 1; k <= c + half; ++k) {
            double x = (at - k) * cut, w = std::fabs(x) >= kHalf ? 0 : 0.5 + 0.5 * std::cos(kPi * x / kHalf);
            double v = (std::fabs(x) < 1e-9 ? 1 : std::sin(kPi * x) / (kPi * x)) * w;
            weight += v;
            if (k >= 0 && k < (long)p.size()) sum += p[k] * v;
        }
        out[i] = (short)std::max(-32768.0, std::min(32767.0, std::round(sum / weight)));
    }
    return out;
}

// ---------------------------------------------------------------- what was heard
Heard Judge(int peak, long long clipped, long long samples) {
    if (peak < 100) return HEARD_NOTHING;
    if (peak < 1300) return HEARD_QUIET;
    if (clipped > 200 && clipped * 2000 > samples) return HEARD_LOUD;
    return HEARD_WELL;
}
size_t InCleaned(size_t at, const std::vector<Gone>& gone) {
    size_t less = 0;
    for (auto& g : gone) if (at > g.from) less += std::min(at, g.to) - g.from;
    return at - less;
}
size_t InRecording(size_t at, const std::vector<Gone>& gone) {
    for (auto& g : gone) if (at >= g.from) at += g.to - g.from;
    return at;
}
static const size_t kLevel = kRate / 100;             // the loudness is looked at every 10 ms
static float LevelOf(const short* p, size_t n) { double s = 0; for (size_t i = 0; i < n; ++i) s += (double)p[i] * p[i]; return (float)std::sqrt(s / n); }
static size_t WordsBefore(const std::vector<float>& e, size_t n, size_t* from = nullptr) {
    if (from) *from = 0;
    std::vector<float> o(e.begin() + (n > 6000 ? n - 6000 : 0), e.begin() + n);   // the last minute
    if (o.size() < 10) return 0;
    std::sort(o.begin(), o.end());
    float still = o[o.size() / 10], loud = o[o.size() - 1 - o.size() / 50], line = std::min(std::max(still * 2.5f, loud * 0.05f), loud * 0.3f);
    const size_t kPause = 30, kClick = 4, kWord = 12;
    std::vector<char> on(n);
    for (size_t i = 0; i < n; ++i) on[i] = e[i] > line;
    for (size_t i = 0; i < n;) { size_t k = i; while (k < n && on[k] == on[i]) ++k; if (on[i] && k - i < kClick) std::fill(on.begin() + i, on.begin() + k, 0); i = k; }   // a key
    size_t i = n;
    for (;;) {
        while (i > 0 && !on[i - 1]) --i;
        if (!i) return 0;
        size_t first = i, sound = 0, quiet = 0;       // where these words begin
        while (i > 0 && quiet < kPause) { --i; if (on[i]) { ++sound; first = i; quiet = 0; } else ++quiet; }
        i = first;
        if (sound < kWord) continue;                  // only a rustle
        if (from) *from = first;
        while (i > 0 && !on[i - 1]) --i;
        return i ? i + std::min<size_t>(15, (first - i) / 2) : 0;
    }
}
size_t LastWords(const Pcm& p, size_t at) {
    std::vector<float> e;
    for (size_t i = 0; i + kLevel <= std::min(at, p.size()); i += kLevel) e.push_back(LevelOf(&p[i], kLevel));
    return WordsBefore(e, e.size()) * kLevel;
}
Pcm Cleaned(const Pcm& p, std::vector<Gone>* gone) {
    if (gone) gone->clear();
    const size_t f = kRate / 50;                      // 20 ms
    size_t n = p.size() / f;
    if (n < 5) return p;
    std::vector<double> e(n);
    for (size_t i = 0; i < n; ++i) { double s = 0; for (size_t k = 0; k < f; ++k) { double v = p[i * f + k]; s += v * v; } e[i] = std::sqrt(s / f); }
    std::vector<double> o = e;
    std::sort(o.begin(), o.end());
    double still = o[n / 10], loud = o[n - 1 - n / 20];
    if (loud < 30) return p;
    double line = std::min(std::max(still * 2.5, loud * 0.03), loud * 0.25);
    size_t a = 0, b = n;
    auto on = [&](size_t i) { return i + 2 < n && e[i] > line && e[i + 1] > line && e[i + 2] > line; };   // a click is shorter than 60 ms
    while (a < n && !on(a)) ++a;
    if (a >= n) return p;
    while (b > a + 3 && !(e[b - 1] > line && e[b - 2] > line && e[b - 3] > line)) --b;
    double sum = 0;
    size_t many = 0;
    for (size_t i = a; i < b; ++i) if (e[i] > line) { sum += e[i] * e[i]; ++many; }
    double gain = many ? std::max(0.1, std::min(8.0, 3300 / std::sqrt(sum / many))) : 1;
    size_t from = a * f, to = std::min(p.size(), b * f + Samples(200));
    from -= std::min(from, Samples(120));
    std::vector<Gone> less;
    if (from) less.push_back({0, from});
    const size_t kLong = 75, kLeft = 45;              // a pause of more than 1.5 seconds becomes one of 0.9
    double quiet = std::min(line, loud * 0.1);        // in a loud room nothing is taken out
    for (size_t i = a; i < b;) {
        size_t k = i;
        while (k < b && e[k] <= quiet) ++k;
        if (k - i > kLong) less.push_back({(i + kLeft / 2) * f, (k - (kLeft - kLeft / 2)) * f});
        i = k + 1;
    }
    Pcm out;
    out.reserve(to - from);
    size_t next = from;
    for (size_t i = from ? 1 : 0; i <= less.size(); ++i) { size_t end = i < less.size() ? less[i].from : to; out.insert(out.end(), p.begin() + next, p.begin() + end); if (i < less.size()) next = less[i].to; }
    if (to < p.size()) less.push_back({to, p.size()});
    if (gone) *gone = less;
    const double kRoom = 26000, kTop = 32000;
    for (size_t i = 0; i < out.size(); ++i) {
        double v = out[i] * gain, m = std::fabs(v);
        if (m > kRoom) v = (v < 0 ? -1 : 1) * (kRoom + (kTop - kRoom) * std::tanh((m - kRoom) / (kTop - kRoom)));
        size_t edge = std::min(i, out.size() - 1 - i);
        if (edge < Samples(10)) v *= (double)edge / Samples(10);
        out[i] = (short)std::lround(v);
    }
    return out;
}

// ---------------------------------------------------------------- devices
static WAVEFORMATEX Wave() {
    WAVEFORMATEX w{};
    w.wFormatTag = WAVE_FORMAT_PCM;
    w.nChannels = 1;
    w.nSamplesPerSec = kRate;
    w.wBitsPerSample = 16;
    w.nBlockAlign = 2;
    w.nAvgBytesPerSec = kRate * 2;
    return w;
}
std::vector<std::wstring> Microphones() {
    std::vector<std::wstring> v;
    UINT n = waveInGetNumDevs();
    for (UINT i = 0; i < n; ++i) { WAVEINCAPSW c; if (waveInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR) v.push_back(c.szPname); }
    return v;
}
// Plays and waits. false: there is no loudspeaker, or it does not answer
static bool Out(const Pcm& p, const std::atomic<bool>* stop, std::atomic<ULONGLONG>* began = nullptr) {
    if (p.empty()) return true;
    HANDLE ev = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    WAVEFORMATEX w = Wave();
    HWAVEOUT h = nullptr;
    if (waveOutOpen(&h, WAVE_MAPPER, &w, (DWORD_PTR)ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) { CloseHandle(ev); return false; }
    WAVEHDR d{};
    d.lpData = (LPSTR)p.data();
    d.dwBufferLength = (DWORD)(p.size() * 2);
    bool ok = waveOutPrepareHeader(h, &d, sizeof d) == MMSYSERR_NOERROR && waveOutWrite(h, &d, sizeof d) == MMSYSERR_NOERROR;
    if (began) *began = GetTickCount64();
    ULONGLONG until = GetTickCount64() + Ms(p.size()) + 3000;
    while (ok && !(d.dwFlags & WHDR_DONE)) {
        WaitForSingleObject(ev, 30);
        if (stop && *stop) break;
        if (GetTickCount64() > until) ok = false;
    }
    waveOutReset(h);
    waveOutUnprepareHeader(h, &d, sizeof d);
    waveOutClose(h);
    CloseHandle(ev);
    return ok;
}
void Sign(bool begin) {
    Pcm p(Samples(begin ? 130 : 90) + Samples(20));
    size_t n = p.size() - Samples(20);
    for (size_t i = 0; i < n; ++i) { size_t edge = std::min(i, n - 1 - i); p[i] = (short)(9000 * std::min(1.0, edge / (double)Samples(8)) * std::sin(2 * kPi * (begin ? 880 : 440) * i / kRate)); }
    Out(p, nullptr);
}

// ---------------------------------------------------------------- the microphone
struct Recorder::Shared {
    std::wstring path, microphone, why;
    bool sign = true;
    void (*hush)() = nullptr;
    std::atomic<int> state{OPENING}, loud{0}, peak{0};
    std::atomic<long long> samples{0}, clipped{0};
    std::atomic<bool> finish{false}, drop{false}, pause{false};
    std::atomic<int> back{0}, backs{0}, backFrom{0};  // asked for; done; where the words began
    Pcm before;
    CRITICAL_SECTION lock;
    std::vector<int> marks;
    Shared() { InitializeCriticalSection(&lock); }
    ~Shared() { DeleteCriticalSection(&lock); }
    void Fail(const std::wstring& w) { EnterCriticalSection(&lock); why = w; LeaveCriticalSection(&lock); state = FAILED; }
};
namespace {
const wchar_t* kNoSound = L"No sound comes from the microphone. Is it plugged in and switched on? In Windows Settings, Privacy and security, Microphone, desktop apps must be allowed to use it.";

// The microphone, or a file in its place in a test
class Source {
public:
    bool Open(const std::wstring& name, std::wstring& why) {
        if (!g_testMicrophone.empty()) { if (!ReadWav(g_testMicrophone, test_) || test_.empty()) { why = L"The test sound could not be read."; return false; } began_ = GetTickCount64(); return true; }
        UINT id = WAVE_MAPPER, n = waveInGetNumDevs();
        if (!n) { why = L"This computer has no microphone. Plug one in, or a headset, and try again."; return false; }
        if (!name.empty()) for (UINT i = 0; i < n; ++i) { WAVEINCAPSW c; if (waveInGetDevCapsW(i, &c, sizeof c) == MMSYSERR_NOERROR && name == c.szPname) id = i; }
        WAVEFORMATEX w = Wave();
        ev_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        MMRESULT r = waveInOpen(&h_, id, &w, (DWORD_PTR)ev_, 0, CALLBACK_EVENT);
        if (r == WAVERR_BADFORMAT && id != WAVE_MAPPER) r = waveInOpen(&h_, id, &w, (DWORD_PTR)ev_, 0, CALLBACK_EVENT | WAVE_MAPPED);
        if (r != MMSYSERR_NOERROR) { h_ = nullptr; why = r == MMSYSERR_ALLOCATED ? L"Another program is using the microphone. Close it and try again." : L"The microphone could not be opened (" + std::to_wstring(r) + L"). In Windows Settings, Privacy and security, Microphone, desktop apps must be allowed to use it."; return false; }
        data_.assign(kMany, Pcm(kPiece));
        heads_.assign(kMany, WAVEHDR{});
        for (int i = 0; i < kMany; ++i) {
            heads_[i].lpData = (LPSTR)data_[i].data();
            heads_[i].dwBufferLength = kPiece * 2;
            if (waveInPrepareHeader(h_, &heads_[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR || waveInAddBuffer(h_, &heads_[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR) { why = L"The microphone could not be started."; return false; }
        }
        if (waveInStart(h_) != MMSYSERR_NOERROR) { why = L"The microphone could not be started."; return false; }
        return true;
    }
    // The next piece; empty after waitMs without one
    Pcm Next(int waitMs) {
        if (!test_.empty()) {
            ULONGLONG due = began_ + pieces_ * 50 + 50, now = GetTickCount64();
            if (due > now + waitMs) { Sleep(waitMs); return {}; }
            if (due > now) Sleep((DWORD)(due - now));
            Pcm p(kPiece);
            for (size_t i = 0; i < kPiece; ++i) p[i] = test_[(pieces_ * kPiece + i) % test_.size()];
            ++pieces_;
            return p;
        }
        if (!(heads_[at_].dwFlags & WHDR_DONE)) WaitForSingleObject(ev_, waitMs);
        WAVEHDR& d = heads_[at_];
        if (!(d.dwFlags & WHDR_DONE)) return {};
        Pcm p(data_[at_].begin(), data_[at_].begin() + d.dwBytesRecorded / 2);
        d.dwFlags &= ~WHDR_DONE;
        d.dwBytesRecorded = 0;
        if (waveInAddBuffer(h_, &d, sizeof d) != MMSYSERR_NOERROR) gone = true;
        at_ = (at_ + 1) % kMany;
        return p;
    }
    ~Source() {
        if (h_) {
            waveInReset(h_);
            for (auto& d : heads_) if (d.dwFlags & WHDR_PREPARED) waveInUnprepareHeader(h_, &d, sizeof d);
            waveInClose(h_);
        }
        if (ev_) CloseHandle(ev_);
    }
    bool gone = false;                                // it was unplugged
private:
    static const int kPiece = kRate / 20, kMany = 60; // three seconds of room when the disk is slow
    HWAVEIN h_ = nullptr;
    HANDLE ev_ = nullptr;
    std::vector<Pcm> data_;
    std::vector<WAVEHDR> heads_;
    int at_ = 0;
    Pcm test_;
    ULONGLONG began_ = 0;
    size_t pieces_ = 0;
};

void Record(Recorder::Shared& s) {
    std::wstring why;
    Source in;
    File f(s.path, true);
    std::string h = Head(0);                          // without a length: it counts as far as the file goes
    if (!f.Ok() || !f.Write(h.data(), h.size())) { s.Fail(L"The recording cannot be written into " + s.path + L". Is there room, and may you write in this folder?"); return; }
    if (!in.Open(s.microphone, why)) { f.Close(); DeleteFileW(s.path.c_str()); s.Fail(why); return; }
    auto fail = [&](const std::wstring& w) { f.Close(); if (s.samples < kRate / 2) DeleteFileW(s.path.c_str()); s.Fail(w); };
    ULONGLONG last = GetTickCount64();
    Pcm held;                                         // the last moment, with the click of the key that ends or pauses, is left out
    const size_t kHeld = Samples(90);
    size_t skip = 0;
    bool started = false, paused = false;
    int peakAll = 0;
    long long written = 0, saved = 0;
    std::vector<float> level;                         // of what is written, for finding where words begin
    Pcm rest;
    auto write = [&](const short* q, size_t n) {
        for (size_t i = 0; i < n; i += 1 << 20) if (!f.Write(q + i, std::min<size_t>(n - i, 1 << 20) * 2)) return false;
        rest.insert(rest.end(), q, q + n);
        size_t k = 0;
        for (; k + kLevel <= rest.size(); k += kLevel) level.push_back(LevelOf(&rest[k], kLevel));
        rest.erase(rest.begin(), rest.begin() + k);
        written += n;
        s.samples = written;
        return true;
    };
    Player before;                                    // the words before the place where it goes on
    bool back = false;
    ULONGLONG wait = 0;
    auto lead = [&] {
        back = true;
        s.state = Recorder::BACK;
        held.clear();
        size_t n = std::min<size_t>((size_t)written, Samples(3000));
        Pcm q(n);
        DWORD got = 0;
        if (n && f.Seek(44 + (written - (long long)n) * 2) && f.Read(q.data(), n * 2, got) && got == n * 2) { if (s.hush) s.hush(); before.Play(Cleaned(q)); }
        f.Seek(44 + written * 2);
        wait = GetTickCount64() + (n ? 150 : 1200);   // at the very beginning the window says so
    };
    if (!s.before.empty()) {
        if (!write(s.before.data(), s.before.size())) { fail(L"The recording could not be written. Is the disk full?"); return; }
        for (short v : s.before) peakAll = std::max(peakAll, std::abs((int)v));
        s.peak = peakAll;
        s.before = Pcm();
    }
    auto begin = [&] {                                // the microphone is on already: nothing of the first word is lost
        if (s.hush) { s.hush(); Sleep(30); s.hush(); }
        ULONGLONG a = GetTickCount64();
        if (s.sign) Sign(true);
        skip = Samples((int)(GetTickCount64() - a) + 120);
    };
    for (;;) {
        if (s.drop) { f.Close(); DeleteFileW(s.path.c_str()); s.state = Recorder::OFF; return; }
        Pcm p = in.Next(100);
        ULONGLONG now = GetTickCount64();
        if (p.empty()) {
            if (s.finish && started) break;
            if (in.gone || now - last > 6000) { fail(started ? L"The microphone stopped answering. What was recorded until then is kept." : L"The microphone does not answer."); return; }
            continue;
        }
        last = now;
        if (!started) { started = true; if (written) lead(); else begin(); continue; }
        if (s.back) {
            --s.back;
            size_t from = 0, to = std::min((size_t)written, WordsBefore(level, level.size(), &from) * kLevel);
            LARGE_INTEGER at;
            at.QuadPart = 44 + (long long)to * 2;
            if (!SetFilePointerEx(f.h, at, nullptr, FILE_BEGIN) || !SetEndOfFile(f.h)) { fail(L"The recording could not be written any more. What was recorded until then is kept."); return; }
            written = saved = to;
            s.samples = written;
            level.resize(to / kLevel);
            rest.clear();
            s.backFrom = Ms(from * kLevel);
            EnterCriticalSection(&s.lock);
            while (!s.marks.empty() && s.marks.back() > Ms(to)) s.marks.pop_back();
            LeaveCriticalSection(&s.lock);
            ++s.backs;
            s.pause = paused = false;
            lead();
            continue;
        }
        if (back) {
            if (s.finish) break;
            if (s.pause) { before.Stop(); back = false; paused = true; s.state = Recorder::PAUSED; continue; }
            if (before.Playing() || now < wait) continue;
            back = false;
            begin();
            s.state = Recorder::RECORDING;
            continue;
        }
        if (skip) {
            size_t n = std::min(skip, p.size());
            skip -= n;
            p.erase(p.begin(), p.begin() + n);
            if (skip || p.empty()) { if (s.finish) break; continue; }
        }
        if (s.state == Recorder::OPENING) s.state = Recorder::RECORDING;
        if (s.finish) break;
        if (s.pause != paused) {
            paused = s.pause;
            held.clear();
            if (paused) s.state = Recorder::PAUSED; else { begin(); s.state = Recorder::RECORDING; }
            continue;
        }
        if (paused) continue;
        int peak = 0;
        for (short v : p) { int m = std::abs((int)v); peak = std::max(peak, m); if (m >= 32600) ++s.clipped; }
        s.loud = peak < 33 ? 0 : (int)std::min(100.0, 100 * (std::log10(peak / 32768.0) + 3) / 3);
        peakAll = std::max(peakAll, peak);
        s.peak = peakAll;
        held.insert(held.end(), p.begin(), p.end());
        if (held.size() > kHeld) {
            size_t n = held.size() - kHeld;
            if (!write(held.data(), n)) { fail(L"The recording could not be written any more. Is the disk full? What was recorded until then is kept."); return; }
            held.erase(held.begin(), held.begin() + n);
        }
        if (peakAll <= 8 && written > kRate * 6) { f.Close(); DeleteFileW(s.path.c_str()); s.Fail(kNoSound); return; }
        if (written - saved > kRate * 10) { FlushFileBuffers(f.h); saved = written; }
        if (written > (long long)kRate * 3600 * 2) break;   // two hours: somebody forgot to end it
    }
    h = Head((DWORD)(written * 2));
    f.Seek(0);
    f.Write(h.data(), h.size());
    f.Close();
    s.state = Recorder::DONE;
    if (s.sign) Sign(false);
}
DWORD WINAPI RecordThread(LPVOID p) {
    std::unique_ptr<std::shared_ptr<Recorder::Shared>> s((std::shared_ptr<Recorder::Shared>*)p);
    Record(**s);
    return 0;
}
}  // namespace
void Recorder::Start(const std::wstring& path, const std::wstring& microphone, bool sign, void (*hush)(), Pcm before, std::vector<int> marks) {
    Drop();
    s_ = std::make_shared<Shared>();
    s_->path = path;
    s_->microphone = microphone;
    s_->sign = sign;
    s_->hush = hush;
    s_->before = std::move(before);
    s_->marks = std::move(marks);
    HANDLE t = CreateThread(nullptr, 0, RecordThread, new std::shared_ptr<Shared>(s_), 0, nullptr);
    if (t) { SetThreadPriority(t, THREAD_PRIORITY_ABOVE_NORMAL); CloseHandle(t); } else s_->Fail(L"Recording could not be started.");
}
void Recorder::Finish() { if (s_) s_->finish = true; }
void Recorder::Drop() { if (s_) { int n = s_->state; if (n == DONE) DeleteFileW(s_->path.c_str()); s_->drop = true; s_.reset(); } }
void Recorder::Keep() { s_.reset(); }
void Recorder::Pause(bool on) { if (s_) s_->pause = on; }
void Recorder::Back() { if (s_ && s_->state != OPENING) ++s_->back; }
int Recorder::Backs() const { return s_ ? (int)s_->backs : 0; }
int Recorder::BackFrom() const { return s_ ? (int)s_->backFrom : 0; }
void Recorder::Mark() { if (!s_ || s_->state != RECORDING) return; EnterCriticalSection(&s_->lock); s_->marks.push_back(Length()); LeaveCriticalSection(&s_->lock); }
Recorder::State Recorder::Now() const { return s_ ? (State)(int)s_->state : OFF; }
int Recorder::Length() const { return s_ ? Ms((size_t)(long long)s_->samples) : 0; }
int Recorder::Loudness() const { return s_ ? (int)s_->loud : 0; }
std::wstring Recorder::Why() const { if (!s_) return L""; EnterCriticalSection(&s_->lock); std::wstring w = s_->why; LeaveCriticalSection(&s_->lock); return w; }
std::vector<int> Recorder::Marks() const { if (!s_) return {}; EnterCriticalSection(&s_->lock); auto v = s_->marks; LeaveCriticalSection(&s_->lock); return v; }
Heard Recorder::Result() const { return s_ ? Judge(s_->peak, s_->clipped, s_->samples) : HEARD_NOTHING; }

// ---------------------------------------------------------------- listening
struct Player::Shared { Pcm p; std::atomic<bool> stop{false}, over{false}, failed{false}; std::atomic<ULONGLONG> began{0}; };
static DWORD WINAPI PlayThread(LPVOID p) {
    std::unique_ptr<std::shared_ptr<Player::Shared>> s((std::shared_ptr<Player::Shared>*)p);
    if (!Out((*s)->p, &(*s)->stop, &(*s)->began) && !(*s)->stop) (*s)->failed = true;
    (*s)->over = true;
    return 0;
}
void Player::Play(Pcm p) {
    Stop();
    s_ = std::make_shared<Shared>();
    s_->p = std::move(p);
    HANDLE t = CreateThread(nullptr, 0, PlayThread, new std::shared_ptr<Shared>(s_), 0, nullptr);
    if (t) CloseHandle(t); else s_->over = s_->failed = true;
}
void Player::Stop() { if (s_) { s_->stop = true; s_.reset(); } }
bool Player::Playing() const { return s_ && !s_->over; }
int Player::At() const { return s_ && s_->began ? (int)std::min<ULONGLONG>(GetTickCount64() - s_->began, Ms(s_->p.size())) : 0; }
bool Player::Failed() const { return s_ && s_->failed; }

// ---------------------------------------------------------------- the voices of Windows
namespace {
template <class T> struct Com {
    T* p = nullptr;
    Com() {}
    Com(const Com&) = delete;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    T** operator&() { return &p; }
    explicit operator bool() const { return p != nullptr; }
};
struct ComOn { HRESULT r = CoInitializeEx(nullptr, COINIT_MULTITHREADED); ~ComOn() { if (SUCCEEDED(r)) CoUninitialize(); } };
const CLSID kSpVoice = {0x96749377, 0x3391, 0x11D2, {0x9E, 0xE3, 0x00, 0xC0, 0x4F, 0x79, 0x73, 0x96}};
const CLSID kSpStream = {0x715D9C59, 0x4442, 0x11D2, {0x96, 0x05, 0x00, 0xC0, 0x4F, 0x8E, 0xE6, 0x28}};
const CLSID kSpCategory = {0xA910187F, 0x0C7A, 0x45AC, {0x92, 0xCC, 0x59, 0xED, 0xAF, 0xB7, 0x7B, 0x53}};
const CLSID kSpToken = {0xEF411752, 0x3736, 0x4CB4, {0x9C, 0x8C, 0x8E, 0xF4, 0xCC, 0xB5, 0x8E, 0xFE}};
const GUID kWaveFormat = {0xC31ADBAE, 0x527F, 0x4FF5, {0xA2, 0x30, 0xF6, 0x2B, 0xB6, 0x1F, 0xF7, 0x0C}};
}  // namespace

std::vector<Voice> Voices() {
    ComOn com;
    std::vector<Voice> v;
    // the voices of SAPI, and the newer ones of Windows, which only the settings and Narrator list
    for (const wchar_t* where : {L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech\\Voices", L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices"}) {
        Com<ISpObjectTokenCategory> c;
        Com<IEnumSpObjectTokens> e;
        if (FAILED(CoCreateInstance(kSpCategory, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ISpObjectTokenCategory), (void**)&c)) || FAILED(c->SetId(where, FALSE)) || FAILED(c->EnumTokens(nullptr, nullptr, &e)) || !e) continue;
        for (;;) {
            Com<ISpObjectToken> t;
            if (e->Next(1, &t, nullptr) != S_OK || !t) break;
            Voice x;
            LPWSTR s = nullptr;
            if (SUCCEEDED(t->GetId(&s)) && s) { x.id = s; CoTaskMemFree(s); s = nullptr; }
            if (SUCCEEDED(t->GetStringValue(nullptr, &s)) && s) { x.name = s; CoTaskMemFree(s); s = nullptr; }
            Com<ISpDataKey> a;
            if (SUCCEEDED(t->OpenKey(L"Attributes", &a)) && a && SUCCEEDED(a->GetStringValue(L"Language", &s)) && s) {
                for (wchar_t* q = s; *q;) { wchar_t* end; long l = wcstol(q, &end, 16); if (l) x.langs.push_back((int)l); while (*end && *end != L';') ++end; q = *end ? end + 1 : end; }
                CoTaskMemFree(s);
            }
            if (!x.id.empty() && !x.name.empty()) v.push_back(x);
        }
    }
    return v;
}
bool SpeakTo(const std::wstring& id, int rate, const std::wstring& text, Pcm& out, const std::atomic<bool>& stop, std::wstring& err) {
    out.clear();
    ComOn com;
    const int kFrom = 22050;                          // what most voices speak at
    WAVEFORMATEX w = Wave();
    w.nSamplesPerSec = kFrom;
    w.nAvgBytesPerSec = kFrom * 2;
    Com<ISpVoice> v;
    Com<ISpObjectToken> t;
    Com<ISpStream> s;
    Com<IStream> m;
    HRESULT r = CoCreateInstance(kSpVoice, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ISpVoice), (void**)&v);
    if (SUCCEEDED(r)) r = CoCreateInstance(kSpToken, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ISpObjectToken), (void**)&t);
    if (SUCCEEDED(r)) r = t->SetId(nullptr, id.c_str(), FALSE);
    if (SUCCEEDED(r)) r = v->SetVoice(t.p);
    if (SUCCEEDED(r)) r = CoCreateInstance(kSpStream, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ISpStream), (void**)&s);
    if (SUCCEEDED(r)) r = CreateStreamOnHGlobal(nullptr, TRUE, &m);
    if (SUCCEEDED(r)) r = s->SetBaseStream(m.p, kWaveFormat, &w);
    if (SUCCEEDED(r)) r = v->SetOutput(s.p, FALSE);
    if (SUCCEEDED(r)) { v->SetRate(rate); v->SetVolume(100); r = v->Speak(text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML, nullptr); }
    if (SUCCEEDED(r)) while ((r = v->WaitUntilDone(100)) == S_FALSE) if (stop) { v->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr); return false; }
    v.p ? v->SetOutput(nullptr, FALSE) : 0;
    HGLOBAL g = nullptr;
    if (SUCCEEDED(r)) r = GetHGlobalFromStream(m.p, &g);
    STATSTG st{};
    if (SUCCEEDED(r)) r = m->Stat(&st, STATFLAG_NONAME);
    if (FAILED(r)) { wchar_t b[20]; swprintf(b, 20, L"%08X", (unsigned)r); err = std::wstring(L"The voice did not speak (") + b + L")."; return false; }
    Pcm p((size_t)st.cbSize.QuadPart / 2);
    if (const void* d = GlobalLock(g)) { memcpy(p.data(), d, p.size() * 2); GlobalUnlock(g); }
    int peak = 0;
    for (short x : p) peak = std::max(peak, std::abs((int)x));
    if (peak < 50) { err = L"The voice said nothing."; return false; }
    out = Resample(p, kFrom, kRate);
    return true;
}
static const struct { int lang; const wchar_t* name; } kLangs[] = {{0x439, L"Hindi"}, {0x445, L"Bangla"}, {0x446, L"Punjabi"}, {0x447, L"Gujarati"}, {0x448, L"Odia"}, {0x449, L"Tamil"}, {0x44A, L"Telugu"}, {0x44B, L"Kannada"}, {0x44C, L"Malayalam"}, {0x409, L"English"}};
int LangOf(const std::wstring& t) {
    size_t n[10] = {0};
    for (wchar_t c : t) if (c >= 0x900 && c < 0xD80) ++n[(c - 0x900) / 0x80]; else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) ++n[9];
    int best = 9;
    size_t most = 0;                                  // a few English words in a Kannada sentence do not make it English
    for (int i = 0; i < 9; ++i) if (n[i] > most) { most = n[i]; best = i; }
    if (!most && !n[9]) { for (wchar_t c : t) if (c >= '0' && c <= '9') return 0x409; return 0; }
    return best < 9 && most * 4 >= n[9] ? kLangs[best].lang : 0x409;
}
std::wstring LangName(int lang) { for (auto& l : kLangs) if ((l.lang & 0x3FF) == (lang & 0x3FF)) return l.name; return L"this language"; }
int VoiceFor(const std::vector<Voice>& v, int lang, const std::wstring& wanted) {
    int found = -1;
    bool best = false;
    for (size_t i = 0; i < v.size(); ++i) {
        if (lang && !v[i].Speaks(lang)) continue;
        if (v[i].id == wanted) return (int)i;
        bool india = false;                           // English as it is spoken in India first
        for (int l : v[i].langs) india |= l == 0x4009;
        if (found < 0 || (india && !best)) { found = (int)i; best = india; }
    }
    return found;
}

}  // namespace snd
