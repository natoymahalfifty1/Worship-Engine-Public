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

## D. Current Verified Checkpoint

- **Previous docs checkpoint:** ffbfc69b49fb394858967a107c4f4b3cac55e305; the latest change records the source-tree reconciliation in the ledger and handoff.
- **M3-3A1 source/test commit:** 54a37398d545c3841224ec6a04bff406a56b465c.
- **CI workflow:** Domain Swift Tests, run [49460866934](https://github.com/natoymahalfifty1/Worship-Engine-Public/actions/runs/49460866934).
- **RT-Safety and Domain Boundary Static Checks:** SUCCESS.
- **Swift tests:** 105 executed, 0 failures.
- **iOS Simulator SDK build:** BUILD SUCCEEDED.
- **Overall exact-head macOS CI:** COMPLETED / SUCCESS.
- **M3-3A1:** COMPLETE / CI-VERIFIED.
- **TASK 011-C M3-3A2:** COMPLETE / CI-VERIFIED on `351f46ea38fdaf37e93c568a97c4a0f545ba3545` — `Domain Swift Tests` run [49482862242](https://github.com/natoymahalfifty1/Worship-Engine-Public/actions/runs/49482862242) (`success`: RT-safety, SwiftPM build/tests, iOS Simulator SDK build; `docs/TASK_011_C_M3_3A2_IMPLEMENTATION_REPORT.md`).
- **TASK 011-C M3-3A3, M3-3B, M3-3C:** NOT STARTED / NOT AUTHORIZED.

## E. M3-3A1 Scope Completed

- Typed Swift mirror for SF2 error codes and runtime metrics.
- Validated SF2 load request with bounds checks before C ABI narrowing conversions.
- Control-plane bridge operations for slot load, slot clear, retired-resource collection, unused-sample eviction, and SF2 metrics.
- Explicit active / tearing-down / destroyed lifecycle states guarded by NSCondition.
- In-flight control calls drain before the C ABI handle is destroyed exactly once.
- Deterministic semaphore-driven concurrency test verifies concurrent teardown callers wait for completion.

## F. Known Warning

The successful iOS Simulator build emitted a non-fatal warning at CoreMIDIEventOutput.swift:111 because a non-optional MIDIEventPacket pointer is compared with nil. It did not fail the workflow; track as a separate cleanup item.

## G. Immediate Next Action

- Resume from public `main` after reviewing M3-3A2 (`351f46ea38fdaf37e93c568a97c4a0f545ba3545`, Run `49482862242`).
- Do not start M3-3A3 or another later milestone until the owner explicitly authorizes it.
- Continue to keep physical iPad performance, thermal, and hardware MIDI gates distinct from simulator CI.

## H. New Session Instruction

When asked to resume, read this file and PROGRESS_LEDGER.md first, then inspect the exact current public main commit and its workflow runs. Do not ask the owner to repeat repository identity, constraints, or previously supplied task status.
