#!/bin/bash
# Installs the Core ML network of the depth engine's neural backend (docs/DEPTH_ENGINE.md, THIRD_PARTY_NOTICES.md).
#
#   Model   Depth Anything V2 Small, Apple's Core ML conversion (Apache-2.0), float16
#   Source  https://huggingface.co/apple/coreml-depth-anything-v2-small
#   File    DepthAnythingV2SmallF16.mlpackage  (~49.5 MB: weights/weight.bin 49,419,072 bytes + a 0.4 MB spec)
#   SHA-256 of Data/com.apple.CoreML/weights/weight.bin:
#           fa60d9b6a155734f59029ebb882fd54e549bfaee3539c1a9cbd2cbbab64a0fed
#
# What it does: downloads the three files of the package (or takes a package you already have), checks the weights' hash,
# compiles it with `xcrun coremlcompiler compile` (the .mlpackage -> a .mlmodelc the plug-ins load) and puts the result in the
# folder the plug-ins search after the one next to their bundles:
#           ~/Library/Application Support/Meridian/Models/DepthAnythingV2SmallF16.mlmodelc
# (or in the folder you name with --dest, e.g. the Models folder next to the .plugin bundles in After Effects' Plug-ins folder).
# The build does the compile step itself when it finds the package (cmake/DepthModel.cmake); this script is for a machine that
# only has the built plug-ins.
#
#   tools/fetch_depth_model.sh [--dest DIR] [--package DIR/DepthAnythingV2SmallF16.mlpackage]
#
# --package skips the download (an offline install from a package you already hold). Needs curl (download only), shasum and
# Xcode's coremlcompiler (export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer if `xcode-select -p` is the command
# line tools). Nothing is installed anywhere else, and no plug-in or project is touched.
set -euo pipefail

NAME="DepthAnythingV2SmallF16"
BASE="https://huggingface.co/apple/coreml-depth-anything-v2-small/resolve/main/${NAME}.mlpackage"
FILES=("Manifest.json" "Data/com.apple.CoreML/model.mlmodel" "Data/com.apple.CoreML/weights/weight.bin")
WEIGHT_SHA256="fa60d9b6a155734f59029ebb882fd54e549bfaee3539c1a9cbd2cbbab64a0fed"

dest="${HOME}/Library/Application Support/Meridian/Models"
package=""
while [ $# -gt 0 ]; do
    case "$1" in
        --dest) dest="$2"; shift 2 ;;
        --package) package="$2"; shift 2 ;;
        -h|--help) sed -n '2,22p' "$0"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

work="$(mktemp -d)"
trap 'rm -rf "${work:?}"' EXIT

if [ -z "${package}" ]; then
    package="${work}/${NAME}.mlpackage"
    for f in "${FILES[@]}"; do
        mkdir -p "${package}/$(dirname "${f}")"
        echo "downloading ${f}"
        curl -L --fail --retry 3 -o "${package}/${f}" "${BASE}/${f}"
    done
fi

weights="${package}/Data/com.apple.CoreML/weights/weight.bin"
[ -f "${weights}" ] || { echo "not a ${NAME}.mlpackage: ${weights} is missing" >&2; exit 1; }
got="$(shasum -a 256 "${weights}" | cut -d' ' -f1)"
if [ "${got}" != "${WEIGHT_SHA256}" ]; then
    echo "weight.bin SHA-256 mismatch: got ${got}, expected ${WEIGHT_SHA256}" >&2
    exit 1
fi
echo "weights verified (${WEIGHT_SHA256})"

xcrun coremlcompiler compile "${package}" "${work}" >/dev/null
mkdir -p "${dest}"
# Replace a previous install (the paths cannot be empty: the :? expansions stop the script instead).
rm -rf "${dest:?}/${NAME:?}.mlmodelc"
mv "${work:?}/${NAME}.mlmodelc" "${dest}/${NAME}.mlmodelc"
# The manifest the plug-ins verify before loading (aegl/src/depth_coreml.mm VerifyModel).
(cd "${dest}/${NAME}.mlmodelc" && find . -type f ! -name MeridianModel.sha256 | LC_ALL=C sort | xargs shasum -a 256 > MeridianModel.sha256)
echo "installed ${dest}/${NAME}.mlmodelc"
