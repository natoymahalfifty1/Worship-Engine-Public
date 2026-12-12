#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
AUDIO_CORE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_ROOT="${1:-${AUDIO_CORE_DIR}/build-apple}"

echo "[InPraiseCore] Building Apple XCFramework in: ${BUILD_ROOT}"
rm -rf "${BUILD_ROOT}"
mkdir -p "${BUILD_ROOT}"

# 1. macOS (arm64 + x86_64 universal static library for host Swift/ObjC++ linking)
cmake -S "${AUDIO_CORE_DIR}" -B "${BUILD_ROOT}/macos" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="13.0"
cmake --build "${BUILD_ROOT}/macos" --target inpraise_audio_core

# 2. iOS Simulator (arm64)
cmake -S "${AUDIO_CORE_DIR}" -B "${BUILD_ROOT}/ios-simulator" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphonesimulator \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="16.0"
cmake --build "${BUILD_ROOT}/ios-simulator" --target inpraise_audio_core

# 3. iOS Device (arm64) — static library compile does not require code signing
cmake -S "${AUDIO_CORE_DIR}" -B "${BUILD_ROOT}/ios-device" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphoneos \
  -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_OSX_DEPLOYMENT_TARGET="16.0"
cmake --build "${BUILD_ROOT}/ios-device" --target inpraise_audio_core

# 4. Package into InPraiseCore.xcframework referencing audio-core/include directly (zero header duplication)
xcodebuild -create-xcframework \
  -library "${BUILD_ROOT}/macos/libinpraise_audio_core.a" -headers "${AUDIO_CORE_DIR}/include" \
  -library "${BUILD_ROOT}/ios-simulator/libinpraise_audio_core.a" -headers "${AUDIO_CORE_DIR}/include" \
  -library "${BUILD_ROOT}/ios-device/libinpraise_audio_core.a" -headers "${AUDIO_CORE_DIR}/include" \
  -output "${BUILD_ROOT}/InPraiseCore.xcframework"

echo "[InPraiseCore] Created XCFramework: ${BUILD_ROOT}/InPraiseCore.xcframework"
