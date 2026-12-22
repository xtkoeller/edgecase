#!/usr/bin/env python3
"""Generate Edgecase release manifest.json (schema v1) and SHA256SUMS.txt."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
from pathlib import Path

SEMVER_RE = re.compile(r"^v?(\d+)\.(\d+)\.(\d+)$")
REPO_RE = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(65536)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def parse_version(raw: str) -> str:
    m = SEMVER_RE.match(raw.strip())
    if not m:
        raise ValueError(f"Invalid SemVer version: {raw!r} (expected major.minor.patch)")
    return f"{int(m.group(1))}.{int(m.group(2))}.{int(m.group(3))}"


def sanitize_notes(raw: str) -> str:
    cleaned = " ".join(raw.replace("\r", " ").replace("\n", " ").replace("\t", " ").split())
    cleaned = "".join(ch for ch in cleaned if 0x20 <= ord(ch) <= 0x7E)
    return cleaned[:280]


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description="Generate Edgecase manifest.json and SHA256SUMS.txt")
    parser.add_argument("--version", required=True, help="Release SemVer (e.g. 0.3.0 or v0.3.0)")
    parser.add_argument("--protocol-version", type=int, default=2, help="Network protocol version (0..255)")
    parser.add_argument("--repo", default="xtkoeller/edgecase", help="GitHub repo (owner/name)")
    parser.add_argument("--tag", default="", help="Git release tag (defaults to v<version>)")
    parser.add_argument("--notes", default="", help="Short release notes shown in-client")
    parser.add_argument("--win-zip", default="", help="Path to Windows x64 zip artifact")
    parser.add_argument("--linux-appimage", default="", help="Path to Linux x64 AppImage artifact")
    parser.add_argument("--linux-server", default="", help="Optional path to Linux server tarball for SHA256SUMS.txt")
    parser.add_argument("--out-manifest", required=True, help="Output path for manifest.json")
    parser.add_argument("--out-sums", required=True, help="Output path for SHA256SUMS.txt")
    args = parser.parse_args(argv)

    try:
        version = parse_version(args.version)
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    if not (0 <= args.protocol_version <= 255):
        print(f"error: protocol-version out of range: {args.protocol_version}", file=sys.stderr)
        return 2

    repo = args.repo.strip()
    if not REPO_RE.match(repo):
        print(f"error: invalid GitHub repo slug: {repo!r}", file=sys.stderr)
        return 2

    tag = args.tag.strip() or f"v{version}"
    release_url = f"https://github.com/{repo}/releases/tag/{tag}"
    download_base = f"https://github.com/{repo}/releases/download/{tag}"

    artifacts: dict[str, dict[str, object]] = {}
    sum_lines: list[str] = []

    def add_artifact(platform_key: str | None, raw_path: str) -> bool:
        if not raw_path:
            return True
        p = Path(raw_path)
        if not p.is_file():
            print(f"error: artifact file not found: {p}", file=sys.stderr)
            return False
        size = p.stat().st_size
        if size <= 0:
            print(f"error: artifact file is empty: {p}", file=sys.stderr)
            return False
        digest = sha256_file(p)
        fname = p.name
        sum_lines.append(f"{digest}  {fname}")
        if platform_key is not None:
            artifacts[platform_key] = {
                "filename": fname,
                "url": f"{download_base}/{fname}",
                "sha256": digest,
                "size_bytes": size,
            }
        return True

    if not args.win_zip and not args.linux_appimage:
        print("error: provide at least one of --win-zip or --linux-appimage", file=sys.stderr)
        return 2

    if not add_artifact("windows-x64", args.win_zip):
        return 2
    if not add_artifact("linux-x64", args.linux_appimage):
        return 2
    if not add_artifact(None, args.linux_server):
        return 2

    manifest = {
        "schema_version": 1,
        "version": version,
        "protocol_version": args.protocol_version,
        "release_url": release_url,
        "notes": sanitize_notes(args.notes) or f"Edgecase v{version} release.",
        "artifacts": artifacts,
    }

    out_manifest = Path(args.out_manifest)
    out_manifest.parent.mkdir(parents=True, exist_ok=True)
    out_manifest.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")

    out_sums = Path(args.out_sums)
    out_sums.parent.mkdir(parents=True, exist_ok=True)
    out_sums.write_text("\n".join(sum_lines) + "\n", encoding="utf-8", newline="\n")

    print(f"Generated {out_manifest} and {out_sums} for Edgecase v{version} ({len(artifacts)} client artifact(s))")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
