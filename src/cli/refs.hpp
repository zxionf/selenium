#pragma once

#include "cli/common.hpp"

#include <string>

// Single implementations of entity lookup and state transitions. Command
// files must not re-implement these; keep all reference/ambiguity rules here.
bool load_plan(Context& ctx, int& exit_code, const std::string& id, core::model::Plan& out);

bool load_line(Context& ctx, int& exit_code, const std::string& plan, const std::string& id,
               core::model::Line& out);

// Alias kept for call sites that express "find the line for this task".
bool find_line_by_id(Context& ctx, int& exit_code, const std::string& plan,
                     const std::string& line_id, core::model::Line& out);

bool find_task(Context& ctx, int& exit_code, const std::string& id, const std::string& plan,
               const std::string& line, core::model::Task& out);

// Same lookup under the name used by step/git commands.
bool load_task(Context& ctx, int& exit_code, const std::string& id, const std::string& plan,
               const std::string& line, core::model::Task& out);

// Empty id => the single in_progress task.
bool load_task_or_current(Context& ctx, int& exit_code, const std::string& id,
                          const std::string& plan, const std::string& line,
                          core::model::Task& out);

core::model::Step* find_step(core::model::Task& task, const std::string& id);

std::string next_task_id(const core::store::Paths& paths, const std::string& plan,
                         const std::string& line);

std::string next_step_id(const core::model::Task& task);

bool transition_plan(Context& ctx, int& exit_code, core::model::Plan& plan,
                     const std::string& to);

bool transition_line(Context& ctx, int& exit_code, core::model::Line& line,
                     const std::string& to);

bool transition_task(Context& ctx, int& exit_code, core::model::Task& task,
                     const std::string& to);

bool transition_step(Context& ctx, int& exit_code, const core::model::Step& step,
                     const std::string& to);
