#include "cli/common.hpp"

#include "cli/commands.hpp"
#include "core/entity.hpp"
#include "core/event.hpp"
#include "core/config.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
#include "core/id.hpp"
#include "core/store.hpp"
#include "util/color.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::string context_plan(const core::store::Paths& paths) {
    return context_value(paths, "plan");
}

struct NextArgs {
    std::string plan;
    std::string line;
    bool resume{false};
};

struct StatusArgs {
    std::string plan;
    bool with_git{false};
};

struct TreeArgs {
    std::string plan;
    bool all{false};
};

struct LogArgs {
    std::string plan;
    std::string line;
    std::string task;
    std::string since;
    std::string step;
    bool decisions{false};
    bool replay{false};
    int limit{20};
};

struct CheckArgs {
    std::string plan;
};

struct DecisionArgs {
    std::string content;
    std::string plan;
    std::string line;
    std::string task;
    std::string step;
};

std::string compact_stamp() {
    std::string stamp;
    for (const char character : core::model::now_utc()) {
        if (character >= '0' && character <= '9') stamp += character;
    }
    return stamp;
}

} // namespace

void register_query_cmds(CLI::App& app, GlobalOptions& global, int& exit_code) {
    auto next_args = std::make_shared<NextArgs>();
    auto* next_cmd = app.add_subcommand("next", "List ready tasks in topological order");
    add_global_opts(next_cmd, global);
    next_cmd->add_option("--plan", next_args->plan, "Filter by plan");
    next_cmd->add_option("--line", next_args->line, "Filter by line");
    next_cmd->add_flag("--resume", next_args->resume, "Put paused tasks first");
    next_cmd->callback([&global, &exit_code, next_args]() {
        const auto ctx = make_context(global);
        try {
            const auto plans = core::store::load_plans(ctx->paths);
            const auto lines = core::store::load_lines(ctx->paths);
            const auto tasks = core::store::load_tasks(ctx->paths);

            std::vector<core::model::Task> ready;
            for (const auto& task : tasks) {
                if (!next_args->plan.empty() && task.plan != next_args->plan) continue;
                if (!next_args->line.empty() && task.line != next_args->line) continue;
                if (task_ready(task, plans, lines, tasks)) ready.push_back(task);
            }
            if (next_args->resume) {
                std::stable_sort(ready.begin(), ready.end(),
                                 [](const core::model::Task& left, const core::model::Task& right) {
                                     return left.status == "paused" && right.status != "paused";
                                 });
            }
            std::stable_sort(ready.begin(), ready.end(),
                             [](const core::model::Task& left, const core::model::Task& right) {
                                 if (left.created_at != right.created_at) {
                                     return left.created_at < right.created_at;
                                 }
                                 return left.uid < right.uid;
                             });
            ready = topo_sort(ready);

            nlohmann::json items = nlohmann::json::array();
            std::string current;
            for (const auto& task : tasks) {
                if (task.status == "in_progress") current = task.id;
            }

            std::vector<std::string> blocked;
            if (ready.empty()) {
                const auto in_scope = [&](const core::model::Task& task) {
                    if (!next_args->plan.empty() && task.plan != next_args->plan) return false;
                    if (!next_args->line.empty() && task.line != next_args->line) return false;
                    return true;
                };
                bool saw_plan = false;
                for (const auto& plan : plans) {
                    if (!next_args->plan.empty() && plan.id != next_args->plan) continue;
                    saw_plan = true;
                    if (plan.status != "active") {
                        blocked.push_back("plan " + plan.id + " is " + plan.status +
                                          " (run sele plan submit/approve)");
                    }
                }
                if (!saw_plan) {
                    blocked.push_back(
                        "no plan yet (run sele plan new <id> --goal <g> --acceptance <a> --lines <l>)");
                }
                for (const auto& line : lines) {
                    if (!next_args->plan.empty() && line.plan != next_args->plan) continue;
                    if (!next_args->line.empty() && line.id != next_args->line) continue;
                    if (line.status != "active") {
                        blocked.push_back("line " + line.plan + "." + line.id + " is " +
                                          line.status + " (run sele line activate " + line.id +
                                          ")");
                    }
                }
                for (const auto& task : tasks) {
                    if (!in_scope(task)) continue;
                    if (task.status == "in_progress") {
                        blocked.push_back("task " + task.id +
                                          " is in progress (finish or pause it)");
                    }
                    if (task.status != "todo" && task.status != "paused") continue;
                    for (const auto& dep : task.depends) {
                        if (dep.value("type", "") != "task") continue;
                        const auto dep_uid = dep.value("uid", "");
                        const auto dep_id = dep.value("id", "");
                        bool done = false;
                        for (const auto& candidate : tasks) {
                            const bool matches =
                                !dep_uid.empty()
                                    ? candidate.uid == dep_uid
                                    : (candidate.id == dep_id && candidate.plan == task.plan &&
                                       candidate.line == task.line);
                            if (matches && (candidate.status == "done" ||
                                            candidate.status == "archived")) {
                                done = true;
                                break;
                            }
                        }
                        if (!done) {
                            blocked.push_back("task " + task.id + " waits for " +
                                              (dep_id.empty() ? dep_uid : dep_id));
                        }
                    }
                }
                std::set<std::string> seen;
                std::vector<std::string> unique;
                for (const auto& reason : blocked) {
                    if (seen.insert(reason).second) unique.push_back(reason);
                }
                blocked = std::move(unique);
                if (blocked.size() > 5) blocked.resize(5);
                if (blocked.empty()) blocked.push_back("no todo/paused task in scope");
            }

            for (const auto& task : ready) {
                items.push_back({{"id", task.id},
                                 {"uid", task.uid},
                                 {"plan", task.plan},
                                 {"line", task.line},
                                 {"title", task.title},
                                 {"status", task.status}});
            }
            std::ostringstream text;
            text << "Ready tasks: " << ready.size();
            for (const auto& task : ready) {
                text << "\n  " << task.id << " (" << task.plan << "." << task.line << ") "
                     << util::color::status(task.status) << "  " << task.title;
            }
            if (!blocked.empty()) {
                text << "\n" << util::color::warn("Blocked:");
                for (const auto& reason : blocked) text << "\n  " << reason;
            }
            nlohmann::json result = {{"command", "next"}, {"items", items}, {"blocked", blocked}};
            result["current"] = current.empty() ? nlohmann::json(nullptr) : nlohmann::json(current);
            ctx->out.print_both(text.str(), result);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto status_args = std::make_shared<StatusArgs>();
    auto* status_cmd = app.add_subcommand("status", "Show current state");
    add_global_opts(status_cmd, global);
    status_cmd->add_option("--plan", status_args->plan, "Plan id (defaults to context)");
    status_cmd->add_flag("--with-git", status_args->with_git, "Include git HEAD/branch/dirty");
    status_cmd->callback([&global, &exit_code, status_args]() {
        const auto ctx = make_context(global);
        try {
            std::string plan_id = status_args->plan;
            if (plan_id.empty()) plan_id = context_plan(ctx->paths);

            const auto plans = core::store::load_plans(ctx->paths);
            const auto lines = core::store::load_lines(ctx->paths);
            const auto tasks = core::store::load_tasks(ctx->paths);

            nlohmann::json plan_items = nlohmann::json::array();
            nlohmann::json line_items = nlohmann::json::array();
            nlohmann::json task_counts = nlohmann::json::object();
            std::string current;
            for (const auto& plan : plans) {
                if (!plan_id.empty() && plan.id != plan_id) continue;
                plan_items.push_back({{"id", plan.id}, {"status", plan.status}});
            }
            for (const auto& line : lines) {
                if (!plan_id.empty() && line.plan != plan_id) continue;
                line_items.push_back(
                    {{"plan", line.plan}, {"id", line.id}, {"status", line.status}});
            }
            for (const auto& task : tasks) {
                if (!plan_id.empty() && task.plan != plan_id) continue;
                task_counts[task.status] = task_counts.value(task.status, 0) + 1;
                if (task.status == "in_progress") current = task.id;
            }

            const auto config = core::config::load(ctx->paths);
            nlohmann::json warnings = nlohmann::json::array();
            for (const auto& task : tasks) {
                if (!plan_id.empty() && task.plan != plan_id) continue;
                if (task.status != "paused") continue;
                if (task.skipped_count >= config.escalate_after_skips) {
                    warnings.push_back(task.id + " skipped " +
                                       std::to_string(task.skipped_count) + " times (escalate)");
                } else if (task.skipped_count >= config.warn_after_skips) {
                    warnings.push_back(task.id + " skipped " +
                                       std::to_string(task.skipped_count) + " times (warn)");
                }
            }

            std::ostringstream text;
            const std::string plan_label =
                !plan_id.empty() ? plan_id
                                 : (plans.size() == 1 ? plans.front().id : std::string("<all>"));
            text << "Plan: " << util::color::id(plan_label);
            text << "\nLines: " << line_items.size();
            for (const auto& line : line_items) {
                text << "\n  " << util::color::status(line["status"].get<std::string>()) << "  "
                     << util::color::id(line["plan"].get<std::string>() + "." +
                                        line["id"].get<std::string>());
            }
            text << "\nTasks:";
            for (const auto& item : task_counts.items()) {
                text << " " << util::color::status(item.key()) << "="
                     << item.value().get<int>();
            }
            text << "\nCurrent: " << (current.empty() ? std::string("<none>") : util::color::id(current));
            for (const auto& warning : warnings) {
                text << "\n" << util::color::warn("Warning:") << " "
                     << warning.get<std::string>();
            }

            nlohmann::json git = nlohmann::json::object();
            if (status_args->with_git && core::git::present(ctx->paths.root)) {
                git = {{"head", core::git::head(ctx->paths)},
                       {"branch", core::git::branch(ctx->paths)}};
                const auto status = core::git::run(ctx->paths.root, {"status", "--porcelain"});
                git["dirty"] = !status.output.empty();
                text << "\nGit: " << git["branch"].get<std::string>() << " "
                     << git["head"].get<std::string>()
                     << (git["dirty"].get<bool>() ? " (dirty)" : " (clean)");
            }

            nlohmann::json result = {{"command", "status"},
                                     {"plan", plan_id.empty() ? nlohmann::json(nullptr)
                                                              : nlohmann::json(plan_id)},
                                     {"plans", plan_items},
                                     {"lines", line_items},
                                     {"tasks", task_counts},
                                     {"warnings", warnings},
                                     {"git", git}};
            result["current"] =
                current.empty() ? nlohmann::json(nullptr) : nlohmann::json(current);
            ctx->out.print_both(text.str(), result);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto tree_args = std::make_shared<TreeArgs>();
    auto* tree_cmd = app.add_subcommand("tree", "Show the plan/line/task/step tree");
    add_global_opts(tree_cmd, global);
    tree_cmd->add_option("--plan", tree_args->plan, "Plan id");
    tree_cmd->add_flag("--all", tree_args->all, "Include archived tasks");
    tree_cmd->callback([&global, &exit_code, tree_args]() {
        const auto ctx = make_context(global);
        try {
            const auto plans = core::store::load_plans(ctx->paths);
            const auto lines = core::store::load_lines(ctx->paths);
            const auto tasks = core::store::load_tasks(ctx->paths);

            nlohmann::json plan_items = nlohmann::json::array();
            std::ostringstream text;
            for (const auto& plan : plans) {
                if (!tree_args->plan.empty() && plan.id != tree_args->plan) continue;
                text << util::color::id(plan.id) << " [" << util::color::status(plan.status)
                     << "] " << plan.goal << "\n";
                nlohmann::json plan_item = {{"id", plan.id}, {"status", plan.status},
                                            {"goal", plan.goal}, {"lines", nlohmann::json::array()}};
                for (const auto& line : lines) {
                    if (line.plan != plan.id) continue;
                    text << "  " << util::color::id(line.id) << " ["
                         << util::color::status(line.status) << "] " << line.goal << "\n";
                    nlohmann::json line_item = {{"id", line.id}, {"status", line.status},
                                                {"goal", line.goal}, {"tasks", nlohmann::json::array()}};
                    for (const auto& task : tasks) {
                        if (task.plan != plan.id || task.line != line.id) continue;
                        if (!tree_args->all && task.status == "archived") continue;
                        text << "    " << util::color::id(task.id) << " ["
                             << util::color::status(task.status) << "] " << task.title << "\n";
                        nlohmann::json task_item = {{"id", task.id},
                                                    {"status", task.status},
                                                    {"title", task.title},
                                                    {"steps", nlohmann::json::array()}};
                        for (const auto& step : task.steps) {
                            text << "      " << util::color::id(step.id) << " ["
                                 << util::color::status(step.status) << "] " << step.title
                                 << "\n";
                            task_item["steps"].push_back(
                                {{"id", step.id}, {"status", step.status}, {"title", step.title}});
                        }
                        line_item["tasks"].push_back(task_item);
                    }
                    plan_item["lines"].push_back(line_item);
                }
                plan_items.push_back(plan_item);
            }
            ctx->out.print_both(text.str(), {{"command", "tree"}, {"plans", plan_items}});
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto log_args = std::make_shared<LogArgs>();
    auto* log_cmd = app.add_subcommand("log", "Show the event log");
    add_global_opts(log_cmd, global);
    log_cmd->add_option("--plan", log_args->plan, "Filter by plan");
    log_cmd->add_option("--line", log_args->line, "Filter by line");
    log_cmd->add_option("--task", log_args->task, "Filter by task id");
    log_cmd->add_flag("--decisions", log_args->decisions, "Only decision events");
    log_cmd->add_flag("--replay", log_args->replay, "Print the full timeline");
    log_cmd->add_option("--since", log_args->since, "Only events at or after this timestamp");
    log_cmd->add_option("--step", log_args->step, "Filter by step id");
    log_cmd->add_option("--limit", log_args->limit, "Maximum events")->default_val(20);
    log_cmd->callback([&global, &exit_code, log_args, log_cmd]() {
        if (log_cmd->got_subcommand("compact")) return;
        const auto ctx = make_context(global);
        try {
            auto events = core::event::load(ctx->paths);
            std::vector<core::model::Event> filtered;
            for (const auto& event : events) {
                if (log_args->decisions && event.op != "decision") continue;
                if (!log_args->plan.empty() && event.entity.value("plan", "") != log_args->plan) {
                    continue;
                }
                if (!log_args->line.empty() && event.entity.value("line", "") != log_args->line) {
                    continue;
                }
                if (!log_args->task.empty() && event.entity.value("task", "") != log_args->task) {
                    continue;
                }
                if (!log_args->step.empty() && event.entity.value("step", "") != log_args->step) {
                    continue;
                }
                if (!log_args->since.empty() && event.ts < log_args->since) continue;
                filtered.push_back(event);
            }
            const std::size_t limit =
                log_args->replay
                    ? filtered.size()
                    : (log_args->limit < 0 ? 0 : static_cast<std::size_t>(log_args->limit));
            if (filtered.size() > limit) {
                filtered.erase(filtered.begin(), filtered.end() - static_cast<std::ptrdiff_t>(limit));
            }
            nlohmann::json items = nlohmann::json::array();
            std::ostringstream text;
            for (const auto& event : filtered) {
                nlohmann::json item = core::model::to_json(event);
                items.push_back(item);
                std::string entity;
                const auto append = [&](const char* key) {
                    const auto value = event.entity.value(key, "");
                    if (value.empty()) return;
                    if (!entity.empty()) entity += ".";
                    entity += value;
                };
                append("plan");
                append("line");
                append("task");
                append("step");
                if (entity.empty()) entity = event.entity.value("type", "");
                text << util::color::muted(event.ts) << "  " << util::color::op(event.op) << "  "
                     << util::color::id(entity) << "  " << event.reason << "\n";
                if (log_args->replay) {
                    text << "    " << event.before.dump() << " -> " << event.after.dump()
                         << "\n";
                }
            }
            ctx->out.print_both(text.str(), {{"command", "log"}, {"items", items}});
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto* compact_cmd = log_cmd->add_subcommand("compact", "Move the event log to archive/");
    add_global_opts(compact_cmd, global);
    compact_cmd->callback([&global, &exit_code]() {
        const auto ctx = make_context(global);
        try {
            const auto content = core::fsys::read_file(ctx->paths.log);
            const auto target =
                ctx->paths.archive / ("log-" + compact_stamp() + ".jsonl");
            core::fsys::ensure_dir(ctx->paths.archive);
            core::fsys::write_atomic(target, content);
            core::fsys::write_atomic(ctx->paths.log, "");
            append_event(ctx->paths, "human", "log.compact", {{"type", "log"}}, nullptr,
                         target.filename().string(), "compact log");
            ctx->out.print_both("Compacted log to " + target.string(),
                                {{"command", "log.compact"},
                                 {"archive", target.string()}});
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto decision_args = std::make_shared<DecisionArgs>();
    auto* decision_cmd = app.add_subcommand("decision", "Record decisions");
    add_global_opts(decision_cmd, global);
    auto* record_cmd = decision_cmd->add_subcommand("record", "Record a decision event");
    add_global_opts(record_cmd, global);
    record_cmd->add_option("content", decision_args->content, "Decision content")->required();
    record_cmd->add_option("--plan", decision_args->plan, "Plan id");
    record_cmd->add_option("--line", decision_args->line, "Line id");
    record_cmd->add_option("--task", decision_args->task, "Task id");
    record_cmd->add_option("--step", decision_args->step, "Step id");
    record_cmd->callback([&global, &exit_code, decision_args]() {
        const auto ctx = make_context(global);
        nlohmann::json entity = {{"type", "decision"}};
        if (!decision_args->plan.empty()) entity["plan"] = decision_args->plan;
        if (!decision_args->line.empty()) entity["line"] = decision_args->line;
        if (!decision_args->task.empty()) entity["task"] = decision_args->task;
        if (!decision_args->step.empty()) entity["step"] = decision_args->step;
        try {
            append_event(ctx->paths, "human", "decision", entity, nullptr, nullptr,
                         decision_args->content);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        ctx->out.print_both("Recorded decision",
                            {{"command", "decision.record"}, {"entity", entity}});
    });

    auto check_args = std::make_shared<CheckArgs>();
    auto* check_cmd = app.add_subcommand("check", "Check .sele consistency");
    add_global_opts(check_cmd, global);
    check_cmd->add_option("--plan", check_args->plan, "Plan id");
    check_cmd->callback([&global, &exit_code, check_args]() {
        const auto ctx = make_context(global);
        try {
            std::vector<std::string> problems;
            const auto plans = core::store::load_plans(ctx->paths);
            const auto lines = core::store::load_lines(ctx->paths);
            const auto tasks = core::store::load_tasks(ctx->paths);

            const auto allowed_status = [](const std::string& value,
                                           std::initializer_list<const char*> allowed) {
                for (const char* item : allowed) {
                    if (value == item) return true;
                }
                return false;
            };

            std::map<std::string, const core::model::Line*> line_index;
            std::map<std::string, const core::model::Task*> task_index;
            for (const auto& line : lines) line_index[line.plan + "." + line.id] = &line;
            for (const auto& task : tasks) task_index[task.plan + "." + task.line + "." + task.id] = &task;

            for (const auto& plan : plans) {
                if (!check_args->plan.empty() && plan.id != check_args->plan) continue;
                if (plan.lines.empty()) problems.push_back("plan " + plan.id + " has no line");
                if (!allowed_status(plan.status, {"draft", "pending_approval", "active", "done",
                                                   "aborted", "archived"})) {
                    problems.push_back("plan " + plan.id + " has invalid status " + plan.status);
                }
                for (const auto& ref : plan.lines) {
                    if (line_index.find(plan.id + "." + ref.id) == line_index.end()) {
                        problems.push_back("plan " + plan.id + " references missing line " + ref.id);
                    }
                }
            }
            for (const auto& line : lines) {
                if (!check_args->plan.empty() && line.plan != check_args->plan) continue;
                if (!core::id::valid_name(line.id)) problems.push_back("invalid line id " + line.id);
                if (!allowed_status(line.status,
                                    {"draft", "active", "done", "blocked", "abandoned"})) {
                    problems.push_back("line " + line.id + " has invalid status " + line.status);
                }
                bool plan_found = false;
                for (const auto& plan : plans) {
                    if (plan.id == line.plan) plan_found = true;
                }
                if (!plan_found) {
                    problems.push_back("line " + line.id + " references missing plan " +
                                       line.plan);
                }
                if (!core::fsys::exists(core::store::line_path(ctx->paths, line.plan, line.id))) {
                    problems.push_back("line file missing: " + line.plan + "." + line.id);
                }
            }
            for (const auto& task : tasks) {
                if (!check_args->plan.empty() && task.plan != check_args->plan) continue;
                if (!core::id::valid_name(task.id)) problems.push_back("invalid task id " + task.id);
                if (!allowed_status(task.status, {"todo", "in_progress", "done", "pending_review",
                                                  "paused", "blocked", "failed", "archived"})) {
                    problems.push_back("task " + task.id + " has invalid status " + task.status);
                }
                for (const auto& step : task.steps) {
                    if (!allowed_status(step.status, {"todo", "in_progress", "done",
                                                      "pending_review", "blocked", "failed",
                                                      "skipped"})) {
                        problems.push_back("step " + step.id + " in task " + task.id +
                                           " has invalid status " + step.status);
                    }
                }
                if (line_index.find(task.plan + "." + task.line) == line_index.end()) {
                    problems.push_back("task " + task.id + " references missing line");
                }
                for (const auto& dep : task.depends) {
                    if (dep.value("type", "") != "task") continue;
                    const std::string dep_uid = dep.value("uid", "");
                    bool found = false;
                    if (!dep_uid.empty()) {
                        for (const auto& candidate : tasks) {
                            if (candidate.uid == dep_uid) found = true;
                        }
                    } else {
                        const auto key = dep.value("plan", task.plan) + "." +
                                         dep.value("line", task.line) + "." +
                                         dep.value("id", "");
                        found = task_index.find(key) != task_index.end();
                    }
                    if (!found) {
                        problems.push_back("task " + task.id + " depends on missing " +
                                           dep.value("id", dep.value("uid", "")));
                    }
                }
                if (task.status == "done") {
                    for (const auto& step : task.steps) {
                        if (step.status != "done" && step.status != "skipped") {
                            problems.push_back("done task " + task.id + " has step " + step.id +
                                               " " + step.status);
                        }
                    }
                }
                if (task.uid.empty()) problems.push_back("task " + task.id + " has empty uid");
            }
            std::vector<core::model::Event> events;
            try {
                events = core::event::load(ctx->paths);
            } catch (const std::exception& error) {
                problems.push_back(std::string("event log: ") + error.what());
            }

            // A task that was written by a revision-aware save must have at
            // least one event (creation or transition). rev == 0 marks data
            // from before revision tracking, which we cannot assert on.
            std::set<std::string> logged_uids;
            for (const auto& event : events) {
                if (!event.entity.is_object()) continue;
                const auto uid = event.entity.value("uid", "");
                if (!uid.empty()) logged_uids.insert(uid);
            }
            for (const auto& task : tasks) {
                if (task.rev == 0) continue;
                if (logged_uids.count(task.uid) != 0) continue;
                problems.push_back("task " + task.id + " (rev " +
                                   std::to_string(task.rev) +
                                   ") has no event in log.jsonl; the log may be incomplete");
            }

            const auto index_file = ctx->paths.cache / "index.json";
            const auto lock_dir = ctx->paths.cache / "sele.lock";
            if (core::fsys::exists(lock_dir)) {
                problems.push_back("lock directory present: " + lock_dir.string() +
                                   " (another sele may be running; remove it if stale)");
            }
            if (core::fsys::exists(index_file)) {
                try {
                    const auto index = nlohmann::json::parse(core::fsys::read_file(index_file));
                    if (index.contains("tasks") && index["tasks"].size() != tasks.size()) {
                        problems.push_back("cache/index.json task count mismatch; run cache rebuild");
                    }
                    if (index.contains("lines") && index["lines"].size() != lines.size()) {
                        problems.push_back("cache/index.json line count mismatch; run cache rebuild");
                    }
                } catch (...) {
                    problems.push_back("cache/index.json is invalid");
                }
            }
            if (core::fsys::exists(ctx->paths.archive)) {
                for (const auto& entry : std::filesystem::directory_iterator(ctx->paths.archive)) {
                    if (!entry.is_directory()) continue;
                    if (!core::fsys::exists(entry.path() / "_manifest.json")) {
                        problems.push_back("archive " + entry.path().filename().string() +
                                           " has no _manifest.json");
                    }
                }
            }
            {
                std::map<std::string, std::vector<std::string>> graph;
                for (const auto& task : tasks) {
                    auto& edges = graph[task.uid];
                    for (const auto& dep : task.depends) {
                        if (dep.value("type", "") != "task") continue;
                        const std::string dep_uid = dep.value("uid", "");
                        if (!dep_uid.empty()) edges.push_back(dep_uid);
                    }
                }
                std::function<bool(const std::string&, const std::string&,
                                   std::set<std::string>&)>
                    reach = [&](const std::string& from, const std::string& target,
                                std::set<std::string>& seen) -> bool {
                    if (from == target) return true;
                    if (!seen.insert(from).second) return false;
                    const auto found = graph.find(from);
                    if (found == graph.end()) return false;
                    for (const auto& next : found->second) {
                        if (reach(next, target, seen)) return true;
                    }
                    return false;
                };
                bool cycle = false;
                for (const auto& node : graph) {
                    for (const auto& next : node.second) {
                        std::set<std::string> seen;
                        if (reach(next, node.first, seen)) {
                            cycle = true;
                            break;
                        }
                    }
                    if (cycle) break;
                }
                if (cycle) problems.push_back("task dependency cycle detected");
            }

            nlohmann::json result = {{"command", "check"},
                                     {"ok", problems.empty()},
                                     {"problems", problems}};
            if (!problems.empty()) {
                std::string message = "check failed:";
                for (const auto& problem : problems) message += "\n  " + problem;
                fail(*ctx, exit_code, exit_codes::LINT_FAILED, message,
                     "Run sele status, sele task list, or sele log to inspect");
                return;
            }
            ctx->out.print_both(util::color::success("check passed"),
                                {{"command", "check"}, {"ok", true}, {"problems", problems}});
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });
}
