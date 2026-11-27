#include "util/text.hpp"

#include <cstdint>

namespace util::text {

namespace {

bool is_zero_width(std::uint32_t code) {
    return (code >= 0x0300 && code <= 0x036F) || (code >= 0x1AB0 && code <= 0x1AFF) ||
           (code >= 0x1DC0 && code <= 0x1DFF) || (code >= 0x20D0 && code <= 0x20FF) ||
           (code >= 0xFE20 && code <= 0xFE2F) || code == 0x200B || code == 0x200C ||
           code == 0x200D || code == 0xFEFF;
}

bool is_wide(std::uint32_t code) {
    return (code >= 0x1100 && code <= 0x115F) || (code >= 0x2E80 && code <= 0x303E) ||
           (code >= 0x3041 && code <= 0x33FF) || (code >= 0x3400 && code <= 0x4DBF) ||
           (code >= 0x4E00 && code <= 0x9FFF) || (code >= 0xA000 && code <= 0xA4CF) ||
           (code >= 0xA960 && code <= 0xA97F) || (code >= 0xAC00 && code <= 0xD7A3) ||
           (code >= 0xF900 && code <= 0xFAFF) || (code >= 0xFE10 && code <= 0xFE19) ||
           (code >= 0xFE30 && code <= 0xFE6F) || (code >= 0xFF00 && code <= 0xFF60) ||
           (code >= 0xFFE0 && code <= 0xFFE6) || (code >= 0x1F300 && code <= 0x1F64F) ||
           (code >= 0x1F900 && code <= 0x1F9FF) || (code >= 0x20000 && code <= 0x3FFFD);
}

std::size_t codepoint_width(std::uint32_t code) {
    if (is_zero_width(code)) return 0;
    return is_wide(code) ? 2 : 1;
}

} // namespace

std::size_t visible_width(const std::string& text) {
    std::size_t width = 0;
    std::size_t index = 0;
    while (index < text.size()) {
        const auto byte = static_cast<unsigned char>(text[index]);
        if (byte == 0x1B && index + 1 < text.size() && text[index + 1] == '[') {
            index += 2;
            while (index < text.size() && text[index] != 'm') ++index;
            if (index < text.size()) ++index;
            continue;
        }
        std::uint32_t code = 0;
        std::size_t length = 1;
        if (byte < 0x80) {
            code = byte;
        } else if ((byte >> 5) == 0x6 && index + 1 < text.size()) {
            code = static_cast<std::uint32_t>(byte & 0x1F) << 6;
            code |= static_cast<unsigned char>(text[index + 1]) & 0x3F;
            length = 2;
        } else if ((byte >> 4) == 0xE && index + 2 < text.size()) {
            code = static_cast<std::uint32_t>(byte & 0x0F) << 12;
            code |= static_cast<std::uint32_t>(static_cast<unsigned char>(text[index + 1]) & 0x3F)
                    << 6;
            code |= static_cast<unsigned char>(text[index + 2]) & 0x3F;
            length = 3;
        } else if ((byte >> 3) == 0x1E && index + 3 < text.size()) {
            code = static_cast<std::uint32_t>(byte & 0x07) << 18;
            code |= static_cast<std::uint32_t>(static_cast<unsigned char>(text[index + 1]) & 0x3F)
                    << 12;
            code |= static_cast<std::uint32_t>(static_cast<unsigned char>(text[index + 2]) & 0x3F)
                    << 6;
            code |= static_cast<unsigned char>(text[index + 3]) & 0x3F;
            length = 4;
        } else {
            ++index;
            ++width;
            continue;
        }
        index += length;
        width += codepoint_width(code);
    }
    return width;
}

std::string pad_right(const std::string& text, std::size_t width) {
    const auto current = visible_width(text);
    if (current >= width) return text;
    return text + std::string(width - current, ' ');
}

} // namespace util::text
