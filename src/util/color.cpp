#include "util/color.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <io.h>
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace util::color {

namespace {

Mode g_mode = Mode::AUTO;
bool g_stdout_tty = false;
bool g_stderr_tty = false;
bool g_vt_ok = true;

bool tty_of(std::FILE* stream) {
#if defined(_WIN32)
    return _isatty(_fileno(stream)) != 0;
#else
    return isatty(fileno(stream)) != 0;
#endif
}

bool enable_vt() {
#if defined(_WIN32)
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (handle == INVALID_HANDLE_VALUE || handle == nullptr) return false;
    DWORD mode = 0;
    if (GetConsoleMode(handle, &mode) == 0) return false;
    return SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
    return true;
#endif
}

bool no_color() { return std::getenv("NO_COLOR") != nullptr; }

bool forced() {
    const char* value = std::getenv("CLICOLOR_FORCE");
    return value != nullptr && std::strcmp(value, "0") != 0;
}

bool dumb_term() {
    const char* term = std::getenv("TERM");
    return term != nullptr && std::strcmp(term, "dumb") == 0;
}

bool resolve(Stream stream) {
    // An explicit mode always wins, so `--color always` still works when a
    // caller exports NO_COLOR (and `--color never` is respected everywhere).
    if (g_mode == Mode::ALWAYS) return true;
    if (g_mode == Mode::NEVER) return false;
    if (no_color()) return false;
    if (forced()) return true;
    if (dumb_term()) return false;
    const bool tty = stream == Stream::STDOUT ? g_stdout_tty : g_stderr_tty;
    return tty && g_vt_ok;
}

std::string paint(const char* code, const std::string& text, Stream stream) {
    if (!enabled(stream)) return text;
    return std::string("\033[") + code + "m" + text + "\033[0m";
}

bool contains(const std::string& value, const char* needle) {
    return value.find(needle) != std::string::npos;
}

} // namespace

void init(Mode mode) {
    g_mode = mode;
    g_stdout_tty = tty_of(stdout);
    g_stderr_tty = tty_of(stderr);
    // Best effort on every platform; Windows needs this flag for ANSI output.
    g_vt_ok = enable_vt();
}

bool enabled(Stream stream) { return resolve(stream); }

std::string success(const std::string& text, Stream stream) { return paint("32", text, stream); }
std::string error(const std::string& text, Stream stream) { return paint("31", text, stream); }
std::string warn(const std::string& text, Stream stream) { return paint("33", text, stream); }
std::string info(const std::string& text, Stream stream) { return paint("36", text, stream); }
std::string heading(const std::string& text, Stream stream) { return paint("1", text, stream); }
std::string id(const std::string& text, Stream stream) { return paint("36", text, stream); }
std::string muted(const std::string& text, Stream stream) { return paint("2", text, stream); }
std::string label(const std::string& text, Stream stream) { return paint("34", text, stream); }
std::string progress(const std::string& text, Stream stream) { return paint("32", text, stream); }

std::string short_status(const std::string& value) {
    if (value == "in_progress") return "active";
    if (value == "pending_review") return "review";
    if (value == "pending_approval") return "pend";
    if (value == "failed") return "fail";
    if (value == "blocked") return "block";
    if (value == "skipped") return "skip";
    if (value == "aborted") return "abort";
    if (value == "archived") return "arch";
    if (value == "abandoned") return "aband";
    return value;
}

std::string status(const std::string& value, Stream stream) {
    const std::string text = short_status(value);
    if (value == "done") return paint("32", text, stream);
    if (value == "in_progress") return paint("36", text, stream);
    if (value == "paused" || value == "pending_review" || value == "blocked") {
        return paint("33", text, stream);
    }
    if (value == "failed" || value == "abandoned" || value == "aborted") {
        return paint("31", text, stream);
    }
    if (value == "archived" || value == "skipped") return paint("2", text, stream);
    return text;
}

std::string op(const std::string& value, Stream stream) {
    if (contains(value, ".done") || value == "plan.done" || value == "line.done" ||
        value == "task.done") {
        return paint("32", value, stream);
    }
    if (contains(value, "fail") || contains(value, "abort") || contains(value, "reject")) {
        return paint("31", value, stream);
    }
    if (contains(value, "pause") || contains(value, "block")) {
        return paint("33", value, stream);
    }
    if (contains(value, "start")) return paint("36", value, stream);
    return value;
}

} // namespace util::color
