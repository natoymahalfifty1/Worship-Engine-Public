# TASK 011-C M3-3A4 — Regression Tests, RT-Safety Audit, and Hosted macOS CI

**Status:** `IMPLEMENTATION COMPLETE / HOSTED CI-VERIFIED / INDEPENDENT REVIEW CONDITIONAL PASS / OWNER-ACCEPTED`  
**Tested implementation/workflow commit:** `9525994217f97df730e40bcf32285c238cdb9221`  
**Branch HEAD before this owner-acceptance documentation update:** `9c3ad1510b70087b5788aa80a73e197e0ec37f79`  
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
- No C++ files or C ABI declarations were changed. The workflow runner was subsequently changed from `macos-latest` to `macos-15-intel` in commit `9525994217f97df730e40bcf32285c238cdb9221`, which is the exact commit tested by Run #13.

## 3. Current Verification State

- GitHub branch created from the accepted M3-3A3 checkpoint.
- Source and regression-test updates committed to the working branch.
- Documentation checkpoint recorded in `PROGRESS_LEDGER.md` and `SESSION_HANDOFF.md`.
- Exact-head hosted macOS CI: PASS — [Domain Swift Tests Run #13 (49548415677)](https://github.com/natoymahalfifty1/Worship-Engine-Public/actions/runs/49548415677), commit `9525994217f97df730e40bcf32285c238cdb9221`, runner `macos-15-intel`.
- RT-Safety and Domain Boundary Static Checks: SUCCESS.
- Swift build and tests: SUCCESS.
- iPadOS / iOS Simulator SDK compile: SUCCESS.
- Earlier `macos-latest` attempts were cancelled before any steps executed due to runner allocation; they were not source/test failures.
- Local macOS execution is not claimed.

## 4. Required CI Gate

The exact final M3-3A4 commit passed all steps in `Domain Swift Tests`:
1. RT-Safety and Domain Boundary Static Checks (`python3 scripts/check_rt_safety.py`).
2. Swift build and tests (`swift test --verbose`).
3. iPadOS / iOS Simulator SDK compile check.

Record exact commit SHA, workflow run ID, and per-step result. A cancelled runner allocation with zero executed steps is neither a test failure nor a pass.

## 5. Independent Review and Owner Acceptance

- Independent audit decision: **CONDITIONAL PASS**. No blocking production/source defect was found.
- Verified unchanged render callback body; no C++ files or C ABI declarations changed; queue identity assertion checks the dedicated maintenance queue; interval conversion assertions cover nanoseconds, milliseconds, sub-nanosecond rounding, and the capped seconds boundary; periodic timer teardown test exercises collection and eviction while the worker retains its lifetime lease.
- Non-blocking finding **A4-01 — teardown-test synchronization**: `testTeardownWaitsForPeriodicTimerCollectionAndEvictionCycle` should wait for the `teardownObserverForTest` `.enteredTearingDown` event before asserting that maintenance admission is rejected. This removes a timing dependency between the asynchronous teardown request and the admission assertion. The finding concerns test determinism, not a demonstrated production lifecycle defect.
- **Formal owner acceptance:** On 2026-12-15, the owner stated: “I formally accept M3-3A4 with the non-blocking test-quality finding documented.” The owner accepted the milestone with A4-01 retained as a documented non-blocking follow-up.
- Acceptance does not authorize merge to `main`, remediation work, M3-3B, or M3-3C. Each remains subject to separate authorization.

No physical iPad validation is claimed by this milestone. M3-3B and M3-3C remain separate, unauthorized milestones.
