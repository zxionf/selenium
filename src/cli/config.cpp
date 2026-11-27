#include "cli/common.hpp"

#include "cli/commands.hpp"
#include "cli/spec.hpp"
#include "core/config.hpp"
#include "util/color.hpp"

#include <sstream>

void register_config_cmds(CLI::App& app, GlobalOptions& global, int& exit_code) {
    cli::add_command(
        app, global, exit_code, "config", "Show the effective configuration",
        [](Context& ctx) {
            const auto config = core::config::load(ctx.paths);
            std::ostringstream text;
            text << util::color::label("git_mode") << "=" << config.git_mode << "\n"
                 << util::color::label("module_scope") << "=" << config.module_scope << "\n"
                 << util::color::label("message_convention") << "=" << config.message_convention
                 << "\n"
                 << util::color::label("color") << "=" << config.color << "\n"
                 << util::color::label("warn_after_skips") << "=" << config.warn_after_skips
                 << "\n"
                 << util::color::label("escalate_after_skips") << "="
                 << config.escalate_after_skips << "\n";
            ctx.out.print_both(
                text.str(),
                {{"command", "config.show"},
                 {"git_mode", config.git_mode},
                 {"module_scope", config.module_scope},
                 {"message_convention", config.message_convention},
                 {"color", config.color},
                 {"warn_after_skips", config.warn_after_skips},
                 {"escalate_after_skips", config.escalate_after_skips}});
            return 0;
        });
}
