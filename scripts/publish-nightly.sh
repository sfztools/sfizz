#!/bin/bash
# Publish a nightly build as a prerelease, and delete the oldest ones.
# The releases of this repository are immutable: neither their files nor their
# tag can change, and the name of a tag can't be used again, even after deleting
# it. Hence each nightly build has a release and a tag of its own.
#
# Usage: publish-nightly.sh <file>...
# It uses the GitHub CLI, with GITHUB_REPOSITORY and GITHUB_SHA from the CI.
set -euo pipefail

if [ $# -eq 0 ]; then
  echo "Usage: $0 <file>..." >&2
  exit 1
fi

keep=7
date="$(date -u +%Y-%m-%d)"
notes="Programs built on $date from the development version, at the commit $GITHUB_SHA. \
They may be unstable. They run without installing anything else on Linux \
(glibc 2.28 or later), macOS (10.15 or later) and Windows 10 or later.

The macOS programs are not signed: after extracting them, run \
\`xattr -dr com.apple.quarantine\` on their directory."

export GH_REPO="$GITHUB_REPOSITORY"
# This uploads the files to a draft first, as they can't be added afterwards
gh release create "nightly-$date-${GITHUB_SHA:0:7}" --target "$GITHUB_SHA" \
  --prerelease --latest=false --title "Nightly build $date" --notes "$notes" "$@"

old="$(gh api "repos/$GITHUB_REPOSITORY/releases?per_page=100" --jq \
  "[.[] | select((.tag_name | startswith(\"nightly\")) and (.draft | not))]
   | sort_by(.published_at) | reverse | .[$keep:][].tag_name")"
for tag in $old; do
  gh release delete "$tag" --cleanup-tag --yes
done
