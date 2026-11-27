#pragma once

#include <array>
#include <string_view>

// Canonical status strings. Use these instead of bare literals so that a typo
// is a compile error rather than a silent state-machine surprise.
namespace core::status {

inline constexpr auto kDraft = "draft";
inline constexpr auto kPendingApproval = "pending_approval";
inline constexpr auto kActive = "active";
inline constexpr auto kDone = "done";
inline constexpr auto kAborted = "aborted";
inline constexpr auto kArchived = "archived";
inline constexpr auto kBlocked = "blocked";
inline constexpr auto kAbandoned = "abandoned";
inline constexpr auto kTodo = "todo";
inline constexpr auto kInProgress = "in_progress";
inline constexpr auto kPendingReview = "pending_review";
inline constexpr auto kPaused = "paused";
inline constexpr auto kFailed = "failed";
inline constexpr auto kSkipped = "skipped";

inline constexpr std::array<std::string_view, 6> kPlanStatuses{
    kDraft, kPendingApproval, kActive, kDone, kAborted, kArchived};
inline constexpr std::array<std::string_view, 5> kLineStatuses{
    kDraft, kActive, kDone, kBlocked, kAbandoned};
inline constexpr std::array<std::string_view, 8> kTaskStatuses{
    kTodo, kInProgress, kPendingReview, kPaused, kBlocked, kFailed, kDone, kArchived};
inline constexpr std::array<std::string_view, 7> kStepStatuses{
    kTodo, kInProgress, kPendingReview, kBlocked, kFailed, kDone, kSkipped};

constexpr bool is_plan(std::string_view value) {
    for (const auto& item : kPlanStatuses) {
        if (item == value) return true;
    }
    return false;
}

constexpr bool is_line(std::string_view value) {
    for (const auto& item : kLineStatuses) {
        if (item == value) return true;
    }
    return false;
}

constexpr bool is_task(std::string_view value) {
    for (const auto& item : kTaskStatuses) {
        if (item == value) return true;
    }
    return false;
}

constexpr bool is_step(std::string_view value) {
    for (const auto& item : kStepStatuses) {
        if (item == value) return true;
    }
    return false;
}

} // namespace core::status
