// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <string>

namespace ui
{
struct AwardText
{
    std::string title, description;
};

// Translate interface text before measuring it. File names, account names and
// settings keys are data and never go through the menu catalog.
struct MenuText
{
    int language = -1;
    const char* operator()(const char* english) const;
    std::string operator()(const std::string& english) const { return (*this)(english.c_str()); }
    AwardText Award(int id) const;
};
} // namespace ui
