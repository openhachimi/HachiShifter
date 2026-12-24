#pragma once

#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>

namespace hachi::numeric
{
// std::from_chars for floating-point values is only available on recent
// Apple libc++/macOS releases. Parse the complete token with strtod instead,
// keeping the strict no-whitespace/no-leading-plus/no-hex rules used by the
// original callers.
inline bool parseFiniteDouble(const std::string& text, double& value)
{
    if (text.empty() || std::isspace(static_cast<unsigned char>(text.front())) || text.front() == '+')
        return false;

    const auto magnitudeStart = text.front() == '-' ? std::size_t { 1 } : std::size_t { 0 };
    if (text.size() >= magnitudeStart + 2 && text[magnitudeStart] == '0'
        && (text[magnitudeStart + 1] == 'x' || text[magnitudeStart + 1] == 'X'))
        return false;

    errno = 0;
    char* end = nullptr;
    const auto parsed = std::strtod(text.c_str(), &end);
    if (end != text.c_str() + text.size() || errno == ERANGE || !std::isfinite(parsed))
        return false;

    value = parsed;
    return true;
}
}
