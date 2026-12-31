// What the program asks of Android, by way of its Java part (android/, ReplumbedActivity).
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#ifdef __ANDROID__
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace droid
{
// Android's own file picker, over the program; what is chosen is copied into this folder.
void Pick(const std::string& folder, bool several);
float PickProgress();                           // 0 to 1 while they are copied, else below 0
struct Picked { std::string path, problem; };   // (one of the two)
std::vector<Picked> TakePicked();
// A game that the HD graphics are made from ("deluxe", "wiiu", "wii", "wii_textures"): Android's own picker for its folder (the Wii U's: for
// its file), out of which what the maker needs is copied into this folder. BringGame: the same again from where it was.
void PickGame(const std::string& game, const std::string& folder);
void BringGame(const std::string& game, const std::string& folder, const std::string& from);
void StopBringing();
float BringProgress();                          // 0 to 1 while one is copied, else below 0
struct Brought { std::string game, path, problem, from; };      // (path or problem; neither: it was stopped)
bool TakeGame(Brought& one);
void Working(bool on);                          // files are copied or the HD maker runs: Android is not to end the program when it is not in front
void WantSecondDisplay(bool on);                // the lower screen is to be on the second display (second_screen.h)
bool OpenFolder();                              // the program's folder in the phone's file manager

// data: what is sent, or null (GET). The answer's status (0: none); its bytes go to take, with that, until it says false.
using HttpTake = std::function<bool(int status, const char* data, size_t size)>;
int Http(const std::string& url, const std::string* data, const std::string& contentType, const std::string& userAgent, const HttpTake& take);

// The program again in a new process, with these arguments; this one ends.
[[noreturn]] void StartAgain(const std::vector<std::string>& args);
// A newer version's APK in this one's place. "": it is (the program ends with that), else why not.
std::string Install(const std::string& apk, const std::function<bool()>& stop);
std::string Device();                           // "Android 16 (API 36), Google Pixel 9, ..."
}
#endif
