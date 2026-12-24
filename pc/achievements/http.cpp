// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#include "http.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winhttp.h>

namespace http
{
namespace
{
std::wstring Wide(const std::string& s)
{
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

struct Handle
{
    HINTERNET h;
    ~Handle() { if (h) WinHttpCloseHandle(h); }
};
constexpr size_t kMost = 16 << 20;
}

Reply Post(const std::string& url, const std::string& data, const std::string& contentType, const std::string& userAgent)
{
    Reply r;
    const std::wstring wide = Wide(url);
    wchar_t host[256], path[2048];
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.lpszHostName = host, parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path, parts.dwUrlPathLength = 2048;
    const auto failed = [&] { r.status = 0; r.error = GetLastError(); return r; };
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &parts)) return failed();
    const Handle session{WinHttpOpen(Wide(userAgent).c_str(), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
    if (!session.h || !WinHttpSetTimeouts(session.h, 10000, 10000, 15000, 30000)) return failed();
    const Handle connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
    if (!connection.h) return failed();
    const Handle request{WinHttpOpenRequest(connection.h, L"POST", path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)};
    if (!request.h) return failed();
    const std::wstring header = L"Content-Type: " + Wide(contentType);
    if (!WinHttpSendRequest(request.h, header.c_str(), (DWORD)-1, (void*)data.data(), (DWORD)data.size(), (DWORD)data.size(), 0)
        || !WinHttpReceiveResponse(request.h, nullptr)) return failed();
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX)) return failed();
    r.status = (int)status;
    for (;;)
    {
        char part[16384];
        DWORD got = 0;
        if (!WinHttpReadData(request.h, part, sizeof part, &got)) return failed();
        if (!got) return r;
        r.body.append(part, got);
        if (r.body.size() > kMost) return r.status = 0, r;
    }
}
}
