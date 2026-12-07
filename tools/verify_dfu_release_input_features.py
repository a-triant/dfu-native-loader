#!/usr/bin/env python3
"""Check compiled release input ownership, not just source hook registration."""
import argparse
import json
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--loader', type=Path, required=True)
parser.add_argument('--cmake-cache', type=Path)
parser.add_argument('--readelf', default='readelf')
args = parser.parse_args()
required_options = ('DFU_NATIVE_CONTROLLER_SETTINGS_IN_RUNTIME',
                    'DFU_CONTROLLER_PROFILE_RUNTIME_IN_BUILD')
# State names survive the normal non-LTO release build and identify the actual
# compiled graphics routes. The public setup-gate entry alone cannot establish
# that controller profile dispatch was included.
required_symbols = ('dfu_graphics_configure_setup_wizard_gate',
                    'dfu_input_optimization_manager_owns_interface',
                    'dfu_input_manager_dpad_held_mask',
                    'dfu_input_profile_active')
symbols_text = subprocess.check_output(
    [args.readelf, '-sW', str(args.loader)], text=True)
symbols = {line.split()[-1] for line in symbols_text.splitlines() if line.split()}
missing = [name for name in required_symbols if name not in symbols]
options = {}
if args.cmake_cache:
    for line in args.cmake_cache.read_text().splitlines():
        for name in required_options:
            if line.startswith(name + ':'):
                options[name] = line.partition('=')[2]
    bad_options = [name for name in required_options if options.get(name) != 'ON']
else:
    bad_options = []
result = {'status': 'FAIL' if missing or bad_options else 'PASS',
          'loader': str(args.loader), 'options': options,
          'missingCompiledSymbols': missing, 'invalidReleaseOptions': bad_options}
print(json.dumps(result, indent=2))
raise SystemExit(1 if missing or bad_options else 0)
