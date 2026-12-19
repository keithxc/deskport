#!/usr/bin/env python3
"""Verify macOS HostWindowMaximizer workspace observer MRC/block lifetime without touching real windows."""

# Guard direct test/build entrypoints before local imports or output creation.
import sys as _storage_sys
_storage_sys.dont_write_bytecode = True
_storage_sys.path.insert(0, str(__import__('pathlib').Path(__file__).resolve().parents[1] / 'scripts'))
import build_storage as _build_storage
if __name__ == '__main__':
    _build_storage.bootstrap()

from pathlib import Path
import platform
import subprocess
import sys
import tempfile

if platform.system() != "Darwin":
    print("SKIP: macOS-only test")
    sys.exit(0)

root = Path(__file__).resolve().parents[1]
qmake = "qmake"
qt_inc = subprocess.check_output([qmake, "-query", "QT_INSTALL_HEADERS"], text=True).strip()
qt_lib = subprocess.check_output([qmake, "-query", "QT_INSTALL_LIBS"], text=True).strip()
qt_libexec = subprocess.check_output([qmake, "-query", "QT_INSTALL_LIBEXECS"], text=True).strip()
moc = Path(qt_libexec) / "moc"

with tempfile.TemporaryDirectory(prefix="deskport-mac-maximizer-") as tmp:
    tmp_path = Path(tmp)
    moc_out = tmp_path / "moc_hostwindowmaximizer.cpp"
    binary = tmp_path / "macos-window-maximizer-test"
    subprocess.run([str(moc), str(root / "app/backend/hostwindowmaximizer.h"), "-o", str(moc_out)], check=True)
    subprocess.run([
        "clang++", "-std=c++17", "-fno-objc-arc", "-fobjc-exceptions", "-O2",
        "-Wall", "-Wextra",
        "-I", str(root / "app/backend"),
        "-I", qt_inc,
        "-I", str(Path(qt_inc) / "QtCore"),
        "-F", qt_lib,
        str(root / "tests/macos-window-maximizer.mm"),
        str(root / "app/backend/hostwindowmaximizer.cpp"),
        str(root / "app/backend/hostwindowmaximizer_mac.mm"),
        str(moc_out),
        "-framework", "QtCore",
        "-framework", "AppKit",
        "-framework", "ApplicationServices",
        "-framework", "CoreGraphics",
        "-framework", "Foundation",
        f"-Wl,-rpath,{qt_lib}",
        "-o", str(binary),
    ], check=True)
    subprocess.run([str(binary)], check=True, timeout=30)
