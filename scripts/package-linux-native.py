#!/usr/bin/env python3
"""Wrap the tested portable payload in DEB, RPM and pacman packages."""
import argparse
import json
import pathlib
import platform
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('appdir', type=pathlib.Path)
parser.add_argument('work', type=pathlib.Path)
parser.add_argument('version')
parser.add_argument('--arch', choices=('x86_64', 'aarch64'),
                    help='Target Linux CPU architecture (default: host machine)')
parser.add_argument('--format', action='append', choices=('deb', 'rpm', 'archlinux'),
                    help='Package only this existing format; default builds all three')
args = parser.parse_args()
arch = args.arch or platform.machine()
if arch == 'x86_64':
    nfpm_arch, deb_arch, rpm_arch, pacman_arch = 'amd64', 'amd64', 'x86_64', 'x86_64'
elif arch == 'aarch64':
    nfpm_arch, deb_arch, rpm_arch, pacman_arch = 'arm64', 'arm64', 'aarch64', 'aarch64'
else:
    raise SystemExit(f'Unsupported Linux native packaging architecture: {arch}')
appdir, work = args.appdir.resolve(), args.work.resolve()
version = args.version
cache = work / 'cache'
subprocess.run(['tar', '-xzf', str(cache / 'nfpm.tar.gz'), '-C', str(cache)], check=True)
launcher = work / 'deskport-launcher'
launcher.write_text('#!/bin/sh\nexec /opt/deskport/AppRun "$@"\n')
launcher.chmod(0o755)
permission = work / 'io.github.keithxc.DeskPort.display.desktop'
permission.write_text('[Desktop Entry]\nType=Application\n'
    'Name=DeskPort virtual display permission\n'
    'Exec=/opt/deskport/usr/libexec/deskport-display\nNoDisplay=true\n'
    'X-KDE-Wayland-Interfaces=zkde_screencast_unstable_v1\n')
host_permission = work / 'io.github.keithxc.DeskPort.host.desktop'
host_permission.write_text(permission.read_text().replace(
    'DeskPort virtual display permission', 'DeskPort host capture permission').replace(
    '/opt/deskport/usr/libexec/deskport-display',
    '/opt/deskport/usr/libexec/sunshine/usr/bin/sunshine'))
config = {
    'name': 'deskport', 'arch': nfpm_arch, 'platform': 'linux',
    # 0.7.0-rc.1 -> version 0.7.0 + prerelease rc.1: DEB/RPM order it before 0.7.0.
    'version': version.split('-', 1)[0], 'release': '1', 'section': 'net', 'priority': 'optional',
    **({'prerelease': version.split('-', 1)[1]} if '-' in version else {}),
    'maintainer': 'DeskPort <keithxc@users.noreply.github.com>',
    'description': 'Remote desktop viewer and optional Sunshine host\n'
                   'Includes a private Qt/media runtime under /opt/deskport. '
                   'Host capture and input require session/device permissions.',
    'homepage': 'https://github.com/keithxc/deskport', 'license': 'GPL-3.0-or-later',
    'contents': [
        {'src': str(host_permission),
         'dst': '/usr/share/applications/io.github.keithxc.DeskPort.host.desktop'},
        {'src': str(permission),
         'dst': '/usr/share/applications/io.github.keithxc.DeskPort.display.desktop'},
        {'src': str(appdir) + '/', 'dst': '/opt/deskport', 'type': 'tree'},
        {'src': str(launcher), 'dst': '/usr/bin/deskport'},
        {'src': str(appdir / 'usr/share/applications/io.github.keithxc.DeskPort.desktop'),
         'dst': '/usr/share/applications/io.github.keithxc.DeskPort.desktop'},
        {'src': str(appdir / 'usr/share/icons/hicolor/scalable/apps/deskport.svg'),
         'dst': '/usr/share/icons/hicolor/scalable/apps/deskport.svg'},
        {'src': str(appdir / 'usr/share/metainfo/io.github.keithxc.DeskPort.appdata.xml'),
         'dst': '/usr/share/metainfo/io.github.keithxc.DeskPort.appdata.xml'},
    ],
    'overrides': {
        'deb': {'depends': ['libc6 (>= 2.39)', 'libstdc++6', 'libgl1', 'libegl1', 'libgles2', 'libdrm2',
                           'libx11-6', 'libxcb1', 'libxkbcommon0', 'libudev1',
                           'libpulse0', 'libasound2t64', 'libdbus-1-3',
                           'libfontconfig1', 'libfreetype6', 'libpipewire-0.3-0t64',
                           'libcom-err2', 'libgpg-error0', 'libopengl0', 'libharfbuzz0b', 'libfribidi0', 'libsm6', 'libice6',
                           'bash', 'coreutils']},
        'rpm': {'depends': ['glibc >= 2.39', 'libstdc++', 'libglvnd-glx', 'libglvnd-egl', 'libglvnd-gles', 'libdrm',
                           'libX11', 'libxcb', 'libxkbcommon', 'systemd-libs',
                           'pulseaudio-libs', 'alsa-lib', 'dbus-libs',
                           'fontconfig', 'freetype', 'pipewire-libs', 'libglvnd-opengl',
                           'harfbuzz', 'fribidi', 'libSM', 'libICE', 'bash', 'coreutils']},
        'archlinux': {'depends': ['glibc>=2.39', 'gcc-libs', 'libglvnd', 'libx11', 'libdrm',
                                 'libxcb', 'libxkbcommon', 'systemd-libs', 'libpulse',
                                 'alsa-lib', 'dbus', 'fontconfig', 'freetype2',
                                 'pipewire', 'harfbuzz', 'fribidi', 'libsm', 'libice', 'bash', 'coreutils']},
    },
}
for icon in sorted((appdir / 'usr/share/icons/hicolor').glob('*x*/apps/deskport.png')):
    config['contents'].append({'src': str(icon),
                              'dst': '/' + str(icon.relative_to(appdir))})
manifest = work / 'nfpm.json'
manifest.write_text(json.dumps(config, indent=2) + '\n')
for packager, name in [('deb', f'deskport_{version}_{deb_arch}.deb'),
                       ('rpm', f'deskport-{version}.{rpm_arch}.rpm'),
                       ('archlinux', f'deskport-{version}-{pacman_arch}.pkg.tar.zst')]:
    if args.format and packager not in args.format:
        continue
    subprocess.run([str(cache / 'nfpm'), 'package', '--config', str(manifest),
                    '--packager', packager, '--target', str(work / 'output' / name)], check=True)
