# Session Handoff — Worship-Engine

**Last updated:** 2026-12-15

## A. Canonical Project Location

- **Repository:** natoymahalfifty1/Worship-Engine-Public
- **Working branch:** main
- **Single source of truth:** This repository contains the authoritative current source, tests, CI configuration, task records, and progress documents.
- Do not create or use a parallel synchronized development repository. Do not switch the active work back and forth between repositories.

## B. Working Roles

- **ChatGPT:** technical planning, independent source review, audit, verification, and task gatekeeping.
- **Execution agent:** carries out only the specific authorized task and reports exact commands, changes, commits, and test results.
- **Owner:** approves scope, task progression, merges, and any release/distribution decision.

## C. Permanent Workflow Rules

1. Before each task, fetch the latest PROGRESS_LEDGER.md and SESSION_HANDOFF.md from this repository's main branch.
2. Keep this repository as the only active development target.
3. Update both continuity documents and the relevant task report in the same task's documentation work.
4. Do not claim CI verification from local results, static review, queued jobs, or cancelled runner allocations.
5. Record exact commit SHAs, workflow names, run URLs, and step conclusions.
6. Preserve existing public-safe source and documentation. Do not copy private analysis artifacts, binary captures, reverse-engineering evidence, credentials, or unreviewed third-party material into this repository.
7. Do not force-push, reset, clean, or delete untracked analysis/build data.
8. Do not begin a later milestone until its prerequisite gates and owner authorization are satisfied.

## D. Current Checkpoint

- Public main baseline before the M3-3A1 sync: 1b784ea89c569c539ff8978ce2ed2b7ef2431501.
- Audio Core C++17 Tests run 49445627298 completed successfully on that baseline.
- M3-3A1 reviewed Swift bridge implementation and tests are now included in this repository's main branch update.
- M3-3A1 status: **STATIC REVIEW PASS — EXACT-HEAD PUBLIC MACOS SWIFT CI PENDING**.
- The required Domain Swift workflow must execute the RT-safety script, swift test --verbose, and iOS Simulator SDK build on the exact updated commit.
- TASK 011-C M3-3A2, M3-3A3, M3-3B, and M3-3C remain NOT STARTED / NOT AUTHORIZED.

## E. M3-3A1 Scope Already Implemented

- Typed Swift mirror for SF2 error codes and runtime metrics.
- Validated SF2 load request with bounds checks before C ABI narrowing conversions.
- Control-plane bridge operations for slot load, slot clear, retired-resource collection, unused-sample eviction, and SF2 metrics.
- Explicit active / tearing-down / destroyed lifecycle states guarded by NSCondition.
- In-flight control calls drain before the C ABI handle is destroyed exactly once.
- Deterministic semaphore-driven concurrency test verifies concurrent teardown callers wait for completion.

## F. Immediate Next Action

1. Inspect the Domain Swift Tests run associated with the exact current main commit.
2. Verify the RT-safety check, all Swift tests, and iOS Simulator SDK compile independently from the run summary/logs.
3. If any step fails, diagnose only the failing step; do not start M3-3A2 as a workaround.
4. Update the progress ledger and this handoff with the exact result and run URL.

## G. New Session Instruction

When asked to resume, read this file and PROGRESS_LEDGER.md first, then inspect the exact current public main commit and its workflow runs. Do not ask the owner to repeat repository identity, constraints, or previously supplied task status.
