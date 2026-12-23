// Charts: read Word chart parts, write new ones, describe them in words.
#pragma once
#include <string>

#include "model.h"

bool ParseChartXml(const std::string& xml, Chart& c);
std::string ChartXml(const Chart& c);
std::string ChartDrawingRun(const Chart& c, const std::string& rid, int docPrId);
std::wstring ChartTypeName(int type);
std::wstring ChartSummary(const Chart& c);
std::wstring ChartShortDescription(const Chart& c);
// Data as text: first line "Category, Series 1, Series 2", then one line per category.
std::wstring ChartToText(const Chart& c);
bool ChartFromText(const std::wstring& text, Chart& c, std::wstring& error);
std::wstring FormatNumber(double v);
