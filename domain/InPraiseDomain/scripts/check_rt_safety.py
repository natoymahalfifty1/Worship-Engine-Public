#!/usr/bin/env python3
"""Static real-time safety and boundary checker for InPraiseDomain / InPraisePlatformAdapters."""

import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
DOMAIN_DIR = ROOT / "Sources" / "InPraiseDomain"
HOST_ADAPTER_PATH = ROOT / "Sources" / "InPraisePlatformAdapters" / "AudioCoreHostAdapter.swift"
BRIDGE_PATH = ROOT / "Sources" / "InPraisePlatformAdapters" / "CoreAudioCoreBridge.swift"

FORBIDDEN_DOMAIN_IMPORTS = [
    "CoreMIDI",
    "AVFoundation",
    "AudioToolbox",
    "AudioUnit",
    "UIKit",
    "SwiftUI",
    "WKAudioCore",
]

FORBIDDEN_RT_PATTERNS = [
    r"\bstateLock\.lock\b",
    r"\bstateLock\.unlock\b",
    r"\bNSLock\b",
    r"\bos_unfair_lock\b",
    r"\bpthread_mutex\b",
    r"\.lock\s*\(",
    r"\.unlock\s*\(",
    r"\bDispatchQueue\b",
    r"\.sync\b",
    r"\.async\b",
    r"\bDispatchSemaphore\b",
    r"\.wait\s*\(",
    r"\bactiveGeneration\b",
    r"\bself\.running\b",
    r"\bisTornDown\b",
    r"\bprint\s*\(",
    r"\bNSLog\s*\(",
    r"\bos_log\b",
    r"\bLogger\s*\(",
    r"\bCoreMIDI\b",
    r"\bMIDISend",
    r"\bsendNoteOn\b",
    r"\bsendNoteOff\b",
    r"\bsendBatch\b",
    r"\bThread\.sleep\b",
]


def extract_brace_block(text: str, anchor_pattern: str) -> str:
    match = re.search(anchor_pattern, text)
    if not match:
        raise RuntimeError(f"Could not find anchor pattern: {anchor_pattern}")
    brace_start = text.find("{", match.start())
    if brace_start == -1:
        raise RuntimeError(f"Could not find opening brace for: {anchor_pattern}")
    depth = 0
    for idx in range(brace_start, len(text)):
        ch = text[idx]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[brace_start : idx + 1]
    raise RuntimeError(f"Unbalanced braces for: {anchor_pattern}")


def strip_swift_comments(code: str) -> str:
    code = re.sub(r"/\*.*?\*/", "", code, flags=re.DOTALL)
    code = re.sub(r"//.*", "", code)
    return code


def check_rt_block(label: str, block: str, failures: list[str]) -> None:
    stripped = strip_swift_comments(block)
    for pattern in FORBIDDEN_RT_PATTERNS:
        if re.search(pattern, stripped):
            failures.append(f"{label}: forbidden RT-safety pattern matched: {pattern}")


def main() -> int:
    failures: list[str] = []

    for swift_file in sorted(DOMAIN_DIR.rglob("*.swift")):
        content = swift_file.read_text(encoding="utf-8")
        for mod in FORBIDDEN_DOMAIN_IMPORTS:
            if re.search(rf"\bimport\s+{mod}\b", content):
                failures.append(f"{swift_file}: forbidden import '{mod}' in InPraiseDomain")

    host_adapter_src = HOST_ADAPTER_PATH.read_text(encoding="utf-8")
    host_render_closure = extract_brace_block(host_adapter_src, r"backend\.start\s*\{")
    check_rt_block("AudioCoreHostAdapter.backend.start render closure", host_render_closure, failures)

    bridge_src = BRIDGE_PATH.read_text(encoding="utf-8")
    bridge_render_fn = extract_brace_block(bridge_src, r"func\s+renderCallback\s*\([^)]*\)\s*(?:->\s*Bool\s*)?\{")
    check_rt_block("CoreAudioCoreBridge.renderCallback", bridge_render_fn, failures)

    if failures:
        print("RT-SAFETY / BOUNDARY CHECK FAILED:")
        for item in failures:
            print(f"  - {item}")
        return 1

    print("RT-SAFETY / BOUNDARY CHECK PASSED:")
    print("  - InPraiseDomain imports clean (0 forbidden platform imports)")
    print("  - AudioCoreHostAdapter.backend.start render closure passed forbidden-API / blocking-sync static scan")
    print("  - CoreAudioCoreBridge.renderCallback passed forbidden-API / blocking-sync static scan")
    print("  - Note: static token scanning does not independently prove zero Swift/ARC heap allocations")
    return 0


if __name__ == "__main__":
    sys.exit(main())
