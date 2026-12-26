// Shows what Access PDF reads in a file, on any computer (the reader uses nothing of Windows):
//   g++ -std=c++17 -O2 -Isrc tests/pdf_dump.cpp src/pdffile.cpp src/pdffont.cpp src/pdftables.cpp src/pdftext.cpp -o pdf_dump
//   ./pdf_dump file.pdf [password] [-v]
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>

#include "pdftext.h"

static std::string Utf8(const std::wstring& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        uint32_t c = (uint32_t)s[i];
        if (c == '\r') c = '\n';
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    return o;
}
int main(int n, char** a) {
    std::string path, pw;
    bool v = false, quiet = false;
    for (int i = 1; i < n; ++i) { std::string s = a[i]; if (s == "-v") v = true; else if (s == "-q") quiet = true; else if (path.empty()) path = s; else pw = s; }
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    auto t0 = std::chrono::steady_clock::now();
    pdf::Reader r;
    auto res = r.Open(ss.str(), pw);
    if (res != pdf::OPEN_OK) { printf("open: %d\n", (int)res); return 1; }
    std::vector<pdf::Page> pages;
    for (int i = 0; i < r.Count(); ++i) pages.push_back(r.Read(i));
    pdf::View w;
    for (int i = 0; i < (int)pages.size(); ++i) {
        std::vector<const pdf::Page*> near;
        for (int k : {-2, -1, 1, 2}) if (i + k >= 0 && i + k < (int)pages.size()) near.push_back(&pages[i + k]);
        pdf::FindEdges(pages[i], near);
    }
    for (int i = 0; i < (int)pages.size(); ++i) pdf::AddPage(w, pages[i], i, {});
    pdf::FindHeadings(w, pages);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    int un = 0, all = 0, tg = 0;
    for (auto& p : pages) { un += p.unknown; all += p.letters; tg += p.tagged; }
    printf("pages %d, letters %d, unknown %d, by tags %d, edges %d, repaired %d, %.0f ms, title %s\n", r.Count(), all, un, tg, w.edges, r.f.repaired, ms, Utf8(r.Info("Title")).c_str());
    if (quiet) return 0;
    if (!v) { std::cout << Utf8(w.text); return 0; }
    static const char* kinds[] = {"para", "head", "list", "row", "picture", "edge", "note", "field", "comment"};
    for (size_t i = 0; i < pages.size(); ++i) {
        printf("=== page %zu %s\n", i + 1, Utf8(r.Label((int)i)).c_str());
        for (auto& p : pages[i].paras) { printf("%s%d %.1f%s t%d: ", kinds[p.kind], p.level, p.size, p.bold ? "b" : "", p.table); std::cout << Utf8(p.text); for (auto& s : p.spans) std::cout << " {" << Utf8(p.text.substr(s.from, s.to - s.from)) << " -> " << Utf8(pages[i].links[s.link].url) << pages[i].links[s.link].page + 1 << "}"; std::cout << "\n"; }
    }
    for (auto& it : w.items) if (pdf::IsHeading(it)) std::cout << "H" << it.level << " " << Utf8(w.text.substr(it.at, it.end - it.at)) << "\n";
    for (auto& m : r.Marks()) std::cout << "mark " << m.level << " " << Utf8(m.title) << " -> " << m.page + 1 << "\n";
}
