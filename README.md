# Worship-Engine

Portable C++17 real-time audio core, Swift domain models, and Apple platform adapters for iPadOS / macOS.

> **Canonical working repository:** this repository is the single source of truth for project source, tests, documentation, task status, and GitHub Actions CI. Work and validation are performed here; do not maintain a parallel synchronized development repository.

> **License:** Proprietary — All Rights Reserved. See [LICENSE](LICENSE) and [NOTICE](NOTICE).

## Repository Structure

- **audio-core/** — Portable C++17 audio core, opaque WKAudioCore C ABI, transport and arpeggiator scheduling, SF2 validation and memory budget, slot-synthesis integration, mixer, and CTest / sanitizer / XCFramework scripts.
- **domain/InPraiseDomain/** — Pure Swift domain package (InPraiseDomain and InPraisePlatformAdapters), XCTest suites, CoreAudioCoreBridge, and static RT-safety checker.
- **prototypes/audio-host-eval/** — Isolated RemoteIO / AVAudioEngine host lifecycle evaluation prototype.
- **docs/** — Public architecture and domain/audio-core specifications, progress ledger, session handoff, and task implementation/audit reports.
- **.github/workflows/** — macOS GitHub Actions workflows for Swift domain tests, C++17 AudioCore tests, and prototype tests.

## Current Validation State

- Audio Core C++17 Tests: verified successful on main at the preceding baseline; see docs/PROGRESS_LEDGER.md for the exact commit and run.
- M3-3A1 Swift bridge contract: COMPLETE / CI-VERIFIED on commit 54a37398d545c3841224ec6a04bff406a56b465c; Domain Swift Tests run 49460866934 passed (RT-safety PASS, 105 Swift tests / 0 failures, iOS Simulator build succeeded).
- A non-fatal existing Swift warning remains at CoreMIDIEventOutput.swift:111; it did not fail the build or tests.

## Validation Commands (macOS)

Swift domain and platform adapters:

    cd domain/InPraiseDomain
    python3 scripts/check_rt_safety.py
    swift test --verbose
    xcodebuild -scheme InPraiseDomain-Package -destination 'generic/platform=iOS Simulator' build

C++17 audio core:

    cmake -S audio-core -B build-core -DCMAKE_BUILD_TYPE=Release
    cmake --build build-core
    ctest --test-dir build-core --output-on-failure --verbose

## Working Rules

- Use this repository and its main branch as the canonical project record.
- Update docs/PROGRESS_LEDGER.md and docs/SESSION_HANDOFF.md with every completed task or material checkpoint.
- Record exact commit SHAs and GitHub Actions run URLs; mark work CI-verified only after all required steps succeed.
- Preserve existing public-sanitized source and documentation boundaries.
