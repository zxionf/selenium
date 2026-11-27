#include "cli/common.hpp"

#include "cli/commands.hpp"
#include "cli/refs.hpp"
#include "cli/spec.hpp"
#include "core/config.hpp"
#include "core/entity.hpp"
#include "core/status.hpp"
#include "core/event.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
#include "core/id.hpp"
#include "core/store.hpp"
#include "util/color.hpp"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace {

struct CommitArgs {
    std::string task;
    std::string step;
    std::string message;
    std::string plan;
    std::string line;
    std::vector<std::string> files;
};

struct DiffArgs {
    std::string task;
    bool stat{false};
};

struct LogArgs {
    int limit{20};
};

struct ReconcileArgs {
    std::string sync_to;
};

struct StashArgs {
    std::string task;
    std::string plan;
    std::string line;
    std::string message;
};

struct BranchArgs {
    std::string name;
};

} // namespace

void register_git_cmds(CLI::App& app, GlobalOptions& global, int& exit_code) {
    auto* git = app.add_subcommand("git", "Git proxy commands");
    add_global_opts(git, global);

    auto short_flag = std::make_shared<bool>(false);
    auto* status_cmd = cli::add_command(
        *git, global, exit_code, "status", "Run git status",
        [short_flag](Context& ctx) {
            std::vector<std::string> args{"status"};
            if (*short_flag) args.push_back("--short");
            const auto result = core::git::run(ctx.paths.root, args);
            ctx.out.print_both(result.output,
                               {{"command", "git.status"},
                                {"ok", result.code == 0},
                                {"output", result.output}});
            return result.code == 0 ? 0 : exit_codes::ENV_ERROR;
        });
    status_cmd->add_flag("--short", *short_flag, "Short format");

    auto diff_args = std::make_shared<DiffArgs>();
    auto* diff_cmd = cli::add_command(
        *git, global, exit_code, "diff", "Run git diff",
        [diff_args](Context& ctx) {
            std::vector<std::string> args{"diff"};
            if (diff_args->stat) args.push_back("--stat");
            const auto result = core::git::run(ctx.paths.root, args);
            ctx.out.print_both(result.output,
                               {{"command", "git.diff"},
                                {"ok", result.code == 0},
                                {"output", result.output}});
            return result.code == 0 ? 0 : exit_codes::ENV_ERROR;
        });
    diff_cmd->add_option("--task", diff_args->task, "Task id (label only)");
    diff_cmd->add_flag("--stat", diff_args->stat, "Show diff stat");

    auto log_args = std::make_shared<LogArgs>();
    auto* log_cmd = cli::add_command(
        *git, global, exit_code, "log", "Run git log",
        [log_args](Context& ctx) {
            const auto result = core::git::run(
                ctx.paths.root,
                {"log", "-n", std::to_string(log_args->limit), "--oneline"});
            ctx.out.print_both(result.output,
                               {{"command", "git.log"},
                                {"ok", result.code == 0},
                                {"output", result.output}});
            return result.code == 0 ? 0 : exit_codes::ENV_ERROR;
        });
    log_cmd->add_option("--limit", log_args->limit, "Number of commits")->default_val(20);

    auto commit_args = std::make_shared<CommitArgs>();
    auto* commit_cmd = cli::add_command(
        *git, global, exit_code, "commit", "Commit through sele",
        [commit_args](Context& ctx) {
            int code = 0;
            if (ctx.drift == 2 || ctx.drift == 3) {
                fail(ctx, code, exit_codes::ENV_ERROR,
                     "Git drift " + ctx.drift_message + "; resolve before committing");
                return code;
            }
            core::model::Task task;
            if (!load_task(ctx, code, commit_args->task, commit_args->plan, commit_args->line,
                           task)) {
                return code;
            }
            if (task.status != core::status::kInProgress) {
                fail(ctx, code, exit_codes::STATE_CONFLICT,
                     "Task " + task.id + " is " + task.status + ", expected in_progress");
                return code;
            }
            auto* step = find_step(task, commit_args->step);
            if (step == nullptr) {
                fail(ctx, code, exit_codes::USAGE_ERROR,
                     "Step not found: " + commit_args->step);
                return code;
            }
            if (step->status != core::status::kInProgress) {
                fail(ctx, code, exit_codes::STATE_CONFLICT,
                     "Step " + step->id + " is " + step->status + ", expected in_progress");
                return code;
            }

            const auto config = core::config::load(ctx.paths);
            std::string message = commit_args->message;
            if (config.message_convention == "sele") {
                message = "sele(" + task.id + "/" + step->id + "): " + message;
            }
            if (config.module_scope != "off" && !commit_args->files.empty()) {
                std::vector<std::string> outside;
                for (const auto& file : commit_args->files) {
                    bool inside = false;
                    for (const auto& module : task.modules) {
                        if (file.find(module) != std::string::npos) {
                            inside = true;
                            break;
                        }
                    }
                    if (!inside) outside.push_back(file);
                }
                if (!outside.empty()) {
                    std::string joined;
                    for (const auto& file : outside) joined += (joined.empty() ? "" : ",") + file;
                    if (config.module_scope == "block") {
                        fail(ctx, code, exit_codes::STATE_CONFLICT,
                             "Files outside task modules: " + joined);
                        return code;
                    }
                    ctx.out.print_text(util::color::warn("Warning:") +
                                       " files outside task modules: " + joined);
                }
            }

            std::vector<std::string> add{"add"};
            if (commit_args->files.empty()) {
                add.push_back("-A");
            } else {
                for (const auto& file : commit_args->files) add.push_back(file);
            }
            const auto add_result = core::git::run(ctx.paths.root, add);
            if (add_result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR, "git add failed: " + add_result.output);
                return code;
            }
            const auto commit_result = core::git::run(ctx.paths.root, {"commit", "-m", message});
            if (commit_result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR,
                     "git commit failed: " + commit_result.output);
                return code;
            }

            const std::string commit = core::git::head(ctx.paths);
            core::model::Event event;
            event.ts = core::model::now_utc();
            event.actor = "agent";
            event.op = "git.commit";
            event.entity = {{"type", "step"},
                            {"plan", task.plan},
                            {"line", task.line},
                            {"task", task.id},
                            {"step", step->id}};
            event.after = commit;
            event.reason = message;
            core::event::append(ctx.paths, event);
            ctx.out.print_both("Committed " + commit,
                               {{"commit", commit}, {"task", task.id}, {"step", step->id}});
            return 0;
        });
    commit_cmd->add_option("--task", commit_args->task, "Task id")->required();
    commit_cmd->add_option("--step", commit_args->step, "Step id")->required();
    commit_cmd->add_option("--message", commit_args->message, "Commit message")->required();
    commit_cmd->add_option("--files", commit_args->files, "Files to add (repeatable)")
        ->delimiter(',');
    commit_cmd->add_option("--plan", commit_args->plan, "Plan id");
    commit_cmd->add_option("--line", commit_args->line, "Line id");

    auto stash_args = std::make_shared<StashArgs>();
    auto stash_cmd_ptr = std::make_shared<CLI::App*>(nullptr);
    auto* stash_cmd = cli::add_command(
        *git, global, exit_code, "stash", "Stash changes for a task",
        [stash_args, stash_cmd_ptr](Context& ctx) {
            if (*stash_cmd_ptr != nullptr && (*stash_cmd_ptr)->got_subcommand("pop")) return 0;
            int code = 0;
            if (stash_args->task.empty()) {
                fail(ctx, code, exit_codes::USAGE_ERROR, "Pass --task");
                return code;
            }
            core::model::Task task;
            if (!load_task(ctx, code, stash_args->task, stash_args->plan, stash_args->line,
                           task)) {
                return code;
            }
            std::string message = "sele:" + task.id;
            if (!stash_args->message.empty()) message += " " + stash_args->message;
            const auto result = core::git::run(
                ctx.paths.root, {"stash", "push", "-m", message, "--", ".", ":(exclude).sele"});
            if (result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR, "git stash failed: " + result.output);
                return code;
            }
            ctx.out.print_both("Stashed for " + task.id,
                               {{"task", task.id}, {"message", message}});
            return 0;
        });
    *stash_cmd_ptr = stash_cmd;
    stash_cmd->add_option("--task", stash_args->task, "Task id");
    stash_cmd->add_option("--plan", stash_args->plan, "Plan id");
    stash_cmd->add_option("--line", stash_args->line, "Line id");
    stash_cmd->add_option("--message", stash_args->message, "Stash message");

    auto* stash_pop_cmd = cli::add_command(
        *stash_cmd, global, exit_code, "pop", "Pop the latest stash",
        [](Context& ctx) {
            int code = 0;
            const auto result = core::git::run(ctx.paths.root, {"stash", "pop"});
            if (result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR,
                     "git stash pop failed: " + result.output);
                return code;
            }
            ctx.out.print_both("Popped stash", {{"command", "git.stash.pop"}});
            return 0;
        });
    (void)stash_pop_cmd;

    auto* branch_cmd = git->add_subcommand("branch", "Branch operations");
    add_global_opts(branch_cmd, global);
    auto create_branch_args = std::make_shared<BranchArgs>();
    auto* create_branch_cmd = cli::add_command(
        *branch_cmd, global, exit_code, "create", "Create a branch",
        [create_branch_args](Context& ctx) {
            int code = 0;
            if (!core::id::valid_name(create_branch_args->name)) {
                fail(ctx, code, exit_codes::USAGE_ERROR,
                     "Invalid branch name: " + create_branch_args->name);
                return code;
            }
            const auto result = core::git::run(ctx.paths.root, {"branch", create_branch_args->name});
            if (result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR, "git branch failed: " + result.output);
                return code;
            }
            ctx.out.print_both("Created branch " + create_branch_args->name,
                               {{"branch", create_branch_args->name}});
            return 0;
        });
    create_branch_cmd->add_option("name", create_branch_args->name, "Branch name")->required();

    auto switch_branch_args = std::make_shared<BranchArgs>();
    auto* switch_branch_cmd = cli::add_command(
        *branch_cmd, global, exit_code, "switch", "Switch branches",
        [switch_branch_args](Context& ctx) {
            int code = 0;
            const auto result = core::git::run(ctx.paths.root, {"switch", switch_branch_args->name});
            if (result.code != 0) {
                fail(ctx, code, exit_codes::ENV_ERROR, "git switch failed: " + result.output);
                return code;
            }
            ctx.out.print_both("Switched to " + switch_branch_args->name,
                               {{"branch", switch_branch_args->name}});
            return 0;
        });
    switch_branch_cmd->add_option("name", switch_branch_args->name, "Branch name")->required();

    auto* health_cmd = cli::add_command(
        *git, global, exit_code, "health", "Show git health", [](Context& ctx) {
            nlohmann::json git = {{"head", core::git::head(ctx.paths)},
                                  {"branch", core::git::branch(ctx.paths)}};
            const auto status = core::git::run(ctx.paths.root, {"status", "--porcelain"});
            git["dirty"] = !status.output.empty();
            ctx.out.print_both(
                "Git " + git["branch"].get<std::string>() + " " +
                    git["head"].get<std::string>() +
                    (git["dirty"].get<bool>() ? " (dirty)" : " (clean)"),
                {{"command", "git.health"}, {"git", git}});
            return 0;
        });
    (void)health_cmd;

    auto reconcile_args = std::make_shared<ReconcileArgs>();
    auto* reconcile_cmd = cli::add_command(
        *git, global, exit_code, "reconcile", "Accept the current git HEAD",
        [reconcile_args](Context& ctx) {
            int code = 0;
            if (reconcile_args->sync_to.empty()) {
                fail(ctx, code, exit_codes::USAGE_ERROR, "Pass --sync-to <commit>");
                return code;
            }
            const auto sha = reconcile_args->sync_to;
            if (core::git::run(ctx.paths.root, {"cat-file", "-e", sha + "^{commit}"}).code != 0) {
                fail(ctx, code, exit_codes::USAGE_ERROR, "Unknown commit: " + sha);
                return code;
            }
            core::fsys::write_atomic(
                ctx.paths.cache / "git-fingerprint.json",
                nlohmann::json({{"head", sha}, {"branch", core::git::branch(ctx.paths)}})
                        .dump(2) +
                    "\n");
            append_event(ctx.paths, "human", "git.reconcile", {{"type", "git"}},
                         ctx.drift_message.empty() ? nlohmann::json(nullptr)
                                                   : nlohmann::json(ctx.drift_message),
                         sha, "sync-to");
            ctx.out.print_both("Accepted HEAD " + sha,
                               {{"command", "git.reconcile"}, {"head", sha}});
            return 0;
        });
    reconcile_cmd->add_option("--sync-to", reconcile_args->sync_to, "Accept this HEAD");
}
