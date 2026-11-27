#include "core/state.hpp"

#include "core/status.hpp"

#include <initializer_list>
#include <utility>

namespace core::state {

namespace {

using Edge = std::pair<std::string_view, std::string_view>;

bool allowed(std::initializer_list<Edge> edges, const std::string& from,
             const std::string& to) {
    for (const auto& edge : edges) {
        if (from == edge.first && to == edge.second) return true;
    }
    return false;
}

} // namespace

bool plan_transition(const std::string& from, const std::string& to) {
    using namespace core::status;
    return allowed({{kDraft, kPendingApproval},
                    {kPendingApproval, kActive},
                    {kPendingApproval, kDraft},
                    {kActive, kDone},
                    {kActive, kAborted},
                    {kDraft, kAborted},
                    {kPendingApproval, kAborted},
                    {kDone, kArchived},
                    {kArchived, kActive}},
                   from, to);
}

bool line_transition(const std::string& from, const std::string& to) {
    using namespace core::status;
    return allowed({{kDraft, kActive},
                    {kActive, kDone},
                    {kActive, kBlocked},
                    {kBlocked, kActive},
                    {kDraft, kAbandoned},
                    {kActive, kAbandoned},
                    {kBlocked, kAbandoned}},
                   from, to);
}

bool task_transition(const std::string& from, const std::string& to) {
    using namespace core::status;
    return allowed({{kTodo, kInProgress},
                    {kInProgress, kDone},
                    {kInProgress, kPendingReview},
                    {kInProgress, kPaused},
                    {kInProgress, kBlocked},
                    {kInProgress, kFailed},
                    {kPendingReview, kDone},
                    {kPendingReview, kInProgress},
                    {kPaused, kInProgress},
                    {kBlocked, kInProgress},
                    {kFailed, kInProgress},
                    {kDone, kArchived},
                    {kArchived, kTodo}},
                   from, to);
}

bool step_transition(const std::string& from, const std::string& to) {
    using namespace core::status;
    return allowed({{kTodo, kInProgress},
                    {kTodo, kSkipped},
                    {kInProgress, kDone},
                    {kInProgress, kPendingReview},
                    {kInProgress, kBlocked},
                    {kInProgress, kFailed},
                    {kInProgress, kSkipped},
                    {kPendingReview, kDone},
                    {kPendingReview, kInProgress},
                    {kBlocked, kInProgress},
                    {kFailed, kInProgress}},
                   from, to);
}

} // namespace core::state
