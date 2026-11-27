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

} // namespace util::view
