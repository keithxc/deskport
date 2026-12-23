#!/usr/bin/env python3
"""Locate and validate a macOS provisioning profile for DeskPortVirtualHID.app."""
from __future__ import annotations

import argparse
import datetime
import hashlib
import os
from pathlib import Path
import plistlib
import re
import subprocess
import sys

BUNDLE_ID = "io.github.keithxc.DeskPort.VirtualHID"
ENTITLEMENT_KEY = "com.apple.developer.hid.virtual.device"


def decode_profile(path: Path) -> dict:
    decoded = subprocess.check_output(
        ["/usr/bin/security", "cms", "-D", "-i", str(path)],
        stderr=subprocess.DEVNULL,
    )
    return plistlib.loads(decoded)


def cert_sha1s(profile: dict) -> set[str]:
    digests: set[str] = set()
    for raw in profile.get("DeveloperCertificates", []):
        if isinstance(raw, (bytes, bytearray)):
            digests.add(hashlib.sha1(raw).hexdigest().upper())
    return digests


def resolve_identity_sha1(identity: str) -> str | None:
    ident = identity.strip()
    if not ident or ident == "-":
        return None
    if re.fullmatch(r"[0-9a-fA-F]{40}", ident):
        return ident.upper()
    out = subprocess.check_output(
        ["/usr/bin/security", "find-identity", "-v", "-p", "codesigning"],
        text=True,
        stderr=subprocess.DEVNULL,
    )
    matches = []
    for line in out.splitlines():
        m = re.search(r"\b([0-9A-Fa-f]{40})\b\s+\"([^\"]+)\"", line)
        if m and (m.group(2) == ident or ident in m.group(2)):
            matches.append(m.group(1).upper())
    return matches[0] if len(matches) == 1 else None


def validate_profile(
    path: Path,
    *,
    identity_sha1: str | None = None,
    team: str | None = None,
    distribution: bool = False,
) -> tuple[bool, str]:
    if not path.is_file():
        return False, "profile file does not exist"
    try:
        plist = decode_profile(path)
    except (subprocess.SubprocessError, plistlib.InvalidFileException, OSError) as err:
        return False, f"unable to decode profile: {err}"

    entitlements = plist.get("Entitlements", {})
    if entitlements.get(ENTITLEMENT_KEY) is not True:
        return False, f"missing {ENTITLEMENT_KEY}=true"

    app_id = str(entitlements.get("com.apple.application-identifier", ""))
    if not app_id.endswith("." + BUNDLE_ID):
        return False, f"unexpected application-identifier {app_id!r}"

    exp = plist.get("ExpirationDate")
    if isinstance(exp, datetime.datetime):
        now = datetime.datetime.now(datetime.timezone.utc)
        if exp.tzinfo is None:
            exp = exp.replace(tzinfo=datetime.timezone.utc)
        if exp <= now:
            return False, "profile is expired"

    if team:
        teams = [str(t) for t in plist.get("TeamIdentifier", [])]
        if team not in teams:
            return False, f"team {team} not in profile TeamIdentifier"

    if distribution and plist.get("ProvisionedDevices") is not None:
        return False, "development profile is not valid for Developer ID distribution"

    if identity_sha1:
        if identity_sha1.upper() not in cert_sha1s(plist):
            return False, "signing certificate SHA-1 not authorized by profile"

    return True, "ok"


def find_matching_profile(
    *,
    explicit: Path | None = None,
    identity: str | None = None,
    team: str | None = None,
    distribution: bool = False,
) -> Path | None:
    identity_sha1 = resolve_identity_sha1(identity) if identity else None
    if identity and not identity_sha1:
        return None

    candidates: list[Path] = []
    if explicit:
        candidates.append(explicit.expanduser())
    else:
        env_keys = (
            ("DESKPORT_VIRTUALHID_DEVID_PROFILE", "DESKPORT_VIRTUALHID_PROFILE")
            if distribution
            else ("DESKPORT_VIRTUALHID_PROFILE", "DESKPORT_VIRTUALHID_DEVID_PROFILE")
        )
        for key in env_keys:
            val = os.environ.get(key, "").strip()
            if val:
                candidates.append(Path(val).expanduser())
        profile_dir = Path.home() / ".config/deskport/profiles"
        if profile_dir.is_dir():
            candidates.extend(sorted(profile_dir.glob("*.provisionprofile")))

    seen: set[Path] = set()
    for candidate in candidates:
        resolved = candidate.resolve() if candidate.exists() else candidate
        if resolved in seen:
            continue
        seen.add(resolved)
        ok, _ = validate_profile(
            candidate,
            identity_sha1=identity_sha1,
            team=team,
            distribution=distribution,
        )
        if ok:
            return candidate
    return None


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    find_p = sub.add_parser("find", help="Print a matching provisioning profile path")
    find_p.add_argument("--identity", required=True)
    find_p.add_argument("--team")
    find_p.add_argument("--distribution", action="store_true")
    find_p.add_argument("--profile", type=Path)

    check_p = sub.add_parser("check", help="Validate an embedded provisioning profile")
    check_p.add_argument("profile", type=Path)
    check_p.add_argument("--identity")
    check_p.add_argument("--team")
    check_p.add_argument("--distribution", action="store_true")

    args = parser.parse_args(argv)
    if args.command == "find":
        found = find_matching_profile(
            explicit=args.profile,
            identity=args.identity,
            team=args.team,
            distribution=args.distribution,
        )
        if not found:
            return 1
        print(found)
        return 0

    sha1 = resolve_identity_sha1(args.identity) if args.identity else None
    if args.identity and not sha1:
        print("Unable to resolve signing identity SHA-1", file=sys.stderr)
        return 1
    ok, reason = validate_profile(
        args.profile,
        identity_sha1=sha1,
        team=args.team,
        distribution=args.distribution,
    )
    if not ok:
        print(reason, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
