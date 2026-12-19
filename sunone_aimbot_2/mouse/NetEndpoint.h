#pragma once
#include <string>
#include <string_view>

inline bool validNetEndpoint(std::string_view ip, std::string_view port, std::string_view uuid)
{
    auto decimal = [](std::string_view text, unsigned limit) {
        if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
        unsigned value = 0;
        for (char ch : text) {
            if (ch < '0' || ch > '9') return false;
            value = value * 10 + (ch - '0');
            if (value > limit) return false;
        }
        return true;
    };
    if (port == "0" || !decimal(port, 65535) || uuid.size() != 8 ||
        uuid.find_first_not_of("0123456789abcdefABCDEF") != std::string_view::npos)
        return false;
    for (int i = 0; i < 3; ++i) {
        const auto dot = ip.find('.');
        if (dot == std::string_view::npos || !decimal(ip.substr(0, dot), 255)) return false;
        ip.remove_prefix(dot + 1);
    }
    return decimal(ip, 255);
}
