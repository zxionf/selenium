#include "core/config.hpp"
#include "core/entity.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
#include "core/hash.hpp"
#include "core/id.hpp"
#include "core/state.hpp"
#include "core/status.hpp"
#include "core/store.hpp"
#include "util/color.hpp"
#include "util/text.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

int g_failures = 0;

void check(bool ok, const char* expression, const char* file, int line) {
    if (ok) return;
    std::cerr << file << ':' << line << " CHECK failed: " << expression << '\n';
    ++g_failures;
}

#define CHECK(expression) check((expression), #expression, __FILE__, __LINE__)

std::filesystem::path make_temp_root() {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() /
                      ("sele-core-tests-" + std::to_string(stamp));
    std::filesystem::create_directories(root);
    return root;
}

void test_hash_and_ids() {
    CHECK(core::hash::sha256_hex("abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(core::hash::sha256_hex("").size() == 64);

    CHECK(core::id::valid_name("demo"));
    CHECK(core::id::valid_name("a_b-1"));
    CHECK(!core::id::valid_name("a.b"));
    CHECK(!core::id::valid_name(""));
    CHECK(!core::id::valid_name("-a"));

    const auto uid = core::id::new_task_uid();
    CHECK(uid.rfind("tsk_", 0) == 0);
    CHECK(uid.size() == 4 + 26);
    CHECK(core::id::new_ulid().size() == 26);
}

void test_state_machine() {
    CHECK(core::state::plan_transition("draft", "pending_approval"));
    CHECK(core::state::plan_transition("pending_approval", "active"));
    CHECK(!core::state::plan_transition("draft", "active"));
    CHECK(!core::state::plan_transition("done", "active"));

    CHECK(core::state::task_transition("todo", "in_progress"));
    CHECK(core::state::task_transition("in_progress", "pending_review"));
    CHECK(core::state::task_transition("pending_review", "done"));
    CHECK(!core::state::task_transition("done", "in_progress"));

    CHECK(core::state::step_transition("todo", "in_progress"));
    CHECK(core::state::step_transition("in_progress", "pending_review"));
    CHECK(!core::state::step_transition("done", "in_progress"));
}

void test_entity_roundtrip() {
    core::model::Task task;
    task.uid = "tsk_test";
    task.id = "T1";
    task.plan = "p";
    task.line = "a";
    task.title = "Round trip";
    task.goal = "goal";
    task.status = "in_progress";
    task.review_policy = "strict";
    task.current_step = "S1";
    task.skipped_count = 2;
    task.rev = 3;
    task.modules = {"core", "cli"};
    task.created_at = "2026-01-01T00:00:00Z";
    task.depends = nlohmann::json::array({{{"type", "task"}, {"uid", "tsk_dep"}}});

    core::model::Acceptance acceptance;
    acceptance.id = "A1";
    acceptance.desc = "works";
    acceptance.status = "pass";
    acceptance.verified_by = "human:me";
    acceptance.verified_at = "2026-01-02T00:00:00Z";
    acceptance.requires_human = true;
    task.acceptance.push_back(acceptance);

    core::model::Step step;
    step.id = "S1";
    step.title = "do it";
    step.desc = "detail";
    step.status = "done";
    step.requires_review = true;
    task.steps.push_back(step);

    auto raw = core::model::to_json(task);
    raw["future_field"] = {{"n", 1}};
    raw["steps"][0]["future_step"] = "keep";
    raw["acceptance"][0]["future_acc"] = true;
    const auto round = core::model::task_from_json(raw);
    const auto again = core::model::to_json(round);
    CHECK(again["future_field"]["n"] == 1);
    CHECK(again["steps"][0]["future_step"] == "keep");
    CHECK(again["acceptance"][0]["future_acc"] == true);
    CHECK(round.uid == task.uid);
    CHECK(round.id == task.id);
    CHECK(round.plan == task.plan);
    CHECK(round.line == task.line);
    CHECK(round.title == task.title);
    CHECK(round.status == task.status);
    CHECK(round.review_policy == task.review_policy);
    CHECK(round.current_step == task.current_step);
    CHECK(round.skipped_count == task.skipped_count);
    CHECK(round.rev == task.rev);
    CHECK(round.modules == task.modules);
    CHECK(round.depends == task.depends);
    CHECK(round.acceptance.size() == 1);
    CHECK(round.acceptance.front().id == "A1");
    CHECK(round.acceptance.front().requires_human);
    CHECK(round.steps.size() == 1);
    CHECK(round.steps.front().requires_review);
    CHECK(round.created_at == task.created_at);

    core::model::Line line;
    line.id = "a";
    line.plan = "p";
    line.goal = "line goal";
    line.status = "active";
    line.created_at = "2026-01-01T00:00:00Z";
    line.modules = {"core"};
    line.tasks.push_back(task);

    const auto line_round = core::model::line_from_json(core::model::to_json(line));
    CHECK(line_round.id == line.id);
    CHECK(line_round.plan == line.plan);
    CHECK(line_round.tasks.size() == 1);
    CHECK(line_round.tasks.front().uid == task.uid);

    core::model::Plan plan;
    plan.id = "p";
    plan.goal = "plan goal";
    plan.status = "active";
    plan.created_at = "2026-01-01T00:00:00Z";
    core::model::LineRef ref;
    ref.id = "a";
    plan.lines.push_back(ref);

    const auto plan_round = core::model::plan_from_json(core::model::to_json(plan));
    CHECK(plan_round.id == plan.id);
    CHECK(plan_round.status == plan.status);
    CHECK(plan_round.lines.size() == 1);
    CHECK(plan_round.lines.front().id == "a");

    auto line_raw = core::model::to_json(line);
    line_raw["future_line"] = "x";
    line_raw["tasks"][0]["future_task"] = 1;
    const auto line_again = core::model::to_json(core::model::line_from_json(line_raw));
    CHECK(line_again["future_line"] == "x");
    CHECK(line_again["tasks"][0]["future_task"] == 1);

    auto plan_raw = core::model::to_json(plan);
    plan_raw["future_plan"] = true;
    plan_raw["lines"][0]["future_ref"] = "y";
    const auto plan_again = core::model::to_json(core::model::plan_from_json(plan_raw));
    CHECK(plan_again["future_plan"] == true);
    CHECK(plan_again["lines"][0]["future_ref"] == "y");
}

void test_color() {
    util::color::init(util::color::Mode::NEVER);
    CHECK(!util::color::enabled());
    CHECK(!util::color::enabled(util::color::Stream::STDERR));
    CHECK(util::color::success("ok") == "ok");
    CHECK(util::color::error("bad") == "bad");
    CHECK(util::color::short_status("in_progress") == "active");
    CHECK(util::color::short_status("pending_review") == "review");

    util::color::init(util::color::Mode::ALWAYS);
    CHECK(util::color::enabled());
    CHECK(util::color::enabled(util::color::Stream::STDERR));
    CHECK(util::color::success("ok").find("\033[") != std::string::npos);
    CHECK(util::color::error("bad", util::color::Stream::STDERR).find("\033[") !=
          std::string::npos);
    CHECK(util::color::status("in_progress").find("active") != std::string::npos);
    CHECK(util::color::op("task.done").find("\033[") != std::string::npos);

    util::color::init(util::color::Mode::AUTO);
}

void test_git_run() {
    const auto root = make_temp_root();

    const auto version = core::git::run(root, {"--version"});
    CHECK(version.code == 0);
    CHECK(version.output.find("git version") != std::string::npos);

    // A non-repository must surface git's real failure instead of silently
    // succeeding (the old shell-based implementation did).
    const auto status = core::git::run(root, {"status"});
    CHECK(status.code != 0);
    CHECK(!status.output.empty());

    std::filesystem::remove_all(root);
}

void test_text_width() {
    CHECK(util::text::visible_width("abc") == 3);
    CHECK(util::text::visible_width("\033[32mdone\033[0m") == 4);
    CHECK(util::text::visible_width("中文") == 4);
    CHECK(util::text::visible_width("a中b") == 4);
    CHECK(util::text::pad_right("中", 3) == "中 ");
    CHECK(util::text::pad_right("abcd", 2) == "abcd");
}

void test_store_roundtrip() {
    const auto root = make_temp_root();
    auto paths = core::store::make_paths(root);
    core::store::ensure_layout(paths);
    core::store::check_compatible(paths);

    CHECK(core::fsys::exists(paths.config));
    CHECK(core::fsys::exists(paths.log));
    CHECK(core::fsys::exists(paths.context));

    auto config = core::config::load(paths);
    CHECK(config.module_scope == "warn");
    config.color = "never";
    core::config::save(paths, config);
    CHECK(core::config::load(paths).color == "never");

    core::model::Plan plan;
    plan.id = "p";
    plan.goal = "goal";
    plan.status = "active";
    plan.created_at = core::model::now_utc();
    core::model::LineRef ref;
    ref.id = "a";
    plan.lines.push_back(ref);
    core::store::save_plan(paths, plan);

    core::model::Line line;
    line.id = "a";
    line.plan = "p";
    line.goal = "line goal";
    line.status = "active";
    line.created_at = core::model::now_utc();
    core::store::save_line(paths, line);

    core::model::Task task;
    task.uid = core::id::new_task_uid();
    task.id = "T1";
    task.plan = "p";
    task.line = "a";
    task.title = "first";
    task.goal = "first";
    task.status = "todo";
    task.created_at = core::model::now_utc();
    core::store::save_task(paths, task);

    const auto plans = core::store::load_plans(paths);
    const auto lines = core::store::load_lines(paths);
    const auto tasks = core::store::load_tasks(paths);
    CHECK(plans.size() == 1);
    CHECK(lines.size() == 1);
    CHECK(tasks.size() == 1);
    CHECK(tasks.front().id == "T1");
    CHECK(tasks.front().uid == task.uid);
    CHECK(lines.front().tasks.size() == 1);

    const auto expected = paths.lines / "p.a.json";
    CHECK(core::store::line_path(paths, "p", "a") == expected);
    const auto raw_line = nlohmann::json::parse(core::fsys::read_file(expected));
    CHECK(raw_line["schema"] == 2);
    const auto raw_plan =
        nlohmann::json::parse(core::fsys::read_file(core::store::plan_path(paths, "p")));
    CHECK(raw_plan["schema"] == 2);

    // Stale writers must be rejected instead of silently overwriting.
    auto first = core::store::load_tasks(paths).front();
    CHECK(first.rev == 1);
    auto stale = first;
    first.status = "in_progress";
    core::store::save_task(paths, first);
    stale.status = "done";
    bool conflicted = false;
    try {
        core::store::save_task(paths, stale);
    } catch (const std::exception&) {
        conflicted = true;
    }
    CHECK(conflicted);
    const auto after = core::store::load_tasks(paths).front();
    CHECK(after.status == "in_progress");
    CHECK(after.rev == 2);

    core::store::update_line(paths, "p", "a",
                             [](core::model::Line& line) { line.goal = "updated"; });
    CHECK(core::store::load_lines(paths).front().goal == "updated");

    std::filesystem::remove_all(root);
}

void test_status_helpers() {
    using namespace core::status;
    CHECK(is_plan(kDraft));
    CHECK(is_plan(kArchived));
    CHECK(!is_plan(kInProgress));
    CHECK(is_line(kAbandoned));
    CHECK(is_task(kPendingReview));
    CHECK(is_step(kSkipped));
    CHECK(!is_step(kArchived));
    CHECK(!is_task("bogus"));
}

} // namespace

int main() {
    test_hash_and_ids();
    test_state_machine();
    test_status_helpers();
    test_entity_roundtrip();
    test_color();
    test_text_width();
    test_git_run();
    test_store_roundtrip();

    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "core_tests passed\n";
    return 0;
}
