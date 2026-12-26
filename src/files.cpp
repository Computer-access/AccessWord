#include "files.h"

#include <windows.h>

#include <algorithm>
#include <functional>
#include <memory>

namespace {

DWORD g_window;                       // the thread of the windows
void (*g_say)(const std::wstring&);

struct Job {
    std::function<bool()> work;
    bool ok = false;
};
DWORD WINAPI Run(LPVOID p) {
    std::unique_ptr<std::shared_ptr<Job>> j((std::shared_ptr<Job>*)p);
    (*j)->ok = (*j)->work();
    return 0;
}

// Runs the work on another thread and waits. Only messages sent from other programs (the screen reader) are
// answered meanwhile, no keys, so nothing else can begin. stopped: Escape was pressed; the work may go on by
// itself, so it owns everything it uses.
bool Wait(const std::function<bool()>& work, const wchar_t* waiting, bool mayStop, bool* stopped = nullptr) {
    if (GetCurrentThreadId() != g_window) return work();
    auto job = std::make_shared<Job>();
    job->work = work;
    HANDLE t = CreateThread(nullptr, 0, Run, new std::shared_ptr<Job>(job), 0, nullptr);
    if (!t) return work();
    ULONGLONG begin = GetTickCount64(), said = begin;
    GetAsyncKeyState(VK_ESCAPE);
    bool done = false;
    for (;;) {
        DWORD r = MsgWaitForMultipleObjectsEx(1, &t, 100, QS_SENDMESSAGE, 0);
        if (r == WAIT_OBJECT_0) { done = true; break; }
        MSG m;
        PeekMessageW(&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
        ULONGLONG now = GetTickCount64();
        if (now - said > (said == begin ? 2500u : 10000u)) {
            said = now;
            if (g_say) g_say(std::wstring(waiting) + (mayStop ? L" Escape stops waiting." : L""));
        }
        if (mayStop && now - begin > 1000 && (GetAsyncKeyState(VK_ESCAPE) & 0x8001)) {
            DWORD owner = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &owner);
            if (owner == GetCurrentProcessId()) { if (stopped) *stopped = true; break; }
        }
    }
    CloseHandle(t);
    return done && job->ok;
}

}  // namespace

void FilesStart(void (*say)(const std::wstring&)) {
    g_window = GetCurrentThreadId();
    g_say = say;
}

bool ReadWhole(const std::wstring& path, std::string& out) {
    auto data = std::make_shared<std::string>();
    bool ok = Wait([path, data]() {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size;
        if (!GetFileSizeEx(h, &size) || size.QuadPart > 0x7FFFFFFF) { CloseHandle(h); return false; }
        data->resize((size_t)size.QuadPart);
        size_t done = 0;
        DWORD got = 0;
        while (done < data->size() && ReadFile(h, &(*data)[done], (DWORD)std::min<size_t>(data->size() - done, 1 << 22), &got, nullptr) && got) done += got;
        CloseHandle(h);
        return done == data->size();
    }, L"Still waiting for the file.", true);
    if (ok) out = std::move(*data);
    return ok;
}

bool ReadStart(const std::wstring& path, void* to, unsigned n, unsigned& got) {
    auto data = std::make_shared<std::string>(n, '\0');
    auto len = std::make_shared<DWORD>(0);
    bool ok = Wait([path, data, len]() {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        ReadFile(h, &(*data)[0], (DWORD)data->size(), len.get(), nullptr);
        CloseHandle(h);
        return true;
    }, L"Still waiting for the file.", true);
    got = ok ? (unsigned)*len : 0;
    if (ok) memcpy(to, data->data(), got);
    return ok;
}

bool WriteWhole(const std::wstring& path, const std::vector<const std::string*>& parts) {
    return Wait([&path, &parts]() {
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h == INVALID_HANDLE_VALUE) return false;
        bool ok = true;
        for (const std::string* part : parts)
            for (size_t done = 0; ok && done < part->size();) {
                DWORD w = 0, want = (DWORD)std::min<size_t>(part->size() - done, 1 << 22);
                ok = WriteFile(h, part->data() + done, want, &w, nullptr) && w == want;
                done += w;
            }
        if (ok) FlushFileBuffers(h);  // the old file goes only when the new one is on the disk
        CloseHandle(h);
        return ok;
    }, L"Still saving.", false);
}

bool TakePlace(const std::wstring& from, const std::wstring& to) {
    return Wait([&from, &to]() {
        for (int i = 0;; ++i) {
            if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
            DWORD e = GetLastError();
            if (i >= 10 || (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED && e != ERROR_LOCK_VIOLATION && e != ERROR_USER_MAPPED_FILE)) return false;
            DWORD a = GetFileAttributesW(to.c_str());
            if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY)) return false;
            Sleep(200);
        }
    }, L"Still saving.", false);
}
