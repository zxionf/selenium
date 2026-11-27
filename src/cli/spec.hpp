#pragma once

#include "cli/common.hpp"
#include "cli/error.hpp"

#include <functional>
#include <string>
#include <utility>

namespace cli {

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
            ctx->out.error(error.what(), error.suggestion);
            exit_code = error.code;
        } catch (const std::exception& error) {
            ctx->out.error(error.what());
            exit_code = exit_codes::ENV_ERROR;
        }
    });
    return cmd;
}

} // namespace cli
