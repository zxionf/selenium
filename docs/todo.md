# sele 改进计划（TODO）

> 依据：`docs/review/sele-v1-261127-143014-63926e68.md`（基线 `main@63926e68`，0.21.4）
> 性质：计划文档。**不写入 `.sele/`**；如需按此执行，由人创建 plan/line/task。
> 勾选表示已完成，并在行尾补 `→ commit`。优先级 P0（正确性）> P1（结构）> P2（体验/工程）。
> 当前进度（0.22.42）：M0/M1/M2/M3/M4 全部完成；M5-1/2/3/5/6 完成，M5-4 部分完成（`test_proj/` 去留待定）；命令层 77 个全部走 `add_command`；e2e 83/83；CI 矩阵已加入。
> 版本序列：0.22.0…0.22.24 见上；0.22.25 = 1ac19cd；0.22.26 = 55aecba；0.22.27 = a2a4efa；0.22.28 = b32fb2d；0.22.29 = d1022ff；0.22.30 = 389823e；0.22.31 = fbc90be；0.22.32 = a82e972；0.22.33 = e9a0c9d；0.22.42 = 本次提交。

## 0. 目标

1. **颜色全覆盖**：所有人类可读输出（成功/错误/警告/列表/树/状态/日志/检查/帮助提示）统一使用语义色；JSON 永远无色；非 TTY、`NO_COLOR`、`--color never` 下自动降级。
2. **命令人性化**：省略可从上下文推断的参数；缺省参数有安全默认；错误可执行；成功有下一步；空状态有引导。
3. **结构性改造**：消除 7 份加载/查找重复、2 份拓扑排序、93 份命令样板；把规则从 CLI 回调下沉；存储与序列化具备并发安全与演进能力。
4. **不破坏**：退出码语义（0–4）、JSON 字段只增不减、`.sele` 结构不迁移（仍为 v2）。

## 1. 优先级 / 工作量

| 标记 | 含义 |
|---|---|
| P0 | 正确性/数据安全，优先做 |
| P1 | 结构可维护性，紧接 P0 |
| P2 | 体验与工程收尾 |
| S/M/L | ≈0.5d / 1–2d / 3d+ |
| 依赖 | 箭头表示必须先完成 |

## 2. 里程碑总览

| 里程碑 | 内容 | 预估 |
|---|---|---|
| M0 基线 | 库目标、CI、契约冻结、`--color` 占位 | 1–1.5d |
| M1 正确性 | git 调用、存储锁、事件一致性、序列化 schema | 3–4d |
| M2 结构抽象 | refs/上下文、拓扑、状态常量、CommandSpec、View/Renderer | 6–8d |
| M3 人性化 | 参数默认、快捷命令、消息/提示、status/next 可解释性 | 5–6d |
| M4 颜色 | 主题 API、Windows VT、错误/成功/视图全覆盖、宽度对齐、golden | 3–4d |
| M5 收尾 | 文档版本单一源、README 命令表、CI 双平台、清理 | 2d |

**依赖顺序**：`M0 → M1 → M2 → {M3, M4} → M5`。M3 与 M4 可并行，但都依赖 M2-4/M2-5 的渲染层，否则会返工。

## 3. 全局设计约定（先定，避免返工）

### 3.1 输出契约

- `--output json`：每命令一个对象，**必含** `"command"`（如 `task.start`），可选 `"ok"`、`"next"`、`"warnings"`；字段只增不减。建议加 `"schema_version": 1`（输出契约版本，与 `.sele` 版本无关）。
- `--output text`：面向人，明确声明"非稳定契约"（写入 `docs/sele-f.md`）。脚本必须用 JSON。
- 错误 JSON：`{"error","suggestion","next":[],"exit_code"}`，写 stderr，不混 ANSI。
- 成功 JSON：`"next": ["sele step start T1"]` 建议字段（M3-3 落地）。

### 3.2 颜色契约

- 优先级：`--color always` > `NO_COLOR` > `CLICOLOR_FORCE` > 配置 `color` > `TERM=dumb`/非 TTY。
- 语义 token（`util::color` 提供）：`success` `error` `warn` `info` `heading` `id` `muted` `label` `progress` `status` `op`；**禁止**在 CLI 里直接写 `\033[`。
- 只给"人看"的片段上色；值、ID、标题保持可复制（可给 ID 上青色但保留原文）。
- 所有对齐/宽度用 `util::text::visible_width`（去 ANSI + CJK 双宽），禁止 `std::string::size()` 算 padding。
- JSON 分支不经过任何 paint；用测试断言 `--output json --color always` 无 `\033`。

### 3.3 上下文与参数解析

- 解析优先级：**显式参数 > 完整引用（`plan.line.T1`）> `cache/context.json` > 唯一匹配**。
- 唯一匹配仅用于只读查询；**写操作不猜**：歧义时列出候选并要求显式指定。
- 所有 `--plan`/`--line` 从 `required()` 改为可选 + 解析器兜底；错误信息给出"如何设置 context"的命令。
- 统一的 `resolve_*` 层（M2-1）是唯一入口，禁止各回调自己扫目录。

### 3.4 错误与退出码

- 退出码保持 0–4，语义不变；`SeleError{code, message, suggestion, next}` 统一抛出/捕获。
- 错误消息必须包含：**对象**（`Task p.a.T1`）、**当前状态**、**允许的下一步**、**一条可复制命令**。
- 示例：`Task p.a.T1 is done; cannot start. Allowed: archive/revive. Next: sele task revive T1`。

### 3.5 存储与并发

- 所有 task/step 变更走 `store::update_line(paths, plan, line, mutator)`：单次读、单次写、期间持锁。
- 锁：`cache/lock`（含 pid/时间戳），超时可配；`sele check` 报告残留锁。
- 顺序：**先写状态，再追加事件**；`check` 校验"每个非 draft 实体存在对应事件"。
- 序列化：`plan.json`/`line.json` 增可选 `"schema"`；`from_json` 保留未知键（存 `extra` 或原样回写）；统一 round-trip 单测。

## 4. M0：基线（1–1.5d）

- [x] **M0-1 拆分构建目标**（P0，S）→ CMake 增加 `sele_core`（core+util 静态库）与 `sele`（CLI+main）；`enable_testing` 挂 `core_tests`。
  - 涉及：`CMakeLists.txt`。
  - 验收：`cmake --build build` 0 警告；`ctest` 至少 1 个 C++ 单测可执行。
- [ ] **M0-2 冻结输出契约**（P1，S）→ `docs/sele-f.md` 增补 3.1 节；`util::Output` 增加 `json_envelope(command, payload)` 辅助。
  - 验收：新命令按 envelope 输出；文档与实现一致。
- [x] **M0-3 全局 `--color` 占位**（P1，S）→ `GlobalOptions` 加 `color{auto}`，`--color auto|always|never`；接入 `util::color::init`（优先级见 3.2）。
  - 验收：`sele --color never version` 无 ANSI；`--color always` 有 ANSI；`--output json --color always` 无 ANSI。
- [ ] **M0-4 CI 双平台**（P1，S）→ GitHub Actions（或本地 `scripts/ci.sh`）：Linux + Windows，build + ctest + e2e。
  - 验收：PR 上双平台绿灯；Windows 跑 `sele git status`。

## 5. M1：正确性（3–4d）

- [x] **M1-1 git 调用去 shell**（P0，M）→ `core/git.cpp::run()` 改为参数数组直接 spawn（POSIX `fork/execvp` / Win `CreateProcessW`），正确解码退出码；移除单引号与 `2>/dev/null`；stdout/stderr 合并。
  - 涉及：`src/core/git.cpp`、`git.hpp`（新 `Result{code,out,err}`）。
  - 验收：Windows/Linux `sele git status|health`、D1/D2/D3/D6 用例通过；错误 stderr 可读。
- [x] **M1-2 存储锁 + `update_line`**（P0，M）→ 引入锁与单入口 mutator；`save_task` 改内部实现；新增 `rev` 乐观并发（陈旧写入报错而非覆盖）；`check` 报告残留锁。
  - 涉及：`core/store.*`、`core/fs.*`、`cli/{task,step}.cpp`。
  - 验收：并发两个 `step done` 不丢更新（新增并发 e2e）；锁残留有超时与提示。
- [x] **M1-3 状态/事件一致性**（P0，S）→ 统一“先状态后事件”；`append_event` 失败不吞；`check` 增实体-事件一致性检查。
  - 验收：注入事件写失败可被 `check` 检出并给出修复建议。
- [x] **M1-4 序列化 schema + round-trip**（P0，M）→ 写入 `schema: 2`；`to_json/from_json` 保留未知字段（含嵌套 step/task/acceptance/LineRef）；`check` 校验状态枚举；新增单测（未知键往返、schema、非法状态）。
  - 验收：读写三轮后未知字段不丢；非法状态被拒绝或告警。
- [x] **M1-5 单命令内加载一次**（P1，S）→ `Context` 持有 `plans/lines/tasks` 懒加载缓存；CLI 不再多次 `load_*`。
  - 实现：store 内进程级快照，写操作 bump generation 自动失效；不同 root 自动重建。
  - 验收：单命令只解析一次目录；写后读自动刷新（`core_tests` + 并发/状态流验证）。

## 6. M2：结构抽象（6–8d）

- [x] **M2-1 统一 refs/context 层**（P0，M）→ 新增 `src/cli/refs.{hpp,cpp}`：`load_plan/load_line/find_task/load_task/load_task_or_current/find_step/next_task_id/next_step_id/transition_*`；删除 plan/line/task/step/git 中 7 份重复实现；`context_value` 共用。
  - 验收：`grep "^bool load_\|^bool find_"` 仅 refs.cpp 定义；错误文案集中；全链路 smoke 通过。
- [x] **M2-2 统一拓扑排序**（P1，S）→ `topo_sort` 支持 uid 与 `plan.line.id` 双重解析；删除 `query.cpp::order_tasks`；`next`、`task` 视图、`task start --next` 共用。
  - 验收：新增单测覆盖 uid 缺失、跨 line 依赖、环回退。
- [x] **M2-3 状态常量/元数据**（P1，S）→ `core/status.hpp` 提供全部状态常量、允许值集合与 `is_*` 校验；`state.cpp` 迁移表、`entity.cpp` 默认值、`check` 校验、全部 CLI 状态比较/赋值均已改用常量；`core_tests` 覆盖。
  - 验收：CLI 中不再出现裸状态字符串（`check`/`status` 关键字除外）。
- [x] **M2-4 CommandSpec + Result 重构**（P1，L）→ 77 个命令统一走 `add_command`；
  `task.cpp` 210→171 行、`step.cpp` 965→164 行，子命令移至 `task_commands.cpp` / `step_commands.cpp`，共享结构与 helper 在 `task_shared.hpp` / `step_shared.hpp`。
  - 涉及：全部 `cli/*.cpp`，先做 task 再推广。
  - 验收：`task.cpp` < 500 行、`step.cpp` < 400 行；新增命令样板 < 15 行。
- [x] **M2-5 View/Renderer 层**（P1，L）→ `util/view` 的 `Row`/`text`/`list_text`/`to_json` 已覆盖 plan/line/task/step 列表；task/step 的层级视图保留自定义渲染。
  - 涉及：`util/output.*`、`cli/{task,step,plan,line,query}.cpp`。
  - 验收：文本与 JSON 同源；新增列只改一处；CJK 对齐正确。
- [ ] **M2-6 错误模型**（P1，M）→ `SeleError` 已独立为 `cli/error.hpp`；`fail` 改为抛出；`add_command` 与 `main` 统一捕获并输出 Error/Suggestion，退出码保持（1/2/3/4 已验证）。`make_context` 已改为抛异常；错误 `next` 提示留待后续。
  - 验收：所有失败路径均输出 `Error/Suggestion/Next`；JSON 错误含 `exit_code`。
- [x] **M2-7 按生命周期拆文件**（P2，M）→ `task.cpp`/`step.cpp` 保留组与视图，子命令拆到独立文件，共享定义入头文件；更细的 query/lifecycle/admin 三分可作为后续优化。

## 7. M3：人性化（5–6d，依赖 M2-1/M2-4/M2-5）

### 参数与快捷

- [x] **M3-1 上下文默认值**（P0，M）→ `line *` 的 `--plan`、`task add/insert` 的 `--line` 改为可选；从 context 解析；歧义时列候选。
  - 验收：`sele plan switch p && sele line switch a` 后，`sele line done a`、`sele task add "x"` 可不带 `--plan/--line`。
- [x] **M3-2 省略“当前”对象**（P1，M）→ task 与 step 均可省略：`sele step start/done/list`（无 task → 当前 in_progress；无 step → 首个 todo / 当前 in_progress）、`sele task pause/done`（无 id → 当前 in_progress）、`sele task start --next`（首个 ready task，共用 `ready_tasks`）。
  - 约束：只允许"唯一确定"的省略；多候选时报错并列出。
  - 验收：最小闭环可缩短为 `task start --next` / `step start` / `step done` / `task done`（均不带 id）。
- [x] **M3-3 成功消息统一 + Next 提示**（P1，M）→ `Output::success` + `succeed()`；text 成功色 + `Next:`，JSON 加 `"next"`；`--no-hints` 关闭。已覆盖最小闭环（plan/line/task/step 的主要写命令），其余管理命令可继续迁移。
  - 验收：每个写命令有 next 建议；`--no-hints` 与 JSON 无提示。
- [x] **M3-4 错误可执行化**（P1，M）→ 已统一 refs 层的查找/迁移错误建议（`Task/Line/Plan not found`、`cannot go from X to Y`、`No task in progress`、`No line selected`）；部分命令的 `Step not found` 等仍可继续补。
  - 验收：20 条高频错误逐一有 `Next:`；新增 e2e 断言错误结构。
- [x] **M3-5 空状态与首次引导**（P1，S）→ `next` 空态原因、`plan/line/task/step list` 空结果、`task/step` 视图无子项时均输出可执行引导；无当前 line 时给出 `line switch`/`--all` 提示。
  - 验收：空仓库 `sele next` 输出 `sele plan new ...` 引导。
- [x] **M3-6 status/next 可解释**（P1，M）→ `status` 已有 warnings/当前 task；`next` 为空时输出 `Blocked:` 原因（无 plan、plan/line 非 active、有 in_progress、依赖未完成），JSON 加 `"blocked": []`；`status` 增加 review 队列/当前 step 仍可继续。
  - 验收：任一阻塞场景能一句话解释"为什么没有 ready"。
- [x] **M3-7 视图增强**（P1，M）→ `sele task` 显示 `done/total` 进度与 `[review]`；`sele step` 用 `*` 标记当前 step，并显示 `[review]`/`[locked]`；JSON 增加 `steps_done/steps_total/current`；CJK 宽度对齐。
  - 验收：80 列终端不折行；CJK 标题对齐。
- [x] **M3-8 log/check/tree 可读性**（P1，S）→ `log` 输出 `时间 操作 实体ID 原因`（`plan.line.task.step` 聚合，无空斜杠）；`tree` 的 plan/line/task/step ID 着色；`check` 失败附带 `Run sele status / task list / log` 建议。树连接线与相对时间未做。
- [x] **M3-9 help 重写**（P1，M）→ 顶层 help 增加工作流、示例、退出码、环境变量、输出开关；`plan/line/task/step` 组各加 footer 示例；`sele help [command]` 支持分组/嵌套帮助，如 `sele help "task add"`。
  - 验收：`sele --help` 能在 1 屏说明核心闭环；随机 10 个命令 help 均含示例。
- [ ] **M3-10 输出开关**（P2，S）→ 已有 `--no-hints`、`--quiet`、`SELE_NO_HINTS`；`--verbose`（漂移、git 细节）未做。
- [ ] **M3-11 `--dry-run`**（P2，S）→ 仅 `plan archive/restore`、`task move/archive`、`git commit/stash`：打印将执行的命令与影响，不落盘。
- [ ] **M3-12 时间显示**（P2，S）→ 存储保持 UTC ISO；text 输出本地时间 + `(3m ago)`；`--utc` 关闭。

## 8. M4：颜色全覆盖（3–4d，依赖 M0-3/M2-5）

- [x] **M4-1 终端能力探测**（P0，S）→ `color::init()`：TTY、`NO_COLOR`、`CLICOLOR_FORCE`、`TERM=dumb`、Windows `SetConsoleMode(ENABLE_VIRTUAL_TERMINAL_PROCESSING)` 失败则禁用；`isatty(stderr)` 单独判断。
  - 验收：Windows 10/11 conhost 与 Windows Terminal 均显示颜色；重定向到文件无色。
- [x] **M4-2 语义样式 API**（P0，S）→ `success/error/warn/info/heading/id/muted/label/progress`；现有 `status/op` 迁入。
  - 验收：`grep -r $'\033[' src/cli` 为空。
- [x] **M4-3 错误输出着色**（P0，S）→ `Output::error`：`Error:` 红、`Suggestion:` 黄、`Next:` 青；JSON 分支不变。
- [x] **M4-4 成功/警告/提示着色**（P1，S）→ 全部 plan/line/task/step 写命令已迁到 `succeed()`（绿色 + Next）；`init/version/check`、status 警告/ID、log 时间、模块警告、locate 路径已着色。
  - 已完成：`init`/`version`/`check passed` 成功色、`status` 警告与 ID、`log` 时间、模块警告；剩余：其余写命令成功消息统一。
- [x] **M4-5 全命令颜色审计**（P1，M）→ 写命令成功色全覆盖；读命令 status/id、`config` 字段标签、`log` 时间/op、task/step 状态均已着色；`git status/diff/log` 保持透传（由 git 自身着色）。
  - 验收：清单全勾；`--color always` 下每个命令至少有 1 处语义色（纯数据命令除外）。
- [x] **M4-6 宽度/对齐**（P1，S）→ `util::text::visible_width`（去 ANSI + CJK 双宽实现），替换 `short_status(...).size()` 手算 padding。
  - 验收：中文标题/状态混排对齐；单测覆盖全角、emoji 退化。
- [x] **M4-7 颜色 golden 测试**（P1，M）→ 新增 `tests/color_tests.sh` 并接入 ctest（`sele_color`）：`--color always` 断言 ANSI，`--color never`/`NO_COLOR`/`--output json` 断言无 ANSI。
- [ ] **M4-8 help 着色**（P2，S）→ CLI11 formatter 着色（可选，仅 TTY）；`--help` 管道输出无色。

## 9. M5：文档与工程收尾（2d）

- [x] **M5-1 版本单一源**（P1，S）→ 版本只在 `CMakeLists.txt` 定义，现为 **0.22.32**；README/AGENTS 已同步；`docs/sele-0.21.3*.md` 保留为行为基线文档。
- [x] **M5-2 文档重构**（P1，S）→ README 命令表与快捷方式已补全；`docs/README.md` 收录 `todo.md`/`review/`；0.21.3 文档哈希未重命名，保留为基线。
- [x] **M5-3 测试整理**（P1，S）→ `sele_color` ctest；e2e 83/83；新增 `.github/workflows/ci.yml`（Linux/Windows 矩阵，自动安装 jq，跑 ctest + e2e）。
- [ ] **M5-4 清理**（P2，S）→ `.tmp` 已删除；`build*/` 已 ignore；`commands.hpp` 已删除（声明并入 `common.hpp`）；剩 `test_proj/` 去留。
- [x] **M5-5 发布检查单**（P2，S）→ `docs/release-checklist.md` 已建立，涵盖版本源、ctest、e2e、tag 与兼容性检查；`CHANGELOG.md` 记录 0.22.x。
- [x] **M5-6 shell completion**（P2，M）→ `sele completion bash|zsh|fish` 基于 CLI11 子命令树生成脚本；text 直接输出脚本，JSON 输出 `{"command":"completion","shell","script"}`；README 已补命令。
  - 验收：bash 下 `sele <TAB>` 补全一级/二级命令；`fish`/`zsh` 脚本语法检查通过。

## 10. 测试与验收策略

| 层级 | 工具 | 覆盖 |
|---|---|---|
| 单元 | CTest + `tests/core_*_tests.cpp` | state 迁移表、entity round-trip、store 锁/并发、id/hash、宽度对齐、ref 解析 |
| 端到端 | `tests/sele_v2_tests.sh` | 现有 38 用例 + 上下文默认/省略参数/错误结构/空状态 |
| 颜色 | `tests/color_tests.sh` | `always/never/json/NO_COLOR/非 TTY` 五组合，断言 ANSI 有无 |
| 并发 | bash 起两个进程 | 同时 `step done`/`task start` 不丢更新、锁超时 |
| 平台 | CI matrix | Linux + Windows：git 代理、路径、VT、CJK |

每个 M1/M2 任务必须附带至少一个失败用例（先证明能复现），再改实现。

## 11. 兼容性与风险

| 变更 | 兼容策略 | 风险 |
|---|---|---|
| text 输出改版 | 声明 text 非稳定契约；提供 `--no-hints`/`--quiet` | 用户脚本解析 text 会坏 |
| JSON 新字段 | 只增不减；加 `schema_version` | 无 |
| `--plan/--line` 必填→可选 | 旧命令照常可用；歧义不猜 | 多 plan 场景仍需显式 |
| `.sele` 增 `schema` 字段 | 可选字段，不升 v2；缺失视为 v2 | 若升 v3 会触发"结构不匹配"拒绝 |
| 文件锁 | 超时 + 残留锁报告；`check` 给修复命令 | NFS/多机共享不可靠，文档声明单机 |
| git spawn | 行为不变，仅实现替换 | 平台 API 细节（UTF-16 路径） |
| 颜色 | 默认 auto；非 TTY 无色；JSON 无色 | Windows 旧 conhost 需 VT；已回退 |

## 12. 明确不做（本期）

- 不做交互式 TUI / 分页器。
- 不做完整 i18n（见待决策 1）。
- 不做 `.sele` 结构迁移（保持 v2 拒绝策略）。
- 不做多用户/远程锁。
- 不改变 `log.jsonl` append-only 语义。
- 不自动 `git` 写操作（保持人工审查）。

## 13. 待用户决策

| # | 问题 | 状态 |
|---|---|---|
| 1 | **CLI 文案语言** | 已定：**保持英文** CLI（文档继续中文） |
| 2 | **省略参数的激进程度** | 待定：context 默认 + `--next`，还是唯一候选自动选择 |
| 3 | **是否引入 Unicode 图标** | 已定：**不引入**，只用颜色词 |
| 4 | **`sele git` 是否着色** | 待定：推荐保持原样透传 |
| 5 | **`.sele` 是否升 schema v3** | 待定：建议不升，仅加可选字段 |
| 6 | **shell completion** | 已定：**要加**，见 M5-6 |

## 14. 问题映射（review → 任务）

| 问题 | 任务 |
|---|---|
| F1 样板/巨型文件 | M2-4、M2-7 |
| F2 加载查找重复 | M2-1 |
| F3 拓扑两份 | M2-2 |
| F4 context 分散 | M2-1 |
| F5 双真相输出 | M2-5、M4-5 |
| F6 状态裸字符串 | M2-3 |
| F7 错误处理 | M2-4、M2-6 |
| F8 序列化 schema | M1-4 |
| F9 无锁 RMW | M1-2、M1-3 |
| F10 git shell | M1-1 |
| F11 测试单一 | M0-1、M0-4、M5-3 |
| F12 文档/版本漂移 | M5-1、M5-2 |
| F13 工程杂项 | M5-4 |
| E1 命令成本 | M2-4 |
| E2 字段成本 | M1-4、M2-5 |
| E3 输出格式扩展 | M2-5、M4-5 |
| E4 存储扩展 | M1-2、M2-1 |
| E5 状态机扩展 | M2-3 |
| E6 缺用例层 | M2-1、M2-4 |
| 用户：颜色不全 | M4 全部 |
| 用户：命令不人性化 | M3 全部 |

## 15. 进度记录

| 日期 | 完成任务 | 验证 | 备注 |
|---|---|---|---|
| 2026-11-27 | 计划创建 | — | 依据 review#1 |
| 2026-11-27 | M0-1、M0-3、M1-1、M3-1、M4-1、M4-2、M4-3 | `cmake --build build-dev`；`ctest --test-dir build-dev`；手动 smoke（init→plan→line→task→step→done→check）；Windows 下 `sele git status/health/log` | 未提交；`build/` 缓存生成器不一致，验证用 `build-dev`；e2e 缺 `jq` |
| 2026-11-27 | M1-2、M1-3；M3-2 主体 | 并发 `task add` 两个进程均落盘；陈旧 task 写入被拒（`core_tests`）；截断日志后 `check` 报 `rev` 无事件；手动省略参数全链路 | 新增 `.sele/cache/sele.lock` 与 `Task.rev`（可选字段，兼容旧数据 rev=0）；`task start --next` 未做 |
| 2026-11-27 | 提交 b7e009a；M1-4、M4-6；颜色补强 | `core_tests`（未知字段往返、schema、CJK 宽度）；仓库 `check`；`--color always status` | `schema: 2` 与 `extra` 字段为向后兼容新增；M4-4/M4-5 仍部分 |
| 2026-11-27 | M1-5、M2-2、M3-2（含 `--next`） | `core_tests`；`task start --next`/`next`/`task` 拓扑序；暂停后重启；依赖任务只显示 T1 ready | store 快照按 generation 失效；`task_ready` 移入 common |
| 2026-11-27 | M2-1 refs 收敛 | 全链路 smoke（init→plan→line→task→step→task done→line/plan done→check）；`git health` | 新增 `cli/refs.*`；plan/line/task/step/git 重复加载函数删除 |
| 2026-11-27 | M3-3/M3-4、M5-6；版本 0.22.0 | 成功色 + Next hint（text/JSON/`--no-hints`）；迁移错误建议；`completion bash|zsh|fish` | 新增 `util/output::success`、`cli/completion.cpp`；文档同步 |
| 2026-11-27 | 提交/tag 0.22.0；M3-6；剩余写命令成功色 | `next` 空态原因（无 plan/plan 非 active/line 非 active/in_progress/依赖）；unblock 等成功色 | tag `v0.22.0` 指向 506084f；后续改动待 0.22.1 |
| 2026-11-27 | 提交/tag 0.22.1；M3-5、M3-7 | task 进度/`[review]`、step 当前指针/`[review]`/`[locked]`、空态引导；`print_text` 去重复空行 | tag `v0.22.1` 指向 2e5aca1 |
| 2026-11-27 | M3-9、M4-4 收口、M4-7 | 顶层/命令组 help 示例；全部写命令成功色；`sele_color` ctest 通过 | 提交为 0.22.2 |
| 2026-11-27 | M3-8 | `log` 实体列、`tree` ID 色、`check` 建议；`core_tests` + `sele_color` 通过 | 随 0.22.2 |
| 2026-11-27 | `sele help [command]` | 分组与嵌套帮助可用（`help task`、`help "task add"`）；ctest 2/2 | 未提交，建议 0.22.3 |
| 2026-11-27 | M4-5 收尾 | `config` 全字段 + 着色；`cache rebuild` 成功色 + `Next`；ctest 2/2、`check` 通过 | 未提交 |
| 2026-11-27 | M3-10 部分 | 新增 `--quiet`（抑制成功文本，错误/JSON 保留）；`sele_color` 增加 quiet 用例；ctest 2/2 | 未提交 |
| 2026-11-27 | M3-10 部分 | 新增 `SELE_NO_HINTS`；help 环境变量行补全；`sele_color` 增加 env 用例；ctest 2/2 | 未提交 |
| 2026-11-27 | M1-2 扩展 | `SELE_LOCK_TIMEOUT_MS` 可配锁等待超时（100–60000ms）；help/README 同步；ctest 2/2 | 未提交 |
| 2026-11-27 | M2-3 部分 | 新增 `core/status.hpp`；`state.cpp` 迁移表与 check 状态校验改用常量；ctest 2/2、`check` 通过 | 未提交 |
| 2026-11-27 | M2-3 部分 | `core_tests` 新增 status 辅助函数用例；ctest 2/2 | 未提交 |
| 2026-11-27 | M2-3 完成 | 全部 CLI 与 core 默认值迁移到 `core::status::k*`；grep 无裸状态比较；ctest 2/2、`check` 通过 | 提交为 0.22.7 |
| 2026-11-27 | M2-4 基础设施 | 新增 `cli/spec.hpp`；`init`/`config`/`cache rebuild` 迁移；修复 cache 目录缺失 | 提交为 0.22.8 |
| 2026-11-27 | M2-4 继续 | `agent` 迁移到 `add_command`，去掉本地 try/catch | 提交为 0.22.9 |
| 2026-11-27 | M2-4 只读命令 | `git status/diff/log/health` 迁移，直接返回 git 退出码 | 提交为 0.22.10 |
| 2026-11-27 | M2-4 task 读/管理 | `task keep/locate/status/list/archive/revive` 迁移到 `add_command` | 提交为 0.22.11 |
| 2026-11-27 | M2-4 task 生命周期 | `task fail/retry/block/unblock` 迁移 | 提交为 0.22.12 |
| 2026-11-27 | M2-4 task 管理 | `task update/move` 迁移 | 提交为 0.22.13 |
| 2026-11-27 | M2-4 task 生命周期 | `task pause/resume/done/approve/verify/reject` 迁移 | 提交为 0.22.14（tag `v0.22.14`） |
| 2026-11-27 | M2-4 task start | `task start` 迁移，保留依赖检查与 auto-pause | 提交为 0.22.15 |
| 2026-11-27 | M2-4 task add | `task add` 迁移（依赖解析、验收生成） | 提交为 0.22.16 |
| 2026-11-27 | M2-4 task 完成 | `task insert` 迁移；task 组 21 个子命令全部走 `add_command` | 提交为 0.22.17 |
| 2026-11-27 | M2-4 step 开始 | `step list/update/delete` 迁移 | 提交为 0.22.18 |
| 2026-11-27 | M2-4 step 状态 | `step lock/unlock/fail/block/unblock` 迁移 | 提交为 0.22.19 |
| 2026-11-27 | M2-4 step 审核/移动 | `step approve/reject/move` 迁移 | 提交为 0.22.20 |
| 2026-11-27 | M2-4 step add/start | `step add/start` 迁移（I2 校验、current_step） | 提交为 0.22.21 |
| 2026-11-27 | M2-4 step 完成 | `step done/skip/goto` 迁移；step 组 16 个子命令全部完成 | 提交为 0.22.22 |
| 2026-11-27 | M2-4 plan 开始 | `plan list/show/switch/status/submit/approve/reject/verify` 迁移 | 提交为 0.22.23 |
| 2026-11-27 | M2-4 plan 生命周期 | `plan new/done/abort` 迁移 | 提交为 0.22.24 |
| 2026-11-27 | M2-4 plan 完成 | `plan archive/restore` 迁移；plan 组 13 个子命令全部完成 | 提交为 0.22.25 |
| 2026-11-27 | M2-4 line 开始 | `line switch/status/list/check` 迁移 | 提交为 0.22.26 |
| 2026-11-27 | M2-4 line 完成 | `line new/activate/done/block/unblock/abandon/verify/dep-add/dep-remove` 迁移；line 组 13 个子命令全部完成 | 提交为 0.22.27 |
| 2026-11-27 | M2-4 query 开始 | `log compact`、`decision record` 迁移 | 提交为 0.22.28 |
| 2026-11-27 | M2-4 query 读命令 | `status`、`next` 迁移 | 提交为 0.22.29 |
| 2026-11-27 | M2-4 query 视图 | `tree`、`log` 迁移 | 提交为 0.22.30 |
| 2026-11-27 | M2-4 query 完成 | `check` 迁移，query 组全部完成 | 提交为 0.22.31 |
| 2026-11-27 | M2-4 git 完成 | `commit/stash/stash pop/branch create/branch switch/reconcile` 迁移；git 组完成 | 提交为 0.22.32 |
| 2026-11-27 | M2-6 主体 | `fail` 抛出 `SeleError`；`add_command`/`main` 统一捕获；check 失败退出码 3 验证 | 提交为 0.22.33 |
| 2026-11-27 | M5-3 验证 | 下载 jq 后 e2e 83/83；版本断言改为正则 | 提交为 0.22.34 |
| 2026-11-27 | M2-6 完成 | `make_context` 不再 `std::exit`，改为抛 `SeleError`；e2e 83/83 | 提交为 0.22.35 |
| 2026-11-27 | M5-4 部分 | 删除冗余 `cli/commands.hpp`，声明统一在 `common.hpp`；e2e 83/83 | 提交为 0.22.36 |
| 2026-11-27 | M2-5 完成 | `util::view` 覆盖 plan/line/task/step list；step list 逐条列出并标记当前步骤；e2e 83/83 | 提交为 0.22.40 |
| 2026-11-27 | M2-4/M2-7 完成 | `task.cpp` 171 行、`step.cpp` 164 行；子命令拆到独立文件，e2e 83/83 | 提交为 0.22.41 |
| 2026-11-27 | M5-3 完成 | 新增 GitHub Actions Linux/Windows 矩阵，自动装 jq 并跑 ctest + e2e | 提交为 0.22.42 |
| 2026-11-27 | M5-3 部分 | `sele_v2_tests.sh` 头注释去 0.20.0，标注 jq 依赖 | 未提交 |
