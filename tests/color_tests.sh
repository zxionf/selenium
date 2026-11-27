#!/usr/bin/env bash
# Color contract tests: ANSI only in text mode when enabled, never in JSON.
set -uo pipefail

BIN=${1:-build/build/sele}
if [ ! -x "$BIN" ]; then
    echo "sele binary not found: $BIN" >&2
    exit 1
fi
BIN=$(cd "$(dirname "$BIN")" && pwd)/$(basename "$BIN")

PASS=0
FAIL=0
ESC=$'\033'

pass() { PASS=$((PASS + 1)); printf 'PASS: %s\n' "$1"; }
fail() { FAIL=$((FAIL + 1)); printf 'FAIL: %s\n' "$1"; }

ROOT=$(mktemp -d)
cleanup() { rm -rf "$ROOT"; }
trap cleanup EXIT

"$BIN" init --root "$ROOT" >/dev/null

expect_esc() {
    local name=$1
    shift
    local out
    out=$("$@" 2>&1 || true)
    if [[ "$out" == *"$ESC"* ]]; then pass "$name"; else fail "$name"; fi
}

expect_no_esc() {
    local name=$1
    shift
    local out
    out=$("$@" 2>&1 || true)
    if [[ "$out" == *"$ESC"* ]]; then fail "$name"; else pass "$name"; fi
}

expect_empty() {
    local name=$1
    shift
    local out
    out=$("$@" 2>&1 || true)
    if [[ -z "$out" ]]; then pass "$name"; else fail "$name"; fi
}

expect_no_hint() {
    local name=$1
    shift
    local out
    out=$("$@" 2>&1 || true)
    if [[ "$out" == *"Next:"* ]]; then fail "$name"; else pass "$name"; fi
}

expect_esc "error text --color always" \
    "$BIN" task status T9 --root "$ROOT" --color always
expect_no_esc "error text --color never" \
    "$BIN" task status T9 --root "$ROOT" --color never
expect_no_esc "error json --color always" \
    "$BIN" task status T9 --root "$ROOT" --color always --output json
expect_no_esc "error text NO_COLOR" \
    env NO_COLOR=1 "$BIN" task status T9 --root "$ROOT"

expect_esc "success text --color always" \
    "$BIN" plan new color-a --root "$ROOT" --goal g --acceptance a --lines l --color always
expect_no_esc "success text --color never" \
    "$BIN" plan new color-b --root "$ROOT" --goal g --acceptance a --lines l --color never
expect_no_esc "success json --color always" \
    "$BIN" plan new color-c --root "$ROOT" --goal g --acceptance a --lines l --color always --output json
expect_empty "success text --quiet" \
    "$BIN" plan new color-d --root "$ROOT" --goal g --acceptance a --lines l --quiet
expect_no_hint "success text SELE_NO_HINTS" \
    env SELE_NO_HINTS=1 "$BIN" plan new color-e --root "$ROOT" --goal g --acceptance a --lines l

echo
echo "Passed: $PASS  Failed: $FAIL"
[ "$FAIL" -eq 0 ]
