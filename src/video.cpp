#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include "video.h"

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace vid {

// ---------------------------------------------------------------- pictures
void SizeFor(double ratio, int height, int& w, int& h) {
    int wide = height * 16 / 9;
    h = height;
    w = (int)std::lround(height * ratio);
    if (w > wide) { w = wide; h = (int)std::lround(wide / ratio); }
    w = std::max(320, (w + 1) / 2 * 2);
    h = std::max(180, (h + 1) / 2 * 2);
}
Picture Draw(int w, int h, const std::function<void(HDC, const RECT&)>& draw) {
    Picture p;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    unsigned char* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0);
    if (!bm) { DeleteDC(dc); return p; }
    HGDIOBJ old = SelectObject(dc, bm);
    RECT r{0, 0, w, h};
    FillRect(dc, &r, (HBRUSH)GetStockObject(BLACK_BRUSH));
    draw(dc, r);
    GdiFlush();
    static std::atomic<int> count{0};
    p.id = ++count;
    p.w = w;
    p.h = h;
    p.nv12.resize((size_t)w * h * 3 / 2);
    unsigned char *y = p.nv12.data(), *c = y + (size_t)w * h;
    for (int j = 0; j < h; ++j) {                     // BT.709, 16 to 235
        const unsigned char* s = bits + (size_t)j * w * 4;
        for (int i = 0; i < w; ++i, s += 4) *y++ = (unsigned char)((s[2] * 11966 + s[1] * 40254 + s[0] * 4064 + 1081344) >> 16);
    }
    for (int j = 0; j < h; j += 2) for (int i = 0; i < w; i += 2) {
        const unsigned char *a = bits + ((size_t)j * w + i) * 4, *b = a + (size_t)w * 4;
        int B = a[0] + a[4] + b[0] + b[4], G = a[1] + a[5] + b[1] + b[5], R = a[2] + a[6] + b[2] + b[6];
        *c++ = (unsigned char)((-6596 * R - 22189 * G + 28785 * B + (128 << 18) + (1 << 17)) >> 18);
        *c++ = (unsigned char)((28785 * R - 26145 * G - 2640 * B + (128 << 18) + (1 << 17)) >> 18);
    }
    SelectObject(dc, old);
    DeleteObject(bm);
    DeleteDC(dc);
    return p;
}

// ---------------------------------------------------------------- Media Foundation, loaded when it is needed
namespace {
template <class T> struct Com {
    T* p = nullptr;
    Com() {}
    Com(const Com&) = delete;
    ~Com() { Drop(); }
    void Drop() { if (p) p->Release(); p = nullptr; }
    T* operator->() const { return p; }
    T** operator&() { return &p; }
};
const GUID kMajor = {0x48EBA18E, 0xF8C9, 0x4687, {0xBF, 0x11, 0x0A, 0x74, 0xC9, 0xF9, 0x6A, 0x8F}};
const GUID kSub = {0xF7E34C9A, 0x42E8, 0x4714, {0xB7, 0x4B, 0xCB, 0x29, 0xD7, 0x2C, 0x35, 0xE5}};
const GUID kVideo = {0x73646976, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
const GUID kAudio = {0x73647561, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};
GUID Four(DWORD d) { return {d, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}}; }
const GUID kBitrate = {0x20332624, 0xFB0D, 0x4D9E, {0xBD, 0x0D, 0xCB, 0xF6, 0x78, 0x6C, 0x10, 0x2E}};
const GUID kSize = {0x1652C33D, 0xD6B2, 0x4012, {0xB8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xA3, 0x7D}};
const GUID kRateOf = {0xC459A2E8, 0x3D2C, 0x4E44, {0xB1, 0x32, 0xFE, 0xE5, 0x15, 0x6C, 0x7B, 0xB0}};
const GUID kAspect = {0xC6376A1E, 0x8D0A, 0x4027, {0xBE, 0x45, 0x6D, 0x9A, 0x0A, 0xD3, 0x9B, 0xB6}};
const GUID kInterlace = {0xE2724BB8, 0xE676, 0x4806, {0xB4, 0xB2, 0xA8, 0xD6, 0xEF, 0xB4, 0x4C, 0xCD}};
const GUID kProfile = {0xAD76A80B, 0x2D5C, 0x4E0B, {0xB3, 0x75, 0x64, 0xE5, 0x20, 0x13, 0x70, 0x36}};
const GUID kStride = {0x644B4E48, 0x1E02, 0x4516, {0xB0, 0xEB, 0xC0, 0x1C, 0xA9, 0xD4, 0x9A, 0xC6}};
const GUID kMatrix = {0x3E23D450, 0x2C75, 0x4D25, {0xA0, 0x0E, 0xB9, 0x16, 0x70, 0xD1, 0x23, 0x27}};
const GUID kPrimaries = {0xDBFBE4D7, 0x0740, 0x4EE0, {0x81, 0x92, 0x85, 0x0A, 0xB0, 0xE2, 0x19, 0x35}};
const GUID kTransfer = {0x5FB0FCE9, 0xBE5C, 0x4935, {0xA8, 0x11, 0xEC, 0x83, 0x8F, 0x8E, 0xED, 0x93}};
const GUID kRange = {0xC21B8EE5, 0xB956, 0x4071, {0x8D, 0xAF, 0x32, 0x5E, 0xDF, 0x5C, 0xAB, 0x11}};
const GUID kBits = {0xF2DEB57F, 0x40FA, 0x4764, {0xAA, 0x33, 0xED, 0x4F, 0x2D, 0x1F, 0xF6, 0x69}};
const GUID kSamples = {0x5FAEEAE7, 0x0290, 0x4C31, {0x9E, 0x8A, 0xC5, 0x34, 0xF6, 0x8D, 0x9D, 0xBA}};
const GUID kChannels = {0x37E48BF5, 0x645E, 0x4C5B, {0x89, 0xDE, 0xAD, 0xA9, 0xE2, 0x9B, 0x69, 0x6A}};
const GUID kBytes = {0x1AAB75C8, 0xCFEF, 0x451C, {0xAB, 0x95, 0xAC, 0x03, 0x4B, 0x8E, 0x17, 0x31}};
const GUID kBlock = {0x322DE230, 0x9EEB, 0x43BD, {0xAB, 0x7A, 0xFF, 0x41, 0x22, 0x51, 0x54, 0x1D}};
const GUID kIndependent = {0xC9173739, 0x5E56, 0x461C, {0xB7, 0x13, 0x46, 0xFB, 0x99, 0x5C, 0xB9, 0x5F}};

struct Api {
    HRESULT(WINAPI* start)(ULONG, DWORD) = nullptr;
    HRESULT(WINAPI* stop)() = nullptr;
    HRESULT(WINAPI* type)(IMFMediaType**) = nullptr;
    HRESULT(WINAPI* sample)(IMFSample**) = nullptr;
    HRESULT(WINAPI* buffer)(DWORD, IMFMediaBuffer**) = nullptr;
    HRESULT(WINAPI* writer)(LPCWSTR, IMFByteStream*, IMFAttributes*, IMFSinkWriter**) = nullptr;
    bool ok = false;
    Api() {
        HMODULE a = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), b = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!a || !b) return;
        auto get = [](HMODULE m, const char* n, auto& f) { f = (std::remove_reference_t<decltype(f)>)(void*)GetProcAddress(m, n); return f != nullptr; };
        ok = get(a, "MFStartup", start) & get(a, "MFShutdown", stop) & get(a, "MFCreateMediaType", type) & get(a, "MFCreateSample", sample) & get(a, "MFCreateMemoryBuffer", buffer) & get(b, "MFCreateSinkWriterFromURL", writer);
    }
};
Api& Mf() { static Api a; return a; }
const wchar_t* kMissing = L"This Windows has no part that can make a video. It is left out in the editions of Windows with N in their name. Add it in Windows Settings: System, Optional features, View features, Media Feature Pack; then restart the computer. Your recordings are kept.";
std::wstring Code(HRESULT r) { wchar_t b[20]; swprintf(b, 20, L"%08X", (unsigned)r); return b; }
UINT64 Pair(UINT32 a, UINT32 b) { return ((UINT64)a << 32) | b; }
}  // namespace

struct Writer::Parts {
    std::wstring path;
    Com<IMFSinkWriter> w;
    DWORD video = 0, audio = 0;
    long long at = 0;                                 // tenths of a second
    int last = 0;                                     // the picture that is in the buffer
    Com<IMFMediaBuffer> pic;
    HRESULT com = E_FAIL;
    bool mf = false, closed = false;
    HRESULT Begin(int wide, int high) {
        Api& f = Mf();
        com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        HRESULT r = f.start(MF_VERSION, 0);           // MFSTARTUP_FULL
        mf = SUCCEEDED(r);
        if (FAILED(r)) return r;
        if (FAILED(r = f.writer(path.c_str(), nullptr, nullptr, &w))) return r;
        auto video4 = [&](IMFMediaType* t, DWORD sub) {
            t->SetGUID(kMajor, kVideo);
            t->SetGUID(kSub, Four(sub));
            t->SetUINT64(kSize, Pair(wide, high));
            t->SetUINT64(kRateOf, Pair(kFps, 1));
            t->SetUINT64(kAspect, Pair(1, 1));
            t->SetUINT32(kInterlace, 2);              // progressive
            t->SetUINT32(kMatrix, 1);                 // BT.709
            t->SetUINT32(kPrimaries, 2);
            t->SetUINT32(kTransfer, 5);
            t->SetUINT32(kRange, 2);
        };
        auto audio4 = [&](IMFMediaType* t) {
            t->SetGUID(kMajor, kAudio);
            t->SetUINT32(kBits, 16);
            t->SetUINT32(kSamples, 48000);
            t->SetUINT32(kChannels, 1);
        };
        Com<IMFMediaType> vo, vi, ao, ai;
        if (FAILED(r = f.type(&vo)) || FAILED(r = f.type(&vi)) || FAILED(r = f.type(&ao)) || FAILED(r = f.type(&ai))) return r;
        video4(vo.p, 0x34363248);                     // H264
        vo->SetUINT32(kBitrate, (UINT32)(wide * high * 1.1));  // the most; pictures that stand still need far less
        vo->SetUINT32(kProfile, 77);                  // Main
        if (FAILED(r = w->AddStream(vo.p, &video))) return r;
        video4(vi.p, 0x3231564E);                     // NV12
        vi->SetUINT32(kStride, wide);
        vi->SetUINT32(kIndependent, 1);
        if (FAILED(r = w->SetInputMediaType(video, vi.p, nullptr))) return r;
        audio4(ao.p);
        ao->SetGUID(kSub, Four(0x1610));              // AAC
        ao->SetUINT32(kBytes, 16000);
        if (FAILED(r = w->AddStream(ao.p, &audio))) return r;
        audio4(ai.p);
        ai->SetGUID(kSub, Four(1));                   // PCM
        ai->SetUINT32(kBlock, 2);
        ai->SetUINT32(kBytes, 96000);
        if (FAILED(r = w->SetInputMediaType(audio, ai.p, nullptr))) return r;
        return w->BeginWriting();
    }
    HRESULT Buffer(const void* data, size_t n, Com<IMFMediaBuffer>& b) {
        HRESULT r = Mf().buffer((DWORD)n, &b);
        BYTE* to = nullptr;
        if (FAILED(r) || FAILED(r = b->Lock(&to, nullptr, nullptr))) return r;
        memcpy(to, data, n);
        b->Unlock();
        return b->SetCurrentLength((DWORD)n);
    }
    HRESULT Send(DWORD stream, IMFMediaBuffer* b) {
        Com<IMFSample> s;
        HRESULT r = Mf().sample(&s);
        const LONGLONG tenth = 1000000;
        if (SUCCEEDED(r)) r = s->AddBuffer(b);
        if (SUCCEEDED(r)) r = s->SetSampleTime(at * tenth);
        if (SUCCEEDED(r)) r = s->SetSampleDuration(tenth);
        return SUCCEEDED(r) ? w->WriteSample(stream, s.p) : r;
    }
};
Writer::Writer() : d_(new Parts) {}
Writer::~Writer() {
    d_->pic.Drop();
    d_->w.Drop();
    if (d_->mf) Mf().stop();
    if (SUCCEEDED(d_->com)) CoUninitialize();
    if (!d_->closed && !d_->path.empty()) DeleteFileW(d_->path.c_str());
}
bool Writer::Open(const std::wstring& path, int w, int h, std::wstring& err) {
    if (!Mf().ok) { err = kMissing; return false; }
    HANDLE t = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (t == INVALID_HANDLE_VALUE) { err = L"The video cannot be written there. Choose another folder, for example Videos or Documents."; return false; }
    CloseHandle(t);
    d_->path = path;
    HRESULT r = d_->Begin(w, h);
    if (SUCCEEDED(r)) return true;
    bool none = r == E_NOTIMPL || r == MF_E_TOPO_CODEC_NOT_FOUND || r == MF_E_TRANSFORM_TYPE_NOT_SET || r == REGDB_E_CLASSNOTREG || r == MF_E_INVALIDMEDIATYPE || r == MF_E_NOT_FOUND || r == MF_E_UNSUPPORTED_BYTESTREAM_TYPE;
    err = none ? std::wstring(kMissing) + L" (" + Code(r) + L")" : L"Windows could not begin the video (" + Code(r) + L"). Your recordings are kept.";
    return false;
}
bool Writer::Put(const Picture& p, const short* sound, std::wstring& err) {
    HRESULT r = S_OK;
    if (d_->last != p.id || !d_->pic.p) { d_->pic.Drop(); r = d_->Buffer(p.nv12.data(), p.nv12.size(), d_->pic); d_->last = p.id; }
    Com<IMFMediaBuffer> a;
    if (SUCCEEDED(r)) r = d_->Buffer(sound, 48000 / kFps * 2, a);
    if (SUCCEEDED(r)) r = d_->Send(d_->audio, a.p);
    if (SUCCEEDED(r)) r = d_->Send(d_->video, d_->pic.p);
    ++d_->at;
    if (SUCCEEDED(r)) return true;
    err = r == HRESULT_FROM_WIN32(ERROR_DISK_FULL) || r == (HRESULT)0x80030070 ? L"The disk is full. No video was made. Your recordings are kept." : L"Windows stopped making the video (" + Code(r) + L"). Your recordings are kept.";
    return false;
}
bool Writer::Close(std::wstring& err) {
    HRESULT r = d_->w->Finalize();
    d_->pic.Drop();
    d_->w.Drop();
    if (FAILED(r)) { err = L"Windows could not finish the video (" + Code(r) + L"). Your recordings are kept."; return false; }
    d_->closed = true;
    return true;
}
std::wstring Missing() {
    if (!Mf().ok) return kMissing;
    wchar_t dir[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, dir);
    Writer w;                                         // deletes its file
    std::wstring err;
    w.Open(std::wstring(dir) + L"office-video-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L".mp4", 640, 360, err);
    return err;
}

// ---------------------------------------------------------------- looking into the finished file
namespace {
struct Box { std::string kind; size_t from, to; };
unsigned long long Num(const std::string& d, size_t at, int n) { unsigned long long v = 0; for (int i = 0; i < n; ++i) v = v << 8 | (at + i < d.size() ? (unsigned char)d[at + i] : 0); return v; }
std::vector<Box> Boxes(const std::string& d, size_t a, size_t b) {
    std::vector<Box> v;
    while (a + 8 <= b) {
        unsigned long long n = Num(d, a, 4);
        size_t head = 8;
        if (n == 1) { n = Num(d, a + 8, 8); head = 16; }
        if (n == 0) n = b - a;
        if (n < head || n > b - a) break;
        v.push_back({d.substr(a + 4, 4), a + head, a + (size_t)n});
        a += (size_t)n;
    }
    return v;
}
bool Find(const std::string& d, const std::vector<Box>& v, const char* kind, Box& out) { for (auto& b : v) if (b.kind == kind) { out = b; return true; } return false; }
bool Way(const std::string& d, Box at, std::initializer_list<const char*> way, Box& out) { for (auto k : way) if (!Find(d, Boxes(d, at.from, at.to), k, at)) return false; out = at; return true; }
}  // namespace
bool Look(const std::wstring& path, Info& i) {
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER z{};
    GetFileSizeEx(f, &z);
    i.bytes = z.QuadPart;
    std::string moov;
    for (long long at = 0; at + 8 <= i.bytes;) {      // only the table of contents is read, not the pictures
        unsigned char b[16];
        DWORD got = 0;
        LARGE_INTEGER q;
        q.QuadPart = at;
        if (!SetFilePointerEx(f, q, nullptr, FILE_BEGIN) || !ReadFile(f, b, 16, &got, nullptr) || got < 8) break;
        std::string h((char*)b, got);
        long long n = (long long)Num(h, 0, 4);
        if (n == 1) n = (long long)Num(h, 8, 8);
        if (n == 0) n = i.bytes - at;
        if (n < 8) break;
        if (h.compare(4, 4, "moov") == 0 && n < 200000000 && at + n <= i.bytes) {
            moov.resize((size_t)n);
            SetFilePointerEx(f, q, nullptr, FILE_BEGIN);
            if (!ReadFile(f, &moov[0], (DWORD)n, &got, nullptr) || got != n) moov.clear();
        }
        at += n;
    }
    CloseHandle(f);
    if (moov.empty()) return false;
    for (auto& t : Boxes(moov, 8, moov.size())) {
        if (t.kind != "trak") continue;
        Box md, hd, sd, sz;
        if (!Way(moov, t, {"mdia", "mdhd"}, md) || !Way(moov, t, {"mdia", "hdlr"}, hd) || !Way(moov, t, {"mdia", "minf", "stbl", "stsd"}, sd) || !Way(moov, t, {"mdia", "minf", "stbl", "stsz"}, sz)) continue;
        bool big = moov[md.from] == 1;
        double scale = (double)Num(moov, md.from + (big ? 20 : 12), 4), len = (double)Num(moov, md.from + (big ? 24 : 16), big ? 8 : 4);
        long long each = (long long)Num(moov, sz.from + 4, 4), n = (long long)Num(moov, sz.from + 8, 4), bytes = each * n;
        if (!each) for (long long k = 0; k < n; ++k) bytes += (long long)Num(moov, sz.from + 12 + (size_t)k * 4, 4);
        std::string kind = moov.substr(hd.from + 8, 4), codec = moov.substr(sd.from + 12, 4);
        double sec = scale > 0 ? len / scale : 0;
        if (kind == "vide" && n > 0) { i.picture = true; i.pictureSeconds = sec; i.pictures = n; i.pictureKind = codec; i.w = (int)Num(moov, sd.from + 8 + 32, 2); i.h = (int)Num(moov, sd.from + 8 + 34, 2); }
        if (kind == "soun" && n > 0) { i.sound = true; i.soundSeconds = sec; i.soundKind = codec; i.soundBytes = bytes; }
    }
    return true;
}

}  // namespace vid
