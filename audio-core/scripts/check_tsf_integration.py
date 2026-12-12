#!/usr/bin/env python3
"""Deterministic source contract for the pinned TinySoundFont build probe."""

from pathlib import Path
import re
import sys


ROOT = Path(__file__).resolve().parents[2]
AUDIO_CORE = ROOT / "audio-core"
PIN = "a3621a19c6504885cd9583e6e26c35bc954fc8ec"


def fail(message: str) -> None:
    print(f"TinySoundFont integration check: FAIL: {message}", file=sys.stderr)
    raise SystemExit(1)


def main() -> None:
    cmake = (AUDIO_CORE / "CMakeLists.txt").read_text(encoding="utf-8")
    if "https://github.com/schellingb/TinySoundFont.git" not in cmake:
        fail("expected upstream repository URL is missing")
    if not re.search(rf"GIT_TAG\s+{PIN}\b", cmake):
        fail("dependency is not pinned to the verified immutable commit")

    source_root = AUDIO_CORE / "src"
    implementation_definitions: list[Path] = []
    for path in source_root.rglob("*"):
        if path.suffix not in {".c", ".cc", ".cpp", ".h", ".hpp"}:
            continue
        if re.search(r"^\s*#\s*define\s+TSF_IMPLEMENTATION\b", path.read_text(encoding="utf-8", errors="replace"), re.MULTILINE):
            implementation_definitions.append(path)
    expected = AUDIO_CORE / "src/cpp/TinySoundFontImpl.cpp"
    if implementation_definitions != [expected]:
        fail(f"expected one implementation definition in {expected}; found {implementation_definitions}")

    license_text = (AUDIO_CORE / "licenses/tinysoundfont/LICENSE").read_text(encoding="utf-8")
    required_license_text = (
        "Copyright (C) 2017-2023 Bernhard Schelling",
        "Copyright (C) 2012 Steve Folta",
        "Permission is hereby granted, free of charge",
        "THE SOFTWARE IS PROVIDED \"AS IS\"",
    )
    for notice in required_license_text:
        if notice not in license_text:
            fail(f"retained upstream LICENSE is missing: {notice}")

    impl = expected.read_text(encoding="utf-8")
    if "#include <tsf.h>" not in impl or "#define TSF_IMPLEMENTATION" not in impl:
        fail("dedicated translation unit does not instantiate the upstream header")
    for path in (AUDIO_CORE / "src/cpp/AudioCore.cpp", AUDIO_CORE / "src/cpp/AudioCoreCBridge.cpp"):
        text = path.read_text(encoding="utf-8")
        if "tsf_" in text or "tsf.h" in text:
            fail(f"production AudioCore behavior unexpectedly references TSF: {path.relative_to(ROOT)}")

    print(f"TinySoundFont integration check: PASS (pin {PIN}; one implementation TU; license present; AudioCore unmodified)")


if __name__ == "__main__":
    main()
