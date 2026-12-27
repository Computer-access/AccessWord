// Keeps Accessible Office answering and keeps the work: copies of unsaved documents every minute and before Windows
// restarts, a voice when the window does not answer, a note of what went wrong, and a report of which parts of
// Windows are in use.
#pragma once
#include <windows.h>
#include <string>

void GuardStart(bool restarted);      // after the main window is made
void GuardTimer();                    // every five seconds
void GuardKey();                      // the user did something
void GuardKeepAll();                  // now, before Windows ends the program
void GuardWordKept(WPARAM generation, LPARAM ok);  // the copy of a document was written by the other thread
void GuardSaved(int kind);            // saved or closed (KeptKind)
bool GuardHasOffer();
void GuardOffer();                    // unsaved work of the last time, of this program
void GuardEnd();
std::wstring GuardReport();           // Help > Check Accessible Office on This Computer
const UINT WM_WORDKEPT = WM_APP + 0x31;
void EndSession();                    // main.cpp
