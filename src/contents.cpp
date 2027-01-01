// The table of contents: a field as Word makes it, so that Word can bring it up to date as well. Every line leads to its heading.

#include "contents.h"

#include <algorithm>
#include <cwctype>
#include <map>
#include <set>

#include "xml.h"

namespace toc {

static bool HasMark(const Para& p, const char* what) {
    for (auto& m : p.marks) if (m.second.find(what) != std::string::npos) return true;
    return false;
}
static int CountOf(const std::string& x, const char* what) {
    int n = 0;
    for (size_t k = 0; (k = x.find(what, k)) != std::string::npos; ++k) ++n;
    return n;
}
// The number of the page at the end of a line, npos when there is none
static size_t NumberAt(const std::wstring& t) {
    size_t k = t.size();
    while (k && (iswdigit(t[k - 1]) || t[k - 1] == L' ')) --k;
    return k && k < t.size() && t[k - 1] == L'\t' ? k : std::wstring::npos;
}

Range Find(const Document& d) {
    int n = (int)d.blocks.size();
    for (int i = 0; i < n; ++i) {
        const Block& b = d.blocks[i];
        if (b.isTable) continue;
        bool is = false;
        for (auto& m : b.p.marks) if (size_t k = m.second.find("<w:instrText"); k != std::string::npos) {
            size_t g = m.second.find('>', k);
            while (g != std::string::npos && g + 1 < m.second.size() && m.second[g + 1] == ' ') ++g;
            if (g != std::string::npos && m.second.compare(g + 1, 4, "TOC ") == 0) { is = true; break; }
        }
        if (!is) continue;
        // its end: where as many fields have ended as began, from the one of the table on
        int open = 0;
        bool begun = false;
        for (int k = i; k < n && k < i + 5000; ++k) {
            if (d.blocks[k].isTable) break;
            for (auto& m : d.blocks[k].p.marks) {
                open += CountOf(m.second, "w:fldCharType=\"begin\"") - CountOf(m.second, "w:fldCharType=\"end\"");
                begun |= open > 0;
            }
            if (begun && open <= 0) {
                bool only = !d.blocks[k].p.HasContent() && k > i;  // Word ends it in an empty paragraph
                return {i, only ? k : k + 1};
            }
        }
        return {i, i + 1};
    }
    // a file that keeps no fields (.txt, .rtf): lines with a number at the end under the word Contents
    for (int i = 0; i + 1 < n; ++i) {
        if (d.blocks[i].isTable || (d.blocks[i].p.Text() != L"Contents" && d.blocks[i].p.Text() != L"ಪರಿವಿಡಿ")) continue;
        int k = i + 1;
        while (k < n && !d.blocks[k].isTable && !d.blocks[k].p.heading && NumberAt(d.blocks[k].p.Text()) != std::wstring::npos) ++k;
        if (k > i + 1) return {i + 1, k};
    }
    return {};
}

static bool Listed(const Document& d, int i, const Range& but) {
    const Block& b = d.blocks[i];
    if (b.isTable || b.p.cont || !b.p.heading || b.p.heading > 3 || (i >= but.from && i < but.to)) return false;
    std::wstring t = b.p.Text();
    return std::any_of(t.begin(), t.end(), [](wchar_t c) { return !iswspace(c); });
}
int Headings(const Document& d, const Range& but) {
    int n = 0;
    for (int i = 0; i < (int)d.blocks.size(); ++i) n += Listed(d, i, but);
    return n;
}

static std::string NameIn(const std::string& mark) {
    if (mark.compare(0, 16, "<w:bookmarkStart")) return "";
    size_t k = mark.find("w:name=\"");
    if (k == std::string::npos) return "";
    size_t e = mark.find('"', k + 8);
    return e == std::string::npos ? "" : XmlUnescape(mark.substr(k + 8, e - k - 8));
}
int BlockOfMark(const Document& d, const std::wstring& name) {
    std::string want = WideToUtf8(name);
    for (int i = 0; i < (int)d.blocks.size(); ++i) {
        const Block& b = d.blocks[i];
        auto has = [&](const Para& p) { for (auto& m : p.marks) if (NameIn(m.second) == want) return true; return false; };
        if (!b.isTable) { if (has(b.p)) return i; continue; }
        for (auto& r : b.t.rows) for (auto& c : r) for (auto& p : c) if (has(p)) return i;
        if (b.raw.find("w:name=\"" + XmlEscape(want, true) + "\"") != std::string::npos) return i;
    }
    return -1;
}

Range Put(Document& d, int block, int page, bool title) {
    Range old = Find(d);
    int from = old.from >= 0 ? old.from : block, to = old.from >= 0 ? old.to : block;
    // the names and numbers of bookmarks that are taken
    std::set<std::string> names;
    long id = 0;
    auto look = [&](const std::string& x) {
        for (size_t k = 0; (k = x.find("<w:bookmarkStart", k)) != std::string::npos; ++k) {
            size_t e = x.find('>', k), a = x.find("w:id=\"", k), n = x.find("w:name=\"", k);
            if (a < e) id = std::max(id, atol(x.c_str() + a + 6));
            if (n < e) names.insert(x.substr(n + 8, x.find('"', n + 8) - n - 8));
        }
    };
    for (auto& b : d.blocks) { look(b.raw); if (!b.isTable) for (auto& m : b.p.marks) look(m.second); else for (auto& r : b.t.rows) for (auto& c : r) for (auto& p : c) for (auto& m : p.marks) look(m.second); }
    std::vector<Block> in;
    long next = 200000000;
    int width = std::max(2000, d.page.width - d.page.left - d.page.right);
    for (int i = 0; i < (int)d.blocks.size(); ++i) {
        if (!Listed(d, i, old)) continue;
        Block& h = d.blocks[i];
        std::string name;
        for (auto& m : h.p.marks) if (std::string n = NameIn(m.second); n.compare(0, 4, "_Toc") == 0) name = n;
        std::wstring t = h.p.Text();
        if (name.empty()) {
            do name = "_Toc" + std::to_string(++next); while (names.count(name));
            names.insert(name);
            std::string num = std::to_string(++id);
            int len = 0;
            for (auto& r : h.p.runs) len += r.kind == RK_TEXT ? (int)r.text.size() : 1;
            h.p.marks.insert(h.p.marks.begin(), {0, "<w:bookmarkStart w:id=\"" + num + "\" w:name=\"" + name + "\"/>"});
            h.p.marks.push_back({len, "<w:bookmarkEnd w:id=\"" + num + "\"/>"});
            h.dirty = true;
            h.raw.clear();
        }
        std::wstring line;
        for (wchar_t c : t) line += c == L'\t' || c == L'\v' || c == L'\n' || c == L'\r' ? L' ' : c;
        if (line.size() > 300) line = line.substr(0, 300) + L"...";
        Block b;
        b.p.indLeft = (h.p.heading - 1) * 360;
        b.p.extra = "<w:tabs><w:tab w:val=\"right\" w:leader=\"dot\" w:pos=\"" + std::to_string(width) + "\"/></w:tabs>";
        Run r;
        r.text = line + L"\t1";
        r.link = L"#" + Utf8ToWide(name);
        b.p.runs.push_back(r);
        in.push_back(std::move(b));
    }
    if (in.empty()) return {};
    in.front().p.marks.push_back({0, "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> TOC \\o \"1-3\" \\h \\z \\u </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>"});
    in.back().p.marks.push_back({(int)in.back().p.runs[0].text.size(), "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>"});
    int n = (int)in.size(), at = 0;
    if (old.from >= 0) {
        // the end of the old field stood in an empty paragraph after it: that one stays, without its half of the field
        if (to < (int)d.blocks.size() && !d.blocks[to].isTable && !d.blocks[to].p.HasContent() && HasMark(d.blocks[to].p, "\"end\"")) {
            Block& e = d.blocks[to];
            int open = 0;
            for (int k = from; k < to; ++k) for (auto& m : d.blocks[k].p.marks) open += CountOf(m.second, "\"begin\"") - CountOf(m.second, "\"end\"");
            if (open > 0) { e.p.marks.erase(std::remove_if(e.p.marks.begin(), e.p.marks.end(), [](const std::pair<int, std::string>& m) { return m.second.find("w:fldChar") != std::string::npos; }), e.p.marks.end()); e.dirty = true; e.raw.clear(); }
        }
        in.front().p.brBefore = d.blocks[from].p.brBefore;
        in.back().p.sectPr = d.blocks[to - 1].p.sectPr;
        in.back().p.sectNewPage = d.blocks[to - 1].p.sectNewPage;
        in.back().p.brAfter = d.blocks[to - 1].p.brAfter;
    } else if (title) {
        Block b;
        Run r;
        r.text = L"Contents";
        r.flags = RF_BOLD;
        r.halfPts = 32;
        b.p.runs.push_back(r);
        in.insert(in.begin(), std::move(b));
        at = 1;
        ++n;
    }
    d.blocks.erase(d.blocks.begin() + from, d.blocks.begin() + to);
    d.blocks.insert(d.blocks.begin() + from, std::make_move_iterator(in.begin()), std::make_move_iterator(in.end()));
    std::vector<int> start, word;
    for (int p = 0; p < d.PageCount(); ++p) {
        int s = d.pageStart[p];
        if (s > from && s < to) continue;
        if (old.from >= 0 ? s >= to : p > page) s += n - (to - from);
        start.push_back(s);
        word.push_back(d.wordPage[p]);
    }
    d.pageStart = start;
    d.wordPage = word;
    d.modified = true;
    return {from + at, from + n};
}

int Number(Document& d, const Range& at) {
    std::map<std::string, int> page;
    for (int p = 0; p < d.PageCount(); ++p) for (int i = d.PageBegin(p); i < d.PageEnd(p); ++i) if (!d.blocks[i].isTable) for (auto& m : d.blocks[i].p.marks) if (std::string n = NameIn(m.second); !n.empty()) page.emplace(n, d.wordPage[p]);
    int wrong = 0;
    for (int i = at.from; i >= 0 && i < at.to && i < (int)d.blocks.size(); ++i) {
        Block& b = d.blocks[i];
        if (b.isTable) continue;
        std::string name;
        for (auto& r : b.p.runs) if (r.link.size() > 1 && r.link[0] == L'#') name = WideToUtf8(r.link.substr(1));
        auto k = page.find(name);
        size_t cut = NumberAt(b.p.Text());
        if (k == page.end() || cut == std::wstring::npos) continue;
        std::wstring now = std::to_wstring(k->second);
        if (b.p.Text().substr(cut) == now) continue;
        ++wrong;
        // only the number changes
        size_t pos = 0;
        bool put = false;
        for (auto& r : b.p.runs) {
            size_t len = r.kind == RK_TEXT ? r.text.size() : 1, a = pos;
            pos += len;
            if (r.kind != RK_TEXT || pos <= cut) continue;
            size_t from = cut > a ? cut - a : 0;
            int was = (int)r.text.size();
            r.text = r.text.substr(0, from) + (put ? L"" : now);
            int by = (int)r.text.size() - was;
            for (auto& m : b.p.marks) if (m.first >= (int)pos) m.first += by;
            pos += by;
            put = true;
        }
        b.dirty = true;
        b.raw.clear();
        d.modified = true;
    }
    return wrong;
}

}  // namespace toc
