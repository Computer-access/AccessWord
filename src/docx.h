// Reading and writing Word .docx files.
#pragma once
#include <string>

#include "model.h"

bool LoadDocx(const std::wstring& path, Document& d, std::wstring& error);
bool SaveDocx(Document& d, const std::wstring& path, std::wstring& error);
