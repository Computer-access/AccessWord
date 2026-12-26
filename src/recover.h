// Work that is not saved yet. Every minute a changed document is copied to a folder of the program, also when
// Windows restarts for an update. If the program ended without saving, for whatever reason, the next start
// finds the copy and offers it.
#pragma once
#include <string>
#include <vector>

enum KeptKind { KEPT_WORD = 0, KEPT_SHEET, KEPT_SLIDES };

struct Kept {
    std::wstring note;            // the .ini that describes the copy
    std::wstring file;            // the copy
    std::wstring path;            // the document it belongs to, empty when it never had a name
    std::wstring when;            // "10:32, 26 December"
    int kind = KEPT_WORD, page = 0;
};

void KeepStart(const std::wstring& folder);                        // this run's name in the folder
std::wstring KeepFile(int kind, const std::wstring& ext);         // where to write the copy (complete, then KeepDone)
void KeepDone(int kind, const std::wstring& path, int page);       // the copy is written: it is the one to offer
void KeepForget(int kind);                                         // saved, or closed without wanting it
std::wstring KeepTime(int kind);                                   // when the last copy was made, "" when there is none
std::vector<Kept> KeptFound();                                     // of runs that are over
void KeptDrop(const Kept& k);
void KeepEnd();
