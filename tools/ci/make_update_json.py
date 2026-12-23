#!/usr/bin/env python3
"""Writes a release's update.json and SHA256SUMS.txt (docs/SELF_UPDATE.md §2).

Usage: make_update_json.py VERSION CIA OUT_DIR [NOTES_FILE]
VERSION is MAJOR.MINOR.MICRO (a leading v is dropped). The app reads
update.json from releases/latest/download/ and installs the CIA it names
after checking its size and SHA-256.
"""
import hashlib
import json
import os
import re
import sys

# Bump when a release changes the pack format, so older converted packs are redone.
MIN_DATA_FORMAT = 1


def main(version, cia, out_dir, notes_file=None):
    version = version.lstrip("vV")
    m = re.fullmatch(r"(\d+)\.(\d+)\.(\d+)", version)
    if not m or int(m[1]) > 63 or int(m[2]) > 63 or int(m[3]) > 15:
        sys.exit(f"bad version {version!r}: want MAJOR.MINOR.MICRO (0-63, 0-63, 0-15)")
    data = open(cia, "rb").read()
    sha = hashlib.sha256(data).hexdigest()
    notes = ""
    if notes_file and os.path.exists(notes_file):
        notes = open(notes_file, encoding="utf-8").read().strip()[:1500]
    name = os.path.basename(cia)
    manifest = {
        "version": version,
        "min_data_format": MIN_DATA_FORMAT,
        "cia": {"name": name, "size": len(data), "sha256": sha},
        "notes": notes,
    }
    os.makedirs(out_dir, exist_ok=True)
    with open(os.path.join(out_dir, "update.json"), "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=2, ensure_ascii=False)
        f.write("\n")
    with open(os.path.join(out_dir, "SHA256SUMS.txt"), "w") as f:
        f.write(f"{sha}  {name}\n")
    print(f"update.json: {version}, {name} {len(data)} bytes, sha256 {sha}")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(*sys.argv[1:5])
