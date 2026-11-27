#pragma once

#include "cli/common.hpp"

#include <functional>
#include <stdexcept>
#include <string>
#include <utility>

namespace cli {

// Expected command failure. `code` is the process exit code; the wrapper in
// add_command prints it as an Error/Suggestion block and sets exit_code.
struct SeleError : std::runtime_error {
    SeleError(int code, std::string message, std::string suggestion = "")
        : std::runtime_error(std::move(message)), code(code),
          suggestion(std::move(suggestion)) {}

    int code;
    std::string suggestion;
};

// Handler runs with an initialized Context and returns the process exit code.
// Throw SeleError for usage/state failures; other exceptions become ENV_ERROR.
using Handler = std::function<int(Context&)>;

inline CLI::App* add_command(CLI::App& parent, GlobalOptions& global, int& exit_code,
                             const std::string& name, const std::string& description,
                             Handler handler, const std::string& footer = "") {
    auto* cmd = parent.add_subcommand(name, description);
    add_global_opts(cmd, global);
    if (!footer.empty()) cmd->footer(footer);
    cmd->callback([&global, &exit_code, handler = std::move(handler)]() {
        const auto ctx = make_context(global);
        try {
            exit_code = handler(*ctx);
        } catch (const SeleError& error) {
            fail(*ctx, exit_code, error.code, error.what(), error.suggestion);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });
    return cmd;
}

} // namespace cli
