#include "oldopen.h"

#include <windows.h>

#include "app.h"
#include "files.h"
#include "oldfile.h"
#include "xml.h"

const wchar_t* const kCancelled = L"\1";

static bool AskPassword(const std::wstring& path, bool again, std::string& pw) {
    std::wstring name = path.substr(path.find_last_of(L"\\/") + 1), v;
    if (!PromptPassword(L"Password", again ? L"The password is not right. Capital and small letters matter. Password of " + name + L":" : L"This file is locked. Password of " + name + L":", v, nullptr)) return false;
    pw = WideToUtf8(v);
    return true;
}
bool OpenOffice(const std::wstring& path, OfficeKind kind, zipx::Reader& z, std::wstring& err, Origin& from) {
    static const wchar_t* what[3] = {L"It is not a Word document, or it is damaged.", L"It is not an Excel workbook, or it is damaged.", L"It is not a PowerPoint presentation, or it is damaged."};
    from = Origin();
    std::string data;
    if (!ReadWhole(path, data)) { err = L"The file could not be read. It may be open in another program."; return false; }
    if (data.empty()) { err = L"The file is empty."; return false; }
    if (data.compare(0, 2, "PK") == 0) {
        if (z.OpenData(std::move(data))) return true;
        err = what[kind];
        return false;
    }
    old::Result r;
    old::Store s;
    if (data.compare(0, 8, "\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1") != 0) {
        if (kind != OFFICE_SHEET || !old::FromWeb(data, r)) { err = what[kind]; return false; }
        from.web = true;
    } else if (!s.Open(std::move(data))) { err = L"It is damaged."; return false; }
    else if (s.Has("EncryptedPackage")) {
        std::string pw = "VelvetSweatshop", file;          // Excel uses this one itself when a book is only protected
        bool wrong = false;
        for (int n = 0; !old::OpenLocked(s, pw, file, wrong); ++n) {
            if (!wrong && n) { err = L"It is locked in a way that cannot be opened here."; return false; }
            if (!AskPassword(path, n > 0, pw)) { err = kCancelled; return false; }
        }
        from.password = pw == "VelvetSweatshop" ? "" : pw;
        if (z.OpenData(std::move(file))) return true;
        err = L"It is locked in a way that cannot be opened here.";
        return false;
    } else {
        std::string pw;
        for (int n = 0;; ++n) {
            r = old::Result();
            if (kind == OFFICE_WORD ? old::FromDoc(s, pw, r) : kind == OFFICE_SHEET ? old::FromXls(s, pw, r) : old::FromPpt(s, pw, r)) break;
            if (!r.password || !r.error.empty()) { err = r.error.empty() ? what[kind] : Utf8ToWide(r.error); return false; }
            if (!AskPassword(path, n > 0, pw)) { err = kCancelled; return false; }
        }
        from.password = pw;
    }
    from.old = true;
    for (auto& l : r.lost) from.lost.push_back(Utf8ToWide(l));
    zipx::Writer w;
    for (auto& p : r.parts) w.Add(p.first, p.second);
    r.parts.clear();
    if (z.OpenData(w.Bytes())) return true;
    err = what[kind];
    return false;
}
std::wstring OriginWords(const Origin& f, OfficeKind kind) {
    std::wstring s;
    static const wchar_t* name[3] = {L"a Word document (.docx)", L"an Excel workbook (.xlsx)", L"a PowerPoint presentation (.pptx)"};
    if (f.old) s = std::wstring(f.web ? L"This file is a web page inside." : L"This is an old kind of file.") + L" Ctrl+S saves it as " + name[kind] + L" beside it. The old file stays as it is.";
    if (!f.password.empty()) s += (s.empty() ? L"" : L" ") + std::wstring(L"The file has a password. Saving keeps it.");
    return s;
}
std::wstring LostWords(const Origin& f) {
    if (f.lost.empty()) return L"";
    std::wstring s = f.lost.size() == 1 ? L"One thing of this old file cannot come along here:\r\n" : std::to_wstring(f.lost.size()) + L" things of this old file cannot come along here:\r\n";
    for (auto& l : f.lost) s += L"\r\n" + l + (l == f.lost.back() ? L"." : L",");
    return s + L"\r\n\r\nThey stay in the old file, which is not changed.";
}
bool ChangePassword(Origin& f, void* owner) {
    HWND h = (HWND)owner;
    std::wstring a, b;
    if (!PromptPassword(L"Password", f.password.empty() ? L"New password for this file. Without it nobody can open the file, and it cannot be found again. Leave it empty for none:" : L"The file has a password. Type a new one, or leave it empty to take it away:", a, h)) return false;
    if (a.empty()) { if (f.password.empty()) return false; f.password.clear(); return true; }
    if (!PromptPassword(L"Password", L"Type the same password once more:", b, h)) return false;
    if (a != b) { Msg(L"The two passwords are not the same. Nothing was changed.", MB_ICONWARNING, h); return false; }
    f.password = WideToUtf8(a);
    return true;
}
