# Release checklist

Use this for every `0.22.x` (or later) release.

## Before tagging

- [ ] `CMakeLists.txt` `project(sele VERSION ...)` is the only version source.
- [ ] `README.md`, `AGENTS.md` mention the same version.
- [ ] `CHANGELOG.md` has an entry for the release.
- [ ] `docs/todo.md` progress line and version sequence are current.

## Verification

```bash
cmake -B build-dev -S . -G Ninja \
  -DFETCHCONTENT_FULLY_DISCONNECTED=ON \
  -DFETCHCONTENT_SOURCE_DIR_CLI11=".../build/_deps/cli11-src" \
  -DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=".../build/_deps/nlohmann_json-src"
cmake --build build-dev
ctest --test-dir build-dev --output-on-failure
sele check
PATH="$PWD/build-dev:$PATH" bash tests/sele_v2_tests.sh "$PWD/build-dev/build/sele.exe"
```

- [ ] `ctest` green (`core_tests`, `sele_color`).
- [ ] End-to-end suite green (requires `jq`; Windows users can drop
      `jq-windows-amd64.exe` into `build-dev/jq.exe`).
- [ ] `sele --help` footer shows current exit codes and environment variables.

## Tagging and publishing

- [ ] Commit message follows `feat: <version> <topic>` or `refactor: ...`.
- [ ] `git tag v<version>` (lightweight, matching existing tags).
- [ ] Confirm the tag points at the release commit:
      `git rev-parse v<version>` equals `git rev-parse HEAD`.
- [ ] Do **not** rewrite `.sele/` or rewrite published tags.

## Compatibility checks

- [ ] Exit codes unchanged: 0/1/2/3/4.
- [ ] JSON fields only added, never renamed/removed.
- [ ] `.sele` v2 structure unchanged; older structures still rejected.
- [ ] Agent git policy unchanged: reads allowed, writes require approval.
