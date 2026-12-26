// Drawing a slide, for people who see and for the slide show, and measuring its text: does it fit its place?
// It is close to what PowerPoint shows, not the same.
#pragma once
#include <windows.h>

#include "slides.h"

namespace pp {

void DrawSlide(HDC dc, const RECT& to, const Deck& d, int s, int mark = -1);  // mark: the object with a frame around it
double TextHeight(const Deck& d, const TextAt& a, double scale = 1, double lineCut = 0, bool full = true);  // EMU, with the margins
void Fit(Deck& d, const TextAt& a);      // after a change of the text: shrinks it or lets its box grow, as PowerPoint does

struct Finding { int slide, obj; std::wstring text; };
std::vector<Finding> CheckSlides(const Deck& d);  // what a person who sees would notice

}  // namespace pp
