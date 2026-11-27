#include "cli/commands.hpp"
#include "cli/common.hpp"

#include <CLI/CLI.hpp>
#include <sele_version.hpp>

int main(int argc, char** argv) {
    CLI::App app{"sele — constraint-first agent task ledger"};
    app.set_version_flag("--version", SELE_VERSION_STRING);

    GlobalOptions global;
    add_global_opts(&app, global);

    int exit_code = 0;
    register_init_cmd(app, global, exit_code);
    register_version_cmd(app, global, exit_code);
    register_plan_cmds(app, global, exit_code);
    register_line_cmds(app, global, exit_code);
    register_task_cmds(app, global, exit_code);
    register_step_cmds(app, global, exit_code);
    register_query_cmds(app, global, exit_code);
    register_git_cmds(app, global, exit_code);
    register_cache_cmds(app, global, exit_code);
    register_config_cmds(app, global, exit_code);
    register_agent_cmd(app, global, exit_code);
    register_completion_cmd(app, global, exit_code);

    app.require_subcommand(1);
    app.footer(R"(
Workflow:
  sele plan new demo --goal "g" --acceptance "a" --lines auth
  sele plan submit demo && sele plan approve demo --by human:you
  sele line new auth --plan demo --goal "g" --modules core
  sele plan switch demo && sele line switch auth
  sele task add "login" --acceptance "token"
  sele task start --next && sele step start && sele step done
  sele task done && sele line done auth && sele plan done demo

Examples:
  sele status
  sele next --resume
  sele task
  sele completion bash > ~/.sele-completion.bash

Exit codes: 0 ok | 1 usage | 2 state conflict | 3 check failed | 4 environment
Environment: NO_COLOR, CLICOLOR_FORCE
Flags: --output text|json  --color auto|always|never  --no-hints
)");
    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& error) {
        return app.exit(error);
    }
    return exit_code;
}
