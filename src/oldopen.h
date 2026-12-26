// Opening any Office file: the newer ones, the older ones (.doc, .xls, .ppt) and those locked with a password.
#pragma once
#include <string>

#include "zip.h"

enum OfficeKind { OFFICE_WORD, OFFICE_SHEET, OFFICE_SLIDES };
extern const wchar_t* const kCancelled;  // as the error: the password window was closed, so there is nothing to say

// The file as the parts of a new one. An old file is turned into them in memory and is never changed.
bool OpenOffice(const std::wstring& path, OfficeKind kind, zipx::Reader& z, std::wstring& err, Origin& from);
// What the user should hear once after opening such a file; "" for a usual one.
std::wstring OriginWords(const Origin& from, OfficeKind kind);
// The things of an old file that could not come along, as a text for a message; "" when all came.
std::wstring LostWords(const Origin& from);
// File > Password: a new password for this file, or none. true: something was changed.
bool ChangePassword(Origin& from, void* owner);
