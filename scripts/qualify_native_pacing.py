#!/usr/bin/env python3
"""Mandatory host-only release gate, including loader-only cross-builds.

Never executes target binaries or uses qemu. CMake invokes this dependency
before linking dfu-native-loader; cross builds use a separate native subbuild.
Requires host CTest with --output-junit support (3.21+); absent evidence fails.
"""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
REQUIRED = {"dfu_frame_pacing_deterministic", "dfu_runtime_pacing_default",
            "dfu_pacing_release_contract"}
LABEL = "^native-pacing-release$"


def validate_inventory(data):
    tests = {test["name"]: test for test in data["tests"]}
    if not REQUIRED.issubset(tests):
        raise ValueError("mandatory pacing tests missing: " + str(REQUIRED - tests.keys()))
    # Only the mandatory pacing tests are held to this rule; the rest of the
    # suite may legitimately skip when a qualification artifact is absent.
    for name in sorted(REQUIRED):
        properties = {p["name"]: p["value"] for p in tests[name].get("properties", [])}
        if properties.get("DISABLED") or any(
                key in properties for key in ("SKIP_RETURN_CODE", "SKIP_REGULAR_EXPRESSION")):
            raise ValueError("mandatory pacing tests may not be disabled/skipped: " + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--host-subbuild", action="store_true")
    args = parser.parse_args()
    build = args.build_dir.resolve()
    if args.host_subbuild:
        cache = build / "CMakeCache.txt"
        if cache.exists() and any(
                line.startswith("CMAKE_TOOLCHAIN_FILE:") and line.partition("=")[2]
                for line in cache.read_text().splitlines()):
            raise RuntimeError("refusing to reuse a target-toolchain directory as host gate")
        compiler = shutil.which("cc")
        if not compiler:
            raise RuntimeError("native host C compiler required for pacing release gate")
        subprocess.run(["cmake", "-S", str(ROOT), "-B", str(build),
                        "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=" + compiler,
                        "-DCMAKE_TOOLCHAIN_FILE=", "-DCMAKE_CROSSCOMPILING_EMULATOR="], check=True)
        subprocess.run(["cmake", "--build", str(build), "--target",
                        "test-dfu-frame-pacing", "test-dfu-runtime-pacing",
                        "--parallel", "2"], check=True)
    listing = subprocess.check_output(
        ["ctest", "--test-dir", str(build), "-L", LABEL, "--show-only=json-v1"], text=True)
    validate_inventory(json.loads(listing))
    with tempfile.TemporaryDirectory(prefix="pacing-gate-", dir=build) as name:
        xml = Path(name) / "results.xml"
        subprocess.run(["ctest", "--test-dir", str(build), "-L", LABEL,
                        "--output-on-failure", "--output-junit", str(xml)], check=True)
        cases = ET.parse(xml).getroot().findall("testcase")
        if not REQUIRED.issubset({case.get("name") for case in cases}):
            raise RuntimeError("mandatory pacing execution evidence missing")
        for case in cases:
            if any(case.find(tag) is not None for tag in ("failure", "error", "skipped")):
                raise RuntimeError("mandatory pacing gate did not pass: " + str(case.get("name")))
            if "SKIP" in (case.findtext("system-out") or ""):
                raise RuntimeError("optional skip output forbidden in pacing release gate")
        shutil.copyfile(xml, build / "pacing-release.xml")
    print("NATIVE_PACING_RELEASE_GATE=PASS default=corrected-30 legacy=explicit-only")


if __name__ == "__main__":
    main()
