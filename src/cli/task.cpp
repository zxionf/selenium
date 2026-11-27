#include "cli/common.hpp"

#include "cli/commands.hpp"
#include "cli/refs.hpp"
#include "core/entity.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
#include "core/id.hpp"
#include "core/state.hpp"
#include "core/status.hpp"
#include "core/store.hpp"
#include "util/color.hpp"
#include "util/text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <iomanip>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

nlohmann::json task_entity(const core::model::Task& task) {
    return {{"type", "task"},
            {"plan", task.plan},
            {"line", task.line},
            {"task", task.id},
            {"uid", task.uid}};
}

nlohmann::json git_snapshot(const core::store::Paths& paths) {
    if (!core::git::present(paths.root)) return nlohmann::json::object();
    nlohmann::json snapshot = {{"head", core::git::head(paths)},
                               {"branch", core::git::branch(paths)}};
    nlohmann::json dirty = nlohmann::json::array();
    const auto status = core::git::run(paths.root, {"status", "--porcelain"});
    std::istringstream stream(status.output);
    std::string line;
    while (std::getline(stream, line)) {
        if (line.size() > 3) dirty.push_back(line.substr(3));
    }
    snapshot["dirty_files"] = dirty;
    return snapshot;
}

bool acceptance_ok(const core::model::Task& task) {
    for (const auto& acceptance : task.acceptance) {
        const bool human = acceptance.verified_by.rfind("human", 0) == 0;
        if (acceptance.status != "pass") return false;
        if (task.review_policy == "strict" && !human) return false;
        if (task.review_policy == "mixed" && acceptance.requires_human && !human) return false;
    }
    return true;
}

struct AddArgs {
    std::string title;
    std::string plan;
    std::string line;
    std::vector<std::string> modules;
    std::vector<std::string> depends;
    std::vector<std::string> acceptance;
    std::string review_policy{"mixed"};
    std::string actor{"agent"};
};

struct SelectArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::string reason;
    bool next{false};
};

struct PauseArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::string reason;
    std::string hint;
};

struct FailArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::string reason;
};

struct VerifyArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::string acceptance;
    std::string by{"human"};
};

struct ListArgs {
    std::string plan;
    std::string line;
    std::string status;
    bool all{false};
};

struct LocateArgs {
    std::string id;
    std::string plan;
    std::string line;
};

struct InsertArgs {
    std::string title;
    std::string line;
    std::string plan;
    std::string after;
    std::string before;
    std::vector<std::string> acceptance;
    bool pause_current{false};
};

struct MoveArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::string to_line;
};

struct UpdateTaskArgs {
    std::string id;
    std::string plan;
    std::string line;
    std::vector<std::string> modules;
    std::string review_policy;
};

} // namespace

void register_task_cmds(CLI::App& app, GlobalOptions& global, int& exit_code) {
    auto* task = app.add_subcommand("task", "Manage tasks");
    add_global_opts(task, global);
    task->footer("Examples:\n  sele task add \"login\" --acceptance \"token\"\n  sele task start --next\n  sele task done\n  sele task");

    struct TaskViewArgs {
        bool all{false};
        bool global{false};
    };
    auto view_args = std::make_shared<TaskViewArgs>();
    task->add_flag("--all", view_args->all, "Show all lines in the current plan");
    task->add_flag("--global", view_args->global, "Show all plans");
    task->callback([&global, &exit_code, view_args, task]() {
        for (const auto* sub : task->get_subcommands()) {
            if (sub->count() > 0) return;
        }
        const auto ctx = make_context(global);
        std::string plan_id;
        std::string line_id;
        if (core::fsys::exists(ctx->paths.context)) {
            try {
                const auto value = nlohmann::json::parse(core::fsys::read_file(ctx->paths.context));
                plan_id = value.value("plan", "");
                line_id = value.value("line", "");
            } catch (...) {
            }
        }

        std::vector<core::model::Line> selected;
        try {
            for (const auto& line : core::store::load_lines(ctx->paths)) {
                if (view_args->global) {
                    selected.push_back(line);
                    continue;
                }
                if (view_args->all) {
                    if (plan_id.empty() || line.plan == plan_id) selected.push_back(line);
                    continue;
                }
                if (line_id.empty()) continue;
                if (line.id != line_id) continue;
                if (!plan_id.empty() && line.plan != plan_id) continue;
                selected.push_back(line);
            }
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        if (selected.empty() && !view_args->global && !view_args->all) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                 "No current line; run sele line switch <id> or sele task --all");
            return;
        }

        std::ostringstream text;
        nlohmann::json lines_json = nlohmann::json::array();
        if (selected.empty()) {
            text << "No lines yet. Create one: sele line new <id> --plan <plan> --goal <g> "
                    "--acceptance <a> --modules <m>\n";
        }
        for (const auto& line : selected) {
            std::vector<core::model::Task> visible;
            for (const auto& candidate : line.tasks) {
                if (candidate.status == core::status::kArchived) continue;
                visible.push_back(candidate);
            }
            const auto ordered = topo_sort(visible);
            text << "Line " << line.plan << "." << line.id << " [" << line.status << "]\n";
            if (visible.empty()) text << "  (no tasks; add one with sele task add \"<title>\")\n";
            nlohmann::json items = nlohmann::json::array();
            for (const auto& candidate : ordered) {
                const std::string display = util::color::short_status(candidate.status);
                const std::size_t padding =
                    util::text::visible_width(display) < 7 ? 7 - util::text::visible_width(display) : 1;
                int done = 0;
                for (const auto& step : candidate.steps) {
                    if (step.status == core::status::kDone ||
                        step.status == core::status::kSkipped) {
                        ++done;
                    }
                }
                const std::string progress =
                    std::to_string(done) + "/" + std::to_string(candidate.steps.size());
                text << "  " << candidate.id << "  "
                     << util::color::status(candidate.status) << std::string(padding, ' ');
                if (!candidate.steps.empty()) {
                    text << util::color::progress(progress) << "  ";
                }
                if (candidate.status == core::status::kPendingReview) text << "[review]  ";
                text << candidate.title << "\n";
                items.push_back({{"id", candidate.id},
                                 {"uid", candidate.uid},
                                 {"title", candidate.title},
                                 {"status", candidate.status},
                                 {"steps_done", done},
                                 {"steps_total", candidate.steps.size()},
                                 {"depends", candidate.depends}});
            }
            lines_json.push_back({{"plan", line.plan},
                                  {"line", line.id},
                                  {"status", line.status},
                                  {"tasks", items}});
        }
        ctx->out.print_both(text.str(), {{"command", "task"}, {"lines", lines_json}});
    });

    auto add_args = std::make_shared<AddArgs>();
    auto* add_cmd = task->add_subcommand("add", "Add a task to an active line");
    add_global_opts(add_cmd, global);
    add_cmd->add_option("title", add_args->title, "Task title")->required();
    add_cmd->add_option("--line", add_args->line, "Line id (defaults to context)");
    add_cmd->add_option("--plan", add_args->plan, "Plan id");
    add_cmd->add_option("--modules", add_args->modules, "Allowed modules")
        ->delimiter(',');
    add_cmd->add_option("--depends", add_args->depends, "Depends on task id (repeatable)");
    add_cmd->add_option("--acceptance", add_args->acceptance,
                        "Acceptance description (repeatable)");
    add_cmd->add_option("--review-policy", add_args->review_policy, "strict|lenient|mixed")
        ->default_val("mixed")
        ->check(CLI::IsMember({"strict", "lenient", "mixed"}));
    add_cmd->add_option("--actor", add_args->actor, "Actor recorded in the event log")
        ->default_val("agent");
    add_cmd->callback([&global, &exit_code, add_args]() {
        const auto ctx = make_context(global);
        core::model::Line line;
        if (!find_line_by_id(*ctx, exit_code, add_args->plan, add_args->line, line)) return;
        if (line.status != core::status::kActive) {
            fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                 "Line " + line.id + " is " + line.status + ", expected active");
            return;
        }

        core::model::Task result;
        result.uid = core::id::new_task_uid();
        result.plan = line.plan;
        result.line = line.id;
        result.title = add_args->title;
        result.goal = add_args->title;
        result.status = core::status::kTodo;
        result.review_policy = add_args->review_policy;
        result.created_at = core::model::now_utc();
        result.modules = add_args->modules.empty() ? line.modules : add_args->modules;

        int index = 0;
        for (const auto& desc : add_args->acceptance) {
            core::model::Acceptance item;
            item.id = "A" + std::to_string(++index);
            item.desc = desc;
            result.acceptance.push_back(item);
        }
        for (const auto& dep : add_args->depends) {
            const auto ref = parse_task_ref(dep, line.plan, line.id);
            std::string uid;
            for (const auto& candidate : core::store::load_tasks(ctx->paths)) {
                if (candidate.plan != ref.plan) continue;
                if (candidate.line != ref.line) continue;
                if (candidate.id != ref.id) continue;
                uid = candidate.uid;
            }
            if (uid.empty()) {
                fail(*ctx, exit_code, exit_codes::USAGE_ERROR, "Dependency not found: " + dep);
                return;
            }
            result.depends.push_back({{"type", "task"}, {"uid", uid}});
        }

        try {
            result.id = next_task_id(ctx->paths, line.plan, line.id);
            core::store::save_task(ctx->paths, result);
            append_event(ctx->paths, add_args->actor, "task.add", task_entity(result), nullptr,
                         result.status, "create task");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Added " + result.id + " to " + line.plan + "." + line.id,
                {{"task", result.id}, {"uid", result.uid}, {"status", result.status}},
                {"sele task start " + result.id});
    });

    auto insert_args = std::make_shared<InsertArgs>();
    auto* insert_cmd = task->add_subcommand("insert", "Insert a task relative to another task");
    add_global_opts(insert_cmd, global);
    insert_cmd->add_option("title", insert_args->title, "Task title")->required();
    insert_cmd->add_option("--line", insert_args->line, "Line id (defaults to context)");
    insert_cmd->add_option("--plan", insert_args->plan, "Plan id");
    insert_cmd->add_option("--after", insert_args->after, "Insert after this task id");
    insert_cmd->add_option("--before", insert_args->before, "Insert before this task id");
    insert_cmd->add_option("--acceptance", insert_args->acceptance,
                           "Acceptance description (repeatable)");
    insert_cmd->add_flag("--pause-current", insert_args->pause_current,
                         "Pause the current in-progress task");
    insert_cmd->callback([&global, &exit_code, insert_args]() {
        const auto ctx = make_context(global);
        core::model::Line line;
        if (!find_line_by_id(*ctx, exit_code, insert_args->plan, insert_args->line, line)) return;
        if (line.status != core::status::kActive) {
            fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                 "Line " + line.id + " is " + line.status + ", expected active");
            return;
        }
        if (insert_args->after.empty() && insert_args->before.empty()) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR, "Pass --after or --before");
            return;
        }

        std::vector<core::model::Task> all;
        try {
            all = core::store::load_tasks(ctx->paths);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        if (!insert_args->before.empty()) {
            bool found = false;
            for (const auto& candidate : all) {
                if (candidate.id == insert_args->before && candidate.plan == line.plan &&
                    candidate.line == line.id) {
                    found = true;
                }
            }
            if (!found) {
                fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                     "Anchor task not found: " + insert_args->before);
                return;
            }
        }

        core::model::Task inserted;
        inserted.uid = core::id::new_task_uid();
        inserted.plan = line.plan;
        inserted.line = line.id;
        inserted.title = insert_args->title;
        inserted.goal = insert_args->title;
        inserted.status = core::status::kTodo;
        inserted.created_at = core::model::now_utc();
        inserted.modules = line.modules;
        int index = 0;
        for (const auto& desc : insert_args->acceptance) {
            core::model::Acceptance item;
            item.id = "A" + std::to_string(++index);
            item.desc = desc;
            inserted.acceptance.push_back(item);
        }
        if (!insert_args->after.empty()) {
            const auto ref = parse_task_ref(insert_args->after, line.plan, line.id);
            std::string anchor_uid;
            for (const auto& candidate : all) {
                if (candidate.plan != ref.plan) continue;
                if (candidate.line != ref.line) continue;
                if (candidate.id != ref.id) continue;
                anchor_uid = candidate.uid;
            }
            if (anchor_uid.empty()) {
                fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                     "Anchor task not found: " + insert_args->after);
                return;
            }
            inserted.depends.push_back({{"type", "task"}, {"uid", anchor_uid}});
        }

        try {
            inserted.id = next_task_id(ctx->paths, line.plan, line.id);
            core::store::save_task(ctx->paths, inserted);
            if (!insert_args->before.empty()) {
                for (auto& candidate : core::store::load_tasks(ctx->paths)) {
                    if (candidate.id != insert_args->before) continue;
                    if (candidate.plan != line.plan || candidate.line != line.id) continue;
                    candidate.depends.push_back({{"type", "task"}, {"uid", inserted.uid}});
                    core::store::save_task(ctx->paths, candidate);
                }
            }
            if (insert_args->pause_current) {
                for (auto& candidate : core::store::load_tasks(ctx->paths)) {
                    if (candidate.status != core::status::kInProgress) continue;
                    if (!core::state::task_transition(candidate.status, core::status::kPaused)) continue;
                    candidate.status = core::status::kPaused;
                    candidate.pause_context = {{"at", core::model::now_utc()},
                                               {"reason", "inserted " + inserted.id},
                                               {"current_step", candidate.current_step.empty()
                                                                    ? nlohmann::json(nullptr)
                                                                    : nlohmann::json(candidate.current_step)},
                                               {"resume_hint", ""}};
                    core::store::save_task(ctx->paths, candidate);
                    append_event(ctx->paths, "agent", "task.pause", task_entity(candidate),
                                 core::status::kInProgress, core::status::kPaused,
                                 "pause on insert");
                }
            }
            append_event(ctx->paths, "agent", "task.insert", task_entity(inserted), nullptr,
                         inserted.status, "insert task");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Inserted " + inserted.id + " into " + line.plan + "." + line.id,
                {{"task", inserted.id},
                 {"uid", inserted.uid},
                 {"status", inserted.status}},
                {"sele task start " + inserted.id});
    });

    auto start_args = std::make_shared<SelectArgs>();
    auto* start_cmd = task->add_subcommand("start", "Start a task (auto-pauses the current one)");
    add_global_opts(start_cmd, global);
    start_cmd->add_option("id", start_args->id,
                          "Task id (use --next to pick the first ready task)");
    start_cmd->add_flag("--next", start_args->next, "Start the first ready task");
    start_cmd->add_option("--plan", start_args->plan, "Plan id");
    start_cmd->add_option("--line", start_args->line, "Line id");
    start_cmd->add_option("--reason", start_args->reason, "Decision reason")
        ->default_val("start task");
    start_cmd->callback([&global, &exit_code, start_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (start_args->next) {
            if (!start_args->id.empty()) {
                fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                     "Pass either <id> or --next, not both");
                return;
            }
            auto ready = ready_tasks(*ctx);
            if (!start_args->plan.empty() || !start_args->line.empty()) {
                std::vector<core::model::Task> filtered;
                for (auto& candidate : ready) {
                    if (!start_args->plan.empty() && candidate.plan != start_args->plan) continue;
                    if (!start_args->line.empty() && candidate.line != start_args->line) continue;
                    filtered.push_back(candidate);
                }
                ready = std::move(filtered);
            }
            if (ready.empty()) {
                fail(*ctx, exit_code, exit_codes::USAGE_ERROR, "No ready task",
                     "Run sele next --resume, or sele status");
                return;
            }
            item = ready.front();
        } else if (start_args->id.empty()) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR, "Task id is required",
                 "Pass <id>, or use --next");
            return;
        } else if (!find_task(*ctx, exit_code, start_args->id, start_args->plan,
                              start_args->line, item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kInProgress)) return;

        try {
            for (const auto& dep : item.depends) {
                if (dep.value("type", "") != "task") continue;
                const std::string dep_uid = dep.value("uid", "");
                const std::string dep_id = dep.value("id", "");
                const std::string dep_plan = dep.value("plan", item.plan);
                const std::string dep_line = dep.value("line", item.line);
                std::vector<core::model::Task> matches;
                for (const auto& candidate : core::store::load_tasks(ctx->paths)) {
                    const bool by_uid = !dep_uid.empty() && candidate.uid == dep_uid;
                    const bool by_name = dep_uid.empty() && candidate.id == dep_id &&
                                         candidate.plan == dep_plan &&
                                         candidate.line == dep_line;
                    if (by_uid || by_name) matches.push_back(candidate);
                }
                if (matches.empty() || (matches.front().status != core::status::kDone &&
                                        matches.front().status != core::status::kArchived)) {
                    fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                         "Dependency " + dep_id + " is not done");
                    return;
                }
            }

            for (auto& candidate : core::store::load_tasks(ctx->paths)) {
                if (candidate.uid == item.uid || candidate.status != core::status::kInProgress)
                    continue;
                if (!core::state::task_transition(candidate.status, core::status::kPaused)) continue;
                candidate.status = core::status::kPaused;
                candidate.pause_context = {{"at", core::model::now_utc()},
                                           {"reason", "switched to " + item.id},
                                           {"current_step", candidate.current_step.empty()
                                                                ? nlohmann::json(nullptr)
                                                                : nlohmann::json(candidate.current_step)},
                                           {"resume_hint", ""},
                                           {"git_snapshot", git_snapshot(ctx->paths)}};
                core::store::save_task(ctx->paths, candidate);
                append_event(ctx->paths, "agent", "task.pause", task_entity(candidate),
                             core::status::kInProgress, core::status::kPaused,
                             "auto pause on switch");
            }
            for (auto& candidate : core::store::load_tasks(ctx->paths)) {
                if (candidate.uid == item.uid) continue;
                if (candidate.status != core::status::kPaused) continue;
                ++candidate.skipped_count;
                core::store::save_task(ctx->paths, candidate);
                append_event(ctx->paths, "agent", "task.skip", task_entity(candidate), nullptr,
                             candidate.skipped_count, "skipped by start " + item.id);
            }
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }

        item.status = core::status::kInProgress;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.start", task_entity(item),
                         core::status::kTodo,
                         item.status, start_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Started " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele step add " + item.id + " \"<title>\"", "sele step start " + item.id});
    });

    auto pause_args = std::make_shared<PauseArgs>();
    auto* pause_cmd = task->add_subcommand("pause", "Pause an in-progress task");
    add_global_opts(pause_cmd, global);
    pause_cmd->add_option("id", pause_args->id,
                          "Task id (defaults to the current in-progress task)");
    pause_cmd->add_option("--plan", pause_args->plan, "Plan id");
    pause_cmd->add_option("--line", pause_args->line, "Line id");
    pause_cmd->add_option("--reason", pause_args->reason, "Pause reason")->required();
    pause_cmd->add_option("--hint", pause_args->hint, "Resume hint");
    pause_cmd->callback([&global, &exit_code, pause_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (pause_args->id.empty()) {
            if (!load_current_task(*ctx, exit_code, item)) return;
        } else if (!find_task(*ctx, exit_code, pause_args->id, pause_args->plan,
                              pause_args->line, item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kPaused)) return;
        item.status = core::status::kPaused;
        item.pause_context = {{"at", core::model::now_utc()},
                              {"reason", pause_args->reason},
                              {"current_step", item.current_step.empty()
                                                   ? nlohmann::json(nullptr)
                                                   : nlohmann::json(item.current_step)},
                              {"resume_hint", pause_args->hint},
                              {"git_snapshot", git_snapshot(ctx->paths)}};
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.pause", task_entity(item),
                         core::status::kInProgress,
                         item.status, pause_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Paused " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task resume " + item.id});
    });

    auto keep_args = std::make_shared<SelectArgs>();
    auto* keep_cmd = task->add_subcommand("keep", "Keep a paused task and reset its skip count");
    add_global_opts(keep_cmd, global);
    keep_cmd->add_option("id", keep_args->id, "Task id")->required();
    keep_cmd->add_option("--plan", keep_args->plan, "Plan id");
    keep_cmd->add_option("--line", keep_args->line, "Line id");
    keep_cmd->callback([&global, &exit_code, keep_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, keep_args->id, keep_args->plan, keep_args->line, item)) {
            return;
        }
        item.skipped_count = 0;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.keep", task_entity(item), nullptr, 0,
                         "reset skip count");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Kept " + item.id + " (skip count reset)",
                {{"task", item.id}, {"skipped_count", 0}},
                {"sele task resume " + item.id});
    });

    auto resume_args = std::make_shared<SelectArgs>();
    auto* resume_cmd = task->add_subcommand("resume", "Resume a paused task");
    add_global_opts(resume_cmd, global);
    resume_cmd->add_option("id", resume_args->id, "Task id")->required();
    resume_cmd->add_option("--plan", resume_args->plan, "Plan id");
    resume_cmd->add_option("--line", resume_args->line, "Line id");
    resume_cmd->add_option("--reason", resume_args->reason, "Decision reason")
        ->default_val("resume task");
    resume_cmd->callback([&global, &exit_code, resume_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, resume_args->id, resume_args->plan, resume_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kInProgress)) return;
        item.status = core::status::kInProgress;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.resume", task_entity(item),
                         core::status::kPaused,
                         item.status, resume_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Resumed " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele step start " + item.id});
    });

    auto done_args = std::make_shared<SelectArgs>();
    auto* done_cmd = task->add_subcommand("done", "Finish a task");
    add_global_opts(done_cmd, global);
    done_cmd->add_option("id", done_args->id,
                         "Task id (defaults to the current in-progress task)");
    done_cmd->add_option("--plan", done_args->plan, "Plan id");
    done_cmd->add_option("--line", done_args->line, "Line id");
    done_cmd->callback([&global, &exit_code, done_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (done_args->id.empty()) {
            if (!load_current_task(*ctx, exit_code, item)) return;
        } else if (!find_task(*ctx, exit_code, done_args->id, done_args->plan, done_args->line,
                              item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kDone)) return;
        for (const auto& step : item.steps) {
            if (step.status != core::status::kDone && step.status != core::status::kSkipped) {
                fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                     "Step " + step.id + " is " + step.status);
                return;
            }
        }
        const bool ready = acceptance_ok(item);
        item.status = ready ? core::status::kDone : core::status::kPendingReview;
        if (ready) item.finished_at = core::model::now_utc();
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.done", task_entity(item),
                         core::status::kInProgress,
                         item.status, ready ? "task done" : "waiting for human review");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, ready ? "Finished " + item.id : "Submitted " + item.id + " for review",
                {{"task", item.id}, {"status", item.status}},
                ready ? std::vector<std::string>{"sele next", "sele task status " + item.id}
                      : std::vector<std::string>{"sele task verify " + item.id + " A1",
                                                 "sele task status " + item.id});
    });

    auto approve_args = std::make_shared<SelectArgs>();
    auto* approve_cmd = task->add_subcommand("approve", "Approve a pending task");
    add_global_opts(approve_cmd, global);
    approve_cmd->add_option("id", approve_args->id, "Task id")->required();
    approve_cmd->add_option("--plan", approve_args->plan, "Plan id");
    approve_cmd->add_option("--line", approve_args->line, "Line id");
    approve_cmd->add_option("--reason", approve_args->reason, "Decision reason")
        ->default_val("approved");
    approve_cmd->callback([&global, &exit_code, approve_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, approve_args->id, approve_args->plan, approve_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kDone)) return;
        item.status = core::status::kDone;
        item.finished_at = core::model::now_utc();
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.approve", task_entity(item),
                         core::status::kPendingReview, item.status, approve_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Approved " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele next"});
    });

    auto fail_args = std::make_shared<FailArgs>();
    auto* fail_cmd = task->add_subcommand("fail", "Mark a task failed");
    add_global_opts(fail_cmd, global);
    fail_cmd->add_option("id", fail_args->id, "Task id")->required();
    fail_cmd->add_option("--plan", fail_args->plan, "Plan id");
    fail_cmd->add_option("--line", fail_args->line, "Line id");
    fail_cmd->add_option("--reason", fail_args->reason, "Failure reason")->required();
    fail_cmd->callback([&global, &exit_code, fail_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, fail_args->id, fail_args->plan, fail_args->line, item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kFailed)) return;
        item.status = core::status::kFailed;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.fail", task_entity(item),
                         core::status::kInProgress,
                         item.status, fail_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Failed " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task retry " + item.id});
    });

    auto retry_args = std::make_shared<SelectArgs>();
    auto* retry_cmd = task->add_subcommand("retry", "Retry a failed task");
    add_global_opts(retry_cmd, global);
    retry_cmd->add_option("id", retry_args->id, "Task id")->required();
    retry_cmd->add_option("--plan", retry_args->plan, "Plan id");
    retry_cmd->add_option("--line", retry_args->line, "Line id");
    retry_cmd->callback([&global, &exit_code, retry_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, retry_args->id, retry_args->plan, retry_args->line, item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kInProgress)) return;
        item.status = core::status::kInProgress;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.retry", task_entity(item),
                         core::status::kFailed,
                         item.status, "retry task");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Retried " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task start " + item.id});
    });

    auto block_args = std::make_shared<FailArgs>();
    auto* block_cmd = task->add_subcommand("block", "Block a task");
    add_global_opts(block_cmd, global);
    block_cmd->add_option("id", block_args->id, "Task id")->required();
    block_cmd->add_option("--plan", block_args->plan, "Plan id");
    block_cmd->add_option("--line", block_args->line, "Line id");
    block_cmd->add_option("--reason", block_args->reason, "Block reason")->required();
    block_cmd->callback([&global, &exit_code, block_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, block_args->id, block_args->plan, block_args->line, item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kBlocked)) return;
        item.status = core::status::kBlocked;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "agent", "task.block", task_entity(item),
                         core::status::kInProgress,
                         item.status, block_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Blocked " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task unblock " + item.id});
    });

    auto unblock_args = std::make_shared<SelectArgs>();
    auto* unblock_cmd = task->add_subcommand("unblock", "Unblock a task");
    add_global_opts(unblock_cmd, global);
    unblock_cmd->add_option("id", unblock_args->id, "Task id")->required();
    unblock_cmd->add_option("--plan", unblock_args->plan, "Plan id");
    unblock_cmd->add_option("--line", unblock_args->line, "Line id");
    unblock_cmd->add_option("--reason", unblock_args->reason, "Decision reason")
        ->default_val("unblock");
    unblock_cmd->callback([&global, &exit_code, unblock_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, unblock_args->id, unblock_args->plan, unblock_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kInProgress)) return;
        item.status = core::status::kInProgress;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.unblock", task_entity(item),
                         core::status::kBlocked,
                         item.status, unblock_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Unblocked " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task start " + item.id});
    });

    auto verify_args = std::make_shared<VerifyArgs>();
    auto* verify_cmd = task->add_subcommand("verify", "Verify a task acceptance point");
    add_global_opts(verify_cmd, global);
    verify_cmd->add_option("id", verify_args->id, "Task id")->required();
    verify_cmd->add_option("acceptance", verify_args->acceptance, "Acceptance id")->required();
    verify_cmd->add_option("--plan", verify_args->plan, "Plan id");
    verify_cmd->add_option("--line", verify_args->line, "Line id");
    verify_cmd->add_option("--by", verify_args->by, "Verifier identity")->default_val("human");
    verify_cmd->callback([&global, &exit_code, verify_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, verify_args->id, verify_args->plan, verify_args->line,
                       item)) {
            return;
        }
        bool found = false;
        for (auto& acceptance : item.acceptance) {
            if (acceptance.id != verify_args->acceptance) continue;
            acceptance.status = "pass";
            acceptance.verified_by = verify_args->by;
            acceptance.verified_at = core::model::now_utc();
            found = true;
            break;
        }
        if (!found) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                 "Acceptance not found: " + verify_args->acceptance);
            return;
        }
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, verify_args->by, "task.verify", task_entity(item),
                         "unverified", "pass", verify_args->acceptance);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Verified " + verify_args->acceptance + " on " + item.id,
                {{"task", item.id}, {"acceptance", verify_args->acceptance}},
                {"sele task done " + item.id});
    });

    auto locate_args = std::make_shared<LocateArgs>();
    auto* locate_cmd = task->add_subcommand("locate", "Locate a task file");
    add_global_opts(locate_cmd, global);
    locate_cmd->add_option("id", locate_args->id, "Task id")->required();
    locate_cmd->add_option("--plan", locate_args->plan, "Plan id");
    locate_cmd->add_option("--line", locate_args->line, "Line id");
    locate_cmd->callback([&global, &exit_code, locate_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, locate_args->id, locate_args->plan, locate_args->line,
                       item)) {
            return;
        }
        const auto path = core::store::line_path(ctx->paths, item.plan, item.line);
        const auto relative =
            std::filesystem::relative(path, ctx->paths.sele).generic_string();
        ctx->out.print_both(util::color::id(relative),
                            {{"task", item.id},
                             {"uid", item.uid},
                             {"file", relative},
                             {"plan", item.plan},
                             {"line", item.line}});
    });

    auto reject_args = std::make_shared<FailArgs>();
    auto* reject_cmd = task->add_subcommand("reject", "Reject a pending task");
    add_global_opts(reject_cmd, global);
    reject_cmd->add_option("id", reject_args->id, "Task id")->required();
    reject_cmd->add_option("--plan", reject_args->plan, "Plan id");
    reject_cmd->add_option("--line", reject_args->line, "Line id");
    reject_cmd->add_option("--reason", reject_args->reason, "Reject reason")->required();
    reject_cmd->callback([&global, &exit_code, reject_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, reject_args->id, reject_args->plan, reject_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kInProgress)) return;
        item.status = core::status::kInProgress;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.reject", task_entity(item),
                         core::status::kPendingReview, item.status, reject_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Rejected " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task start " + item.id});
    });

    auto update_args = std::make_shared<UpdateTaskArgs>();
    auto* update_cmd = task->add_subcommand("update", "Update task metadata");
    add_global_opts(update_cmd, global);
    update_cmd->add_option("id", update_args->id, "Task id")->required();
    update_cmd->add_option("--plan", update_args->plan, "Plan id");
    update_cmd->add_option("--line", update_args->line, "Line id");
    update_cmd->add_option("--modules", update_args->modules, "Allowed modules")
        ->delimiter(',');
    update_cmd->add_option("--review-policy", update_args->review_policy, "strict|lenient|mixed")
        ->check(CLI::IsMember({"strict", "lenient", "mixed"}));
    update_cmd->callback([&global, &exit_code, update_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, update_args->id, update_args->plan, update_args->line,
                       item)) {
            return;
        }
        if (!update_args->modules.empty()) item.modules = update_args->modules;
        if (!update_args->review_policy.empty()) item.review_policy = update_args->review_policy;
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.update", task_entity(item), nullptr,
                         item.review_policy, "update task");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Updated " + item.id,
                {{"task", item.id},
                 {"modules", item.modules},
                 {"review_policy", item.review_policy}},
                {"sele task status " + item.id});
    });

    auto status_args = std::make_shared<SelectArgs>();
    auto* status_cmd = task->add_subcommand("status", "Show a task");
    add_global_opts(status_cmd, global);
    status_cmd->add_option("id", status_args->id, "Task id")->required();
    status_cmd->add_option("--plan", status_args->plan, "Plan id");
    status_cmd->add_option("--line", status_args->line, "Line id");
    status_cmd->callback([&global, &exit_code, status_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, status_args->id, status_args->plan, status_args->line,
                       item)) {
            return;
        }
        ctx->out.print_both("Task " + item.id + " [" + item.status + "] " + item.title,
                            core::model::to_json(item));
    });

    auto list_args = std::make_shared<ListArgs>();
    auto* list_cmd = task->add_subcommand("list", "List tasks");
    add_global_opts(list_cmd, global);
    list_cmd->add_option("--plan", list_args->plan, "Filter by plan");
    list_cmd->add_option("--line", list_args->line, "Filter by line");
    list_cmd->add_option("--status", list_args->status, "Filter by status");
    list_cmd->add_flag("--include-archived", list_args->all, "Include archived tasks");
    list_cmd->callback([&global, &exit_code, list_args]() {
        const auto ctx = make_context(global);
        try {
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : core::store::load_tasks(ctx->paths)) {
                if (!list_args->plan.empty() && item.plan != list_args->plan) continue;
                if (!list_args->line.empty() && item.line != list_args->line) continue;
                if (!list_args->all && item.status == core::status::kArchived) continue;
                if (!list_args->status.empty() && item.status != list_args->status) continue;
                items.push_back({{"id", item.id},
                                 {"uid", item.uid},
                                 {"plan", item.plan},
                                 {"line", item.line},
                                 {"title", item.title},
                                 {"status", item.status},
                                 {"skipped_count", item.skipped_count},
                                 {"steps", item.steps.size()}});
            }
            std::ostringstream text;
            text << "Tasks: " << items.size();
            if (items.empty()) {
                text << "\n  No tasks match. Add one: sele task add \"<title>\" --line <line>";
            }
            for (const auto& item : items) {
                text << "\n  " << util::color::status(item["status"].get<std::string>())
                     << "  " << item["plan"].get<std::string>() << "."
                     << item["line"].get<std::string>() << "."
                     << item["id"].get<std::string>() << "  "
                     << item["title"].get<std::string>();
                if (item["skipped_count"].get<int>() > 0) {
                    text << "  (skipped " << item["skipped_count"].get<int>() << ")";
                }
            }
            ctx->out.print_both(text.str(), {{"command", "task.list"}, {"items", items}});
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        }
    });

    auto move_args = std::make_shared<MoveArgs>();
    auto* move_cmd = task->add_subcommand("move", "Move a task to another line");
    add_global_opts(move_cmd, global);
    move_cmd->add_option("id", move_args->id, "Task id")->required();
    move_cmd->add_option("--to-line", move_args->to_line, "Target line id")->required();
    move_cmd->add_option("--plan", move_args->plan, "Target plan id");
    move_cmd->add_option("--line", move_args->line, "Source line id");
    move_cmd->callback([&global, &exit_code, move_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, move_args->id, "", move_args->line, item)) return;
        const std::string target_plan = move_args->plan.empty() ? item.plan : move_args->plan;
        core::model::Line target;
        if (!find_line_by_id(*ctx, exit_code, target_plan, move_args->to_line, target)) return;
        if (target.status != core::status::kActive) {
            fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                 "Target line " + target.id + " is " + target.status + ", expected active");
            return;
        }
        if (target.plan == item.plan && target.id == item.line) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR, "Task is already in that line");
            return;
        }
        try {
            for (const auto& candidate : core::store::load_tasks(ctx->paths)) {
                if (candidate.plan == target.plan && candidate.line == target.id &&
                    candidate.id == item.id) {
                    fail(*ctx, exit_code, exit_codes::STATE_CONFLICT,
                         "Task id already exists in target line: " + item.id);
                    return;
                }
            }
            const auto source_path = core::store::line_path(ctx->paths, item.plan, item.line);
            auto source = core::model::line_from_json(
                nlohmann::json::parse(core::fsys::read_file(source_path)));
            source.tasks.erase(
                std::remove_if(source.tasks.begin(), source.tasks.end(),
                               [&](const core::model::Task& candidate) {
                                   return candidate.uid == item.uid;
                               }),
                source.tasks.end());
            core::store::save_line(ctx->paths, source);
            item.plan = target.plan;
            item.line = target.id;
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.move", task_entity(item), nullptr,
                         item.plan + "." + item.line, "move task");
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Moved " + item.id + " to " + item.plan + "." + item.line,
                {{"task", item.id}, {"plan", item.plan}, {"line", item.line}},
                {"sele task locate " + item.id});
    });

    auto archive_args = std::make_shared<SelectArgs>();
    auto* archive_cmd = task->add_subcommand("archive", "Archive a done task");
    add_global_opts(archive_cmd, global);
    archive_cmd->add_option("id", archive_args->id, "Task id")->required();
    archive_cmd->add_option("--plan", archive_args->plan, "Plan id");
    archive_cmd->add_option("--line", archive_args->line, "Line id");
    archive_cmd->add_option("--reason", archive_args->reason, "Decision reason")
        ->default_val("archive task");
    archive_cmd->callback([&global, &exit_code, archive_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, archive_args->id, archive_args->plan, archive_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kArchived)) return;
        item.status = core::status::kArchived;
        item.archived_at = core::model::now_utc();
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.archive", task_entity(item),
                         core::status::kDone,
                         item.status, archive_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Archived " + item.id, {{"task", item.id}, {"status", item.status}});
    });

    auto revive_args = std::make_shared<SelectArgs>();
    auto* revive_cmd = task->add_subcommand("revive", "Revive an archived task");
    add_global_opts(revive_cmd, global);
    revive_cmd->add_option("id", revive_args->id, "Task id")->required();
    revive_cmd->add_option("--plan", revive_args->plan, "Plan id");
    revive_cmd->add_option("--line", revive_args->line, "Line id");
    revive_cmd->add_option("--reason", revive_args->reason, "Decision reason")
        ->default_val("revive task");
    revive_cmd->callback([&global, &exit_code, revive_args]() {
        const auto ctx = make_context(global);
        core::model::Task item;
        if (!find_task(*ctx, exit_code, revive_args->id, revive_args->plan, revive_args->line,
                       item)) {
            return;
        }
        if (!transition_task(*ctx, exit_code, item, core::status::kTodo)) return;
        item.status = core::status::kTodo;
        item.archived_at.clear();
        item.archived_git_head.clear();
        try {
            core::store::save_task(ctx->paths, item);
            append_event(ctx->paths, "human", "task.revive", task_entity(item),
                         core::status::kArchived,
                         item.status, revive_args->reason);
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        succeed(*ctx, "Revived " + item.id, {{"task", item.id}, {"status", item.status}},
                {"sele task start " + item.id});
    });
}
