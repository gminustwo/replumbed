// One HTTP request, with Windows' own client or the system's libcurl. Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <string>

namespace http
{
struct Reply
{
    int status = 0;             // 0: none came
    unsigned long error = 0;    // Windows' or libcurl's, then
    std::string body;
};
Reply Post(const std::string& url, const std::string& data, const std::string& contentType, const std::string& userAgent);
}
