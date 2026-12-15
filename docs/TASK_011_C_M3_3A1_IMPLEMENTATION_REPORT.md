# TASK 011-C — M3-3A1 Swift Bridge Contract & SF2 Loading API Integration

- **Date:** 2026-12-15
- **Repository:** natoymahalfifty1/Worship-Engine-Public
- **Branch:** main
- **Status:** **STATIC REVIEW PASS — EXACT-HEAD PUBLIC MACOS SWIFT CI PENDING**
- **Scope:** Swift platform-adapter bridge and its XCTest coverage. No C++ source or public C ABI changes are part of this milestone.

## 1. Files Synchronized

| File | Change |
|---|---|
| domain/InPraiseDomain/Sources/InPraisePlatformAdapters/CoreAudioCoreBridge.swift | Adds typed SF2 errors, metrics, load request validation, five control-plane protocol methods, bridge wrappers, in-flight read lifetime protection, deterministic lifecycle teardown, and the C ABI implementation. |
| domain/InPraiseDomain/Tests/InPraisePlatformAdaptersTests/CoreAudioCoreBridgeTests.swift | Adds an SF2 fake C ABI and contract coverage, including load validation, error mapping, control-plane behavior, and concurrent teardown safety. |

Existing public-only tests and public-sanitized model comments were retained. No other domain source file was overwritten.

## 2. C ABI to Swift Mapping

| C ABI operation | Swift adapter operation |
|---|---|
| wk_core_load_slot_sf2 | loadSlotSf2 |
| wk_core_clear_slot_instrument | clearSlotInstrument |
| wk_core_collect_retired | collectRetired |
| wk_core_evict_unused_samples | evictUnusedSamples |
| wk_core_get_sf2_metrics | getSf2Metrics |

The bridge maps C error codes to AudioCoreSf2Error, including invalid arguments/slots, missing files, invalid SF2, budget exhaustion, missing presets, full retirement queue, shutdown, clone failure, and post-teardown cancellation.

## 3. Input and Pointer Safety

- The load request validates slot index, non-empty UTF-8 path without embedded NUL, bank/preset bounds, voice-count range, and transpose range before narrowing values to the C ABI widths.
- The path is passed with withCString, so the pointer remains valid for the synchronous C ABI call.
- Control-plane operations are not called from the render callback and do not bypass the existing serial MIDI producer queue.

## 4. Lifecycle and Ownership

- CoreAudioCoreBridge uses an explicit active, tearingDown, and destroyed lifecycle state guarded by NSCondition.
- New control reads are rejected immediately after teardown admission closes.
- Teardown waits for all admitted control reads, drains active render callbacks and the serial producer queue, then destroys the C ABI handle exactly once.
- Concurrent teardown callers wait until the destroyed state is published; no caller returns early while another caller still owns destruction.

## 5. Tests and Review

The bridge test suite includes coverage for:
- C error-code mapping and unknown codes.
- SF2 request validation, including integer-width boundaries.
- All five SF2 control-plane operations and post-teardown rejection.
- A deterministic semaphore-driven race test with two concurrent teardown callers and an in-flight SF2 load, proving exactly-once destruction and that both callers return only after destruction completes.

The final reviewed source hashes recorded during review are:
- CoreAudioCoreBridge.swift: CC351BD1D48F8DEE4BADB9F4ED9B880F4EED1B48B34B54953CAE43A8D7368F9B
- CoreAudioCoreBridgeTests.swift: D08942A3BBBD2CC6CFFBA140E0AE81DB116055D87F111ACB70F6A3FFC361BA41

Static review passed. The exact-head public macOS Domain Swift workflow is the remaining validation gate; do not mark this milestone CI-verified until the RT-safety script, Swift tests, and iOS Simulator SDK build all pass on the same commit.
