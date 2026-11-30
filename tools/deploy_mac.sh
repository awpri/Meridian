#!/bin/bash
# Copies built Meridian plugins into the shared MediaCore folder for in-host QA.
# Usage: tools/deploy_mac.sh   (prompts for sudo)
set -euo pipefail

DEST="/Library/Application Support/Adobe/Common/Plug-ins/7.0/MediaCore/Meridian"
BUILD_DIR="$(cd "$(dirname "$0")/.." && pwd)/build/plugins"

if ! ls "${BUILD_DIR}"/*.plugin >/dev/null 2>&1; then
    echo "No plugins found in ${BUILD_DIR} — build first (cmake --build build)." >&2
    exit 1
fi

echo "Deploying $(ls -d "${BUILD_DIR}"/*.plugin | wc -l | tr -d ' ') plugin(s) to:"
echo "  ${DEST}"
echo "(requires sudo)"
sudo mkdir -p "${DEST}"
sudo rsync -a --delete "${BUILD_DIR}"/ "${DEST}"/
echo "Done. Restart After Effects; effects appear under the 'Meridian …' categories."
