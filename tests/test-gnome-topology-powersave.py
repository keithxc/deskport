#!/usr/bin/env python3
"""Test Mutter PowerSaveMode ownership, wake ordering, and guardian recovery on a private D-Bus."""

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
import sys
import tempfile
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[1]


def main():
    if not sys.platform.startswith("linux"):
        print("Skipping Linux Mutter PowerSaveMode D-Bus test on non-Linux platform.")
        return
    with tempfile.TemporaryDirectory(prefix="deskport-gnome-powersave-") as temporary:
        work = Path(temporary)
        build_dir = work / "build"
        build_dir.mkdir()
        project = "\n".join([
            "QT = core dbus",
            "CONFIG += console c++17",
            "CONFIG -= app_bundle",
            "QMAKE_CXXFLAGS += -UNDEBUG",
            f'INCLUDEPATH += "{ROOT}/host/linux"',
            f'HEADERS += "{ROOT}/host/linux/gnome-topology.h" "{ROOT}/host/linux/gnome-display.h"',
            f'SOURCES += "{ROOT}/tests/gnome-topology-powersave.cpp" "{ROOT}/host/linux/gnome-topology.cpp"',
            "TARGET = gnome-topology-powersave",
        ])
        (build_dir / "test.pro").write_text(project + "\n")
        subprocess.run([os.environ.get("DESKPORT_QMAKE", "qmake"), "test.pro"],
                       cwd=build_dir, check=True)
        jobs = str(max(1, min(4, int(os.environ.get("JOBS", "2")))))
        subprocess.run(["make", "-j" + jobs], cwd=build_dir, check=True,
                       stdout=subprocess.DEVNULL)
        executable = build_dir / "gnome-topology-powersave"

        # A private bus is mandatory: never contact the host's real Mutter session.
        socket_root = Path(subprocess.check_output([
            "bash", str(ROOT / "scripts/build-paths.sh"), "root"], text=True).strip()) / "sockets"
        socket_root.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="gp-", dir=socket_root) as bus_tmp:
            config = work / "bus.conf"
            config.write_text(
                '<busconfig><type>session</type><listen>unix:tmpdir=' +
                escape(bus_tmp) + '</listen><auth>EXTERNAL</auth>' +
                '<policy context="default"><allow own="*"/>' +
                '<allow send_destination="*"/><allow receive_sender="*"/>' +
                '</policy></busconfig>'
            )
            env = dict(os.environ, DESKPORT_TEST_PRIVATE_BUS="1")
            subprocess.run(
                ["dbus-run-session", "--config-file", str(config), "--", str(executable)],
                env=env, check=True, timeout=60,
            )


if __name__ == "__main__":
    main()
