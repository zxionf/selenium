#include "cli/common.hpp"

#include "cli/commands.hpp"
#include "cli/spec.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/store.hpp"
#include "util/color.hpp"

#include <nlohmann/json.hpp>

void register_init_cmd(CLI::App& app, GlobalOptions& global, int& exit_code) {
    cli::add_command(app, global, exit_code, "init", "Create the .sele layout",
                     [](Context& ctx) {
                         core::store::ensure_layout(ctx.paths);
                         core::config::save(ctx.paths, core::config::load(ctx.paths));
                         const bool has_log = core::fsys::exists(ctx.paths.log);
                         nlohmann::json result = {{"ok", true},
                                                  {"root", ctx.paths.root.string()},
                                                  {"sele", ctx.paths.sele.string()},
                                                  {"log", has_log}};
                         ctx.out.print_both(util::color::success("Initialized") + " " +
                                                ctx.paths.sele.string(),
                                            result);
                         return 0;
                     });
}
