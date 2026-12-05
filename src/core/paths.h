#pragma once
// Paths stored in the project model are UTF-8 strings. On Windows,
// std::filesystem::path::string() uses the ANSI code page and fails for
// characters such as æ/ø/å outside it, so always convert through these helpers.

#include <filesystem>
#include <string>

namespace fl {

inline std::string pathToUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.u8string();
    return std::string(s.begin(), s.end());
}

inline std::string genericPathToUtf8(const std::filesystem::path& p) {
    const std::u8string s = p.generic_u8string();
    return std::string(s.begin(), s.end());
}

inline std::filesystem::path utf8ToPath(const std::string& s) {
    return std::filesystem::path(std::u8string(s.begin(), s.end()));
}

}  // namespace fl
