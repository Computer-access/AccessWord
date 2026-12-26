// Drawing a slide, for people who see and for the slide show, and measuring its text: does it fit its place?
// It is close to what PowerPoint shows, not the same.
#pragma once
#include <windows.h>

#include "model.h"
#include "slides.h"

namespace pp {

void DrawSlide(HDC dc, const RECT& to, const Deck& d, int s, int mark = -1);  // mark: the object with a frame around it
void DrawChart(HDC dc, const RECT& to, const Chart& c);  // by itself, for the page of a document
struct TextSink {  // gets the texts of a slide instead of the picture (saving as PDF)
    virtual void Text(const Obj* o, const Node* body, int para, int line, bool sign, double x, double base, double w, const std::wstring& t, const CharLook& c, double px) = 0;
    virtual ~TextSink() {}
};
extern TextSink* g_textSink;
double TextHeight(const Deck& d, const TextAt& a, double scale = 1, double lineCut = 0, bool full = true);  // EMU, with the margins
void Fit(Deck& d, const TextAt& a);      // after a change of the text: shrinks it or lets its box grow, as PowerPoint does

struct Finding { int slide, obj; std::wstring text; };
std::vector<Finding> CheckSlides(const Deck& d);  // what a person who sees would notice

}  // namespace pp
