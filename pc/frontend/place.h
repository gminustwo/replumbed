// Where the program is, and where it keeps what it writes.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <string>

namespace place
{
// The program's own file ("": not known). In an AppImage it is the one inside.
std::string Program();
// The folder that the program is in, as the player sees it: the AppImage's, or the one that has the app (macOS).
std::string Folder();
// macOS: the app ("Replumbed.app") that the program is in, or "".
std::string App();
// user/ beside the program; on macOS and Android the folder that the system has for what an app keeps.
std::string UserFolder();
}
