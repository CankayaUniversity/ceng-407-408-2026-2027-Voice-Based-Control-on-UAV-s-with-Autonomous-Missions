#!/usr/bin/env bash
# macOS Finder-clickable launcher for the QGroundControl Whisper STT Model Installer.
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd -P)"
exec "${SCRIPT_DIR}/install_stt_models.sh" "$@"
