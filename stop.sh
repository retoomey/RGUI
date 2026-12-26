#!/usr/bin/env bash
set -euo pipefail

pids=$(pgrep -f "[r]gui_server" || true)

if [[ -z "$pids" ]]; then
  echo "No running rgui_server found."
  exit 0
fi

echo "Stopping rgui_server (PIDs: $pids)..."
kill $pids 2>/dev/null || true

for _ in {1..10}; do
  if ! pgrep -f "[r]gui_server" >/dev/null 2>&1; then
    break
  fi
  sleep 0.5
done

remaining=$(pgrep -f "[r]gui_server" || true)
if [[ -n "$remaining" ]]; then
  echo "Still running (PIDs: $remaining); sending SIGKILL..."
  kill -9 $remaining 2>/dev/null || true
  sleep 0.5
fi

remaining=$(pgrep -f "[r]gui_server" || true)
if [[ -n "$remaining" ]]; then
  echo "Failed to stop rgui_server (PIDs: $remaining)." >&2
  exit 1
fi

echo "rgui_server stopped."
