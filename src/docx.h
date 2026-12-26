// Reading and writing Word .docx files.
#pragma once
#include <string>

#include "model.h"

bool LoadDocx(const std::wstring& path, Document& d, std::wstring& error);
bool LoadDocxData(std::string data, Document& d, std::wstring& error);              // the bytes of such a file
bool SaveDocxData(const Document& d, std::string& data, std::wstring& error);      // d is left as it is
bool SaveDocx(Document& d, const std::wstring& path, std::wstring& error);
