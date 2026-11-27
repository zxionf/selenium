#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace util {

class Output {
public:
    enum class Format { TEXT, JSON };

    explicit Output(Format format = Format::TEXT) : format_(format) {}

    void print_text(const std::string& message);
    void print_json(const nlohmann::json& json);
    void print_both(const std::string& text, const nlohmann::json& json);
    // Success output: the text is styled, and `next` becomes a hint block in
    // text mode and a "next" array in JSON mode.
    void success(const std::string& text, const nlohmann::json& json,
                 const std::vector<std::string>& next = {});
    void error(const std::string& message, const std::string& suggestion = "",
               const std::vector<std::string>& next = {});

    // Suppresses success text (JSON is still emitted for scripts).
    void set_quiet(bool quiet) { quiet_ = quiet; }

    Format get_format() const { return format_; }

private:
    Format format_;
    bool quiet_{false};
};

} // namespace util