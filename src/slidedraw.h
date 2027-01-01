// Drawing a slide, for people who see and for the slide show, and measuring its text: does it fit its place?
// It is close to what PowerPoint shows, not the same.
#pragma once
#include <windows.h>

#include "chart.h"
#include "slides.h"

namespace pp {

void DrawSlide(HDC dc, const RECT& to, const Deck& d, int s, int mark = -1, const Unseen* hide = nullptr);  // mark: the object with a frame around it
struct ChartLook { std::string ink = "000000", paper = "FFFFFF", accent[6] = {"4472C4", "ED7D31", "A5A5A5", "FFC000", "5B9BD5", "70AD47"}; std::wstring font = L"Nirmala UI"; double size = 12; };
void DrawChart(HDC dc, const RECT& to, const Chart& c, const ChartLook& l);
bool DrawPicture(HDC dc, const RECT& to, const std::string& data);  // false: Windows cannot read it
struct TextSink {  // gets the texts of a slide instead of the picture (saving as PDF)
    virtual void Text(const Obj* o, const Node* body, int para, int line, bool sign, double x, double base, double w, const std::wstring& t, const CharLook& c, double px) = 0;
    virtual ~TextSink() {}
};
extern thread_local TextSink* g_textSink;
extern thread_local bool g_smoothText;   // letters without the colored edges that are made for flat screens (for a video)
double TextHeight(const Deck& d, const TextAt& a, double scale = 1, double lineCut = 0, bool full = true);  // EMU, with the margins
void Fit(Deck& d, const TextAt& a);      // after a change of the text: shrinks it or lets its box grow, as PowerPoint does

struct Finding { int slide, obj; std::wstring text; };
std::vector<Finding> CheckSlides(const Deck& d);  // what a person who sees would notice

}  // namespace pp
