#!/usr/bin/env python3
"""Fail closed if launch, family or build plumbing bypasses native pacing.

Scheduling and factory behavior are tested by compiled helpers; these guards
protect the common route and mandatory release dependency against refactoring.
"""
import importlib.util
import json
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("pacing_gate", ROOT / "scripts/qualify_native_pacing.py")
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)


def c_code(source):
    return re.sub(r"/\*.*?\*/|//[^\n]*", "", source, flags=re.S)


def verify_launcher(source):
    code = "\n".join(line for line in source.splitlines() if not line.lstrip().startswith("#"))
    if re.search(r"\bDFU_FRAME_PACING\b", code):
        raise ValueError("release launcher must inherit diagnostic selection; native owns default")


def verify_runtime(source, families):
    source = c_code(source)
    selection = r'dfu_frame_pacing_parse\s*\(\s*getenv\s*\(\s*"DFU_FRAME_PACING"\s*\)\s*,\s*&runtime->pacing_mode\s*\)'
    if len(re.findall(selection, source)) != 1:
        raise ValueError("one family-independent runtime selection required")
    if len(re.findall(r"\.pacing_mode\s*=\s*runtime->pacing_mode\b", source)) != 1:
        raise ValueError("common loop must use selected native mode")
    if source.count("&runtime->pacing_mode") != 1 or re.search(
            r"(?:runtime->pacing_mode|loop_config\.pacing_mode)\s*=(?!=)", source):
        raise ValueError("selected pacing mode cannot be reassigned per family")
    if "DFU_FRAME_PACING_LEGACY" in source:
        raise ValueError("runtime family paths cannot force legacy fallback")
    if re.search(r"\b(?:pacing_mode|frame_pacing|frame_period_ns|DFU_FRAME_PACING\w*)\b", c_code(families)):
        raise ValueError("owner identity tables cannot choose host pacing")


def verify_build(source):
    code = "\n".join(line for line in source.splitlines() if not line.lstrip().startswith("#"))
    if not re.search(r"endif\(\)\s*add_dependencies\(dfu-native-loader\s+dfu-pacing-release-gate\)", code):
        raise ValueError("loader-only links must depend unconditionally on pacing gate")
    if "--host-subbuild" not in code or "qualify_native_pacing.py" not in code:
        raise ValueError("cross builds require a native host pacing gate")


class PacingReleaseContract(unittest.TestCase):
    def test_production_launcher_inherits_selection(self):
        source = (ROOT / "package/dfu-launch.sh").read_text()
        verify_launcher(source)
        for injection in ("export DFU_FRAME_PACING=legacy", "DFU_FRAME_PACING=legacy command",
                          "DFU_FRAME_PACING=corrected-30", "unset DFU_FRAME_PACING"):
            with self.assertRaises(ValueError):
                verify_launcher(source + "\n" + injection)

    def test_all_families_use_the_common_native_mode(self):
        source = (ROOT / "src/dfu_runtime.c").read_text()
        families = "\n".join((ROOT / name).read_text() for name in
                             ("src/dfu_build_family.c", "src/dfu_build_family.h"))
        verify_runtime(source, families)
        for bad in (source + "\nruntime->pacing_mode = 1;",
                    source + "\nloop_config.pacing_mode = DFU_FRAME_PACING_LEGACY;",
                    source.replace(".pacing_mode = runtime->pacing_mode", ".pacing_mode = 1")):
            with self.assertRaises(ValueError):
                verify_runtime(bad, families)
        with self.assertRaises(ValueError):
            verify_runtime(source, families + "\nint pacing_mode;")

    def test_loader_build_gate_cannot_be_silently_removed(self):
        source = (ROOT / "CMakeLists.txt").read_text()
        verify_build(source)
        with self.assertRaises(ValueError):
            verify_build(source.replace("add_dependencies(dfu-native-loader dfu-pacing-release-gate)", ""))

    def test_release_inventory_requires_real_unskipped_tests(self):
        tests = [{"name": name, "properties": []} for name in sorted(gate.REQUIRED)]
        gate.validate_inventory({"tests": tests})
        with self.assertRaises(ValueError):
            gate.validate_inventory({"tests": tests[1:]})
        for property_name, value in (("DISABLED", True), ("SKIP_RETURN_CODE", 77),
                                     ("SKIP_REGULAR_EXPRESSION", "missing")):
            bad = json.loads(json.dumps(tests))
            bad[0]["properties"].append({"name": property_name, "value": value})
            with self.assertRaises(ValueError):
                gate.validate_inventory({"tests": bad})


if __name__ == "__main__":
    unittest.main()
