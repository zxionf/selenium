#include "util/output.hpp"

#include "util/color.hpp"

#include <nlohmann/json.hpp>

#include <iostream>

namespace util {

void Output::print_text(const std::string& message) {
    if (format_ != Format::TEXT) return;
    std::cout << message;
    if (message.empty() || message.back() != '\n') std::cout << '\n';
}

void Output::print_json(const nlohmann::json& json) {
    if (format_ == Format::JSON) {
        std::cout << json.dump() << '\n';
    }
}

void Output::print_both(const std::string& text, const nlohmann::json& json) {
    print_text(text);
    print_json(json);
}

void Output::success(const std::string& text, const nlohmann::json& json,
                     const std::vector<std::string>& next) {
    if (format_ == Format::TEXT) {
        if (quiet_) return;
        std::cout << color::success(text) << '\n';
        if (!next.empty()) {
            std::cout << color::info("Next:") << '\n';
            for (const auto& command : next) std::cout << "  " << command << '\n';
        }
        return;
    }
    auto value = json;
    if (!next.empty()) value["next"] = next;
    std::cout << value.dump() << '\n';
}

void Output::error(const std::string& message, const std::string& suggestion,
                   const std::vector<std::string>& next) {
    if (format_ == Format::JSON) {
        nlohmann::json err;
        err["error"] = message;
        if (!suggestion.empty()) {
            err["suggestion"] = suggestion;
        }
        if (!next.empty()) {
            err["next"] = next;
        }
        std::cerr << err.dump() << '\n';
    } else {
        std::cerr << color::error("Error:", color::Stream::STDERR) << ' ' << message << '\n';
        if (!suggestion.empty()) {
            std::cerr << color::warn("Suggestion:", color::Stream::STDERR) << ' ' << suggestion
                      << '\n';
        }
        if (!next.empty()) {
            std::cerr << color::info("Next:", color::Stream::STDERR) << '\n';
            for (const auto& command : next) {
                std::cerr << "  " << command << '\n';
            }
        }
    }
}

} // namespace util
