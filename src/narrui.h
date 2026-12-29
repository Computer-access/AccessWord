// Slide: recording what is said to each slide, and making a video of the slides with it.
#pragma once
#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <string>

#include "narration.h"

// Work on a thread of its own, with a window that tells how far it is and can stop it. What the work uses belongs to it
// (shared pointers), so that a part of Windows that does not answer can be left behind.
struct Work {
    std::atomic<int> done{0}, all{0};
    std::atomic<bool> stop{false}, over{false};
    std::wstring err;                                 // read it when it is over
};
bool RunWork(HWND owner, const std::wstring& title, const std::shared_ptr<Work>& w, const std::function<void(Work&)>& f);  // false: stopped, or given up

// The window for recording. Gives the slide it was on at the end; edit: the user wants to change the notes there; video: to make the video
struct NarrationEnd { int slide = 0; bool edit = false, video = false; std::wstring say; };
NarrationEnd RecordNarration(HWND owner, int slide);
std::wstring MakeVideo(HWND owner);                   // asks what is needed; gives what to say

// for the self-test
HWND OpenNarrationForTest(int slide);                 // without waiting for its end
void CloseNarrationForTest();
nar::Store* NarrationStore();
extern NarrationEnd g_narrationEnd;
struct VideoResult { bool ok = false; double seconds = 0; int slides = 0; long long bytes = 0; std::wstring err; };
VideoResult VideoForTest(const std::wstring& path, int height, int silentMs);
void TestNarration(const std::wstring& dir, void (*check)(bool, const std::wstring&));  // narrtest.cpp
