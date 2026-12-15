# TASK 011-C M3-3A4 — Regression Tests, RT-Safety Audit, and Hosted macOS CI

**Status:** `IMPLEMENTATION IN PROGRESS / HOSTED CI PENDING`  
**Canonical Repository:** `natoymahalfifty1/Worship-Engine-Public`  
**Working Branch:** `feat/m3-3a4-regression-safety-ci`  
**Base Checkpoint:** `59f318e28dc703327dafbee4b5fb015e2026dc0a` (M3-3A3 owner-accepted feature checkpoint)  
**Canonical main at task start:** `8c58280a97ebb38e4b33eee66c92405cb6d8988a`  
**Owner Authorization:** Explicitly granted 2026-12-15.

## 1. Scope

M3-3A4 closes the three non-blocking M3-3A3 test-quality follow-ups and performs regression / real-time safety validation across M3-3A1 through M3-3A3.

Boundaries:
- No merge to `main`.
- No M3-3B or M3-3C work.
- No C++ or C ABI changes.
- No changes to the render callback body.
- Simulator SDK compilation is not physical iPad validation.

## 2. Implementation Changes

### 2.1 Dedicated maintenance-queue assertion
- Added internal test-only `isOnMaintenanceQueueForTest` accessor backed by the existing queue-specific identity marker.
- Extended `MaintenanceFakeCABI` with a queue-check closure.
- `testPeriodicMaintenanceCollectsAndEvictsOnMaintenanceQueue` now asserts that the fake C ABI collection call executes on the dedicated maintenance queue.

### 2.2 Dispatch interval conversion assertions
Added direct `DispatchTimeInterval` assertions for:
- 0.1 seconds → `.nanoseconds(100_000_000)`
- 1.5 seconds → `.milliseconds(1_500)`
- a finite positive sub-nanosecond input → `.nanoseconds(1)`
- 1,000,000,000 seconds → capped `.seconds(1_000_000_000)`

### 2.3 Periodic timer teardown race
- Replaced the manual-cycle-only blocking teardown test with `testTeardownWaitsForPeriodicTimerCollectionAndEvictionCycle`.
- The test starts the real periodic timer, blocks its first collection call, begins teardown concurrently, and verifies destruction remains blocked through both collection and eviction.
- It also verifies new maintenance admission is rejected after teardown starts and destruction occurs exactly once after the timer worker releases its lifetime lease.

### 2.4 Production boundary
- The only production-source addition is an internal test-only queue identity accessor.
- The render callback body is unchanged.
- No C++ files, C ABI declarations, or workflow files were changed in this implementation pass.

## 3. Current Verification State

- GitHub branch created from the accepted M3-3A3 checkpoint.
- Source and regression-test updates committed to the working branch.
- Documentation checkpoint recorded in `PROGRESS_LEDGER.md` and `SESSION_HANDOFF.md`.
- Hosted macOS CI has not yet been run for the M3-3A4 head.
- Local macOS execution is not claimed.

## 4. Required CI Gate

The exact final M3-3A4 commit must pass all steps in `Domain Swift Tests`:
1. RT-Safety and Domain Boundary Static Checks (`python3 scripts/check_rt_safety.py`).
2. Swift build and tests (`swift test --verbose`).
3. iPadOS / iOS Simulator SDK compile check.

Record exact commit SHA, workflow run ID, and per-step result. A cancelled runner allocation with zero executed steps is neither a test failure nor a pass.

## 5. Acceptance Gate

M3-3A4 remains in progress until:
- All regression tests compile and pass.
- RT-safety / domain-boundary static checks pass.
- iPadOS / iOS Simulator SDK compile succeeds.
- Exact-head hosted macOS CI is completed successfully.
- A read-only source/test review confirms no render callback, C++ / C ABI, or ownership/teardown regression.

No physical iPad validation is claimed by this milestone. M3-3B and M3-3C remain separate, unauthorized milestones.
