#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
if [[ ! -x build/macos-debug/vcpkg_installed/arm64-osx/tools/drogon/drogon_ctl ]]; then
  echo "Build the macos-debug preset with the Drogon ctl feature first." >&2
  exit 1
fi
MONEYMATE_JWT_SECRET=codegen-only-secret-0123456789abcdef ./build/macos-debug/moneymate_server --migrate-only
build/macos-debug/vcpkg_installed/arm64-osx/tools/drogon/drogon_ctl create model models -f
