#!/usr/bin/env python3
"""Compile and run headless unit tests for the DeskPort MCP server protocol."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='deskport-mcp-tests-') as temporary:
    work = Path(temporary)
    (work / 'test.pro').write_text(f'''QT += core gui testlib
CONFIG += console c++17 testcase
CONFIG -= app_bundle
TARGET = mcp-server-tests
SOURCES += "{root}/tests/mcp-server.cpp" \\
           "{root}/app/mcp/mcpcodec.cpp" \\
           "{root}/app/mcp/mcpprotocol.cpp" \\
           "{root}/app/terminal/termkeymap.cpp"
HEADERS += "{root}/app/mcp/mcpprotocol.h" \\
           "{root}/app/terminal/termkeymap.h"
INCLUDEPATH += "{root}/app" "{root}/moonlight-common-c/moonlight-common-c/src"
''')
    subprocess.run([os.environ.get('DESKPORT_QMAKE', 'qmake'), 'test.pro'], cwd=work, check=True)
    subprocess.run(['make', '-j4'], cwd=work, check=True)
    subprocess.run([str(work / 'mcp-server-tests')], cwd=work, check=True)

# Verify CLI wiring invariants so stdout can never be polluted by Qt logs.
appmodes = (root / 'app/appmodes.cpp').read_text()
mcpcmd = (root / 'app/mcp/mcpcommand.cpp').read_text()
parser = (root / 'app/cli/commandlineparser.cpp').read_text()
assert 'DeskPortMcp::isMcpCommand(commandArguments)' in appmodes
assert 'DeskPortMcp::runMcpCommand(commandArguments)' in appmodes
assert 'qInstallMessageHandler(mcpQtMessageHandler)' in mcpcmd
assert '  mcp ' in parser
print('PASS: DeskPort MCP protocol, headless image encoding, and CLI wiring checks')
