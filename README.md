# Worship-Engine

Portable C++17 real-time audio core, Swift domain models, and Apple platform adapters for iPadOS / macOS.

> **License:** Proprietary — All Rights Reserved. See [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE).

## Repository Structure

- `audio-core/` — Portable C++17 audio core (`WKAudioCore` C ABI), sample-accurate transport & arpeggiator scheduler, SoundFont input validator & memory budget, and CTest / sanitizer / XCFramework scripts.
- `domain/InPraiseDomain/` — Pure Swift domain package (`InPraiseDomain` + `InPraisePlatformAdapters`), XCTest suites, and static RT-safety checker (`scripts/check_rt_safety.py`).
- `prototypes/audio-host-eval/` — Isolated `RemoteIO` / `AVAudioEngine` host lifecycle evaluation prototype.
- `docs/` — Public architectural overview (`docs/ARCHITECTURE_OVERVIEW_PUBLIC.md`) and domain/audio-core specification (`docs/DOMAIN_AND_AUDIO_CORE_SPEC_PUBLIC.md`).
- `.github/workflows/` — macOS GitHub Actions CI workflows for Swift domain tests, C++17 AudioCore tests, and prototype tests.

## Validation Commands (macOS)

```bash
# Swift Domain & Platform Adapters
cd domain/InPraiseDomain
python3 scripts/check_rt_safety.py
swift test --verbose
xcodebuild -scheme InPraiseDomain-Package -destination 'generic/platform=iOS Simulator' build

# C++17 Audio Core
cmake -S audio-core -B build-core -DCMAKE_BUILD_TYPE=Release
cmake --build build-core
ctest --test-dir build-core --output-on-failure --verbose
```
