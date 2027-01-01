// The PowerPoint window: Slide, part of Accessible Office.
#pragma once
#include <windows.h>
#include <string>
#include <vector>

#include "narration.h"
#include "slides.h"

extern HWND g_slideWin, g_slideList, g_objList, g_slideText;
extern pp::Deck g_deck;

bool IsDeckPath(const std::wstring& path);
bool OpenDeck(const std::wstring& path, bool quiet);  // false: could not be opened, or cancelled
void NewDeck();
void AskDeck();                   // Open PowerPoint Presentation...
bool DeckOpen();
void DeckWasKept(const std::wstring& path);  // the open one is a copy of unsaved work
void ShowDeck();                  // brings its window to the front
bool SlideKeys(MSG* msg);         // the message loop: shortcuts of this window

// for the self-test
void SlideCommand(int id);
bool SaveDeckTo(const std::wstring& path);
void CloseDeckWindow();
nar::Script ScriptOf(int slide);  // what is to be said on it
int SlideNow();
int ObjectNow();                  // pp::kNotes for the speaker notes
void GoToObject(int slide, int obj);
void GoToText();
void ShowKey(int vk);             // a key in the slide show
HWND SlideShowWindow();
void TestSlides(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // slidetest.cpp
