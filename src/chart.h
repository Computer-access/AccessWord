// Charts: read Word chart parts, write new ones, describe them in words.
#pragma once
#include <string>

#include "model.h"

bool ParseChartXml(const std::string& xml, Chart& c);
std::string ChartXml(const Chart& c);
struct ChartRefs { std::string cats; std::vector<std::string> names, vals; };  // where the data stands, "Sheet1!$A$2:$A$5"; "" for none
std::string ChartXmlFor(const Chart& c, const ChartRefs& r);                   // for a chart in a workbook
std::string ChartDrawingRun(const Chart& c, const std::string& rid, int docPrId);
std::wstring ChartTypeName(int type);
std::wstring ChartSummary(const Chart& c);
std::wstring ChartShortDescription(const Chart& c);
// Data as text: first line "Category, Series 1, Series 2", then one line per category.
std::wstring ChartToText(const Chart& c);
bool ChartFromText(const std::wstring& text, Chart& c, std::wstring& error);
std::wstring FormatNumber(double v);
