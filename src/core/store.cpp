#include "core/store.hpp"

#include "core/fs.hpp"
#include "core/id.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <thread>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace core::store {

namespace {

constexpr auto kLockPoll = std::chrono::milliseconds(10);
constexpr auto kStaleAfter = std::chrono::minutes(10);

std::chrono::milliseconds lock_timeout() {
    const char* value = std::getenv("SELE_LOCK_TIMEOUT_MS");
    if (value != nullptr) {
        try {
            const int ms = std::stoi(value);
            if (ms >= 100 && ms <= 60000) return std::chrono::milliseconds(ms);
        } catch (...) {
        }
    }
    return std::chrono::seconds(5);
}

// Bumped by every entity write so the in-process snapshot can be reused.
std::atomic<std::uint64_t> g_generation{0};

nlohmann::json parse(const std::filesystem::path& path) {
    const auto content = core::fsys::read_file(path);
    if (content.empty()) throw std::runtime_error("Empty JSON file: " + path.string());
    try {
        return nlohmann::json::parse(content);
    } catch (const std::exception& error) {
        throw std::runtime_error("Invalid JSON in " + path.string() + ": " + error.what());
    }
}

int process_id() {
#if defined(_WIN32)
    return _getpid();
#else
    return static_cast<int>(getpid());
#endif
}

// Exclusive cross-process lock built on an atomically created directory.
// Writers are serialized; readers rely on atomic rename and never take it.
class Lock {
public:
    explicit Lock(const Paths& paths) : dir_(paths.cache / "sele.lock") {
        core::fsys::ensure_dir(paths.cache);
        const auto deadline = std::chrono::steady_clock::now() + lock_timeout();
        while (true) {
            std::error_code ec;
            if (std::filesystem::create_directory(dir_, ec)) {
                write_owner();
                return;
            }
            if (ec && !core::fsys::exists(dir_)) {
                throw std::runtime_error("Cannot create lock " + dir_.string() + ": " +
                                         ec.message());
            }
            if (stale()) {
                std::error_code ignored;
                std::filesystem::remove_all(dir_, ignored);
                continue;
            }
            if (std::chrono::steady_clock::now() >= deadline) {
                throw std::runtime_error("Timed out waiting for .sele lock held by " + owner() +
                                         "; remove " + dir_.string() + " if it is stale");
            }
            std::this_thread::sleep_for(kLockPoll);
        }
    }

    ~Lock() {
        std::error_code ignored;
        std::filesystem::remove_all(dir_, ignored);
    }

    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

private:
    void write_owner() const {
        try {
            core::fsys::write_atomic(dir_ / "owner",
                                     std::to_string(process_id()) + "\n" +
                                         model::now_utc() + "\n");
        } catch (...) {
            // The lock itself is valid; missing owner info only degrades messages.
        }
    }

    std::string owner() const {
        const auto text = core::fsys::read_file(dir_ / "owner");
        std::istringstream stream(text);
        std::string pid;
        std::string stamp;
        std::getline(stream, pid);
        std::getline(stream, stamp);
        if (pid.empty()) return "unknown owner";
        return "pid " + pid + (stamp.empty() ? std::string() : " at " + stamp);
    }

    bool stale() const {
        const auto owner_file = dir_ / "owner";
        const auto target = core::fsys::exists(owner_file) ? owner_file : dir_;
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(target, ec);
        if (ec) return false;
        return std::filesystem::file_time_type::clock::now() - stamp > kStaleAfter;
    }

    std::filesystem::path dir_;
};

model::Line read_line(const Paths& paths, const std::string& plan, const std::string& id) {
    return model::line_from_json(parse(line_path(paths, plan, id)));
}

void write_line(const Paths& paths, const model::Line& line) {
    core::fsys::ensure_dir(paths.lines);
    auto data = model::to_json(line);
    data["schema"] = 2;
    core::fsys::write_atomic(line_path(paths, line.plan, line.id), data.dump(2) + "\n");
    g_generation.fetch_add(1, std::memory_order_relaxed);
}

std::vector<model::Plan> read_plans(const Paths& paths) {
    std::vector<model::Plan> result;
    if (!core::fsys::exists(paths.plans)) return result;
    for (const auto& entry : std::filesystem::directory_iterator(paths.plans)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        result.push_back(model::plan_from_json(parse(entry.path())));
    }
    std::sort(result.begin(), result.end(),
              [](const model::Plan& left, const model::Plan& right) { return left.id < right.id; });
    return result;
}

std::vector<model::Line> read_lines(const Paths& paths) {
    std::vector<model::Line> result;
    if (!core::fsys::exists(paths.lines)) return result;
    for (const auto& entry : std::filesystem::directory_iterator(paths.lines)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        result.push_back(model::line_from_json(parse(entry.path())));
    }
    std::sort(result.begin(), result.end(),
              [](const model::Line& left, const model::Line& right) {
                  return left.plan == right.plan ? left.id < right.id : left.plan < right.plan;
              });
    return result;
}

std::vector<model::Task> flatten_tasks(const std::vector<model::Line>& lines) {
    std::vector<model::Task> result;
    for (const auto& line : lines) {
        for (const auto& task : line.tasks) result.push_back(task);
    }
    std::sort(result.begin(), result.end(), [](const model::Task& left, const model::Task& right) {
        return left.uid < right.uid;
    });
    return result;
}

struct Snapshot {
    std::filesystem::path root;
    std::uint64_t generation{0};
    bool valid{false};
    std::vector<model::Plan> plans;
    std::vector<model::Line> lines;
    std::vector<model::Task> tasks;
};

Snapshot& snapshot() {
    static Snapshot value;
    return value;
}

void refresh_snapshot(const Paths& paths) {
    auto& cached = snapshot();
    const auto generation = g_generation.load(std::memory_order_relaxed);
    if (cached.valid && cached.root == paths.root && cached.generation == generation) return;
    cached.plans = read_plans(paths);
    cached.lines = read_lines(paths);
    cached.tasks = flatten_tasks(cached.lines);
    cached.root = paths.root;
    cached.generation = generation;
    cached.valid = true;
}

} // namespace

Paths make_paths(const std::filesystem::path& root) {
    Paths paths;
    paths.root = root;
    paths.sele = root / ".sele";
    paths.plans = paths.sele / "plans";
    paths.lines = paths.sele / "lines";
    paths.archive = paths.sele / "archive";
    paths.cache = paths.sele / "cache";
    paths.log = paths.sele / "log.jsonl";
    paths.config = paths.sele / "config.json";
    paths.context = paths.cache / "context.json";
    return paths;
}

void ensure_layout(const Paths& paths) {
    core::fsys::ensure_dir(paths.plans);
    core::fsys::ensure_dir(paths.lines);
    core::fsys::ensure_dir(paths.archive);
    core::fsys::ensure_dir(paths.cache);
    if (!core::fsys::exists(paths.config)) {
        core::fsys::write_atomic(paths.config,
                                 nlohmann::json({{"version", 2},
                                                 {"created_at", model::now_utc()}})
                                     .dump(2) +
                                     "\n");
    }
    if (!core::fsys::exists(paths.log)) core::fsys::write_atomic(paths.log, "");
    if (!core::fsys::exists(paths.context)) {
        core::fsys::write_atomic(paths.context, nlohmann::json::object().dump(2) + "\n");
    }
}

std::filesystem::path plan_path(const Paths& paths, const std::string& id) {
    return paths.plans / (id + ".json");
}

std::filesystem::path line_path(const Paths& paths, const std::string& plan,
                                const std::string& id) {
    return paths.lines / (plan + "." + id + ".json");
}

void save_task(const Paths& paths, const model::Task& task) {
    const Lock lock(paths);
    model::Line line;
    try {
        line = read_line(paths, task.plan, task.line);
    } catch (const std::exception&) {
        throw std::runtime_error("Line not found for task " + task.id + ": " +
                                 line_path(paths, task.plan, task.line).string());
    }

    bool found = false;
    for (auto& existing : line.tasks) {
        if (existing.uid != task.uid) continue;
        if (existing.rev != task.rev) {
            throw std::runtime_error(
                "Task " + task.id + " was modified concurrently (rev " +
                std::to_string(existing.rev) + " on disk, " + std::to_string(task.rev) +
                " loaded); reload and retry");
        }
        auto updated = task;
        updated.rev = existing.rev + 1;
        existing = updated;
        found = true;
        break;
    }
    if (!found) {
        auto created = task;
        created.rev = 1;
        line.tasks.push_back(created);
    }
    write_line(paths, line);
}

void check_compatible(const Paths& paths) {
    if (!core::fsys::exists(paths.sele)) return;

    for (const char* name : {"tasks", "checkpoints", "epics", "session", "runtime"}) {
        if (core::fsys::exists(paths.sele / name)) {
            throw std::runtime_error("incompatible .sele layout: " + std::string(name) +
                                     " (pre-0.20); remove .sele and run sele init");
        }
    }
    if (core::fsys::exists(paths.lines)) {
        for (const auto& entry : std::filesystem::directory_iterator(paths.lines)) {
            if (!entry.is_directory()) continue;
            throw std::runtime_error("incompatible .sele/lines layout: directory " +
                                     entry.path().filename().string() +
                                     " (pre-0.20); remove .sele and run sele init");
        }
    }
    if (core::fsys::exists(paths.config)) {
        try {
            const auto config = nlohmann::json::parse(core::fsys::read_file(paths.config));
            if (!config.contains("version") || !config["version"].is_number_integer() ||
                config["version"].get<int>() != 2) {
                throw std::runtime_error(
                    "incompatible config.json: expected version 2; remove .sele and re-init");
            }
        } catch (const std::runtime_error&) {
            throw;
        } catch (const std::exception& error) {
            throw std::runtime_error(std::string("invalid config.json: ") + error.what());
        }
    }
}

void save_plan(const Paths& paths, const model::Plan& plan) {
    const Lock lock(paths);
    core::fsys::ensure_dir(paths.plans);
    auto data = model::to_json(plan);
    data["schema"] = 2;
    core::fsys::write_atomic(plan_path(paths, plan.id), data.dump(2) + "\n");
    g_generation.fetch_add(1, std::memory_order_relaxed);
}

void save_line(const Paths& paths, const model::Line& line) {
    const Lock lock(paths);
    write_line(paths, line);
}

void update_line(const Paths& paths, const std::string& plan, const std::string& line,
                 const std::function<void(model::Line&)>& mutator) {
    const Lock lock(paths);
    auto value = read_line(paths, plan, line);
    mutator(value);
    write_line(paths, value);
}

std::vector<model::Plan> load_plans(const Paths& paths) {
    refresh_snapshot(paths);
    return snapshot().plans;
}

std::vector<model::Line> load_lines(const Paths& paths) {
    refresh_snapshot(paths);
    return snapshot().lines;
}

std::vector<model::Task> load_tasks(const Paths& paths) {
    refresh_snapshot(paths);
    return snapshot().tasks;
}

} // namespace core::store
