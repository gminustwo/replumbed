// The PC program uses US file numbers. Only a verified A2DP image needs translation.
#pragma once

#include <iterator>
#include <string_view>

namespace cartridge
{
inline constexpr char kUsa[] = "a22713711b5cd58dfbafc9688dadea66c59888ce";
inline constexpr char kEurope[] = "b0f7886720e842ed922569e1bb5c39c0fa090331";

// Physical order in the European archives (EEN, EFR, EGE, EIT, ESP).
struct Language
{
    const char* code;
    const char* name;
};
inline constexpr Language kLanguages[] = {
    {"en", "English"}, {"fr", "French"}, {"de", "German"}, {"it", "Italian"}, {"es", "Spanish"}
};

constexpr bool Supported(std::string_view sha1)
{
    return sha1 == kUsa || sha1 == kEurope;
}

// A US game always uses its original assets, even if a European language is saved in settings.ini.
constexpr int LanguageIndex(std::string_view sha1, std::string_view code)
{
    if (sha1 != kEurope) return -1;
    for (int i = 0; i < int(std::size(kLanguages)); ++i)
        if (code == kLanguages[i].code) return i;
    return 0;
}
}
