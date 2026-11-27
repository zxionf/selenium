#include "util/view.hpp"

#include "util/color.hpp"

namespace util::view {

std::string text(const Row& row) {
    std::string line;
    if (!row.status.empty()) line += "  " + color::status(row.status);
    if (!row.key.empty()) line += "  " + color::id(row.key);
    if (!row.title.empty()) line += "  " + row.title;
    if (!row.meta.empty()) line += "  " + row.meta;
    return line;
}

nlohmann::json to_json(const std::vector<Row>& rows) {
    nlohmann::json items = nlohmann::json::array();
    for (const auto& row : rows) items.push_back(row.data);
    return items;
}

std::string list_text(const std::string& title, const std::string& empty_hint,
                      const std::vector<Row>& rows) {
    std::string out = title + ": " + std::to_string(rows.size());
    if (rows.empty() && !empty_hint.empty()) out += "\n  " + empty_hint;
    for (const auto& row : rows) out += "\n" + text(row);
    return out;
}

} // namespace util::view
