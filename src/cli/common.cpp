#include "cli/common.hpp"

#include "core/config.hpp"
#include "core/entity.hpp"
#include "core/event.hpp"
#include "core/fs.hpp"
#include "core/git.hpp"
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
}

std::shared_ptr<Context> make_context(const GlobalOptions& options) {
    auto ctx = std::make_shared<Context>();
    ctx->paths = core::store::make_paths(options.root);
    ctx->out = util::Output(options.output == "json" ? util::Output::Format::JSON
                                                     : util::Output::Format::TEXT);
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
            if (task.status == "in_progress") matches.push_back(task);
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
    std::map<std::string, const core::model::Task*> by_uid;
    for (const auto& task : tasks) by_uid[task.uid] = &task;
    std::vector<core::model::Task> result;
    std::set<std::string> visited;
    std::set<std::string> visiting;
    std::function<void(const core::model::Task&)> visit = [&](const core::model::Task& task) {
        if (visited.count(task.uid) != 0 || visiting.count(task.uid) != 0) return;
        visiting.insert(task.uid);
        for (const auto& dep : task.depends) {
            if (dep.value("type", "") != "task") continue;
            const auto uid = dep.value("uid", "");
            if (uid.empty()) continue;
            const auto found = by_uid.find(uid);
            if (found != by_uid.end()) visit(*found->second);
        }
        visiting.erase(task.uid);
        visited.insert(task.uid);
        result.push_back(task);
    };
    for (const auto& task : tasks) visit(task);
    return result;
}

void fail(Context& ctx, int& exit_code, int code, const std::string& message,
          const std::string& suggestion) {
    ctx.out.error(message, suggestion);
    exit_code = code;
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
