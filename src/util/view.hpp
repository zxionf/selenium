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

// "<title>: <n>" plus one line per row; empty lists append the hint line.
std::string list_text(const std::string& title, const std::string& empty_hint,
                      const std::vector<Row>& rows);

// Array of row.data, preserving order.
nlohmann::json to_json(const std::vector<Row>& rows);

} // namespace util::view
