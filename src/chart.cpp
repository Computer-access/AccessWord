#include "chart.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

#include "xdom.h"
#include "xml.h"

// ---------------------------------------------------------------- reading
bool ParseChartXml(const std::string& xml, Chart& c) {
    c = Chart();
    XmlReader r(xml);
    XTok t;
    std::vector<std::string> stack;
    bool typeFound = false, inChartTitle = false;
    size_t titleDepth = 0;
    int series = -1;
    enum { NONE, TX, CAT, VAL } area = NONE;
    int pt = -1;
    bool inV = false;
    std::string title;
    auto setType = [&](int ty) { if (!typeFound) { c.type = ty; typeFound = true; } };
    while (r.Next(t)) {
        if (t.type == XTok::START) {
            const std::string parent = stack.empty() ? std::string() : stack.back();
            std::string_view n = t.name;
            if (n == "c:title" && parent == "c:chart") { inChartTitle = true; titleDepth = stack.size(); }
            else if (n == "c:barChart" || n == "c:bar3DChart") setType(CT_COLUMN);
            else if (n == "c:lineChart" || n == "c:line3DChart" || n == "c:stockChart") setType(CT_LINE);
            else if (n == "c:pieChart" || n == "c:pie3DChart" || n == "c:ofPieChart") setType(CT_PIE);
            else if (n == "c:areaChart" || n == "c:area3DChart") setType(CT_AREA);
            else if (n == "c:doughnutChart") setType(CT_DOUGHNUT);
            else if (n == "c:scatterChart" || n == "c:bubbleChart") setType(CT_SCATTER);
            else if (n == "c:radarChart") setType(CT_RADAR);
            else if (n == "c:barDir" && t.Attr("val") == "bar" && c.type == CT_COLUMN && c.series.empty()) c.type = CT_BAR;
            else if (n == "c:ser") { c.series.emplace_back(); series = (int)c.series.size() - 1; }
            else if (series >= 0 && parent == "c:ser") {
                if (n == "c:tx") area = TX;
                else if (n == "c:cat" || n == "c:xVal") area = CAT;
                else if (n == "c:val" || n == "c:yVal") area = VAL;
            } else if (n == "c:pt") pt = ToInt(t.Attr("idx"), -1);
            else if (n == "c:v") inV = true;
            if (!t.selfClose) stack.emplace_back(n);
        } else if (t.type == XTok::END) {
            std::string_view n = t.name;
            if (!stack.empty()) stack.pop_back();
            if (n == "c:v") inV = false;
            else if (n == "c:pt") pt = -1;
            else if (n == "c:tx" || n == "c:cat" || n == "c:val" || n == "c:xVal" || n == "c:yVal") {
                if (!stack.empty() && stack.back() == "c:ser") area = NONE;
            } else if (n == "c:ser") { series = -1; area = NONE; }
            else if (n == "c:title" && inChartTitle && stack.size() == titleDepth) inChartTitle = false;
        } else if (t.type == XTok::TEXT) {
            const std::string parent = stack.empty() ? std::string() : stack.back();
            if (inChartTitle && parent == "a:t") title += XmlUnescape(t.text);
            if (series < 0) continue;
            Chart::Series& s = c.series[series];
            if (area == TX && (inV || parent == "a:t")) s.name += Utf8ToWide(XmlUnescape(t.text));
            else if (inV && pt >= 0 && pt < 100000) {
                std::string v = XmlUnescape(t.text);
                if (area == CAT) {
                    if ((int)c.cats.size() <= pt) c.cats.resize(pt + 1);
                    if (c.cats[pt].empty()) c.cats[pt] = Utf8ToWide(v);
                } else if (area == VAL) {
                    if ((int)s.vals.size() <= pt) s.vals.resize(pt + 1, 0.0);
                    s.vals[pt] = strtod(v.c_str(), nullptr);
                }
            }
        }
    }
    c.title = Utf8ToWide(title);
    size_t n = c.cats.size();
    for (auto& s : c.series) n = std::max(n, s.vals.size());
    c.cats.resize(n);
    for (size_t i = 0; i < n; ++i)
        if (c.cats[i].empty()) c.cats[i] = std::to_wstring(i + 1);
    for (size_t i = 0; i < c.series.size(); ++i) {
        c.series[i].vals.resize(n, 0.0);
        if (c.series[i].name.empty()) c.series[i].name = L"Series " + std::to_wstring(i + 1);
    }
    return typeFound;
}

// ---------------------------------------------------------------- words
std::wstring ChartTypeName(int type) {
    switch (type) {
    case CT_COLUMN: return L"Column chart";
    case CT_BAR: return L"Bar chart";
    case CT_LINE: return L"Line chart";
    case CT_PIE: return L"Pie chart";
    case CT_AREA: return L"Area chart";
    case CT_DOUGHNUT: return L"Doughnut chart";
    case CT_SCATTER: return L"Scatter chart";
    case CT_RADAR: return L"Radar chart";
    }
    return L"Chart";
}

std::wstring FormatNumber(double v) {
    wchar_t buf[64];
    if (std::fabs(v - std::round(v)) < 1e-9 && std::fabs(v) < 1e15) swprintf(buf, 64, L"%.0f", v);
    else swprintf(buf, 64, L"%.6g", v);
    return buf;
}

static std::wstring Plural(size_t n, const wchar_t* one, const wchar_t* many) {
    return std::to_wstring(n) + L" " + (n == 1 ? one : many);
}

std::wstring ChartShortDescription(const Chart& c) {
    std::wstring s = ChartTypeName(c.type);
    if (!c.title.empty()) s += L": " + c.title;
    s += L". " + Plural(c.cats.size(), L"category", L"categories") + L", " +
         Plural(c.series.size(), L"series", L"series") + L".";
    return s;
}

std::wstring ChartSummary(const Chart& c) {
    std::wstring s = ChartShortDescription(c);
    bool pie = c.type == CT_PIE || c.type == CT_DOUGHNUT;
    for (const auto& ser : c.series) {
        if (ser.vals.empty()) continue;
        s += L" " + ser.name + L": ";
        double total = 0;
        size_t hi = 0, lo = 0;
        for (size_t i = 0; i < ser.vals.size(); ++i) {
            total += ser.vals[i];
            if (ser.vals[i] > ser.vals[hi]) hi = i;
            if (ser.vals[i] < ser.vals[lo]) lo = i;
        }
        size_t shown = std::min<size_t>(ser.vals.size(), 60);
        for (size_t i = 0; i < shown; ++i) {
            if (i) s += L", ";
            s += c.cats[i] + L" " + FormatNumber(ser.vals[i]);
            if (pie && total != 0) s += L" (" + FormatNumber(std::round(ser.vals[i] * 1000.0 / total) / 10.0) + L"%)";
        }
        if (shown < ser.vals.size()) s += L", and " + std::to_wstring(ser.vals.size() - shown) + L" more";
        s += L". ";
        if (ser.vals.size() > 1)
            s += L"Highest " + c.cats[hi] + L" " + FormatNumber(ser.vals[hi]) + L", lowest " + c.cats[lo] + L" " +
                 FormatNumber(ser.vals[lo]) + L", ";
        s += L"total " + FormatNumber(total) + L".";
    }
    return s;
}

static std::wstring Quote(const std::wstring& v) {
    if (v.find_first_of(L",\"") == std::wstring::npos) return v;
    std::wstring o = L"\"";
    for (wchar_t ch : v) { if (ch == L'"') o += L'"'; o += ch; }
    return o + L"\"";
}

std::wstring ChartToText(const Chart& c) {
    std::wstring s = L"Category";
    for (auto& ser : c.series) s += L", " + Quote(ser.name);
    for (size_t i = 0; i < c.cats.size(); ++i) {
        s += L"\r\n" + Quote(c.cats[i]);
        for (auto& ser : c.series) s += L", " + FormatNumber(i < ser.vals.size() ? ser.vals[i] : 0.0);
    }
    return s;
}

static std::vector<std::wstring> SplitCells(const std::wstring& line) {
    std::vector<std::wstring> out;
    wchar_t sep = line.find(L'\t') != std::wstring::npos ? L'\t' : (line.find(L',') != std::wstring::npos ? L',' : L';');
    std::wstring cur;
    bool q = false;
    for (size_t i = 0; i < line.size(); ++i) {
        wchar_t ch = line[i];
        if (q) {
            if (ch == L'"') {
                if (i + 1 < line.size() && line[i + 1] == L'"') { cur += L'"'; ++i; }
                else q = false;
            } else cur += ch;
        } else if (ch == L'"') q = true;
        else if (ch == sep) { out.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    out.push_back(cur);
    for (auto& v : out) {
        size_t a = v.find_first_not_of(L" \t");
        size_t b = v.find_last_not_of(L" \t");
        v = a == std::wstring::npos ? L"" : v.substr(a, b - a + 1);
    }
    return out;
}

bool ChartFromText(const std::wstring& text, Chart& c, std::wstring& error) {
    std::vector<std::wstring> lines;
    std::wstring cur;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n') { if (!cur.empty()) lines.push_back(cur); cur.clear(); }
        else cur += ch;
    }
    if (!cur.empty()) lines.push_back(cur);
    for (auto it = lines.begin(); it != lines.end();) {
        if (it->find_first_not_of(L" \t") == std::wstring::npos) it = lines.erase(it); else ++it;
    }
    if (lines.size() < 2) {
        error = L"Type a heading line and at least one data line, for example:\r\nMonth, Sales\r\nJanuary, 5";
        return false;
    }
    std::vector<std::wstring> head = SplitCells(lines[0]);
    if (head.size() < 2) {
        error = L"The first line needs a category heading and at least one series name, separated by commas.";
        return false;
    }
    c.series.assign(head.size() - 1, Chart::Series());
    for (size_t i = 1; i < head.size(); ++i)
        c.series[i - 1].name = head[i].empty() ? L"Series " + std::to_wstring(i) : head[i];
    c.cats.clear();
    for (size_t l = 1; l < lines.size(); ++l) {
        std::vector<std::wstring> cells = SplitCells(lines[l]);
        c.cats.push_back(cells[0].empty() ? std::to_wstring(l) : cells[0]);
        for (size_t s = 0; s < c.series.size(); ++s) {
            double v = 0;
            if (s + 1 < cells.size() && !cells[s + 1].empty()) {
                wchar_t* e = nullptr;
                v = wcstod(cells[s + 1].c_str(), &e);
                if (e == cells[s + 1].c_str()) {
                    error = L"Line " + std::to_wstring(l + 1) + L": \"" + cells[s + 1] + L"\" is not a number.";
                    return false;
                }
            }
            c.series[s].vals.push_back(v);
        }
    }
    return true;
}

// ---------------------------------------------------------------- writing
static std::string Num(double v) {
    char buf[64];
    snprintf(buf, sizeof buf, "%.15g", v);
    return buf;
}

static std::string StrLit(const std::vector<std::wstring>& v) {
    std::string s = "<c:strLit><c:ptCount val=\"" + std::to_string(v.size()) + "\"/>";
    for (size_t i = 0; i < v.size(); ++i)
        s += "<c:pt idx=\"" + std::to_string(i) + "\"><c:v>" + XmlEscapeW(v[i]) + "</c:v></c:pt>";
    return s + "</c:strLit>";
}

static std::string NumLit(const std::vector<double>& v) {
    std::string s = "<c:numLit><c:formatCode>General</c:formatCode><c:ptCount val=\"" + std::to_string(v.size()) + "\"/>";
    for (size_t i = 0; i < v.size(); ++i)
        s += "<c:pt idx=\"" + std::to_string(i) + "\"><c:v>" + Num(v[i]) + "</c:v></c:pt>";
    return s + "</c:numLit>";
}

static std::string CatAx(const char* id, const char* cross, const char* pos) {
    return std::string("<c:catAx><c:axId val=\"") + id + "\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling>"
           "<c:delete val=\"0\"/><c:axPos val=\"" + pos + "\"/><c:numFmt formatCode=\"General\" sourceLinked=\"0\"/>"
           "<c:tickLblPos val=\"nextTo\"/><c:crossAx val=\"" + cross + "\"/><c:crosses val=\"autoZero\"/>"
           "<c:auto val=\"1\"/><c:lblAlgn val=\"ctr\"/><c:lblOffset val=\"100\"/></c:catAx>";
}

static std::string ValAx(const char* id, const char* cross, const char* pos, bool grid, const char* between) {
    return std::string("<c:valAx><c:axId val=\"") + id + "\"/><c:scaling><c:orientation val=\"minMax\"/></c:scaling>"
           "<c:delete val=\"0\"/><c:axPos val=\"" + pos + "\"/>" + (grid ? "<c:majorGridlines/>" : "") +
           "<c:numFmt formatCode=\"General\" sourceLinked=\"0\"/><c:tickLblPos val=\"nextTo\"/>"
           "<c:crossAx val=\"" + cross + "\"/><c:crosses val=\"autoZero\"/><c:crossBetween val=\"" + between +
           "\"/></c:valAx>";
}

std::string ChartXml(const Chart& c) {
    std::string s =
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
        "<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" "
        "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<c:roundedCorners val=\"0\"/><c:chart>";
    if (!c.title.empty())
        s += "<c:title><c:tx><c:rich><a:bodyPr/><a:lstStyle/><a:p><a:r><a:t>" + XmlEscapeW(c.title) +
             "</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title><c:autoTitleDeleted val=\"0\"/>";
    else
        s += "<c:autoTitleDeleted val=\"1\"/>";
    s += "<c:plotArea><c:layout/>";
    std::string sers;
    std::vector<double> xs;
    if (c.type == CT_SCATTER) {
        for (size_t i = 0; i < c.cats.size(); ++i) {
            wchar_t* e = nullptr;
            double v = wcstod(c.cats[i].c_str(), &e);
            xs.push_back(e == c.cats[i].c_str() ? (double)(i + 1) : v);
        }
    }
    for (size_t i = 0; i < c.series.size(); ++i) {
        const auto& ser = c.series[i];
        sers += "<c:ser><c:idx val=\"" + std::to_string(i) + "\"/><c:order val=\"" + std::to_string(i) +
                "\"/><c:tx><c:v>" + XmlEscapeW(ser.name) + "</c:v></c:tx>";
        if (c.type == CT_BAR || c.type == CT_COLUMN) sers += "<c:invertIfNegative val=\"0\"/>";
        if (c.type == CT_LINE || c.type == CT_SCATTER || c.type == CT_RADAR)
            sers += "<c:marker><c:symbol val=\"circle\"/><c:size val=\"6\"/></c:marker>";
        if (c.type == CT_SCATTER)
            sers += "<c:xVal>" + NumLit(xs) + "</c:xVal><c:yVal>" + NumLit(ser.vals) + "</c:yVal><c:smooth val=\"0\"/>";
        else {
            sers += "<c:cat>" + StrLit(c.cats) + "</c:cat><c:val>" + NumLit(ser.vals) + "</c:val>";
            if (c.type == CT_LINE) sers += "<c:smooth val=\"0\"/>";
        }
        sers += "</c:ser>";
    }
    const char* A = "500100001";
    const char* B = "500100002";
    switch (c.type) {
    case CT_BAR:
    case CT_COLUMN:
        s += std::string("<c:barChart><c:barDir val=\"") + (c.type == CT_BAR ? "bar" : "col") +
             "\"/><c:grouping val=\"clustered\"/><c:varyColors val=\"0\"/>" + sers +
             "<c:gapWidth val=\"150\"/><c:axId val=\"" + A + "\"/><c:axId val=\"" + B + "\"/></c:barChart>";
        s += CatAx(A, B, c.type == CT_BAR ? "l" : "b") + ValAx(B, A, c.type == CT_BAR ? "b" : "l", true, "between");
        break;
    case CT_LINE:
        s += "<c:lineChart><c:grouping val=\"standard\"/><c:varyColors val=\"0\"/>" + sers +
             "<c:marker val=\"1\"/><c:axId val=\"" + A + "\"/><c:axId val=\"" + B + "\"/></c:lineChart>";
        s += CatAx(A, B, "b") + ValAx(B, A, "l", true, "between");
        break;
    case CT_AREA:
        s += "<c:areaChart><c:grouping val=\"standard\"/><c:varyColors val=\"0\"/>" + sers + "<c:axId val=\"" + A +
             "\"/><c:axId val=\"" + B + "\"/></c:areaChart>";
        s += CatAx(A, B, "b") + ValAx(B, A, "l", true, "midCat");
        break;
    case CT_PIE:
        s += "<c:pieChart><c:varyColors val=\"1\"/>" + sers + "<c:firstSliceAng val=\"0\"/></c:pieChart>";
        break;
    case CT_DOUGHNUT:
        s += "<c:doughnutChart><c:varyColors val=\"1\"/>" + sers +
             "<c:firstSliceAng val=\"0\"/><c:holeSize val=\"50\"/></c:doughnutChart>";
        break;
    case CT_SCATTER:
        s += "<c:scatterChart><c:scatterStyle val=\"lineMarker\"/><c:varyColors val=\"0\"/>" + sers +
             "<c:axId val=\"" + A + "\"/><c:axId val=\"" + B + "\"/></c:scatterChart>";
        s += ValAx(A, B, "b", false, "midCat") + ValAx(B, A, "l", true, "midCat");
        break;
    case CT_RADAR:
        s += "<c:radarChart><c:radarStyle val=\"marker\"/><c:varyColors val=\"0\"/>" + sers + "<c:axId val=\"" + A +
             "\"/><c:axId val=\"" + B + "\"/></c:radarChart>";
        s += CatAx(A, B, "b") + ValAx(B, A, "l", true, "between");
        break;
    }
    s += "</c:plotArea><c:legend><c:legendPos val=\"r\"/><c:overlay val=\"0\"/></c:legend>"
         "<c:plotVisOnly val=\"1\"/><c:dispBlanksAs val=\"gap\"/></c:chart></c:chartSpace>";
    return s;
}

std::string ChartDrawingRun(const Chart& c, const std::string& rid, int docPrId) {
    std::string id = std::to_string(docPrId);
    return "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\" "
           "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\">"
           "<wp:extent cx=\"5486400\" cy=\"3200400\"/><wp:effectExtent l=\"0\" t=\"0\" r=\"0\" b=\"0\"/>"
           "<wp:docPr id=\"" + id + "\" name=\"Chart " + id + "\" descr=\"" +
           XmlEscapeW(ChartShortDescription(c), true) + "\"/><wp:cNvGraphicFramePr/>"
           "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
           "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\">"
           "<c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" "
           "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:id=\"" + rid +
           "\"/></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>";
}

std::string ChartXmlFor(const Chart& c, const ChartRefs& r) {
    using xd::Node;
    using xd::P;
    P d = xd::Parse(ChartXml(c));
    if (!d) return "";
    size_t j = 0;
    xd::Walk(*d, [&](Node& n) {
        if (!n.Is("c:ser")) return true;
        size_t k = j++;
        auto ref = [&](const char* name, const char* lit, const char* kind, const char* cache, const std::string& where) {
            Node* x = n.Kid(name);
            if (!x || where.empty()) return;
            P o = xd::Make(kind), f = xd::Make("c:f"), q = xd::Make(cache);
            f->SetText(where);
            if (Node* l = *lit ? x->Kid(lit) : nullptr) q->kids = l->kids;
            else if (Node* v = x->Kid("c:v")) { q->Add(xd::Make("c:ptCount", {{"val", "1"}})); P pt = xd::Make("c:pt", {{"idx", "0"}}); pt->Add(xd::Clone(*v)); q->Add(pt); }
            o->Add(f);
            o->Add(q);
            x->kids = {o};
        };
        std::string name = k < r.names.size() ? r.names[k] : "", vals = k < r.vals.size() ? r.vals[k] : "";
        ref("c:tx", "", "c:strRef", "c:strCache", name);
        ref("c:cat", "c:strLit", "c:strRef", "c:strCache", r.cats);
        ref("c:xVal", "c:numLit", "c:numRef", "c:numCache", r.cats);
        ref("c:val", "c:numLit", "c:numRef", "c:numCache", vals);
        ref("c:yVal", "c:numLit", "c:numRef", "c:numCache", vals);
        return false;
    });
    return xd::Document(*d);
}
