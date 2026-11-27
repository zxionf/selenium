#include "cli/common.hpp"

#include "cli/error.hpp"
#include "core/config.hpp"
#include "core/entity.hpp"
#include "core/event.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
#include "core/status.hpp"
#include "util/color.hpp"

#include <cstdlib>
#include <functional>
#include <map>
#include <set>
#include <sstream>

namespace {

util::color::Mode parse_color_mode(const std::string& name) {
    if (name == "always") return util::color::Mode::ALWAYS;
    if (name == "never") return util::color::Mode::NEVER;
    return util::color::Mode::AUTO;
}

} // namespace

void add_global_opts(CLI::App* app, GlobalOptions& options) {
    app->add_option("--root", options.root, "Repository root")->default_val(".");
    app->add_option("--output", options.output, "Output format: text|json")
        ->default_val("text")
        ->check(CLI::IsMember({"text", "json"}));
    app->add_option("--color", options.color, "Color: auto|always|never")
        ->check(CLI::IsMember({"auto", "always", "never"}));
    app->add_flag("--no-hints", options.no_hints, "Do not print next-step hints");
    app->add_flag("--quiet", options.quiet, "Suppress success messages (errors still print)");
}

std::shared_ptr<Context> make_context(const GlobalOptions& options) {
    auto ctx = std::make_shared<Context>();
    ctx->paths = core::store::make_paths(options.root);
    ctx->out = util::Output(options.output == "json" ? util::Output::Format::JSON
                                                     : util::Output::Format::TEXT);
    ctx->hints = !options.no_hints && std::getenv("SELE_NO_HINTS") == nullptr;
    ctx->out.set_quiet(options.quiet);
    // Probe the terminal before the first error so compatibility failures can
    // still be styled; the configured mode is applied after loading config.
    util::color::init(util::color::Mode::AUTO);
    try {
        core::store::check_compatible(ctx->paths);
    } catch (const std::exception& error) {
        ctx->out.error(error.what());
        std::exit(exit_codes::ENV_ERROR);
    }
    const auto config = core::config::load(ctx->paths);
    const std::string mode = options.color.empty() ? config.color : options.color;
    util::color::init(parse_color_mode(mode));
    const auto drift = core::git::detect_drift(ctx->paths);
    ctx->drift = static_cast<int>(drift.kind);
    if (drift.kind != core::git::DriftKind::NONE) {
        ctx->drift_message = core::git::kind_name(drift.kind) + " " + drift.old_head + " -> " +
                             drift.new_head;
    }
    return ctx;
}

TaskRef parse_task_ref(const std::string& raw, const std::string& plan,
                       const std::string& line) {
    TaskRef ref{plan, line, raw};
    const auto first = raw.find('.');
    if (first == std::string::npos) return ref;
    const auto second = raw.find('.', first + 1);
    if (second == std::string::npos) {
        ref.line = raw.substr(0, first);
        ref.id = raw.substr(first + 1);
    } else {
        ref.plan = raw.substr(0, first);
        ref.line = raw.substr(first + 1, second - first - 1);
        ref.id = raw.substr(second + 1);
    }
    return ref;
}

std::vector<std::string> split_csv(const std::string& value) {
    std::vector<std::string> result;
    std::istringstream stream(value);
    std::string item;
    while (std::getline(stream, item, ',')) {
        if (!item.empty()) result.push_back(item);
    }
    return result;
}

std::string context_value(const core::store::Paths& paths, const char* key) {
    if (!core::fsys::exists(paths.context)) return {};
    try {
        const auto value = nlohmann::json::parse(core::fsys::read_file(paths.context));
        return value.value(key, "");
    } catch (...) {
        return {};
    }
}

bool load_current_task(Context& ctx, int& exit_code, core::model::Task& out) {
    std::vector<core::model::Task> matches;
    try {
        for (const auto& task : core::store::load_tasks(ctx.paths)) {
            if (task.status == core::status::kInProgress) matches.push_back(task);
        }
    } catch (const std::exception& error) {
        fail(ctx, exit_code, exit_codes::ENV_ERROR, error.what());
        return false;
    }
    if (matches.empty()) {
        fail(ctx, exit_code, exit_codes::USAGE_ERROR, "No task is in progress",
             "Run sele next, then sele task start <id>");
        return false;
    }
    if (matches.size() > 1) {
        fail(ctx, exit_code, exit_codes::STATE_CONFLICT,
             "Multiple tasks are in progress (I1 violated)", "Run sele check");
        return false;
    }
    out = matches.front();
    return true;
}

std::vector<core::model::Task> topo_sort(std::vector<core::model::Task> tasks) {
    std::map<std::string, std::size_t> by_uid;
    std::map<std::string, std::size_t> by_key;
    for (std::size_t index = 0; index < tasks.size(); ++index) {
        if (!tasks[index].uid.empty()) by_uid[tasks[index].uid] = index;
        by_key[tasks[index].plan + "." + tasks[index].line + "." + tasks[index].id] = index;
    }

    std::vector<bool> visited(tasks.size(), false);
    std::vector<bool> visiting(tasks.size(), false);
    std::vector<std::size_t> order;
    order.reserve(tasks.size());

    std::function<void(std::size_t)> visit = [&](std::size_t index) {
        if (visited[index] || visiting[index]) return;
        visiting[index] = true;
        for (const auto& dep : tasks[index].depends) {
            if (dep.value("type", "") != "task") continue;
            std::size_t next = tasks.size();
            const auto uid = dep.value("uid", "");
            if (!uid.empty()) {
                const auto found = by_uid.find(uid);
                if (found != by_uid.end()) next = found->second;
            }
            if (next == tasks.size()) {
                const auto dep_plan = dep.value("plan", tasks[index].plan);
                const auto dep_line = dep.value("line", tasks[index].line);
                const auto dep_id = dep.value("id", "");
                const auto found = by_key.find(dep_plan + "." + dep_line + "." + dep_id);
                if (found != by_key.end()) next = found->second;
            }
            if (next != tasks.size()) visit(next);
        }
        visiting[index] = false;
        visited[index] = true;
        order.push_back(index);
    };

    for (std::size_t index = 0; index < tasks.size(); ++index) visit(index);

    std::vector<core::model::Task> result;
    result.reserve(order.size());
    for (const auto index : order) result.push_back(tasks[index]);
    return result;
}

bool task_ready(const core::model::Task& task, const std::vector<core::model::Plan>& plans,
                const std::vector<core::model::Line>& lines,
                const std::vector<core::model::Task>& tasks) {
    if (task.status != core::status::kTodo && task.status != core::status::kPaused) return false;
    for (const auto& candidate : tasks) {
        if (candidate.status == core::status::kInProgress) return false;
    }
    bool plan_ok = false;
    for (const auto& plan : plans) {
        if (plan.id == task.plan && plan.status == core::status::kActive) plan_ok = true;
    }
    if (!plan_ok) return false;
    bool line_ok = false;
    for (const auto& line : lines) {
        if (line.plan == task.plan && line.id == task.line &&
            line.status == core::status::kActive) {
            line_ok = true;
        }
    }
    if (!line_ok) return false;
    for (const auto& dep : task.depends) {
        if (dep.value("type", "") != "task") continue;
        const std::string dep_uid = dep.value("uid", "");
        const std::string dep_id = dep.value("id", "");
        const std::string dep_plan = dep.value("plan", task.plan);
        const std::string dep_line = dep.value("line", task.line);
        bool done = false;
        for (const auto& candidate : tasks) {
            const bool by_uid = !dep_uid.empty() && candidate.uid == dep_uid;
            const bool by_name = dep_uid.empty() && candidate.id == dep_id &&
                                 candidate.plan == dep_plan && candidate.line == dep_line;
            if ((by_uid || by_name) &&
                (candidate.status == core::status::kDone ||
                 candidate.status == core::status::kArchived)) {
                done = true;
                break;
            }
        }
        if (!done) return false;
    }
    return true;
}

std::vector<core::model::Task> ready_tasks(Context& ctx) {
    const auto plans = core::store::load_plans(ctx.paths);
    const auto lines = core::store::load_lines(ctx.paths);
    const auto tasks = core::store::load_tasks(ctx.paths);
    std::vector<core::model::Task> ready;
    for (const auto& task : tasks) {
        if (task_ready(task, plans, lines, tasks)) ready.push_back(task);
    }
    return topo_sort(std::move(ready));
}

void fail(Context& ctx, int& exit_code, int code, const std::string& message,
          const std::string& suggestion) {
    (void)ctx;
    (void)exit_code;
    throw cli::SeleError(code, message, suggestion);
}

void succeed(Context& ctx, const std::string& text, const nlohmann::json& json,
             const std::vector<std::string>& next) {
    if (ctx.hints) {
        ctx.out.success(text, json, next);
    } else {
        ctx.out.success(text, json);
    }
}

void append_event(const core::store::Paths& paths, const std::string& actor,
                  const std::string& op, const nlohmann::json& entity,
                  const nlohmann::json& before, const nlohmann::json& after,
                  const std::string& reason) {
    core::model::Event event;
    event.ts = core::model::now_utc();
    event.actor = actor;
    event.op = op;
    event.entity = entity;
    event.before = before;
    event.after = after;
    event.reason = reason;
    core::event::append(paths, event);
}
