#pragma once

#include <string>

namespace util::color {

enum class Mode {
    AUTO,   // TTY + NO_COLOR/TERM checks
    ALWAYS, // force on
    NEVER   // force off
};

enum class Stream {
    STDOUT,
    STDERR
};

// Applies the color mode, probes stdout/stderr, and enables ANSI on Windows.
// Safe to call more than once; environment overrides are only consulted in AUTO.
void init(Mode mode);

// Whether styling is active for the given stream. JSON output must not style.
bool enabled(Stream stream = Stream::STDOUT);

// Semantic styles. Prefer these over raw escape sequences in CLI code.
std::string success(const std::string& text, Stream stream = Stream::STDOUT);
std::string error(const std::string& text, Stream stream = Stream::STDOUT);
std::string warn(const std::string& text, Stream stream = Stream::STDOUT);
std::string info(const std::string& text, Stream stream = Stream::STDOUT);
std::string heading(const std::string& text, Stream stream = Stream::STDOUT);
std::string id(const std::string& text, Stream stream = Stream::STDOUT);
std::string muted(const std::string& text, Stream stream = Stream::STDOUT);
std::string label(const std::string& text, Stream stream = Stream::STDOUT);
std::string progress(const std::string& text, Stream stream = Stream::STDOUT);

// Colors the value according to its workflow status; unknown values pass through.
std::string status(const std::string& value, Stream stream = Stream::STDOUT);

// Short display name, at most 6 chars.
std::string short_status(const std::string& value);

// Colors an event op by prefix (done=green, fail/abort=red, pause/block=yellow, start=cyan).
std::string op(const std::string& value, Stream stream = Stream::STDOUT);

} // namespace util::color
