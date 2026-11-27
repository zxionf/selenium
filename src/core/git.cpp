#include "core/git.hpp"

#include "core/entity.hpp"
#include "core/event.hpp"
#include "core/fs.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace core::git {

namespace {

std::string trim(std::string value) {
    while (!value.empty() &&
           (value.back() == '\n' || value.back() == '\r' || value.back() == ' ')) {
        value.pop_back();
    }
    return value;
}

std::vector<std::string> lines(const std::string& value) {
    std::vector<std::string> result;
    std::istringstream stream(value);
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty()) result.push_back(line);
    }
    return result;
}

} // namespace

namespace {

#if defined(_WIN32)

std::wstring widen(const std::string& value) {
    if (value.empty()) return std::wstring();
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                         nullptr, 0);
    if (size <= 0) return std::wstring();
    std::wstring result(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(),
                        size);
    return result;
}

// Windows command-line quoting (see CreateProcessW / CommandLineToArgvW rules).
std::wstring quote_arg(const std::wstring& value) {
    if (value.empty()) return L"\"\"";
    if (value.find_first_of(L" \t\n\v\"") == std::wstring::npos) return value;

    std::wstring result = L"\"";
    std::size_t backslashes = 0;
    for (const wchar_t character : value) {
        if (character == L'\\') {
            ++backslashes;
            continue;
        }
        if (character == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
        } else {
            result.append(backslashes, L'\\');
            result.push_back(character);
        }
        backslashes = 0;
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

Result run_process(const std::filesystem::path& root, const std::vector<std::string>& args) {
    Result result;

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;
    HANDLE read_pipe = nullptr;
    HANDLE write_pipe = nullptr;
    if (CreatePipe(&read_pipe, &write_pipe, &attributes, 0) == 0) {
        result.code = 1;
        return result;
    }
    SetHandleInformation(read_pipe, HANDLE_FLAG_INHERIT, 0);

    std::wstring command = L"git -C " + quote_arg(widen(root.string()));
    for (const auto& arg : args) command += L" " + quote_arg(widen(arg));
    std::vector<wchar_t> mutable_command(command.begin(), command.end());
    mutable_command.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = write_pipe;
    startup.hStdError = write_pipe;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    PROCESS_INFORMATION process{};
    const BOOL started =
        CreateProcessW(nullptr, mutable_command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                       nullptr, nullptr, &startup, &process);
    CloseHandle(write_pipe);
    if (started == 0) {
        CloseHandle(read_pipe);
        result.code = 1;
        return result;
    }
    CloseHandle(process.hThread);

    std::array<char, 4096> buffer{};
    DWORD read = 0;
    while (ReadFile(read_pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) !=
               0 &&
           read > 0) {
        result.output.append(buffer.data(), read);
    }
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    CloseHandle(read_pipe);

    result.code = static_cast<int>(code);
    result.output = trim(result.output);
    return result;
}

#else

Result run_process(const std::filesystem::path& root, const std::vector<std::string>& args) {
    Result result;

    int pipe_fds[2] = {-1, -1};
    if (pipe(pipe_fds) != 0) {
        result.code = 1;
        return result;
    }

    std::vector<std::string> storage;
    storage.reserve(args.size() + 3);
    storage.emplace_back("git");
    storage.emplace_back("-C");
    storage.push_back(root.string());
    storage.insert(storage.end(), args.begin(), args.end());

    std::vector<char*> argv;
    argv.reserve(storage.size() + 1);
    for (auto& item : storage) argv.push_back(item.data());
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        close(pipe_fds[0]);
        close(pipe_fds[1]);
        result.code = 1;
        return result;
    }
    if (pid == 0) {
        close(pipe_fds[0]);
        dup2(pipe_fds[1], STDOUT_FILENO);
        dup2(pipe_fds[1], STDERR_FILENO);
        close(pipe_fds[1]);
        execvp(argv[0], argv.data());
        _exit(127);
    }

    close(pipe_fds[1]);
    std::array<char, 4096> buffer{};
    ssize_t read = 0;
    while ((read = ::read(pipe_fds[0], buffer.data(), buffer.size())) > 0) {
        result.output.append(buffer.data(), static_cast<std::size_t>(read));
    }
    close(pipe_fds[0]);

    int status = 0;
    if (waitpid(pid, &status, 0) == pid && WIFEXITED(status)) {
        result.code = WEXITSTATUS(status);
    } else {
        result.code = 1;
    }
    result.output = trim(result.output);
    return result;
}

#endif

} // namespace

Result run(const std::filesystem::path& root, const std::vector<std::string>& args) {
    return run_process(root, args);
}

bool present(const std::filesystem::path& root) {
    return core::fsys::exists(root / ".git");
}

std::string head(const store::Paths& paths) {
    const auto result = run(paths.root, {"rev-parse", "HEAD"});
    return result.code == 0 ? result.output : "";
}

bool is_ancestor(const store::Paths& paths, const std::string& older,
                 const std::string& newer) {
    if (older.empty() || newer.empty()) return false;
    return run(paths.root, {"merge-base", "--is-ancestor", older, newer}).code == 0;
}

std::string tree(const store::Paths& paths) {
    const auto result = run(paths.root, {"rev-parse", "HEAD^{tree}"});
    return result.code == 0 ? result.output : "";
}

std::string branch(const store::Paths& paths) {
    const auto result = run(paths.root, {"rev-parse", "--abbrev-ref", "HEAD"});
    return result.code == 0 ? result.output : "";
}

std::vector<std::string> files_changed(const store::Paths& paths) {
    const auto result = run(paths.root, {"show", "--name-only", "--pretty=format:"});
    return lines(result.output);
}

std::string diff_stat(const store::Paths& paths) {
    return run(paths.root, {"show", "--stat", "--oneline", "--pretty=format:"}).output;
}

std::string kind_name(DriftKind kind) {
    switch (kind) {
    case DriftKind::D1:
        return "D1";
    case DriftKind::D2:
        return "D2";
    case DriftKind::D3:
        return "D3";
    case DriftKind::D6:
        return "D6";
    case DriftKind::NONE:
        break;
    }
    return "none";
}

Drift detect_drift(const store::Paths& paths) {
    Drift drift;
    if (!present(paths.root)) return drift;

    const std::string now = head(paths);
    if (now.empty()) return drift;

    const auto fingerprint = paths.cache / "git-fingerprint.json";
    std::string previous;
    std::string previous_branch;
    if (core::fsys::exists(fingerprint)) {
        try {
            const auto value = nlohmann::json::parse(core::fsys::read_file(fingerprint));
            previous = value.value("head", "");
            previous_branch = value.value("branch", "");
        } catch (...) {
            previous.clear();
            previous_branch.clear();
        }
    }
    const auto current_branch = branch(paths);
    const auto write_fingerprint = [&]() {
        if (!core::fsys::exists(paths.cache)) return;
        core::fsys::write_atomic(
            fingerprint,
            nlohmann::json({{"head", now}, {"branch", current_branch}}).dump(2) + "\n");
    };
    if (previous.empty()) {
        write_fingerprint();
        return drift;
    }
    if (previous == now) {
        if (!previous_branch.empty() && !current_branch.empty() &&
            previous_branch != current_branch) {
            drift.kind = DriftKind::D6;
            drift.old_head = previous;
            drift.new_head = now;
            write_fingerprint();
        }
        return drift;
    }

    drift.old_head = previous;
    drift.new_head = now;
    if (is_ancestor(paths, previous, now)) {
        drift.kind = DriftKind::D1;
        write_fingerprint();
        if (core::fsys::exists(paths.log)) {
            model::Event event;
            event.ts = model::now_utc();
            event.actor = "sele";
            event.op = "git.drift";
            event.entity = {{"type", "git"}};
            event.before = previous;
            event.after = now;
            event.reason = "D1 HEAD advanced";
            core::event::append(paths, event);
        }
    } else if (is_ancestor(paths, now, previous)) {
        drift.kind = DriftKind::D2;
    } else {
        drift.kind = DriftKind::D3;
    }
    return drift;
}

} // namespace core::git
