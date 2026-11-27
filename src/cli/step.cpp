#include "cli/common.hpp"

#include "cli/refs.hpp"
#include "cli/spec.hpp"
#include "util/view.hpp"
#include "core/entity.hpp"
#include "core/fs.hpp"
#include "core/state.hpp"
#include "core/status.hpp"
#include "core/store.hpp"
#include "util/color.hpp"
#include "util/text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "cli/step_shared.hpp"


nlohmann::json step_entity(const core::model::Task& task, const core::model::Step& step) {
    return {{"type", "step"},
            {"plan", task.plan},
            {"line", task.line},
            {"task", task.id},
            {"step", step.id}};
}

core::model::Step* first_step_with_status(core::model::Task& task, const std::string& status) {
    for (auto& step : task.steps) {
        if (step.status == status) return &step;
    }
    return nullptr;
}

// Returns the single in_progress step, preferring task.current_step.
core::model::Step* active_step(core::model::Task& task) {
    if (!task.current_step.empty()) {
        auto* step = find_step(task, task.current_step);
        if (step != nullptr && step->status == core::status::kInProgress) return step;
    }
    core::model::Step* found = nullptr;
    for (auto& step : task.steps) {
        if (step.status != core::status::kInProgress) continue;
        if (found != nullptr) return nullptr;
        found = &step;
    }
    return found;
}

bool save_task(Context& ctx, int& exit_code, const core::model::Task& task) {
    try {
        core::store::save_task(ctx.paths, task);
    } catch (const std::exception& error) {
        fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        return false;
    }
    return true;
}

void register_step_cmds(CLI::App& app, GlobalOptions& global, int& exit_code) {
    auto* step = app.add_subcommand("step", "Manage steps inside a task");
    add_global_opts(step, global);
    step->footer("Examples:\n  sele step add T1 \"design schema\"\n  sele step start\n  sele step done\n  sele step");

    struct StepViewArgs {
        bool all{false};
        bool global{false};
    };
    auto view_args = std::make_shared<StepViewArgs>();
    step->add_flag("--all", view_args->all, "Show steps of all tasks in the current line");
    step->add_flag("--global", view_args->global, "Show steps of all plans");
    step->callback([&global, &exit_code, view_args, step]() {
        for (const auto* sub : step->get_subcommands()) {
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

        std::vector<core::model::Task> selected;
        try {
            for (const auto& task : core::store::load_tasks(ctx->paths)) {
                if (view_args->global) {
                    selected.push_back(task);
                    continue;
                }
                if (view_args->all) {
                    if (!line_id.empty() && task.line != line_id) continue;
                    if (!plan_id.empty() && task.plan != plan_id) continue;
                    selected.push_back(task);
                    continue;
                }
                if (task.status == core::status::kInProgress) selected.push_back(task);
            }
        } catch (const std::exception& error) {
            fail(*ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return;
        }
        if (selected.empty() && !view_args->all && !view_args->global) {
            fail(*ctx, exit_code, exit_codes::USAGE_ERROR,
                 "No active task; run sele task start <id> or sele step --all");
            return;
        }
        if (view_args->all || view_args->global) selected = topo_sort(selected);

        std::ostringstream text;
        nlohmann::json tasks_json = nlohmann::json::array();
        for (const auto& task : selected) {
            const std::string task_display = util::color::short_status(task.status);
            const std::size_t task_padding = util::text::visible_width(task_display) < 7
                                                ? 7 - util::text::visible_width(task_display)
                                                : 1;
            text << task.id << "  " << util::color::status(task.status)
                 << std::string(task_padding, ' ') << task.title << "\n";
            if (task.steps.empty()) {
                text << "  (no steps; add one with sele step add " << task.id
                     << " \"<title>\")\n";
            }
            nlohmann::json items = nlohmann::json::array();
            for (const auto& item : task.steps) {
                const std::string display = util::color::short_status(item.status);
                const std::size_t padding =
                    util::text::visible_width(display) < 7 ? 7 - util::text::visible_width(display) : 1;
                const bool current = item.id == task.current_step;
                text << "  " << (current ? "* " : "  ") << item.id << "  "
                     << util::color::status(item.status) << std::string(padding, ' ')
                     << item.title;
                if (item.requires_review) text << "  [review]";
                if (item.locked) text << "  [locked]";
                text << "\n";
                items.push_back({{"id", item.id},
                                 {"title", item.title},
                                 {"status", item.status},
                                 {"requires_review", item.requires_review},
                                 {"locked", item.locked},
                                 {"current", current}});
            }
            tasks_json.push_back({{"id", task.id},
                                  {"title", task.title},
                                  {"status", task.status},
                                  {"current_step", task.current_step.empty()
                                                       ? nlohmann::json(nullptr)
                                                       : nlohmann::json(task.current_step)},
                                  {"steps", items}});
        }
        ctx->out.print_both(text.str(), {{"command", "step"}, {"tasks", tasks_json}});
    });

    register_step_subcommands(step, global, exit_code);
}
