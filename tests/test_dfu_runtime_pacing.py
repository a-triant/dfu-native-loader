#!/usr/bin/env python3
"""Real runtime default/fallback selection must precede every build family."""
import os
import subprocess
import sys

clean = {k: v for k, v in os.environ.items() if not k.startswith("DFU_")}
for family in ("stock", "family-61", "future-family"):
    # These deliberately nonexistent paths are labels, never prepared/opened.
    for value, mode, period in ((None, "corrected-30", 33333334),
                                ("corrected-30", "corrected-30", 33333334),
                                ("legacy", "legacy", 16666667),
                                ("", None, None), ("future", None, None),
                                ("LEGACY", None, None)):
        env = dict(clean)
        if value is not None:
            env["DFU_FRAME_PACING"] = value
        r = subprocess.run([sys.argv[1], "/not-prepared/" + family],
                           env=env, capture_output=True, text=True, timeout=10)
        if mode is None:
            assert r.returncode == 2, (family, value, r.stderr)
            assert "DFU_FRAME_PACING error=invalid-mode" in r.stderr
        else:
            assert r.returncode == 0, (family, value, r.stderr)
            expected = f"DFU_FRAME_PACING mode={mode} period_ns={period}"
            assert r.stderr.count(expected) == 1, r.stderr
        assert "guest-executed=0" in r.stdout
print("RUNTIME PACING DEFAULT: PASS 18 family-independent factory cases; no guest execution")
