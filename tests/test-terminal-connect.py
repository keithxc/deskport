#!/usr/bin/env python3
"""Compile and run unit + loopback TLS tests for terminal connect and rendering."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

import os
from pathlib import Path
import platform
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='deskport-term-tests-') as temporary:
    work = Path(temporary)
    env = dict(os.environ, XDG_CONFIG_HOME=str(work / 'config'))
    for name in ('host', 'client'):
        subprocess.run([
            'openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2',
            '-subj', f'/CN={name}',
            '-keyout', str(work / f'{name}.key'),
            '-out', str(work / f'{name}.pem'),
        ], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    env.update(
        TEST_HOST_CERT=str(work / 'host.pem'),
        TEST_HOST_KEY=str(work / 'host.key'),
        TEST_CLIENT_CERT=str(work / 'client.pem'),
        TEST_CLIENT_KEY=str(work / 'client.key'),
    )
    extra_libs = 'LIBS += -lrt\n' if platform.system() == 'Linux' else ''
    (work / 'test.pro').write_text(f'''QT += core network testlib
QT -= gui
CONFIG += console c++17 testcase
CONFIG -= app_bundle
TARGET = terminal-connect-tests
{extra_libs}
SOURCES += "{root}/tests/terminal-connect.cpp" \\
           "{root}/app/cli/connectkey.cpp" \\
           "{root}/app/cli/inviteclient.cpp" \\
           "{root}/app/terminal/ttyplatform.cpp" \\
           "{root}/app/terminal/ttyprobe.cpp" \\
           "{root}/app/terminal/termrenderer.cpp" \\
           "{root}/app/terminal/terminput.cpp" \\
           "{root}/app/terminal/termkeymap.cpp"
HEADERS += "{root}/app/cli/connectkey.h" \\
           "{root}/app/cli/inviteclient.h" \\
           "{root}/app/cli/controlclient.h" \\
           "{root}/app/terminal/ttyplatform.h" \\
           "{root}/app/terminal/termrenderer.h" \\
           "{root}/app/terminal/terminput.h" \\
           "{root}/app/terminal/termkeymap.h"
INCLUDEPATH += "{root}/app" "{root}/app/backend" "{root}/moonlight-common-c/moonlight-common-c/src"
''')
    subprocess.run([os.environ.get('DESKPORT_QMAKE', 'qmake'), 'test.pro'], cwd=work, env=env, check=True)
    subprocess.run(['make', '-j4'], cwd=work, env=env, check=True)
    subprocess.run([str(work / 'terminal-connect-tests')], cwd=work, env=env, check=True)

# Regression invariants for terminal reconnect safety, instant status-bar toggle,
# TTY trust prompt redirection, and KWin output-management protocol binding.
termmedia_src = (root / 'app/terminal/termmedia.cpp').read_text()
assert 'NvHTTP http(NvAddress(snap.resolvedHost, host.hostPort), snap.httpsPort, cert);' in termmedia_src
assert termmedia_src.index('for (int attempt = 0;; ++attempt)') < termmedia_src.index(
    'NvHTTP http(NvAddress(snap.resolvedHost, host.hostPort), snap.httpsPort, cert);'
), 'startTerminalMedia must construct a fresh NvHTTP inside the retry loop'
assert 'http.setCancellationFlag(cancel)' in termmedia_src
assert 'sleepInterruptible(' in termmedia_src

termsession_src = (root / 'app/terminal/termsession.cpp').read_text()
assert 'localLayoutDirty = true;' in termsession_src
assert 'runCancellableTransition' in termsession_src
assert 'adaptive->cancel(false)' in termsession_src
assert 'writeTtySafe(' in termsession_src

connectcmd_src = (root / 'app/cli/connectcommand.cpp').read_text()
assert 'stderrIsTty' in connectcmd_src
assert '(stderrIsTty ? QString() : summary)' in connectcmd_src

display_helper_src = (root / 'host/linux/kwin-display.cpp').read_text()
assert 'std::min(version, uint32_t(kde_output_management_v2_interface.version))' in display_helper_src
assert 'replacing owned output at' in display_helper_src
print('PASS: terminal reconnect, local bar toggle, trust prompt, and KWin bind regressions')
