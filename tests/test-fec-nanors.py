#!/usr/bin/env python3
"""Verify nanors Reed-Solomon integration for both video and audio FEC queues."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os, pathlib, subprocess, tempfile
root = pathlib.Path(__file__).resolve().parents[1]
common = root / 'moonlight-common-c/moonlight-common-c'

with tempfile.TemporaryDirectory(prefix='deskport-fec-nanors-') as tmp:
    exe = pathlib.Path(tmp) / 'fec-nanors-test'
    cc = os.environ.get('CC', 'cc')
    subprocess.run([
        cc, '-std=c11', '-O2', '-Wall', '-Wextra', '-Wno-unused-parameter',
        '-I', str(common / 'src'),
        '-I', str(common / 'nanors'),
        '-I', str(common / 'nanors/deps/obl'),
        '-I', str(common / 'enet/include'),
        str(root / 'tests/fec-nanors-test.c'),
        str(common / 'src/RtpVideoQueue.c'),
        str(common / 'src/RtpAudioQueue.c'),
        str(common / 'nanors/rs.c'),
        str(common / 'nanors/deps/obl/oblas_common.c'),
        str(common / 'nanors/deps/obl/oblas_lite.c'),
        '-o', str(exe),
    ], check=True)
    subprocess.run([str(exe)], check=True)
