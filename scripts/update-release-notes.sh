#!/usr/bin/env bash
# Puts the release notes that changed between two commits on their GitHub releases.
# A version that isn't released yet is skipped: release.yml uses its notes when it is.
#
# Usage: update-release-notes.sh BEFORE AFTER
set -euo pipefail

changed=$(git diff --name-only --diff-filter=AM "$1" "$2" -- release-notes/)
for file in $changed; do
  version=$(basename "$file" .md)
  if [[ ! "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "$file: not named VERSION.md, skipped"
    continue
  fi
  if ! released=$(gh release list --limit 1000 --json tagName --jq '.[].tagName'); then
    echo "could not list the releases" >&2
    exit 1
  fi
  if ! grep -qxF "v$version" <<< "$released"; then
    echo "$file: v$version isn't released yet, skipped"
    continue
  fi
  gh release edit "v$version" --notes-file "$file"
done
