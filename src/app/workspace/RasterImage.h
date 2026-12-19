#pragma once

#include <algorithm>
#include <cctype>
#include <string>

namespace FluidCoreApp {

inline bool isRasterImageDoc(const std::string& docId) {
    std::string lower = docId;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    if (lower.ends_with(".pdf") || lower.ends_with(".xopp")) {
        return false;
    }
    return lower.ends_with(".png") || lower.ends_with(".jpg") || lower.ends_with(".jpeg") ||
           lower.ends_with(".bmp") || lower.ends_with(".webp") || lower.ends_with(".gif") ||
           lower.ends_with(".tiff") || lower.ends_with(".ico");
}

} // namespace FluidCoreApp
