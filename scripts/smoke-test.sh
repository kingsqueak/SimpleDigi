#!/usr/bin/env bash
# Start a packaged SimpleDigi and see that it works: the window opens, it
# starts the engine that came with it, connects with the token and reads the
# modes and settings, then ends (the program's --smoke). With its own settings
# folder and port, so it never touches the real settings or a real radio.
# Usage: scripts/smoke-test.sh COMMAND [ARG...]
#   scripts/smoke-test.sh artifacts/mac/SimpleDigi.app/Contents/MacOS/SimpleDigi
#   scripts/smoke-test.sh xvfb-run -a simpledigi
set -uo pipefail
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
port=$((52800 + RANDOM % 900))
set -m   # the program in a process group of its own, so that all of it can be stopped
"$@" --smoke --config "$dir/engine.json" --port "$port" > "$dir/out.log" 2>&1 &
pid=$!
# The program gives up by itself after 40 s; this is for one that hangs.
( sleep 90; kill -9 -- "-$pid" ) > /dev/null 2>&1 &
guard=$!
wait "$pid"
code=$?
{ kill "$guard"; wait "$guard"; } > /dev/null 2>&1
cat "$dir/out.log"
if [ "$code" -ne 0 ] || ! grep -q '^smoke: ok' "$dir/out.log"; then
  echo "smoke test failed (exit code $code, or no \"smoke: ok\" line); the engine's log:" >&2
  cat "$dir/engine.log" 2>/dev/null >&2
  exit 1
fi
echo "smoke test passed"
