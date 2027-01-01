// A video from pictures that stand still and a sound: H.264 and AAC in an .mp4 file, which every player, phone and website
// takes. The packing of picture and sound is done by Media Foundation, a part of Windows that is missing in the editions with
// N in their name; it is loaded only here, so everything else works without it.
#pragma once
#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace vid {

const int kFps = 10;                                  // the pictures stand still; more would only make it slower
struct Picture { int w = 0, h = 0, id = 0; std::vector<unsigned char> nv12; };
// Draws into a picture of this size. w and h are even.
Picture Draw(int w, int h, const std::function<void(HDC, const RECT&)>& draw);
void SizeFor(double ratio, int height, int& w, int& h);

class Writer {
public:
    Writer();
    ~Writer();                                        // without Close the unfinished file is deleted
    bool Open(const std::wstring& path, int w, int h, std::wstring& err);
    // Shows the picture for one tenth of a second, with this sound (4800 samples)
    bool Put(const Picture& p, const short* sound, std::wstring& err);
    bool Close(std::wstring& err);
    struct Parts;
private:
    std::unique_ptr<Parts> d_;
};

// What is in a finished file, read by ourselves.
struct Info { bool picture = false, sound = false; double pictureSeconds = 0, soundSeconds = 0; int w = 0, h = 0; long long pictures = 0, bytes = 0, soundBytes = 0; std::string pictureKind, soundKind; };
bool Look(const std::wstring& path, Info& i);
std::wstring Missing();                               // "" or why this Windows cannot make videos; takes a moment

}  // namespace vid
