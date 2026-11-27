#pragma once

#include "core/store.hpp"
#include "util/exit_codes.hpp"
#include "util/output.hpp"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <vector>

struct GlobalOptions {
    std::string root{"."};
    std::string output{"text"};
    // Empty means "use .sele/config.json"; CLI11 fills it only when passed.
    std::string color;
    bool no_hints{false};
    bool quiet{false};
};

void add_global_opts(CLI::App* app, GlobalOptions& options);

struct Context {
    core::store::Paths paths;
    util::Output out;
    int drift{0};
    std::string drift_message;
    bool hints{true};
};

std::shared_ptr<Context> make_context(const GlobalOptions& options);

struct TaskRef {
    std::string plan;
    std::string line;
    std::string id;
};

// Accepts "T1", "line.T1", or "plan.line.T1".
TaskRef parse_task_ref(const std::string& raw, const std::string& plan, const std::string& line);

std::vector<std::string> split_csv(const std::string& value);

// Reads a string field from cache/context.json; empty when absent or invalid.
std::string context_value(const core::store::Paths& paths, const char* key);

// Loads the single in_progress task, or fails with a next-step suggestion.
bool load_current_task(Context& ctx, int& exit_code, core::model::Task& out);

// Stable dependency-first order; cycles fall back in place.
std::vector<core::model::Task> topo_sort(std::vector<core::model::Task> tasks);

// Ready = todo/paused, no in_progress task anywhere, active plan/line, deps done.
bool task_ready(const core::model::Task& task, const std::vector<core::model::Plan>& plans,
                const std::vector<core::model::Line>& lines,
                const std::vector<core::model::Task>& tasks);

// Ready tasks in dependency order (uses the store snapshot).
std::vector<core::model::Task> ready_tasks(Context& ctx);

// Throw SeleError for failures; the command wrapper prints it and exits.
[[noreturn]] void fail(Context& ctx, int& exit_code, int code, const std::string& message,
                       const std::string& suggestion = "");

// Success output with optional next-step hints (suppressed by --no-hints).
void succeed(Context& ctx, const std::string& text, const nlohmann::json& json,
             const std::vector<std::string>& next = {});

void append_event(const core::store::Paths& paths, const std::string& actor,
                  const std::string& op, const nlohmann::json& entity,
                  const nlohmann::json& before, const nlohmann::json& after,
                  const std::string& reason);

void register_init_cmd(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_version_cmd(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_plan_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_line_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_task_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_step_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_query_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_git_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_cache_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_config_cmds(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_agent_cmd(CLI::App& app, GlobalOptions& global, int& exit_code);
void register_completion_cmd(CLI::App& app, GlobalOptions& global, int& exit_code);
