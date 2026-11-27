#pragma once

#include "cli/common.hpp"
#include "core/entity.hpp"
#include "core/store.hpp"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

nlohmann::json task_entity(const core::model::Task& task);
nlohmann::json git_snapshot(const core::store::Paths& paths);
bool acceptance_ok(const core::model::Task& task);

void register_task_subcommands(CLI::App* task, GlobalOptions& global, int& exit_code);

namespace task_cli {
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

} // namespace task_cli
