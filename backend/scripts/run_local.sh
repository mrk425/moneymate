#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
if [[ -f .env ]]; then
  set -a
  # This file is local, Git ignored, and should contain shell-compatible KEY=value lines.
  source .env
  set +a
fi
exec ./build/macos-debug/moneymate_server
