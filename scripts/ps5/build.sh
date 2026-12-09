#!/usr/bin/env bash
# Build reVC as a PS5 payload (reVC.elf) with ps5-payload-sdk.
#   PS5_PAYLOAD_SDK  path to the SDK with the pacbrew libs (default ~/ps5-payload-sdk)
#   LLVM_CONFIG      llvm-config of LLVM 18 (default: Homebrew llvm@18)
set -euo pipefail
cd "$(dirname "$0")/../.."
export PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$HOME/ps5-payload-sdk}"
if [ -z "${LLVM_CONFIG:-}" ]; then
    for c in /opt/homebrew/opt/llvm@18/bin/llvm-config /usr/local/opt/llvm@18/bin/llvm-config "$(command -v llvm-config-18 || true)"; do
        [ -x "$c" ] && export LLVM_CONFIG="$c" && break
    done
fi
: "${LLVM_CONFIG:?set LLVM_CONFIG to the llvm-config of LLVM 18}"
BUILD_TYPE="${BUILD_TYPE:-Release}"
"$PS5_PAYLOAD_SDK/bin/prospero-cmake" -S . -B build-ps5 -G Ninja \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" -DCMAKE_VERBOSE_MAKEFILE=OFF "$@"
cmake --build build-ps5 -j"$(getconf _NPROCESSORS_ONLN)"
echo "Built: build-ps5/src/reVC.elf"
