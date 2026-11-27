#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace util::view {

// One list row shared by text and JSON output. `data` is the JSON object for
// this row; the text fields are presentation-only.
struct Row {
    std::string status;
    std::string key;
    std::string title;
    std::string meta;
    nlohmann::json data = nlohmann::json::object();
};

// "  <status>  <key>  <title>  <meta>" with status/key styled and no trailing
// spaces when meta is empty.
std::string text(const Row& row);

// Array of row.data, preserving order.
nlohmann::json to_json(const std::vector<Row>& rows);

} // namespace util::view
