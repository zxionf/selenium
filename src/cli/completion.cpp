#include "cli/common.hpp"

#include "cli/commands.hpp"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <functional>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<const CLI::App*> children(const CLI::App& app) {
    return app.get_subcommands([](const CLI::App*) { return true; });
}

std::string escape_single(const std::string& value) {
    std::string result;
    for (const char character : value) {
        if (character == '\'') {
            result += "'\\''";
        } else {
            result += character;
        }
    }
    return result;
}

std::string bash_script(const CLI::App& app) {
    std::ostringstream out;
    out << "_sele() {\n"
        << "  local cur=\"${COMP_WORDS[COMP_CWORD]}\"\n"
        << "  local sub=\"${COMP_WORDS[1]}\"\n"
        << "  case \"$sub\" in\n";
    for (const auto* sub : children(app)) {
        if (sub->get_name() == "completion") continue;
        out << "    " << sub->get_name() << ") COMPREPLY=( $(compgen -W \"";
        for (const auto* child : children(*sub)) out << child->get_name() << ' ';
        out << "\" -- \"$cur\") );;\n";
    }
    out << "    *) COMPREPLY=( $(compgen -W \"";
    for (const auto* sub : children(app)) out << sub->get_name() << ' ';
    out << "\" -- \"$cur\") );;\n  esac\n}\ncomplete -F _sele sele\n";
    return out.str();
}

std::string zsh_script(const CLI::App& app) {
    std::ostringstream out;
    out << "#compdef sele\n_sele() {\n  local -a subcmds\n  subcmds=(";
    for (const auto* sub : children(app)) out << sub->get_name() << ' ';
    out << ")\n  if (( CURRENT == 2 )); then\n    _describe 'command' subcmds\n    return\n  fi\n"
        << "  case $words[2] in\n";
    for (const auto* sub : children(app)) {
        if (sub->get_name() == "completion") continue;
        out << "    " << sub->get_name() << ") _values 'subcommand'";
        for (const auto* child : children(*sub)) out << ' ' << child->get_name();
        out << " ;;\n";
    }
    out << "  esac\n}\n_sele \"$@\"\n";
    return out.str();
}

std::string fish_script(const CLI::App& app) {
    std::ostringstream out;
    out << "complete -c sele -f\n";
    for (const auto* sub : children(app)) {
        out << "complete -c sele -n '__fish_use_subcommand' -a '"
            << escape_single(sub->get_name()) << "' -d '"
            << escape_single(sub->get_description()) << "'\n";
    }
    for (const auto* sub : children(app)) {
        if (sub->get_name() == "completion") continue;
        for (const auto* child : children(*sub)) {
            out << "complete -c sele -n '__fish_seen_subcommand_from "
                << escape_single(sub->get_name()) << "' -a '"
                << escape_single(child->get_name()) << "' -d '"
                << escape_single(child->get_description()) << "'\n";
        }
    }
    return out.str();
}

} // namespace

void register_completion_cmd(CLI::App& app, GlobalOptions& global, int& exit_code) {
    auto shell = std::make_shared<std::string>();
    auto* cmd = app.add_subcommand("completion", "Generate shell completion");
    add_global_opts(cmd, global);
    cmd->add_option("shell", *shell, "Shell: bash|zsh|fish")
        ->required()
        ->check(CLI::IsMember({"bash", "zsh", "fish"}));
    cmd->callback([&app, &global, &exit_code, shell]() {
        (void)exit_code;
        std::string script;
        if (*shell == "bash") {
            script = bash_script(app);
        } else if (*shell == "zsh") {
            script = zsh_script(app);
        } else {
            script = fish_script(app);
        }

        util::Output out(global.output == "json" ? util::Output::Format::JSON
                                                 : util::Output::Format::TEXT);
        if (out.get_format() == util::Output::Format::JSON) {
            out.print_json(
                {{"command", "completion"}, {"shell", *shell}, {"script", script}});
        } else {
            out.print_text(script);
        }
    });
}
