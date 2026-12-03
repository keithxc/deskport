#!/usr/bin/env python3
"""Verify FFmpeg codec pixel-format and Vulkan queue compatibility helpers."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import argparse
import os
from pathlib import Path
import shlex
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--output', type=Path, required=True)
args = parser.parse_args()

root = Path(__file__).resolve().parents[1]
work = args.output.resolve()
work.mkdir(parents=True, exist_ok=False)

def pkg_config(flag, *packages):
    out = subprocess.check_output(['pkg-config', flag, *packages], text=True)
    return shlex.split(out)

cflags = pkg_config('--cflags', 'libplacebo', 'libavutil', 'libavcodec')
libs = pkg_config('--libs', 'libavutil', 'libavcodec')
cxx = os.environ.get('CXX', 'c++')
binary = work / 'ffmpeg-compat-test'

subprocess.run(
    [cxx, '-std=c++17', '-O2', '-UNDEBUG', '-Wall', '-Wextra', '-Werror',
     f'-I{root}', *cflags, str(root / 'tests/ffmpeg-compat.cpp'), *libs, '-o', str(binary)],
    check=True,
)
subprocess.run([str(binary)], check=True, timeout=15)
print('PASS: FFmpeg codec pixel-format and Vulkan queue compatibility')
