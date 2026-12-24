#!/bin/bash
# Replace the files of the "nightly" prerelease, and create it the first time.
# It is updated in place, so that the links to its files don't change and that
# the people who watch the releases don't get a notification every night.
#
# Usage: publish-nightly.sh <file>...
# It uses the GitHub CLI, with GITHUB_REPOSITORY and GITHUB_SHA from the CI.
set -euo pipefail

if [ $# -eq 0 ]; then
  echo "Usage: $0 <file>..." >&2
  exit 1
fi

title="Nightly build"
notes="Programs built on $(date -u +%Y-%m-%d) from the development version, at the commit $GITHUB_SHA. \
They may be unstable. They run without installing anything else on Linux \
(glibc 2.28 or later), macOS (10.15 or later) and Windows 10 or later.

The macOS programs are not signed: after extracting them, run \
\`xattr -dr com.apple.quarantine\` on their directory."

export GH_REPO="$GITHUB_REPOSITORY"
if ! gh api "repos/$GITHUB_REPOSITORY/releases/tags/nightly" --silent; then
  gh release create nightly --target "$GITHUB_SHA" --prerelease --latest=false \
    --title "$title" --notes "$notes" "$@"
  exit
fi
gh release upload nightly --clobber "$@"
gh release edit nightly --prerelease --title "$title" --notes "$notes"
# Last, so that the next nightly build tries again if one of the above fails
gh api -X PATCH "repos/$GITHUB_REPOSITORY/git/refs/tags/nightly" \
  -f sha="$GITHUB_SHA" -F force=true --silent
