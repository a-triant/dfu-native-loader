#!/usr/bin/env python3
"""Run deterministic scheduler cases with real recording disabled/enabled.

The scheduler clock is synthetic; no output is physical performance evidence.
"""
import csv
import os
from pathlib import Path
import subprocess
import sys
import tempfile

if sys.flags.optimize:
    # Every behavioural check below is an assert.  Under -O they vanish and the
    # mandatory release gate would report PASS after only checking the exit
    # status, so refuse to run instead.
    raise SystemExit("PYTHONOPTIMIZE is set; this test's assertions would be stripped")

with tempfile.TemporaryDirectory(prefix="dfu-pacing-") as name:
    root = Path(name)
    (root / "control").write_text("1\n")
    clean = {k: v for k, v in os.environ.items()
             if not k.startswith(("DFU_FRAME_TIMING", "DFU_NATIVE_TRACE"))
             and k not in ("DFU_FRAME_PACING", "DFU_RUNTIME_DIR")}
    for trace, timing in [(False, False), (True, False), (False, True), (True, True)]:
        output = root / f"trace-{trace}-{timing}.csv"
        env = dict(clean, DFU_NATIVE_TRACE="1" if trace else "0",
                   DFU_FRAME_TIMING="1" if timing else "0",
                   DFU_NATIVE_TRACE_CONTROL=str(root / "control"),
                   DFU_NATIVE_TRACE_OUTPUT=str(output),
                   DFU_NATIVE_TRACE_STRIDE="64", DFU_NATIVE_TRACE_SECONDS="32")
        result = subprocess.run([sys.argv[1]], env=env, capture_output=True,
                                text=True, check=True)
        assert "DFU DETERMINISTIC FRAME PACING: PASS" in result.stdout
        assert output.exists() == trace
        if trace:
            text = output.read_text()
            assert "thread_overflow=0" in text
            assert "dropped_core=0" in text
            counters = list(csv.reader(x for x in text.splitlines() if x.startswith("C,")))
            assert any(x[2] == "frame-pacing-sleep" and int(x[4]) > 999 for x in counters)
            assert result.stderr.count("DFU_NATIVE_TRACE export=PASS windows_mask=1") == 1
        assert ("DFU_FRAME_TIMING_SUMMARY" in result.stderr) == timing
        print(f"deterministic pacing trace={trace} timing={timing}: PASS")
