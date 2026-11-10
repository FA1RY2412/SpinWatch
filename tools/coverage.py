#!/usr/bin/env python3
"""Run portable suites with GCC instrumentation and summarize using gcovr 8.6."""
from pathlib import Path
import os
import shutil
import subprocess

root = Path(__file__).resolve().parents[1]
build = root / 'tests' / 'build' / 'gcovr'
if build.exists():
    shutil.rmtree(build)
flags = '-std=c11 -O0 -g -Wall -Wextra -Werror --coverage'
subprocess.run(['make', '-C', str(root / 'tests'), 'test', 'BUILD=build/gcovr', f'CFLAGS={flags}'], check=True)
subprocess.run(['gcovr', '--root', str(root), '--filter', r'firmware/(App|Devices|Platform)/',
                '--exclude', r'firmware/Drivers/', '--json-summary', str(build / 'coverage.json'),
                '--print-summary', str(build)], check=True, cwd=root)
