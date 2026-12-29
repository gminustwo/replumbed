#pragma once

#include <iterator>
#include <string_view>

namespace cartridge
{
inline constexpr char kUsa[] = "a22713711b5cd58dfbafc9688dadea66c59888ce";
inline constexpr char kEurope[] = "b0f7886720e842ed922569e1bb5c39c0fa090331";

// Only the first five locales index the European archives.
enum class Locale { English, French, German, Italian, Spanish, Japanese, Korean, Chinese, Count };

struct Edition
{
    const char* sha1;
    const char* code;
    const char* name;
    Locale locale = Locale::English;
};

inline constexpr Edition kEditions[] = {
    {kUsa, "A2DE", "USA"},
    {kEurope, "A2DP", "Europe"},
    {"2b1d4c6aeafdd163af34a7b1281caece834a8f57", "A2DJ", "Japan", Locale::Japanese},
    {"dcb195f10fc08e028004301af1b0b59f535192e6", "A2DK", "Korea", Locale::Korean},
    {"e58635ad76e8e6b225438eb19eb7a97c90817553", "A2DC", "China", Locale::Chinese},
};

constexpr const Edition* Identify(std::string_view sha1)
{
    for (const auto& edition : kEditions)
        if (sha1 == edition.sha1) return &edition;
    return nullptr;
}

// The PC program already uses US file numbers, including for direct launches of US mods.
constexpr bool NeedsMapping(std::string_view code)
{
    for (const auto& edition : kEditions)
        if (code == edition.code) return code != "A2DE";
    return false;
}

// Physical order in the European archives (EEN, EFR, EGE, EIT, ESP).
struct Language
{
    const char* code;
    const char* name;
};
inline constexpr Language kLanguages[] = {
    {"en", "English"}, {"fr", "Français"}, {"de", "Deutsch"}, {"it", "Italiano"}, {"es", "Español"}
};

constexpr bool Supported(std::string_view sha1)
{
    return Identify(sha1) != nullptr;
}

constexpr int LanguageCount(std::string_view sha1)
{
    return sha1 == kEurope ? int(std::size(kLanguages)) : Supported(sha1) ? 1 : 0;
}

// Single-language editions always use their original assets, even if a European language is saved in settings.ini.
constexpr int LanguageIndex(std::string_view sha1, std::string_view code)
{
    const int count = LanguageCount(sha1);
    if (count < 2) return -1;
    for (int i = 0; i < count; ++i)
        if (code == kLanguages[i].code) return i;
    return 0;
}

constexpr Locale MenuLocale(std::string_view sha1, int europeanLanguage)
{
    static_assert(std::size(kLanguages) == int(Locale::Japanese));
    if (sha1 == kEurope && europeanLanguage >= 0 && europeanLanguage < int(std::size(kLanguages)))
        return Locale(europeanLanguage);
    const auto* edition = Identify(sha1);
    return edition ? edition->locale : Locale::English;
}
}
