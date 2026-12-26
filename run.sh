#!/usr/bin/env bash
set -euo pipefail

LAUNCH_CMD=("../bin/rgui_server" "$@")
LOG_FILE="/tmp/rgui_server.log"

pids=$(pgrep -f "[r]gui_server" || true)

if [[ -n "$pids" ]]; then
  echo "Stopping existing rgui_server (PIDs: $pids)..."
  kill $pids 2>/dev/null || true

  for _ in {1..10}; do
    if ! pgrep -f "[r]gui_server" >/dev/null 2>&1; then
      break
    fi
    sleep 0.5
  done

  if pgrep -f "[r]gui_server" >/dev/null 2>&1; then
    echo "Still running; sending SIGKILL..."
    kill -9 $(pgrep -f "[r]gui_server") 2>/dev/null || true
    sleep 0.5
  fi
fi

echo "Starting rgui_server..."
nohup "${LAUNCH_CMD[@]}" >>"$LOG_FILE" 2>&1 &
sleep 1

new_pids=$(pgrep -f "[r]gui_server" || true)
if [[ -n "$new_pids" ]]; then
  echo "rgui_server running (PIDs: $new_pids). Logs: $LOG_FILE"
else
  echo "Failed to start rgui_server. Check $LOG_FILE" >&2
  exit 1
fi
