#include "recover.h"

#include <windows.h>

#include <algorithm>

#include "files.h"

namespace {

std::wstring g_folder, g_run;
HANDLE g_lock = INVALID_HANDLE_VALUE;   // open as long as this run lives; Windows removes the file with it
struct Mine { std::wstring file, next, when; int turn = 0; } g_mine[3];
const wchar_t* kNames[3] = {L"word", L"sheet", L"slides"};

std::wstring Note(int kind) { return g_folder + g_run + L"-" + kNames[kind] + L".ini"; }

std::wstring Now() {
    wchar_t t[64] = L"", d[64] = L"";
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, nullptr, nullptr, t, 64);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, nullptr, nullptr, d, 64, nullptr);
    return std::wstring(t) + L", " + d;
}

// Written with a mark for Unicode first, or the .ini functions would keep only the letters of one code page.
bool WriteNote(const std::wstring& ini, const std::vector<std::pair<const wchar_t*, std::wstring>>& v) {
    std::wstring s = L"\xFEFF[Copy]\r\n";
    for (auto& k : v) s += std::wstring(k.first) + L"=" + k.second + L"\r\n";
    std::string bytes((const char*)s.data(), s.size() * sizeof(wchar_t));
    std::wstring tmp = ini + L".tmp";
    return WriteWhole(tmp, {&bytes}) && TakePlace(tmp, ini);
}

std::wstring Get(const std::wstring& ini, const wchar_t* key) {
    wchar_t b[2048];
    GetPrivateProfileStringW(L"Copy", key, L"", b, 2048, ini.c_str());
    return b;
}

}  // namespace

void KeepStart(const std::wstring& folder) {
    g_folder = folder + L"\\";
    CreateDirectoryW(folder.c_str(), nullptr);
    FILETIME t;
    GetSystemTimeAsFileTime(&t);
    wchar_t b[64];
    swprintf(b, 64, L"%08lx%08lx-%lu", t.dwHighDateTime, t.dwLowDateTime, GetCurrentProcessId());
    g_run = b;
    g_lock = CreateFileW((g_folder + g_run + L".lock").c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
}

std::wstring KeepFile(int kind, const std::wstring& ext) {
    // two names in turn: the copy before stays until the new one is complete
    Mine& m = g_mine[kind];
    m.next = g_folder + g_run + L"-" + kNames[kind] + (m.turn ? L"2" : L"1") + ext;
    return m.next;
}

void KeepDone(int kind, const std::wstring& path, int page) {
    Mine& m = g_mine[kind];
    std::wstring old = m.file, name = m.next.substr(m.next.find_last_of(L'\\') + 1);
    m.file = m.next;
    m.when = Now();
    m.turn = !m.turn;
    if (WriteNote(Note(kind), {{L"File", name}, {L"Path", path}, {L"When", m.when}, {L"Kind", std::to_wstring(kind)}, {L"Page", std::to_wstring(page)}}))
        if (!old.empty() && old != m.file) DeleteFileW(old.c_str());
}

void KeepForget(int kind) {
    Mine& m = g_mine[kind];
    if (m.file.empty()) return;
    DeleteFileW(Note(kind).c_str());
    DeleteFileW(m.file.c_str());
    m = Mine();
}

std::wstring KeepTime(int kind) { return g_mine[kind].when; }

std::vector<Kept> KeptFound() {
    std::vector<Kept> out;
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((g_folder + L"*.ini").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        std::wstring n = f.cFileName;
        size_t cut = n.find_last_of(L'-');
        if (cut == std::wstring::npos) continue;
        std::wstring run = n.substr(0, cut), lock = g_folder + run + L".lock";
        if (run == g_run) continue;
        if (GetFileAttributesW(lock.c_str()) != INVALID_FILE_ATTRIBUTES && !DeleteFileW(lock.c_str())) continue;  // that run still lives
        if (GetFileAttributesW(lock.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
        Kept k;
        k.note = g_folder + n;
        std::wstring name = Get(k.note, L"File");
        k.path = Get(k.note, L"Path");
        k.when = Get(k.note, L"When");
        k.kind = std::min(2, std::max(0, _wtoi(Get(k.note, L"Kind").c_str())));
        k.page = _wtoi(Get(k.note, L"Page").c_str());
        k.file = g_folder + name;
        if (name.empty() || name.find_first_of(L"\\/:") != std::wstring::npos || GetFileAttributesW(k.file.c_str()) == INVALID_FILE_ATTRIBUTES) { DeleteFileW(k.note.c_str()); continue; }
        out.push_back(k);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    std::sort(out.begin(), out.end(), [](const Kept& a, const Kept& b) { return a.note < b.note; });
    return out;
}

void KeptDrop(const Kept& k) {
    DeleteFileW(k.note.c_str());
    DeleteFileW(k.file.c_str());
}

void KeepEnd() {
    for (int i = 0; i < 3; ++i) KeepForget(i);
    if (g_lock != INVALID_HANDLE_VALUE) CloseHandle(g_lock);
    g_lock = INVALID_HANDLE_VALUE;
}
