#pragma once

#include "cli/common.hpp"
#include "core/entity.hpp"

#include <nlohmann/json.hpp>

#include <string>

nlohmann::json step_entity(const core::model::Task& task, const core::model::Step& step);
core::model::Step* first_step_with_status(core::model::Task& task, const std::string& status);
core::model::Step* active_step(core::model::Task& task);
bool save_task(Context& ctx, int& exit_code, const core::model::Task& task);

void register_step_subcommands(CLI::App* step, GlobalOptions& global, int& exit_code);

namespace step_cli {
struct AddArgs {
    std::string task;
    std::string title;
    std::string after;
    std::string plan;
    std::string line;
    bool requires_review{false};
};

struct StepArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
};

struct DoneArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
};

struct SkipArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
    std::string reason;
};

struct ListArgs {
    std::string task;
    std::string plan;
    std::string line;
};

struct UpdateArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
    std::string title;
    std::string desc;
    bool review{false};
    bool no_review{false};
};

struct MoveStepArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
    std::string after;
};

struct GotoArgs {
    std::string task;
    std::string step;
    std::string plan;
    std::string line;
    std::string reason;
};

} // namespace step_cli
