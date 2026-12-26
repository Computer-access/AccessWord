// A picture on the clipboard, as the bytes of a PNG file.
#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <string>
using std::max;
using std::min;
#include <gdiplus.h>

std::string PngFromClipboard() {
    static ULONG_PTR token;
    if (!token) { Gdiplus::GdiplusStartupInput in; Gdiplus::GdiplusStartup(&token, &in, nullptr); }
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HBITMAP b = (HBITMAP)GetClipboardData(CF_BITMAP)) {
        Gdiplus::Bitmap m(b, nullptr);
        static const CLSID png = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
        IStream* st = nullptr;
        if (m.GetLastStatus() == Gdiplus::Ok && CreateStreamOnHGlobal(nullptr, TRUE, &st) == S_OK) {
            HGLOBAL g = nullptr;
            STATSTG z;
            if (m.Save(st, &png, nullptr) == Gdiplus::Ok && GetHGlobalFromStream(st, &g) == S_OK && st->Stat(&z, STATFLAG_NONAME) == S_OK) {
                out.assign((const char*)GlobalLock(g), (size_t)z.cbSize.QuadPart);
                GlobalUnlock(g);
            }
            st->Release();
        }
    }
    CloseClipboard();
    return out;
}
