#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace core::model {

struct Acceptance {
    std::string id;
    std::string desc;
    std::string status{"unverified"}; // unverified | pass | fail
    std::string verified_by;
    std::string verified_at;
    bool requires_human{false};
    // Unknown keys from disk, preserved across read/write (forward compatibility).
    nlohmann::json extra = nlohmann::json::object();
};

struct Step {
    std::string id;
    std::string title;
    std::string desc;
    std::string status{"todo"}; // todo | in_progress | done | pending_review | blocked | failed | skipped
    std::string skipped_reason;
    std::string jump_meta;
    bool requires_review{false};
    bool locked{false};
    std::string lock_reason;
    nlohmann::json extra = nlohmann::json::object();
};

struct Task {
    std::string uid;
    std::string id;
    std::string plan;
    std::string line;
    std::string title;
    std::string goal;
    std::string status{"todo"}; // todo | in_progress | done | pending_review | paused | blocked | failed | archived
    std::string review_policy{"mixed"};
    std::string current_step;
    int skipped_count{0};
    // Incremented on every successful save; used to reject stale writers.
    int rev{0};
    std::vector<std::string> modules;
    nlohmann::json depends = nlohmann::json::array();
    std::vector<Acceptance> acceptance;
    std::vector<Step> steps;
    nlohmann::json pause_context = nullptr;
    nlohmann::json locked = nlohmann::json::object({{"locked", false}});
    std::string archived_at;
    std::string archived_git_head;
    std::string created_at;
    std::string finished_at;
    nlohmann::json extra = nlohmann::json::object();
};

struct Line {
    std::string id;
    std::string plan;
    std::string goal;
    std::string status{"draft"}; // draft | active | done | blocked | abandoned
    std::string created_at;
    std::vector<std::string> modules;
    nlohmann::json depends = nlohmann::json::array();
    std::vector<Acceptance> acceptance;
    std::vector<Task> tasks;
    nlohmann::json extra = nlohmann::json::object();
};

struct LineRef {
    std::string id;
    nlohmann::json depends = nlohmann::json::array();
    nlohmann::json extra = nlohmann::json::object();
};

struct Plan {
    std::string id;
    std::string goal;
    std::string status{"draft"}; // draft | pending_approval | active | done | aborted | archived
    std::string created_at;
    std::string approved_by;
    std::string approved_at;
    std::vector<Acceptance> acceptance;
    std::vector<LineRef> lines;
    nlohmann::json extra = nlohmann::json::object();
};

struct Event {
    std::string ts;
    std::string actor;
    std::string op;
    std::string reason;
    nlohmann::json entity = nlohmann::json::object();
    nlohmann::json before = nullptr;
    nlohmann::json after = nullptr;
    nlohmann::json context = nlohmann::json::object();
};

nlohmann::json to_json(const Acceptance& value);
nlohmann::json to_json(const Step& value);
nlohmann::json to_json(const Task& value);
nlohmann::json to_json(const Line& value);
nlohmann::json to_json(const Plan& value);
nlohmann::json to_json(const Event& value);

Acceptance acceptance_from_json(const nlohmann::json& value);
Step step_from_json(const nlohmann::json& value);
Task task_from_json(const nlohmann::json& value);
Line line_from_json(const nlohmann::json& value);
Plan plan_from_json(const nlohmann::json& value);
Event event_from_json(const nlohmann::json& value);

// Current UTC timestamp in "2026-10-30T10:00:00Z" form.
std::string now_utc();

} // namespace core::model
