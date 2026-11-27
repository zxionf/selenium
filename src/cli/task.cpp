#include "cli/common.hpp"

#include "cli/refs.hpp"
#include "cli/spec.hpp"
#include "cli/task_shared.hpp"
#include "util/view.hpp"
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

    register_task_subcommands(task, global, exit_code);
}
