// Reading and writing files without stopping the window. A file on a network, on a memory stick or in a
// cloud folder can take long to answer, or never answer. The work is done on a thread of its own; meanwhile
// the window still answers the screen reader, tells that it is waiting, and Escape gives up on reading.
#pragma once
#include <string>
#include <vector>

bool ReadWhole(const std::wstring& path, std::string& out);              // up to 2 GB
bool ReadStart(const std::wstring& path, void* to, unsigned n, unsigned& got);  // the first bytes
bool WriteWhole(const std::wstring& path, const std::vector<const std::string*>& parts);  // and down to the disk
// The finished file takes the place of the old one. A virus scanner or a cloud program may hold the old
// file for a moment, so it is tried for two seconds.
bool TakePlace(const std::wstring& from, const std::wstring& to);
void FilesStart(void (*say)(const std::wstring&));                       // called once on the thread of the windows
