#include "core/entity.hpp"
#include "core/status.hpp"

#include <chrono>
#include <ctime>
#include <initializer_list>
#include <iomanip>
#include <sstream>

namespace core::model {

namespace {

std::string string_or(const nlohmann::json& value, const char* key, const std::string& fallback) {
    const auto found = value.find(key);
    if (found == value.end() || !found->is_string()) return fallback;
    return found->get<std::string>();
}

bool bool_or(const nlohmann::json& value, const char* key, bool fallback) {
    const auto found = value.find(key);
    if (found == value.end() || !found->is_boolean()) return fallback;
    return found->get<bool>();
}

// Known keys win; unknown keys from disk are carried through unchanged.
nlohmann::json merge_extra(nlohmann::json base, const nlohmann::json& extra) {
    if (!extra.is_object()) return base;
    for (auto it = extra.begin(); it != extra.end(); ++it) {
        if (!base.contains(it.key())) base[it.key()] = it.value();
    }
    return base;
}

nlohmann::json extra_from(const nlohmann::json& value,
                          std::initializer_list<const char*> known) {
    nlohmann::json extra = nlohmann::json::object();
    if (!value.is_object()) return extra;
    for (auto it = value.begin(); it != value.end(); ++it) {
        bool is_known = false;
        for (const char* key : known) {
            if (it.key() == key) {
                is_known = true;
                break;
            }
        }
        if (!is_known) extra[it.key()] = it.value();
    }
    return extra;
}

} // namespace

std::string now_utc() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#if defined(_WIN32)
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
    std::ostringstream text;
    text << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return text.str();
}

nlohmann::json to_json(const Acceptance& value) {
    return merge_extra(nlohmann::json{{"id", value.id},
                                      {"desc", value.desc},
                                      {"status", value.status},
                                      {"verified_by", value.verified_by.empty()
                                                          ? nlohmann::json(nullptr)
                                                          : nlohmann::json(value.verified_by)},
                                      {"verified_at", value.verified_at.empty()
                                                          ? nlohmann::json(nullptr)
                                                          : nlohmann::json(value.verified_at)},
                                      {"requires_human", value.requires_human}},
                       value.extra);
}

nlohmann::json to_json(const Step& value) {
    return merge_extra(
        nlohmann::json{{"id", value.id},
                       {"title", value.title},
                       {"desc", value.desc},
                       {"status", value.status},
                       {"skipped_reason", value.skipped_reason.empty()
                                              ? nlohmann::json(nullptr)
                                              : nlohmann::json(value.skipped_reason)},
                       {"jump_meta", value.jump_meta.empty()
                                         ? nlohmann::json(nullptr)
                                         : nlohmann::json(value.jump_meta)},
                       {"requires_review", value.requires_review},
                       {"locked", value.locked},
                       {"lock_reason", value.lock_reason.empty()
                                           ? nlohmann::json(nullptr)
                                           : nlohmann::json(value.lock_reason)}},
        value.extra);
}

nlohmann::json to_json(const Task& value) {
    nlohmann::json acceptance = nlohmann::json::array();
    for (const auto& item : value.acceptance) acceptance.push_back(to_json(item));
    nlohmann::json steps = nlohmann::json::array();
    for (const auto& item : value.steps) steps.push_back(to_json(item));
    return merge_extra(nlohmann::json{{"uid", value.uid},
            {"id", value.id},
            {"plan", value.plan},
            {"line", value.line},
            {"title", value.title},
            {"goal", value.goal},
            {"status", value.status},
            {"review_policy", value.review_policy},
            {"current_step", value.current_step.empty() ? nlohmann::json(nullptr)
                                                        : nlohmann::json(value.current_step)},
            {"skipped_count", value.skipped_count},
            {"rev", value.rev},
            {"modules", value.modules},
            {"depends", value.depends},
            {"acceptance", acceptance},
            {"steps", steps},
            {"pause_context", value.pause_context},
            {"locked", value.locked},
            {"archived_at", value.archived_at.empty() ? nlohmann::json(nullptr)
                                                      : nlohmann::json(value.archived_at)},
            {"archived_git_head", value.archived_git_head.empty()
                                      ? nlohmann::json(nullptr)
                                      : nlohmann::json(value.archived_git_head)},
            {"created_at", value.created_at},
            {"finished_at", value.finished_at.empty() ? nlohmann::json(nullptr)
                                                      : nlohmann::json(value.finished_at)}},
                       value.extra);
}

nlohmann::json to_json(const Line& value) {
    nlohmann::json acceptance = nlohmann::json::array();
    for (const auto& item : value.acceptance) acceptance.push_back(to_json(item));
    nlohmann::json tasks = nlohmann::json::array();
    for (const auto& item : value.tasks) tasks.push_back(to_json(item));
    return merge_extra(nlohmann::json{{"id", value.id},
                                      {"plan", value.plan},
                                      {"goal", value.goal},
                                      {"status", value.status},
                                      {"created_at", value.created_at},
                                      {"modules", value.modules},
                                      {"depends", value.depends},
                                      {"acceptance", acceptance},
                                      {"tasks", tasks}},
                       value.extra);
}

nlohmann::json to_json(const Plan& value) {
    nlohmann::json acceptance = nlohmann::json::array();
    for (const auto& item : value.acceptance) acceptance.push_back(to_json(item));
    nlohmann::json lines = nlohmann::json::array();
    for (const auto& item : value.lines) {
        lines.push_back(merge_extra(
            nlohmann::json{{"id", item.id}, {"depends", item.depends}}, item.extra));
    }
    return merge_extra(nlohmann::json{{"id", value.id},
                                      {"goal", value.goal},
                                      {"status", value.status},
                                      {"created_at", value.created_at},
                                      {"approved_by", value.approved_by.empty()
                                                          ? nlohmann::json(nullptr)
                                                          : nlohmann::json(value.approved_by)},
                                      {"approved_at", value.approved_at.empty()
                                                          ? nlohmann::json(nullptr)
                                                          : nlohmann::json(value.approved_at)},
                                      {"acceptance", acceptance},
                                      {"lines", lines}},
                       value.extra);
}

nlohmann::json to_json(const Event& value) {
    nlohmann::json result = {{"ts", value.ts},
                             {"actor", value.actor},
                             {"op", value.op},
                             {"entity", value.entity},
                             {"before", value.before},
                             {"after", value.after},
                             {"context", value.context}};
    if (!value.reason.empty()) result["reason"] = value.reason;
    return result;
}

Acceptance acceptance_from_json(const nlohmann::json& value) {
    Acceptance result;
    result.id = string_or(value, "id", "");
    result.desc = string_or(value, "desc", "");
    result.status = string_or(value, "status", "unverified");
    result.verified_by = string_or(value, "verified_by", "");
    result.verified_at = string_or(value, "verified_at", "");
    result.requires_human = bool_or(value, "requires_human", false);
    result.extra = extra_from(value, {"id", "desc", "status", "verified_by", "verified_at",
                                      "requires_human"});
    return result;
}

Step step_from_json(const nlohmann::json& value) {
    Step result;
    result.id = string_or(value, "id", "");
    result.title = string_or(value, "title", "");
    result.desc = string_or(value, "desc", "");
    result.status = string_or(value, "status", core::status::kTodo);
    result.skipped_reason = string_or(value, "skipped_reason", "");
    result.jump_meta = string_or(value, "jump_meta", "");
    result.requires_review = bool_or(value, "requires_review", false);
    result.locked = bool_or(value, "locked", false);
    result.lock_reason = string_or(value, "lock_reason", "");
    result.extra = extra_from(value, {"id", "title", "desc", "status", "skipped_reason",
                                      "jump_meta", "requires_review", "locked",
                                      "lock_reason"});
    return result;
}

Task task_from_json(const nlohmann::json& value) {
    Task result;
    result.uid = string_or(value, "uid", "");
    result.id = string_or(value, "id", "");
    result.plan = string_or(value, "plan", "");
    result.line = string_or(value, "line", "");
    result.title = string_or(value, "title", "");
    result.goal = string_or(value, "goal", "");
    result.status = string_or(value, "status", core::status::kTodo);
    result.review_policy = string_or(value, "review_policy", "mixed");
    result.current_step = string_or(value, "current_step", "");
    if (const auto found = value.find("skipped_count"); found != value.end() &&
        found->is_number_integer()) {
        result.skipped_count = found->get<int>();
    }
    if (const auto found = value.find("rev"); found != value.end() &&
        found->is_number_integer()) {
        result.rev = found->get<int>();
    }
    if (const auto found = value.find("modules"); found != value.end() && found->is_array()) {
        result.modules = found->get<std::vector<std::string>>();
    }
    if (const auto found = value.find("depends"); found != value.end()) result.depends = *found;
    if (const auto found = value.find("acceptance"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) result.acceptance.push_back(acceptance_from_json(item));
    }
    if (const auto found = value.find("steps"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) result.steps.push_back(step_from_json(item));
    }
    if (const auto found = value.find("pause_context"); found != value.end()) {
        result.pause_context = *found;
    }
    if (const auto found = value.find("locked"); found != value.end()) result.locked = *found;
    result.archived_at = string_or(value, "archived_at", "");
    result.archived_git_head = string_or(value, "archived_git_head", "");
    result.created_at = string_or(value, "created_at", "");
    result.finished_at = string_or(value, "finished_at", "");
    result.extra = extra_from(value, {"uid", "id", "plan", "line", "title", "goal", "status",
                                      "review_policy", "current_step", "skipped_count", "rev",
                                      "modules", "depends", "acceptance", "steps",
                                      "pause_context", "locked", "archived_at",
                                      "archived_git_head", "created_at", "finished_at"});
    return result;
}

Line line_from_json(const nlohmann::json& value) {
    Line result;
    result.id = string_or(value, "id", "");
    result.plan = string_or(value, "plan", "");
    result.goal = string_or(value, "goal", "");
    result.status = string_or(value, "status", core::status::kDraft);
    result.created_at = string_or(value, "created_at", "");
    if (const auto found = value.find("modules"); found != value.end() && found->is_array()) {
        result.modules = found->get<std::vector<std::string>>();
    }
    if (const auto found = value.find("depends"); found != value.end()) result.depends = *found;
    if (const auto found = value.find("acceptance"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) result.acceptance.push_back(acceptance_from_json(item));
    }
    if (const auto found = value.find("tasks"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) result.tasks.push_back(task_from_json(item));
    }
    result.extra = extra_from(value, {"id", "plan", "goal", "status", "created_at", "modules",
                                      "depends", "acceptance", "tasks"});
    return result;
}

Plan plan_from_json(const nlohmann::json& value) {
    Plan result;
    result.id = string_or(value, "id", "");
    result.goal = string_or(value, "goal", "");
    result.status = string_or(value, "status", core::status::kDraft);
    result.created_at = string_or(value, "created_at", "");
    result.approved_by = string_or(value, "approved_by", "");
    result.approved_at = string_or(value, "approved_at", "");
    if (const auto found = value.find("acceptance"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) result.acceptance.push_back(acceptance_from_json(item));
    }
    if (const auto found = value.find("lines"); found != value.end() && found->is_array()) {
        for (const auto& item : *found) {
            LineRef ref;
            ref.id = string_or(item, "id", "");
            if (const auto depends = item.find("depends"); depends != item.end()) ref.depends = *depends;
            ref.extra = extra_from(item, {"id", "depends"});
            result.lines.push_back(ref);
        }
    }
    result.extra = extra_from(value, {"id", "goal", "status", "created_at", "approved_by",
                                      "approved_at", "acceptance", "lines"});
    return result;
}

Event event_from_json(const nlohmann::json& value) {
    Event result;
    result.ts = string_or(value, "ts", "");
    result.actor = string_or(value, "actor", "");
    result.op = string_or(value, "op", "");
    result.reason = string_or(value, "reason", "");
    if (const auto found = value.find("entity"); found != value.end()) result.entity = *found;
    if (const auto found = value.find("before"); found != value.end()) result.before = *found;
    if (const auto found = value.find("after"); found != value.end()) result.after = *found;
    if (const auto found = value.find("context"); found != value.end()) result.context = *found;
    return result;
}

} // namespace core::model
