#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
AUDIO_CORE_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_ROOT="${1:-${AUDIO_CORE_DIR}/build-apple}"
XCFRAMEWORK="${BUILD_ROOT}/InPraiseCore.xcframework"
CONSUMER_DIR="${AUDIO_CORE_DIR}/tests/apple_consumer"
OUT_DIR="${BUILD_ROOT}/consumer-smoke"
MODULEMAP="${AUDIO_CORE_DIR}/include/module.modulemap"

mkdir -p "${OUT_DIR}"

MACOS_LIB="$(find "${XCFRAMEWORK}" -path "*macos*" -name "libinpraise_audio_core.a" | head -n 1)"
IOS_SIM_LIB="$(find "${XCFRAMEWORK}" -path "*simulator*" -name "libinpraise_audio_core.a" | head -n 1)"
IOS_DEV_LIB="$(find "${XCFRAMEWORK}" -path "*/ios-arm64/*" -name "libinpraise_audio_core.a" | head -n 1)"
test -n "${MACOS_LIB}" && test -n "${IOS_SIM_LIB}" && test -n "${IOS_DEV_LIB}"

MACOS_LIB_DIR="$(dirname "${MACOS_LIB}")"
IOS_SIM_LIB_DIR="$(dirname "${IOS_SIM_LIB}")"
IOS_DEV_LIB_DIR="$(dirname "${IOS_DEV_LIB}")"

MACOS_SDK="$(xcrun --sdk macosx --show-sdk-path)"
IOS_SIM_SDK="$(xcrun --sdk iphonesimulator --show-sdk-path)"
IOS_DEV_SDK="$(xcrun --sdk iphoneos --show-sdk-path)"

echo "[SDK Diagnostics]"
echo "  macOS SDK:         ${MACOS_SDK}"
echo "  iOS Simulator SDK: ${IOS_SIM_SDK}"
echo "  iOS Device SDK:    ${IOS_DEV_SDK}"

test -d "${MACOS_SDK}" && test -d "${IOS_SIM_SDK}" && test -d "${IOS_DEV_SDK}"

echo "[1/4] Swift consumer compile + link + execute (macOS host)"
SDKROOT="${MACOS_SDK}" swiftc -parse-as-library \
  -sdk "${MACOS_SDK}" \
  -Xcc -isysroot -Xcc "${MACOS_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -Xcc "-fmodule-map-file=${MODULEMAP}" \
  "${CONSUMER_DIR}/SwiftConsumerSmoke.swift" \
  -L "${MACOS_LIB_DIR}" \
  -linpraise_audio_core \
  -lc++ \
  -o "${OUT_DIR}/swift_consumer_macos"
"${OUT_DIR}/swift_consumer_macos"

echo "[2/4] Swift consumer compile + link (target=arm64-apple-ios16.0-simulator, sdk=${IOS_SIM_SDK})"
SDKROOT="${IOS_SIM_SDK}" swiftc -parse-as-library \
  -target arm64-apple-ios16.0-simulator \
  -sdk "${IOS_SIM_SDK}" \
  -Xcc -isysroot -Xcc "${IOS_SIM_SDK}" \
  -Xclang-linker -isysroot -Xclang-linker "${IOS_SIM_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -Xcc "-fmodule-map-file=${MODULEMAP}" \
  "${CONSUMER_DIR}/SwiftConsumerSmoke.swift" \
  -L "${IOS_SIM_LIB_DIR}" \
  -linpraise_audio_core \
  -lc++ \
  -o "${OUT_DIR}/swift_consumer_ios_sim"

echo "[3/4] Swift consumer compile + link (target=arm64-apple-ios16.0, sdk=${IOS_DEV_SDK})"
SDKROOT="${IOS_DEV_SDK}" swiftc -parse-as-library \
  -target arm64-apple-ios16.0 \
  -sdk "${IOS_DEV_SDK}" \
  -Xcc -isysroot -Xcc "${IOS_DEV_SDK}" \
  -Xclang-linker -isysroot -Xclang-linker "${IOS_DEV_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -Xcc "-fmodule-map-file=${MODULEMAP}" \
  "${CONSUMER_DIR}/SwiftConsumerSmoke.swift" \
  -L "${IOS_DEV_LIB_DIR}" \
  -linpraise_audio_core \
  -lc++ \
  -o "${OUT_DIR}/swift_consumer_ios_dev"

echo "[4/4] Objective-C++ consumer compile + link (macOS + iOS Simulator + iOS Device)"
SDKROOT="${MACOS_SDK}" clang++ -std=c++17 -x objective-c++ -fobjc-arc \
  -isysroot "${MACOS_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -framework Foundation \
  "${CONSUMER_DIR}/ObjCppConsumerSmoke.mm" \
  -L "${MACOS_LIB_DIR}" \
  -linpraise_audio_core \
  -o "${OUT_DIR}/objcpp_consumer_macos"
"${OUT_DIR}/objcpp_consumer_macos"

SDKROOT="${IOS_SIM_SDK}" clang++ -std=c++17 -x objective-c++ -fobjc-arc \
  -target arm64-apple-ios16.0-simulator \
  -isysroot "${IOS_SIM_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -framework Foundation \
  "${CONSUMER_DIR}/ObjCppConsumerSmoke.mm" \
  -L "${IOS_SIM_LIB_DIR}" \
  -linpraise_audio_core \
  -o "${OUT_DIR}/objcpp_consumer_ios_sim"

SDKROOT="${IOS_DEV_SDK}" clang++ -std=c++17 -x objective-c++ -fobjc-arc \
  -target arm64-apple-ios16.0 \
  -isysroot "${IOS_DEV_SDK}" \
  -I "${AUDIO_CORE_DIR}/include" \
  -framework Foundation \
  "${CONSUMER_DIR}/ObjCppConsumerSmoke.mm" \
  -L "${IOS_DEV_LIB_DIR}" \
  -linpraise_audio_core \
  -o "${OUT_DIR}/objcpp_consumer_ios_dev"

echo "Apple consumer smoke tests PASSED (macOS, iOS Simulator arm64, iOS Device arm64)."
