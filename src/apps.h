// Doc, Sheet, Slide and PDF are four programs of their own, made from the same source. Which one this is stands in
// the resources of the .exe (APP_KIND, see app.rc). Each opens only its own kind of file; a file of another kind is
// given to the program that is made for it.
#pragma once
#include <string>

enum App { APP_DOC, APP_SHEET, APP_SLIDE, APP_PDF };

App ThisApp();
void SetThisApp(App a);                               // self-test
const wchar_t* AppName(App a);                        // "Doc"
std::wstring AppTitle(App a);                         // "Accessible Office Doc", as in the Start menu
std::wstring AppExe(App a);                           // the whole path of its program
App AppFor(const std::wstring& path);                 // by the ending of the name
bool OwnFile(const std::wstring& path);               // opened by this program? In the self-test every kind is
bool StartApp(App a, const std::wstring& arguments);  // false: could not be started; it said why
bool OpenElsewhere(const std::wstring& path);         // true: a file of another kind, now the matter of its own program
std::wstring SettingsFile();                          // of this program
// Before version 3.1 the folder in %APPDATA% was called AccessWord. Its settings and copies of unsaved work go to the new one.
void TakeOverFolder(const std::wstring& old, const std::wstring& now, bool copy);  // copy: the old one stays
const wchar_t* OpenFilter();                          // of the Open window
extern std::wstring g_started;                        // self-test: the program and arguments that would have been started
extern bool g_testApart;                              // self-test: behave as one of the four, not as all of them
