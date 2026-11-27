#pragma once

#include <cstddef>
#include <string>

namespace util::text {

// Display width of UTF-8 text: ANSI escapes are ignored and East Asian wide
// code points count as two columns. Invalid bytes count as one column.
std::size_t visible_width(const std::string& text);

// Pads with spaces until the visible width reaches `width` (never truncates).
std::string pad_right(const std::string& text, std::size_t width);

} // namespace util::text
