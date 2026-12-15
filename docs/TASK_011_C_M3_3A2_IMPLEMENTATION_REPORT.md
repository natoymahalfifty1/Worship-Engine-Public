# TASK 011-C — M3-3A2 Asynchronous Background SF2 Loader Implementation Report

- **Date:** 2026-12-15
- **Repository:** `natoymahalfifty1/Worship-Engine-Public`
- **Branch:** `main`
- **Starting HEAD:** `d95850d75dad2933af268249ee29d7643f2d4eb7` (M3-3A1 source/test checkpoint `54a37398d545c3841224ec6a04bff406a56b465c`)
- **Source/Test Commit:** `351f46ea38fdaf37e93c568a97c4a0f545ba3545`
- **Remediation:** Added shared `StopState` (`.notStopped → .stopping → .stopped`) and `CoreHandleOwner.performBeginStopOnce(fromTeardown:)` so public `beginStop()` and teardown `runDestroy()` share one exactly-once `cabi.beginStop(handle)` transition without holding `stateLock` across C ABI or waiting. Added `testBeginStopIsExactlyOnceAcrossPublicAndTeardownPaths` (public→teardown, teardown-only, concurrent public `beginStop()`, and teardown racing with blocked public `beginStop()`).
- **Status:** **`COMPLETE / CI-VERIFIED`** — hosted macOS `Domain Swift Tests` Run [`49486051278`](https://github.com/natoymahalfifty1/Worship-Engine-Public/actions/runs/49486051278) (`swift-domain-tests-macos`, job `152340922990`, runner `GitHub Actions 1000000432`) on exact remediated commit **`9b2732922298816c9f08409dffc38f7e19e52e72`** **`completed / success`** across all substantive steps (RT-Safety & Domain Boundary Static Checks, SwiftPM build & tests, iPadOS/iOS Simulator SDK build). *(Prior M3-3A2 baseline `351f46ea` passed Run `49482862242`.)*
- **Note:** Raw stdout logs (individual test totals / warnings) require authenticated GitHub UI access (`403 Forbidden` unauthenticated). No local Swift/Xcode/Python toolchain was executed on Windows.
- **Scope:** M3-3A2 only. C++ C ABI unchanged. No private repository accessed.

---

## 1. Exact Files Changed

1. `domain/InPraiseDomain/Sources/InPraisePlatformAdapters/CoreAudioCoreBridge.swift`
2. `domain/InPraiseDomain/Tests/InPraisePlatformAdaptersTests/CoreAudioCoreBridgeTests.swift`
3. `docs/TASK_011_C_M3_3A2_IMPLEMENTATION_REPORT.md`
4. `docs/PROGRESS_LEDGER.md`
5. `docs/SESSION_HANDOFF.md`

---

## 2. Architecture & Lifecycle Invariants

- **`CoreHandleOwner` (internal ownership box):** Owns `cabi`, `handle`, `stateLock` (`NSCondition`), `producerQueue` (keyed), `sf2LoaderQueue` (keyed), `lifecycleState`, `destroyStarted`, `activeControlReads`, `activeLoaderWorkers`, `activeCompletions`, per-slot `latestGeneration[16]`, `desiredAssignment[16]`, `confirmedAssignment[16]`, and `pendingRequests`. Captured **strongly** by queued `sf2LoaderQueue` workers and async off-queue teardown so physical worker accounting can never be lost on bridge deallocation.
- **Checked generations:** `guard owner.latestGeneration[slot] < UInt64.max` rejects wraparound with `.rejectedGenerationExhausted`.
- **Two distinct per-slot records:**
  - `desired`: latest accepted user intent (`nil` = clear).
  - `confirmed`: last C ABI-confirmed state; **never erased or overwritten by failed loads**.
- **Exactly-once completion linearization:** `claimCompletionLocked` flips `completionClaimed = true`, removes the closure from `pendingRequests` (preventing retain cycles), fixes immutable `(disposition, coreOutcome)`, and increments `activeCompletions` strictly before releasing `stateLock`.
- **Three orthogonal counters:**
  - `activeLoaderWorkers`: decremented **only** in the worker closure's outer `defer` (never on logical cancel/supersession).
  - `activeControlReads`: tracks all in-flight control-plane C ABI calls.
  - `activeCompletions`: tracks executing completion closures outside `stateLock`.
- **Unified `requestTeardown()`:** Immediately closes admission (`.tearingDown`), detects unsafe wait contexts (`sf2LoaderQueueKey`, `producerQueueKey`, or thread-local `completionDepthKey`), delegates `runDestroy()` off-queue when waiting would self-deadlock, elects **exactly one** destroyer (`destroyStarted: false → true`), waits for all 3 counters `== 0`, calls teardown-owned `beginStop()`, waits for C++ `activeCallbacks == 0`, drains `producerQueue.sync {}`, calls `cabi.destroy(handle)` **exactly once**, publishes `.destroyed`, and broadcasts.
- **RT callback contract preserved:** `CoreAudioCoreBridge` keeps immutable `private let cabi` and `private let handle` directly on `self`, so `renderCallback(...)` incurs zero owner indirection, zero locks, zero queues, zero allocations, and zero Swift ARC traffic.

---

## 3. Complete `cabi.*(handle)` Classification

- **Constructor-only (1):** `init?` (`create`).
- **RT callback, lock-free (3):** `renderCallback` (`enterCallback`, `render`, `leaveCallback`).
- **Teardown-only (3):** `CoreHandleOwner.runDestroy` (`beginStop`, `activeCallbacks`, `destroy`).
- **`stateLock`-held (1):** `beginSession`.
- **Control-read guarded (14):** `atomicsLockFree`, `prepare`, public `beginStop`, `activeCallbackCount`, `popDispatchedMidi`, `resetMetrics`, `metrics`, `tryReadAppliedPatchEpoch`, `tryGetPatchSnapshot`, `loadSlotSf2ControlPlane`, `clearSlotInstrument`, `collectRetiredInstrument`, `evictUnusedSamples`, `tryGetSf2Metrics`.
- **Producer-queue serialized, enqueued inside `stateLock` (7):** `sendBatch`, `sendArpCommand`, `submitPatchUpdate`, `setChannelMix`, `setBusMix`, `setSoloSlots`, `setTranspose`.
- **Loader-queue serialized + control-read guarded (2):** `submitSlotSf2Load`, `submitSlotSf2Clear`.
- **Unprotected handle accesses:** **`0`**.

---

## 4. Tests Added (`CoreAudioCoreBridgeAsyncSf2Tests`)

1. `testAsyncLoadRunsOffCallerThreadAndFailurePreservesConfirmed`
2. `testQueuedCancellationAndSupersessionSkipCAbi`
3. `testInFlightCancelAndClearOrderingPreservesWorkerCount`
4. `testGenerationOverflowRejectsWithoutWraparound`
5. `testTeardownWaitsForActiveCompletionAndRejectsAllPostTeardownOps`
6. `testTeardownFromLoaderQueueProducerQueueAndCompletionDoesNotDeadlock`

All tests use deterministic `DispatchSemaphore` handshakes with `defer` cleanup. Existing M3-3A1 and TASK 012 tests are retained unchanged.

---

## 5. Validation & Remaining Limits

- **`git diff --check`:** verified locally prior to commit.
- **Local Windows limitations:** `swift`, `py -3`, and Xcode iOS Simulator SDK are not installed on this Windows host; full validation runs via GitHub Actions `Domain Swift Tests` on `Worship-Engine-Public/main`.
- **Out of scope:** M3-3A3 (periodic retirement pump), M3-3B (`AVAudioSession` lifecycle), M3-3C / Gate `G-01` (physical iPad ARM64 validation), and `CoreMIDIEventOutput.swift:111` warning cleanup.
