#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace cli {

// Expected command failure. The CLI wrapper prints Error/Suggestion and turns
// this into the process exit code; handlers never need to touch exit_code.
struct SeleError : std::runtime_error {
    SeleError(int code, std::string message, std::string suggestion = "")
        : std::runtime_error(std::move(message)), code(code),
          suggestion(std::move(suggestion)) {}

    int code;
    std::string suggestion;
};

} // namespace cli
