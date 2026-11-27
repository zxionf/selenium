#include "cli/refs.hpp"

#include "core/entity.hpp"
#include "core/fs.hpp"
#include "core/id.hpp"
#include "core/state.hpp"
#include "core/store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>
#include <vector>

bool load_plan(Context& ctx, int& exit_code, const std::string& id, core::model::Plan& out) {
    const auto path = core::store::plan_path(ctx.paths, id);
    if (!core::fsys::exists(path)) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR, "Plan not found: " + id,
             "Run sele plan list");
        return false;
    }
    try {
        out = core::model::plan_from_json(nlohmann::json::parse(core::fsys::read_file(path)));
    } catch (const std::exception& error) {
        fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        return false;
    }
    return true;
}

bool load_line(Context& ctx, int& exit_code, const std::string& plan, const std::string& id,
               core::model::Line& out) {
    const std::string effective_id = id.empty() ? context_value(ctx.paths, "line") : id;
    if (effective_id.empty()) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR, "No line selected",
             "Pass --line <id>, or run sele line switch <plan>.<line>");
        return false;
    }
    const std::string effective = plan.empty() ? context_value(ctx.paths, "plan") : plan;
    if (effective.empty()) {
        std::vector<core::model::Line> matches;
        try {
            for (const auto& line : core::store::load_lines(ctx.paths)) {
                if (line.id == effective_id) matches.push_back(line);
            }
        } catch (const std::exception& error) {
            fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
            return false;
        }
        if (matches.size() == 1) {
            out = matches.front();
            return true;
        }
        if (matches.size() > 1) {
            fail(ctx, exit_code, exit_codes::USAGE_ERROR,
                 "Line id is ambiguous across plans: " + effective_id,
                 "Pass --plan, or run sele line switch <plan>.<line>");
            return false;
        }
        fail(ctx, exit_code, exit_codes::USAGE_ERROR, "Line not found: " + effective_id,
             "Run sele line list to see available lines");
        return false;
    }

    const auto path = core::store::line_path(ctx.paths, effective, effective_id);
    if (!core::fsys::exists(path)) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR,
             "Line not found: " + effective + "." + effective_id,
             "Run sele line list --plan " + effective);
        return false;
    }
    try {
        out = core::model::line_from_json(nlohmann::json::parse(core::fsys::read_file(path)));
    } catch (const std::exception& error) {
        fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        return false;
    }
    return true;
}

bool find_line_by_id(Context& ctx, int& exit_code, const std::string& plan,
                     const std::string& line_id, core::model::Line& out) {
    return load_line(ctx, exit_code, plan, line_id, out);
}

bool find_task(Context& ctx, int& exit_code, const std::string& id, const std::string& plan,
               const std::string& line, core::model::Task& out) {
    std::vector<core::model::Task> matches;
    const auto ref = parse_task_ref(id, plan, line);
    try {
        for (const auto& task : core::store::load_tasks(ctx.paths)) {
            if (task.id != ref.id) continue;
            if (!ref.plan.empty() && task.plan != ref.plan) continue;
            if (!ref.line.empty() && task.line != ref.line) continue;
            matches.push_back(task);
        }
    } catch (const std::exception& error) {
        fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        return false;
    }
    if (matches.empty()) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR, "Task not found: " + id,
             "Run sele task list, or sele next");
        return false;
    }
    if (matches.size() > 1) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR,
             "Task id is ambiguous across lines; pass --plan and --line");
        return false;
    }
    out = matches.front();
    return true;
}

bool load_task(Context& ctx, int& exit_code, const std::string& id, const std::string& plan,
               const std::string& line, core::model::Task& out) {
    return find_task(ctx, exit_code, id, plan, line, out);
}

bool load_task_or_current(Context& ctx, int& exit_code, const std::string& id,
                          const std::string& plan, const std::string& line,
                          core::model::Task& out) {
    if (!id.empty()) return find_task(ctx, exit_code, id, plan, line, out);
    return load_current_task(ctx, exit_code, out);
}

core::model::Step* find_step(core::model::Task& task, const std::string& id) {
    for (auto& step : task.steps) {
        if (step.id == id) return &step;
    }
    return nullptr;
}

std::string next_task_id(const core::store::Paths& paths, const std::string& plan,
                         const std::string& line) {
    int highest = 0;
    try {
        for (const auto& task : core::store::load_tasks(paths)) {
            if (task.plan != plan || task.line != line) continue;
            if (task.id.size() < 2 || task.id[0] != 'T') continue;
            try {
                highest = std::max(highest, std::stoi(task.id.substr(1)));
            } catch (...) {
            }
        }
    } catch (...) {
    }
    return "T" + std::to_string(highest + 1);
}

std::string next_step_id(const core::model::Task& task) {
    int highest = 0;
    for (const auto& step : task.steps) {
        if (step.id.size() < 2 || step.id[0] != 'S') continue;
        try {
            highest = std::max(highest, std::stoi(step.id.substr(1)));
        } catch (...) {
        }
    }
    return "S" + std::to_string(highest + 1);
}

bool transition_plan(Context& ctx, int& exit_code, core::model::Plan& plan,
                     const std::string& to) {
    if (!core::state::plan_transition(plan.status, to)) {
        fail(ctx, exit_code, exit_codes::STATE_CONFLICT,
             "Plan " + plan.id + " cannot go from " + plan.status + " to " + to,
             "Run sele plan status " + plan.id);
        return false;
    }
    return true;
}

bool transition_line(Context& ctx, int& exit_code, core::model::Line& line,
                     const std::string& to) {
    if (!core::state::line_transition(line.status, to)) {
        fail(ctx, exit_code, exit_codes::STATE_CONFLICT,
             "Line " + line.id + " cannot go from " + line.status + " to " + to,
             "Run sele line status " + line.id);
        return false;
    }
    return true;
}

bool transition_task(Context& ctx, int& exit_code, core::model::Task& task,
                     const std::string& to) {
    if (!core::state::task_transition(task.status, to)) {
        fail(ctx, exit_code, exit_codes::STATE_CONFLICT,
             "Task " + task.id + " cannot go from " + task.status + " to " + to,
             "Run sele task status " + task.id);
        return false;
    }
    return true;
}

bool transition_step(Context& ctx, int& exit_code, const core::model::Step& step,
                     const std::string& to) {
    if (!core::state::step_transition(step.status, to)) {
        fail(ctx, exit_code, exit_codes::STATE_CONFLICT,
             "Step " + step.id + " cannot go from " + step.status + " to " + to,
             "Run sele step list to see the current step status");
        return false;
    }
    return true;
}
