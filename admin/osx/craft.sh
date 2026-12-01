#!/bin/bash
# Lancia KDE Craft per ESCO Docs sul Mac con la stessa configurazione del workflow (.github/workflows/.craft.ps1),
# senza PowerShell. Esempi:
#   admin/osx/craft.sh --setup
#   admin/osx/craft.sh -c --set "buildNumber=5" escodocs/esco-docs-desktop
#   admin/osx/craft.sh -c --no-cache --package escodocs/esco-docs-desktop
# Variabili: CRAFT_PYTHON (Python 3.10 o successivo; predefinito quello di uv), CRAFT_TARGET (predefinito macos-clang-arm64).
set -euo pipefail

REPO=$(cd "$(dirname "$0")/../.." && pwd)
export GITHUB_WORKSPACE="$REPO"
export CRAFT_TARGET=${CRAFT_TARGET:-macos-clang-arm64}
export CRAFT_PACKAGE_SYMBOLS=false
export SIGN_PACKAGE=false
export SIGNING_KEY_FILE_PATH=
unset ANDROID_NDK
PYTHON=${CRAFT_PYTHON:-$("$HOME/.local/bin/uv" python find 3.12)}

exec "$PYTHON" "$HOME/craft/CraftMaster/CraftMaster/CraftMaster.py" \
    --config "$REPO/.craft.ini" \
    --config-override "$REPO/.github/workflows/craft_override.ini" \
    --target "$CRAFT_TARGET" \
    --variables "WORKSPACE=$HOME/craft" "$@"
